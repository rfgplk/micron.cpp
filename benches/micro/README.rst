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

Random number generation
------------------------

Build the 58 cases from the checkout root. An exact case name runs that
case alone with eight times the work per sample. For a comparison, build
the same driver in both trees and pass both executables to the Linux
counter script. Choose a CPU in the process affinity mask. Use
``--haswell`` only for the matching PMU. Omitting it selects the basic
cycle, instruction, branch and branch miss counters.

.. code-block:: sh

   bin/duck batch duckfiles/rng_bench.duck
   taskset -c 6 bin/benches/rng
   taskset -c 6 bin/benches/rng fill_u64_wide
   python3 scripts/bench_rng.py /tmp/rng-before bin/benches/rng --cpu 6 --rounds 5 --haswell > /tmp/rng.csv
   objdump -dC -Mintel bin/benches/rng
   bin/duck batch duckfiles/rng.duck

The driver measures each software engine both one word at a time and
through ``generate``. Distribution and fill cases start from xoshiro256ss
with seed ``0x4f1bbcdcbe293d67``. Cached distributions are constructed
outside the timer. Scalar loops accumulate the result bits. Bulk loops
expose all 1024 outputs to a compiler barrier and sample one per block
for the checksum. The unit is one output element, one byte for
``fill_bytes``, one vector for ``dirichlet`` or one jump for ``jump256``.
The runtime bounds are opaque to the compiler. ``fill_i32_const`` is a
constant-bound control. Hardware seeding is outside the deterministic suite.

``benches/results/rng_micro_baseline.csv`` compares Linux master at
``5b17998b`` (driver with the incoming ``41b0c64b`` headers) and
``6ffce495``. Both used GCC 16.2.1, C++23, native Haswell code generation
and Duck's ``--perf --fp --no-ssp --no-lto`` on a shared Core i7-5960X,
logical CPU 6. The script alternates build order over five rounds.
Each event group has five measurements per build. Each counter is the
median per item across the entire user process, including startup, setup,
two warmups and seven timed samples. Each process also reports median
thread CPU picoseconds per item for just the seven timed samples. The
CSV takes the median of those times across all 15 processes per build.
All paired item counts and checksums matched.

.. list-table:: Median cycles per item on Haswell
   :header-rows: 1

   * - Case
     - Before
     - After
     - Before / after
   * - ``fill_u64_wide``
     - 42.48
     - 8.74
     - 4.86x
   * - ``fill_u32_pow2``
     - 32.70
     - 8.82
     - 3.71x
   * - ``binomial_invert``
     - 142.77
     - 34.44
     - 4.15x
   * - ``cached_40`` (Poisson)
     - 267.88
     - 122.95
     - 2.18x
   * - ``geometric``
     - 100.64
     - 52.22
     - 1.93x
   * - ``normal``
     - 34.32
     - 20.68
     - 1.66x
   * - ``fill_normal_f64``
     - 22.94
     - 17.92
     - 1.28x
   * - ``generate_pcg64``
     - 14.55
     - 12.73
     - 1.14x

Reading the counters
~~~~~~~~~~~~~~~~~~~~

``idq_uops_not_delivered.core`` counts empty front-end delivery slots
when the back end could accept work. ``resource_stalls.any`` counts
cycles stalled for resources. Port and divider events include speculative
work. The units differ and the events can overlap. They cannot be added
to obtain a time breakdown. Instruction costs below come from the HSW
measurements in ``/code/C++/instructions.xml`` dated 2026-03-29. Reciprocal
throughput refers to independent unrolled instructions.

* **Bounded integers.** The 64-bit register DIV takes 32 micro-ops and
  36 retirement slots, with reciprocal throughput of 21 cycles and
  operand-dependent latency up to 94 cycles in the table. The 32-bit
  form takes 10 micro-ops and 9 cycles of reciprocal throughput. Computing
  the rejection threshold once per fill keeps both divisions and the
  branch guarding them out of the loop. For range 2^64 - 1, divider
  events fell from 1.001 to 0.002 per result, retirement slots from
  64.6 to 17.6 and empty delivery slots from 45.3 to 4.1. At range 2^31
  branch misses fell from 0.507 to 0.004. At range 2^63 + 1 the actual
  rejection test still misses about once per result. Single draws retain
  lazy division, and the multiply-high mapping and rejection order agree
  with repeated scalar calls.
