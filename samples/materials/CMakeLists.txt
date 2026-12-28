lug_add_desktop_sample(materials
    config/materials.ini
    textures/rustediron2_basecolor.jpg
    textures/rustediron2_metallic_roughness.jpg
    textures/rustediron2_normal.jpg
)
target_link_libraries(materials PRIVATE lug-sample-benchmark)
target_sources(materials PRIVATE
    ../common/LightingPreset.cpp include/LightingReference.hpp
    src/RustedIron.cpp include/RustedIron.hpp include/Orbit.hpp include/SceneSettings.hpp
    src/SphereMesh.cpp include/SphereMesh.hpp
)

# The lighting bundle is optional. Never fetch assets during configuration.
set(assets "${PROJECT_SOURCE_DIR}/thirdparty/pbr-lighting")
set(lights classic)
foreach(file IN ITEMS artist_workshop_2k.hdr garage.hdr)
    if(EXISTS "${assets}/${file}")
        configure_file("${assets}/${file}" "${CMAKE_CURRENT_BINARY_DIR}/lighting/${file}" COPYONLY)
        if(file STREQUAL "garage.hdr")
            list(APPEND lights garage garage-pex)
        else()
            list(APPEND lights workshop)
        endif()
    endif()
endforeach()
set(LUG_MATERIALS_LIGHTS "${lights}" PARENT_SCOPE)
