# Forward color baseline on Radeon 740M

Measured on 2026-12-28 with the renderer at `76ff6f5` on `feature/pbr-reference`. The campaign runner inherited the developer console during compilation so MSVC and Ninja used the same UTF-8 include prefix. The browser checks ran separately. The renderer, shaders and chart inputs match that revision.

Use the [validation guide](PbrColorReference.md#run-the-validation-campaign) to collect a new set. Compare the stored scene first, then compare presentation using the measured input. Exact counts below describe this machine. The tolerances in the guide apply to regression checks.

## Environment and coverage

- Windows 11 Pro 10.0.26300, AMD Radeon 740M, Windows driver 32.0.31044.3001. Vulkan vendor 0x1002, device 0x15BF, driver field 8389003, Khronos validation layers 1.4.370.0.
- Release x64, MSVC 19.52.37032, CMake 4.3.1-msvc1, Ninja 1.13.2, Node 24.22.3 and Edge 159.0.4402.78.
- Fresh Ninja build directory and freshly compiled Google Test / Mock. The existing vcpkg installation, local ImGui checkout and installed glTF loader were reused. All five sample targets built.
- All 12 CTest entries passed. The System, Math and Graphics executables ran 26, 52 and 141 tests. The eight GPU cases confirmed synchronization validation with no Vulkan errors or warnings. The device exposed no non-coherent host-visible memory type, so that hardware path remains untested.
- The C++ and JavaScript references agreed on final codes for all 42,713 rows at 121 exposure settings. Worst scaled intermediate error was 6.54 × 10⁻¹⁶.

## Numeric reference at 0 EV

The 18 Materials captures contain 16,588,800 pixels. The CPU reference predicted exactly 16,451,089 RGB triplets. The remaining 137,711 differed by one code at most. The mean absolute and root mean square errors per channel were 0.00284835 and 0.05336991 codes. Of 24,108 partially covered pixels, none exceeded the tolerance. Omitting the measured background would put 12,676,889 pixels outside it.

| Fixed view | Input at 255 without bloom | Input at 255 with bloom | Changed output pixels | Largest output change |
|---|---:|---:|---:|---:|
| Grid 1× | 4,161 | 4,603 | 23,156 | 49 |
| Grid 4× | 4,161 | 4,633 | 26,907 | 54 |
| Iron 1× | 5,154 | 10,844 | 52,052 | 175 |
| Iron 4× | 5,151 | 10,845 | 52,072 | 175 |

Input counts include a pixel if any channel reached 255. Original intensities cannot be recovered from a saturated byte. Each pair has 921,600 pixels. Output changes measure the difference between bloom settings independently of the CPU versus GPU error.

## Emissive chart and resolve

All 2,882,160 pixels across four charts matched tone mapping from the measured inputs exactly. At both sample counts, ten captures of all three planes were byte-identical and the original image returned after four swapchain recreations. The separate FP16 readback test passed. The Forward chart used BGRA8 UNORM throughout.

| Linear gray input | Stored byte | Measured SDR | Ideal CPU SDR |
|---:|---:|---:|---:|
| 0.001 | 0 | 0 | 14 |
| 0.18 | 46 | 138 | 138 |
| 1 | 255 | 224 | 224 |
| 2 | 255 | 224 | 249 |
| 4 | 255 | 224 | 255 |
| 8 | 255 | 224 | 255 |

Across the 1,080 fractional pixels of the 962 × 540 MSAA 4× chart, 945 matched the half-up CPU prediction exactly. The other 135 used the alternate nearest code. At (721, 472), the neighboring blue codes were 46 and 255. Their mean was 150.5. Vulkan stored 150 and produced 199, while the half-up model predicted 151 and 200. Applying the curve to the measured byte matched all 1,080 outputs.

All 102 exported planes matched the previous incremental build byte for byte. Offline replay reproduced the HTML and the two verification logs exactly from the same input files. Frame numbers can change between live runs.

## Reading future results

- For a storage change, compare the known chart inputs to the measured scene before looking at display white. Lowering CPU exposure to −2 EV separates the ideal predictions for 1, 2, 4 and 8 into 155, 191, 224 and 249. The current stored input yields 155 in all four cases.
- For a resolve change, check neighbors, the aligned control and the tone curve from the measured bytes independently. Keep the coverage prediction conditional on standard locations.
- For a presentation change, compare the measured background and the new transfer function separately. The present test covers storage and composition after lighting. It does not establish BRDF accuracy.