* **Binomial inversion.** The old recurrence divided on each visited
  mass. Haswell VDIVSD occupies port 0 with reciprocal throughput of
  8.02 cycles and latency up to 20. At n = 100000 and p = 0.00005,
  caching 16 cumulative probabilities let GCC use four packed double
  comparisons. Divider events fell from 8.145 to 0.007, branch misses
  from 1.116 to 0.013 and resource stall cycles from 49.9 to 5.7 per
  draw. This trades more setup work for cheaper sampling of a reused
  object. The transformed rejection case still uses 6.53 divider events
  per draw.
* **Poisson rejection.** A positive ratio needs one logarithm. A table
  supplies log factorials for rates and counts below 128. At rate 40,
  executed micro-ops on ports 0, 1 and 6 fell from 60.7, 76.2 and 48.2
  to 26.1, 35.6 and 23.9 per cached draw. Empty delivery slots fell
  from 126.5 to 42.0. At rate 1000 the deviance formula avoids
  cancellation near the mode but increases divider events from 2.42 to
  3.49 and resource stall cycles from 35.9 to 46.5. Total cycles still
  fell from 199.2 to 145.9.
* **Normal sampling.** The original four-way double fill occupied 9641
  bytes of machine code. Sharing the two rare Ziggurat paths keeps log
  and exponential work out of the common loop. Checking the unsigned
  magnitude directly also removes redundant sign handling. Scalar
  instructions fell from 58.4 to 39.1 and empty slots from 13.5 to 7.5
  with the same 0.026 branch misses per draw. The remaining conversion
  and multiply cost includes VCVTSI2SD on ports 1 and 5 with four cycles
  of integer-input latency, followed by VMULSD with five cycles of
  latency on port 0 or 1.
* **PCG64.** The even and odd states advance independently by two steps
  with common constants. The loop avoids repeated large immediates and
  spills seen in the four-power expansion. Empty delivery slots fell
  from 12.0 to 6.5 despite a slight increase in instructions. The
  64-bit IMUL and MULX both need port 1, with three cycles to the low
  product and four to the MULX high product. The variable rotate needs
  three micro-ops on ports 0 and 6. These operations remain in the loop.

Shared-core load changes the absolute rates. For example, ``uniform_f32``
went from 6.34 to 7.58 cycles in the full run with identical median
thread times and instruction counts. A separate 13-round comparison
using only the basic events gave 9.75 and 9.70 cycles. The small
slowdowns for ``binomial_direct`` and ``binomial_half`` also reversed in
that run. The CSV retains the original five rounds for every case.

Numerical checks
~~~~~~~~~~~~~~~~

The engine tests compare generated words and state with scalar steps.
The distribution tests also check fill limits and the following word,
scripted extreme inputs, distribution moments and histogram agreement.
The benchmark checksum alone cannot establish stream equality.

Small-mean Poisson and binomial inversion use a bounded upper-tail sum
when a cumulative sum near one would lose the remaining mass. For a
mean below ten, the Chernoff bound on reaching 64 is at most
``exp(54) * (10/64)^64``, below 7.2e-29. At the largest binary64 uniform
the rate-four Poisson quantile is 29 and the n = 100000, p = 0.00001
binomial quantile is 17. The tail uses the original uniform. Poisson
rates at or above 2^63 follow the invalid-rate convention and return
zero. Choose an integer result type wide enough for the sampled counts.
Geometric counts saturate at the result limit.

Raw ``lcg64`` alternates its low bit. Use a generator such as
``xoshiro256ss`` for samplers that draw a sign or count trailing zeros
from the low bits. The raw LCG recurrence is unchanged.

A comparison of Clang declarations through ``<micron/rng.hpp>`` found
the same 259 non-private declarations outside the implementation
namespaces, including default arguments and exception specifications.
GCC reported matching sizes, alignments, trivial copyability, standard
layout and aggregate status for 63 types and specializations on amd64,
i386, ARMv7 and AArch64. Private cache contents changed. Rebuild all
translation units sharing distribution objects together.

Linear algebra
--------------

Run the driver from the checkout root. An exact case name selects one
kernel and multiplies the repetitions by eight. Use a logical CPU in the
process affinity mask. The extended event names in ``--pressure`` are for
Haswell. Omit that option for the portable Linux hardware events.

