lug_add_desktop_sample(stress config/stress.ini ${LUG_HELMET_RESOURCES})
target_sources(stress PRIVATE
    src/HelmetMaterials.cpp include/HelmetMaterials.hpp
    src/HelmetTextures.cpp include/HelmetTextures.hpp
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
)
target_include_directories(stress PRIVATE ../common)
