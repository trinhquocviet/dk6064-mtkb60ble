import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "scripts"))

import check_docs_sync


def test_c_like_comment_catches_preprocessor_and_block(tmp_path: pathlib.Path) -> None:
    bad_h = tmp_path / "bad.h"
    bad_h.write_text("#define X 1 // trailing\n#endif /* g */\n", encoding="utf-8")
    errs = check_docs_sync.check_c_like_comments(bad_h)
    assert len(errs) == 2

    bad_block = tmp_path / "blk.c"
    bad_block.write_text("int a = 1;\n/*\nmulti\n*/\n", encoding="utf-8")
    assert len(check_docs_sync.check_c_like_comments(bad_block)) == 3

    clean_h = tmp_path / "ok.h"
    clean_h.write_text('#define URL "https://example.org"\nint f(void);\n', encoding="utf-8")
    assert check_docs_sync.check_c_like_comments(clean_h) == []


def test_zero_comments_scans_nested_build_and_asm_mk(tmp_path: pathlib.Path) -> None:
    fw_src_build = tmp_path / "firmware" / "mtkb60ble" / "stm32" / "src" / "build"
    fw_src_build.mkdir(parents=True)
    (fw_src_build / "sneaky.c").write_text("int x = 1; // sneaky\n", encoding="utf-8")
    (tmp_path / "firmware" / "mtkb60ble" / "stm32" / "src" / "vec.S").write_text("/* asm */\n", encoding="utf-8")
    (tmp_path / "firmware" / "mtkb60ble" / "stm32" / "rules.mk").write_text("# comment\n", encoding="utf-8")
    (tmp_path / "scripts").mkdir()

    errs = check_docs_sync.check_zero_comments(tmp_path)
    assert any("sneaky.c" in e for e in errs)
    assert any("vec.S" in e for e in errs)
    assert any("rules.mk" in e for e in errs)


def test_similarity_scan_fails_closed_when_ref_missing(tmp_path: pathlib.Path) -> None:
    (tmp_path / "firmware" / "mtkb60ble" / "stm32" / "src").mkdir(parents=True)
    (tmp_path / "scripts").mkdir()
    hits, summary = check_docs_sync.run_similarity_scan(tmp_path)
    assert hits
    assert "ERROR" in summary


def test_canonical_parser_and_whole_word_symbol_sync(tmp_path: pathlib.Path) -> None:
    canon = tmp_path / "canonical.md"
    canon.write_text("## Canonical Numbers Table\n| Metric | Value |\n| --- | --- |\n| tiers | 5 |\n", encoding="utf-8")
    assert check_docs_sync.parse_canonical_numbers_table(canon) == {"tiers": "5"}

    (tmp_path / "docs" / "mtkb60ble" / "codebase").mkdir(parents=True)
    (tmp_path / "firmware" / "mtkb60ble" / "stm32" / "src").mkdir(parents=True)
    (tmp_path / "scripts").mkdir(parents=True)
    (tmp_path / "firmware" / "mtkb60ble" / "stm32" / "src" / "a.h").write_text(
        "void pack(void);\n#define MAGIC_TOK 1U\n",
        encoding="utf-8",
    )
    (tmp_path / "docs" / "mtkb60ble" / "codebase" / "a.md").write_text("Uses pack_uf2 only.\n", encoding="utf-8")
    (tmp_path / "docs" / "mtkb60ble" / "codebase" / "README.md").write_text("| a.h |\n", encoding="utf-8")

    errs = check_docs_sync.check_docs_sync(tmp_path)
    assert any("`pack`" in e for e in errs)
    assert any("`MAGIC_TOK`" in e for e in errs)


def test_nrf51_zero_comments_and_safety_lint(tmp_path: pathlib.Path) -> None:
    nrf_src = tmp_path / "firmware" / "mtkb60ble" / "nrf51" / "src"
    nrf_ld = tmp_path / "firmware" / "mtkb60ble" / "nrf51" / "ld"
    nrf_build = tmp_path / "firmware" / "mtkb60ble" / "nrf51" / "build"
    nrf_src.mkdir(parents=True)
    nrf_ld.mkdir(parents=True)
    nrf_build.mkdir(parents=True)
    (tmp_path / "scripts").mkdir()
    (tmp_path / "docs" / "mtkb60ble" / "plans").mkdir(parents=True)
    (tmp_path / "docs" / "mtkb60ble" / "plans" / "README.md").write_text(
        "## Canonical Numbers Table\n| Metric | Value |\n| --- | --- |\n| x | 1 |\n",
        encoding="utf-8",
    )

    (nrf_build / "ignored.c").write_text("// ignored\n", encoding="utf-8")
    (nrf_src / "bad.c").write_text("int ok = 1; // bad\n", encoding="utf-8")
    (nrf_ld / "x.ld").write_text("/* bad */\n", encoding="utf-8")
    (tmp_path / "firmware" / "mtkb60ble" / "nrf51" / "Makefile").write_text("# bad\n", encoding="utf-8")

    z_errs = check_docs_sync.check_zero_comments(tmp_path)
    assert any("bad.c" in e for e in z_errs)
    assert any("x.ld" in e for e in z_errs)
    assert any("Makefile" in e for e in z_errs)
    assert not any("ignored.c" in e for e in z_errs)

    (nrf_src / "unsafe.c").write_text(
        "NRF_POWER->SYSTEMOFF = 1;\n"
        "volatile uint32_t *p = (uint32_t *)0x40000500;\n"
        "NRF_MPU->DISABLEINDEBUG = 1;\n"
        "uint32_t src = NRF_CLOCK_LF_SRC_XTAL;\n",
        encoding="utf-8",
    )
    s_errs = check_docs_sync.check_canonical_and_privacy(tmp_path)
    assert any("SYSTEMOFF" in e for e in s_errs)
    assert sum("SYSTEMOFF" in e for e in s_errs) == 2
    assert any("DISABLEINDEBUG" in e for e in s_errs)
    assert any("NRF_CLOCK_LF_SRC_XTAL" in e for e in s_errs)
