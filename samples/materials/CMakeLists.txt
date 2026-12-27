lug_add_desktop_sample(materials config/materials.ini)
target_sources(materials PRIVATE
    src/SphereMesh.cpp include/SphereMesh.hpp
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
)
target_include_directories(materials PRIVATE ../common)
