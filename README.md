# Lugdunum3D

Lugdunum is a C++14 rendering engine built on Vulkan. Start with [Hello](./samples/hello) to see the Damaged Helmet rendered with physically based materials, environment lighting and bloom. Use [Stress](#stress) to explore larger grids of helmets or [run automated benchmarks](#stress-benchmarks).

![Hello sample showing the Damaged Helmet](./doc/hello.jpg)

*Battle Damaged Sci-fi Helmet – PBR* by [theblueturtle_](https://sketchfab.com/models/b81008d513954189a063ff901f7abfe4).

## Build on Windows x64

This guide covers **Windows 11 x64, Visual Studio 2026 and Ninja** in Release mode. Run the commands in order in the same **x64 Native Tools Command Prompt for Visual Studio** (`cmd.exe`). Start in a short, writable path such as `C:\dev`. The first build needs internet access.

### Prerequisites

- Git for Windows.
- Visual Studio with **Desktop development with C++**, including the MSVC x64 compiler, Windows SDK, C++ CMake tools for Windows (CMake 3.25+ and Ninja) and vcpkg.
- A Vulkan-capable GPU and driver to run either sample. The build obtains Vulkan headers and the `glslc` shader compiler from vcpkg. The standalone Vulkan SDK is optional.

Check your terminal before cloning. The compiler banner should say **x64**. The last command checks that the vcpkg toolchain file exists.

```bat
cl
cmake --version
ninja --version
vcpkg version
dir "%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"
```

If `VCPKG_ROOT` is unset, use `set "VCPKG_ROOT=%VSINSTALLDIR%\VC\vcpkg"` for the Visual Studio installation, or set it to the root of your standalone vcpkg checkout.

### 1. Clone the engine

If you already have a checkout, start at its root and skip the clone. When testing a pull request, use its source branch in place of `dev`.

```bat
git clone --branch dev https://github.com/Lugdunum3D/Lugdunum.git
cd Lugdunum
```

Run the following build steps from the repository root. The model, textures, environment map and shader sources are included in [resources](./resources).

### 2. Fetch the ImGui sources

The engine builds [Dear ImGui v1.93.1](https://github.com/ocornut/imgui/releases/tag/v1.93.1) and its bundled FreeType integration into `lug-graphics`. Lugdunum supplies the platform events and Vulkan renderer.

```bat
git clone https://github.com/ocornut/imgui.git thirdparty\imgui
git -C thirdparty\imgui switch --detach 1ddd7ee13d12cf2663ca175141e38398fab39711
```

If you already have the clone, run only the second command. Run `git -C thirdparty\imgui fetch --tags` first if the revision is missing. You can leave an older `imgui_club` checkout in place.

### 3. Build the glTF loader

Use the [glTF2-loader revision pinned below](https://github.com/Lugdunum3D/glTF2-loader/commit/840f3136145a3fc6bc2dab516f620be7988f5414) for the MSVC fixes. Keep its source checkout separate from the local installation. CMake looks for the headers and static library under `thirdparty\glTF2-loader`.

```bat
git clone --branch dev https://github.com/Lugdunum3D/glTF2-loader.git thirdparty\glTF2-loader-src
git -C thirdparty\glTF2-loader-src switch --detach 840f3136145a3fc6bc2dab516f620be7988f5414

cmake -S thirdparty\glTF2-loader-src -B build\gltf -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\gltf
cmake --install build\gltf --prefix "%CD%\thirdparty\glTF2-loader"
```

### 4. Configure the engine and samples

CMake uses [vcpkg.json](./vcpkg.json) to install Vulkan Headers, Shaderc, fmt and FreeType. The first configuration can take several minutes.

```bat
cmake -S . -B build -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DBUILD_SAMPLES=ON
```

For an **engine-only build**, use `-DBUILD_SAMPLES=OFF` in the configure command and run `cmake --build build --parallel 6`. The DLLs are in `build\lib`. The local dependencies in steps 2 and 3 are required in both cases.

### 5. Build and run a sample

Choose [Hello](#hello) or [Stress](#stress) and run its commands from the repository root. Each target builds the five engine libraries, compiles the shaders and copies the runtime resources. The `pushd` command sets the working directory so the sample can find its assets. Close the window to return to the repository root with `popd`.

#### Hello

```bat
cmake --build build --target hello --parallel 6
pushd build\samples\hello
hello.exe
popd
```

| Keys | Action |
| --- | --- |
| WASD (QWERTY), ZQSD (AZERTY) or arrow keys | Move forward, left, backward and right |
| Space / Left Shift | Move up / down |
| C / Left Alt | Capture / release the mouse for camera rotation |
| F1 / F2 | Cycle through display modes |
| B | Toggle bloom |
| O / L | Raise / lower the bloom threshold |
| F3 | Hide or show the interface |

#### Configure the Hello controls

The [default bindings](./resources/config/input.ini) are copied to the sample directory at build time. For personal overrides, create `build/samples/hello/config/input.local.ini` and restart Hello. Only include the actions you want to change. Each line replaces all bindings for one action. An empty value disables it.

```ini
[Camera]
MoveForward = Key.E, Key.Up
CaptureMouse = Mouse.Right
```

`Scan.W` uses the physical position of W on a US keyboard (Z on French AZERTY). `Key.W` follows the active keyboard layout. Scan codes cover the letter and number rows. Use logical keys for arrows, modifiers and function keys. A malformed override file leaves the defaults in place.

The **Performance** panel shows the mean FPS, frame time history and maximum frame time over the last 120 frames. The timings include presentation waits and do not measure GPU execution time. **BRDF LUT** displays a texture from the engine.

Expand **Input** to see which actions are down. Type in **Filter actions** to check that the camera and renderer shortcuts stay idle during text entry. Click outside the field to restore controls.

#### Stress

[Stress](./samples/stress) starts with 100 helmets in a 10 × 10 grid using **Unique Textures**. You can build it directly after step 4.

```bat
cmake --build build --target stress --parallel 6
pushd build\samples\stress
stress.exe
popd
```

In the **Scene** panel, change the grid size, toggle bloom or choose a **Mode**. The overlay tracks frame times, draw calls, triangle counts and descriptor cache usage.

| Mode | What changes across the grid |
| --- | --- |
| Shared Material | All helmets use the original material and textures. |
| Unique Materials | Each helmet has its own material parameters and shares the original textures. |
| Unique Textures | Each helmet gets its own material and a generated 64 × 64 base color texture. The other textures remain shared. |

The camera controls match [Hello](#hello). Press **Page Up** or **Page Down** to grow or shrink the grid, **Home** to reset the camera, **B** to toggle bloom and **F3** to show or hide the overlay. To override the [Stress bindings](./resources/config/stress.ini), create `build\samples\stress\config\stress.local.ini` and restart Stress.

#### Stress benchmarks

Once you have built [Stress](#stress), run a quick check from the repository root.

```bat
pushd build\samples\stress
stress.exe --benchmark-quick
popd
```

Each run tests **36 scenarios** without ImGui and exits automatically. It combines six grid sizes (1, 16, 64, 100, 400 and 1,024 helmets) with the three material modes and bloom off and on.

To change profiles or enable VSync, replace the `stress.exe` line above with one command from this table.

| Profile | Request VSync off | Request VSync on | Warm-up + measurement per scenario | Approx. total |
| --- | --- | --- | --- | --- |
| Quick | `stress.exe --benchmark-quick` | `stress.exe --benchmark-quick --vsync` | 0.25 s + 1 s | 1 min |
| Full | `stress.exe --benchmark` | `stress.exe --benchmark --vsync` | 3 s + 10 s | 8 min |

Use `--vsync` only with a benchmark profile. Both profiles warm up for at least 5 frames and measure at least 10 frames. For performance comparisons, use the full profile in Release with Vulkan validation layers disabled and keep the window size unchanged.

Each run writes a timestamped CSV under `build\samples\stress\benchmarks` and prints its path to the console. A complete run has 36 data rows. Match rows by `helmets`, `mode` and `bloom` when comparing runs.

- **Presentation.** Benchmarks request `IMMEDIATE` by default and fall back to `FIFO` if unavailable. With `--vsync`, they request `FIFO`. Check `present_mode` for the selected mode and `vsync_requested` for the flag (0 or 1).
- **Timing.** Compare `fps` and `mean_ms` for throughput and `p95_ms` and `p99_ms` for slow frames. Frame times include presentation waits. The CSV reports `setup_ms` and `warmup_ms` separately.
- **Rendering.** Draw calls, triangles and descriptor counts describe the last measured frame. Cache hits and misses cover the entire measurement interval.

### Test input without a GPU or Google Mock

After configuring the engine in step 4, run these commands from the repository root.

```bat
cmake -S . -B build -DBUILD_INPUT_TESTS=ON
cmake --build build --target lug-input-tests
ctest --test-dir build -R core.input --output-on-failure
```

### Troubleshooting

- **CMake rejects a 64-bit package.** Check that `cl` targets x64. In an x64 prompt, repeat step 4 with `cmake --fresh -S .` in place of `cmake -S .` to clear the cached compiler selection.
- **Missing `shaders/fullscreen-quad.vert.spv`.** Rebuild the sample and launch it from its own directory as shown in step 5.
- **Unknown target `stress`.** Check that your checkout contains `samples\stress\CMakeLists.txt` and repeat step 4 with `-DBUILD_SAMPLES=ON`.
- **Outdated engine DLLs.** Close the sample and repeat its build command in step 5 to refresh its runtime DLLs.

## Other examples

The top-level `BUILD_SAMPLES` option enables Hello and Stress. The examples below use the original build system and have not been verified with the current toolchain.

### [Triangle](./samples/triangle)

<img src="./doc/triangle.jpg" height="96px" align="left">

Renders a colored triangle.
<br><br><br><br>

### [Cube](./samples/cube)

<img src="./doc/cube.jpg" height="96px" align="left">

This basic example draws a procedurally generated rotating cube.
<br><br><br><br>

### [Sphere PBR](./samples/sphere_pbr)

<img src="./doc/sphere_pbr.jpg" height="96px" align="left">

This example draws a procedurally generated rotating sphere using PBR, which is lit by 4 directional lights.
<br><br><br>

### [Spheres PBR](./samples/spheres_pbr)

<img src="./doc/spheres_pbr.jpg" height="96px" align="left">

An array of spheres shows how PBR materials change across a range of parameter values.
Move the camera to explore the reflections under four directional lights.
<br><br>

## Project history

Lugdunum began as a two-year graduation project. The team ended active maintenance in March 2018. The [original documentation](./doc/README.md) and [architecture notes](./doc/architecture.md) describe that version. The old ThirdParty-Builder workflow and its download server are no longer needed for the Windows build above.

The original test suite uses `BUILD_TESTS` and Google Mock. It has not been validated with the current dependency set. Linux and Android builds also remain unverified on this branch.

### Historical toolchains

| Compiler            | Operating System                     | Architecture | Version String |
|---------------------|--------------------------------------|--------------|----------------|
| Clang 3.8           | Android NDK r14b with Unified Header | arm64-v8a    | Android clang version 3.8.275480  (based on LLVM 3.8.275480) |
| Visual Studio 2017  | Windows 10 Build 16170               | x64          | MSVC 19.10.25017.0 |
| GCC 6.2.0           | Linux Ubuntu 16.04.1 with kernel 4.8 | x64          | gcc version 6.2.0 20160901 |
| GCC 6.2.0           | Linux Tegra-Ubuntu 4.4.15            | aarch64      | gcc version 6.2.0 20160901 |
