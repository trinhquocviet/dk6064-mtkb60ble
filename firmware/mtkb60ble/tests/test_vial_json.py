#!/usr/bin/env python3
"""Checks MTKB60BLE Vial JSON source against vial_def.h and firmware constants.

Run: python3 -I tests/test_vial_json.py  (from firmware/mtkb60ble)
"""
import json
import lzma
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.abspath(os.path.join(HERE, '..'))
SRC = os.path.join(FW, 'vial', 'mtkb60ble.vial.json')
HDR = os.path.join(FW, 'src', 'protocol', 'vial_def.h')
USB = os.path.join(FW, 'src', 'protocol', 'usb_descriptors.c')
MAX_CUSTOM = 64  # Vial v6 QK_KB_0..63 (0x7E00..0x7E3F)
STOCK_SLOTS = ['BT_CH1', 'BT_CH2', 'BT_CH3', 'RF_24G', 'BT_UNPAIR', 'RSVD_05', 'SOFT_LOCK', 'BATT_Q']
EXPECTED_UID = [0x6C, 0xD9, 0xA6, 0x5A, 0xE8, 0xA3, 0x7A, 0x8C]


def fail(msg):
    print('FAIL: ' + msg)
    sys.exit(1)


def header_blob(text):
    body = text.split('vial_def_xz[VIAL_DEF_XZ_LEN] = {', 1)[1].split('};', 1)[0]
    return bytes(int(h, 16) for h in re.findall(r'0x([0-9A-Fa-f]{2})U', body))


