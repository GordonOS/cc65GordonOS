#!/usr/bin/env python3
"""Test cc65 --gos-peephole target peepholes and helper result tracking (GordonOS fork)."""

import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos" / "peephole"
CC65 = ROOT / "bin" / ("cc65.exe" if (ROOT / "bin" / "cc65.exe").exists() else "cc65")

SOURCE = """\
static int one (int x) { return x + 1; }
static int addc (unsigned char a, unsigned char b) { return a + b; }
void ext (unsigned char c);
void h (unsigned char *p) { *p = 0; }
void k (unsigned char c) { if (c) ext (c); }
int main (void) { return one (2) + addc (3, 4); }
"""


def compile_text(tag, extra):
    src = WORK / "peep.c"
    out = WORK / (tag + ".s")
    r = subprocess.run([str(CC65), "-t", "gos", "-O", "-Oi", "-Os", "-Or",
                        "--register-space", "16", "-o", str(out)] + extra + [str(src)],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True)
    if r.returncode != 0:
        raise SystemExit("compile failed (%s): %s%s" % (tag, r.stdout, r.stderr))
    return out.read_text(encoding="ascii")


def block(text, name):
    m = re.search(r"^\.proc\t_%s:.*?^\.endproc" % re.escape(name), text, re.M | re.S)
    return m.group(0) if m else ""


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    (WORK / "peep.c").write_text(SOURCE, encoding="ascii", newline="\n")
    base = compile_text("base", ["--gos-stack-opt"])
    opt = compile_text("opt", ["--gos-stack-opt", "--gos-peephole"])
    peeponly = compile_text("peeponly", ["--gos-peephole"])

    one_base = block(base, "one")
    one_opt = block(opt, "one")
    addc_base = block(base, "addc")
    addc_opt = block(opt, "addc")
    h_base = block(base, "h")
    h_opt = block(opt, "h")
    h_peep = block(peeponly, "h")
    k_base = block(base, "k")
    k_opt = block(opt, "k")

    checks = [
        ("default keeps the stack-opt flag reload before the add",
         "jsr     pushax\n\tora     #$00\n\tclc" in one_base),
        ("--gos-peephole drops the dead ora #$00 before the add",
         "ora     #$00" not in one_opt and "jsr     pushax\n\tclc" in one_opt),
        ("--gos-peephole keeps ora #$00 when the following branch uses its flags",
         "jsr     pusha\n\tora     #$00\n\tbeq" in k_base and
         "jsr     pusha\n\tora     #$00\n\tbeq" in k_opt),
        ("pusha/pushax result tracking turns ldy #$01 after pusha into iny",
         "ldy     #$01" in addc_base and "iny" in addc_opt and
         "ldy     #$01" not in addc_opt),
        ("helper tracking works with --gos-peephole alone",
         "ldy     #$01" in h_base and "iny" in h_peep and
         "ldy     #$01" not in h_peep),
        ("--gos-peephole shortens the pointer parameter load after pushax",
         "ldy     #$01" in h_base and "iny" in h_opt and
         "ldy     #$01" not in h_opt),
        ("--gos-peephole reduces code size",
         len(opt) < len(base)),
    ]
    fails = 0
    for name, ok in checks:
        print(("ok   " if ok else "FAIL ") + name)
        if not ok:
            fails += 1
    print("%d checks, %d failed" % (len(checks), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