.. code-block:: sh

   bin/duck batch duckfiles/linalg_bench.duck
   taskset -c 6 bin/benches/linalg
   taskset -c 6 perf stat -e cycles:u,instructions:u,branches:u,branch-misses:u -- bin/benches/linalg qr32
   python3 scripts/bench_micro.py /tmp/linalg-before bin/benches/linalg --cpu 6 --rounds 5 --pressure > /tmp/linalg.csv
   objdump -dC -Mintel bin/benches/linalg
   bin/duck batch duckfiles/linalg.duck

``benches/results/linalg_micro_baseline.csv`` compares the same 49 cases
compiled against Linux revisions ``7b917394`` and ``633ecba8``.
Use the same driver, math benchmark helper and compiler flags for both
binaries. The host was an i7-5960X with SMT enabled, pinned to logical
CPU 6. Both builds used GCC 16.2.1, C++23, native ISA and Duck's
``--perf --fp --no-ssp --no-lto`` recipe. Other workloads shared the host.
Only Linux amd64 was timed.

SplitMix64 with seed ``0xd8129c36524fb807`` generates dyadic inputs. The
fixed symmetric matrices and the Cholesky inputs are strictly diagonally
dominant. Dynamic LU and QR use dense signed inputs. One item is one
complete call including returned objects, temporary allocations and, for
destructive band solves, restoring the inputs. A compiler barrier exposes
the result and a sampled value contributes to the checksum. Each run
checks that the sum is finite and that its value scaled by 4096 and
truncated to an integer repeats across two warmups and seven timed
samples. All paired item counts and checksums matched. Numerical accuracy
is checked separately.

The comparison alternates the order of the binaries over five rounds.
Each event group runs in its own process. ``ps_per_item`` is the median
of the 40 process medians of thread CPU time per build and case. Counters
are medians over five user-mode measurements divided by all nine batches
of calls. They include startup, fixtures and output. Differences between
cycle and time ratios can reflect changes in frequency and sibling load.

Across the 49 cases the median per-case time ratio was 1.26x. Forty
cases exceeded 1.10x. The unchanged 4 by 4 float product, 4 by 4
inverse and two banded solves were slower by less than 1%. These
differences are small relative to the variation on a shared core.

A separate 11-round comparison with the basic events gave 2.50x
for the 16 by 16 float product, 3.93x for the 64 by 64 LU inverse,
3.97x for its SPD counterpart and 2.64x for tall QR. The smaller
``gemm8`` and ``mgs8`` cases varied with host load. Their time ratios
were 0.85x and 0.95x in that run, then 1.26x and 1.10x over 25 rounds.
Both used fewer cycles in all three runs. The CSV retains the original
five rounds with all pressure events for every case.

Register pressure
~~~~~~~~~~~~~~~~~

These are static GCC final RTL references to compiler spill slots
(``%sfp``) and stack usage in bytes. Use the same compiler command that
Duck prints with ``-fstack-usage -fdump-rtl-final`` and compare the
corresponding functions in the dumps and disassembly. Named matrices,
vectors and alignment contribute to the frame. A spill reference in a
loop can execute many times and one on a cold path can execute zero
times. Retired loads and stores in the CSV include all data accesses.

=====================  ==================  ==================
Function or case       Spill references    Frame bytes
=====================  ==================  ==================
gemm4                  16 to 0             576 to 320
gemm8                  38 to 4             1088 to 704
gemm10                 64 to 10            1792 to 1088
sgemm16                99 to 2             2368 to 208 + 1088
gemv8                  24 to 2             512 to 256
right8                 40 to 23            832 to 768
mgs8                   31 to 30            1920 to 1920
qr8                    51 to 13            1664 to 1920
expm for 8 by 8        839 to 4            10624 to 7424
dynamic pivoted LU     213 to 129          480 to 416
dynamic full LU        217 to 132          480 to 384
dynamic column QR      55 to 137           352 to 432
dynamic full QR        87 to 97            352 to 400
=====================  ==================  ==================

Fixed cases include the timed wrapper when GCC inlines the operation.
GCC outlined the revised 16 by 16 float product into a 1088-byte frame
with zero spill references. Both remaining references are in its caller.
The exponential and dynamic decompositions use their own function
frames. Pivoted QR still has high register pressure around the pivot
search, downdate and reflector work. Its larger frame and the additional
branches in some tiled products are costs of the changes.

