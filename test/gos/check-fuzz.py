#!/usr/bin/env python3
"""Differential fuzz/regression harness for cc65 --gos-peephole (GordonOS fork).

For each generated C program, compile and run two sim65 binaries from the same
source: the reference build with the standard GordonOS C flags plus
--gos-stack-opt and --whole-program, and the optimized build with
--gos-peephole added. Both programs print deterministic results; stdout and
exit status must be identical.

Run from anywhere:
    python3 test/gos/check-fuzz.py [--cases N] [--seed S] [--keep]
"""

import argparse
import pathlib
import random
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
WORK = ROOT / "testwrk" / "gos" / "fuzz"

BASE_FLAGS = ["-O", "-Oi", "-Os", "-Or", "--register-space", "16"]
REF_FLAGS = BASE_FLAGS + ["--gos-stack-opt", "--whole-program"]
OPT_FLAGS = REF_FLAGS + ["--gos-peephole"]
PLAIN_FLAGS = []          # unoptimized reference for baseline-optimizer filtering

# Fixed seeds for bugs found by this harness; always run in addition to --cases.
REGRESSION_SEEDS = (2009, 3044, 4044, 10047, 20261242, 20261249, 20261304)


def tool(name):
    exe = ROOT / "bin" / (name + ".exe")
    return exe if exe.exists() else ROOT / "bin" / name


CC65 = tool("cc65")
CA65 = tool("ca65")
LD65 = tool("ld65")
SIM65 = tool("sim65")


def has_tools():
    return all(p.exists() for p in (CC65, CA65, LD65, SIM65)) and \
        (ROOT / "lib" / "sim6502.lib").exists() and \
        (ROOT / "lib" / "gos.lib").exists()


def ctype(typ):
    return {
        "u8": "unsigned char",
        "u16": "unsigned int",
        "u32": "unsigned long",
        "s16": "int",
        "s32": "long",
    }[typ]


def const_for(typ, rng):
    if typ == "u8":
        pool = [0, 1, 2, 3, 5, 7, 8, 15, 16, 31, 63, 127, 128, 200, 254, 255]
        v = rng.choice(pool) if rng.random() < 0.7 else rng.randrange(256)
        return str(v)
    if typ == "u16":
        pool = [0, 1, 2, 3, 5, 7, 9, 10, 13, 15, 16, 29, 31, 64, 127,
                128, 255, 256, 1000, 32767, 32768, 65534, 65535]
        v = rng.choice(pool) if rng.random() < 0.7 else rng.randrange(65536)
        return "%du" % v
    if typ == "u32":
        pool = [0, 1, 2, 7, 13, 255, 256, 65535, 65536, 12345678,
                2147483648, 4294967295]
        v = rng.choice(pool) if rng.random() < 0.7 else rng.randrange(1 << 32)
        return "%dul" % v
    raise ValueError(typ)


def gen_unsigned_expr(rng, typ, vars_, depth):
    if depth <= 0 or rng.random() < 0.22:
        if vars_ and rng.random() < 0.55:
            return rng.choice(vars_)
        return "((%s)%s)" % (ctype(typ), const_for(typ, rng))

    bits = {"u8": 8, "u16": 16, "u32": 32}[typ]
    kind = rng.choice(["bin", "bin", "div", "shift", "unary", "ternary"])
    if kind == "bin":
        op = rng.choice(["+", "-", "*", "&", "|", "^"])
        left = gen_unsigned_expr(rng, typ, vars_, depth - 1)
        right = gen_unsigned_expr(rng, typ, vars_, depth - 1)
        return "((%s)((%s) %s (%s)))" % (ctype(typ), left, op, right)
    if kind == "div":
        op = rng.choice(["/", "%"])
        left = gen_unsigned_expr(rng, typ, vars_, depth - 1)
        d = rng.choice([2, 3, 5, 7, 9, 10, 13, 17, 29, 31, 64, 100, 127,
                        128, 200, 255])
        # Keep the operation explicitly unsigned even for unsigned char.
        return "((%s)((unsigned long)(%s) %s %dul))" % (
            ctype(typ), left, op, d) if typ == "u32" else \
            "((%s)((unsigned int)(%s) %s %du))" % (ctype(typ), left, op, d)
    if kind == "shift":
        op = rng.choice(["<<", ">>"])
        left = gen_unsigned_expr(rng, typ, vars_, depth - 1)
        sh = rng.randint(1, bits - 1)
        return "((%s)((%s) %s %du))" % (ctype(typ), left, op, sh)
    if kind == "unary":
        left = gen_unsigned_expr(rng, typ, vars_, depth - 1)
        op = rng.choice(["~", "-"])
        return "((%s)(%s(%s)))" % (ctype(typ), op, left)
    # ternary
    cmp_ = rng.choice(["<", "<=", ">", ">=", "==", "!="])
    left = gen_unsigned_expr(rng, typ, vars_, depth - 1)
    right = gen_unsigned_expr(rng, typ, vars_, depth - 1)
    a = gen_unsigned_expr(rng, typ, vars_, depth - 1)
    b = gen_unsigned_expr(rng, typ, vars_, depth - 1)
    return "((%s)(((%s) %s (%s)) ? (%s) : (%s)))" % (
        ctype(typ), left, cmp_, right, a, b)


