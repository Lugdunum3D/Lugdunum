# PBR color reference

[The CPU model](PbrColorReference.hpp) predicts one RGB channel of a fully covered pixel with bloom off. It starts at the output of lighting. It does not evaluate a BRDF or run a GPU shader.

The [emissive chart](Vulkan/EmissiveChart.cpp) feeds known linear colors through Forward. [Materials](../../samples/materials) exercises real lighting, textured geometry, bloom and background composition. Together they help locate a difference in storage, resolve or presentation.

| Source in the inspector | Before tone mapping | After tone mapping |
|---|---|---|
| CPU Legacy | Predicted UNORM8 storage, including clipping and rounding | Predicted SDR codes at 0 EV |
| Vulkan | Resolved scene read back from the GPU | Swapchain RGB codes after composition, before ImGui |
| Ideal HDR | Original linear RGB in double precision | CPU prediction with the same curve and no intermediate UNORM8 conversion |

The chart stores linear emission in RGBA16F per sample. With MSAA, Forward resolves the scene into a single-sample RGBA16F image. The bloom composite uses the same format. Sky and clear colors participate in the linear resolve. The final pass applies the historical tone curve and gamma once and overwrites the SDR destination. Intensities 1 and 4 now survive until tone mapping and produce codes 224 and 255. Both produced 224 in the [UNORM8 baseline](PbrColorBaseline.md).

## Lighting reference and acceptance criteria

[Lighting tests](PbrLightingReference.cpp) exercise a [double-precision reference](PbrLightingReference.hpp) before storage. Run `runGraphicsUnitTests --gtest_filter=PbrLighting.*` from the test binary directory with the runtime libraries on the search path. These tests run without Vulkan. They define targets for shader comparisons and cannot establish shader correctness on their own.

- Use unit directions, linear radiance and perceptual roughness `r`. Apply the material's roughness floor before calling the reference. GGX uses `alpha = r²` and `alpha² = r⁴`. The Smith factors use `k = (1 + r)² / 8` for direct light and `k = r² / 2` for the environment.
- Test direct lighting at fixed `N·V = N·L = 0.5` with two light azimuths. For a dielectric with albedo 0.5 and roughness 0.5, the two unoccluded responses to unit radiance are 0.076808 and 0.182592. The reference omits the shader's denominator epsilon.
- The split-sum lookup uses `(N·V, r)` and returns scale A and bias B. Reconstruct the specular response as `F0 * A + B`. Compare the CPU half-vector integral with nine independent light-space integrals to within 0.00001 absolute error per coefficient. This is a CPU quadrature tolerance. Account separately for the GPU sample sequence, texel centers, interpolation and half precision when comparing the actual LUT.

### Local light visibility

Point and spot lights use a world-space radius (`setDistance`). Zero means unlimited. Ambient and directional lights now ignore this setting, including when their node is far outside the view. Attenuation, the cutoff at the receiver and the spot cone still run in the fragment shader.

Run `ctest --test-dir build -R light-range -V` with GPU tests enabled. The 1× and 4× probes compare the resolved HDR bytes with frustum culling disabled and enabled at the same camera poses. The disabled path submits every light in the extracted scene. Extraction skips local lights with negative or NaN range before counting candidates and encodes positive infinity as unlimited. The probe checks the centre against the CPU BRDF, a near panel lit from behind the camera, a narrow strip at each screen edge, tangency, frozen geometry and two views of one scene. The overlay counts light instances per view, including global sources. Freezing the frustum only freezes primitive selection.

### Comparing the HDR baseline

Use 1280 × 720, fixed camera, no UI, no bloom, and the original tone curve at 0 EV. Capture once without MSAA and once with MSAA 4×. Keep the resolved linear scene, the diagnostic background and the final SDR image together. Repeat the same frame on the same device to establish reproducibility before changing any equations.

| Scene | Conditions | Control |
|---|---|---|
| Materials | Classic grid and textured iron, plus the same grid in Artist Workshop | Separate direct lighting, normal maps and environment lighting |
| Hello | Khronos helmet in Artist Workshop, front with and without a white directional light, plus the visor without direct light | Use direction (−1, −1, 1) and RGB intensity (2, 2, 2). The front pair must share the same background and coverage |
| Sponza | Initial atrium view with the sample's three shadow cascades | Inspect masked foliage, double-sided surfaces and stone |

Require finite non-negative HDR radiance, report any half-float maximum, and allow at most one SDR code of error per channel against the CPU tone curve. Require synchronization validation to be active and reject validation warnings or errors. Keep the emissive chart as a lighting-independent control. Compare lighting changes in linear space before judging their visible impact. The original lighting may contain errors, so its highlights are observations rather than expected physical values.

## Run the validation campaign

