# Materials lighting references

Running `materials` without arguments keeps the original 7 × 7 grid and four point lights. Use `--textured` for the original rusted iron view. The post-processing benchmarks keep both classic scenes.

## Optional environments

From the repository root, use the configured sample build directory in place of `build`. Only the first command downloads files. See the [asset sources and credits](../hello/README.md#asset-credits), including the non-commercial terms for Bernhard Vogl's [In the Garage](https://dativ.at/lightprobes/).

```bat
cmake -P samples/common/LightingAssets.cmake
cmake -S . -B build
cmake --build build --target materials
cd build\samples\materials
materials.exe --lighting=garage-pex --subject=grid --msaa4x
```

Use the **Lighting** and **Subject** menus in the overlay, or choose the initial view at startup. **Home** restores the camera and **F3** hides the overlay. The six subjects include the grid, four calibration spheres and rusted iron. The iron map checkboxes survive a change of subject.

| Option | Values |
| --- | --- |
| `--lighting=` | `classic`, `workshop`, `garage`, `garage-pex` |
| `--subject=` | `grid`, `chrome`, `satin`, `grey`, `blue`, `iron` |
| `--msaa4x` | Enable four samples per pixel. The default is one. |

### Isolate the lighting contributions

Select **Garage PEX** and **PEX blue plastic**. Disable **Directional light** to reproduce **Garage**. Turn off **Diffuse IBL** to isolate reflections, or keep only **Diffuse IBL** to see the diffuse response. With all three switches off, the unlit sphere is black. **Reset lighting** restores the selected preset without changing the camera, material or bloom. Classic uses only the four point lights.

Changing presets preserves the view relative to the subject, including free movement and automatic orbit. The first use of each HDR panorama pauses rendering while the GPU builds its maps. Both Garage presets share the same cache entry. Missing HDR files disable the corresponding choices and an unavailable startup preset falls back to Classic with a warning. Capture tests reject a fallback.

All views keep the same neutral background. The HDR environment supplies diffuse irradiance and prefiltered reflections. The grid and all single spheres share the generated maps, including all eight iron texture combinations. Garage PEX adds the white directional light of the [PEX example](https://github.com/pex-gl/pex-renderer/blob/d793e826b47b177c600b8af1e4834ee53086e05a/examples/materials.js#L242-L261). The light, subjects and camera rotate together to account for the two engines' panorama conventions.

Both chrome spheres use white base color and metallic 1. The shader clamps the polished sphere's requested roughness of 0 to 0.05. The satin sphere uses 0.30. The dielectric references use linear grey 0.18 at roughness 1 and [PEX blue](https://github.com/pex-gl/pex-renderer/blob/d793e826b47b177c600b8af1e4834ee53086e05a/examples/materials.js#L51-L56) at roughness 0.5.

## Capture all 24 references

With `BUILD_GPU_TESTS=ON` and `BUILD_SAMPLES=ON`, build `lug-materials-capture-tests`. Run the following in PowerShell from the Materials runtime directory with a fresh output folder.

```powershell
New-Item -ItemType Directory -Path lighting-captures
foreach ($rig in 'classic', 'workshop', 'garage', 'garage-pex') {
    .\lug-materials-capture-tests.exe "--lighting=$rig" --export lighting-captures
    if ($LASTEXITCODE) { throw "Capture failed for $rig" }
}
```

Each invocation exports six fixed views at 1280 × 720 without bloom or UI. Each manifest records the native input, background and final pixels, the CPU tone-mapping reference, and the error map. Add `--msaa` to the test command for 4×. Keep these exports separate from the historical 18-view Materials inspector dataset.

With both panoramas installed, run `ctest --test-dir build -R lighting-switch -V` from the repository root for the 1× and 4× switching tests. They check the first frames after switching, all eight lighting combinations, camera motion, a missing panorama and 100 consecutive cached switches. Times measure the CPU call to change lighting, including synchronous map generation on first use. To export the same 24 views from a single process, run `lug-materials-capture-tests --switch-lighting --export <empty-directory>` from the runtime directory.
