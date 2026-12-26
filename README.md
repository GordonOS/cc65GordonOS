cc65GordonOS - GordonOS fork of cc65
====================================

> **GordonOS fork notice:** This repository is a modified fork of the cc65
> project ([cc65/cc65](https://github.com/cc65/cc65)) maintained by the GordonOS
> project ([GordonOS/cc65GordonOS](https://github.com/GordonOS/cc65GordonOS)).
> It is **not** the official cc65 repository and is not affiliated with or
> endorsed by the cc65 project or its authors. It is based on upstream `master`
> commit `568b49d4794efd9e65b376452a2ea2883dde4363` (2026-12-18); all changes
> after that point are GordonOS modifications and this source tree is no longer
> the original cc65 software.
>
> The cc65 zlib licence and all original copyright and licence notices are
> retained; see [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).

What this fork is
-----------------

`cc65GordonOS` is a stripped cc65 toolchain for GordonOS. Its purpose is the
GordonOS C toolchain: compiling GordonOS C tasks and libraries with a custom
`gos` target, with later GordonOS-specific optimisations for speed and code
size. It diverges freely from upstream and is not intended as a general cc65
distribution; for full cc65 support of other systems use the upstream project
at <https://github.com/cc65/cc65>.

The fork currently keeps:

- Host tools: `ar65`, `ca65`, `cc65`, `cl65`, `ld65` and `sim65`.
- The `gos` target (`cfg/gos.cfg`, parameterised with weak linker symbols)
  and the owned `lib/gos.lib` built from `libsrc/gos` plus the shared
  `common`, `runtime` and `zlib` sources.
- The ld65 `gos` output format (`BINFMT_GOS`, selected by `FILES { %O: format = gos; }`
  in `cfg/gos.cfg` and `cfg/gos-ovl.cfg`): `ld65 -t gos` writes the GordonOS 256-byte
  header, code body, high-byte fixup table and `$FFFF` sentinel in one link.
  `cfg/gos-ovl.cfg` is the overlay container config (its header is ignored; the GOS
  output gives C overlays their body and fixup table directly, with task symbols in
  the resident body range exported relative to its `__OVL_START__`). Fixups are derived from
  the linker expressions evaluated at the base layout and at +$100/+$200 page
  shifts of the output memory area. Header metadata is passed as numeric linker
  symbols (`__GOS_HDR_FLAGS__`, `__GOS_HDR_DATA_SIZE__`, `__GOS_HDR_ZP_BASE__`,
  `__GOS_HDR_ZP_LEN__`, `__GOS_HDR_LIBMASK__`, `__GOS_HDR_ABI__`,
  `__GOS_HDR_NAME_LEN__`, `__GOS_HDR_NAME0__`...); layout symbols are
  `__GOS_START__`, `__GOS_CRT_ZP_BASE__`/`__GOS_CRT_ZP_LEN__`,
  `__GOS_ZP_BASE__`/`__GOS_ZP_LEN__` and `__GOS_MAIN_LIMIT__`.
- `VERSION` pins the reported build id (`Git d8260a3a6`, so binaries print
  `V2.19 - Git d8260a3a6`) independently of later branch commits.
- Test-only support for the upstream compiler regression suite: the `none`,
  `sim6502` and `sim65c02` target libraries/configs, `libsrc/sim6502` and
  `test/`. These are not shipped to GordonOS and are not built by `make lib`.

Removed relative to upstream: all other target libraries, configs, headers and
assembler includes; the other host tools (`chrcvt65`, `co65`, `da65`, `grc65`,
`od65`, `sp65`); `samples/`, `targettest/`, `util/`; target-specific
documentation; and upstream CI/release files. Many hardware-target entries are
also removed from the compiler's target table.

Building
--------

Requirements: a C compiler (`gcc` or `cc`), `make`, `ar`, and standard POSIX
shell tools. The build runs on the host; it is not a C64 program.

```sh
make bin          # build the host tools into bin/
make lib          # build lib/gos.lib
make libtest      # build test-only none.lib, sim6502.lib, sim65c02.lib
make test         # run the compiler regression suite plus test/gos (needs lib, libtest and Python 3)
make clean        # remove build outputs
```

`make` uses `CC`/`AR` from the Makefile (override with `make CC=... AR=...`).
A build tree provides the layout GordonOS expects:

- `bin/{ar65,ca65,cc65,cl65,ld65,sim65}`
- `lib/gos.lib` (plus test-only libraries after `make libtest`)
- `cfg/` (target configuration; `cfg/gos.cfg` and `cfg/gos-ovl.cfg` are the
  GordonOS task/library and overlay configs)
- `include/` and `asminc/` (C and assembly headers for the retained libraries)

Using this fork from GordonOS is driven by the GordonOS repository's
`tools/cc-build.py` and its toolchain scripts; the fork does not contain
GordonOS task sources or the GordonOS runtime (those live in `gordon-os` under
`src/c/` and `src/clib/`).

Developers who only build GordonOS C tasks do not need to clone or build this
repository: the GitHub Releases carry prebuilt toolchain archives for Linux
(`linux-x64.tar.gz`) and Windows (`windows-x64.zip`); the release workflow also
builds macOS (`macos-x64.tar.gz` and `macos-arm64.tar.gz`) when run. Each archive
contains `bin/`, `lib/gos.lib`, `cfg/`, `include/` and `asminc/`. Extract one
anywhere and point GordonOS's
`CC65_DIR` / `vs64.cc65InstallDir` at it (or let GordonOS's
`tools/bootstrap-toolchain.ps1` download it). The release workflow in
`.github/workflows/release.yml` builds these archives from the triggering
commit; `VERSION` pins the reported build id to `Git d8260a3a6`.

Reduced fastcall stack traffic (`--gos-stack-opt`, GordonOS fork)
-----------------------------------------------------------------

`cc65 --gos-stack-opt` (also `cl65 -Wc --gos-stack-opt`, or
`tools/cc-build.py --gos-stack-opt` in the GordonOS repo) shortens the
compiler's uniform fastcall-parameter access at function entry. After
`jsr pusha`/`jsr pushax`, A/X are still the pushed values and Y is already 0,
so a reload sequence such as
`ldy #$00; lda (c_sp),y` or
`ldy #$01; lda (c_sp),y; tax; dey; lda (c_sp),y`
is replaced by `ora #$00`, preserving A/X/Y and the N/Z flags while removing
the stack load. It is off by default; default output is unchanged. This is a
reduced-frame codegen pass, not a full stackless calling convention; no
register-bank or fixed `CRT_ZP` layout change is made. On the GordonOS C
corpus it shrinks 12 tasks by 78 B total and cuts `csprdm1` cycles by ~7.2k.

Target peepholes, strength reduction and helper inlining (`--gos-peephole`, GordonOS fork)
------------------------------------------------------------------------------------------

`cc65 --gos-peephole` (also `cl65 -Wc --gos-peephole`, or
`tools/cc-build.py --gos-peephole` in the GordonOS repo) enables the fork's
Step 15 optimizer group. It is off by default; with the flag off the compiler
output is unchanged. The group contains:

- **Helper result tracking.** `GosKnownCallOutputs` teaches the optimizer the
  known register results of the GordonOS stack helpers (`pusha`/`pushax`/
  `pusha0`/`push0`..`push7`/`pushc0`..`pushc2` leave Y = 0 and known A/X;
  `staxysp`/`stax0sp`/`ldaxysp`/`ldax0sp`/`ldeax*`/`incsp*`/`subysp` leave
  known Y values; `staspidx` preserves A/X/Y), so existing size and
  duplicate-load passes can use them (`ldy #$01` after `pusha` becomes `iny`,
  `lda #$00` becomes `tya` when Y is zero, `ldy #$00` after `staspidx` is
  removed). The group then reruns duplicate-load, unused-load, transfer and
  store cleanups after the size passes.
- **Peepholes.** Dead `ora #$00` (after `--gos-stack-opt` or anywhere A's N/Z
  flags are overwritten before being read) is removed; a store immediately
  followed by a load from the same location drops the load or becomes
  `ora #$00`; `ldx/ldy #imm; txa/tya` becomes `lda #imm` when the source
  register is dead.
- **Strength reduction and constant folding.** A constant multiply
  (`CF_CHAR`/`CF_INT`, 11..255 with at most three non-adjacent signed digits)
  is emitted as the matching shift/add/subtract sequence instead of pushing
  the operand and calling `tosmula0`/`tosmulax` (for example `x * 15` is
  `(x << 4) - x` and `x * 60` is `((x << 4) - x) << 2`). `x % 1` and signed
  `x % -1` fold to zero. Constants that already have dedicated helpers
  (`3, 5, 6, 7, 9, 10`), powers of two, negative multipliers, `long` and
  `float` keep their existing code paths.
- **Whole-program helper inlining.** With `--whole-program` (and `-Os`, as
  used by `cc-build.py`), `strlen` with any pointer argument, `strcpy` with a
  computed destination and constant source, and `memcpy`/`memset` with any
  pointer arguments and a small constant size (1..129) are emitted inline.
  Argument evaluation stays in place; pushed arguments are popped into
  pointer temporaries and the constant-size loop is unrolled to a counted /
  `bpl` loop. Larger or non-constant sizes still call the library routines.
- **Unused parameter frames and wrapper returns.** A function whose body never
  touches the C stack (`c_sp` or stack helpers) loses its entry parameter
  pushes and its `jmp incspN` exits become `jmp incsp(N-pushed)` or `rts`;
  the optimizer then converts `jsr target; rts` wrappers to `jmp target` and
  removes the dead `rts`. Caller-pushed arguments are still popped by the
  reduced `incsp`.
- **Local initialisation helpers and pointer stores.** Repeated zero-initialise
  and `+= 1` stack-local idioms are replaced by calls to the small GordonOS
  helpers `zero2sp`, `inceqysp` and `inceq0sp` when a function has enough sites
  to save bytes, and an immediate pointer stored into a stack slot becomes
  `lda/ldx/ldy + jsr staxysp` when the replaced sequence's A/X/flags are dead
  afterwards. These add `libsrc/runtime/zero2sp.s` and `inceqsp.s` to
  `gos.lib`.

`--gos-stack-opt` was also extended to recognise the shortened
`ldy #$01` -> `iny` and `ldy #$00`-less fastcall reload forms that this pass
can produce. On the GordonOS C corpus with `--gos-stack-opt`,
`--gos-peephole` reduces total C binary size from 71,360 B to 70,989 B
(-371 B; code 56,782 -> 56,363 B, fixups 3,677 -> 3,701 B) and code pages
from 235 to 231 (-4 pages, with `alias`, `cfs`, `csprm` and `setpath` each
losing one page and the same four losing one live pool page); the largest
task reductions are `alias` (-96 B), `setpath` (-81 B), `csprm` (-53 B),
`csprdm1` (-36 B), `hello` (-33 B) and `cfs` (-24 B). It cuts cycles in
`hello` (-824) and `csprdm1` (-2,525), and the synthetic benchmarks drop
(`bench_ctrl` -9.4k, `bench_int` -16.4k, `bench_mem` -23.4k cycles). The
user-facing option and pass guide is `docs/cc65-optimizations.md` in the
GordonOS repository.

Native C float and double (GordonOS fork)
-----------------------------------------

The fork implements native C `float` and `double` (both 4-byte EhBASIC external
values from `fp.lib`: about 24-bit mantissa / 7 decimal digits) through
compiler runtime helpers instead of the old pointer-based wrapper API. Supported:
literals (including negative and static/global initializers), arrays, structs,
pointers, `+ - * /`, comparisons, unary `+`/`-`/`!`, mixed int/float arithmetic,
casts to/from `int`/`unsigned int` (truncating toward zero), compound assignment
(`+= -= *= /=`), `++`/`--`, `?:`, `&&`/`||`, function arguments and returns.
`double` aliases `float`. `long` conversions and bitwise/modulo/shift operators
on float are rejected with diagnostics. `fp.lib` errors and NaN/Inf are not
represented.

Modified for this step: `src/common/fp.c` and `src/common/fp.h` (target-format
4-byte encoding, `FP_TargetBits`), `src/cc65/litpool.c`/`litpool.h`
(`AddLiteralBytes` for float literals), `src/cc65/expr.c` (float literals,
unary folding, mixed arithmetic/comparisons/ternary, float increment/decrement),
`src/cc65/datatype.c` (`ArithmeticConvert` float rules), `src/cc65/typeconv.c`
(constant int-to-float literal conversion and float/int load conversions),
`src/cc65/initdata.c` (raw 4-byte float static initializers),
`src/cc65/assignment.c` (float compound assignment), and `src/cc65/codegen.c`
(float loads/stores, stack/register handling, arithmetic/comparison helper
calls, int/float casts, diagnostics). The task-local runtime helpers live in the
GordonOS repository (`src/clib/fphelpers.s`, `mathhelpers.s`, `math.c`,
`fp_ftoa.c`); `%f` formatting is a task-local gated option there.

Whole-program mode (GordonOS fork)
----------------------------------

`cc65 --whole-program` (also `cl65 -Wc --whole-program`, or
`tools/cc-build.py --whole-program` in the GordonOS repo) enables the fork's
opt-in whole-program dead static data elimination. It is off by default; with
the flag off the compiler output is unchanged.

In this mode the compiler drops unreferenced `static` objects after parsing:
tentative (BSS) static definitions, and initialized static DATA/RODATA blocks
whose symbols are never referenced in the translation unit. Exported/non-static
symbols, referenced statics, functions, runtime helpers and the shared library
boundary are unchanged. Existing literal pooling already merges duplicate
read-only literals within a translation unit. Limitations: references are
tracked per translation unit (there is no cross-unit inlining, LTO IR or
interprocedural constant propagation yet), a string literal referenced only by
a removed initialized static pointer may still be emitted, and references from
unreachable static functions conservatively keep a static object alive.

Owned `gos.lib` (GordonOS target runtime)
----------------------------------------

`make lib` builds `lib/gos.lib` from `libsrc/gos/` (target `crt0.s` and
`ctype.s`) plus the shared `common/`, `runtime/` and `zlib/` sources. The cc65
target-driver library modules (`conio`, `dbg`, `em`, `joystick`, `mouse`,
`serial`, `tgi`) and their headers/assembler includes were removed from the
fork; `conio` sources remain only for the test-only `none`/`sim6502`/`sim65c02`
libraries. C access to GordonOS's own libraries stays in the GordonOS repo's
`src/clib/gos.spec` (`kMouseCall`, `kJoyCall`, `kSidPlay`, `kIpcPost`,
`kOvInit`, `kFpCall`, `kDir*`, `kReu*`, etc.) and all 16 `LIB_*` ids are bound
there.

The compiler/runtime helper ABI is unchanged: every helper keeps its exact
cc65 symbol contract and calling convention, and the fixed `CRT_ZP` block,
`c_sp`/`sp` aliases and zero-page layout stay intact. Current `lib/gos.lib`
has 402 members and is about 862 KB (down from 506 members / 1,380 KB);
`test/gos/check-lib.py` checks the required compiler/stdlib members are
present, that no removed target-driver members reappear, and prints the
member count and size. `test/gos/check-fuzz.py` is a deterministic
differential fuzz/regression harness: it generates C programs, compiles each
with and without `--gos-peephole` (plus the unoptimized reference), runs them
under `sim65`, and expects identical stdout/exit status. It always runs fixed
regression seeds for optimizer bugs found so far; `--cases`, `--seed`,
`--keep`, `--strict-baseline` and `--verbose` control the run. The only tuned helpers so far are `tossubax`
(`libsrc/runtime/sub.s`), which drops TOS with `incsp2` instead of `addysp1`,
and `fgets` (`libsrc/common/fgets.s`), which lost one unused BSS byte.

Layout
------

| Path | Contents |
|---|---|
| `src/` | Host tool sources: `common/`, `cc65/`, `ca65/`, `ld65/`, `cl65/`, `ar65/`, `sim65/` |
| `libsrc/` | `gos/` (target sources), shared `common/`, `runtime/`, `zlib/`, and test-only `none/`, `sim6502/` and `conio/` (conio is only in test libraries, not in `gos.lib`) |
| `cfg/` | Linker configs for `gos` (`gos.cfg` tasks/libraries and `gos-ovl.cfg` C overlays, weak-symbol parameterised via `ld65 -D`; both select the `gos` output format), plus `none`, `sim6502`, `sim65c02` (test support) |
| `include/` | Retained C headers for the generic runtime and tests (cc65 target-driver headers removed; `conio.h` stays for the test-only libraries) |
| `asminc/` | Retained assembler include files (cc65 target-driver includes removed) |
| `test/` | Upstream compiler/assembler/linker regression tests, plus `test/gos` (ld65 GOS output format contract and negative tests, the `gos.lib` member check, peephole/stack-opt/whole-program checks and the differential fuzz/regression harness `check-fuzz.py`, run by `make test` or `make -C test/gos`) |
| `doc/` | Core tool and library documentation; target-specific docs removed |

Documentation and upstream resources
------------------------------------

- Upstream cc65 documentation: <https://cc65.github.io/doc>
- The retained tool manuals are under `doc/`: `cc65.sgml`, `ca65.sgml`,
  `ld65.sgml`, `cl65.sgml`, `ar65.sgml`, `library.sgml`, `customizing.sgml`,
  `coding.sgml` and related files.
- Upstream project and issue tracker: <https://github.com/cc65/cc65>
- GordonOS-specific fork issues and changes belong to
  <https://github.com/GordonOS/cc65GordonOS>, not the upstream project.

Credits and upstream project
----------------------------

cc65 is a complete cross-development package for 65(C)02 systems, originally
based on the "Small C" compiler by Ron Cain and enhanced by James E. Hendrix.
The original cc65 implementation was written by John R. Dunning; Ullrich von
Bassewitz moved it to modern systems and rewrote most of the compiler and
runtime library. The cc65 team and many external contributors have maintained
and extended it since. See the upstream repository for the full history and
contributor list: <https://github.com/cc65/cc65>.

Founders:

- John R. Dunning: original implementation of the C compiler and runtime library.
- Ullrich von Bassewitz: modernisation, compiler and runtime library rewrite.

Upstream team and contributors include Christian Groessler, Colin Leroy-Mira,
dqh, Greg King, groepaz, Oliver Schmidt, acqn, jedeoric, jmr, karrika,
Stephan Mühlstrasser, Wayne Parham, Dave Plummer and Rumbledethumps; see the
[upstream team list](https://github.com/orgs/cc65/teams) and
[contributors](https://github.com/cc65/cc65/graphs/contributors).

Licence
-------

cc65 is distributed under the zlib licence; see [`LICENSE`](LICENSE) (kept
unchanged) and [`NOTICE`](NOTICE) for attribution, the fork point, modification
marking and third-party notices carried by the upstream tree.
