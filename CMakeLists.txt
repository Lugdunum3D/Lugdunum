cmake_minimum_required(VERSION 3.25)

# include the macros files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Macros.cmake)

if (${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
    message(FATAL_ERROR "In-source builds not allowed. Please make a new directory (called a build directory) and run CMake from there. You may need to remove CMakeCache.txt.")
endif()

# determine the build type
lug_set_option(CMAKE_BUILD_TYPE Release STRING "Choose the type of build (Debug or Release)")

if(ANDROID)
    populate_android_infos()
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

if(LUG_OS_ANDROID)
    set(CMAKE_INSTALL_PREFIX "${ANDROID_NDK}/sources/lugdunum")
endif()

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
find_package(VulkanHeaders CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(unofficial-shaderc CONFIG REQUIRED)
find_package(Freetype REQUIRED)

# Local dependencies
set(LUG_THIRDPARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty")
set(GLTF2-LOADER_ROOT "${LUG_THIRDPARTY_DIR}/glTF2-loader")

include_directories(SYSTEM ext/)

# add the subdirectories
add_subdirectory(src/lug/)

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

# GPU tests use the engine's Vulkan loader. Materials tests also need a desktop.
option(BUILD_GPU_TESTS "Build Vulkan tests, including windowed checks when samples are enabled" OFF)
if(BUILD_GPU_TESTS)
    enable_testing()
    add_executable(lug-image-readback-tests test/Graphics/Vulkan/ImageReadback.cpp)
    target_link_libraries(lug-image-readback-tests PRIVATE lug-graphics lug-system Vulkan::Headers)
    set_target_properties(lug-image-readback-tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:lug-graphics>")
    add_test(NAME graphics.image-readback COMMAND lug-image-readback-tests)
    set_tests_properties(graphics.image-readback PROPERTIES
        LABELS "gpu;vulkan"
        TIMEOUT 60
        FAIL_REGULAR_EXPRESSION "Validation Error|SYNC-HAZARD|VUID-")

    if(BUILD_SAMPLES)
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
            target_link_libraries(lug-materials-capture-tests PRIVATE dxgi psapi)
        endif()
        add_executable(lug-emissive-chart-tests test/Graphics/Vulkan/EmissiveChart.cpp)

        # Both tests run against the same staged Forward shaders and runtime DLLs.
        foreach(target IN ITEMS lug-materials-capture-tests lug-emissive-chart-tests)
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
        endif()
        lug_test_capture(emissive-chart lug-emissive-chart-tests)
        lug_test_capture(emissive-chart-msaa lug-emissive-chart-tests --msaa)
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