Haswell observations
~~~~~~~~~~~~~~~~~~~~

The Haswell measurements in ``/code/C++/instructions.xml`` dated
2026-03-29 give a register YMM FMA one micro-op on port 0 or 1, five
cycles of latency and 0.5 cycles reciprocal throughput. Sustaining both
ports on FMAs alone would require ten independent chains. Four rows of
eight doubles or sixteen floats use eight YMM accumulators, leaving
registers for the right operand, broadcasts and temporaries. Two steps of
the reduction loop are unrolled. A memory ``VBROADCASTSD`` and a YMM
``VMOVUPD`` load each use a load port on 2 or 3. A YMM store needs an
address micro-op on 2, 3 or 7 and a data micro-op on 4.

For the front end, divide ``idq_uops_not_delivered.core`` by four times
cycles to estimate the fraction of unfilled delivery slots while the
back end can accept work. For the back end, compare
``resource_stalls.any`` and its reservation station, reorder buffer and
store buffer events with cycles. Port counts include speculative work.
These ratios overlap, come from separate runs and depend on SMT activity.

Each pair is before/after. Cycles and branches are per call. Speedup
uses median thread time. FE is the fraction of unfilled delivery slots.
BE is a rough back-end estimate using the remaining issue slots after
subtracting front-end loss, issued micro-ops and recovery cycles.

.. code-block:: text

   FE = idq_uops_not_delivered.core / (4 * cycles)
   BE = 1 - FE - uops_issued.any / (4 * cycles) - int_misc.recovery_cycles / cycles

The four-slot model can attribute slots used by a sibling thread to
back-end loss. Treat BE as an indication of pressure. Stalls and RS
report measured resource stall cycles and reservation station stall
cycles as percentages of cycles. They can overlap and are separate
from the slot estimates.

===========  ==============  =======  ============  =====  =====  ========  =====
Case         Cycles          Speedup  Branches      FE %   BE %   Stalls %  RS %
===========  ==============  =======  ============  =====  =====  ========  =====
gemm4        62/39           1.72x    2/4           5/7    54/49  14/7      7/2
gemm8        414/352         1.19x    18/23         13/17  59/48  18/5      3/2
gemm10       852/605         1.35x    57/39         3/4    73/48  41/14     9/2
sgemm16      1940/831        2.51x    59/84         2/4    80/52  55/15     5/4
gemv8        127/107         1.20x    2/9           4/6    64/48  28/8      9/1
givens       45/31           1.48x    8/8           2/1    73/74  46/45     12/15
left8        291/230         1.26x    59/9          20/20  48/51  5/10      2/4
right8       405/349         1.19x    58/41         16/17  49/46  8/5       2/2
mgs8         1849/1696       1.11x    110/101       11/11  58/57  31/31     15/19
qr8          4075/2262       1.85x    1164/342      12/10  51/62  14/28     5/18
expm8        12014/8421      1.50x    1442/880      11/14  64/55  36/28     7/9
eigen8       32027/29058     1.14x    2641/1089     5/2    70/80  48/59     37/48
frobenius64  75631/7605      11.72x   6396/487      1/3    83/57  69/38     20/18
norm1_64     19634/3658      6.59x    5880/692      4/6    60/59  28/34     10/20
inv64        1553610/405392  3.96x    145175/68006  5/7    73/54  47/19     3/7
solve32x12   152335/86228    1.81x    36459/30919   13/13  55/46  29/15     8/7
chol64       192778/100083   1.92x    17893/22249   7/7    67/54  36/20     2/5
spd_inv64    1542072/360894  4.45x    111037/48697  5/7    75/55  54/30     6/15
qr64x16      460791/175058   2.63x    51457/22448   7/7    70/59  39/22     6/4
colpiv32     83481/69373     1.21x    15097/15878   13/15  52/49  11/10     2/2
fullqr32     110263/107560   1.12x    30587/31461   20/18  39/43  9/7       4/2
svd64x16     764537/412483   1.90x    44837/25071   6/6    57/59  17/22     10/17
tridiag      5894/5935       0.99x    458/331       3/3    80/81  52/52     42/47
gband        22726/22809     0.99x    7452/4814     6/7    51/53  12/12     1/2
===========  ==============  =======  ============  =====  =====  ========  =====

