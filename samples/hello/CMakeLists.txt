# Hello sample

add_executable(hello
    src/main.cpp
    src/Application.cpp
    include/Application.hpp
)

target_include_directories(hello
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(hello
    PRIVATE
        lug-core
        lug-graphics
        lug-system
        lug-window
        lug-math
)

# Resources
set(LUG_RESOURCES_DIR "${PROJECT_SOURCE_DIR}/resources")

# Shader compiler
find_program(GLSLC_EXECUTABLE
    NAMES glslc
    HINTS
        "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/shaderc"
    REQUIRED
)

message(STATUS "Found glslc: ${GLSLC_EXECUTABLE}")

# GLSL shaders compiled to SPIR-V
set(SHADERS
    gui.frag
    gui.vert
    skybox.vert
    skybox.frag
    filtercube.vert
    irradiance.frag
    prefiltered.frag
    genbrdflut.vert
    genbrdflut.frag
    fullscreen-quad.vert
    hdr.frag
    blur.frag
    blur-blend.frag
)

set(COMPILED_SHADERS)

foreach(SHADER IN LISTS SHADERS)
    set(INPUT "${LUG_RESOURCES_DIR}/shaders/${SHADER}")
    set(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/shaders/${SHADER}.spv")

    add_custom_command(
        OUTPUT "${OUTPUT}"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        COMMAND "${GLSLC_EXECUTABLE}" "${INPUT}" -o "${OUTPUT}"
        DEPENDS "${INPUT}"
        COMMENT "Compiling shader ${SHADER}"
        VERBATIM
    )

    list(APPEND COMPILED_SHADERS "${OUTPUT}")
endforeach()

add_custom_target(hello-shaders
    DEPENDS ${COMPILED_SHADERS}
)

add_dependencies(hello hello-shaders)

# Runtime resources
set(RESOURCES
    config/input.ini
    models/DamagedHelmet/DamagedHelmet.bin
    models/DamagedHelmet/DamagedHelmet.gltf
    models/DamagedHelmet/textures/Default_AO.jpg
    models/DamagedHelmet/textures/Default_albedo.jpg
    models/DamagedHelmet/textures/Default_metallic_roughness.jpg
    models/DamagedHelmet/textures/Default_emissive.jpg
    models/DamagedHelmet/textures/Default_normal.jpg
    textures/Road_to_MonumentValley/Background.jpg
    textures/Road_to_MonumentValley/Environnement.hdr
    shaders/forward/shader.frag
    shaders/forward/shader.vert
)

foreach(RESOURCE IN LISTS RESOURCES)
    configure_file(
        "${LUG_RESOURCES_DIR}/${RESOURCE}"
        "${CMAKE_CURRENT_BINARY_DIR}/${RESOURCE}"
        COPYONLY
    )
endforeach()

# Copy runtime DLLs next to the executable
if(WIN32 AND BUILD_SHARED_LIBS)
    add_custom_command(TARGET hello POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:hello>
            $<TARGET_FILE_DIR:hello>
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
endif()
