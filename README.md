# Lugdunum3D

Lugdunum is a C++14 rendering engine built on Vulkan. Start with [Hello](./samples/hello) to see the Damaged Helmet rendered with physically based materials, environment lighting and bloom.

![Hello sample showing the Damaged Helmet](./doc/hello.jpg)

*Battle Damaged Sci-fi Helmet – PBR* by [theblueturtle_](https://sketchfab.com/models/b81008d513954189a063ff901f7abfe4).

## Build on Windows x64

This guide covers **Windows 11 x64, Visual Studio 2026 and Ninja** in Release mode. Run the commands in order in the same **x64 Native Tools Command Prompt for Visual Studio** (`cmd.exe`). Start in a short, writable path such as `C:\dev`. The first build needs internet access.

### Prerequisites

- Git for Windows.
- Visual Studio with **Desktop development with C++**, including the MSVC x64 compiler, Windows SDK, C++ CMake tools for Windows (CMake 3.25+ and Ninja) and vcpkg.
- A Vulkan-capable GPU and driver to run Hello. The build obtains Vulkan headers and the `glslc` shader compiler from vcpkg. The standalone Vulkan SDK is optional.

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

### 4. Build the engine and Hello

CMake uses [vcpkg.json](./vcpkg.json) to install Vulkan Headers, Shaderc, fmt and FreeType. The first configuration can take several minutes. Building the `hello` target also builds all five engine libraries, compiles the shaders and copies the runtime resources.

```bat
cmake -S . -B build -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DBUILD_SAMPLES=ON

cmake --build build --target hello --parallel 6
```

For an **engine-only build**, use `-DBUILD_SAMPLES=OFF` in the configure command and run `cmake --build build --parallel 6`. The DLLs are in `build\lib`. The local dependencies in steps 2 and 3 are required in both cases.

### 5. Run Hello

```bat
pushd build\samples\hello
hello.exe
popd
```

Hello loads `config`, `shaders`, `models` and `textures` relative to the working directory. Run it from the sample directory. Close the window to return to the repository root.

| Keys | Action |
| --- | --- |
| WASD (QWERTY), ZQSD (AZERTY) or arrow keys | Move forward, left, backward and right |
| Space / Left Shift | Move up / down |
| C / Left Alt | Capture / release the mouse for camera rotation |
| F1 / F2 | Cycle through display modes |
| B | Toggle bloom |
| O / L | Raise / lower the bloom threshold |
| F3 | Hide or show the interface |

### Configure the controls

The [default bindings](./resources/config/input.ini) are copied to the sample directory at build time. For personal overrides, create `build/samples/hello/config/input.local.ini` and restart Hello. Only include the actions you want to change. Each line replaces all bindings for one action. An empty value disables it.

```ini
[Camera]
MoveForward = Key.E, Key.Up
CaptureMouse = Mouse.Right
```

`Scan.W` uses the physical position of W on a US keyboard (Z on French AZERTY). `Key.W` follows the active keyboard layout. Scan codes cover the letter and number rows. Use logical keys for arrows, modifiers and function keys. A malformed override file leaves the defaults in place.

The **Performance** panel shows the mean FPS, frame time history and maximum frame time over the last 120 frames. The timings include presentation waits and do not measure GPU execution time. **BRDF LUT** displays a texture from the engine.

Expand **Input** to see which actions are down. Type in **Filter actions** to check that the camera and renderer shortcuts stay idle during text entry. Click outside the field to restore controls.

### Test input without a GPU or Google Mock

After configuring the engine in step 4, run these commands from the repository root.

```bat
cmake -S . -B build -DBUILD_INPUT_TESTS=ON
cmake --build build --target lug-input-tests
ctest --test-dir build -R core.input --output-on-failure
```

### Troubleshooting

- **CMake rejects a 64-bit package.** Check that `cl` targets x64. In an x64 prompt, repeat step 4 with `cmake --fresh -S .` in place of `cmake -S .` to clear the cached compiler selection.
- **Missing `shaders/fullscreen-quad.vert.spv`.** Check that step 4 finished successfully, then launch from the directory in step 5.
- **Hello still uses an older engine DLL.** Close Hello and rebuild with `cmake --build build --target hello`. If only a DLL was relinked, the post-build copy may not run. From the repository root, run `copy /Y build\lib\lug-*.dll build\samples\hello` before restarting Hello.

## Other examples

The top-level `BUILD_SAMPLES` option currently adds only Hello. The examples below use the original build system and have not been verified with the current toolchain.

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
