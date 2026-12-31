# city-grammar-bench

Says how long City Grammar takes, and how much memory it needs: for each Settlement in `Settlements.hpp`, made with the seeds 1, 2 and 3, making the Settlement and, from one that is made, its Plan, the SVG, the PNG, the Map and the GLB file in each of its three levels of detail, on one thread and, where the library takes an `Executor`, on all of them. It uses [Google Benchmark](https://github.com/google/benchmark). It isn't a test, and nothing fails because something is slow.

## Build and run

It is built with the tests. Measure only a build with optimisation, from the preset `linux` or `windows-release`. A Debug build or one with the sanitizers says in its first line that its times mean nothing.

```sh
cmake --workflow --preset linux        # or: cmake --build --preset linux
out/build/linux/bench/city-grammar-bench
```

```powershell
cmake --workflow --preset windows-release
out\build\windows-release\bench\Release\city-grammar-bench.exe
```

The whole run takes a few minutes. Close other programs first, and leave the PC alone while it runs: anything else that runs on it spoils the times.

## One Settlement, or one measurement

Each name has three parts, what is measured, the Settlement and the threads, such as `settlement/village_350/one_thread`, and Google Benchmark's options work. `--benchmark_filter` picks measurements by a regular expression, and only those make anything:

```sh
city-grammar-bench --benchmark_list_tests
city-grammar-bench --benchmark_filter=village_350
city-grammar-bench --benchmark_filter='^settlement/village_350/one_thread$'
city-grammar-bench --benchmark_filter=/all_threads --benchmark_repetitions=5
```

## Reading the table

An iteration makes its thing once for each seed. The table gives the mean time of a seed and the least, middle and most of the three seeds, because a single slow seed is what matters in a large Settlement. Peak heap is the most heap memory held while one seed's was made, beyond what was held before: what `operator new` hands out on every thread, without what lodepng takes with `malloc` for a PNG. File is the size of the largest file of the three. The times of the steps, Growth to Placement for a Settlement and Buildings, Ground and Encoding for a GLB file, follow the table.

## Comparing two runs

`--benchmark_out` writes the run as JSON in Google Benchmark's format, and its script [`tools/compare.py`](https://github.com/google/benchmark/blob/main/docs/tools.md) compares two of them. It needs Python with numpy and scipy, as `tools/requirements.txt` of Google Benchmark says.

```sh
city-grammar-bench --benchmark_out=before.json --benchmark_out_format=json
# ... change the code, build again ...
city-grammar-bench --benchmark_out=after.json --benchmark_out_format=json
python compare.py benchmarks before.json after.json
```

Google Benchmark's time of an iteration is that of all three seeds together, so `compare.py` compares those. The JSON file holds the time of each seed, each step, the peak heap and the size of the file as counters such as `seed_1`, `step_Growth`, `peak_heap_bytes` and `file_bytes`, in seconds and bytes.
