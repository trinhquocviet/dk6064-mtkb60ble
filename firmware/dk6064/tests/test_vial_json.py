#!/usr/bin/env python3
"""Checks the Vial JSON source against the generated header and firmware constants.

Run: python3 -I tests/test_vial_json.py  (from firmware/dk6064)
"""
import json
import lzma
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.abspath(os.path.join(HERE, '..'))
SRC = os.path.join(FW, 'vial', 'dk6064.vial.json')
HDR = os.path.join(FW, 'src', 'protocol', 'vial_def.h')
USB = os.path.join(FW, 'src', 'protocol', 'usb_descriptors.c')
MAX_CUSTOM = 17  # firmware dispatch covers USER00..USER16 (Vial has 64 slots)


def fail(msg):
    print('FAIL: ' + msg)
    sys.exit(1)


def header_blob(text):
    body = text.split('vial_def_xz[VIAL_DEF_XZ_LEN] = {', 1)[1].split('};', 1)[0]
    return bytes(int(h, 16) for h in re.findall(r'0x([0-9A-Fa-f]{2})U', body))


def main():
    with open(SRC, encoding='utf-8') as f:
        d = json.load(f)
    with open(HDR, encoding='utf-8') as f:
        hdr = f.read()
    with open(USB, encoding='utf-8') as f:
        usb = f.read()

    # 1. header == generated from source
    blob = header_blob(hdr)
    n = int(re.search(r'VIAL_DEF_XZ_LEN\s+(\d+)U', hdr).group(1))
    if n != len(blob):
        fail('VIAL_DEF_XZ_LEN %d != blob %d' % (n, len(blob)))
    raw = json.dumps(d, ensure_ascii=False, separators=(',', ':')).encode('utf-8')
    if lzma.decompress(blob) != raw:
        fail('vial_def.h stale: run make (scripts/gen_vial_def.py)')
    print('ok: header matches source (%d B XZ)' % len(blob))

    # 2. VID/PID vs firmware (board_dk6064.h)
    if int(d['vendorId'], 16) != 0x45D4 or int(d['productId'], 16) != 0x0111:
        fail('VID/PID in JSON: %s/%s' % (d['vendorId'], d['productId']))
    with open(os.path.join(FW, 'src', 'board_dk6064.h'), encoding='utf-8') as f:
        board = f.read()
    if not re.search(r'#define\s+DK6064_USB_PID\s+0x0111U?\b', board):
        fail('DK6064_USB_PID is not 0x0111 in board_dk6064.h')
    print('ok: VID/PID match firmware')

    # 3. matrix geometry: every KLE key inside 5x15, unique per option
    rows, cols = d['matrix']['rows'], d['matrix']['cols']
    if (rows, cols) != (5, 15):
        fail('matrix %dx%d' % (rows, cols))
    seen_per_opt = {}
    for ri, row in enumerate(d['layouts']['keymap']):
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

    # 4. layout options fit layout_options (u16) and labels match
    if len(d['layouts'].get('labels', [])) > 16:
        fail('too many layout options')
    print('ok: %d layout options' % len(d['layouts']['labels']))

    # 5. custom keycodes: count, unique names, consumer max covers Mac usages
    ck = d.get('customKeycodes', [])
    if len(ck) > MAX_CUSTOM:
        fail('customKeycodes %d > %d' % (len(ck), MAX_CUSTOM))
    names = [k['name'] for k in ck]
    if len(set(names)) != len(names):
        fail('duplicate customKeycode names')
    with open(os.path.join(FW, 'src', 'keyboard', 'keymap.h'), encoding='utf-8') as f:
        kh = f.read()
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
        fail('lighting must be none (no backlight implementation)')

    if not re.search(r'0x2AU, 0xFFU, 0x02U', usb):
        fail('consumer Usage Maximum not 0x02FF')
    print('ok: consumer usage max 0x02FF')

    # 6. VIA V3 definition matches regenerated output, has no lighting, and V2 is removed
    via_v2_path = os.path.join(FW, 'via', 'dk6064.via-v2.json')
    if os.path.exists(via_v2_path):
        fail('via/dk6064.via-v2.json must be removed in 1.0.0_cfw (Vial 6)')
    via_v3_path = os.path.join(FW, 'via', 'dk6064.via-v3.json')
    if not os.path.isfile(via_v3_path):
        fail('missing via/dk6064.via-v3.json')
    with open(via_v3_path, encoding='utf-8') as f:
        via_v3 = json.load(f)
    sys.path.insert(0, os.path.abspath(os.path.join(FW, '..', '..', 'scripts')))
    import gen_via_def
    expected_v3 = gen_via_def.build_via_definition(d, 'v3')
    if via_v3 != expected_v3:
        fail('via/dk6064.via-v3.json stale: run scripts/gen_via_def.py --format v3')
    if 'lighting' in via_v3:
        fail('via/dk6064.via-v3.json must not contain lighting')
    if not set(via_v3.keys()).issubset(set(gen_via_def.V3_FIELDS)):
        fail('via/dk6064.via-v3.json has disallowed fields')
    print('ok: via/dk6064.via-v3.json matches source (no lighting, V2 removed)')

    # 7. version.h matches changelog.md newest heading and README.md DK6064 row
    ver_h_path = os.path.join(FW, 'src', 'version.h')
    with open(ver_h_path, encoding='utf-8') as f:
        ver_h = f.read()
    fw_ver = re.search(r'#define\s+FW_VERSION_STRING\s+"([^"]+)"', ver_h).group(1)
    repo_root = os.path.abspath(os.path.join(FW, '..', '..'))
    with open(os.path.join(repo_root, 'docs', 'dk6064', 'changelog.md'), encoding='utf-8') as f:
        changelog = f.read()
    first_ver = re.search(r'^##\s+([0-9]+\.[0-9]+\.[0-9]+_cfw)\b', changelog, re.M)
    if not first_ver or first_ver.group(1) != fw_ver:
        fail('changelog.md newest heading (%s) != version.h (%s)' % (first_ver.group(1) if first_ver else None, fw_ver))
    with open(os.path.join(repo_root, 'README.md'), encoding='utf-8') as f:
        readme = f.read()
    row = re.search(r'^\|\s*DK6064\s*\|\s*\*\*([^|*]+)\*\*\s*\|', readme, re.M)
    if not row or row.group(1).strip() != fw_ver:
        fail('README.md DK6064 version (%s) != version.h (%s)' % (row.group(1) if row else None, fw_ver))
    print('ok: version.h (%s) matches changelog.md & README.md' % fw_ver)

    # 8. Firmware keymap.h ranges match VIA v13 (v13.ts == v12.ts == Vial v6 numbering)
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

    print('ALL VIAL JSON TESTS PASSED')


if __name__ == '__main__':
    main()
