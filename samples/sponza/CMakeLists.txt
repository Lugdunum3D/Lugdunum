# Optional asset from https://github.com/KhronosGroup/glTF-Sample-Assets/tree/5bad5aaa0bbb5d0f9cdc934e626f27d0df1e79b8/Models/Sponza/glTF
set(LUG_SPONZA_DIR "${PROJECT_SOURCE_DIR}/resources/models/Sponza" CACHE PATH
    "Directory containing the Khronos Sponza.gltf, Sponza.bin and textures")
if(NOT EXISTS "${LUG_SPONZA_DIR}/Sponza.gltf" OR NOT EXISTS "${LUG_SPONZA_DIR}/Sponza.bin")
    message(STATUS "Skipping sponza: set LUG_SPONZA_DIR to the Khronos Sponza glTF directory")
    return()
endif()

lug_add_desktop_sample(sponza config/sponza.ini)
target_sources(sponza PRIVATE
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
    ../common/ShadowMapOverlay.cpp ../common/ShadowMapOverlay.hpp ../common/ShadowMapViewport.hpp
    ../common/BoundsOverlay.cpp ../common/BoundsOverlay.hpp ../common/BoundsProjection.hpp
)
target_include_directories(sponza PRIVATE ../common)
lug_add_sample_benchmark(sponza)

# Keep the external glTF resources together and resolve their URIs from the sample directory.
file(GLOB textures RELATIVE "${LUG_SPONZA_DIR}" CONFIGURE_DEPENDS
    "${LUG_SPONZA_DIR}/*.jpg" "${LUG_SPONZA_DIR}/*.png")
foreach(asset IN ITEMS Sponza.gltf Sponza.bin ${textures})
    configure_file("${LUG_SPONZA_DIR}/${asset}" "${CMAKE_CURRENT_BINARY_DIR}/models/Sponza/${asset}" COPYONLY)
endforeach()
