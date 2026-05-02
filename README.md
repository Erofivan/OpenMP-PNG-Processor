# Contrast Enhancer — Parallel Image Processing with OpenMP

> [!IMPORTANT]
> The file containing the `main` function is located in the repository root and named `main.cpp`. The report file named `REPORT.md` represent the program usage and also reside in the root.

You can read `REPORT.md` to see the detailed report on program usage

## Overview

This project is a C++ command-line tool that performs contrast enhancement on PNM images using histogram stretching. The computationally intensive stages — histogram computation and pixel remapping — are parallelized with OpenMP, allowing the program to scale across multiple CPU cores.

## Algorithm

1. Read the input PNM file (P5 grayscale or P6 RGB) into memory.
2. Compute histograms for each color channel in parallel (thread-local histograms + critical-section merge to avoid race conditions).
3. Find brightness bounds — determine `min_val` and `max_val` by ignoring the dimmest and brightest `coef × N` pixels from the histogram.
4. Build a Look-Up Table (LUT) that linearly maps `[min_val, max_val]` → `[0, 255]` and clamps the tails.
5. Apply the LUT to every pixel in parallel (`#pragma omp parallel for`).
6. Write the resulting image to the output PNM file.

For RGB images, the same bounds are used across all three channels to preserve the original color balance.

## OpenMP Techniques Used

| Directive / Function | Purpose |
|---|---|
| `#pragma omp parallel` | Creates a team of threads |
| `#pragma omp for schedule(runtime) nowait` | Distributes loop iterations; schedule is set at runtime; `nowait` removes the end-of-loop barrier |
| `#pragma omp critical` | Ensures only one thread merges its local histogram into the global one at a time |
| `#pragma omp parallel for schedule(runtime)` | Combined parallel region + loop distribution for the LUT application pass |
| `#pragma omp single` | Runs a block on exactly one thread (used to read the actual thread count) |
| `omp_get_wtime()` | Wall-clock timer for benchmarking |
| `omp_get_num_threads()` | Returns the number of threads in the current parallel region |
| `omp_set_schedule()` | Sets the schedule type and chunk size programmatically at runtime |

## Build

Requirements: CMake ≥ 3.12, a C++17 compiler with OpenMP support (e.g. GCC, Clang).

```bash
cmake -S . -B build
cmake --build build
```

The resulting binary is `build/optimizations`.

### Compile-time schedule (for submission)

```bash
cmake -S . -B build \
  -DUSE_STATIC_SCHEDULE=ON \
  -DCOMPILE_TIME_SCHEDULE_KIND=static \
  -DCOMPILE_TIME_CHUNK_SIZE=64
cmake --build build
```

When `USE_STATIC_SCHEDULE=ON`, command-line `--schedule` and `--chunk_size` flags are ignored in favour of the baked-in values.

## Usage

```
./optimizations -i <input.pnm> -o <output.pnm> -c <coef> [options]
```

| Flag | Description |
|------|-------------|
| `-i / --input`       | Path to the input PNM file (P5 or P6) |
| `-o / --output`      | Path to the output PNM file |
| `-c / --coef`        | Fraction of extreme pixels to ignore, `[0.0, 0.5)`. `0.0` = no clipping |
| `-s / --schedule`    | OpenMP schedule: `static` or `dynamic` |
| `-z / --chunk_size`  | OpenMP chunk size (non-negative integer; `0` = OpenMP default) |
| `-m / --omp-threads` | Number of threads (`default` or a positive integer) |
| `--no-omp`           | Force single-threaded execution (equivalent to `--omp-threads 1`) |

Examples:

```bash
# Basic run with 4 threads
./optimizations -i test_data/hound0.pnm -o out.pnm -c 0.01 -m 4

# Static schedule, chunk size 64
./optimizations -i test_data/in.pnm -o out.pnm -c 0.005 -s static -z 64

# Single-threaded baseline
./optimizations -i test_data/in.pnm -o out.pnm -c 0.01 --no-omp
```

Output format: `Time (<N> threads): <milliseconds>`

## Project Structure

```
main.cpp          — image I/O, histogram, LUT, OpenMP parallelism
CMakeLists.txt    — build configuration
REPORT.md         — performance analysis and benchmark results
lib/
  arg_parser.hpp  — command-line argument parser
  arg_parser.cpp
test_data/
  hound0.pnm      — benchmark image (RGB)
  in.pnm          — test image 1
  in2.pnm         — test image 2
```

## Performance

Benchmarks were run on `test_data/hound0.pnm`. Key findings (see `REPORT.md` for full tables):

- Optimal thread count: 4 threads gives the best results for this machine. Beyond 4–6 threads, overhead from synchronisation and cache contention outweighs the gains.
- Static schedule: performs best with chunk sizes of 32–512. `chunk_size=1` is the worst static option due to poor cache locality.
- Dynamic schedule: requires a chunk size ≥ 64 to become competitive; `chunk_size=1` is severely penalised by scheduling overhead (3–8× slower than static).
- Sweet spot: `static`, `chunk_size=32–128`, 2–4 threads (~0.47–0.57 s vs ~1.02 s baseline).

## Supported Image Formats

| Format | Magic | Channels |
|--------|-------|----------|
| PGM    | `P5`  | 1 (grayscale) |
| PPM    | `P6`  | 3 (RGB)       |

Only 8-bit depth (max value 255) is supported.