See the [Radeon 740M baseline](PbrColorBaseline.md) for measured values and examples of how to compare a new renderer against the historical pipeline.

Use [run-validation.mjs](MaterialsInspector/run-validation.mjs) from the repository root. The scripts use built-in Node.js modules only (tested with Node 24). Building or running the engine does not require Node. Opening the generated HTML needs only a browser with `DecompressionStream`.

| Mode | Input | What runs |
|---|---|---|
| `--cpu-only` (default) | Configured Ninja build | Graphics unit tests, C++ exposure reference, JavaScript comparison and synthetic resolve checks |
| `--full` | Configured Ninja build and desktop Vulkan session | CPU checks, System and Math tests, eleven Vulkan checks, fresh exports and offline verification |
| `--offline` | Directory containing a previous export set | Rebuild and verify the report directly from the saved bytes, with no compiler, window or GPU |

### Prepare a Windows x64 build

Follow the [Windows build guide](../../README.md#build-on-windows-x64) through step 4. Keep the same x64 developer command prompt, Release configuration and console encoding. The compiled checks also require Google Test and Google Mock headers and matching x64 libraries. If CMake cannot find them, supply `GTEST_ROOT` and `GMOCK_ROOT` or set the `GTEST_INCLUDE_DIR`, `GTEST_LIBRARY`, `GTEST_MAIN_LIBRARY` and corresponding `GMOCK_...` cache entries. The scripts do not install dependencies.

```bat
cmake -S . -B build -DBUILD_TESTS=ON -DBUILD_SAMPLES=ON -DBUILD_GPU_TESTS=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5
node test\Graphics\MaterialsInspector\run-validation.mjs build --cpu-only
```

For CPU work alone, `BUILD_GPU_TESTS` can stay off. Disabling `BUILD_SAMPLES` also omits the Materials-specific unit tests. The runner builds the required targets incrementally. The standalone `lug-pbr-reference` executable is excluded from the default build.

When using a developer PowerShell prompt, quote the complete `"-DCMAKE_POLICY_VERSION_MINIMUM=3.5"` argument. Run `chcp.com 65001` before configuring and building, including when reopening a terminal. The runner inherits the console for compilation so Ninja sees the same MSVC include prefix. If an older build used a different encoding, start with a fresh build directory.

### Capture a new set or replay an existing one

For `--full`, make `VK_LAYER_KHRONOS_validation` discoverable. If it was unpacked manually, set `VK_LAYER_PATH` to the directory containing `VkLayer_khronos_validation.json` in this prompt. The runner enables synchronization validation for its child processes and checks the activation message in each GPU log. Test windows close automatically.

```bat
node test\Graphics\MaterialsInspector\run-validation.mjs build --full
```

Each invocation prints a fresh output directory. Compiled runs default to `<build>\pbr-validation`, offline runs to `build\pbr-validation` under the current directory. Use `--output "D:\Lug reports"` to choose a different parent. A full run contains `materials\`, `charts\`, `resolution\`, `exposure.csv`, per-step logs, `validation.json` and `Materials.html`. Keep generated artifacts outside version control.

To replay the same pixels, replace `full-XXXXXX` with the directory printed by the full run. Keep `materials` and `charts` in the same parent directory. If a sibling `resolution` folder is present, replay also verifies all eight presentation captures. Manual exports may use `captures\` in place of `materials\`. Providing both names is ambiguous. For the 18 Materials views alone, use the [standalone generator](#offline-materials-inspector).

```bat
node test\Graphics\MaterialsInspector\run-validation.mjs build\pbr-validation\full-XXXXXX --offline
```

Open `Materials.html` from a successful run. Start with the [three synchronized charts](#optional-vulkan-chart-exports), inspect [losses and histograms](#quantitative-chart-analysis) or append `#msaa` for the [resolve comparison](#msaa-boundaries-and-resolve). Offline replay verifies the saved data. It cannot confirm the validation settings used during the original capture.

### Optional browser checks

Use [verify-browser.mjs](MaterialsInspector/verify-browser.mjs) with Node 24 and Microsoft Edge on Windows. Set `LUG_BROWSER` to the full path of a Chromium executable to override the default. Run only on your own trusted reports. The test starts a temporary headless profile, connects over loopback and closes that instance on completion. It needs no package install, local web server or existing browser session.

Replace the run directory below with the one printed by `--full`. Create the Materials-only variant from the same set of exports.

```bat
set "RUN=build\pbr-validation\full-XXXXXX"
node test\Graphics\MaterialsInspector\build.mjs "%RUN%\materials" "%RUN%\Materials-only.html"
node test\Graphics\MaterialsInspector\verify-browser.mjs "%RUN%\Materials.html" "%RUN%\Materials-only.html"
```

This independent step opens both reports. It checks chart histograms, A/B controls, exposure, measured MSAA crops under simulated coverage, five viewport widths from 320 to 1920, all 18 Materials selections, the probe and loupe, and the CPU fallback without chart data. The offline numeric verifiers cover the underlying bytes. Run both kinds of checks when changing the inspector.

### Interpret a run

`validation.json` records the selected mode, input, output and step results. A full run executes the readback and disabled-capture checks through CTest. It runs seven Vulkan tests directly with `--export`. The full HTML embeds all 30 captures. The resolution tab reuses the existing two native 1× grid views.

| Exit code | Meaning | What to inspect |
|---|---|---|
| 0 | All required checks passed for the selected mode | Unit test counts, GPU synchronization flags and verification logs |
| 1 | Configuration, process or verification failure | First failing log or the error in `validation.json`. For an unconfirmed layer check `VK_LAYER_PATH` and the activation banner |
| 77 | Required GPU check skipped, campaign incomplete | Surface transfer-source support and the skipped check's log |

- **CPU** — Compare 42,713 reference rows across 121 exposures. Require identical final byte codes and scaled intermediate error at most 1e−12.
- **GPU** — Require confirmed synchronization validation in all nine GPU runs. Validation errors, `VUID-` and `SYNC-HAZARD` fail the campaign. Warnings remain in the logs for review.
- **Replay** — Verify 18 Materials captures and four charts from the same GPU and driver using the fixed 0 EV curve. A difference greater than one code in any RGB channel fails even if it agrees with the exported error count. Check `verify.log` and `verify-charts.log` for pixel counts and errors. `verify-resolution.log` reports the [eight presentation cases](#resolution-aware-exports) separately.
- **MSAA** — Check the resolve against neighboring stored colors before applying the tone curve. Allow either adjacent binary16 value when a mean requires rounding. The legacy UNORM8 replay accepts either code at a half step. Unknown sample positions disable the 50/50 prediction.

The following sections describe the individual checks and manual commands for isolating failures.

## Run the CPU checks separately

With `BUILD_TESTS=ON` and `BUILD_SAMPLES=ON`, run the following from a configured build directory with the engine DLLs on the search path.

```bat
test\runGraphicsUnitTests.exe --gtest_filter=Pbr*:MaterialsReference.*
```

The color and chart tests also build with samples disabled. The tests for the Materials scene and its background require samples.

## Offscreen GPU readback

The [Vulkan test](Vulkan/ImageReadback.cpp) runs independently of `BUILD_TESTS` and `BUILD_SAMPLES`. It needs a Vulkan device. From the repository root with a configured Ninja `build` directory and the engine dependencies on the search path, run the following in an x64 developer command prompt. The two environment variables enable validation when the Khronos layer is installed and discoverable.

```bat
cmake -S . -B build -DBUILD_GPU_TESTS=ON
cmake --build build --target lug-image-readback-tests
set VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
set VK_LAYER_VALIDATE_SYNC=1
ctest --test-dir build -V -R graphics.image-readback
```

The test checks native bytes, RGBA channel order, image layout restoration and reuse across sizes. A separate render pass clears a 1280 × 720 FP16 attachment to (8, 4, 0.125, 1). Every texel must match exactly. This checks the capture path before testing lighting or tone mapping.

## Emissive chart in Forward

With the same validation environment, a desktop session and both `BUILD_GPU_TESTS` and `BUILD_SAMPLES` enabled, run the [emissive chart](Vulkan/EmissiveChart.cpp) from the repository root.

```bat
cmake --build build --target lug-emissive-chart-tests
ctest --test-dir build -V -R graphics.capture.emissive-chart
```

The test draws the [reference chart](PbrColorReference.hpp) through the regular PBR shader at 1280 × 720. An orthographic camera sees 16 instances of one quad. The scene has no lights, so its only source of radiance is material emission. The exported frames contain no textures, environment, shadows, bloom or UI. CTest runs `graphics.capture.emissive-chart` with single sampling and `graphics.capture.emissive-chart-msaa` with `--msaa` for MSAA 4×.

For each 16 × 16 center region, the test reads three planes of the same frame at 0 EV. The destination must be black with zero alpha under the geometry. Its clear alpha of one would reveal a missing patch even for black emission. Scene RGB must equal the emission when exactly representable in binary16. Otherwise either adjacent binary16 value is valid. The final output must be within one code per channel of both the curve applied to the measured scene and the ideal HDR prediction from the source. The log lists the first frame's center values and the maximum errors over 4,096 pixels per capture.

Each mode checks ten successive capture requests at 1280 × 720. Frame numbers must advance and match their requests. The three full images (scene, background and output) must match the first capture byte for byte, including alpha. Additional frames may be drawn while waiting for a readback fence. A separate bloom capture checks that the 8.0 patch exceeds 16 after adding both blur levels. Disabling bloom must restore all three planes exactly.

On Windows the test also keeps a 1280 × 720 result unread across a resize to 960 × 540, verifies its original dimensions and data, then checks fresh captures at 960 × 540, 800 × 600, 962 × 540 and 1280 × 720. The last capture must match the first one exactly.

At 962 × 540 the green and blue patches meet halfway through pixel column 240. The test probes 16 rows there and in both neighboring columns. With single sampling the center pixel must be pure green or pure blue. With [standard 4× sample positions](https://docs.vulkan.org/spec/latest/chapters/primsrast.html#primsrast-multisampling), two samples lie on each side. The expected linear result is (0, 0.5, 0.5). At column 721, the gray 8 and red patches must resolve to (4.5, 4, 4). For nonstandard sample positions the test checks color conservation without assuming a 50/50 mix.

The ideal HDR column remains a double-precision CPU prediction. The measured Vulkan column includes FP16 storage and resolve rounding. A surface without transfer-source support skips this test.

## Captures in Materials

With `BUILD_SAMPLES=ON` and `BUILD_GPU_TESTS=ON`, the [Materials integration tests](Vulkan/MaterialsCapture.cpp) run the sample scene in short-lived windows. Use the same validation environment as above and a desktop session.

```bat
cmake -S . -B build -DBUILD_SAMPLES=ON -DBUILD_GPU_TESTS=ON
cmake --build build --target lug-materials-capture-tests
ctest --test-dir build -V -R "graphics.capture.(disabled|grid|textured)"
```

Set `Window::InitInfo::allowReadback` before creating the window. The default is off. On the render thread, obtain [ToneMappingCapture](../../include/lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp) from the Vulkan view's render technique. Check for a non-null pointer and `isSupported()`. Direct capture needs a readable swapchain, supported color formats and a full-size view.

Call `request()` once before rendering the desired frame. Poll `tryTake(frame)` on subsequent frames. A second request is rejected until the result is consumed or the capture fails. Check `getState()` for `Failed` before retrying. Read the frame number, bloom flag and image dimensions from the result, since the camera or window may already have changed.

- `before` holds the resolved scene with bloom off, or the bloom composite with bloom on. Both are sampled by [hdr.frag](../../resources/shaders/hdr.frag).
- `after` holds the stored swapchain values after tone mapping and before ImGui. The optional background plane is diagnostic only.
- The CPU check evaluates the measured input at 0 EV over a 16 × 16 patch at each sphere center, allowing one UNORM8 code per channel. A separate full-image check compares the output to a frame with no capture request.

The tests cover the grid and textured sphere with bloom on and off, single sampling and MSAA 4×, camera motion, ImGui exclusion and shutdown with a pending capture. Windows also exercises resizing with an unread result.

## Full-frame composition and export

Use `request(ToneMappingCapture::Mode::WithBackground)` to also read `frame.background`. It contains the resolved background at render resolution. This image can be separate from the presentation target. Its RGB values track the sky or clear color in UNORM, with black under opaque geometry. All three copies belong to the same frame and share a fence. Plain `request()` leaves this plane empty.

The [full-frame check](Vulkan/MaterialsCaptureReport.hpp) applies the CPU curve to each RGB channel of `before` at 0 EV, then clamps and rounds to UNORM8. New manifests set backgroundInScene to true. Without that flag the inspector reproduces the legacy additive blend. With bloom enabled, the measured input already includes bloom. The test checks composition independently of lighting, bloom generation and ImGui.

At native resolution the test fails if any pixel differs by more than one code in any RGB channel. It also counts how many pixels would fail if the background were added again. A destination between black and the clear color identifies partially covered pixels in this scene. The reference uses the resolved HDR value even at these edges.

CTest keeps the results in memory. To save the data for offline inspection, use the same DLL paths and validation environment, then run these commands from the repository root. Use a fresh output directory for each run because the names are deterministic.

```bat
cd build\samples\materials
mkdir captures
lug-materials-capture-tests.exe --export captures
lug-materials-capture-tests.exe --msaa --export captures
lug-materials-capture-tests.exe --textured --export captures
lug-materials-capture-tests.exe --textured --msaa --export captures
```

The four runs produce 18 JSON manifests covering eight home views and five orbit positions per sample count. The first orbit position repeats the initial angle. Each manifest names five tightly packed files with a top-left origin.

- `before.raw`, `background.raw` and `after.raw` retain the native bytes, including alpha. Read each numeric `vkFormat` separately. Format 44 is BGRA8 UNORM, 37 is RGBA8 UNORM and 97 is RGBA16 float.
- `reference.rgb8` is the CPU prediction in RGB channel order. `error.r8` stores the largest absolute channel difference per pixel without amplification.
- `stats.exact` counts pixels with identical RGB. `overOne` and `partialOverOne` count pixels above tolerance in the entire frame and on silhouettes respectively. `sumAbsoluteError` sums absolute errors over all three channels.

## Resolution-aware exports

Version 2 records `renderExtent` for the linear input and `displayExtent` for the entire output. The top-level `width` and `height` mirror the latter. `displayArea` is a rectangle in output pixels from the top left. Compare `renderExtent` to the size of this rectangle to determine `upscaling` (`native` or `bilinear`). A native inset can occupy only a fraction of the output. Each plane has its own width, height and tightly packed byte count.

| Planes | Dimensions |
|---|---|
| `before`, `background` | Render extent |
| `after` | Full display extent, before ImGui |
| `reference`, `error` | Display area, starting at local (0, 0) |

The [reader](MaterialsInspector/pixels.mjs) treats version 1 as native full-frame. It preserves the original composition rule, including additive backgrounds for old captures without `backgroundInScene`. Charts use the same layout metadata and retain their three original planes and CRC32 checks.

To export only the presentation cases, use a fresh directory in the Materials build folder. Run the last command from the repository root.

```bat
cd build\samples\materials
mkdir resolution
lug-materials-capture-tests.exe --hdr-presentation --export resolution
cd ..\..\..
node test\Graphics\MaterialsInspector\verify-resolution.mjs build\samples\materials\resolution
```

The test renders at 960 × 540, 853 × 480 and 640 × 360 with and without bloom for a 1280 × 720 output. Two more cases map 640 × 360 and 320 × 180 to a 640 × 360 inset at (320, 180). The offline verifier recomputes clamped bilinear samples at pixel centers in linear HDR, then applies the tone curve. It compares against the GPU within the view only.

`stats.overOne` counts pixels exceeding one code relative to the ideal filter. For each such channel, `subTexelPrecisionBits` determines the neighboring representable weights on both axes. The four combinations bound the filtered value. `stats.outsideChannels` counts channels outside this range after tone mapping and a one-code rounding allowance. Any such channel fails verification. The native Materials edge and double-add diagnostics apply only to the original full-frame cases.

### Compare render resolutions

The validation campaign builds this report automatically. For manual exports from the same run, include the presentation directory.

```bat
node test\Graphics\MaterialsInspector\build.mjs build\samples\materials\captures build\Materials.html --charts build\samples\materials\charts --resolution build\samples\materials\resolution
```

**Résolution** opens on the 1× grid at 1280 × 720 versus 853 × 480. Select A and B independently, toggle bloom, drag the split, zoom with the wheel and pan by dragging the enlarged image. Use **Écart maximal** to inspect a peak or Shift-drag to measure a region. **Vue décalée** compares the two inset captures without bloom. **Voir le cadre** includes B's outer frame for context. Measurements and probe coordinates remain local to the inset.

- **Qualité** compares GPU outputs at 0 EV. The error view displays absolute RGB differences multiplied by the selected gain. The gain does not change the measurements.
- **Calcul** compares GPU B to its own CPU reference at 0 EV. The probe shows B's four clamped HDR texels, ideal bilinear weights and linear result before tone mapping.
- **Entrée HDR** previews the raw linear input of B, clipped to [0, 1] and enlarged with nearest sampling. Its numerical values remain available in the probe. The scores still describe the two SDR outputs.

MAE and RMSE use all RGB8 channel samples. PSNR uses a peak of 255. P95 and P99 use nearest ranks on the maximum absolute channel difference per pixel. SSIM uses Rec. 709 luma on SDR codes, population moments and disjoint 8 × 8 blocks clipped to the selection, weighted by pixel count. Constants are (0.01 × 255)² and (0.03 × 255)². The common clear color can dominate whole-view statistics. Inspect a silhouette or highlight separately.

Use the X and Y fields for an exact pixel or step through neighboring pixels with the arrow keys on the image. Wheel zoom preserves a pinned probe, including when zooming outside the inset. Only the selected pair is decoded in this mode. Replay checks every embedded presentation plane against its export. Older reports without a resolution directory keep the native inspector. Early v2 exports with a different grid clear color still undergo numerical verification. The generator warns and omits the resolution tab when the upper-left background samples disagree.

## Offline Materials inspector

After the four exports above, return to the repository root. Use the same Node.js environment as the [validation campaign](#run-the-validation-campaign).

```bat
node test\Graphics\MaterialsInspector\build.mjs build\samples\materials\captures build\Materials.html
node test\Graphics\MaterialsInspector\verify.mjs build\samples\materials\captures build\Materials.html
```

Open `build/Materials.html` in a browser supporting gzip decompression through `DecompressionStream`. The offline page embeds the 18 captures losslessly. It decodes one selected frame at a time. Regenerate the report when the exports change. The generator requires the complete set of eight fixed and ten orbital views. The verifier checks native bytes, channel order, the CPU and GPU previews, the error map and the statistics against the original files.

- Choose a scene, sample count and bloom setting. Playback steps through five recorded camera angles in each direction on the textured sphere with bloom off. Enabling bloom returns to the fixed view.
- Select either side independently. Drag the divider, use the wheel to zoom and drag the image to pan. A and B isolate each side, C centers the split, D toggles the error classes and R restores the framing.
- Click to pin a pixel, use the arrow keys to step and press Escape to resume tracking. The 11 × 11 loupe always samples the stored GPU result. The three jump buttons target a partial MSAA pixel, a maximum error and an input at code 255 when available.
- Error views always compare the final GPU result to the CPU reference. Gain only affects the absolute error preview. The mean absolute error uses all three channels in UNORM8 units. The saturation overlay marks any input RGB channel at code 255. It cannot measure intensity above that limit.

### Optional Vulkan chart exports

On Windows, the resize test can export two verified frames per mode. From the repository root use the same validation environment and library paths as above. Use a fresh directory for the chart files. Normal CTest runs do not write any captures.

```bat
cd build\samples\materials
mkdir charts
lug-emissive-chart-tests.exe --export charts
lug-emissive-chart-tests.exe --msaa --export charts
cd ..\..\..
node test\Graphics\MaterialsInspector\build.mjs build\samples\materials\captures build\Materials.html --charts build\samples\materials\charts
node test\Graphics\MaterialsInspector\verify-charts.mjs build\samples\materials\charts build\Materials.html
node test\Graphics\MaterialsInspector\verify.mjs build\samples\materials\captures build\Materials.html
```

Each `chart-{1x,4x}-{1280x720,962x540}.json` records the frame number, source RGB values in row-major order, sample count, standard sample location flag, GPU and driver IDs, fixed 0 EV curve, extent and native plane descriptions. The three tightly packed files contain the scene, background and final color in that order. All retain alpha and start at the top left. The scene uses RGBA16F (Vulkan format 97, eight bytes per pixel). Background and final color use UNORM8 RGBA or BGRA (formats 37 and 44, four bytes per pixel). Older version 1 exports with an UNORM8 scene remain readable.

The optional `--charts` argument requires all four captures from the same device and driver as the Materials exports. The importer checks lengths and CRC32, verifies the scene colors against the chart including fractional boundaries, checks coverage and recomputes the tone curve at every pixel with a one-code tolerance. The HTML embeds a separate `chart-manifest` and four gzip streams for lazy decoding. The original 18 Materials entries retain their indices. Run both verifiers to check all 102 planes.

With `--charts`, the report opens on **Mire HDR → Vue d’ensemble**. Compare CPU Legacy (UNORM8), measured Vulkan and ideal CPU HDR at 0 EV. Each GPU swatch reads the center of a 1280 × 720 patch, either single-sampled or MSAA 4×. The 962 × 540 captures are verified separately and excluded from the center comparison. **Avant** reports linear storage and previews all three sources with the same scale, (value / 8)^(1 / 2.2). **Après** displays SDR codes directly. The ideal column models double precision, not a measured FP16 attachment.

Hover to preview a patch. Click to pin or release it, use the arrows to move, press 1, 2, 4 or 8 for those linear intensities and Escape to resume tracking. **Comparaison A/B** offers all three pairs. Drag across a patch or move the slider to adjust every split together. **Simulation CPU** retains the adjustable exposure, per-channel calculations and histograms. Without chart exports the report opens on Materials and only the CPU lab is available in Mire HDR.

### Quantitative chart analysis

**Analyse** opens with the overview. Collapse it for larger swatches. It uses the same 16 center samples at fixed 0 EV, with one vote per patch. Select red, green, blue or the maximum of the three components at each stage. The input is defined by the chart. Vulkan supplies only the stored and final RGB values. Dashes in the other rows indicate unobserved shader operations.

All three histograms use the same vertical scale and 64 bins. Before tone mapping each bin is 0.125 linear units wide, with 8 in the last bin. After tone mapping each bin holds four consecutive codes. The readout and loss counters use individual values. For example, 254 and 255 share the last bin, but only 255 counts as display white. Hover a bar or diagnostic to highlight its patches across all three charts. Click repeatedly to cycle through them.

The response plot samples both CPU models from 0 to 8 in steps of 1/256. Only the eleven gray patches contribute measured points. The vertical marker follows the input of the selected patch and channel. The curves always describe the final SDR response, even while inspecting storage.

The four counts apply to the selected channel and can overlap. Quantization counts changes caused by rounding inputs in [0, 1] to UNORM8. Clipping counts inputs above 1. Display white counts ideal HDR outputs that reach code 255 after conversion to SDR. The GPU counter includes any difference from Legacy in stored linear intensity or final SDR code. This diagnostic is independent of the one-code tolerance in the export verifier.

### MSAA boundaries and resolve

Open **Mire HDR → Frontières MSAA** or append `#msaa` to the report URL. The tab lazily decodes the 962 × 540 single-sample and 4× exports. Two vertical boundaries cross pixel centers at x = 240 and 721. Each contains four 135-pixel segments. The central control at x = 481 lies between columns 480 and 481. Coordinates start at the top left. The magnifiers preview FP16 inputs on a 0–8 scale and report native values at the cursor. SDR output uses byte codes. Click to pin, use arrow keys to move and Escape to release. The profile follows the selected row. Its legend toggles series.

The sample diagram is theoretical. It uses [Vulkan's standard 4× locations](https://docs.vulkan.org/spec/latest/chapters/primsrast.html#primsrast-multisampling) when advertised. The exports contain resolved pixels only. With unknown positions the partial coverage and its predictions stay blank. A manual left coverage of 0, 25, 50, 75 or 100 percent changes the diagram and CPU table only. The measured crops and profile retain the captured geometry.

The Legacy reference quantizes each side to UNORM8, averages its four stored samples with equal weights and rounds the result to an integer code before tone mapping at 0 EV. Half codes round up in the CPU model. [Vulkan leaves the resolve of normalized formats implementation-dependent](https://docs.vulkan.org/spec/latest/chapters/copies.html#copies-resolve). The verifier checks both neighboring codes, permits either direction at half steps and separately evaluates tone mapping from the actual resolved bytes. HDR averages the original linear values in double precision. The alternate order averages the individually tone-mapped Legacy SDR codes. It is a CPU experiment.

The inspector compares GPU results with the ideal HDR model for FP16 captures and with Legacy for UNORM8 captures. The following diagnostics describe the legacy model. Clipping is the linear intensity lost before mixing, rounding is the stored CPU code minus the unrounded mean, and order is Legacy SDR minus the alternate mix. On the green/blue seam, 127.5 rounds to 128 and produces 191 in the Legacy model. Averaging the two SDR endpoints gives 112 instead.

## Histograms, regions and bloom analysis

Open **Histogrammes** in the offline inspector. The input histogram uses the stored scene without bloom or the composite with bloom. The output samples the final GPU image before ImGui. Error is the largest absolute RGB difference against the CPU result at each pixel. Pick a channel or max RGB, drag over a graph or enter inclusive bounds. Yellow marks matching pixels on both views. The probe and loupe always show the original values. Heights use the selected pixel count as the upper bound with linear or log(1 + count) scaling.

Use Shift + drag to select a rectangle, including both endpoints. Its coordinates stay fixed in the native image as the camera moves or the view is magnified. Combine the object, edge and background checkboxes to change the population. These masks are specific to the Materials destination. Covered pixels have RGB (0, 0, 0), uncovered pixels (3, 4, 6) and partially covered pixels an intermediate value. A histogram brush highlights a subset without changing the statistical population. The small bloom and orbit charts always refer to the whole image.

Histograms use 256 bins for UNORM8. Linear Y uses the nearest code to 0.2126 R + 0.7152 G + 0.0722 B on input only. Percentiles use the nearest-rank rule, including the lower median. MAE and RMSE use all RGB channel differences in output codes. Input saturation counts any channel at 255 separately from all three at 255. For nonnegative FP16 input, bins 0 and 1 indicate zero and the range below −16 EV. The remaining 254 bins cover −16 to +16 EV relative to 1. FP16 summaries use bin indices.

The following saturation study requires archived UNORM8 Materials exports. It counts clipped byte codes and cannot analyze FP16 inputs. Provide an existing destination directory.

```bat
node test\Graphics\MaterialsInspector\analyze.mjs build\samples\materials\captures build
```

- `captures.csv` reports each capture over the full image, foreground including edges, fully covered object, edges alone and background. Empty subsets have no percentiles or error means.
- `bloom.csv` compares the four matched fixed pairs. It counts pixels entering, leaving or staying at the input limit and measures absolute RGB changes in the final GPU output. A pixel can brighten on one channel and darken on another. Peak coordinates identify the first largest change. The ten orbital captures have no bloom counterpart.

## CPU exposure preview and HDR chart

The **Exposition CPU** control spans −6 to +6 EV in 0.1 EV increments. Adjusting it selects the simulated output alongside the measured GPU capture when neither side already shows the simulation. The input, resolved background, original CPU reference, GPU output and error map stay at their captured exposure of 0 EV. The additional histogram follows the simulated output over the current spatial selection. Under **Étapes du calcul CPU**, the probe shows the intermediate channels for the pinned or hovered pixel.

The preview multiplies the stored sample by the historical gain and 2 raised to the compensation in stops. It uses the curve, white point and gamma from the capture, then quantizes once. Only legacy captures add the recorded destination after gamma. This leaves bloom and lighting fixed. A captured value of 255 cannot reveal the intensity that existed before storage. The simulation cannot recover clipped detail.

**Mire HDR** compares two CPU models of the same 16 known inputs. The shared separator controls the fraction of each patch shown with UNORM8 storage. The other side uses double precision for the ideal HDR input, without FP16 rounding. The two models use the same exposure and a black destination. The chart histograms count the maximum SDR channel of each patch once. This mode requires no extra GPU captures.

To check JavaScript against the existing C++ model, run the following from the repository root in an x64 developer command prompt with an existing build directory. This optional check uses the standalone MSVC compiler and Node.js, without altering the runtime build.

```bat
cl /nologo /std:c++14 /EHsc /O2 /fp:precise test\Graphics\MaterialsInspector\reference.cpp /Fobuild\reference.obj /Febuild\reference.exe
build\reference.exe build\exposure.csv
node test\Graphics\MaterialsInspector\verify-exposure.mjs build\exposure.csv
```

The check covers all 121 exposure settings, 256 UNORM codes, both chart models on every RGB channel and the maximum finite FP16 value. It compares intermediate results with a scaled tolerance of 1e−12 and requires identical final byte codes. The offline report verifier above checks all 18 captures at 0 EV against the exported CPU bytes and tests monotonicity, histogram consistency and retention of the five original planes at −2, 0 and +2 EV.

## Reading the chart

The [4 × 4 chart](PbrColorReference.hpp) is ordered left to right, starting at the top. Inputs are linear RGB. Read the center of each patch. The first 11 patches span black through 8, followed by red, green, blue and two mixed HDR colors. Keep the overlay, MSAA, sky and bloom off for a single-pixel comparison.

- **Legacy** quantizes the scene to UNORM8, then reads it back normalized. Input 0.001 disappears and all inputs above 1 collapse to 1.
- **HDR** keeps the input in double precision. This is the ideal reference before any half-float rounding.
- Both paths multiply by 4.5 and by 2 raised to the compensation in stops. Zero stops matches [hdr.frag](../../resources/shaders/hdr.frag). They apply the Uncharted 2 curve normalized at 11.2, the historical 1/2.2 power and final UNORM8 conversion. The separate [sRGB transfer functions](https://www.w3.org/TR/css-color-4/#color-conversion-code) are for checking color conversion independently.

| Input | Legacy at 0 EV | HDR at 0 EV | Legacy at −2 EV | HDR at −2 EV |
|---:|---:|---:|---:|---:|
| 0.001 | 0 | 14 | 0 | 8 |
| 0.18 | 138 | 138 | 79 | 79 |
| 1 | 224 | 224 | 155 | 155 |
| 2 | 224 | 249 | 155 | 191 |
| 4 | 224 | 255 | 155 | 224 |
| 8 | 224 | 255 | 155 | 249 |

Compare the stored values first. Values 4 and 8 can both reach display white while still being recoverable by lowering exposure. The −2 EV column is a CPU experiment. The current shader has fixed exposure. Allow a one-code rounding difference when comparing SDR readback to this model.

## Materials baselines

The two existing SDR images were committed in `f7596eb` and are unchanged in the reference tree `d259e97`. The hashes identify the PNG files. Compare rendered pixels separately from file encoding.

| Scene | Startup | Camera position | PNG SHA-256 |
|---|---|---|---|
| [Grid](../../doc/materials-grid.png) | Default | (0, 0, 25) | `26c76551840716001e4c2abd7ddc4ba27a7740f3857bacc270b34bd89af43ec0` |
| [Rusted iron](../../doc/materials-textured.png) | `--textured` | (0, 0, 3.4) | `4a3e1f78f1e6e67924cb597a40864d718c25d7e37995bc0a4c7b36abb5c7edc3` |

Use the [sample settings](../../samples/materials/include/SceneSettings.hpp) at 1280 × 720. Start a fresh instance, hide the UI with F3 and keep auto orbit off. Both views look at the origin with Y up, a 45° vertical field of view, near 0.1 and far 100. Four white point lights at (±10, ±10, 10) each contribute 300 per channel before inverse-square attenuation. There is no IBL, bloom or MSAA. The grid has seven rows and columns at 2.5-unit spacing. The close-up uses all three texture maps.

For a repeatable orbit, evaluate the initial orbit at absolute times 0, 0.5, 1, 1.5 and 2 seconds. This gives azimuths 0°, 10°, 20°, 30° and 40° at zero elevation. The CPU tests check these poses without using a live frame clock.

The historical sky and scene clears both contribute to uncovered pixels. The top-left RGB in both PNGs is (46, 53, 65). Keep this observation in the legacy tests when the composition changes.