def gen_unsigned_func(name, typ, rng):
    vars_ = ["a", "b"]
    depth = rng.choice([1, 2, 2, 3])
    e1 = gen_unsigned_expr(rng, typ, vars_, depth)
    e2 = gen_unsigned_expr(rng, typ, vars_, depth)
    e3 = gen_unsigned_expr(rng, typ, vars_, depth)
    cmp_ = rng.choice(["<", "<=", ">", ">=", "==", "!="])
    c = ctype(typ)
    return """\
static %s %s (%s a, %s b)
{
    %s t = %s;
    t = (%s)(t %s %s);
    if ((%s) %s (%s)) {
        t = (%s)(t %s %s);
    } else {
        t = (%s)(t %s %s);
    }
    return (%s)(t %s %s);
}
""" % (c, name, c, c, c, e1, c, rng.choice(["+", "-", "^"]), e2,
       e1, cmp_, e2, c, rng.choice(["+", "-"]), e3,
       c, rng.choice(["+", "-", "|"]), e3, c, rng.choice(["+", "^"]), e2)


def gen_stack_func(rng):
    cs = [rng.choice([1, 2, 3, 5, 7, 10, 17, 29, 64, 100, 255, 256, 513,
                      1000, 32767, 65535]) for _ in range(4)]
    ops = [rng.choice(["+", "-"]) for _ in range(4)]
    lines = []
    for op, c in zip(ops, cs):
        lines.append("    r %s= %du;" % (op, c))
    return """\
static unsigned int stackops (unsigned int x)
{
    unsigned int r = x;
%s
    return r;
}
""" % "\n".join(lines)


def gen_signed_func(name, typ, rng):
    c = ctype(typ)
    if typ == "s16":
        span = 300
        lspan = 500
    else:
        span = 100000
        lspan = 100000
    m1 = rng.choice([-3, -2, -1, 1, 2, 3])
    m2 = rng.choice([-3, -2, -1, 1, 2, 3])
    c1 = rng.randint(-span, span)
    c2 = rng.randint(-lspan, lspan)
    c3 = rng.randint(-lspan, lspan)
    d = rng.choice([2, 3, 5, 7, 9, 13, 29, 31, -3, -7, -13])
    e = rng.choice([2, 3, 5, 7, 11, 13, 29])
    m3 = rng.choice([-2, -1, 1, 2])
    suffix = "L" if typ == "s32" else ""
    return """\
static %s %s (%s a, %s b)
{
    %s r = a * %d%s + b * %d%s + %d%s;
    if (a > b) r += %d%s; else r -= %d%s;
    r /= %d%s;
    r %%= %d%s;
    r = r * %d%s;
    return r;
}
""" % (c, name, c, c, c, m1, suffix, m2, suffix, c1, suffix,
       c2, suffix, c3, suffix, d, suffix, e, suffix, m3, suffix)


def gen_loop_func(rng):
    c1 = rng.randint(0, 500)
    c2 = rng.randint(0, 500)
    c3 = rng.choice([1, 3, 5, 7, 11, 17, 29, 100, 255, 1000])
    c4 = rng.choice([1, 2, 3, 7, 13, 29])
    c5 = rng.choice([1, 2, 3, 7, 13, 29])
    sh = rng.randint(1, 15)
    return """\
static unsigned int loopf (unsigned int n)
{
    unsigned int a = %du;
    unsigned int b = %du;
    while (n > 0u) {
        a += %du;
        b ^= (a << %du);
        if ((a & 1u) != 0u) b += %du; else b -= %du;
        n -= 1u;
    }
    return a ^ b;
}
""" % (c1, c2, c3, sh, c4, c5)


