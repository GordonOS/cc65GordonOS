#!/usr/bin/env python3
"""Check that lib/gos.lib is the owned GordonOS target library.

* required compiler/runtime/stdlib members are present;
* cc65 target-driver members (conio/dbg/em/joystick/mouse/serial/tgi) are not;
* prints the member count and archive size for the step 11 record.
"""

import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
LIB = ROOT / "lib" / "gos.lib"
AR65 = ROOT / "bin" / ("ar65.exe" if (ROOT / "bin" / "ar65.exe").exists() else "ar65")

REQUIRED = {
    "crt0.o", "ctype.o", "zeropage.o", "sp-compat.o", "zerobss.o",
    "pushax.o", "incsp2.o", "add.o", "sub.o", "mul.o", "mul8.o", "icmp.o",
    "strcpy.o", "strlen.o", "memcpy.o", "printf.o", "malloc.o", "free.o",
}

FORBIDDEN_NAMES = {
    "_cursor.o", "cgets.o", "cprintf.o", "cputhex.o", "cputs.o", "cscanf.o",
    "cursor.o", "scrsize.o", "vcprintf.o", "vcscanf.o", "tgi_colors.o",
}
FORBIDDEN_PREFIXES = ("tgi_", "mouse_", "joy_", "ser_", "em_", "em-", "dbg")


def main():
    if not LIB.exists():
        raise SystemExit("check-lib: %s is missing (run make lib first)" % LIB)
    r = subprocess.run([str(AR65), "t", str(LIB)], stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, universal_newlines=True)
    if r.returncode != 0:
        raise SystemExit("check-lib: ar65 failed:\n%s%s" % (r.stdout, r.stderr))
    members = [line.strip() for line in r.stdout.splitlines() if line.strip()]
    present = set(members)
    missing = sorted(REQUIRED - present)
    forbidden = sorted(m for m in present
                       if m in FORBIDDEN_NAMES or m.startswith(FORBIDDEN_PREFIXES))
    print("gos.lib: %d members, %d bytes" % (len(members), LIB.stat().st_size))
    if missing:
        print("check-lib: missing required members: %s" % ", ".join(missing))
    if forbidden:
        print("check-lib: target-driver members present: %s" % ", ".join(forbidden))
    if missing or forbidden:
        return 1
    print("check-lib: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
