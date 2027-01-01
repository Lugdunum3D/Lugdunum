# Hello lighting references

Running `hello` without arguments keeps the original helmet, camera, Monument Valley lighting, bloom and overlay. Post-processing benchmarks also keep the original scene.

## Prepare the optional assets

Run these commands from the repository root in your configured build environment. Use your existing CMake build directory in place of `build` if needed.

```bat
cmake -P samples/common/LightingAssets.cmake
cmake -S . -B build
cmake --build build --target hello
cd build\samples\hello
hello.exe --reference=pex --view=three-quarter
```

Only the first command accesses the network. It verifies the files against pinned SHA-256 digests and keeps them under the ignored `thirdparty/pbr-lighting` directory. Hello only stages the workshop and helmet. Garage is reserved for Materials. The original sample, `legacy` and `monument` work offline without the optional bundle.

## Compare the lighting

Choose a row with `--reference=<name>`. All rows use a 1280 × 720 window, a vertical field of view of 45 degrees, MSAA 4× and a hidden overlay. Add `--no-msaa` for single sampling. Use the same view and sample count on both sides.

| Reference | Helmet | Environment | Extra lights | Bloom |
| --- | --- | --- | --- | --- |
| `legacy` | Original | Monument Valley | Ambient and directional | Off |
| `monument` | Original | Monument Valley | None | Off |
| `workshop` | Original | Artist Workshop | None | Off |
| `khronos` | Khronos | Artist Workshop | None | Off |
| `pex` | Khronos | Artist Workshop, soft background | None | On, threshold 1 |

The reference camera is distinct from the historical interactive camera. The default `--view=front` frames the world bounds using the [PEX viewer's initial distance](https://github.com/pex-gl/pex-renderer/blob/d793e826b47b177c600b8af1e4834ee53086e05a/examples/gltf.js#L264-L279). Use `--view=three-quarter` for the shell or `--view=visor` for the reflected window. Press **F3** to show the overlay, **B** to toggle bloom, **C** for mouse look and **Left Alt** to release the mouse.

The [PEX lighting setup](https://github.com/pex-gl/pex-renderer/blob/d793e826b47b177c600b8af1e4834ee53086e05a/examples/gltf.js#L68-L121) rotates the panorama. Hello aligns the model and camera with that longitude while retaining the engine's existing texture coordinates. Both workshop modes and the presentation mode generate diffuse irradiance and prefiltered reflections from the same unmodified HDR file. The presentation background is a separate 64 × 32 linear HDR panorama filtered at build time. The scene and this soft background share a single tone mapping pass. The helmet retains its emissive texture. Environment-only presets render with an empty light list.

Lugdunum retains its current scene buffers, bloom algorithm and Uncharted 2 tone mapping. Compare the location of highlights and the response of different surfaces. Absolute brightness can differ from PEX.

## Tests

With `BUILD_GPU_TESTS=ON` and `BUILD_SAMPLES=ON`, build `lug-hello-lighting-tests` and run `ctest --test-dir build -R graphics.hello --output-on-failure` from the repository root. The four optional tests appear after staging the complete asset set. To export a frame before ImGui, run `lug-hello-lighting-tests --reference=pex --view=visor --export visor.ppm` from the Hello runtime directory.

## Asset credits

- [Artist Workshop](https://polyhaven.com/a/artist_workshop) from Poly Haven, [CC0](https://polyhaven.com/license). The [PEX copy](https://github.com/pex-gl/pex-renderer/tree/d793e826b47b177c600b8af1e4834ee53086e05a/examples/assets/envmaps/Artist%20Workshop) supplies the 2K HDR panorama.
- [In the Garage](https://dativ.at/lightprobes/) by Bernhard Vogl. The [PEX source note](https://github.com/pex-gl/pex-renderer/blob/d793e826b47b177c600b8af1e4834ee53086e05a/examples/assets/envmaps/garage/source.txt) points to the author's collection. Credit the author for non-commercial use and contact him for commercial use.
- [Damaged Helmet, Khronos glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets/tree/6927e3f720516e33929f0361d564a2c075f4b3d2/Models/DamagedHelmet). Rebuild and glTF conversion © 2018 ctxwing, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Earlier model © 2016 theblueturtle_, [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/). The downloaded files are unchanged.