* **16 by 16 float product.** Retired loads fell from 919 to 415 per call
  and stores from 179 to 112. Store buffer stalls also fell from 111 to
  43 cycles. Extra loop branches cost little here, with about 0.44 misses
  in either build. The revised code averaged 0.69 executed micro-ops per
  cycle across ports 0 and 1 combined. Data movement was the clearest
  bottleneck. The front end left only 4% of delivery slots empty and
  the two arithmetic ports still had spare capacity.
* **8 by 8 double product.** The tiled loop loads less data but retires
  more instructions and branches. The store buffer stall count fell from
  24 to 10 cycles. Missing delivery slots rose from 219 to 239 per call,
  so this case became more sensitive to front-end delivery. The 4 by 4
  float specialization was unchanged as a control.
* **Reflectors and rotations.** The fixed left update runs its dense
  rows without testing each vector entry twice. The right update processes
  independent rows together. Ordinary Givens inputs use a single reciprocal
  length with the ratio formula retained for exceptional scales. Divider
  micro-ops fell from 3 to 2. The instruction table gives both ``VDIVSD``
  and ``VSQRTSD`` 20 cycles latency and about 8 cycles reciprocal
  throughput on port 0. Modified Gram-Schmidt limits unrolling across
  columns and splits long dot products into four independent reductions.
* **Symmetric Jacobi.** Contiguous rotations and mirroring remove two
  index comparisons per element. The remaining dependent square roots
  and divisions keep the reservation station busy, with about 702
  divider micro-ops per 8 by 8 call. Reservation station stalls rose
  from 37% to 48% of cycles even as total cycles fell.
* **Batched solves.** LU and Cholesky inverses solve a permuted or
  ordinary identity in the result. For 64 by 64 LU the retired load count
  fell from 635 thousand to 208 thousand and stores grew from 70 thousand
  to 99 thousand. Cholesky uses the unused triangle for contiguous updates.
  It also trades more stores for fewer loads. On a 64 by 64 input,
  its loads fell from 92 thousand to 38 thousand while its stores rose
  from 4 thousand to 22 thousand. The non-cancellable partial
  LU solver batches multiple responses. The overload accepting a callback
  preserves the cancellation checks between columns. The matrix exponential
  directly solves its Padé system.
* **Factorizations.** Householder QR reuses scratch and updates the
  transposed orthogonal factor by rows. For 64 by 16, loads fell from
  about 178 thousand to 79 thousand. Jacobi SVD keeps both sets of columns
  transposed during its sweeps. On the same shape, stores fell from
  123 thousand to 37 thousand. Column and full pivot QR have slightly
  more branches but both reduced memory traffic.
* **Norms.** The contiguous Frobenius case reuses the BLAS norm with
  scaled handling for extreme magnitudes. Divider micro-ops fell from
  about 4100 to 3 per call including startup. The entrywise one-norm
  skips the scan for a scale factor.
* **Banded systems.** Peeling the last tridiagonal pivot and bounding
  general band updates once per pivot removed branches. A serial pivot
  dependency remains in the tridiagonal solve. The general band case
  also retired more loads and stores.

Numerical and interface checks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The tests in ``tests/rigor/math_linalg_kernels.cpp`` check seeded products
against scalar sums, inverses against the identity, and factorizations by
reconstruction and orthogonality. They exercise padded storage, independent
response scales, failed Cholesky pivots, wide SVD and clustered or reversed
diagonal eigenpairs. Direct wide SVD now writes only the documented
minimum of the two dimensions in singular values. Reflectors can use a
different scale for the vector and beta while representing the same
transformation. Reduction order and the signs of eigenvectors can change.

Clang found the same 405 public declarations across the CPU linear algebra
headers, including template constraints, defaults and exception
specifications. GCC gave identical sizes, alignments, field offsets,
standard-layout status, trivial copyability and aggregate status for
114 float and double specializations on amd64, i386, ARMv7 and AArch64.

Roots and logarithms
---------------------

``roots_logs.cpp`` measures scalar and packed square roots, reciprocal square
roots, cube roots, integer-degree roots and logarithms. A run uses 1024
positive values from 0.125 to 8, generated from seed ``0x184b9e57c73a8d1b``.
The variable degree ranges from 5 through 36. The unsigned square root
uses all 64 input bits. Each sample covers 256 passes when a case is
selected and 16 when listing all cases. Time is the median of seven thread
CPU samples after two warmups. The checksum is a coarse repeatability
check. The rigor tests check numerical accuracy independently.

