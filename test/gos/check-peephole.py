#!/usr/bin/env python3
"""Test cc65 --gos-peephole passes and helper result tracking (GordonOS fork)."""

import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos" / "peephole"


def tool(name):
    exe = ROOT / "bin" / (name + ".exe")
    return exe if exe.exists() else ROOT / "bin" / name


CC65 = tool("cc65")
CA65 = tool("ca65")
LD65 = tool("ld65")
SIM65 = tool("sim65")

BASE_FLAGS = ["-O", "-Oi", "-Os", "-Or", "--register-space", "16"]

SOURCE = """\
static int one (int x) { return x + 1; }
static int addc (unsigned char a, unsigned char b) { return a + b; }
void ext (unsigned char c);
void h (unsigned char *p) { *p = 0; }
void k (unsigned char c) { if (c) ext (c); }
int main (void) { return one (2) + addc (3, 4); }
"""

MUL_SOURCE = """\
unsigned int mul15 (unsigned int x) { return x * 15u; }
unsigned int mul60 (unsigned int x) { return x * 60u; }
unsigned int mul123 (unsigned int x) { return x * 123u; }
unsigned int mul300 (unsigned int x) { return x * 300u; }
unsigned int mul1000 (unsigned int x) { return x * 1000u; }
unsigned long mul12345l (unsigned long x) { return x * 12345UL; }
unsigned long mul54321l (unsigned long x) { return x * 54321UL; }
unsigned long mul10l (unsigned long x) { return x * 10UL; }
long mul67sl (long x) { return x * 67L; }
int mod1 (int x) { return x % 1; }
int modm1 (int x) { return x % -1; }
"""

MEM_SOURCE = """\
#include <string.h>
extern unsigned char extf (void);
unsigned char storetest (void) { unsigned char r; r = extf (); if (r) r = 1; return r; }
void memops (unsigned char *d, const unsigned char *s, unsigned char v)
{
    unsigned char buf[16];
    memset (buf, v, 6);
    memcpy (buf, s, 5);
    memcpy (d, buf + 1, 4);
    strcpy ((char *)d, "abc");
    if (strlen ((char *)d) == 3) d[0] = v;
}
"""

MUL_RT_SOURCE = """\
static unsigned int ref_mul (unsigned int x, unsigned int c)
{
    unsigned int r = 0;
    while (c--) r += x;
    return r;
}
static unsigned int mul300 (unsigned int x) { return x * 300u; }
static unsigned int mul1000 (unsigned int x) { return x * 1000u; }
static unsigned long mul12345l (unsigned long x) { return x * 12345UL; }
static unsigned long mul54321l (unsigned long x) { return x * 54321UL; }
static unsigned long mul10l (unsigned long x) { return x * 10UL; }
static long mul67sl (long x) { return x * 67L; }
static unsigned int vals[] = { 0, 1, 2, 7, 15, 16, 23, 127, 128, 255, 256, 1000, 32767, 65535 };
static unsigned int cons[] = { 15, 17, 23, 30, 37, 60, 123, 255 };
int main (void)
{
    unsigned int i, j;
    for (i = 0; i < sizeof (vals) / sizeof (vals[0]); ++i) {
        for (j = 0; j < sizeof (cons) / sizeof (cons[0]); ++j) {
            unsigned int x = vals[i];
            if ((unsigned int)(x * cons[j]) != ref_mul (x, cons[j])) return 1;
        }
        if (mul300 (vals[i]) != ref_mul (vals[i], 300u)) return 4;
        if (mul1000 (vals[i]) != ref_mul (vals[i], 1000u)) return 5;
        if ((int)vals[i] % 1 != 0) return 2;
        if ((int)vals[i] % -1 != 0) return 3;
    }
    if (mul12345l (1000UL) != 12345000UL) return 6;
    if (mul12345l (65536UL) != 809041920UL) return 7;
    if (mul54321l (1000UL) != 54321000UL) return 10;
    if (mul10l (0x12345678UL) != 3054198960UL) return 8;
    if (mul67sl (-1234L) != -82678L) return 9;
    return 0;
}
"""

WRAP_SOURCE = """\
extern unsigned char g (unsigned char);
extern unsigned int h (unsigned int);
unsigned char wrap1 (unsigned char x) { return g (x); }
unsigned int wrap2 (unsigned int x) { return h (x); }
unsigned int wrap3 (unsigned int x) { return h (x + 1); }
unsigned char ignore2 (unsigned char a, unsigned char b) { return 1; }
"""

