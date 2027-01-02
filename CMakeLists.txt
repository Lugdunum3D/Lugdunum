cmake_minimum_required(VERSION 3.25)

# include the macros files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Macros.cmake)

if (${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
    message(FATAL_ERROR "In-source builds not allowed. Please make a new directory (called a build directory) and run CMake from there. You may need to remove CMakeCache.txt.")
endif()

# determine the build type
lug_set_option(CMAKE_BUILD_TYPE Release STRING "Choose the type of build (Debug or Release)")

# The vcpkg toolchain resolves manifest features during project().
option(LUG_ENABLE_FSR "Build the FidelityFX FSR 3.1.4 Vulkan runtime (Windows x64)" OFF)
if(LUG_ENABLE_FSR)
    list(APPEND VCPKG_MANIFEST_FEATURES fsr)
endif()

# project name
project(Lugdunum C CXX)

include(cmake/CheckNinjaDependencies.cmake)
lug_check_ninja_dependencies()

# version
set(VERSION_MAJOR 0)
set(VERSION_MINOR 1)
set(VERSION_PATCH 0)
mark_as_advanced(VERSION_MAJOR VERSION_MINOR VERSION_PATCH)

# use cmake modules
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake/modules")

# include the configuration files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Config.cmake)

# add the include path
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

lug_set_option(BUILD_SHARED_LIBS TRUE BOOL "TRUE to build Lugdunum as shared libraries, FALSE to build it as static libraries")
lug_set_option(BUILD_TESTS FALSE BOOL "TRUE to enable unit tests, FALSE to disable unit tests")
lug_set_option(BUILD_LONG_TESTS FALSE BOOL "TRUE to enable long unit tests, FALSE to disable long unit tests")
lug_set_option(BUILD_DOCUMENTATION FALSE BOOL "Create and install the HTML based API documentation (requires Doxygen)" ${DOXYGEN_FOUND})

# enable project folders
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "CMake")

# Dependencies
find_package(VulkanHeaders 1.4 CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(unofficial-shaderc CONFIG REQUIRED)
find_package(Freetype REQUIRED)

if(LUG_ENABLE_FSR)
    include(cmake/FidelityFX.cmake)
endif()

# Local dependencies
set(LUG_THIRDPARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty")
set(GLTF2-LOADER_ROOT "${LUG_THIRDPARTY_DIR}/glTF2-loader")

include_directories(SYSTEM ext/)

# add the subdirectories
add_subdirectory(src/lug/)
if(LUG_ENABLE_FSR)
    set(fsr_include "${fsr_source}/ffx-api/include/ffx_api")
    target_sources(lug-graphics PRIVATE src/lug/Graphics/Vulkan/FidelityFX.cpp)
    target_compile_definitions(lug-graphics PRIVATE LUG_ENABLE_FSR)
    target_include_directories(lug-graphics SYSTEM PRIVATE "${fsr_include}")
    lug_deploy_fsr(lug-graphics)
endif()

option(BUILD_SAMPLES "Build Lugdunum samples" OFF)

if(BUILD_SAMPLES)
    include(samples/Macros.cmake)
    lug_compile_sample_shaders()
    lug_add_sample_benchmark(lug-sample-benchmark)
    add_subdirectory(samples/triangle)
    add_subdirectory(samples/hello)
    add_subdirectory(samples/materials)
    add_subdirectory(samples/stress)
    add_subdirectory(samples/sponza)
endif()

# setup the install of headers
install(DIRECTORY include
        DESTINATION .
        COMPONENT devel
        FILES_MATCHING PATTERN "*.hpp" PATTERN "*.inl" PATTERN "*.h" PATTERN "*.cc"
)

# setup the install of misc files
install(FILES README.md DESTINATION ${INSTALL_MISC_DIR})
install(FILES LICENSE.txt DESTINATION ${INSTALL_MISC_DIR})
install(FILES cmake/modules/FindLUG.cmake DESTINATION ${INSTALL_MISC_DIR}/cmake/modules)

# setup the install of resources (only shaders for the moment)
install(DIRECTORY resources
        DESTINATION ${INSTALL_MISC_DIR}
        PATTERN "Sponza" EXCLUDE
)

# Standalone input tests require no Google Mock or window.
option(BUILD_INPUT_TESTS "Build the input polling and binding tests" OFF)
if(BUILD_INPUT_TESTS)
    enable_testing()
    add_executable(lug-input-tests test/Core/Input.cpp)
    target_include_directories(lug-input-tests PRIVATE src)
    target_link_libraries(lug-input-tests PRIVATE lug-core lug-window lug-math lug-system)
    set_target_properties(lug-input-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-core>")
    add_test(NAME core.input COMMAND lug-input-tests "${CMAKE_CURRENT_SOURCE_DIR}/resources/config/input.ini")
endif()

# Engine tests use Lugdunum's Vulkan loader.
option(BUILD_GPU_TESTS "Build Vulkan tests, including windowed checks when samples are enabled" OFF)
if(BUILD_GPU_TESTS)
    enable_testing()
    add_executable(lug-render-resolution-tests test/Graphics/Vulkan/RenderResolution.cpp)
    target_link_libraries(lug-render-resolution-tests PRIVATE Vulkan::Headers)
    add_test(NAME graphics.render-resolution COMMAND lug-render-resolution-tests)
    set_tests_properties(graphics.render-resolution PROPERTIES LABELS "cpu")

    # The Vulkan debug callback routes warnings and errors through LUG_LOG.
    set(validation_failures "Validation Error|Validation Warning|SYNC-HAZARD|VUID-|DebugReport:")
    if(LUG_ENABLE_FSR)
        add_executable(lug-fsr-tests test/Graphics/Vulkan/FidelityFX.cpp)
        target_compile_definitions(lug-fsr-tests PRIVATE LUG_ENABLE_FSR)
        target_include_directories(lug-fsr-tests PRIVATE src/lug/Graphics/Vulkan)
        target_include_directories(lug-fsr-tests SYSTEM PRIVATE "${fsr_include}")
        target_link_libraries(lug-fsr-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
        set_target_properties(lug-fsr-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
        add_test(NAME graphics.fidelityfx COMMAND lug-fsr-tests)
        set_tests_properties(graphics.fidelityfx PROPERTIES LABELS "gpu;vulkan" TIMEOUT 60
            FAIL_REGULAR_EXPRESSION "${validation_failures}|FSR diagnostic|Undefined-Value-")
    endif()

    add_executable(lug-device-selection-tests test/Graphics/Vulkan/DeviceSelection.cpp)
    target_link_libraries(lug-device-selection-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
    set_target_properties(lug-device-selection-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
    add_test(NAME graphics.device-selection COMMAND lug-device-selection-tests)
    set_tests_properties(graphics.device-selection PROPERTIES
        LABELS "gpu;vulkan" TIMEOUT 60 FAIL_REGULAR_EXPRESSION "${validation_failures}")

    add_executable(lug-image-readback-tests test/Graphics/Vulkan/ImageReadback.cpp)
    target_link_libraries(lug-image-readback-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
    set_target_properties(lug-image-readback-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
    add_test(NAME graphics.image-readback COMMAND lug-image-readback-tests)
    set_tests_properties(graphics.image-readback PROPERTIES
        LABELS "gpu;vulkan"
        TIMEOUT 60
        FAIL_REGULAR_EXPRESSION "${validation_failures}")

    if(BUILD_SAMPLES)
        # Only the compiled shaders are needed from the samples.
        add_executable(lug-mipmap-tests test/Graphics/Vulkan/Mipmaps.cpp)
        target_link_libraries(lug-mipmap-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
        add_dependencies(lug-mipmap-tests lug-sample-shaders)
        set_target_properties(lug-mipmap-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
        add_test(NAME graphics.mipmaps COMMAND lug-mipmap-tests
            "${PROJECT_BINARY_DIR}/samples/compiled-shaders/"
            "${PROJECT_SOURCE_DIR}/test/Graphics/Vulkan/cutout/cutout.gltf")
        set_tests_properties(graphics.mipmaps PROPERTIES
            LABELS "gpu;vulkan" TIMEOUT 60 RUN_SERIAL TRUE
            FAIL_REGULAR_EXPRESSION "${validation_failures}")

        add_executable(lug-skybox-lifetime-tests test/Graphics/Vulkan/SkyBoxLifetime.cpp)
        target_link_libraries(lug-skybox-lifetime-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
        add_dependencies(lug-skybox-lifetime-tests lug-sample-shaders)
        set_target_properties(lug-skybox-lifetime-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
        configure_file(resources/textures/Road_to_MonumentValley/Environnement.hdr monument-skybox.hdr COPYONLY)
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/invalid-skybox.hdr" CONTENT "#?RADIANCE\nInvalid header\n")
        # One uncompressed RGBE pixel (64, 64, 64, 126).
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/tiny-skybox.hdr"
             CONTENT "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 1 +X 1\n@@@~" NEWLINE_STYLE UNIX)
        add_test(NAME graphics.skybox-lifetime COMMAND lug-skybox-lifetime-tests "${PROJECT_BINARY_DIR}/samples/compiled-shaders/")
        set_tests_properties(graphics.skybox-lifetime PROPERTIES
            LABELS "gpu;vulkan" TIMEOUT 60 RUN_SERIAL TRUE
            FAIL_REGULAR_EXPRESSION "${validation_failures}")

        add_executable(lug-hello-lighting-tests test/Graphics/Vulkan/HelloLighting.cpp
            samples/hello/src/Application.cpp samples/common/LightingPreset.cpp)
        target_include_directories(lug-hello-lighting-tests PRIVATE samples/hello/include)
        target_link_libraries(lug-hello-lighting-tests PRIVATE
            lug-core lug-graphics lug-window lug-math lug-system lug-sample-benchmark Vulkan::Headers)
        add_dependencies(lug-hello-lighting-tests hello)
        set_target_properties(lug-hello-lighting-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:hello>")
        function(lug_test_hello name)
            add_test(NAME graphics.hello.${name} COMMAND lug-hello-lighting-tests ${ARGN}
                     WORKING_DIRECTORY "$<TARGET_FILE_DIR:hello>")
            set_tests_properties(graphics.hello.${name} PROPERTIES
                LABELS "gpu;vulkan;window" TIMEOUT 60 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "Validation Error|SYNC-HAZARD|VUID-")
        endfunction()
        lug_test_hello(default)
        lug_test_hello(motion --motion)
        lug_test_hello(legacy --reference=legacy --no-msaa)
        lug_test_hello(monument --reference=monument --no-msaa)
        if(LUG_HELLO_REFERENCES)
            lug_test_hello(workshop --reference=workshop --no-msaa)
            lug_test_hello(khronos --reference=khronos --no-msaa)
            lug_test_hello(pex --reference=pex --view=three-quarter)
            lug_test_hello(visor --reference=pex --view=visor)
        endif()

        # Exercise the real Materials scene and shaders with a deterministic frame loop.
        add_executable(lug-materials-capture-tests
            test/Graphics/Vulkan/FrameStatus.cpp
            test/Graphics/Vulkan/MaterialsCapture.cpp
            test/Graphics/Vulkan/MaterialsCaptureReport.hpp
            test/Graphics/Vulkan/MaterialsStress.cpp
            test/Graphics/Vulkan/MaterialsStress.hpp
            samples/common/LightingPreset.cpp
            samples/materials/src/Application.cpp
            samples/materials/src/RustedIron.cpp
            samples/materials/src/SphereMesh.cpp
        )
        target_include_directories(lug-materials-capture-tests PRIVATE samples/materials/include)
        target_link_libraries(lug-materials-capture-tests PRIVATE lug-sample-benchmark)
        if(WIN32)
            target_sources(lug-materials-capture-tests PRIVATE test/Graphics/Vulkan/MaterialsWindow.cpp)
            target_link_libraries(lug-materials-capture-tests PRIVATE dxgi psapi)
        endif()
        add_executable(lug-emissive-chart-tests test/Graphics/Vulkan/EmissiveChart.cpp)
        add_executable(lug-forward-probes test/Graphics/Vulkan/ForwardProbes.cpp)

        # Run against the same staged Forward shaders and runtime DLLs.
        foreach(target IN ITEMS lug-materials-capture-tests lug-emissive-chart-tests lug-forward-probes)
            target_link_libraries(${target} PRIVATE lug-core lug-graphics lug-window lug-math lug-system Vulkan::Headers)
            add_dependencies(${target} materials)
            set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:materials>")
        endforeach()
        function(lug_test_capture name target)
            add_test(NAME graphics.capture.${name} COMMAND ${target} ${ARGN}
                     WORKING_DIRECTORY "$<TARGET_FILE_DIR:materials>")
            set_tests_properties(graphics.capture.${name} PROPERTIES
                LABELS "gpu;vulkan;window" TIMEOUT 60 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "Validation Error|SYNC-HAZARD|VUID-")
        endfunction()
        lug_test_capture(disabled lug-materials-capture-tests --disabled)
        lug_test_capture(frame-status lug-materials-capture-tests --frame-status --disabled)
        lug_test_capture(frame-status-msaa lug-materials-capture-tests --frame-status --disabled --msaa)
        set_tests_properties(graphics.capture.frame-status graphics.capture.frame-status-msaa PROPERTIES
            FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
        lug_test_capture(timings lug-materials-capture-tests --timings)
        lug_test_capture(timings-msaa lug-materials-capture-tests --timings --msaa)
        lug_test_capture(grid lug-materials-capture-tests)
        lug_test_capture(grid-msaa lug-materials-capture-tests --msaa)
        lug_test_capture(textured lug-materials-capture-tests --textured)
        lug_test_capture(textured-msaa lug-materials-capture-tests --textured --msaa)
        foreach(light IN LISTS LUG_MATERIALS_LIGHTS)
            lug_test_capture(lighting-${light} lug-materials-capture-tests --lighting=${light})
            lug_test_capture(lighting-${light}-msaa lug-materials-capture-tests --lighting=${light} --msaa)
        endforeach()
        if("workshop" IN_LIST LUG_MATERIALS_LIGHTS AND "garage" IN_LIST LUG_MATERIALS_LIGHTS)
            lug_test_capture(lighting-switch lug-materials-capture-tests --switch-lighting)
            lug_test_capture(lighting-switch-msaa lug-materials-capture-tests --switch-lighting --msaa)
            lug_test_capture(lighting-stress lug-materials-capture-tests --stress-lighting --export "${CMAKE_CURRENT_BINARY_DIR}")
            lug_test_capture(lighting-stress-msaa lug-materials-capture-tests --stress-lighting --msaa --export "${CMAKE_CURRENT_BINARY_DIR}")
            set_tests_properties(graphics.capture.lighting-stress graphics.capture.lighting-stress-msaa
                PROPERTIES TIMEOUT 240 FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
            if(WIN32)
                foreach(mode IN ITEMS resize minimize minimize-paused)
                    lug_test_capture(lighting-${mode} lug-materials-capture-tests --${mode}-lighting --export "${CMAKE_CURRENT_BINARY_DIR}")
                    lug_test_capture(lighting-${mode}-msaa lug-materials-capture-tests --${mode}-lighting --msaa --export "${CMAKE_CURRENT_BINARY_DIR}")
                    set_tests_properties(graphics.capture.lighting-${mode} graphics.capture.lighting-${mode}-msaa
                        PROPERTIES TIMEOUT 120 FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
                endforeach()
            endif()
        endif()
        lug_test_capture(tangent-frame lug-forward-probes)
        lug_test_capture(direct-brdf lug-forward-probes --direct)
        lug_test_capture(specular-ibl lug-forward-probes --ibl "${CMAKE_CURRENT_BINARY_DIR}/tiny-skybox.hdr")
        set_tests_properties(graphics.capture.tangent-frame graphics.capture.direct-brdf graphics.capture.specular-ibl
            PROPERTIES FAIL_REGULAR_EXPRESSION "${validation_failures}")
        foreach(probe IN ITEMS light-accumulation light-bloom light-sources light-views light-range light-grid alpha-to-coverage)
            set(probe_args --${probe})
            if(probe STREQUAL "light-accumulation")
                list(APPEND probe_args "${CMAKE_CURRENT_BINARY_DIR}/tiny-skybox.hdr")
            endif()
            lug_test_capture(${probe} lug-forward-probes ${probe_args})
            lug_test_capture(${probe}-msaa lug-forward-probes ${probe_args} --msaa)
            set_tests_properties(graphics.capture.${probe} graphics.capture.${probe}-msaa
                PROPERTIES FAIL_REGULAR_EXPRESSION "${validation_failures}")
        endforeach()
        lug_test_capture(emissive-chart lug-emissive-chart-tests)
        lug_test_capture(emissive-chart-msaa lug-emissive-chart-tests --msaa)
        if(WIN32)
            # Keep the 1000-recreation runs opt-in via --endurance <csv>.
            function(lug_test_swapchain_endurance scene target)
                target_sources(${target} PRIVATE test/Graphics/Vulkan/SwapchainEndurance.cpp)
                target_link_libraries(${target} PRIVATE dxgi psapi)
                add_test(NAME graphics.swapchain.endurance-${scene} COMMAND ${target} --endurance-quick
                    "${CMAKE_CURRENT_BINARY_DIR}/swapchain-${scene}-quick.csv"
                    WORKING_DIRECTORY "$<TARGET_FILE_DIR:${scene}>")
                set_tests_properties(graphics.swapchain.endurance-${scene} PROPERTIES
                    LABELS "gpu;vulkan;window" TIMEOUT 120 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                    FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
            endfunction()
            lug_test_swapchain_endurance(materials lug-materials-capture-tests)
            target_sources(lug-materials-capture-tests PRIVATE
                test/Graphics/Vulkan/WindowMinimization.cpp
                test/Graphics/Vulkan/MaterialsViews.cpp
                test/Graphics/Vulkan/AllocationProbe.hpp
                test/Graphics/Vulkan/BloomFrameTest.cpp
                test/Graphics/Vulkan/ForwardFrameTest.cpp
                test/Graphics/Vulkan/SwapchainFrameTest.hpp
                test/Graphics/Vulkan/SwapchainFrameTest.cpp
                test/Graphics/Vulkan/SwapchainResources.cpp)
            lug_test_capture(image-count lug-materials-capture-tests --image-count --disabled)
            lug_test_capture(bilinear lug-materials-capture-tests --bilinear)
            if(LUG_ENABLE_FSR)
                lug_test_capture(fsr-quality lug-materials-capture-tests --fsr-quality)
                set_tests_properties(graphics.capture.fsr-quality PROPERTIES
                    FAIL_REGULAR_EXPRESSION "${validation_failures}|FSR diagnostic")
            endif()
            lug_test_capture(jitter lug-materials-capture-tests --jitter)
            lug_test_capture(motion lug-materials-capture-tests --motion)
            lug_test_capture(render-resolution lug-materials-capture-tests --render-resolution)
            lug_test_capture(hdr-presentation lug-materials-capture-tests --hdr-presentation)
            lug_test_capture(hdr-presentation-msaa lug-materials-capture-tests --hdr-presentation --msaa)
            set_tests_properties(graphics.capture.render-resolution graphics.capture.hdr-presentation
                graphics.capture.hdr-presentation-msaa PROPERTIES FAIL_REGULAR_EXPRESSION "${validation_failures}")
            lug_test_capture(forward-image-count lug-materials-capture-tests --forward-image-count)
            lug_test_capture(forward-image-count-msaa lug-materials-capture-tests --forward-image-count --msaa)
            lug_test_capture(forward-image-count-textured lug-materials-capture-tests --forward-image-count --textured)
            lug_test_capture(forward-image-count-textured-msaa lug-materials-capture-tests --forward-image-count --textured --msaa)
            lug_test_capture(bloom-image-count lug-materials-capture-tests --bloom-image-count)
            lug_test_capture(bloom-image-count-msaa lug-materials-capture-tests --bloom-image-count --msaa)
            lug_test_capture(bloom-image-count-textured lug-materials-capture-tests --bloom-image-count --textured)
            lug_test_capture(bloom-image-count-textured-msaa lug-materials-capture-tests --bloom-image-count --textured --msaa)
            lug_test_capture(profiler-image-count lug-materials-capture-tests --bloom-image-count --profile)
            lug_test_capture(profiler-image-count-msaa lug-materials-capture-tests --bloom-image-count --profile --msaa)
            lug_test_capture(profiler-image-count-textured lug-materials-capture-tests --bloom-image-count --profile --textured)
            lug_test_capture(profiler-image-count-textured-msaa lug-materials-capture-tests --bloom-image-count --profile --textured --msaa)
            lug_test_capture(dynamic-image-count lug-materials-capture-tests --dynamic-image-count --profile)
            lug_test_capture(dynamic-image-count-msaa lug-materials-capture-tests --dynamic-image-count --profile --msaa)
            lug_test_capture(dynamic-image-count-textured lug-materials-capture-tests --dynamic-image-count --profile --textured)
            lug_test_capture(dynamic-image-count-textured-msaa lug-materials-capture-tests --dynamic-image-count --profile --textured --msaa)
            lug_test_capture(dynamic-image-count-views lug-materials-capture-tests --two-views)
            lug_test_capture(dynamic-image-count-views-msaa lug-materials-capture-tests --two-views --msaa)
            lug_test_capture(dynamic-image-count-failure lug-materials-capture-tests --rebuild-failure)
            lug_test_capture(swapchain-resources lug-materials-capture-tests --swapchain-resources)
            lug_test_capture(swapchain-resources-msaa lug-materials-capture-tests --swapchain-resources --msaa)
            lug_test_capture(minimize lug-materials-capture-tests --minimize)
            lug_test_capture(minimize-msaa lug-materials-capture-tests --minimize --msaa)
            if(TARGET sponza)
                add_executable(lug-shadow-frame-tests
                    test/Graphics/Vulkan/ShadowFrameTest.cpp
                    test/Graphics/Vulkan/SwapchainFrameTest.cpp
                    samples/sponza/src/Application.cpp
                    samples/sponza/src/Night.cpp
                    samples/common/BoundsOverlay.cpp)
                target_include_directories(lug-shadow-frame-tests PRIVATE samples/sponza/include)
                target_link_libraries(lug-shadow-frame-tests PRIVATE
                    lug-sample-benchmark lug-core lug-graphics lug-window lug-math lug-system Vulkan::Headers)
                add_dependencies(lug-shadow-frame-tests sponza)
                lug_test_swapchain_endurance(sponza lug-shadow-frame-tests)
                set_target_properties(lug-shadow-frame-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:sponza>")
                foreach(resolution IN ITEMS 1024 2048)
                    add_test(NAME graphics.shadow.image-count-${resolution} COMMAND lug-shadow-frame-tests ${resolution}
                        WORKING_DIRECTORY "$<TARGET_FILE_DIR:sponza>")
                    add_test(NAME graphics.shadow.profiler-image-count-${resolution}
                        COMMAND lug-shadow-frame-tests ${resolution} --profile WORKING_DIRECTORY "$<TARGET_FILE_DIR:sponza>")
                    add_test(NAME graphics.shadow.dynamic-image-count-${resolution}
                        COMMAND lug-shadow-frame-tests ${resolution} --dynamic-image-count WORKING_DIRECTORY "$<TARGET_FILE_DIR:sponza>")
                    set_tests_properties(graphics.shadow.image-count-${resolution} graphics.shadow.profiler-image-count-${resolution}
                        graphics.shadow.dynamic-image-count-${resolution} PROPERTIES
                        LABELS "gpu;vulkan;window" TIMEOUT 150 RUN_SERIAL TRUE SKIP_RETURN_CODE 77
                        FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
                endforeach()
            endif()
            set_tests_properties(graphics.capture.minimize graphics.capture.minimize-msaa
                graphics.capture.image-count
                graphics.capture.forward-image-count graphics.capture.forward-image-count-msaa
                graphics.capture.forward-image-count-textured graphics.capture.forward-image-count-textured-msaa
                graphics.capture.bloom-image-count graphics.capture.bloom-image-count-msaa
                graphics.capture.bloom-image-count-textured graphics.capture.bloom-image-count-textured-msaa
                graphics.capture.profiler-image-count graphics.capture.profiler-image-count-msaa
                graphics.capture.profiler-image-count-textured graphics.capture.profiler-image-count-textured-msaa
                graphics.capture.dynamic-image-count graphics.capture.dynamic-image-count-msaa
                graphics.capture.dynamic-image-count-textured graphics.capture.dynamic-image-count-textured-msaa
                graphics.capture.dynamic-image-count-views graphics.capture.dynamic-image-count-views-msaa
                graphics.capture.dynamic-image-count-failure
                graphics.capture.swapchain-resources graphics.capture.swapchain-resources-msaa PROPERTIES
                TIMEOUT 90 FAIL_REGULAR_EXPRESSION "Validation Error|Validation Warning|SYNC-HAZARD|VUID-")
        endif()
    endif()
endif()

# unit test
if(BUILD_TESTS)
    # Note: enable_testing() MUST be on the top level CMakeLists.txt
    enable_testing()
    add_subdirectory(test/)
endif()

# documentation
if(BUILD_DOCUMENTATION)

    # find doxygen
    find_package(Doxygen)

    if(NOT DOXYGEN_FOUND)
        message(FATAL_ERROR "Doxygen is needed to build the documentation.")
    endif()

    set(doxyfile_in ${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in)
    set(doxyfile ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile)

    configure_file(${doxyfile_in} ${doxyfile} @ONLY)

    add_custom_target(doc ALL
        COMMAND ${DOXYGEN_EXECUTABLE} ${doxyfile}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Generating API documentation with Doxygen"
        VERBATIM)

    install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/html DESTINATION ${INSTALL_MISC_DIR}/doc)
endif()