Reproduce the paired run from the checkout root on Haswell. Select a CPU
in the process affinity mask. The reference revision is on master.

.. code-block:: sh

   before=$(mktemp -d)
   git archive 3e530de0 src micron benches/_math_bench.hpp | tar -xf - -C "$before"
   bin/duck build benches/micro/roots_logs.cpp -i "$before" -i "$before/src" --std c++23 --perf --fp --no-ssp --no-lto --def MICRON_BENCH_BEFORE -o "$before" -f
   bin/duck batch duckfiles/roots_logs_bench.duck
   python3 scripts/bench_micro.py "$before/roots_logs" bin/benches/roots_logs --cpu 6 --rounds 5 --pressure
   objdump -dC --no-show-raw-insn -Mintel bin/benches/roots_logs
   taskset -c 6 perf stat -e cycles:u,other_assists.avx_to_sse:u,other_assists.sse_to_avx:u bin/benches/roots_logs rsqrt_fast_f32
   bin/duck batch duckfiles/roots_logs.duck
   bin/duck batch duckfiles/roots_logs_cross.duck

The prior revision uses ``pow(x, 1/n)`` for general roots. Its ``vcbrt``,
``vroot4``, ``vroot5`` and ``vlog1p`` rows are scalar controls because it
lacked those packed entry points. ``cbrt`` measures the legacy public
functions and ``cbrt_kernel`` calls the numerical kernel directly.

Haswell measurements
~~~~~~~~~~~~~~~~~~~~~

``benches/results/roots_logs_micro_baseline.csv`` summarizes five paired
rounds by median. Each event counts the whole process in user mode,
divided by nine times the results per sample. Startup and output costs
are visible for short kernels. Counter groups run separately.
Measurements used GCC 16.2.1 on logical CPU 6 of a shared Core i7-5960X
with simultaneous multithreading. Frequency and sibling activity varied
between samples. Small timing differences may be noise.

==================== ========= ========= ============ ============
Case                    Old ns    New ns    Old insns    New insns
==================== ========= ========= ============ ============
sqrt_f64                  3.52      3.57         16.2          4.6
sqrt_u64                  3.61      3.65         21.9         16.0
rsqrt_fast_f32           50.74      1.44         26.0         13.2
rsqrt_fast_f64            7.42      4.18         20.2         23.2
vrsqrt_f32                0.16      0.27          2.1          3.1
cbrt_kernel_f64          35.27      6.86        102.3         37.2
root4_f64                22.92      7.06        125.6          7.6
root5_f64                22.76     14.10        125.6         76.2
root_variable_f64        30.05     15.92        160.4         93.2
log_cr_f64               71.94     13.65        220.4         78.3
log1p_f64                 8.49      7.61         54.3         49.2
vlog_f32                  1.71      0.69          6.8          5.7
vlog_f64                  4.73      2.32         16.4         14.2
==================== ========= ========= ============ ============

Each time and instruction count is per element. A separate transition
probe measured 2097165 AVX to SSE assists and 2097152 SSE to AVX assists
in the original fast float reciprocal root. Replacing legacy ``rsqrtss``
in AVX builds with ``vrsqrtss`` reduced both to zero. The packed float
reciprocal root now checks for exceptional lanes and pays a measurable
cost on ordinary inputs. Exact square root and double reciprocal square
root still use the hardware square root and division units.

The HSW entries in ``/code/C++/instructions.xml`` give register-form
``vdivpd ymm`` a reciprocal throughput of 16.13 cycles and a longest
latency of 35 cycles. The packed double log now uses independent polynomial
pairs and fused multiply-add instructions, which can issue every half
cycle on ports 0 and 1. Its disassembly drops one packed divide and two
integer lane extractions. One mask test handles exceptional lanes. In the
warmed comparison below, port 0 and port 1 averaged 0.402 and 0.392
micro-ops per cycle for double log, and 0.445 and 0.444 for float log.
The counters show balanced use of these ports under this workload.
They do not establish peak throughput on an idle core.