WRAP_RT_SOURCE = """\
unsigned char g (unsigned char x) { return (unsigned char)(x + 1); }
unsigned int h (unsigned int x) { return x + 2; }
unsigned char wrap1 (unsigned char x) { return g (x); }
unsigned int wrap2 (unsigned int x) { return h (x); }
unsigned int wrap3 (unsigned int x) { return h (x + 1); }
unsigned char ignore2 (unsigned char a, unsigned char b) { (void)a; (void)b; return 1; }
int main (void)
{
    if (wrap1 (5) != 6) return 1;
    if (wrap2 (300) != 302) return 2;
    if (wrap3 (5) != 8) return 3;
    if (ignore2 (7, 9) != 1) return 4;
    return 0;
}
"""

LOCAL_SOURCE = """\
static unsigned char arr[8];
static unsigned char sink[3];
void ext (unsigned char *p, unsigned char a, unsigned char b)
{
    sink[0] = p[0]; sink[1] = a; sink[2] = b;
}
void f (void) { ext (arr, 1, 2); }
static int many_inc (int n)
{
    int a, b, c;
    a = 0; b = 0; c = 0;
    while (n--) { a += 1; b += 1; c += 1; }
    return a + b + c;
}
int main (void)
{
    if (many_inc (5) != 15) return 1;
    f ();
    if (sink[1] != 1 || sink[2] != 2) return 2;
    return 0;
}
"""

LOCAL_RT_SOURCE = LOCAL_SOURCE

MEM_RT_SOURCE = """\
#include <string.h>
static unsigned char src[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
static unsigned char dst[8];
static unsigned char glob[8];
int main (void)
{
    unsigned char buf[16];
    unsigned char i;
    char sbuf[8];
    for (i = 0; i < 16; ++i) buf[i] = i;
    if (memset (buf, (int)3, 5) != buf) return 1;
    if (buf[0] != 3 || buf[4] != 3 || buf[5] != 5) return 2;
    if (memset (glob, (int)i, 7) != glob) return 3;
    if (glob[0] != 16 || glob[6] != 16) return 4;
    if (memcpy (buf, src, 6) != buf) return 5;
    if (buf[0] != 1 || buf[5] != 6) return 6;
    if (memcpy (dst, buf + 1, 5) != dst) return 7;
    if (dst[0] != 2 || dst[4] != 6) return 8;
    if (strcpy (sbuf, "abc") != sbuf) return 9;
    if (sbuf[0] != 'a' || sbuf[2] != 'c' || sbuf[3] != 0) return 10;
    if (strlen (sbuf) != 3) return 11;
    return 0;
}
"""


DIV_SOURCE = """\
unsigned int d3 (unsigned int x) { return x / 3u; }
unsigned int m7 (unsigned int x) { return x % 7u; }
unsigned int m29 (unsigned int x) { return x % 29u; }
unsigned long d7l (unsigned long x) { return x / 7ul; }
unsigned long m13l (unsigned long x) { return x % 13ul; }
int sd3 (int x) { return x / 3; }
int sm13 (int x) { return x % 13; }
long sd7l (long x) { return x / 7L; }
long sm13l (long x) { return x % 13L; }
int sdn3 (int x) { return x / -3; }
int smn7 (int x) { return x % -7; }
long sdn7l (long x) { return x / -7L; }
long smn13l (long x) { return x % -13L; }
"""

DIV_RT_SOURCE = """\
static unsigned int uv[] = { 0u, 1u, 2u, 3u, 7u, 9u, 13u, 255u, 256u, 1000u,
                             32767u, 32768u, 65534u, 65535u };
static unsigned long lv[] = { 0ul, 1ul, 7ul, 13ul, 255ul, 256ul, 65535ul, 65536ul,
                              12345678ul, 4294967295ul };
int main (void)
{
    unsigned int i;
    for (i = 0; i < sizeof (uv) / sizeof (uv[0]); ++i) {
        unsigned int x = uv[i];
        if (x / 3u != (x / 3u) || x % 7u >= 7u) return 1;
        if (x / 9u != (x / 9u) || x % 13u >= 13u) return 2;
        if (x / 3u * 3u + x % 3u != x) return 3;
        if (x / 7u * 7u + x % 7u != x) return 4;
        if (x / 13u * 13u + x % 13u != x) return 5;
    }
    for (i = 0; i < sizeof (lv) / sizeof (lv[0]); ++i) {
        unsigned long x = lv[i];
        if (x / 7ul * 7ul + x % 7ul != x) return 6;
        if (x / 13ul * 13ul + x % 13ul != x) return 7;
    }
    {
        int s = -32768;
        if (s / 3 != -10922 || s % 3 != -2) return 8;
        s = -13;
        if (s / 3 != -4 || s % 3 != -1) return 9;
        if (s / 13 != -1 || s % 13 != 0) return 10;
        if (s / -3 != 4 || s % -7 != -6) return 11;
        s = 13;
        if (s / -3 != -4 || s % -7 != 6) return 12;
    }
    {
        long l = -2147483647L - 1L;
        if (l / 7L != -306783378L || l % 7L != -2L) return 13;
        l = -13L;
        if (l / -7L != 1L || l % -13L != 0L) return 14;
        l = 13L;
        if (l / -7L != -1L || l % -13L != 0L) return 15;
    }
    return 0;
}
"""