def main():
    with open(SRC, encoding='utf-8') as f:
        src_text = f.read()
        d = json.loads(src_text)
    with open(HDR, encoding='utf-8') as f:
        hdr = f.read()
    with open(USB, encoding='utf-8') as f:
        usb = f.read()

    if 'RADIO_DFU' in src_text:
        fail('RADIO_DFU must not exist in mtkb60ble.vial.json')

    # 1. header == generated from source and UID matches 6cd9a65ae8a37a8c
    uid_m = re.search(r'VIAL_KEYBOARD_UID_BYTES\s*\{\s*([^}]+)\}', hdr)
    if not uid_m:
        fail('missing VIAL_KEYBOARD_UID_BYTES in vial_def.h')
    uid_bytes = [int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})U', uid_m.group(1))]
    if uid_bytes != EXPECTED_UID:
        fail('UID mismatch: %s != %s' % (uid_bytes, EXPECTED_UID))

    blob = header_blob(hdr)
    n = int(re.search(r'VIAL_DEF_XZ_LEN\s+(\d+)U', hdr).group(1))
    if n != len(blob):
        fail('VIAL_DEF_XZ_LEN %d != blob %d' % (n, len(blob)))
    raw = json.dumps(d, ensure_ascii=False, separators=(',', ':')).encode('utf-8')
    if lzma.decompress(blob) != raw:
        fail('vial_def.h stale: run make (scripts/gen_vial_def.py)')
    print('ok: header matches source (%d B XZ, UID 6cd9a65ae8a37a8c)' % len(blob))

    # 2. VID/PID vs firmware (board_mtkb60ble.h)
    if int(d['vendorId'], 16) != 0x1915 or int(d['productId'], 16) != 0x520B:
        fail('VID/PID in JSON: %s/%s' % (d['vendorId'], d['productId']))
    with open(os.path.join(FW, 'src', 'board_mtkb60ble.h'), encoding='utf-8') as f:
        board = f.read()
    if not re.search(r'#define\s+MTKB60BLE_USB_VID\s+0x1915U?\b', board):
        fail('MTKB60BLE_USB_VID is not 0x1915 in board_mtkb60ble.h')
    if not re.search(r'#define\s+MTKB60BLE_USB_PID\s+0x520BU?\b', board):
        fail('MTKB60BLE_USB_PID is not 0x520B in board_mtkb60ble.h')
    print('ok: VID/PID match firmware (1915:520B)')

    # 3. matrix geometry: every KLE key inside 5x15, unique per layout option
    rows, cols = d['matrix']['rows'], d['matrix']['cols']
    if (rows, cols) != (5, 15):
        fail('matrix %dx%d' % (rows, cols))
    seen_per_opt = {}
    for row in d['layouts']['keymap']:
        for item in row:
            if isinstance(item, str):
                parts = item.split('\n')
                rc = parts[0]
                r, c = (int(x) for x in rc.split(','))
                if not (0 <= r < rows and 0 <= c < cols):
                    fail('key %s out of matrix' % rc)
                opt = parts[3] if len(parts) > 3 else 'base'
                s = seen_per_opt.setdefault(opt, set())
                if rc in s:
                    fail('duplicate matrix key %s in layout option %s' % (rc, opt))
                s.add(rc)
    print('ok: all keys inside 5x15 and unique per layout option')

    # 4. layout options fit layout_options (u16)
    if len(d['layouts'].get('labels', [])) > 16:
        fail('too many layout options')
    print('ok: %d layout options' % len(d['layouts']['labels']))

    # 5. custom keycodes: count, unique names, order matches keymap.h
    ck = d.get('customKeycodes', [])
    if len(ck) > MAX_CUSTOM:
        fail('customKeycodes %d > %d' % (len(ck), MAX_CUSTOM))
    if [k['name'] for k in ck[:len(STOCK_SLOTS)]] != STOCK_SLOTS:
        fail('USER00..07 must keep stock slot order %s' % STOCK_SLOTS)
    print('ok: USER00..07 keep stock 0x7E00..0x7E07 order (slot 5 = disabled RADIO_DFU)')
    names = [k['name'] for k in ck]
    if len(set(names)) != len(names):
        fail('duplicate customKeycode names')
    with open(os.path.join(FW, 'src', 'keyboard', 'keymap.h'), encoding='utf-8') as f:
        kh = f.read()
    if 'RADIO_DFU' in kh:
        fail('RADIO_DFU must not exist in keymap.h')
    fw = {int(i): n for n, i in re.findall(r'#define\s+KC_USER_(\w+)\s+KC_USER\((\d+)\)', kh)}
    fw_count = int(re.search(r'#define\s+KC_USER_COUNT\s+(\d+)U', kh).group(1))
    if len(ck) != fw_count or sorted(fw) != list(range(fw_count)):
        fail('customKeycodes %d vs firmware KC_USER_COUNT %d / macros %s' % (len(ck), fw_count, sorted(fw)))
    for i, k in enumerate(ck):
        if fw[i] != k['name']:
            fail('USER%02d order mismatch: JSON %s vs firmware KC_USER_%s' % (i, k['name'], fw[i]))
        if k.get('shortName', '').count('\n') > 1:
            fail('%s shortName > 2 lines' % k['name'])
    print('ok: %d customKeycodes match firmware order (USER00..USER%02d)' % (len(ck), len(ck) - 1))

    if d.get('lighting') != 'none':
        fail('lighting must be none (PA7 unpopulated)')

    if not re.search(r'0x2AU, 0xFFU, 0x02U', usb):
        fail('consumer Usage Maximum not 0x02FF')
    print('ok: consumer usage max 0x02FF')

    # 6. VIA V3 definition matches regenerated output, has no lighting, keycodes=[]
    via_v3_path = os.path.join(FW, 'via', 'mtkb60ble.via-v3.json')
    if not os.path.isfile(via_v3_path):
        fail('missing via/mtkb60ble.via-v3.json')
    with open(via_v3_path, encoding='utf-8') as f:
        via_v3 = json.load(f)
    sys.path.insert(0, os.path.abspath(os.path.join(FW, '..', '..', 'scripts')))
    import gen_via_def
    expected_v3 = gen_via_def.build_via_definition(d, 'v3')
    if via_v3 != expected_v3:
        fail('via/mtkb60ble.via-v3.json stale: run scripts/gen_via_def.py --format v3')
    if 'lighting' in via_v3:
        fail('via/mtkb60ble.via-v3.json must not contain lighting')
    if via_v3.get('keycodes') != []:
        fail('via/mtkb60ble.via-v3.json must set keycodes=[] when lighting is none')
    if not set(via_v3.keys()).issubset(set(gen_via_def.V3_FIELDS)):
        fail('via/mtkb60ble.via-v3.json has disallowed fields')
    print('ok: via/mtkb60ble.via-v3.json matches source (no lighting, keycodes=[])')

    # 7. version.h matches changelog.md newest heading and README.md MTKB60BLE row
    ver_h_path = os.path.join(FW, 'src', 'version.h')
    with open(ver_h_path, encoding='utf-8') as f:
        ver_h = f.read()
    fw_ver = re.search(r'#define\s+FW_VERSION_STRING\s+"([^"]+)"', ver_h).group(1)
    repo_root = os.path.abspath(os.path.join(FW, '..', '..'))
    with open(os.path.join(repo_root, 'docs', 'mtkb60ble', 'changelog.md'), encoding='utf-8') as f:
        changelog = f.read()
    first_ver = re.search(r'^##\s+([0-9]+\.[0-9]+\.[0-9]+_cfw)\b', changelog, re.M)
    if not first_ver or first_ver.group(1) != fw_ver:
        fail('changelog.md newest heading (%s) != version.h (%s)' % (first_ver.group(1) if first_ver else None, fw_ver))
    with open(os.path.join(repo_root, 'README.md'), encoding='utf-8') as f:
        readme = f.read()
    row = re.search(r'^\|\s*MTKB60BLE\s*\|\s*\*\*([^|*]+)\*\*\s*\|', readme, re.M)
    if not row or row.group(1).strip() != fw_ver:
        fail('README.md MTKB60BLE version (%s) != version.h (%s)' % (row.group(1) if row else None, fw_ver))
    print('ok: version.h (%s) matches changelog.md & README.md' % fw_ver)

    # 8. Firmware keymap.h ranges match VIA v13 / Vial v6 numbering
    expected_v13 = {
        'KC_MISSION_CTRL': 0x00C1,
        'KC_LAUNCHPAD': 0x00C2,
        'QK_MODS_MIN': 0x0100,
        'QK_MODS_MAX': 0x1FFF,
        'QK_MOD_TAP_MIN': 0x2000,
        'QK_MOD_TAP_MAX': 0x3FFF,
        'QK_LAYER_TAP_MIN': 0x4000,
        'QK_LAYER_TAP_MAX': 0x4FFF,
        'QK_TO_MIN': 0x5200,
        'QK_TO_MAX': 0x521F,
        'QK_MO_MIN': 0x5220,
        'QK_MO_MAX': 0x523F,
        'QK_DEF_LAYER_MIN': 0x5240,
        'QK_DEF_LAYER_MAX': 0x525F,
        'QK_TG_MIN': 0x5260,
        'QK_TG_MAX': 0x527F,
        'QK_BOOT': 0x7C00,
        'QK_CLEAR_EEPROM': 0x7C03,
        'QK_USER_MIN': 0x7E00,
        'QK_USER_MAX': 0x7E3F,
    }
    for macro, exp_val in expected_v13.items():
        m = re.search(r'#define\s+%s\s+0x([0-9A-Fa-f]+)U?' % macro, kh)
        if not m or int(m.group(1), 16) != exp_val:
            fail('VIA v13 keycode mismatch for %s: expected 0x%04X' % (macro, exp_val))
    print('ok: keymap.h ranges match VIA v13 / Vial v6 numbering')

    print('ALL MTKB60BLE VIAL JSON TESTS PASSED')


if __name__ == '__main__':
    main()
