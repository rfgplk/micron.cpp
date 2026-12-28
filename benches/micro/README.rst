Math benchmark guide
====================

Run the following commands at the repository root, using an available CPU
in place of 4 if necessary.

.. code-block:: sh

   duck batch duckfiles/math_review.duck
   taskset -c 4 bin/math-bench/micro/math
   taskset -c 4 bin/math-bench/math_workloads
   taskset -c 4 bin/math-bench/math_statistics

The microbenchmarks isolate conversions, combinatorics, rotations, geometry,
activation functions and probability functions. The workload driver times
whole operations including returned matrices and symbolic scratch storage.
For a batched case the time covers one complete batch. The solver cases use
12 right-hand sides. The symbolic cases reuse the same arena, so the first
construction is in warmup. The statistics driver includes both ordered and
shuffled frequency boundaries.

Each executable uses a fixed input seed and reports the median thread CPU
time per call in picoseconds over seven samples after four warmups. The loop
uses a compiler memory barrier, accumulates a checksum and traps on a
nonfinite total. Correctness is tested separately with
``duck batch duckfiles/math_portable.duck``.

The comparison in ``benches/results/math_review_baseline.csv`` uses the
median of five process runs for each build, alternating the execution order.
The before column uses the incoming working tree, including untracked
headers, with the same inputs as the after column. The five discrete
distribution functions added during the review have no earlier equivalent,
so their before and speedup columns are empty. Speedup is before divided
by after. Values below one indicate a slowdown.

The measurement host was a shared Linux amd64 machine with an Intel Core
i7-5960X, pinned to logical CPU 4. Both builds used GCC 16.2.1, C++23,
``-march=native`` and Duck's ``--perf --fp --no-ssp --no-lto`` options.
Scheduling, CPU frequency and cache contention can affect small differences.

Float parsing and conversion
============================

Run from the root of a Micron checkout. The filter argument selects one
case and increases its repeat count eightfold. Choose an available core.

.. code-block:: sh

   chef batch --wait duckfiles/float_parse.duck
   chef batch parallel --wait duckfiles/float_bench.duck
   taskset -c 0 bin/benches/float_parse
   taskset -c 0 bin/benches/float_kernels
   taskset -c 0 perf stat -e cycles:u,instructions:u,branches:u,branch-misses:u bin/benches/float_parse prefix_mixed64
   python3 scripts/bench_float_parse.py /tmp/before bin/benches --cpu 0 > /tmp/float.csv

For the paired run, build both executables in the baseline checkout
first and save them in the first directory. Use identical compiler flags.
The two builds in ``benches/results/float_parse_baseline.csv`` used the
Linux master benchmark commit ``a98136a4`` and the optimized implementation
at ``c2c86d8d``. Both used GCC 16.2.1, C++23, native ISA and Chef
``--perf --fp --no-ssp --no-lto`` on logical CPU 0 of a shared i7-5960X.

Each row reports the median of seven alternating pairs of processes. Each
process measures seven samples after two warmups. Picoseconds per call
use the median thread CPU time inside the timed loop. The counters cover
the whole process including setup, divided by nine times the calls per
sample. This matters most for small kernels. The runner checks the count
and checksum for every pair. Separate tests check the results bit by bit.

Workloads
---------

Each synthetic corpus contains 4096 signed or unsigned decimal tokens
with one to three integer digits and a comma delimiter. Strict cases pass
the exact length to ``from_chars``. Prefix cases pass all remaining bytes
to ``format::to_float`` or ``format::to_double``. The suffix gives the
binary width. Short, long and mixed cases have 1–7, 14–16 and 1–17
fractional digits. Exponent cases add a signed exponent to 3–17 digits.
Tail cases have 23–33 fractional digits and exercise discarded digits.

The kernels separate eight and sixteen digit loads, dot compaction, the
bounded scanner, conversion, Clinger scaling, Eisel–Lemire, exact decimal
rounding and shortest output. Input offsets cover all sixteen byte
alignments. The exact rounding cases force the decimal path at a midpoint.
The product kernels measure the candidate calculation alone.

Findings
--------

* Scanning short fractions cost 310 instructions per token before the
  change and 160 after it. The original full block probe often failed at
  the delimiter and left a digit loop. The new path counts the valid
  prefix and reduces up to eight digits at once. After two blocks, it
  continues from the first unread byte. Restarting the general scanner
  on long tails raised the trial count from 529 to 733 instructions.
* Mixed f64 prefix parsing fell from 213 to 129 cycles, 325 to 208
  instructions and 4.25 to 2.24 branch misses per token. Strict mixed
  parsing fell from 159 to 130 cycles. The f32 mixed prefix dropped from
  204 to 147 cycles. All twenty parsing rows retired fewer instructions.
* Prescaled f64 inputs fell from 42 to 16 cycles after replacing a
  variable integer division with a table of exact mantissa limits.
  Ordinary Clinger and Eisel–Lemire conversions were already much
  cheaper than the scanner. Exact decimal rounding still costs over
  2000 cycles for the forced f64 midpoint. The floor reciprocal table
  can produce an ambiguous product at a tie, so that fallback is needed.
* The f32 long strict, tail strict and tail prefix cases took 4%, 8%
  and 10% more cycles respectively. The forced f64 midpoint rose by
  17% with three extra instructions out of roughly 4860. Writer cycles
  rose by 3–6% with unchanged instruction counts. The machine was shared
  and small timing differences varied between runs.

Compiler checks
---------------