def gen_array_func(rng):
    k = rng.choice([3, 5, 7, 11])
    return """\
static unsigned int arrf (unsigned int x)
{
    unsigned char buf[8];
    unsigned int i, s = 0;
    for (i = 0; i < 8; ++i) buf[i] = (unsigned char)(x + i * %du);
    for (i = 0; i < 8; ++i) {
        if (buf[i] & 1u) s += buf[i];
        else s ^= ((unsigned int)buf[i] << i);
    }
    return s;
}
""" % k


def gen_program(rng):
    parts = ["#include <stdio.h>\n"]
    parts.append(gen_unsigned_func("f8", "u8", rng))
    parts.append(gen_unsigned_func("f16", "u16", rng))
    parts.append(gen_unsigned_func("f32", "u32", rng))
    parts.append(gen_stack_func(rng))
    parts.append(gen_signed_func("sf", "s16", rng))
    parts.append(gen_signed_func("slf", "s32", rng))
    parts.append(gen_loop_func(rng))
    parts.append(gen_array_func(rng))
    parts.append("""\
static const unsigned char v8[] = { 0, 1, 2, 7, 15, 127, 200, 255 };
static const unsigned int v16[] = { 0u, 1u, 2u, 3u, 7u, 13u, 255u,
                                    256u, 32767u, 65535u };
static const unsigned long v32[] = { 0ul, 1ul, 7ul, 255ul, 65536ul,
                                     12345678ul, 4294967295ul };
static const int vs16[] = { -1000, -37, -1, 0, 1, 17, 1000 };
static const long vs32[] = { -100000L, -1000L, -1L, 0L, 1L,
                             17L, 100000L };
int main (void)
{
    unsigned int i, j;
    for (i = 0; i < sizeof (v8) / sizeof (v8[0]); ++i) {
        j = (i + 3u) % (sizeof (v8) / sizeof (v8[0]));
        printf ("f8 %u\\n", (unsigned int)f8 (v8[i], v8[j]));
    }
    for (i = 0; i < sizeof (v16) / sizeof (v16[0]); ++i) {
        j = (i + 3u) % (sizeof (v16) / sizeof (v16[0]));
        printf ("f16 %u\\n", f16 (v16[i], v16[j]));
    }
    for (i = 0; i < sizeof (v32) / sizeof (v32[0]); ++i) {
        j = (i + 2u) % (sizeof (v32) / sizeof (v32[0]));
        printf ("f32 %lu\\n", f32 (v32[i], v32[j]));
    }
    for (i = 0; i < sizeof (v16) / sizeof (v16[0]); ++i) {
        printf ("st %u\\n", stackops (v16[i]));
        printf ("arr %u\\n", arrf (v16[i]));
    }
    for (i = 0; i < sizeof (vs16) / sizeof (vs16[0]); ++i) {
        j = (i + 2u) % (sizeof (vs16) / sizeof (vs16[0]));
        printf ("sf %d\\n", sf (vs16[i], vs16[j]));
        printf ("slf %ld\\n", slf (vs16[i], vs16[j]));
    }
    for (i = 0; i < sizeof (vs32) / sizeof (vs32[0]); ++i) {
        j = (i + 2u) % (sizeof (vs32) / sizeof (vs32[0]));
        printf ("slf %ld\\n", slf (vs32[i], vs32[j]));
    }
    for (i = 0; i < 4u; ++i) {
        printf ("lp %u\\n", loopf (i * 2u));
    }
    return 0;
}
""")
    return "".join(parts)


def compile_run(case_dir, tag, source, flags):
    src = case_dir / (tag + ".c")
    asm = case_dir / (tag + ".s")
    obj = case_dir / (tag + ".o")
    prg = case_dir / (tag + ".prg")
    src.write_text(source, encoding="ascii", newline="\n")
    for cmd in ([str(CC65), "-t", "sim6502"] + flags + ["-o", str(asm), str(src)],
                [str(CA65), "-t", "sim6502", "-o", str(obj), str(asm)],
                [str(LD65), "-t", "sim6502", "-o", str(prg), str(obj),
                 str(ROOT / "lib" / "sim6502.lib"), str(ROOT / "lib" / "gos.lib")],
                [str(SIM65), "-x", "4000000000", "-c", str(prg)]):
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           universal_newlines=True, timeout=30)
        if r.returncode != 0 and cmd[0] != str(SIM65):
            return None, None, r.returncode, (r.stdout or "") + (r.stderr or "")
        if cmd[0] == str(SIM65):
            # sim65 prints an optional trailing "N cycles" line; cycles differ
            # between the builds and are not part of the program result.
            out = r.stdout or ""
            lines = [ln for ln in out.splitlines()
                     if not re.match(r"^\d+ cycles$", ln.strip())]
            return "\n".join(lines), r.returncode, 0, (r.stdout or "") + (r.stderr or "")
    return None, None, 1, "unreachable"


