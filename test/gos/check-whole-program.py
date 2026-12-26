#!/usr/bin/env python3
"""Test cc65 --whole-program dead static data elimination (GordonOS fork)."""

import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos" / "wp"
CC65 = ROOT / "bin" / ("cc65.exe" if (ROOT / "bin" / "cc65.exe").exists() else "cc65")

SOURCE = """\
#include <stdio.h>
static unsigned char dead_buf[64];
static const char dead_str[] = "never referenced";
static unsigned int used_data = 7;
static unsigned int dead_func (unsigned int x)
{
    return x * 37u + 11u;
}
static unsigned int used_func (unsigned int x)
{
    return x + 1u;
}
int main (void)
{
    printf ("wp %u\\n", used_data + used_func (2));
    return 0;
}
"""


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    src = WORK / "whole.c"
    src.write_text(SOURCE, encoding="ascii", newline="\n")
    fails = 0
    for tag, extra in (("default", []), ("whole", ["--whole-program"])):
        out = WORK / (tag + ".s")
        r = subprocess.run([str(CC65), "-t", "gos", "-O", "-Os", "-o", str(out)] + extra
                           + [str(src)], stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, universal_newlines=True)
        if r.returncode != 0:
            print("FAIL %s compile failed: %s%s" % (tag, r.stdout, r.stderr))
            return 1
    default = (WORK / "default.s").read_text(encoding="ascii")
    whole = (WORK / "whole.s").read_text(encoding="ascii")
    checks = [
        ("default emits dead static data", "_dead_buf" in default and "_dead_str" in default),
        ("whole-program drops dead static BSS and RODATA",
         "_dead_buf" not in whole and "_dead_str" not in whole),
        ("whole-program keeps referenced static data", "_used_data" in whole),
        ("whole-program keeps main", "_main" in whole),
        ("dead static function is not emitted",
         "_dead_func" not in default and "_dead_func" not in whole),
        ("used static function is kept", "_used_func" in whole),
    ]
    for name, ok in checks:
        print(("ok   " if ok else "FAIL ") + name)
        if not ok:
            fails += 1
    print("%d checks, %d failed" % (len(checks), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