Clang 23.1.8 ThinLTO bitcode from Chef ``--clang --obj`` was decoded
with ``llvm-dis``. The check also used Clang ``--asm --no-lto`` and
``objdump -drC -Mintel`` on GCC ``--raw-obj`` output. The probes called
the bounded parser, exact scaler, product and digit readers with unknown
arguments. Stack sizes below exclude the return address and nested calls.

* Both input loads have alignment one in IR. Native code uses word loads
  and unaligned vector loads. The sixteen digit path lowers to
  ``vpmaddubsw`` and ``vpmaddwd``. Prefix length uses the first set
  bit in the bad byte mask. A short final word is loaded from the last
  eight available bytes only when the complete span has that many bytes.
* The normalized 128 bit product lowers to ``mulx`` or ``mul`` and a
  leading zero count. The low product is conditional. The Clinger path
  now has signed conversion after a range check and no runtime integer
  division. Binary32 uses ``vdivss`` or ``vmulss`` with a float power
  table. The original double division and narrowing pair is gone.
  Clang IR keeps ordinary ``fdiv`` even with the fast math build profile.
* Clang keeps the 80 byte scan record in a 120 byte parser frame.
  Inlining the fraction helper reduced its caller from five spill sites
  to three and from 88 to 72 bytes including saved registers. The old
  general scanner used 40 bytes. The exact f64 decimal routine still
  uses 856 bytes in a separate call. GCC inlines the common scan into
  ``try_parse_double`` and reserves 160 local bytes plus six saved
  registers. Register pressure remains around the fallback paths.

Corpus comparison
-----------------

``benches/results/float_corpora.csv`` reports picoseconds per token.
The comparison took 294913 real tokens from five cjson web fixtures and
its generated floats record, preserving each spelling. A harness joined
tokens with commas and checked every end pointer and binary64 value
against Python conversion of the original text before timing. Strict
Micron calls received the token length. Micron prefix, cjson and yyjson
calls started at a known offset. This excludes document indexing and DOM
construction. The table uses five alternating runs per build on CPU 0
with the same seven sample timer. The yyjson column pools both runs.
These measurements are sensitive to load, particularly short tokens.

The cjson columns compare ``784bc61`` and ``55ac02c``. Its reader handles
integers and reals and preserves JSON syntax and type tags. It shares the
bounded digit primitive with Micron and retains its own rounded power
table and exact boundary comparison. The yyjson comparison used
`40bb8a76 <https://github.com/ibireme/yyjson/blob/40bb8a76e6bcd9f0635bb05b467e5eb783efc3cc/src/yyjson.c#L3978-L4596>`_
in an ignored research checkout. That reader stages digit accumulation,
uses exact scaling where possible, refines uncertain products and bounds
the approximation error before a bigint comparison. Its API expects
terminated text. Micron also accepts unpadded spans ending at a page edge.
The upstream source and corpus files are excluded from the library.

String editing and search
-------------------------

Build and run the complete driver or pass one case name to increase the
sample size and isolate its counters. Choose an available core.

.. code-block:: sh

   chef batch --wait duckfiles/string_bench.duck
   taskset -c 6 bin/benches/strings
   taskset -c 6 perf stat -e cycles:u,instructions:u,branches:u,branch-misses:u -- bin/benches/strings heap_remove_dense
   objdump -drC -Mintel bin/benches/strings

The driver uses sixteen seeded 2048-byte rows. Dense inputs contain a
pair of slashes every four bytes and sparse inputs every 256 bytes.
Mutation times include restoring the input in retained storage. The
512-fold repeats start with four bytes and the twofold cases with 32.
The driver checks the checksum over two warmups and seven timed samples.
A case filter multiplies the number of calls per sample by eight.

``benches/results/strings_baseline.csv`` compares the same driver built
against the incoming Linux headers at ``d9f380ca`` and the revised
headers. GCC 16.2.1 used the native C++23 performance recipe without LTO
on an i7-5960X. The values are medians of seven paired runs on logical
CPU 6 with alternating build order. Times are median thread CPU
picoseconds per call. Counters include process startup and setup and
are divided by nine times the reported calls per sample. All paired
checksums matched.

Dense heap pair removal dropped from 139098 to 4655 instructions per call.
The new loop compares adjacent byte vectors and shuffles the surviving
bytes. GCC and Clang emit byte compares and shuffle instructions on this
machine. ARMv7 and AArch64 lower the same packing step to table lookups.
SSE2 uses the bounded search and scalar compaction fallback. Repetition
doubles the filled prefix until the final partial copy. Heap multiplication
by 512 dropped from 16653 to 483 instructions. Sparse substring counting
used 13 percent more instructions while its median time fell slightly.
Small timing differences such as heap removal misses and trimming varied
with host load.

String formatting
-----------------

The same batch builds ``bin/benches/string_format``. Its six cases
take 256-byte views containing embedded zeros, tab stops and repeated
two-byte separators. The prefix case removes one match, and the limited
split takes two matches from the right. All cases include construction
and destruction of the result. ``benches/results/string_format_baseline.csv``
records the median of five filtered runs using the same counters and
normalization as the editing driver. These are absolute measurements
because the old formatter clipped long text and the new overloads had
no equivalent calls in the incoming tree.

.. code-block:: sh

   taskset -c 6 bin/benches/string_format
   taskset -c 6 perf stat -e cycles:u,instructions:u,branches:u,branch-misses:u -- bin/benches/string_format rsplit_all
