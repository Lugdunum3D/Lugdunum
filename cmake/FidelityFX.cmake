# Build AMD's DLL separately. Its CMake project assumes a VS platform and
# writes to CMAKE_HOME_DIRECTORY/bin, including when the parent uses Ninja.
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "LUG_ENABLE_FSR requires Windows x64 and MSVC")
endif()
include(ExternalProject)
find_package(Git REQUIRED)
find_package(Vulkan REQUIRED)
set(LUG_FSR_SDK_DIR "" CACHE PATH "Optional local FidelityFX SDK Git checkout containing v1.1.4")
if(LUG_FSR_SDK_DIR)
    # A typed -D...:PATH may still be relative. ExternalProject runs elsewhere.
    cmake_path(ABSOLUTE_PATH LUG_FSR_SDK_DIR NORMALIZE)
endif()

set(fsr_revision c6efa6bf7f2027b3ec94f28578bb5965eabb9e55)
set(fsr_patch "${CMAKE_CURRENT_BINARY_DIR}/fsr314-luma.patch")
configure_file(cmake/patches/fsr314-luma.patch "${fsr_patch}" @ONLY NEWLINE_STYLE LF)
file(SHA256 "${fsr_patch}" patch_hash)
set(fsr_prepare "${CMAKE_CURRENT_LIST_DIR}/PrepareFidelityFX.cmake")
file(SHA256 "${fsr_prepare}" prepare_hash)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fsr_prepare}")
string(SHA256 fsr_key "${fsr_revision};${patch_hash};${prepare_hash};${LUG_FSR_SDK_DIR}")
string(SUBSTRING "${fsr_key}" 0 10 fsr_key)
set(fsr_root "${CMAKE_CURRENT_BINARY_DIR}/ffx/${fsr_key}")
set(fsr_source "${fsr_root}/src")
set(fsr_dll "${fsr_source}/ffx-api/bin/amd_fidelityfx_vk.dll")

if(MSVC_VERSION GREATER_EQUAL 1950)
    set(fsr_generator "Visual Studio 18 2026")
else()
    set(fsr_generator "Visual Studio 17 2022")
endif()

ExternalProject_Add(lug-fidelityfx
    PREFIX "${fsr_root}/ep"
    SOURCE_DIR "${fsr_source}"
    SOURCE_SUBDIR ffx-api
    BINARY_DIR "${fsr_root}/b"
    DOWNLOAD_COMMAND "${CMAKE_COMMAND}" "-DGIT=${GIT_EXECUTABLE}" "-DSOURCE=<SOURCE_DIR>"
        "-DLOCAL_SDK=${LUG_FSR_SDK_DIR}" "-DREVISION=${fsr_revision}" "-DPATCH=${fsr_patch}"
        -P "${fsr_prepare}"
    UPDATE_COMMAND ""
    CMAKE_GENERATOR "${fsr_generator}"
    CMAKE_GENERATOR_PLATFORM x64
    CMAKE_ARGS -DFFX_API_BACKEND=VK_X64 "-DVulkan_INCLUDE_DIR=${VULKAN_INCLUDE_DIR}"
        "-DVulkan_LIBRARY=${VULKAN_LIBRARY}"
        "-DVulkan_GLSLANG_VALIDATOR_EXECUTABLE=<SOURCE_DIR>/sdk/tools/binary_store/glslangValidator.exe"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release --target amd_fidelityfx_vk --parallel 2
    BUILD_BYPRODUCTS "${fsr_dll}"
    INSTALL_COMMAND ""
)

# A runtime can change without relinking the executable.
function(lug_deploy_fsr target)
    add_custom_target(${target}-fsr
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${fsr_dll}" "$<TARGET_FILE_DIR:${target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${fsr_source}/LICENSE.txt"
            "$<TARGET_FILE_DIR:${target}>/LICENSE-FidelityFX.txt"
        DEPENDS "${fsr_dll}"
        VERBATIM)
    add_dependencies(${target}-fsr lug-fidelityfx)
    add_dependencies(${target} ${target}-fsr)
endfunction()
