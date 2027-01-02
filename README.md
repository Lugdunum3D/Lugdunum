# Lugdunum3D

Lugdunum is a C++14 rendering engine built on Vulkan. Start with [Triangle](#triangle) to build a mesh from three vertices, or try [Hello](#hello) to see the Damaged Helmet with physically based materials, environment lighting and optional bloom. Compare surface finishes in [Materials](#materials), use [Stress](#stress) to explore grids of helmets, walk through [Sponza](#sponza) or [measure frustum culling](#frustum-culling-benchmarks) in both scenes.

Bloom starts disabled, including in the night scene. Press **B** in Hello, Stress or Sponza to try it. The explicit PEX presentation preset and bloom comparison benchmarks still enable it.

![Hello sample showing the Damaged Helmet with bloom](doc/bloom.png)

*Battle Damaged Sci-fi Helmet – PBR* by [theblueturtle_](https://sketchfab.com/models/b81008d513954189a063ff901f7abfe4).

## Build on Windows x64

This guide covers **Windows 11 x64, Visual Studio 2026 and Ninja** in Release mode. Run the commands in order in the same **x64 Native Tools Command Prompt for Visual Studio** (`cmd.exe`). Start in a short, writable path such as `C:\dev`. The first build needs internet access.

### Prerequisites

- Git for Windows.
- Visual Studio with **Desktop development with C++**, including the MSVC x64 compiler, Windows SDK, C++ CMake tools for Windows (CMake 3.25+ and Ninja) and vcpkg.
- A Vulkan 1.4 loader and driver, with graphics and compute on the same queue family. The samples also require swapchain presentation support. The build obtains Vulkan headers and the `glslc` shader compiler from vcpkg. The standalone Vulkan SDK is optional.

For a new build, set the console to UTF-8 before configuring either project. Repeat `chcp 65001` in each new build terminal. If you use an IDE, keep the same encoding for configuration and compilation. Existing builds can keep a consistent encoding such as CP850.

The compiler banner should say **x64**. The last command checks that the vcpkg toolchain file exists.

```bat
chcp 65001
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

Run the following build steps from the repository root. [Resources](./resources) contains the helmet, textures, environment map and shader sources. [Sponza](#sponza) uses a separate, optional asset.

### 2. Fetch the ImGui sources

The engine builds [Dear ImGui v1.93.1](https://github.com/ocornut/imgui/releases/tag/v1.93.1) and its bundled FreeType integration into `lug-graphics`. Lugdunum supplies the platform events and Vulkan renderer.

```bat
git clone https://github.com/ocornut/imgui.git thirdparty\imgui
git -C thirdparty\imgui switch --detach 1ddd7ee13d12cf2663ca175141e38398fab39711
```

If you already have the clone, run only the second command. Run `git -C thirdparty\imgui fetch --tags` first if the revision is missing. You can leave an older `imgui_club` checkout in place.

### 3. Build the glTF loader

Use [glTF2-loader](https://github.com/Lugdunum3D/glTF2-loader) with support for `POSITION` bounds, normal map scale and occlusion strength. Earlier builds can silently use 1 for both material factors. Rebuild and install the headers and static library together after upgrading.

```bat
git clone https://github.com/Lugdunum3D/glTF2-loader.git thirdparty\glTF2-loader-src
git -C thirdparty\glTF2-loader-src switch --detach 924a548032afa894510985ea2c6929bb6cc3b6ba

cmake -S thirdparty\glTF2-loader-src -B build\gltf -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\gltf
cmake --install build\gltf --prefix "%CD%\thirdparty\glTF2-loader"
```

For a Debug engine build, repeat these commands from the first `cmake` line with `build\gltf-debug` and `-DCMAKE_BUILD_TYPE=Debug`. The Debug library `gltf2-loader-d.lib` can coexist with the Release library in the same installation.

### 4. Configure the engine and samples

CMake uses [vcpkg.json](./vcpkg.json) to install Vulkan Headers, Shaderc, fmt and FreeType. The first configuration can take several minutes.

On Windows with MSVC and Ninja, Lugdunum checks that Ninja records direct and transitive headers for both C and C++. Each build then checks the localized `/showIncludes` prefix once before compiling engine or sample objects. A mismatch stops the build to prevent stale binaries. See [Troubleshooting](#troubleshooting) for recovery steps.

```bat
cmake -S . -B build -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DBUILD_SAMPLES=ON
```

For an **engine-only build**, use `-DBUILD_SAMPLES=OFF` in the configure command and run `cmake --build build --parallel 6`. The DLLs are in `build\lib`. The local dependencies in steps 2 and 3 are required in both cases.

#### Optional FSR 3.1.4 provider on Windows x64

FSR is off by default. To build the Vulkan provider and its headless test, use the x64 MSVC prompt from step 4.

```bat
cmake -S . -B build/fsr -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_TARGET_TRIPLET=x64-windows ^
  -DLUG_ENABLE_FSR=ON -DBUILD_SAMPLES=ON -DBUILD_GPU_TESTS=ON
cmake --build build/fsr --parallel 6
ctest --test-dir build/fsr -R "^graphics\.fidelityfx$" --output-on-failure
```

The first build fetches the required parts of [FidelityFX SDK 1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/c6efa6bf7f2027b3ec94f28578bb5965eabb9e55) with Git. It applies a [one-line GLSL patch](cmake/patches/fsr314-luma.patch) so the luma history storage format matches the RGBA16F allocation ([AMD #161](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/issues/161)). vcpkg supplies the Vulkan import library. A separate Visual Studio x64 build uses AMD's bundled shader tools to produce a local Release DLL, including for Debug builds of Lugdunum.

To reuse an existing SDK Git checkout, add `-DLUG_FSR_SDK_DIR=C:/path/to/FidelityFX-SDK` when configuring. The checkout must contain the pinned commit and required Git objects. CMake reads the committed sources into the build directory and leaves local changes untouched. This avoids the AMD download. vcpkg still needs its dependencies or a populated cache.

CMake copies `amd_fidelityfx_vk.dll` and `LICENSE-FidelityFX.txt` to the engine and sample output directories. The Vulkan renderer loads the DLL from the executable directory. If the DLL or a required GPU capability is missing, the renderer continues on the selected GPU with FSR unavailable. On a compatible GPU, the headless test verifies the provider version and creates and destroys an FSR 3.1.4 context before and after device recreation. Samples use their native resolution by default.

Hello, Materials and Sponza accept `--1080p` to open a borderless 1920 × 1080 window. On its own, this renders at native 1080p. Add `--fsr-quality` or `--bilinear` to render at 1280 × 720 and upscale to 1920 × 1080. Without `--1080p`, Materials and Sponza open at 1280 × 720 and Hello opens at 800 × 600 (1280 × 720 for reference views).

Start at the repository root and run each executable **from its own sample directory** so it can find its shaders and assets. These commands use the `build/fsr` directory configured above.

```bat
pushd build\fsr\samples\sponza
.\sponza.exe --night --fsr-quality --1080p
popd

pushd build\fsr\samples\materials
.\materials.exe --1080p --fsr-quality
popd

pushd build\fsr\samples\hello
.\hello.exe --1080p --bilinear
popd
```

Both upscaling modes use single-sample rendering at two thirds of the display size on each axis (853 × 480 at 1280 × 720). They start with bloom off and enable GPU timings. Only the bilinear path can turn bloom back on. Neither mode can be combined with benchmark presets, MSAA, alpha-to-coverage or the PEX preset.

Bilinear works without the AMD SDK. Quality requires the FSR provider, sampled D32 depth and an internal image of at least 2 × 2 pixels. Requesting it on an unsupported configuration fails at initialization. It adds subpixel jitter and rigid motion vectors and reconstructs HDR before tone mapping. The overlay includes the reconstruction time in Forward. Neither mode enables frame generation.

When integrating cameras, call `View::resetTemporalHistory()` on cuts. Camera replacement, resolution changes and view recreation reset history automatically. The current path supports opaque and cutout geometry, rigid transforms and skybox rotation. It has no reactive mask for animated materials.

### 5. Build and run a sample

Choose [Triangle](#triangle), [Hello](#hello), [Materials](#materials), [Stress](#stress) or [Sponza](#sponza) and run its commands from the repository root. Each target builds the five engine libraries, compiles the shaders and copies the runtime resources. Use `pushd` so the executable can find its `shaders` directory. After closing the window, use `popd` to return to the repository root.

Press **Esc** to quit an interactive Hello, Materials or Sponza session, including in borderless mode. To remap it, set `Quit` under `[Application]` in the sample's local input file. When an ImGui field has keyboard focus, Esc cancels the edit first.

#### Triangle

[Triangle](./samples/triangle/src/Application.cpp) builds an indexed mesh in C++. It needs no model or texture files. Complete steps 1–4 above, including the engine's ImGui and glTF2-loader dependencies.

```bat
cmake --build build --target triangle --parallel 6
pushd build\samples\triangle
triangle.exe
popd
```

The **Lugdunum / Triangle** window opens at 800 × 600. Resize it to check that the triangle stays centered and keeps its proportions. The camera is fixed.

[<img src="./doc/triangle.png" width="480" alt="Triangle on black with red at the top, blue at the lower left and green at the lower right">](./doc/triangle.png)

See [How Triangle draws its first frame](./doc/quickstart.md#how-triangle-draws-its-first-frame) to follow the data from vertex buffers to the screen.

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

#### Materials

[Materials](./samples/materials) lets you compare surface finishes under four point lights. It starts with a 7 × 7 grid of red spheres. Choose **Textured sphere** in ImGui to inspect rusted iron, or replace `materials.exe` below with `materials.exe --textured` to open that view directly.

```bat
cmake --build build --target materials --parallel 6
pushd build\samples\materials
materials.exe
popd
```

| Grid | Textured sphere |
| --- | --- |
| [![Red spheres with roughness increasing to the right and metallic value increasing upwards](./doc/materials-grid.png)](./doc/materials-grid.png) | [![Rusted iron sphere with all three texture maps enabled](./doc/materials-textured.png)](./doc/materials-textured.png) |

- **Grid.** Read across a row to see the highlights broaden as roughness increases. Move up a column to compare a nonmetallic surface at the bottom with a metallic one at the top. Press **Home** to return to the labeled front view.
- **Textured sphere.** Toggle **Base color**, **Metallic / roughness** and **Normal map** independently. Enable **Auto orbit** to move around the sphere, or adjust the distance, elevation and azimuth by hand.

Use **WASD** (QWERTY), **ZQSD** (AZERTY) or the arrow keys to move. **Space** and **Left Shift** move up and down. Press **C** to capture the mouse and **Left Alt** to release it. **Home** resets the camera and stops the orbit. **F3** toggles the interface, including CPU and GPU statistics.

See the [default bindings](./resources/config/materials.ini) and put personal overrides in `build/samples/materials/config/materials.local.ini`. The [Materials walkthrough](./doc/quickstart.md#exploring-materials) explains how to isolate each texture's contribution.

To inspect the pixels before and after tone mapping, follow the [PBR color validation guide](./test/Graphics/PbrColorReference.md#run-the-validation-campaign). It covers CPU checks, Vulkan captures with synchronization validation and offline replay. The standalone HTML report compares the 18 Materials views and four emissive chart captures with CPU predictions, including MSAA boundaries. These tools are optional.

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

#### Sponza

The [Sponza sample](./samples/sponza) uses the [Khronos Sponza glTF directory](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/5bad5aaa0bbb5d0f9cdc934e626f27d0df1e79b8/Models/Sponza/glTF). Keep `Sponza.gltf`, `Sponza.bin` and every referenced PNG and JPEG together. Place them in `resources\models\Sponza` and run the following commands after step 4. To use an existing copy elsewhere, append `-DLUG_SPONZA_DIR="C:/path/to/Models/Sponza/glTF"` to the first command.

```bat
cmake -S . -B build -DBUILD_SAMPLES=ON
cmake --build build --target sponza --parallel 6
pushd build\samples\sponza
sponza.exe
popd
```

CMake skips the target when the glTF or binary file is missing at configure time. The camera controls match [Hello](#hello). Press **Home** to return to the entrance. Use `sponza.exe --bounds` to start with boxes visible. See the [Sponza bindings](./resources/config/sponza.ini) for local overrides in `config\sponza.local.ini`.

Run `sponza.exe --alpha-to-coverage` to start with 4× MSAA and smooth texture cutouts on leaves and chains. Toggle **Alpha-to-Coverage** in the overlay to compare at the same sample count. The renderer defaults to the hard alpha cutoff. Alpha-to-coverage only affects masked geometry with MSAA enabled. Fine details can thin out at a distance, and the sample pattern can vary by GPU.

Run `sponza.exe --night` for a moonlit walkthrough with 20 lanterns (15 point lights and 5 spotlights). Only the moon casts shadows. Press **B** to toggle bloom and **Home** to return to the lanterns. The overlay starts hidden at night. Press **F3** and expand **Frustum culling > Lights** to see how many lights the renderer keeps. The 22 candidates include the ambient light and the moon.

#### Sponza night lighting benchmarks

Run these commands from the Sponza executable directory.

```bat
sponza.exe --benchmark-lights-quick
sponza.exe --benchmark-lights-quick --msaa4x
sponza.exe --benchmark-lights-quick --1080p
sponza.exe --benchmark-lights-quick --1080p --msaa4x
```

Each profile runs 42 cases across the atrium, gallery and corner. The 20 lantern meshes stay in place. Each view tests 0, 1, 4, 20, 50, 100 and 200 local lights, first distributed across the scene, then concentrated in front of the camera. The two zero-light cases provide matching baselines. At 200 lights, 150 are point lights and 50 are spotlights. The moon keeps its three shadow cascades. Bloom and the overlay stay off.

The first 20 lights use the lantern intensities and ranges (5.9 m for points, 5.5 m for spots). Additional lights are dimmer and have a 3.2 m range. Compare the same light count and layout across runs. The cost per light can change above 20.

The benchmark requires hardware shadow comparisons for 3×3 PCF. It uses a borderless window and defaults to 1280 × 720 at 1×. The benchmark checks the actual swapchain size and writes `benchmarks/sponza-lights-*.csv`. The candidate and retained counts include the ambient light and the moon. Subtract two from `kept_lights` to get the local count after frustum culling. Use `--benchmark-lights` for three longer runs in different orders. Add `--vsync` to request FIFO.

#### Material textures and mipmaps

The glTF loader treats base color and emissive RGB as sRGB. Alpha, normal maps, occlusion and metallic-roughness channels stay linear. glTF samplers without an explicit filter use linear magnification and trilinear minification. Explicit `NEAREST` and `LINEAR` minification use only level zero. Anisotropy defaults to 4× for fully linear, mipmapped samplers and is capped by the device.

For textures created in C++, use `builder.addLayer(path, Render::Texture::Format::R8G8B8A8_SRGB)` for sRGB color files. The single-argument overload loads linear UNORM data. The PBR shader expects the sampled color to be linear. Use `builder.setGenerateMipmaps(true)` on a single RGBA8 2D layer and `builder.setMipMapFilter(Render::Texture::Filter::Linear)` for interpolation between levels. Explicit render targets and prefiltered environment maps keep their own mip chains.

Vulkan generates the chain once during upload. The sample targets package `shaders/mipmap.comp.spv`. Ship this file under `shadersRoot` in custom applications that generate RGBA8 mipmaps. The [compute shader](./resources/shaders/mipmap.comp) averages in linear space and weights odd-sized edges by area. If the storage image or compute pipeline is unavailable, texture creation fails with a diagnostic. Single-pixel textures and textures with generation disabled need no compute shader. For glTF `MASK` base colors with a positive cutoff, each texel's linear RGB contribution is also weighted by its alpha. This keeps hidden colors from bleeding into visible edges. Fully transparent footprints retain their average color.

For cutouts using linear minification, package `shaders/alpha-coverage.comp.spv` as well. After generating the chain, the GPU estimates how much of the original texture passes the material's alpha test. It then searches for a per-level alpha adjustment using bilinear samples. This only runs at upload. The adjustment keeps the original image, all RGB values, fully opaque and transparent texels and the final 1×1 average unchanged.

The glTF loader shares corrected textures by effective cutoff (material cutoff divided by base color alpha) in the open interval (0, 1). For nearest minification or thresholds outside this range it keeps the area averages. Custom sRGB textures using linear minification can opt in with both `setAlphaWeightedMipmaps(true)` and `setAlphaCoverageCutoff(cutoff)`. This estimates global coverage at import time. It cannot account for later material changes, vertex alpha or exact screen-space filtering. Very small silhouettes can still flicker.

Use `builder.setAlphaWeightedMipmaps(true)` alongside `setGenerateMipmaps(true)` for equivalent sRGB cutouts created in C++. Opaque and emissive uses of the same glTF texture share the ordinary color chain. A zero cutoff uses the ordinary chain. Single-level images need only one color copy.

To disable anisotropy, set `Vulkan::Renderer::getPreferences().textureAnisotropy` to `1.0f` before loading the scene. With `BUILD_SAMPLES` and `BUILD_GPU_TESTS` enabled, run the headless mipmap checks from the repository root.

```bat
cmake --build build --target lug-mipmap-tests --parallel 6
ctest --test-dir build -R "^graphics[.]mipmaps$" --output-on-failure
```

#### Compare Forward and Forward+

For a matched pair, run the same light benchmark twice from the Sponza executable directory.

```bat
sponza.exe --benchmark-lights-quick --1080p --no-forward-plus
sponza.exe --benchmark-lights-quick --1080p
```

The first command shades every light retained by the camera. The second allows Forward+ to intersect 64 × 64 pixel tile masks with 128 logarithmic depth slices. Both paths preserve the light order and use the same range, cone, BRDF and shadow tests. The renderer compiles the grid variant of each material pipeline on first use.

Compare rows by view, layout, light count and run. The CSV distinguishes whether Forward+ was allowed (`forward_plus_enabled`) from how many views used it (`forward_plus_views`). The two light upload columns report median and P95 CPU time in milliseconds, including light packing, mask construction and writing the mapped buffer.

The default policy keeps the full list at 32 retained lights or fewer, when fewer than one in eight light/tile pairs can be rejected, when frustum culling is off, for unsupported projections and when the active masks exceed 1 MiB. These are selection limits, not light count limits. The interactive walkthrough has 22 lights including the two globals, so use the benchmark to exercise Forward+.

#### Inspect frustum culling

Both Stress and Sponza test one world-space bounding box per mesh primitive instance. The renderer keeps an entire primitive whenever its box might intersect the view. Several walls in Sponza share a primitive, so a wall behind the camera can survive this test. Objects hidden behind a wall can also survive.

1. Press **F3** if the interface is hidden. In **Frustum culling**, compare **Candidates**, **Kept** and **Culled** for primitives and triangles. Toggle **Enabled** to see how drawing the whole scene changes the counters. Invalid bounds are kept.
2. With culling enabled, press **F4** and select **Visibility** under **Debug**. Green boxes mark retained primitives and red boxes mark rejected ones.
3. Check **Freeze frustum** and move away. The yellow outline stays in place while the camera moves. Use **Show culled only** to isolate rejected boxes, or **Single primitive** to inspect one box. Uncheck **Freeze frustum** to resume normal culling. Disabling culling also releases the freeze.

Expand **Frustum culling → Lights** for per-view totals across the frame. A point or spot can light a visible surface even when the lamp is off screen. The renderer tests its influence sphere against the live camera while **Freeze frustum** holds only the geometry selection. Use `setDistance` to set the radius in world units. Zero means unlimited. Ambient and directional lights now ignore this setting.

#### GPU timings and post-processing benchmarks

In Materials, use **Bloom** to toggle the effect. Run `materials.exe --msaa4x` to include MSAA resolve. The default stays at 1× with bloom off. Materials, Stress and Sponza share the **GPU timings** panel on devices with graphics timestamps. The GPU frame number identifies an earlier frame whose results became available when the renderer reused its swapchain image.

| Timing | Measured interval |
|---|---|
| View total | First shadow or scene marker through the end of tone mapping, before ImGui and presentation |
| Forward | Original interval through the last scene resolve, including shadows when present |
| Shadow map | All shadow layers for the view |
| Scene | Geometry and skybox through optional MSAA resolve |
| Geometry | Main render pass including the skybox |
| MSAA resolve | From geometry completion through the last resolve |
| Bloom | From Forward completion to the start of tone mapping when bloom is active, including the glow copy, blur and blend |
| Tone mapping | Output submission through the last draw of the tone mapping pass |

**View total** is measured directly. GPU intervals can overlap and include gaps between submissions. Summing the rows would count some work twice. Multiple sequential views contribute one interval each. Frames with pixel readback are excluded. An inactive pass displays `off` and contributes zero to the CSV.

Run the post-processing profile from each sample's output directory. This example starts at the repository root after building Materials.

```bat
pushd build\samples\materials
materials.exe --benchmark-postprocess-quick
materials.exe --benchmark-postprocess-quick --msaa4x
popd
```

Hello, Sponza and Stress accept the same flags. All four profiles request 1280 × 720, disable ImGui and compare bloom off and on from identical camera positions. Materials tests the grid and rusted iron. Hello renders the helmet, Sponza visits the atrium, gallery and corner, and Stress uses 100 helmets sharing a material. Add `--vsync` to request FIFO. Check `present_mode` for the selected mode.

The quick profile measures each case for at least one second. Use `--benchmark-postprocess` for three runs in different orders with at least three seconds of warm-up and ten seconds of measurement per case. Run without validation layers for performance comparisons. Each CSV under `benchmarks/` includes the sample count, missing results, mean, median, p95 and p99 in milliseconds. Match rows by `view`, `msaa`, `bloom` and `run`. Only use completed runs with `gpu_samples` equal to `frames` and `gpu_missing` equal to zero. The post-processing profile fails when it cannot collect all timestamps.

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

#### Frustum culling benchmarks

Run either sample from its own directory. Each quick profile runs unattended and exits after writing a CSV to the sample's `benchmarks` directory.

```bat
pushd build\samples\stress
stress.exe --benchmark-culling-quick
popd
pushd build\samples\sponza
sponza.exe --benchmark-culling-quick
popd
```

For full measurements, replace `--benchmark-culling-quick` with `--benchmark-culling`. The timing, VSync options and presentation rules match the [Stress benchmark profiles](#stress-benchmarks). Use Release without validation layers for timings. Keep the window size unchanged or the benchmark will stop with an incomplete CSV.

| Sample | Fixed views | CSV rows | Full duration |
| --- | --- | ---: | ---: |
| Stress | 100, 400 and 1,024 helmets with the full grid, half the rows or about 10% of the rows in view | 18 | ~4 min |
| Sponza | Central atrium, side gallery and a corner facing away from the atrium | 6 | ~1 min 20 s |

Each pair uses the same camera with culling disabled (`0`) and enabled (`1`). The order alternates between pairs. Both samples disable bloom and ImGui. Stress uses Shared Material and moves the camera parallel to the grid, retaining 10, 40 or 96 helmets in the low-visibility views.

- Match rows by `view` and, for Stress, `helmets`. Check the actual `present_mode`. Compare the two rows of the **same view**, since turning the camera also changes how much of the screen is shaded.
- Compare `scene_draw_calls`, `triangles` and the candidate, kept and culled counts. The `triangles` column counts submitted scene triangles. The full grid measures overhead when no primitive can be rejected.
- `mean_queue_build_ms` averages CPU time spent extracting the scene, computing per-view visibility and building Vulkan batches across measured frames. Views of the same scene share one extraction per window frame. Use `mean_ms` and `p99_ms` for end-to-end frame intervals. These include presentation waits.
- Calculate the frame-time reduction as `100 * (mean_off - mean_on) / mean_off`. Positive values indicate faster rendering with culling.

### Test input without a GPU or Google Mock

After configuring the engine in step 4, run these commands from the repository root.

```bat
cmake -S . -B build -DBUILD_INPUT_TESTS=ON
cmake --build build --target lug-input-tests
ctest --test-dir build -R core.input --output-on-failure
```

### Troubleshooting

- **Ninja misses headers or the MSVC prefix check fails.** Run `chcp 65001` in an x64 Developer Command Prompt and repeat step 4 with `cmake --fresh -S .`, keeping the same options. Then run `cmake --build build --clean-first --parallel 6`. A clean build alone can reuse a bad prefix. Reconfigure any other affected build directories separately.
- **CMake rejects a 64-bit package.** Check that `cl` targets x64. In an x64 prompt, repeat step 4 with `cmake --fresh -S .` in place of `cmake -S .` to clear the cached compiler selection.
- **Missing `shaders/fullscreen-quad.vert.spv`.** Rebuild the sample and launch it from its own directory as shown in step 5.
- **Unknown target `stress`.** Check that your checkout contains `samples\stress\CMakeLists.txt` and repeat step 4 with `-DBUILD_SAMPLES=ON`.
- **Outdated engine DLLs.** Close the sample and repeat its build command in step 5 to refresh its runtime DLLs.

## Project history

Lugdunum began as a two-year graduation project. The team ended active maintenance in March 2018. The [original documentation](./doc/README.md) and [architecture notes](./doc/architecture.md) describe that version. For current dependencies and build instructions, see [Build on Windows x64](#build-on-windows-x64).

The System, Math and Graphics tests run on Windows x64 with `BUILD_TESTS=ON` and require Google Test and Google Mock in addition to the dependencies above. With CMake 4, pass `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` when configuring these tests. Linux builds remain unverified.

### Historical toolchains

| Compiler            | Operating System                     | Architecture | Version String |
|---------------------|--------------------------------------|--------------|----------------|
| Visual Studio 2017  | Windows 10 Build 16170               | x64          | MSVC 19.10.25017.0 |
| GCC 6.2.0           | Linux Ubuntu 16.04.1 with kernel 4.8 | x64          | gcc version 6.2.0 20160901 |
| GCC 6.2.0           | Linux Tegra-Ubuntu 4.4.15            | aarch64      | gcc version 6.2.0 20160901 |
