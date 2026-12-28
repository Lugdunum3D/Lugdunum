lug_add_desktop_sample(materials
    config/materials.ini
    textures/rustediron2_basecolor.jpg
    textures/rustediron2_metallic_roughness.jpg
    textures/rustediron2_normal.jpg
)
target_link_libraries(materials PRIVATE lug-sample-benchmark)
target_sources(materials PRIVATE
    src/RustedIron.cpp include/RustedIron.hpp include/Orbit.hpp include/SceneSettings.hpp
    src/SphereMesh.cpp include/SphereMesh.hpp
)
