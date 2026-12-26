# Micron BLAS on Haswell

Single thread, Intel Core i7-5960X, GCC 16.2.1, 2026-12-26.

## Updated kernels and paired measurements

**At f32 128³, row-major NN increased from 67.07 to 107.49 GFLOP/s.** The same run measured 96.95 for BLIS and 96.34 for OpenBLAS. The new path uses 154,667 cycles per product, down from 248,210. These are warm, single-thread measurements on the i7-5960X. The [original survey](#original-survey) below describes the implementation before these changes.

[All GEMM measurements](blas_haswell_gemm.csv) · [All DOT and NRM2 measurements](blas_haswell_reductions.csv) · [Reproduce the comparison](#reproduce-the-comparison)

### Single precision GEMM

The table gives GFLOP/s through the public API at 128³. Speedup is the ratio of old to new median cycles. NN, NT, TN and TT use row-major data with the indicated transposes. The scaled product uses α = 0.75 and β = −0.5. The column-major case uses NN.

| Product | Before | Micron | BLIS | OpenBLAS | Speedup |
|---|---:|---:|---:|---:|---:|
| NN | 67.07 | 107.49 | 96.95 | 96.34 | 1.60× |
| NT | 64.51 | 103.79 | 68.44 | 92.57 | 1.61× |
| TN | 69.62 | 100.14 | 71.48 | 95.24 | 1.43× |
| TT | 66.24 | 93.17 | 93.93 | 91.10 | 1.40× |
| NN scaled | 66.85 | 105.36 | 97.52 | 94.92 | 1.58× |
| Column-major NN | 52.50 | 107.82 | 96.46 | 95.06 | 2.06× |

[Dispatch](../../src/math/blas/bits/impl.hpp#L1077) accepts f32 and native float with M, N and K each in 8…256. It treats column-major C as the transposed product with operands reversed. After this step C must have unit column stride, an even row count and a column count divisible by the SIMD width. Other cases retain the existing paths. At 128³, the raw row call reached 107.38 GFLOP/s, native float 106.86, and the forced blocked control 70.13.

[The kernel](../../src/math/blas/bits/impl.hpp#L994) packs a strip of B into at most 16 KiB on the stack and reads A directly. Each full Haswell tile covers 6×16 outputs. Two or four remaining rows and one remaining eight-column vector use narrower instantiations. NEON uses 6×8 and four-column tails. With nonunit A column stride and K above 96, [the driver](../../src/math/blas/bits/impl.hpp#L1062) uses depths of 48 to improve cache reuse. Only the first block applies β. The [scalar packed fallback](../../src/math/matrix/pack.hpp#L394) also skips the old C value for β = 0, including when it contains NaNs.

GCC emits two vector loads, six broadcasts and twelve vector FMAs per full K step, with no accumulator spills in the NN loop. The counters below cover the entire call including packing. The reduction in instructions and lower back-end stall fraction explain the gain even as the front-end fraction rises. Port counts are executed micro-operations per cycle summed over each pair of ports.

| f32 NN 128³ | FLOP/cycle | Instructions per call | Front-end bound | Back-end bound | Retiring | Ports 0 + 1 | Ports 2 + 3 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Before | 16.90 | 785k | 1.5% | 19.6% | 77.2% | 1.14 | 1.55 |
| Micron | 27.12 | 547k | 6.9% | 5.4% | 86.3% | 1.71 | 1.19 |
| BLIS | 24.49 | 545k | 2.0% | 18.3% | 78.4% | 1.51 | 1.20 |
| OpenBLAS | 24.18 | 573k | 1.9% | 14.6% | 83.4% | 1.55 | 1.29 |

The one-vector tail raises 8×8×256 from 4.67 to 42.54 GFLOP/s and 120³ from 67.32 to 105.21. NN at 256³ reaches 109.55. The 255³ and 257³ fallbacks remain close to their original 52 and 55 GFLOP/s. At 256³, TN and TT lose about 2% compared with the old driver. TT at 128³ is within 1% of BLIS. Larger strided products are the clearest reason to revisit the crossover.

### Level 1 reductions

The table gives cycles per element. Smaller is better. The stride-two test passes constant increments to Micron, while CBLAS receives runtime arguments. The effect of inlining is part of this comparison. The NRM2 rows use the range-safe public function. The separate `fast` control in the CSV is unchanged.

| Operation | Elements | Before | Micron | BLIS | OpenBLAS | Speedup |
|---|---:|---:|---:|---:|---:|---:|
| f32 DOT | 1,024 | 0.160 | 0.150 | 0.338 | 0.193 | 1.07× |
| f32 DOT | 4,194,304 | 1.716 | 1.707 | 1.724 | 1.722 | 1.01× |
| f32 DOT stride 2 | 1,024 | 4.892 | 0.624 | 3.159 | 1.734 | 7.84× |
| f32 NRM2 | 1,024 | 7.037 | 0.424 | 3.155 | 0.912 | 16.59× |
| f32 NRM2 | 4,194,304 | 7.359 | 1.273 | 3.441 | 1.565 | 5.78× |
| f64 DOT | 1,024 | 0.314 | 0.267 | 0.482 | 0.356 | 1.18× |
| f64 DOT | 4,194,304 | 3.639 | 3.683 | 3.620 | 3.619 | 0.99× |
| f64 DOT stride 2 | 1,024 | 4.905 | 1.031 | 3.204 | 1.488 | 4.76× |
| f64 NRM2 | 1,024 | 8.930 | 1.078 | 10.633 | 1.045 | 8.29× |
| f64 NRM2 | 4,194,304 | 8.835 | 2.575 | 22.087 | 2.757 | 3.43× |

[Contiguous DOT](../../src/math/blas/level1.hpp#L75) uses eight independent AVX2 FMA chains for sufficiently long inputs. The f32 path folds partial results every 4,096 elements. Its relative error at 4,194,304 elements dropped from 1.93 × 10⁻⁵ to 3.00 × 10⁻⁶ on this seed. [Strided DOT](../../src/math/blas/level1.hpp#L1453) also uses eight partial sums, breaking the single dependent chain. The gains depend on size. At 128 elements, contiguous f32 took 0.204 cycles per element versus 0.190 originally, about two extra cycles per call. Contiguous f64 at 16 elements rose from 0.649 to 0.673 cycles per element. A separate nine-round repeat confirmed both small regressions. At 4,194,304 elements both precisions spend over 90% of slots back-end bound and throughput barely changes.

[NRM2](../../src/math/blas/level1.hpp#L1151) widens f32 to double before squaring. GCC vectorizes the independent sums using `vcvtps2pd` and packed double FMAs. For f64, a magnitude check on each group of 1,024 values lets the common case avoid division. Any nonzero magnitude outside 2⁻⁵¹¹…2⁴⁷⁹, infinity or NaN selects the scaled algorithm for the whole input. This protects both the square and the sum. Extreme inputs can therefore cost more than the random samples here.

At 4,194,304 f32 elements, the original norm missed the independent integer-based reference by 0.1414%. The new relative error was 2.44 × 10⁻⁸, the same as BLIS and OpenBLAS. The reduction order changed, so individual floating-point results can differ. The error depends on the input.

### Reproduce the comparison

The updated kernels are in `5965bdab` and `17bdd1c5`. The two CSVs pair them with the original adapter from `df94dc84` as `baseline`. We used the [same reference revisions and build flags](#reproduction-and-limitations) as the survey. The driver rotates the programs on logical CPU 7 and rejects counter batches with less than 95% of reference clocks spent without an active SMT sibling. GEMM uses seven rounds and reductions six, with five samples per round. Counter fractions are estimates from separate event groups. Across the 271 GEMM and 148 reduction measurements, the median reported MAD was 0.95% and 0.64% respectively. Four reduction rows exceeded 5%, including the old 128-element f64 DOT and the corresponding OpenBLAS control.

The 888 strict output checks covered 252 distinct cases. All 54 f32 GEMM outputs from the public entry point matched OpenBLAS on these seeded inputs. The paired run permits a warning only for the historical f32 NRM2 discrepancy in the explicitly supplied baseline. Adding `--strict` to that comparison rejects the old binary.

```sh
scripts/build_blas_vs.sh
prior=$(mktemp -d "${TMPDIR:-/var/tmp}/blas-before.XXXXXXXX")
git archive df94dc84 src benches/versus/v_blas_micron.cpp benches/versus/v_blas.hpp | tar -xf - -C "$prior"
ln -s "$PWD/external" "$prior/external"
ln -s src "$prior/micron"
mkdir "$prior/bin"
bin/duck build "$prior/benches/versus/v_blas_micron.cpp" --std c++23 --perf --fp --no-ssp --no-lto \
  -i "$prior" -i "$prior/src" -o "$prior/bin"
baseline="$prior/bin/v_blas_micron"
python3 scripts/compare_blas.py --cpu 3 --strict --check
coresched new -- python3 scripts/compare_blas.py --cpu 7 --min-solo 0.95 --samples 5 --baseline "$baseline" \
  --pipeline --precision f32 --ops nn nt tn tt beta col > /var/tmp/blas_haswell_gemm.csv
coresched new -- python3 scripts/compare_blas.py --cpu 7 --min-solo 0.95 --samples 5 --baseline "$baseline" \
  --perf --rounds 6 --ops dot dot2 nrm2 > /var/tmp/blas_haswell_reductions.csv
```

## Original survey

The remainder describes the pre-optimization source. Use `df94dc84` for the original driver, line numbers and experiments.

[All 830 measurements](blas_vs.csv) cover 234 combinations of operation, dimensions and precision, including 128 additional Micron controls. The library sources were unchanged. [Reproduction and limitations](#reproduction-and-limitations) are below.

[GEMM results](#gemm-through-the-public-entry-points) · [Dispatch](#library-front-end) · [Packing and kernels](#gemm-back-end) · [CPU counters](#cpu-front-end-and-execution-ports) · [Level 1](#level-1) · [Level 2](#level-2) · [Structured level 3](#structured-level-3)

## Where to start

1. **Route thin products to the kernels already in the library.** A 512×512 matrix times one column took about 16 times as long through double GEMM as through GEMV. Both produced identical outputs. The raw row entry point also has a fast rank-one case that the view entry point misses.
2. **Fix the intermediate double GEMM path.** On this compiler, disabling loop unrolling at one location improved 128³ from 28.57 to 40.54 GFLOP/s in a paired experiment. The existing packed driver with reused workspace reached 42.46 in the main comparison. Keep the small path for tiny matrices.
3. **Make tile selection consistent for native C++ types.** At 512³, substituting `double` for `f64` more than doubled elapsed CPU time. Substituting `float` for `f32` more than tripled it. The difference originates in compile-time tile selection.
4. **Reuse GEMM for structured level 3 operations.** These have the largest sustained gaps. At 256³, double SYMM reached 0.80 GFLOP/s against 46.34 and 48.32. The present loops do a scalar reduction for each output.
5. **Improve the single-precision tile and transposed GEMV.** The 8×8 tile spends many instructions loading and broadcasting operands. Transposed GEMV copies panels that it reads once. Both costs are visible even with warm data.
6. **Treat the long-vector single-precision norm as a numerical issue.** Its relative error was 0.1414% against an independent integer sum. Keep a range-safe implementation when improving throughput.

## GEMM through the public entry points

These are median GFLOP/s on thread CPU time, higher is better. Dimensions are M×N×K, with a single dimension for square problems. NN means row-major, no transpose, α = 1 and β = 0. Micron uses the ordinary `level3::gemm` view API with its own floating types. BLIS and OpenBLAS use their CBLAS entry points. Each includes its normal dispatch, allocation and packing.

| NN | Micron f64 | BLIS d | OpenBLAS d | Micron f32 | BLIS s | OpenBLAS s |
|---|---:|---:|---:|---:|---:|---:|
| 8 | 9.57 | 1.03 | 7.90 | 2.95 | 1.02 | 25.28 |
| 16 | 24.23 | 6.80 | 20.18 | 6.42 | 7.77 | 61.10 |
| 24 | 29.19 | 18.11 | 26.51 | 9.38 | 20.75 | 71.05 |
| 31 | 6.80 | 24.34 | 21.51 | 7.88 | 24.11 | 37.50 |
| 32 | 29.97 | 27.39 | 27.78 | 42.85 | 39.99 | 52.84 |
| 33 | 11.84 | 24.31 | 25.35 | 19.98 | 33.06 | 47.86 |
| 64 | 29.31 | 47.15 | 35.99 | 58.11 | 89.97 | 77.40 |
| 128 | 28.59 | 47.69 | 42.97 | 66.29 | 95.72 | 96.32 |
| 192 | 28.16 | 50.38 | 47.14 | 73.35 | 91.85 | 102.78 |
| 248 | 27.67 | 45.47 | 49.41 | 76.27 | 93.83 | 105.12 |
| 255 | 34.69 | 43.22 | 43.00 | 49.90 | 93.32 | 94.19 |
| 256 | 43.85 | 45.17 | 47.36 | 74.82 | 97.79 | 104.12 |
| 257 | 31.84 | 38.73 | 44.03 | 57.31 | 86.62 | 100.63 |
| 512 | 42.60 | 44.26 | 49.33 | 72.00 | 99.02 | 102.23 |
| 768 | 42.90 | 45.95 | 51.52 | 72.26 | 102.94 | 106.77 |
| 512×1×512 | 0.70 | 10.88 | 2.42 | 0.69 | 21.62 | 7.00 |
| 1×512×512 | 9.81 | 10.98 | 2.48 | 20.06 | 21.75 | 4.97 |
| 32×512×256 | 25.51 | 20.95 | 34.04 | 49.76 | 42.78 | 73.10 |
| 512×32×256 | 28.03 | 49.46 | 34.24 | 57.09 | 98.72 | 84.73 |

At 512³ the double path delivers 96% of BLIS and 86% of OpenBLAS throughput. The single path delivers 73% and 70%. Shapes with the same FLOP count can reverse the ranking. A single average would depend heavily on the workload mix.

## Library front end

### What the call actually does

- [View GEMM](../../src/math/blas/level3.hpp#L75) resolves transpose tags and computes dimensions and strides. It tests the address ranges of C against A and B. Overlap uses a temporary matrix and a final β merge. These measurements use disjoint buffers. [Raw row GEMM](../../src/math/blas/level3.hpp#L131) handles K = 1 directly, then delegates other products to a separate general entry point. The raw and view calls are close for ordinary NN, e.g. 28.48 and 28.59 at 128³ double. Removing the overlap check would sacrifice semantics for little measured benefit.
- [The general dispatcher](../../src/math/blas/bits/impl.hpp#L932) first tries AVX2/FMA double 4×8 when M is divisible by 4, N by 8, C has unit column stride and 1 ≤ K ≤ 1024. It requires MNK strictly below 256³ if the effective A column stride is one, otherwise below 64³. Despite the nearby comment, [this kernel](../../src/math/blas/bits/impl.hpp#L743) packs each eight-column B strip into a fixed 64 KiB stack buffer. It reads A directly.
- [The packed fallback](../../src/math/matrix/pack.hpp#L2919) requires floating point, all dimensions at least 8 and MNK ≥ 32³. Its additional strided check for all dimensions ≥ 64 already satisfies that test for ordinary sizes. The remaining i,p,j loop scales or clears C first and unrolls j by four. This explains the jumps at 31, 32 and 33. At 31 the generic loop runs. At 32 double takes 4×8 and single takes full packed tiles. At 33 both precisions take packed tiles with edges.
- [Aligned GEMM](../../src/math/blas/level3.hpp#L157) is a separate contract with separate kernels and lazy thread-local panels. A 64-byte-aligned buffer passed to the normal entry point still uses the normal path. The aligned experiments and mixed, batched and complex APIs are outside these timings.

### Which choices matter

| Same problem | Ordinary view | Micron control | Interpretation |
|---|---:|---:|---|
| f64 256×256×1 | 48.57 µs | 19.69 µs raw row | Share the rank-one loop after checking overlap |
| f32 256×256×1 | 11.64 | 15.56 raw row | Same opportunity in single precision |
| f64 512×1×512 | 0.70 | 11.34 GEMV N | Forward a single output column |
| f32 512×1×512 | 0.69 | 22.54 GEMV N | Same data and bitwise-equal result |
| f64 column-major 512³ | 31.45 | 42.44 swapped views | Compute Cᵀ = BᵀAᵀ with contiguous output rows |
| f32 column-major 512³ | 58.45 | 72.68 swapped views | No physical transpose needed |
| f64 512³ | 42.60 | 20.52 native double | Generic 4×4 packed tile |
| f32 512³ | 72.00 | 22.66 native float | Generic 4×4 packed tile |
| f32 32³ | 42.85 | 53.33 reused workspace | Allocation matters for small packed work |
| f32 512³ | 72.00 | 69.42 reused workspace | Reuse alone gives no reliable large-size gain |

Values without units are GFLOP/s. The single-column controls use the matching `gemv_n` rows in the CSV. NN with N = 1 otherwise updates one scalar repeatedly through the inner fallback. Its f64 path retires approximately 14.6 instructions per FLOP against 0.35 for BLIS. For M = 1 the existing contiguous j loop is already competitive. Check both orientations, increments, α, β, transposition and aliasing before sharing paths.

**Type selection.** [The amd64 GCC C++23 aliases](../../src/types.hpp#L149) are `_Float32` and `_Float64`. [The base tile traits](../../src/math/matrix/pack.hpp#L39) default to 4×4, and [the GEMM overrides](../../src/math/matrix/pack.hpp#L2454) specialize on exact types. [The later size-based dispatch](../../src/math/matrix/pack.hpp#L2872) cannot recover the optimized shape once the packers selected 4×4. The 128³ native double result of 28.53 is consistent with the earlier size-based 4×8 path bypassing these traits. Use a single compile-time mapping for supported equivalent floating types in packing, capacity and dispatch. Preserve alias-safe loads and avoid duplicate specializations on Clang where the aliases already coincide. Include GCC native and Micron types in regression tests. Retain the NEON and scalar selections.

**Layout and coefficients.** Full AVX2 tiles with nonunit C column stride fall back to the generic kernel. The swapped-view control uses the same bytes and only changes descriptors. At f64 128³ it slightly loses, 28.24 versus 28.87, because the swap also selects the 4×8 path. Re-evaluate the size gate together with layout normalization. At f64 128³ NT reached 28.34 while TN and TT reached 39.37 and 39.38. Transposing A changes the volume threshold. At 512³ NN/NT/TN/TT reached 42.60/42.70/39.47/40.51. The separate α = 0.75, β = −0.5 case reached 38.87, with the fraction of cycles stalled with an L1D miss pending rising from 16.5% to 22.6%.

## GEMM back end

### Packing and workspace

[The blocked driver](../../src/math/matrix/pack.hpp#L2836) loops over column blocks, K panels, row blocks, column tiles and row tiles. MC/KC/NC are 72/256/256 for both precisions. It packs B once per column block and K panel, packs A for each row block, then reuses that A panel across column tiles. Later K panels use β = 1. A full double A panel is 144 KiB and a B panel is 512 KiB. At 512³ the two column blocks require packing A twice. Measure a larger NC or persistent B for repeated products with identical weights, accounting for cache pressure and the extra workspace.

[The A packer](../../src/math/matrix/pack.hpp#L79) handles contiguous groups of six doubles or transposes chunks for row-major A. Single-precision A lacks the corresponding specialized eight-row transpose. [The B packer](../../src/math/matrix/pack.hpp#L250) can copy contiguous eight-element strips and handles transposed doubles explicitly. The packers pad missing elements. [The normal driver](../../src/math/matrix/pack.hpp#L2901) allocates two sized vectors per blocked call unless the scoped workspace is ready. Hoist that workspace out of repeated calls, including the serial loop in [batched GEMM](../../src/math/blas/extensions.hpp#L128), before considering an implicit per-thread cache.

| M×N×K | View | Forced blocked | Prepacked | Prepacked FLOP/cycle |
|---|---:|---:|---:|---:|
| f64 6×8×256 | 4.31 | 16.78 | 60.30 | 15.26 |
| f64 72×256×256 | 28.20 | 44.64 | 55.82 | 14.04 |
| f32 8×8×256 | 4.67 | 31.05 | 88.14 | 22.45 |
| f32 72×256×256 | 62.25 | 68.07 | 86.40 | 21.88 |

The three throughput columns are GFLOP/s. Forced blocked includes packing, reuses workspace and skips the view and shape tests. Prepacked moves both packers outside timing and directly loops over full tiles. At 72×256×256 the latter reduces cycles by about 20% in both precisions. This is the combined effect of packing, driver overhead and a different call site. A reusable workspace by itself does not cache packed contents.

### Double precision and the compiler

At f64 128³, 94.6% of 6,730 sampled user cycles landed in the two-step K loop generated for [the direct 4×8 kernel](../../src/math/blas/bits/impl.hpp#L781). The disassembly stores an accumulator with `vmovapd [rsp+0x2e0],ymm0` and consumes it with `vfmadd213pd ymm6,ymm7,[rsp+0x2e0]` every pair of K steps. The dependent store and reload extend a reduction chain even when data are hot.

I built a scratch copy with only `#pragma GCC unroll 1` immediately before this loop. In [six alternating rounds](blas_vs_unroll.csv) with five samples each, all ten one-call outputs were bitwise identical to the original. The vector spill disappeared. The new loop still loads scalar strides from the stack. At 128³ IPC rose from 1.92 to 3.46, estimated back-end bound slots fell from 51.7% to 15.8%, and cycles per call fell from 585k to 409k. The experiment changes scheduling and register allocation together, so the entire gain cannot be assigned to a single instruction.

| f64 NN | Paired original | Unroll disabled | Forced blocked in main run |
|---|---:|---:|---:|
| 16 | 24.32 | 25.97 | 16.77 |
| 32 | 29.86 | 38.06 | 28.53 |
| 48 | 29.62 | 38.70 | 39.68 |
| 64 | 29.47 | 40.11 | 35.64 |
| 120 | 28.63 | 42.28 | 45.95 |
| 128 | 28.57 | 40.54 | 42.46 |
| 192 | 28.12 | 39.66 | 48.35 |
| 248 | 28.02 | 38.98 | 47.95 |
| 256 | 42.26 | 42.68 | 46.01 |

Throughput is in GFLOP/s. The 256³ negative control already uses packed GEMM. Start tuning the crossover around 48–64 for the current compiler, then sweep again after changing the loop. Divisibility by the six-row packed tile, K, A orientation and availability of scratch all matter. Avoid a global change to unrolling.

### Edges

[The partial kernel](../../src/math/matrix/pack.hpp#L2415) reduces into a local array with runtime row and column limits. A 255×255 f32 output has 63 partial tiles out of 1,024. Even this fraction has a large cost. In a separate scratch build I replaced only the accumulation in that function for the two AVX2 shapes. The full kernel writes a 64-byte-aligned MR×NR temporary with α = 1, β = 0 and row stride NR. The existing final loop applies the real coefficients only to valid elements of C.

| NN | f64 original | f64 temporary | f32 original | f32 temporary |
|---|---:|---:|---:|---:|
| 33 | 12.13 | 19.75 | 19.95 | 32.61 |
| 255 | 35.76 | 45.52 | 50.46 | 75.65 |
| 256 | 45.19 | 46.84 | 75.71 | 76.26 |
| 257 | 33.65 | 40.74 | 57.89 | 66.22 |
| 512 | 41.23 | 40.70 | 75.06 | 75.80 |

[Paired comparisons](blas_vs_edge.csv) use GFLOP/s. All 96 candidate cases matched OpenBLAS on these inputs. At 73×129×65, f64 NT rose from 25.54 to 32.44, and f32 with nontrivial α and β from 41.23 to 52.14. At 33³ f64 front-end bound slots fell from 20.3% to 8.8%. Full-size results were mixed. Before adopting this, test one-element edges, very small K, padding, nonfinite operands, negative strides where supported, guard regions and β = 0 with unreadable or poisoned previous values. The extra arithmetic on padded lanes may change floating-point exceptions.

### CPU front end and execution ports

The primary run gives the following percentages of pipeline slots. The last column is a separate percentage of cycles stalled with an L1 data miss pending. It overlaps the other categories.

| NN | FLOP/cycle | IPC | Front end | Back end | Retiring | Bad speculation | L1D pending |
|---|---:|---:|---:|---:|---:|---:|---:|
| Micron f64 33 | 2.98 | 2.31 | 20.4 | 20.0 | 58.4 | 1.2 | 2.2 |
| Micron f64 128 | 7.20 | 1.93 | 0.6 | 51.7 | 46.8 | 0.9 | 3.1 |
| BLIS d 128 | 12.11 | 3.08 | 1.7 | 20.9 | 77.2 | 0.3 | 7.0 |
| OpenBLAS d 128 | 10.83 | 2.80 | 2.1 | 27.8 | 69.9 | 0.2 | 7.2 |
| Micron f64 512 | 10.79 | 2.56 | 0.5 | 36.2 | 63.2 | 0.1 | 16.5 |
| BLIS d 512 | 11.13 | 2.57 | 0.8 | 35.2 | 63.6 | 0.4 | 14.7 |
| OpenBLAS d 512 | 12.47 | 3.01 | 0.6 | 24.3 | 75.0 | 0.1 | 9.3 |
| Micron f32 512 | 18.10 | 3.13 | 0.8 | 23.2 | 75.2 | 0.9 | 12.1 |
| BLIS s 512 | 24.98 | 2.96 | 1.2 | 26.0 | 72.6 | 0.1 | 10.9 |
| OpenBLAS s 512 | 25.88 | 3.28 | 1.0 | 17.3 | 81.5 | 0.2 | 9.4 |

[Seven-pass counters](blas_vs_pipeline.csv) further separate instruction delivery from port use. These are averages of the two individual port activity fractions for each pair, in percent of cycles. Ports 0 and 1 can issue vector FMA, ports 2 and 3 handle loads and address generation. Activity includes other operations on those ports.

| Case | Ports 0/1 | Ports 2/3 |
|---|---:|---:|
| f64 128³ original | 45.9 | 40.7 |
| f64 128³ unroll disabled | 65.1 | 74.5 |
| f64 prepacked 6×8×256 | 96.2 | 69.0 |
| f32 prepacked 8×8×256 | 70.9 | 89.8 |
| f32 512³ Micron | 57.6 | 75.8 |
| f32 512³ BLIS | 79.4 | 58.2 |
| f32 512³ OpenBLAS | 81.5 | 63.2 |

- **Instruction delivery.** The Micron binary contains 76,057 bytes for `gemm_kernel<_Float64>` and 62,610 for `gemm_kernel<_Float32>`. The double prologue also probes the large stack frame before dispatch. These are candidates for reducing code size and small-call overhead. The measured hot loops are much smaller. At 512³ double, the decoded instruction cache delivered 2.37 µops/cycle, while the legacy decoders supplied 0.004. At 512³ single, the loop stream detector alone supplied 2.21. Both spent about 0.24% of cycles stalled on instruction-cache fetch. Even at 33³ double, the fetch stall fraction was only 0.25% despite substantial front-end bound slots. The front-end metric alone cannot identify an instruction-cache miss problem.
- **Packed double.** [The software-pipelined 6×8 assembly](../../src/math/matrix/pack.hpp#L992) uses twelve independent accumulators. Each K step broadcasts six A values, loads two B vectors and issues twelve FMAs. The four-step loop avoids a speculative final B reload past K. It accounted for 73.4% of samples at 512³. The prepacked result is 95% of the two-FMA, four-double-lane ceiling. Prioritize packing, cache blocking and edges before replacing this loop.
- **Packed single.** [The 8×8 intrinsic loop](../../src/math/matrix/pack.hpp#L2191) uses eight accumulators, eight A broadcasts, one B vector load, one A prefetch 16 steps ahead and eight FMAs per step. It accounted for 78.4% of samples at 512³. The full call retired roughly 0.173 instructions/FLOP, versus 0.118 for BLIS and 0.127 for OpenBLAS. High IPC here includes more operand movement per result. Try a 6×16 tile with two B vectors, six broadcasts, twelve accumulators and twelve FMAs. Pair it with compatible packing, workspace sizing and edge handling. Separately test removing or spacing out the A prefetch.
- **Static cross-check.** LLVM MCA 23.1.8 on the disassembled steady loops, Haswell model and 1,000 iterations, estimated 24,014 cycles for double 6×8 with K unrolled by four and 10,265 cycles for single 8×8 with K unrolled by two. This gives 15.99 and 24.94 FLOP/cycle. For single it estimated ten cycles of pressure on each load port against eight on each FMA port per unrolled iteration. The direct double loop model gave an optimistic 12.78 FLOP/cycle, well above the measured 7.20 for the whole 128³ call. Cache behavior, loop transitions, store forwarding and setup all limit inference from this model.

### Reference code and executed paths

Paths in this section are relative to the local checkouts at the revisions below.

**BLIS.** `frame/compat/cblas/src/cblas_dgemm.c:104` swaps operands and dimensions for row-major callers. `frame/compat/bla_gemm.c:180` forwards a single row or column to GEMV. `frame/3/bli_l3_oapi_ex.c:76` tries the small/unpacked path (SUP), with `frame/3/bli_l3_sup.c` and `bli_l3_sup_int.c` handling thresholds, storage and algorithm choice. `config/haswell/bli_cntx_init_haswell.c:192–226` sets M, N and K thresholds of 201 and packed MC/KC/NC of 72/256/4080 for double and 168/256/4080 for single. A small dimension can make a rectangular product eligible. Sampling found `bli_dgemmsup_rv_haswell_asm_6x8m` at 128³ and `bli_dgemm_haswell_asm_6x8` or `bli_sgemm_haswell_asm_6x16` plus assembly packers at 512³. The latter kernels live under `kernels/haswell/3/`. At 8³, context, thread metadata and stack management were prominent even in a single-threaded build.

**OpenBLAS.** `interface/gemm.c` maps row-major inputs and tests small-kernel eligibility before the main `driver/level3/level3.c` path. The Haswell build uses the generic double small-matrix permit function, which declines, and `kernel/x86_64/sgemm_small_kernel_permit_zen.c` for single. The single NN β-zero volume cutoff is 24³ after shape guards. This helps explain its 16³ and 24³ performance. Double samples showed the packed kernel and copy routines even at 8³. At 512×1×512, OpenBLAS still ran `dgemm_kernel` and `dgemm_oncopy` while BLIS ran `bli_ddotxf_zen_int_8`.

`kernel/x86_64/KERNEL.HASWELL:36–48` selects `dgemm_kernel_4x8_haswell.S` and `sgemm_kernel_8x4_haswell_2.c`. The filenames omit other internal shapes. The double assembly has 4×12 groups with four broadcasts and three vector loads for twelve accumulators, plus narrower tails. The single source includes 16×6 groups. `param.h:1609–1625` gives nominal P/Q/R of 512/256/13824 for double and 320/320/runtime R for single on this target. The driver adjusts panels for the actual dimensions. Copying these constants into Micron without matching traversal and packing would be a poor experiment.

## Level 1

Cycles per logical element, lower is better. The stride-two dot skips every other input in both arrays.

| Operation | N | Micron f64 | BLIS d | OpenBLAS d | Micron f32 | BLIS s | OpenBLAS s |
|---|---:|---:|---:|---:|---:|---:|---:|
| DOT | 16 | 0.65 | 11.15 | 2.24 | 0.70 | 12.60 | 3.53 |
| DOT | 1,024 | 0.34 | 0.48 | 0.35 | 0.16 | 0.34 | 0.19 |
| DOT | 4,194,304 | 3.67 | 3.66 | 3.62 | 1.83 | 1.84 | 1.83 |
| DOT stride two | 1,024 | 4.89 | 3.21 | 1.50 | 4.91 | 3.17 | 1.74 |
| AXPY | 1,024 | 0.38 | 0.50 | 0.42 | 0.19 | 0.31 | 0.22 |
| AXPY | 4,194,304 | 4.61 | 4.48 | 4.58 | 2.29 | 2.24 | 2.30 |
| SCAL | 1,024 | 0.25 | 0.40 | 0.30 | 0.13 | 0.27 | 0.15 |
| ASUM | 1,024 | 0.26 | 4.10 | 0.30 | 0.13 | 4.11 | 0.16 |
| COPY | 4,194,304 | 2.65 | 4.41 | 4.35 | 1.33 | 2.24 | 2.23 |
| IAMAX | 1,024 | 1.28 | 3.69 | 0.66 | 0.67 | 1.32 | 0.36 |
| NRM2 | 1,024 | 8.94 | 10.64 | 1.05 | 7.06 | 3.16 | 0.91 |

[Contiguous DOT](../../src/math/blas/level1.hpp#L1311) selects [four independent AVX2 FMA chains](../../src/math/blas/level1.hpp#L75) with vector and scalar cleanup. AXPY and SCAL use multiple vectors per iteration. ASUM clears sign bits and reduces independently. [COPY](../../src/math/blas/level1.hpp#L1487) leaves a simple restricted-pointer loop to the compiler. BLIS selects Zen vector kernels in its Haswell context, including `kernels/zen/1/bli_dotv_zen_int.c`. OpenBLAS uses `kernel/x86_64/ddot.c` and `ddot_microk_haswell-2.c`. Both have multiple accumulators for contiguous data.

At N = 16, double DOT cost 2.62 ns for Micron, 45.01 for BLIS and 9.06 for OpenBLAS. The header implementation can inline. BLIS samples include `bli_pthread_switch_on` and `bli_stack_get`, alongside the actual dot kernel. This is a calling-path comparison. At 4,194,304 elements, Micron double DOT was 94.1% back-end bound with 85.8% of cycles stalled with an L1D miss pending. The references were within 2% in cycles per element. Further unrolling this contiguous case has low priority.

[Strided DOT](../../src/math/blas/level1.hpp#L1358) uses a single dependent reduction. The f64 stride-two case at 1,024 is 88.2% back-end bound with only 1.6% L1D pending. Try four independent sums where the rounding contract permits it, and compare with deinterleaving contiguous loads for stride two. [IAMAX](../../src/math/blas/level1.hpp#L1200) carries both values and indices through the comparison chain. Try independent maxima and merge by magnitude then earliest index. Include duplicate maxima, negative increments and NaNs in tests.

### Norm accuracy

[Contiguous NRM2](../../src/math/blas/level1.hpp#L1059) maintains scale and a sum of squares in the input precision, computing a ratio for every nonzero element. The strided overload finds the maximum first. BLIS `frame/util/bli_util_unb_var1.c:269` defaults to double accumulation for single input. OpenBLAS `kernel/x86_64/nrm2.S` uses x87 arithmetic here.

For the 4,194,304-element f32 input, the exact sum of squared integer numerators was 366,573,014,563. Its square root divided by 1,024 is **591.2624367202**. Micron returned **590.4263305664**. Both references returned **591.2624511719**. The scaled Micron implementation protects range but accumulates rounding error. This example uses ordinary finite values, with no overflow or underflow required.

The [fast variant](../../src/math/blas/level1.hpp#L1110) took 1.07 versus 7.36 cycles per element and returned 591.2880249023. Its direct square sum has a narrower safe input range. Widen f32 accumulation, consider independent partial sums, and test subnormals, mixed magnitudes and extreme exponents. For f64, combine blockwise scaled sums to retain range protection. Keep fast and robust contracts distinct.

## Level 2

GFLOP/s, row-major, unit vector increments. SYMV and TRSV use the lower triangle.

| Operation | Shape | Micron f64 | BLIS d | OpenBLAS d | Micron f32 | BLIS s | OpenBLAS s |
|---|---|---:|---:|---:|---:|---:|---:|
| GEMV N | 128² | 22.00 | 18.50 | 19.04 | 34.88 | 30.88 | 30.47 |
| GEMV N | 512² | 11.34 | 11.04 | 11.20 | 22.54 | 21.90 | 22.05 |
| GEMV T | 128² | 8.38 | 18.05 | 19.71 | 17.66 | 31.26 | 39.07 |
| GEMV T | 512² | 6.05 | 10.99 | 11.22 | 13.38 | 21.79 | 22.30 |
| GEMV T | 513×127 | 3.90 | 9.44 | 9.84 | 4.59 | 18.08 | 21.55 |
| GER | 512² | 5.68 | 6.65 | 6.65 | 8.75 | 13.44 | 13.74 |
| SYMV | 512² | 1.16 | 13.77 | 17.56 | 1.22 | 24.98 | 30.55 |
| TRSV | 512² | 2.75 | 9.04 | 7.95 | 2.91 | 15.24 | 10.80 |

[The view layer](../../src/math/blas/level2.hpp#L42) passes dimensions, strides and flags to [the dispatcher](../../src/math/blas/bits/impl.hpp#L468). The AVX2 paths need unit column stride and both increments equal to one. The NEON specializations here cover the transposed direction. [GEMV N](../../src/math/blas/bits/impl.hpp#L69) shares each x load across four row dots and reduces the results together in double. It pre-scales or clears y and then reads it back. Fusing β into the final stores is worth testing for small matrices. Preserve the good four-row path.

[GEMV T](../../src/math/blas/bits/impl.hpp#L211) copies 128×16 doubles or 128×32 floats to a 16 KiB stack panel, consumes it once with four vector accumulators and moves to the next strip. A scalar remainder handles the last columns. At f64 512², 74.0% of 7,587 cycle samples landed in the copy loop and 24.6% in the accumulation loop. A control that zeros y and calls Micron AXPY directly on each row reached 10.13 GFLOP/s for f64 and 20.58 for f32. On 513×127 it reached 9.90 and 19.20. At 32² f32 it regressed from 24.36 to 17.49.

Test a fused update over four to eight rows, broadcasting x once per row and keeping y strips in registers. BLIS uses `kernels/zen/1f/` DOTXF and AXPYF kernels with fusion factor eight. OpenBLAS maps row-major transpose to the N kernel in `interface/gemv.c`, then uses `kernel/x86_64/dgemv_n_4.c` and its Haswell four-column microkernel. Samples confirmed `bli_daxpyf_zen_int_8` and `dgemv_kernel_4x4`.

[GER and SYMV](../../src/math/blas/bits/impl.hpp#L565) use generic nested loops. GER can reuse a scaled row update. SYMV recomputes mirrored indices for every output and reads off-diagonal entries twice. Walk the stored triangle once, combining a dot contribution for the current row with an AXPY contribution to earlier rows. [TRSV](../../src/math/blas/bits/impl.hpp#L698) must respect solve dependencies. Vectorize the independent inner products and use blocked updates for the unsolved interval. The present f64 solve wins at 32², so retain a small case.

## Structured level 3

All dimensions are 128, lower triangle, left side for the matrix multiply and solve routines. Values are GFLOP/s.

| Operation | Micron f64 | BLIS d | OpenBLAS d | Micron f32 | BLIS s | OpenBLAS s |
|---|---:|---:|---:|---:|---:|---:|
| SYRK | 1.86 | 30.49 | 31.55 | 1.87 | 55.71 | 64.83 |
| SYR2K | 1.73 | 30.09 | 32.78 | 1.73 | 53.56 | 67.50 |
| SYMM | 1.56 | 40.45 | 42.94 | 1.60 | 80.62 | 88.96 |
| TRMM | 1.57 | 32.50 | 31.37 | 1.62 | 62.48 | 75.74 |
| TRSM | 2.61 | 31.81 | 31.35 | 2.96 | 61.87 | 75.81 |

- [SYRK and SYR2K](../../src/math/blas/bits/impl.hpp#L1289) compute each stored output with a dependent reduction. Double SYRK is 75.7% back-end bound with only 1.1% L1D pending. Reuse packed GEMM on off-diagonal tiles. Mask the diagonal stores, apply β once and preserve the opposite triangle. BLIS `frame/3/bli_l3_oapi_ex.c:292–357` invokes GEMMT once or twice. [Micron GEMMT](../../src/math/blas/extensions.hpp#L77) is itself scalar today, so accelerate the shared triangular output path first.
- [SYMM](../../src/math/blas/bits/impl.hpp#L1346) performs mirrored lookups inside each reduction. At 128³ double it retires 75.3% of slots despite low throughput. At 256³ L1D pending rises to 35.3%. Resolve reflection when packing a symmetric panel, then use the regular compute kernel. BLIS sets up GEMM control with a symmetric operand.
- [TRSM and TRMM](../../src/math/blas/bits/impl.hpp#L1097) walk right-hand sides column by column on the left-side path. Row-major B then has a full row stride in the reduction. At f64 256³, L1D pending reaches 52.8% for TRSM and 63.7% for TRMM. Work across adjacent right-hand sides, solve or multiply a small diagonal block and use GEMM for updates, preserving traversal order for in-place operations. BLIS registers lower and upper GEMMTRSM kernels. OpenBLAS has dedicated drivers in `driver/level3/{syrk_k,syr2k_k,symm_k,trmm_L,trsm_L}.c` and corresponding right-side variants for triangular work.

## Reproduction and limitations

Run from the Micron root on a Linux x86-64 AVX2/FMA host with Duck, GCC, Python 3 and the reference projects' build tools. [The build script](../../scripts/build_blas_vs.sh) archives each reference HEAD into a temporary directory, builds static single-threaded Haswell libraries and compiles one adapter per library. Set `BLIS_SRC`, `OPENBLAS_SRC`, `JOBS` or `TMPDIR` to override the defaults. Local uncommitted edits in reference checkouts are excluded.

| Source | Revision used | Build |
|---|---|---|
| Micron | `7f488c9daf48acf86cbcc648cc2545356f568d72` | [Duck manifest](../../duckfiles/blas_vs.duck), C++23, native AVX2/FMA, O3, loop unrolling, frame pointers, no LTO or stack canary |
| `/code/Git/blis` | `190611518155446aea76e7306c98c999a1a5cfdd` | `./configure --enable-cblas --disable-threading --disable-shared haswell` |
| `/code/Git/OpenBLAS` | `9ccac2dc6eaa8459723463ec5e495ca34db91a60` | `TARGET=HASWELL USE_THREAD=0 NO_AFFINITY=1 NO_SHARED=1 NO_LAPACK=1 NOFORTRAN=1 BUILD_SINGLE=1 BUILD_DOUBLE=1` |

```sh
scripts/build_blas_vs.sh
python3 scripts/compare_blas.py --check
python3 scripts/compare_blas.py --precision f64 --ops dot gemv_n nn trsm > /var/tmp/blas-time.csv
coresched new -- python3 scripts/compare_blas.py --cpu 7 --perf --min-solo 0.95 --rounds 3 --samples 5 > /var/tmp/blas-vs.csv
coresched new -- python3 scripts/compare_blas.py --cpu 7 --pipeline --min-solo 0.95 --samples 5 --ops nn > /var/tmp/blas-ports.csv
```

The first timing command works without counters. The last two require a Haswell PMU, user-space perf access and Linux core scheduling for the `coresched` wrapper. Choose an allowed logical CPU. The driver pins itself and its children. The recorded CPU was 7, sibling 15, with 32 KiB L1 data, 256 KiB L2 and 20 MiB shared L3. Other cores were busy. Frequency and shared cache or memory contention could vary. Compare cycles as well as time. These data describe repeated single-threaded calls on this one system. Cold-cache, multithreaded, other compiler and other architecture performance remain unmeasured.

### Timing and validation

- [Common harness](../versus/v_blas.hpp), [Micron adapter](../versus/v_blas_micron.cpp), [CBLAS adapter](../versus/v_blas_cblas.cpp) and [driver](../../scripts/compare_blas.py). Each adapter receives operation, precision, M, N, K and sample count. Zero samples writes the whole output after one call. A fixed seed generates binary fractions on 64-byte-aligned buffers. Inputs use tight leading dimensions. Triangular tests use the non-unit flag with diagonal ones and lower entries scaled by 2⁻²⁰ to keep repeated in-place updates stable.
- Warm one call, then double repeats until a batch takes about 2 ms or more. Time with `CLOCK_THREAD_CPUTIME_ID`. A compiler memory barrier follows each call. There is no reset or input generation inside the timed loop. Updates accumulate, and calls share warm buffers. Rotate program order each round. The main CSV reports the median of 15 per-call CPU times and median absolute deviation as a percentage of the median. Median deviation across rows was 0.74%. Four rows exceeded 5%, including Micron f64 1024² GEMV T at 20.56%. Avoid precise conclusions from those rows.
- DOT, stride-two DOT, ASUM, IAMAX and NRM2 use independently generated integer numerators in Python, with a final square root for NRM2. Other operations compare the entire single-call output against OpenBLAS, including the unused triangle. This cross-check cannot detect a mistake shared by all adapters. `relative_linf` is maximum absolute error divided by maximum absolute reference value, using one for an all-zero reference. IAMAX and COPY require exact matches. Other limits are 5×10⁻¹² for f64 and 5×10⁻⁵ for f32. Only the known 4,194,304-element Micron f32 norm is allowed to warn below 0.0015. Use `--strict` to make that observation fail validation. Nonfinite outputs fail.
- GFLOP/s counts two operations per multiply-add. The nominal counts are 2MNK for GEMM/SYMM, N(N+1)K for SYRK, twice that for SYR2K, M²N for left TRMM/TRSM, 2MN for GEMV/GER/SYMV and N² for TRSV. Level 1 counts 2N for dot and AXPY and N for SCAL. Other operations leave GFLOP/s blank. Control names are `native`, `row`, `workspace`, `blocked`, `prepacked`, `swap_views`, `fast` and `axpy_rows`. Their costs and numerical contracts differ as described above.

### Counters and experiments

The driver enables grouped user-mode events only around measured batches via a perf control socket. It rejects missing events and groups scheduled under 99.9% of enabled time. Each pass counts cycles, instructions, reference cycles and `cpu_clk_unhalted.one_thread_active`. The latter is converted to reference cycles with a measured ratio of 30 here. `min_solo` is the minimum estimated fraction of time with the sibling inactive. One main-run group was retried and all accepted groups reached at least 96.3%.

Each of three passes counts one extra event pair. For a four-slot machine, front-end bound is `idq_uops_not_delivered.core / (4 × cycles)`. Retiring is `uops_retired.retire_slots / (4 × cycles)`. Bad speculation adds the issued-minus-retired slot fraction to `int_misc.recovery_cycles / cycles`. Back-end bound is the residual. `l1d_pending` uses `cycle_activity.stalls_l1d_pending / cycles`, and `branch_mpki` counts branch misses per thousand instructions. The CSV stores fractions. These estimates combine separate executions and may have sampling noise. The two small negative back-end estimates in the main CSV, BLIS d DOT and s SCAL at 16 elements, are consistent with zero. They are left unclipped. `--pipeline` adds four passes for port use, decoded cache (DSB), legacy decoding (MITE), loop stream detector (LSD) and instruction fetch stalls.

The [pipeline CSV](blas_vs_pipeline.csv) includes a `candidate` built with the single unrolling pragma. The [edge CSV](blas_vs_edge.csv) uses the independent temporary-tile change. They each include a fresh original binary measurement. To compare a scratch copy, copy `src` and the Micron benchmark sources with their relative paths, supply the same `external` and `micron` symlinks, and use the build flags from the manifest. Pass the resulting executable via `--candidate PATH` to the pipeline command above or to the main command with `--ops nn nt tn tt beta col`. The smaller unroll CSV alternates only the two Micron binaries, original first on even rounds counting from zero. The timing and counter collection are identical. These experiments isolate promising changes for this build. Neither experiment changes the shipped library.

For instruction samples use the following commands. These profiles include warmup and calibration, so the percentages locate hot regions and do not represent exact per-phase costs. Sampling can skid across instruction boundaries.

```sh
taskset -c 7 coresched new -- perf record -o /var/tmp/blas.data -e cycles:u -c 100003 -- bin/benches/v_blas_micron nn f64 128 128 128 70
perf script -i /var/tmp/blas.data -F ip,sym
objdump -Cd -M intel --no-show-raw-insn bin/benches/v_blas_micron
```

<details>
<summary>Exact scratch build setup for the two candidates</summary>

Use a fresh scratch directory for each build. These steps assume the Micron source revision above or an unchanged `src` tree.

```sh
probe=$(mktemp -d /var/tmp/blas-probe.XXXXXXXX)
git archive HEAD src | tar -xf - -C "$probe"
ln -s "$PWD/external" "$probe/external"
ln -s src "$probe/micron"
mkdir -p "$probe/benches/versus" "$probe/bin"
cp benches/versus/v_blas.hpp benches/versus/v_blas_micron.cpp "$probe/benches/versus/"
```

For the unroll probe, insert the pragma in the scratch copy.

```sh
sed -i '781i#pragma GCC unroll 1' "$probe/src/math/blas/bits/impl.hpp"
```

For the independent edge probe, replace only the declaration of `acc` inside `micro_kernel_partial` in the scratch `src/math/matrix/pack.hpp` with the following code. The final `else` controls the original K loop. Leave the epilogue unchanged.

```cpp
  alignas(64) T acc[MR][NR] = {};
#if defined(__micron_x86_avx2) && defined(__micron_x86_fma)
  if constexpr ( MR == 6 && NR == 8 && sizeof(T) == 8 && ieee754_floating<T> ) {
    micro_kernel_6x8_avx2_f64_asm_unr4_sp(reinterpret_cast<const double *>(Ap), reinterpret_cast<const double *>(Bp),
                                          k, 1, 0, reinterpret_cast<double *>(acc), NR, 1);
  } else if constexpr ( MR == 8 && NR == 8 && sizeof(T) == 4 && ieee754_floating<T> ) {
    micro_kernel_8x8_avx2_f32(reinterpret_cast<const float *>(Ap), reinterpret_cast<const float *>(Bp), k, 1, 0,
                              reinterpret_cast<float *>(acc), NR, 1);
  } else
#endif
```

Compile from the original checkout and pass `--candidate "$probe/bin/v_blas_micron"` to the driver.

```sh
bin/duck build "$probe/benches/versus/v_blas_micron.cpp" --std c++23 --perf --fp --no-ssp --no-lto \
  -i "$probe" -i "$probe/src" -o "$probe/bin"
```

</details>