The old double cube-root wrapper contained an unsigned 64-bit divide in a
fallback block. The HSW entry gives it 32 micro-ops and 21 cycles of
reciprocal throughput. The revised wrapper contains no integer or floating
divides. Scalar double ``log1p`` also loses a divide. A variable-degree
root keeps one scalar floating divide for the reciprocal of the degree
on ordinary inputs. The fourth and fifth roots fold the degree at compile
time. The unsigned square root corrects the candidate against the original
integer, including the case where the square wraps at the 64-bit boundary.

Library comparisons
~~~~~~~~~~~~~~~~~~~

``benches/results/roots_logs_vs_haswell.json`` records the instruction
costs, static wrapper counts, 204 timings with sampled errors, and warmed
Micron counters. Each group uses identical seeded inputs. It alternates
implementation order over nine runs of 768 passes. The reference is
the system long-double operation rounded to the lane precision. The
reported ULPs describe that sample and can include double rounding.
The approximate quick variants use the scaled error criterion.

.. code-block:: sh

   export DUCK=bin/duck
   python3 scripts/fetch_vs_math.py
   python3 scripts/run_vs_math.py --asm
   python3 scripts/run_vs_math.py sqrt rsqrt cbrt root4 root5 root_variable log log2 log10 log1p --baseline "$before" --cpu 6 --passes 768 --repeat 9 --perf --json
   for shape in f32_4 f32_8 f64_2 f64_4; do
     python3 scripts/run_vs_math.py sqrt rsqrt cbrt root4 root5 log log2 log10 log1p --precision "${shape%_*}" --lanes "${shape#*_}" --impl micron --impl libm --impl aocl --cpu 6 --passes 768 --repeat 9 --perf --json
   done

The comparison uses glibc's scalar ``rootn`` and ``rsqrt`` when exported.
AOCL-LibM and fdlibm use powers and reciprocal square roots composed
from their scalar functions. The vector comparisons use libmvec and
AOCL where those libraries export the selected width. For fixed root
degrees the AOCL vector benchmark uses ``powx`` with a scalar exponent.
The JSON identifies the method for each implementation.

The public ``micron::math::nth_root(x, n)`` takes a signed 64-bit degree.
Zero degree and even roots of negative nonzero values return NaN.
Negative degrees take the reciprocal. Odd degrees preserve the sign
of zero. Packed calls take one degree for the whole packet.
WebAssembly uses native float and double square roots and SIMD128
square roots when enabled. Wider packets are handled in 128-bit chunks.
Extended precision keeps the software binary128 implementation.

Spline construction and evaluation
----------------------------------

The 51 cases in ``splines.cpp`` cover scalar lookup, ordered and shuffled
batches, derivatives, integrals, construction, smoothing, adaptive knots,
B-splines, curves and tensor products. The one-dimensional cubic cases
use 257 knots unless the case names a different interval count. The
default query set has 4096 elements. ``cubic_sorted_4`` has four queries
per interval. ``cubic_checked`` includes the order check and
``cubic_sorted`` calls the sorted entry point directly. ``adaptive``
includes sampling the fit at the original knots. Construction times are
per input knot, arc sampling times per output point and other times per
query.

Reproduce the Linux measurements with the same driver against both
header trees. The baseline is the last master commit before this pass.
Select a CPU allowed by the local affinity mask. The pressure events
require a Haswell PMU and permission to use perf.

.. code-block:: sh

   before=$(mktemp -d)
   git archive 7209e52b src micron benches/_math_bench.hpp | tar -xf - -C "$before"
   bin/duck build benches/micro/splines.cpp -i "$before" -i "$before/src" --std c++23 --perf --fp --no-ssp --no-lto -o "$before/bin" -f
   bin/duck batch duckfiles/splines_bench.duck
   python3 scripts/bench_micro.py "$before/bin/splines" bin/benches/splines --cpu 6 --rounds 5 --pressure
   objdump -dC --no-show-raw-insn -Mintel bin/benches/splines
   bin/duck batch duckfiles/splines.duck
   bin/duck batch duckfiles/splines_cross.duck

The driver measures thread CPU time, discards two warmups and takes the
median of seven samples. The filtered invocation runs more passes than
the case listing. The comparison alternates build order, checks item
counts and weighted checksums, and reports medians across the runs.
Hardware events cover the entire process, including setup and checksum
work, divided by the number of items across all nine samples.
``benches/results/splines_micro_haswell.csv`` records these results for
GCC 16.2.1 on logical CPU 6 of a shared Core i7-5960X. Sibling activity
and clock speed varied between measurements.

