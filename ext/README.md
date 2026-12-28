# Bundled dependencies

## stb_image

Lugdunum uses [stb_image.h](./stb_image.h) **2.34** from [nothings/stb at 1da9ade](https://github.com/nothings/stb/blob/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h). The header includes its MIT and public domain license options.

[Texture.cpp](../src/lug/Graphics/Builder/Texture.cpp) defines `STB_IMAGE_IMPLEMENTATION` once. The engine requests four channels for both 8-bit textures and floating-point Radiance HDR environments. CMake includes this directory directly. No separate installation is required.

| Source | Value |
| --- | --- |
| Upstream commit | `1da9ade1e66195252114f5da497f244704a6c58d` |
| [Original header](https://raw.githubusercontent.com/nothings/stb/1da9ade1e66195252114f5da497f244704a6c58d/stb_image.h) | SHA-256 `dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020` (LF) |
| Git blob | `9e65b834cfd7e34d9f8f8bd81d1c5e6eae128fc7` |

### Updating

1. Choose a specific upstream commit and review the release notes and [security policy](https://github.com/nothings/stb/blob/master/SECURITY.md).
2. Replace the header with the unmodified upstream file, including its license. Update the version, links and fingerprints above. On Windows, compare the Git blob with `git hash-object --path=ext/stb_image.h ext/stb_image.h` to account for checkout line endings.
3. Compare dimensions, channels and decoded pixels for the sample JPEG, PNG and HDR assets against the previous version. Check file and memory loading. Investigate differences before updating reference images.
4. Rebuild the engine and samples, run the tests, then verify both Materials modes, the environment lighting in Hello and Stress, and the masked textures in Sponza.

The 2.15 to 2.34 update changes Radiance RGBE decoding. For a nonzero exponent, the new decoder reconstructs each color channel at the midpoint of its quantization interval. Expect a small increase in the values of the Monument Valley lighting environment. The JPEG background is a separate texture.
