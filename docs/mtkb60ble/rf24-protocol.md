# 2.4 GHz Radio Protocol Specification

Architecture and wire-level specification for the shared 2.4 GHz Enhanced ShockBurst (ESB) core (`firmware/common/rf24/`) supporting **Logitech Unifying** (`RECEIVER=logitech`, default, encrypted) and **Legacy** (`RECEIVER=old`, unencrypted, untested on hardware). User pairing steps: [guide-2.4g.md](./guide-2.4g.md).

## Receiver Modes & Security Boundaries

Receiver type is selected strictly at **build time** (`RECEIVER=logitech` or `RECEIVER=old`); only the chosen backend is compiled and linked.

| Mode | Security | Status | Notes |
| --- | --- | --- | --- |
| **`LOGITECH_UNIFYING` (`RECEIVER=logitech`)** | **Encrypted keyboard reports (`0xD3`) only** — plaintext `0xC1` is permanently forbidden | Hardware-verified on Unifying `046d:c52b` (`RQR24.11`) | Fails closed on RNG, AES, counter, or storage error |
| **`LEGACY` (`RECEIVER=old`)** | Unencrypted fixed RF address | Host-tested only (untested on hardware) | No pairing or AES code linked |

- **Device-side interoperability only**: no RF sniffing, third-party scanning, keystroke injection, key recovery, or receiver emulation.
- **No Logitech trademarks** in USB descriptors, BLE names, or UI strings.
- **Security caveat of Unifying pairing**: all key-derivation inputs (`rf_addr`, WPIDs, nonces) travel in the clear during pairing, so pairing must only run on explicit user action.

## Architecture Overview

- **Radio & Clock Sharing**: `S130 v2.0.1` owns `NRF_RADIO`, `NRF_ECB`, `NRF_RNG`, `TIMER0`, and `RTC0`. Switching into 2.4 GHz disables the SoftDevice, starts internal RC LFCLK + `NRF_RTC1`, and drives bare-metal `NRF_RADIO` + `NRF_ECB` + `NRF_RNG` + `NRF_TIMER2`.
- **Persistence**: active mode survives System OFF via `NRF_POWER->GPREGRET` (`0xA4`) and across power loss via the 4-page CRC-32 NV store at `0x3D000..0x3DFFF`, leaving BLE bonds (`0x3C000..0x3CFFF`) untouched.
- **Monotonic Encryption Counter**: strictly increasing `32-bit` counter checkpointed to NV every `64` frames before consumption (never wraps or reuses; retries resend the cached identical frame without burning a counter).
- **Footprint (`Cortex-M0 -Os`)**: combined BLE + Unifying nRF51 image is `~27 KB` out of `127 KB` app flash (`~2.9 KB` `.bss`, `~5.1 KB` stack headroom).

---

<details>
<summary>LLM Reference — Unifying & Legacy ESB Wire Protocol, Pairing FSM & HAL Spec</summary>

Tags: `[VERIFIED]`, `[UNVERIFIED]`, `Unknown`, `Inference`.

### 1. nRF51 Bare-Metal Peripherals (`[VERIFIED]` `nrf51.h`, `nrf51_hal.c`, hardware)
- **`NRF_RADIO` (Unifying 2 Mbps)**: `POWER=1`, `MODE=Nrf_2Mbit (0x01)`, `PCNF1.ENDIAN=Big (1)`, `CRCCNF.LEN=Two (2)`, `CRCPOLY=0x11021`, `CRCINIT=0xFFFF`, `TIFS=0`, `NRF_TIMER2` `400 µs` ACK timeout after TX `EVENTS_END`. Bit-reversed address mapping: `BASE0 = rev(a[3])<<24 | rev(a[2])<<16 | rev(a[1])<<8 | rev(a[0])`, `PREFIX0 = rev(a[4])` (`BB:0A:DC:A5:75 -> 0xA53B50DD / 0xAE`). TX power `+4 dBm`.
- **`NRF_ECB` (`0x4000E000`)**: AES-128-ECB via `48 B` `ECBDATAPTR` `{key[16], pt[16], ct[16]}` with compiler memory barriers + NIST FIPS-197 Appendix C.1 self-test (`key=0001..0f`, `pt=0011..ff` -> `ct=69c4e0d86a7b0430d8cdb78070b4c55a`) at init.
- **`NRF_RNG` (`0x4000D000`)**: hardware RNG with bias correction (`DERCEN=1`).
- **LFCLK / RTC1**: `nrf51_hal_start_lfclk_rc()` (RC only, never XTAL) + boot `TASKS_CAL` (`±250 ppm`) + `NRF_RTC1` (`PRESCALER=31`, `1024 Hz`). On exit to BLE: clear `GPREGRET`, save `mode_rf24=0`, restore NVIC priorities (`UART0=1`, `GPIOTE/RTC1/SWI2=3`) before `sd_softdevice_enable()`.

