#!/usr/bin/env python3
"""Negative and contract tests for ld65's GOS output format.

Run from anywhere: python3 test/gos/run.py
Uses bin/ca65 and bin/ld65 (or PATH) and cfg/gos.cfg.
"""

import pathlib
import shutil
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos"


def tool(name):
    for cand in (ROOT / "bin" / (name + ".exe"), ROOT / "bin" / name):
        if cand.exists():
            return str(cand)
    return name


def run(args):
    return subprocess.run(args, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, universal_newlines=True)


def link_args(out, extra):
    name = "test"
    args = [tool("ld65"), "-t", "gos", "-o", str(out),
            "-D", "__GOS_HDR_FLAGS__=$01",
            "-D", "__GOS_HDR_ABI__=$01",
            "-D", "__GOS_HDR_NAME_LEN__=%d" % len(name)]
    for i, ch in enumerate(name):
        code = ord(ch) - ord("a") + 1 if "a" <= ch <= "z" else ord(ch)
        args += ["-D", "__GOS_HDR_NAME%d__=$%02X" % (i, code)]
    return args + extra


def assemble(name, source):
    src = WORK / (name + ".s")
    obj = WORK / (name + ".o")
    src.write_text(source, encoding="ascii", newline="\n")
    r = run([tool("ca65"), "-t", "gos", "-o", str(obj), str(src)])
    if r.returncode != 0:
        raise SystemExit("ca65 failed for %s:\n%s%s" % (name, r.stdout, r.stderr))
    return obj


def build(name, source, link_extra=()):
    obj = assemble(name, source)
    out = WORK / (name + ".bin")
    r = run(link_args(out, list(link_extra)) + [str(obj)])
    return r, out


def parse_go(blob):
    assert blob[:2] == b"GO", "missing GO magic"
    code_size = struct.unpack_from("<H", blob, 5)[0]
    name_len = blob[13]
    trailer = 14 + name_len
    fixup_count = struct.unpack_from("<H", blob, trailer)[0]
    fixup_offs = struct.unpack_from("<H", blob, trailer + 2)[0]
    assert fixup_offs == 256 + code_size, "bad fixup offset"
    assert len(blob) == fixup_offs + 2 * fixup_count + 2, "bad length"
    assert blob[-2:] == b"\xff\xff", "missing sentinel"
    fixups = [struct.unpack_from("<H", blob, fixup_offs + 2 * i)[0]
              for i in range(fixup_count)]
    body = blob[256:256 + code_size]
    return code_size, fixups, body


def main():
    fails = 0
    checks = 0

    def check(name, cond, detail=""):
        nonlocal fails, checks
        checks += 1
        print(("ok   " if cond else "FAIL ") + name + ("" if cond else "  -- " + detail))
        if not cond:
            fails += 1

    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)

    # A movable label produces exactly one fixup (its address high byte);
    # a fixed absolute linker symbol and a literal address produce none.
    source = ("\n".join([
        '.segment "CODE"',
        '.import __FIXED__',
        '.export start',
        'start:',
        '    lda __FIXED__',
        '    lda data',
        '    lda $1234',
        '    rts',
        'data:',
        '    .byte $42',
        '',
    ]))
    r, out = build("fixed", source, ["-D", "__FIXED__=$1234"])
    check("fixed/movable link succeeds", r.returncode == 0, r.stdout + r.stderr)
    if r.returncode == 0:
        blob = out.read_bytes()
        code_size, fixups, body = parse_go(blob)
        check("fixed symbol and literal add no fixups",
              body == bytes([0xAD, 0x34, 0x12, 0xAD, 0x0A, 0x51, 0xAD, 0x34, 0x12,
                             0x60, 0x42]) and fixups == [5],
              "body=%s fixups=%s" % (body.hex(), fixups))

    # Movable word produces a fixup on the high byte only, not the low byte.
    source = ("\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    .word data',
        'data:',
        '    .byte $00',
        '',
    ]))
    r, out = build("word", source)
    check("movable .word link succeeds", r.returncode == 0, r.stdout + r.stderr)
    if r.returncode == 0:
        _, fixups, body = parse_go(out.read_bytes())
        check("movable .word records the high byte only",
              fixups == [1] and body[:3] == bytes([0x02, 0x51, 0x00]),
              "fixups=%s body=%s" % (fixups, body.hex()))

    # Negative: an expression whose byte moves by two pages at once.
    r, out = build("scaled", "\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    .word start * 2',
        '',
    ]))
    text = r.stdout + r.stderr
    check("a byte moving by two pages is refused",
          r.returncode != 0 and "not position independent" in text, text)

    # Header layout: the 24-bit libMask occupies +10..+12 and name_len is +13.
    r, out = build("mask24", "\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    rts',
        '',
    ]), ["-D", "__GOS_HDR_LIBMASK__=$ABCDEF"])
    if r.returncode == 0:
        blob = out.read_bytes()
        check("24-bit libMask is written at +10..+12 and name_len at +13",
              blob[10:13] == bytes([0xEF, 0xCD, 0xAB]) and blob[13] == 4,
              "mask=%s namelen=%d" % (blob[10:13].hex(), blob[13]))
    else:
        check("24-bit libMask link succeeds", False, r.stdout + r.stderr)

    # Negative: an expression whose low byte moves by a non-page delta.
    r, out = build("lowbyte", "\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    .word start / 2',
        '',
    ]))
    text = r.stdout + r.stderr
    check("a non-high-byte expression is refused",
          r.returncode != 0 and "not position independent" in text, text)

    # Negative: a byte that moves by one page but not by two.
    r, out = build("half", "\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    .word (start >> 8) / 2',
        '',
    ]))
    text = r.stdout + r.stderr
    check("a byte moving by 1 but not 2 pages is refused",
          r.returncode != 0 and "moves by 1 but not 2 pages" in text, text)

    # Negative: missing required header metadata.
    obj = assemble("meta", "\n".join([
        '.segment "CODE"',
        '.export start',
        'start:',
        '    rts',
        '',
    ]))
    out = WORK / "meta.bin"
    r = run([tool("ld65"), "-t", "gos", "-o", str(out), str(obj)])
    text = r.stdout + r.stderr
    check("missing header metadata is refused",
          r.returncode != 0 and "missing linker symbol" in text, text)

    print("%d checks, %d failed" % (checks, fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
