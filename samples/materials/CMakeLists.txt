lug_add_desktop_sample(materials
    config/materials.ini
    textures/rustediron2_basecolor.jpg
    textures/rustediron2_metallic_roughness.jpg
    textures/rustediron2_normal.jpg
)
target_sources(materials PRIVATE
    src/RustedIron.cpp include/RustedIron.hpp include/Orbit.hpp include/SceneSettings.hpp
    src/SphereMesh.cpp include/SphereMesh.hpp
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
)
target_include_directories(materials PRIVATE ../common)
