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