TAIL_SOURCE = """\
static unsigned int g (unsigned int x) { return x * 3u + 7u; }
unsigned int cond (unsigned int x) { return x ? g (x) : g (x + 1u); }
unsigned int two (unsigned int x) { return g (x + 1u); }
"""

TAIL_RT_SOURCE = """\
static unsigned int g (unsigned int x) { return x * 3u + 7u; }
static unsigned int cond (unsigned int x) { return x ? g (x) : g (x + 1u); }
static unsigned int two (unsigned int x) { return g (x + 1u); }
int main (void)
{
    unsigned int i;
    for (i = 0; i < 20; ++i) {
        if (cond (i) != (i ? g (i) : g (i + 1u))) return 1;
        if (two (i) != g (i + 1u)) return 2;
    }
    return 0;
}
"""

STACK_SOURCE = """\
unsigned int stackconst (unsigned int x)
{
    unsigned int r = x;
    r += 3u;
    r -= 5u;
    r += 0x0100u;
    r -= 0x0203u;
    return r;
}
"""

STACK_RT_SOURCE = """\
static unsigned int stackconst (unsigned int x)
{
    unsigned int r = x;
    r += 3u;
    r -= 5u;
    r += 0x0100u;
    r -= 0x0203u;
    return r;
}
int main (void)
{
    unsigned int x;
    for (x = 0; x < 260; ++x) {
        unsigned int r = stackconst (x);
        unsigned int e = (unsigned int)((x + 3u - 5u + 0x0100u - 0x0203u) & 0xFFFFu);
        if (r != e) return 1;
    }
    if (stackconst (0x00FDu) != 0xFFF8u) return 2;
    if (stackconst (0x0204u) != 0x00FFu) return 3;
    {
        int s = -7;
        s += 3;
        s -= 10;
        if (s != -14) return 4;
    }
    return 0;
}
"""

def compile_text(tag, source, extra, target="gos"):
    src = WORK / (tag + ".c")
    out = WORK / (tag + ".s")
    src.write_text(source, encoding="ascii", newline="\n")
    r = subprocess.run([str(CC65), "-t", target] + BASE_FLAGS + extra +
                       ["-o", str(out), str(src)],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True)
    if r.returncode != 0:
        raise SystemExit("compile failed (%s): %s%s" % (tag, r.stdout, r.stderr))
    return out.read_text(encoding="ascii")


def block(text, name):
    m = re.search(r"^\.proc\t_%s:.*?^\.endproc" % re.escape(name), text, re.M | re.S)
    return m.group(0) if m else ""