### 2. Unifying Addresses, Channels & Checksum
- **Global Pairing Address** `[VERIFIED hardware]`: `BB:0A:DC:A5:75`.
- **Pairing Channels (11)** `[VERIFIED hardware]`: `{62, 8, 35, 65, 14, 41, 71, 17, 44, 74, 5}`.
- **Data Channels (24)** `[VERIFIED hardware]`: `5..74` step `3` (`{5, 8, 11, ..., 74}`).
- **Checksum**: `pkt[len - 1] = (uint8_t)(0U - sum(pkt[0 .. len - 2]))` so `sum(pkt[0..len-1]) & 0xFF == 0`.

### 3. Unifying Frame Table
| Byte `[1]` | Dir | Len | Layout | Notes |
| --- | --- | --- | --- | --- |
| `0x5F` | PTX->PRX | `22 B` | Pairing Request (`[2]=step 1..3`) | Step 1 on `BB:0A:DC:A5:75`, Steps 2–3 on `assigned_addr` |
| `0x40` | PTX->PRX | `5 B` | Pairing poll `[m, 0x40, step, x, ck]` / Keep-alive `[0x00, 0x40, hi, lo, ck]` | |
| `0x1F` | PRX->PTX | `22 B` | Pairing Rsp 1 (`[3..7]=addr`, `[9..10]=rx_wpid`) & Rsp 2 (`[3..6]=rx_nonce`, `[7..10]=rx_serial`) | |
| `0x0F` | PRX->PTX | `10 B` | Pairing Rsp 3 `[m3, 0x0F, 0x06, 0x02, 0x03, rsp2[5..8], ck]` | `[VERIFIED hardware]`: `[3..4]` are constants `02 03` |
| `0x4F`/`0x0F` | PTX->PRX | `10 B` | Pairing Final `[0x00, 0x4F/0x0F, 0x06, 0x01, 0..0, ck]` | `final_use_0x4f = true` (`0x4F`) `[VERIFIED hardware]` |
| `0x4F` | PTX->PRX | `10 B` | Set keep-alive `[0x00, 0x4F, 0x00, hi, lo, 0..0, ck]` / Reconnect Step 2 `[idx, 0x4F, 0x07, 0..0, ck]` | |
| `0x51` | PTX->PRX | `22 B` | Reconnect Step 1 `[idx, 0x51, idx, 0x07, 0x00, 0x01, 0x01, 0x01, 0..0, ck]` & Step 3 `[0x00, 0x51, idx, 0x04, 0x00, 0x46, 0x14, 0..0, ck]` | |
| `0xD3` | PTX->PRX | `22 B` | Encrypted keyboard `[0x00, 0xD3, ct[0..7], ctr_be[0..3], 0..0 (7 B), ck]` | `[VERIFIED hardware]`; retries resend cached identical frame |
| `0xC1` | PTX->PRX | `10 B` | Plaintext keyboard | **PERMANENTLY FORBIDDEN** (`RF24_ERR_FORBIDDEN`) |
| `0xC3` | PTX->PRX | `10 B` | Media (Consumer Page `<= 0x03FF` only): `[0x00, 0xC3, u1_lo, u1_hi, u2_lo, u2_hi, 0,0,0, ck]` | |
| `0x10`/`0x50` | PRX<->PTX | `10 B` | Receiver HID++ query (`0x10`) / neutral reply (`0x50`) | Handles version ping (`sub=0x00`) & reg reads (`0xF1`, `0x07`, `0x0D`) |
| `0x0E` | PRX->PTX | `10 B` | Receiver LED ACK | Byte `2` bit `0x02` = Caps Lock LED |

### 4. Link Key & AES-128-ECB Encryption
- **Key derivation (no AES)**: `raw[0..3] = rsp1[3..6]` (or `req1[3..6]` if `key_addr_from_req1`), `raw[4..5] = dev_wpid`, `raw[6..7] = rx_wpid`, `raw[8..11] = dev_nonce`, `raw[12..15] = rx_nonce`.
  - Permutation: `key[0]=raw[7], [1]=raw[1]^0xFF, [2]=raw[0], [3]=raw[3], [4]=raw[10], [5]=raw[2]^0xFF, [6]=raw[9]^0x55, [7]=raw[14], [8]=raw[8], [9]=raw[6], [10]=raw[12]^0xFF, [11]=raw[5], [12]=raw[13], [13]=raw[15]^0x55, [14]=raw[4], [15]=raw[11]`.
