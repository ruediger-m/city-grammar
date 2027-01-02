# city-grammar-bench

Says how long City Grammar takes, and how much memory it needs: for each Settlement in `Settlements.hpp`, made with each of the seeds listed there, making the Settlement and, from one that is made, its Plan, the SVG, the PNG, the Map, the GLB file in each of its three levels of detail, and the 3D buildings and the ground that the app gets, on one thread and, where the library takes an `Executor`, on all of them. For two Settlements it also measures what an edit costs, and `--limits` checks the limits of example 6. It uses [Google Benchmark](https://github.com/google/benchmark). It isn't a test, and nothing fails because something is slow.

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

A whole run takes a few minutes, without the large Settlements. Close other programs first, and leave the PC alone while it runs: anything else that runs on it spoils the times.

## The Settlements

`Settlements.hpp` lists them, each with its Phases, in the order in which they are measured:

- `green_village_20`, `village_150`, `village_350`, `grown_town_130` and `planned_town_130`: one Pre-industrial Phase each, of the District Kind and the Main Buildings of their names.
- `town_1030`: example 3, `tests/examples/example-3.toml`. A `grown_town` of 130 Main Buildings at Rank `small_town`, then 900 of the Gründerzeit.
- `town_5000`: the same first Phase, then 870, 1,500 and 2,500 Main Buildings of the Gründerzeit. It stood in for example 6 before the library had the Contemporary Era, and stays, so that older runs still compare.
- `town_10000`: the Phases of `town_5000`, then 5,000 more of the Gründerzeit, the most Main Buildings that a Settlement may have.
- `large_town_5000`: example 6, the three Phases of the Preset "Large town", `presets/6_large_town.citygrammar`: the first Phase of example 3, then 2,400 Main Buildings of the Gründerzeit and 2,470 of the Contemporary Era, made with the seeds of the program, not with the Preset's. A test checks that its Phases are those of the Preset. Its last Phase makes far fewer Main Buildings than it asks for at the moment, 1,515 of 2,470 with seed 1, so it has about 4,000 in all, not 5,000: take its times for those of about 4,000.

## The large Settlements: `--large`

`town_5000`, `town_10000` and `large_town_5000` can take minutes each, so a run leaves them out, and says so in one line on its error stream. `--large` measures them too, and `--benchmark_filter` and `--benchmark_list_tests` then work for them as for the others:

```sh
city-grammar-bench --large
city-grammar-bench --large --benchmark_filter='^settlement/town_5000/'
```

On a machine with 4 threads, a whole run took about 4 minutes without `--large`; before the 3D view and the edits were measured, it took about 2 without it, and about 8½ with it. `settlement/town_10000/one_thread` alone, which makes each seed twice, took about a minute, and every measurement of `large_town_5000`, its edits among them, about 10.

## One Settlement, or one measurement

Each name has three parts, what is measured, the Settlement and the threads, such as `settlement/village_350/one_thread`, and Google Benchmark's options work. `--benchmark_filter` picks measurements by a regular expression, and only those make anything:

```sh
city-grammar-bench --benchmark_list_tests
city-grammar-bench --benchmark_filter=village_350
city-grammar-bench --benchmark_filter='^settlement/village_350/one_thread$'
city-grammar-bench --benchmark_filter=/all_threads --benchmark_repetitions=5
```

## The 3D view: `buildings` and `ground`

`buildings` is `MakeBuildings` in the level `simpler`, and `ground` is `MakeGround`, each without a last result: the two steps after making the Settlement that the app needs for its 3D view.

## What an edit costs

For `town_1030`, and with `--large` for `large_town_5000`, the program measures what each of eight edits costs, on all threads only. Each starts from the finished Settlement of a seed, with its 3D buildings and its ground, makes one edit, and passes the last results in, as the app does. Each edit has two measurements:

- `edit_plan_…`: `MakeSettlement`, then `MakePlan`: the time until the Plan can be drawn again.
- `edit_3d_…`: the same, then `MakeBuildings` in the level `simpler` and `MakeGround`: the time until the 3D view is complete.

| Name ends in | Edit |
|---|---|
| `nothing` | A comment at the top of the Rule File of the Gründerzeit |
| `seed` | The next seed |
| `first_phase` | 10 more Main Buildings in the first Phase |
| `last_phase` | 10 more Main Buildings in the last Phase |
| `streets` | The Slider `tenement_block`, one step up |
| `lots` | The Slider `tenement_width`, one step up |
| `placement` | The Slider `rear_share`, one step up |
| `buildings` | Another colour for the walls of the tenements, in the last case of their `wall_colour` |

The edit itself isn't timed, nor is throwing away what was made, and every iteration starts from the same results, so that none profits from the one before. Peak heap is what the edit needs beyond what was held before, so the last results don't count. `Edits.hpp` lists the edits. When one finds nothing to change, because a Rule File has changed since, such as a Slider at its most or a colour that is no longer there, its measurement fails and says why, and a test fails too: change the edit in `Edits.cpp` to follow.

A filter picks a single edit, and then only what it needs is made: for `edit_plan_…` only the Settlements, for `edit_3d_…` their 3D buildings and ground too.

```sh
city-grammar-bench --benchmark_filter='^edit_'
city-grammar-bench --large --benchmark_filter='^edit_3d_streets/large_town_5000/'
```

## The limits: `--limits`

`--limits` measures only `large_town_5000`, on all threads, once with each seed: making the Layout, and the Layout with the 3D buildings in the level `simpler` and the ground. It prints the middle time of the seeds of each with its limit, and returns 1 when one of them is above it, and 0 otherwise, for a run each night:

| | Limit |
|---|---|
| Layout | 4 s |
| Layout, 3D buildings and ground | 12 s |

The limits are those of the owner's PC. A Debug build, or one with the sanitizers, says that its times mean nothing and returns 1 without measuring. `--limits` doesn't go together with the options of Google Benchmark, and says so.

```sh
city-grammar-bench --limits
```

It took 15 seconds on a machine with 4 threads.

## Reading the table

An iteration makes its thing once for each seed. The table gives the mean time of a seed and the least, middle and most of the seeds, because a single slow seed is what matters in a large Settlement. Peak heap is the most heap memory held while one seed's was made, beyond what was held before: what `operator new` hands out on every thread, without what lodepng takes with `malloc` for a PNG. File is the size of the largest file of the seeds. The times of the steps, Growth to Placement for a Settlement and Buildings, Ground and Encoding for a GLB file, follow the table.

## Comparing two runs

`--benchmark_out` writes the run as JSON in Google Benchmark's format, and its script [`tools/compare.py`](https://github.com/google/benchmark/blob/main/docs/tools.md) compares two of them. It needs Python with numpy and scipy, as `tools/requirements.txt` of Google Benchmark says.

```sh
city-grammar-bench --benchmark_out=before.json --benchmark_out_format=json
# ... change the code, build again ...
city-grammar-bench --benchmark_out=after.json --benchmark_out_format=json
python compare.py benchmarks before.json after.json
```

The nightly run, `.github/workflows/nightly.yml`, keeps such a file of each night for `green_village_20`, `town_1030` and `large_town_5000`, in its artifact `nightly-times`. GitHub's machines differ from night to night, so compare only nights whose files name the same number of CPUs and about the same `mhz_per_cpu`.

Google Benchmark's time of an iteration is that of all seeds together, so `compare.py` compares those. It includes throwing away what was made, except for an edit. The JSON file holds the time of each seed, each step, the peak heap and the size of the file as counters such as `seed_1`, `step_Growth`, `peak_heap_bytes` and `file_bytes`, in seconds and bytes.
