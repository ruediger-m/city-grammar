# C++ and Godot on GitHub's machines

Research for [issue 6](https://github.com/ruediger-m/city-grammar/issues/6), 23 December 2026.
The test project is in [`research-spike/`](../../research-spike/), the throwaway workflow in
[`research-github-runners.yml`](../../.github/workflows/research-github-runners.yml).

**How to read it:** "Measured" means it ran on GitHub's standard runners in this repo, and R1 to R7 link to the
[runs](#the-runs). "Read" means it comes from the linked source. "Advice" is my judgement.

Halfway through, [issue 7](https://github.com/ruediger-m/city-grammar/issues/7) decided that the app ships on Windows only.
So the factory builds the library and the command-line tool on Linux, and GitHub's Windows machines build the app.

## Short answers

1. **Linux, library and tool:** about 3 minutes cold and 15 seconds cached, for 100 ordinary source files and the
   vcpkg packages. Cache the compiler output (ccache) and vcpkg's built packages: 14 MB together.
2. **Windows, app:** about 5.5 minutes cold and 30 seconds cached, for the same plus the Godot extension.
3. **3D screenshots work on both systems without a graphics card.** On Windows with Forward+ on Direct3D 12, 7 seconds
   each and nothing to install. On Linux with Forward+ on software Vulkan, 4 to 7 seconds. The two pictures are practically identical.
4. **Pin** Godot 4.7.2, godot-cpp 10.0.1, `ubuntu-26.04` with GCC 15.2, and `windows-2025` with its MSVC. All in C++20.
5. **The same seed gave different geometry on Linux and Windows** until GCC was told `-ffp-contract=off`. That breaks a
   rule of issue 7, so set it from the first commit.

## 1. Linux: library and command-line tool

The spike's library is tiny. To estimate a real one, the build adds 100 generated files that use common standard headers
(`map`, `string`, `variant`, `sstream`). They are a stand-in, not a prediction.

| Step on `ubuntu-26.04` | Cold | Cached |
|---|---|---|
| vcpkg: Clipper2, earcut, lodepng, CLI11, GoogleTest, Google Benchmark, release only | 70 s (R6) | 5 s (R7) |
| Configure | 1 s (R6) | 1 s (R7) |
| Library, its test and 100 generated files | 98 s (R6) | 7 s (R7) |
| **Sum** | **169 s** | **14 s** |

- Measured: the machine you get matters, and R6 got a slow one. In the other runs the 100 files took 51 to 78 s with GCC
  (R1, R2, R4, R5).
- Measured: Clang 21 compiled the 100 files about a third faster than GCC 15 on the same machine
  (31 against 51 s in R5, 41 against 62 s in R4).
- Measured: building vcpkg's packages for debug and release (`x64-linux`) took another 80 s (R6). `x64-linux-release` avoids that.
- Not tested: C++ with heavy templates, and tests over hundreds of seeds. Both could take longer than all of the above.

### What to cache, and how

- **ccache 4.14.4** from its [release page](https://github.com/ccache/ccache/releases/tag/v4.14.4), with
  `-DCMAKE_CXX_COMPILER_LAUNCHER=ccache`. Every file came from the cache (R3, R4, R7). It is not on the runners.
- **vcpkg's built packages:** point `VCPKG_DEFAULT_BINARY_CACHE` at a folder and cache that folder. vcpkg itself is on both images.
- **Not worth caching:** Godot (download and unpack take 1 to 2 s, measured in every run) and the build folder.
- **Key:** a new cache per run (`...-${{ github.run_id }}`) and `restore-keys` for the newest one. An existing key can't be
  overwritten ([read](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching)).
- **Limits:** 10 GB per repo, and caches unused for 7 days are removed (read, same page).

**The factory can read caches but not fill them.** Only some triggers may write to the main branch's cache, `push`, `schedule`
and `workflow_dispatch` among them. `issues`, which starts the factory, is not on
[that list](https://docs.github.com/en/actions/reference/workflows-and-actions/dependency-caching) (read). So a normal build
workflow has to run on every push to main and save the cache for both systems.
`agent-implement-spec` also starts by schedule and by hand, so there the agent's job could write. Advice: set `cache-mode: read`
in all four. Measured in R5: restoring worked, saving was refused, and the job still passed.

## 2. Windows: the Godot app

| Step on `windows-2025` | Cold | Cached |
|---|---|---|
| vcpkg, same six packages, `x64-windows-static-release` | 122 s (R6) | 14 s (R7) |
| Configure with Ninja | 7 s (R6) | 10 s (R7) |
| Library, test and extension, with trimmed godot-cpp | 43 s (R6) | 3 s (R7) |
| 100 generated files | 160 s (R6) | 1 s (R7) |
| **Sum** | **332 s** | **28 s** |
| First Godot import | 7 s (R6) | 6 s (R7) |

- **Trim godot-cpp.** Building all of it took 518 s on Windows (R1) and 226 to 376 s on Linux (R1, R2). With a
  [build profile](../../research-spike/extension/build_profile.json) that names only the classes we use, the whole extension
  took 28 to 43 s on Windows (R2 to R6) and 15 to 24 s on Linux (R2). The profile must include `OS`, or godot-cpp doesn't compile (R1).
- **Don't take godot-cpp from vcpkg**, as issue 7 plans. [Its port](https://github.com/microsoft/vcpkg/blob/master/ports/godot-cpp/portfile.cmake)
  builds everything, for debug and release, at version 10.0.0 and for Godot 4.4 (read). Use CMake's `FetchContent` with a checksum,
  as [the spike](../../research-spike/CMakeLists.txt) does.
- **ccache works with MSVC** if CMake uses Ninja inside Visual Studio's command environment
  ([script](../../research-spike/ci/windows-build.sh)). All 177 files came from the cache (R7).
- godot-cpp links the C++ runtime statically by default. The `static` vcpkg packages match that, and godot-cpp has to be added to
  CMake before our own targets ([read](https://github.com/godotengine/godot-cpp/blob/10.0.1-stable/cmake/windows.cmake)).

### 3D screenshots on Windows

| Renderer | Works? | Time per picture | Runs |
|---|---|---|---|
| **Forward+, Direct3D 12** (`--rendering-driver d3d12`) | Yes, 12 of 12 at 200 houses | 7 s, or 11 to 20 s when also timing 10 frames | R6, R7 |
| Compatibility, OpenGL through ANGLE (`opengl3_angle`) | Yes, 5 of 5 | 2 to 3 s, the first 8 to 15 s | R6, R7 |
| Forward+, Vulkan | No: no driver, and Godot hangs | stopped after 90 s | R6 |
| Compatibility, native OpenGL | No: no driver, and Godot hangs | stopped after 90 s | R6 |

- Direct3D runs on [WARP](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/directx-warp), Windows' own software
  renderer. Nothing has to be installed.
- 5,000 houses (316,000 triangles) took 20 s, at 1.6 s per frame (R6).
- Direct3D 12 is also what new Godot projects use on Windows since 4.6
  ([read](https://github.com/godotengine/godot/blob/4.7.2-stable/doc/classes/ProjectSettings.xml)), so the pictures match what users see.
- **Draw into a `SubViewport`, not the window.** The desktop there is only about 1024 pixels wide and cropped the first pictures
  (R6). A `SubViewport` gives 1280 x 720 (R7).

![Windows, Forward+ on Direct3D 12](github-runners/windows-forward-d3d12.png)

## 3. Linux: 3D screenshots

Not needed while the app is Windows only, but they work. Godot needs a display, so run it under `xvfb-run`.

| Renderer | Works? | Time per picture (200 houses) | Frame time | 3.2 million triangles |
|---|---|---|---|---|
| **Forward+ on software Vulkan** | 52 of 52 | 4 to 7 s, first 10 to 16 s | 0.17 to 0.39 s | 14 to 29 s |
| Compatibility on software OpenGL | 50 of 50 | 2 to 4 s, first 4 to 11 s | 0.11 to 0.27 s | 11 to 31 s |
| Mobile on software Vulkan | 6 of 6 | 8 to 14 s (first only) | 0.14 to 0.27 s | not tested |
| `--headless` | No picture at all | | | |

Measured in R3, R4 and R5 on `ubuntu-24.04` and `ubuntu-26.04`. "First" is the first picture on a fresh machine.

- **Packages:** `mesa-vulkan-drivers` from Ubuntu's own archive (17.5 MB, 8 to 27 s), for Vulkan only. The rest is already on the
  image: `xvfb`, `libgl1-mesa-dri`, `libglx-mesa0`, `mesa-libgallium`, `libvulkan1`.
- **Options:** `--rendering-method forward_plus --rendering-driver vulkan --audio-driver Dummy --disable-vsync`, with
  `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json`.
- **How the pictures differ:** OpenGL is much too bright when the sun casts shadows, and pale walls turn white. Mean brightness was
  180 of 255 against 138 with Forward+. Without shadows it was 144 against 140 (R4). Godot's docs
  [name the cause](https://docs.godotengine.org/en/4.8/tutorials/3d/lights_and_shadows.html): with that renderer, light with shadows
  is added in the wrong colour space. So check colours with Forward+ only.
- **They repeat exactly.** The same scene gave the same file in every repeat, also on processors of different makers (R3 to R5).
  Between Ubuntu 24.04 and 26.04, and between Linux Vulkan and Windows Direct3D 12, a handful of pixels differ. Compare before and
  after pictures from the same system, or allow a small tolerance.
- Chrome's built-in software Vulkan doesn't work with Godot (R3).

| Forward+ on software Vulkan | Compatibility on software OpenGL |
|---|---|
| ![Linux, Forward+](github-runners/linux-forward-vulkan.png) | ![Linux, OpenGL](github-runners/linux-opengl.png) |

## 4. Versions to pin

| What | Pin | Why |
|---|---|---|
| Godot | **4.7.2** | Fully supported ([read](https://docs.godotengine.org/en/4.8/about/release_policy.html)). 4.8 is 13 days old and has open reports such as [a deadlock while loading scenes](https://github.com/godotengine/godot/issues/126500). |
| godot-cpp | **10.0.1**, with `GODOTCPP_API_VERSION` 4.7 | An extension built for 4.7 also ran in 4.8, and the picture was practically the same (Linux, R3). So the move to 4.8 should be easy. |
| Linux | **`ubuntu-26.04`**, GCC 15.2, CMake 4.5, Ninja 1.13 | `ubuntu-latest` already means this (R1). GitHub's docs page still says 24.04. |
| Windows | **`windows-2025`**, MSVC 19.52 (Visual Studio 2026), CMake 4.5 | See below. |
| Language | C++20 | Built on both systems. |
| vcpkg | `builtin-baseline` of [release 2026.10.16](https://github.com/microsoft/vcpkg/releases/tag/2026.10.16) | Worked on both images (R6). |

- Godot's docs suggest the newest version for new projects, so 4.8 is also defensible. Advice: move when 4.8.1 is out.
- **Windows will change.** GitHub is [moving its images to Visual Studio 2027](https://github.com/actions/runner-images/issues/15373),
  and the label for 2026 is being retired since 1 December (read). On 23 December `windows-2025` still had 2026 (R6). So let
  `vswhere` find the compiler and never write a Visual Studio version into a script. The owner's PC can use Visual Studio 2022 or 2026:
  Godot [lists both](https://docs.godotengine.org/en/4.8/engine_details/development/compiling/compiling_for_windows.html) (read, only 2026 tested).

## 5. The factory workflows

### Setup steps, in place of the Node ones

Applies to the agent jobs of all four (`explore`, `decompose`, both `implement` jobs, `review`):

1. `runs-on: ubuntu-26.04` instead of `ubuntu-latest`, and `cache-mode: read`.
2. **Keep Node 22 and `npm ci`**, because the factory's own scripts are TypeScript. But the repo has no `package.json`, lock file or
   root `tsconfig.json`, so these steps can't work today. They need a small `package.json` with `@ai-hero/sandcastle`, `tsx`,
   `zod`, and `vitest` for their one test.
3. Restore the ccache and vcpkg folders. Download ccache and check its checksum.
4. Install the vcpkg packages, configure and build **before the agent starts**, so its first build takes seconds.
5. Remove `agent-browser`, its Chrome cache, and "Migrate and seed the database".
6. Replace the `.husky` check with this project's own commit hook. `.husky/`, `scripts/pre-commit.sh` and `CODING_STANDARDS.md` don't
   exist here, yet the workflows or prompts rely on them.
7. In the prompts, replace `npm run build` and `npm run check` with the CMake build and `ctest`. Evidence pictures come from the
   command-line tool, which draws plans without Godot.

Two normal workflows have to exist first: a Linux build for pull requests and pushes to main, and a Windows app build that does the
same and uploads a screenshot. The pushes to main fill the caches.

### Time limits

| Job | Now | Advice |
|---|---|---|
| explore | 45 min | 45 |
| implement a ticket | 45 min | **90** |
| implement a spec: decompose | 30 min | 30 |
| implement a spec: implement | 60 min | **90** |
| review (builds, and may fix) | 45 min | **60** |
| The jobs without an agent | 5 to 10 min | unchanged |
| The setup and first build, as one step | none | **15** |
| New: Linux build | | **20** |
| New: Windows app build with screenshot | | **30** |

The building itself needs little: at most 3 minutes at the start, then about a minute or two for a full rebuild of 100 files. The extra
time is for agents that rebuild and test many times. That part is a guess, because no agent has worked on C++ here yet. GitHub's own
limit is [6 hours per job](https://docs.github.com/en/actions/reference/limits), and standard runners are
[free for public repos](https://docs.github.com/en/actions/reference/runners/github-hosted-runners) (read).

## 6. Traps

- **Different geometry per system.** GCC on the `ubuntu-26.04` runner builds for newer processors (`x86-64-v3`) by default and merges
  a multiplication and an addition into one step, which rounds differently. The spike's checksum for one seed therefore differed from
  Windows (R6). With `-ffp-contract=off` it was identical (R7). An ordinary Ubuntu GCC may not show this, so test it on the runner.
  The same default means that Linux programs built there may not start on older processors.
- **The first Godot import crashes** when a project has a C++ extension: exit code 134, in both jobs that tried it (R2). It is
  [a known bug](https://github.com/godotengine/godot/issues/111645), also in 4.8. Writing `.godot/extension_list.cfg` with the path of
  the `.gdextension` file before the import avoids it (R3 to R7).
- **A missing driver can go unnoticed.** Forward+ then falls back to OpenGL with only a warning in the log, and the run passes (R3).
  Switch off `rendering/rendering_device/fallback_to_opengl3` for screenshots and print the renderer in use. Without the fallback,
  Godot hung on Windows (R6), so always run it with a `timeout`.
- **CMake scans C++20 files for modules** by default, an extra step for each file (R1). We use none, so set
  `CMAKE_CXX_SCAN_FOR_MODULES OFF`.
- **Git Bash on the Windows image has no `unzip`** (R1). Use `7z`.
- **Runner images change about weekly** ([read](https://github.com/actions/runner-images#readme)). A new compiler makes the whole cache useless once, so cold times will come back now and then.

## 7. What stays open

- **Biggest uncertainty:** how long agents need for a C++ ticket, and how heavy the real code and its many-seed tests are. Check the
  time limits after the first three to five factory runs.
- Not tested: the finished Windows download (release build, Godot's export and its templates), Godot 4.8 on Windows, and
  Visual Studio 2022 and 2027.
- Not tested: pictures of real City Grammar buildings. The spike draws simple houses with about 60 triangles each.

## The runs

| | Run | What it did |
|---|---|---|
| R1 | [51322590847](https://github.com/ruediger-m/city-grammar/actions/runs/51322590847) | Cold builds with all of godot-cpp. Ended red: `OS` missing in the profile, no `unzip` on Windows |
| R2 | [51324164335](https://github.com/ruediger-m/city-grammar/actions/runs/51324164335) | Cold builds with trimmed godot-cpp. Ended red: import crash, no `unzip` |
| R3 | [51325875535](https://github.com/ruediger-m/city-grammar/actions/runs/51325875535) | Cached Linux builds, first Linux screenshots |
| R4 | [51326644128](https://github.com/ruediger-m/city-grammar/actions/runs/51326644128) | Shadows, a heavy scene, GCC against Clang |
| R5 | [51327370295](https://github.com/ruediger-m/city-grammar/actions/runs/51327370295) | A whole setup from tools to picture: 104 s cold, 36 s cached. Read-only cache |
| R6 | [51328736322](https://github.com/ruediger-m/city-grammar/actions/runs/51328736322) | vcpkg, cold Windows build with ccache, Windows screenshots |
| R7 | [51331354160](https://github.com/ruediger-m/city-grammar/actions/runs/51331354160) | The same with caches, fixed picture size, multiply-add check |

GitHub deletes logs and pictures of old runs after a while, so three pictures are kept next to this file.