- **Keyboard `0xD3` cipher**: `plain[8] = {mods, k0..k5, 0xC9}`; `block[16] = {0x04, 0x14, 0x1D, 0x1F, 0x27, 0x28, 0x0D, c0, c1, c2, c3, 0x0A, 0x0D, 0x13, 0x26, 0x0E}`; `ct[0..7] = plain[0..7] ^ AES_128_ECB(key, block)[0..7]`.
- **Counter rules**: monotonic `1 .. UINT32_MAX - 1`, NV checkpoint stride `64` persisted before consumption (`+64` on boot/reconnect), `RF24_ERR_COUNTER_EXHAUSTED` at `UINT32_MAX`. Retries resend cached frame with same counter (prevents Unifying `24.11` lockout).

### 5. Pairing, Keep-Alive, Reconnect & Runner Invariants
- **Gate**: requires both compile-time `RF24_UNIFYING_PROTOCOL_CONFIRMED == 1` and runtime `pair_cfg.protocol_confirmed == true`.
- **Pairing bounds**: total timeout `30000 ms`, step timeout `2000 ms`, `16` polls/step, `10` consecutive no-ACKs (`STEP1_POLL..FINAL`). Fresh 4 B `dev_nonce` via `NRF_RNG` (`RF24_ERR_RNG_FAIL` on failure). NV bond is persisted **once before** transmitting Final (`0x4F`); storage failure aborts with 0 Final TX.
- **Unpair (`UART 0x04`)**: cancels pairing, sends all-keys-up, wipes `0x3D000..0x3DFFF`, writes clean unbonded record, goes idle.
- **Keep-alive tiers**: `110 ms` active (`100 ms` poll), `278 ms` after `30 s` idle (`250 ms` poll), `1200 ms` after `60 s` idle (`1100 ms` poll). Reports pull `next_ka_ms <= now + 40 ms` (key frames do not refresh receiver's `110 ms` timeout).
- **Outage & reconnect**: first `2 s` of loss uses key retries / `15 ms` keep-alive polls + 24-ch sweep (`~23 ms` with HFCLK held on); full reconnect (`0x51`/`0x4F` on `{addr[0..3], 0x00}` then `addr[0..4]`) runs on boot/mode-entry/wake or `> 2 s` loss with `200..5000 ms` backoff, stopping after `60 s` until next keypress. Buffered key-downs expire after `3 s`; dropped nonzero media sets `media_lost` to emit one usage-`0` release when link recovers.

### 6. `LEGACY` Receiver (`RECEIVER=old`, `Inference`, Untested on Hardware)
- Nordic ESB PTX, `1 Mbps`, `8-bit` CRC, fixed `8 B` payload `[mods, 0x00, k0..k5]` (unencrypted), address `C2:C2:C2:C2:C3` (pipe 0), channels `{20, 21, 23, 24, 26}` (start `26`), ARD `500 µs`, ARC `15`, no pairing, `legacy_send_media()` returns `RF24_ERR_UNSUPPORTED`.

### 7. Flash Map (`0x3D000..0x3EFFF` Guarded in `nrf51_hal.c`)
- `0x00000..0x1AFFF`: MBR + `S130 v2.0.1` (untouched).
- `0x1B000..0x1BFFF`: Radio loader (4 KB).
- `0x1C000..0x3BBFF`: Combined app (127 KB); `0x3BC00..0x3BFFF`: image record (1 KB).
- `0x3C000..0x3CFFF`: BLE 4-page bond store (untouched in 2.4G mode).
- `0x3D000..0x3DFFF`: RF24 mode/bond/checkpoint CRC-32 store (`18` append-only slots/page; page erase deferred to idle).
- `0x3E000..0x3EFFF`: Reserved RF24 counter journal; `0x3F000..0x3FFFF`: reserved tail.

### 8. Reference Attribution
Clean-room implementation built from public protocol documentation (Bastille Research MouseJack, NIST FIPS-197) and Nordic BSD/SoftDevice headers (`firmware/third_party/nrf51_s130/`); zero GPL code copied. See [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md).

</details>