def run_sim(tag, source, extra=None, extra_libs=None):
    lib = ROOT / "lib" / "sim6502.lib"
    if not lib.exists():
        return None
    s = WORK / (tag + ".s")
    o = WORK / (tag + ".o")
    prg = WORK / (tag + ".prg")
    flags = ["--gos-peephole", "--whole-program"]
    if extra:
        flags += extra
    s.write_text(compile_text(tag, source, flags, "sim6502"),
                 encoding="ascii", newline="\n")
    libs = [str(lib)] + [str(x) for x in (extra_libs or []) if x.exists()]
    for cmd in ([str(CA65), "-t", "sim6502", "-o", str(o), str(s)],
                [str(LD65), "-t", "sim6502", "-o", str(prg), str(o)] + libs):
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           universal_newlines=True)
        if r.returncode != 0:
            raise SystemExit("link step failed (%s): %s%s" % (tag, r.stdout, r.stderr))
    r = subprocess.run([str(SIM65), "-x", "4000000000", "-c", str(prg)],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True)
    return r.returncode == 0


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)

    base = compile_text("base", SOURCE, ["--gos-stack-opt"])
    opt = compile_text("opt", SOURCE, ["--gos-stack-opt", "--gos-peephole"])
    peeponly = compile_text("peeponly", SOURCE, ["--gos-peephole"])

    one_base = block(base, "one")
    one_opt = block(opt, "one")
    addc_base = block(base, "addc")
    addc_opt = block(opt, "addc")
    h_base = block(base, "h")
    h_opt = block(opt, "h")
    h_peep = block(peeponly, "h")
    k_base = block(base, "k")
    k_opt = block(opt, "k")

    mul_base = compile_text("mul_base", MUL_SOURCE, [])
    mul_opt = compile_text("mul_opt", MUL_SOURCE, ["--gos-peephole"])

    mem_base = compile_text("mem_base", MEM_SOURCE, ["--whole-program"])
    mem_opt = compile_text("mem_opt", MEM_SOURCE,
                           ["--whole-program", "--gos-peephole"])

    div_base = compile_text("div_base", DIV_SOURCE, [])
    div_opt = compile_text("div_opt", DIV_SOURCE, ["--gos-peephole"])

    stack_base = compile_text("stack_base", STACK_SOURCE, [])
    stack_opt = compile_text("stack_opt", STACK_SOURCE, ["--gos-peephole"])

    store_base = block(mem_base, "storetest")
    store_opt = block(mem_opt, "storetest")
    memops_base = block(mem_base, "memops")
    memops_opt = block(mem_opt, "memops")

    loc_base = compile_text("loc_base", LOCAL_SOURCE, ["--gos-stack-opt"])
    loc_opt = compile_text("loc_opt", LOCAL_SOURCE,
                           ["--gos-stack-opt", "--gos-peephole"])

    tail_base = compile_text("tail_base", TAIL_SOURCE, ["--whole-program"])
    tail_opt = compile_text("tail_opt", TAIL_SOURCE,
                            ["--whole-program", "--gos-peephole"])

    wrap_base = compile_text("wrap_base", WRAP_SOURCE, ["--gos-stack-opt"])
    wrap_opt = compile_text("wrap_opt", WRAP_SOURCE,
                            ["--gos-stack-opt", "--gos-peephole"])
    w1_base = block(wrap_base, "wrap1")
    w1_opt = block(wrap_opt, "wrap1")
    w2_opt = block(wrap_opt, "wrap2")
    w3_opt = block(wrap_opt, "wrap3")
    ig_opt = block(wrap_opt, "ignore2")

    checks = [
        ("default keeps the stack-opt flag reload before the add",
         "jsr     pushax\n\tora     #$00\n\tclc" in one_base),
        ("--gos-peephole drops the dead ora #$00 and unused frame before the add",
         "ora     #$00" not in one_opt and "jsr     pushax" not in one_opt and
         "rts" in one_opt and "clc\n\tadc     #$01" in one_opt),
        ("--gos-peephole keeps ora #$00 when the following branch uses its flags",
         "ora     #$00\n\tbeq" in k_base and "ora     #$00\n\tbeq" in k_opt and
         "jsr     pusha" in k_base and "jsr     pusha" not in k_opt),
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
        ("constant local stack add/sub is inlined under --gos-peephole",
         ("jsr     addeqysp" in stack_base or "jsr     addeq0sp" in stack_base) and
         ("jsr     subeqysp" in stack_base or "jsr     subeq0sp" in stack_base) and
         "jsr     addeqysp" not in stack_opt and "jsr     subeqysp" not in stack_opt and
         "jsr     addeq0sp" not in stack_opt and "jsr     subeq0sp" not in stack_opt and
         "adc     #$03" in stack_opt),
        ("constant division strength reduction uses compact helpers",
         all(x in div_base for x in ("tosudiv", "tosumod")) and
         all(x in div_opt for x in ("udiv16by8c", "umod8r",
                                    "udiv32by8c", "umod32by8c")) and
         "tosudiv" not in div_opt and "tosumod" not in div_opt and
         all(x in div_opt for x in ("sdiv16by8c", "smod16by8c",
                                    "sdiv32by8c", "smod32by8c",
                                    "umod8r", "negax", "negeax"))),
        ("constant multiply strength reduction replaces tosmula0",
         "jsr     tosumula0" in mul_base and "tosumula0" not in mul_opt and
         "ptr1" in mul_opt),
        ("16-bit constant multiply uses shift/add (mul300/mul1000)",
         "jsr     tosumulax" in block(mul_base, "mul300") and
         "jsr     tosumulax" not in block(mul_opt, "mul300") and
         "jsr     tosumulax" not in block(mul_opt, "mul1000")),
        ("tail-return cleanup turns jsr+incsp exit into addysp+jmp",
         "jsr     _g\n\tjmp     incsp2" in block(tail_base, "cond") and
         "jsr     addysp\n\tjmp     _g" in block(tail_opt, "cond") and
         "jsr     addysp\n\tjmp     _g" in block(tail_opt, "two")),
        ("32-bit constant multiply uses shift/add (mul12345l/mul10l)",
         "tosumul" in block(mul_base, "mul12345l") and
         "tosumul" not in block(mul_opt, "mul12345l") and
         "tosumul" not in block(mul_opt, "mul54321l") and
         "tosumul" not in block(mul_opt, "mul10l")),
        ("modulo by 1 and -1 folds to zero",
         "tosmod" in mul_base and "tosmod" not in mul_opt),
        ("whole-program inlines selected memory/string helpers",
         all(x in memops_base for x in ("jsr     _memset", "jsr     _memcpy",
                                        "jsr     _strcpy", "jsr     _strlen")) and
         all(x not in memops_opt for x in ("jsr     _memset", "jsr     _memcpy",
                                           "jsr     _strcpy", "jsr     _strlen"))),
        ("store followed by load from the same stack slot becomes ora #$00",
         "sta     (c_sp),y\n\tlda     (c_sp),y" in store_base and
         "sta     (c_sp),y\n\tora     #$00" in store_opt),
        ("unused parameter frames are removed and wrappers become tail calls",
         "jsr     pusha" in w1_base and "jmp     incsp1" in w1_base and
         "jmp     _g" in w1_opt and "pusha" not in w1_opt and
         "incsp" not in w1_opt),
        ("local helper peepholes inline constant stack adds and keep staxysp",
         "addeqysp" in loc_base and "staxysp" not in loc_base and
         "adc     #$01" in loc_opt and "jsr     staxysp" in loc_opt and
         "jsr     addeqysp" not in loc_opt),
        ("unused parameter frames keep the caller-argument pop",
         "jmp     _h" in w2_opt and "pushax" not in w2_opt and
         "incsp" not in w2_opt and
         "jmp     _h" in w3_opt and "pushax" not in w3_opt and
         "incsp" not in w3_opt and
         "jmp     incsp1" in ig_opt and "incsp2" not in ig_opt and
         "pusha" not in ig_opt),
    ]

    rt_mul = run_sim("mul_rt", MUL_RT_SOURCE)
    rt_mem = run_sim("mem_rt", MEM_RT_SOURCE)
    rt_wrap = run_sim("wrap_rt", WRAP_RT_SOURCE, ["--gos-stack-opt"])
    rt_tail = run_sim("tail_rt", TAIL_RT_SOURCE, [])
    rt_loc = run_sim("loc_rt", LOCAL_RT_SOURCE, ["--gos-stack-opt"],
                     [ROOT / "lib" / "gos.lib"])
    rt_div = run_sim("div_rt", DIV_RT_SOURCE, [],
                     [ROOT / "lib" / "gos.lib"])
    rt_stack = run_sim("stack_rt", STACK_RT_SOURCE, [],
                       [ROOT / "lib" / "gos.lib"])
    if rt_mul is None:
        print("skip simulated runtime checks (lib/sim6502.lib missing)")
    else:
        checks.append(("strength-reduced multiply and modulo runtime results", rt_mul))
        checks.append(("inlined memset/memcpy/strcpy/strlen runtime results", rt_mem))
        checks.append(("frame-removed wrappers and ignored arguments runtime results",
                       rt_wrap))
        checks.append(("tail-return cleanup runtime results", rt_tail))
        checks.append(("local helper and pointer store runtime results", rt_loc))
        checks.append(("constant division and modulo runtime results", rt_div))
        checks.append(("constant local stack add/sub runtime results", rt_stack))

    fails = 0
    for name, ok in checks:
        print(("ok   " if ok else "FAIL ") + name)
        if not ok:
            fails += 1
    print("%d checks, %d failed" % (len(checks), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