def run_cases(cases, seed, keep, strict_baseline, verbose):
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    failures = 0
    skipped = 0
    passed = 0
    seeds = list(REGRESSION_SEEDS)
    for n in range(cases):
        s = seed + n
        if s not in seeds:
            seeds.append(s)
    for case_seed in seeds:
        rng = random.Random(case_seed)
        source = gen_program(rng)
        cdir = WORK / ("case-%d" % case_seed)
        cdir.mkdir()
        plain_out, plain_rc, plain_err, plain_log = compile_run(
            cdir, "plain", source, PLAIN_FLAGS)
        if plain_out is None:
            print("FAIL seed %d: unoptimized reference compile/link failed: %s" %
                  (case_seed, plain_log.strip()[:500]))
            failures += 1
            break
        base_out, base_rc, base_err, base_log = compile_run(
            cdir, "base", source, REF_FLAGS)
        if base_out is None:
            print("FAIL seed %d: baseline compile/link failed: %s" %
                  (case_seed, base_log.strip()[:500]))
            failures += 1
            break
        opt_out, opt_rc, opt_err, opt_log = compile_run(
            cdir, "opt", source, OPT_FLAGS)
        if opt_out is None:
            print("FAIL seed %d: optimized compile/link failed: %s" %
                  (case_seed, opt_log.strip()[:500]))
            failures += 1
            break
        if (base_out, base_rc) != (plain_out, plain_rc):
            msg = ("seed %d: baseline -O differs from unoptimized reference "
                   "(base rc=%d, plain rc=%d)" %
                   (case_seed, base_rc, plain_rc))
            if strict_baseline:
                print("FAIL " + msg)
                failures += 1
                break
            skipped += 1
            if verbose:
                print("skip " + msg)
            if not keep:
                shutil.rmtree(cdir)
            continue
        if (base_out, base_rc) != (opt_out, opt_rc):
            print("MISMATCH seed %d (base rc=%d, opt rc=%d)" %
                  (case_seed, base_rc, opt_rc))
            if base_out != opt_out:
                bl = base_out.splitlines()
                ol = opt_out.splitlines()
                for i in range(max(len(bl), len(ol))):
                    b = bl[i] if i < len(bl) else "<missing>"
                    o = ol[i] if i < len(ol) else "<missing>"
                    if b != o:
                        print("  line %d: base=%r opt=%r" % (i + 1, b, o))
                        break
            failures += 1
            print("  artifacts: %s" % cdir)
            break
        passed += 1
        if not keep:
            shutil.rmtree(cdir)
    if failures == 0:
        print("fuzz: %d passed, %d skipped (baseline -O divergence), "
              "%d case(s), %d fixed regression seed(s)" %
              (passed, skipped, passed + skipped, len(REGRESSION_SEEDS)))
        if not keep and WORK.exists():
            shutil.rmtree(WORK)
    return 1 if failures else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cases", type=int, default=25,
                    help="number of generated programs (default 25)")
    ap.add_argument("--seed", type=int, default=20261226,
                    help="starting RNG seed (default 20261226)")
    ap.add_argument("--keep", action="store_true",
                    help="keep per-case artifacts under testwrk/gos/fuzz")
    ap.add_argument("--strict-baseline", action="store_true",
                    help="fail when baseline -O differs from the unoptimized reference")
    ap.add_argument("--verbose", action="store_true",
                    help="report skipped baseline-divergence seeds")
    args = ap.parse_args()
    if not has_tools():
        print("skip differential fuzz: fork tools or sim6502/gos libraries missing")
        return 0
    return run_cases(args.cases, args.seed, args.keep,
                     args.strict_baseline, args.verbose)


if __name__ == "__main__":
    sys.exit(main())
