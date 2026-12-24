#!/usr/bin/env python3
"""Test cc65 --gos-stack-opt fastcall reload elimination (GordonOS fork)."""

import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos" / "stackopt"
CC65 = ROOT / "bin" / ("cc65.exe" if (ROOT / "bin" / "cc65.exe").exists() else "cc65")

SOURCE = """\
static int one (int x) { return x + 1; }
static int addc (unsigned char a, unsigned char b) { return a + b; }
int main (void) { return one (2) + addc (3, 4); }
"""


def compile(tag, extra):
    src = WORK / "stack.c"
    out = WORK / (tag + ".s")
    r = subprocess.run([str(CC65), "-t", "gos", "-O", "-Oi", "-Os", "-Or",
                        "--register-space", "16", "-o", str(out)] + extra + [str(src)],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True)
    if r.returncode != 0:
        raise SystemExit("compile failed (%s): %s%s" % (tag, r.stdout, r.stderr))
    return out.read_text(encoding="ascii")


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    (WORK / "stack.c").write_text(SOURCE, encoding="ascii", newline="\n")
    base = compile("base", [])
    opt = compile("opt", ["--gos-stack-opt"])
    checks = [
        ("default keeps the long fastcall parameter reload",
         "ldy     #$01\n\tlda     (c_sp),y\n\ttax\n\tdey\n\tlda     (c_sp),y" in base),
        ("--gos-stack-opt shortens word/char parameter reloads",
         opt.count("ora     #$00") > base.count("ora     #$00") and
         "ldy     #$00\n\tlda     (c_sp),y" not in opt),
        ("--gos-stack-opt keeps pusha/pushax setup", "jsr     pusha" in opt and
         "jsr     pushax" in opt),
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