======================= ========== ========== ============ ============
Case                        Old ns     New ns    Old insns    New insns
======================= ========== ========== ============ ============
cubic_coherent_f64           5.482      5.684         44.8         45.0
cubic_random_batch_f64      29.082     12.188        122.6         65.2
cubic_sorted_f64             1.917      0.968         15.2          8.0
cubic_long_run_f32           0.600      0.134          8.0          1.9
cubic_derivative             7.175      1.326         48.5         11.4
quintic_sorted               5.282      1.286         50.3         12.9
build_steffen               25.050     10.098         91.1         54.8
adaptive                   241.315     93.011       1481.7        608.8
power_integral            4434.990    776.467      32045.5       5380.0
deboor_3                    51.263     41.560        189.2        170.6
deboor_sorted               21.609     11.835        123.8         22.3
nurbs_derivative           232.038     48.607       1378.3        352.6
bezier_3                    21.857      6.137        237.3         69.2
gradient                   446.527     75.525       2198.0        667.3
======================= ========== ========== ============ ============

On a scalar lookup miss the Haswell disassembly uses memory operands
for ``vucomisd`` followed by ``cmovae``. Two packed compares, two
``vmovmskpd`` instructions and ``tzcnt`` finish the last eight double
intervals. The HSW measurements in ``/code/C++/instructions.xml`` place
the compares and bit scan on port 1 and the mask extracts on port 0.
The shuffled batch interleaves four searches. Retired branches fell
from 22.39 to 4.96 per query and misses from 0.385 to 0.015.

For sorted runs, independent Horner chains let fused multiply-adds issue
on ports 0 and 1. Haswell lists five cycles of latency and 0.50 cycles
of reciprocal throughput for register ``vfmadd132ps ymm``. The long float
run measured 0.374 and 0.457 micro-ops per cycle on those ports. The
counters were collected in separate groups, so these ratios estimate
utilization and cannot establish peak throughput.

Scalar cubic de Boor evaluation uses three ``vdivpd xmm`` instructions
for the six ratios on a positive span. Each has the same 8.02-cycle
reciprocal throughput as one ``vdivsd`` on Haswell. Divider micro-ops
fell from 6.02 to 3.02 per query. Steffen construction reuses neighboring
secants and computes only the two PCHIP endpoint slopes. It went from
5.52 to 1.92 divider micro-ops per knot. Both object files contained
integer divides in allocator code. The inspected spline arithmetic
contained none.

WebAssembly SIMD128 evaluates polynomial packets with a compensated
multiply-add. Lanes outside its safe exponent range or with an inexact
residual sum use the scalar fused operation. Run the cross-target
manifest to check both Wasm modes.

Spline library comparisons
~~~~~~~~~~~~~~~~~~~~~~~~~~

The elementary math libraries in ``run_vs_math.py`` have no equivalent
spline interfaces. The hosted comparison uses GSL 2.8 for linear,
natural cubic and Akima interpolation, Boost.Math 1.90 for PCHIP,
Makima and cubic and quintic Hermite interpolation, and Eigen 5.0.1 for
cubic B-splines. Only this benchmark needs their development headers and
the GSL libraries. Use ``--impl gsl``, ``--impl boost`` or ``--impl eigen``
to run a subset.

.. code-block:: sh

   python3 scripts/run_vs_splines.py --baseline "$before" --arch haswell --cpu 6 --passes 128 --repeat 9

``benches/results/splines_vs_haswell.csv`` separates scalar and batch
calls. Each input set contains 2048 double queries on 257 data points
or control points. Construction is outside the measurement. The driver
checks every output against the corresponding library before timing,
then alternates library order over nine runs. The difference column
measures agreement on these inputs. It does not bound interpolation
error on other curves.

Across the 16 family and query-order combinations, the largest absolute
difference was 4.45e-16 or less. For shuffled natural cubic queries,
scalar Micron took 16.03 ns against 45.20 ns for GSL. PCHIP took 16.12 ns
against 30.86 ns for Boost.Math. Cubic B-splines took 28.64 ns against
81.57 ns for Eigen. Two small slowdowns relative to the old headers were
coherent scalar double cubic queries in the microbenchmark and sorted
scalar linear queries in the library comparison, both about four percent.
