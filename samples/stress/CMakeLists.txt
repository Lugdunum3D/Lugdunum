lug_add_desktop_sample(stress config/stress.ini ${LUG_HELMET_RESOURCES})
target_sources(stress PRIVATE
    src/HelmetMaterials.cpp include/HelmetMaterials.hpp
    src/HelmetTextures.cpp include/HelmetTextures.hpp
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
    ../common/ShadowMapOverlay.cpp ../common/ShadowMapOverlay.hpp ../common/ShadowMapViewport.hpp
    ../common/BoundsOverlay.cpp ../common/BoundsOverlay.hpp ../common/BoundsProjection.hpp
)
target_include_directories(stress PRIVATE ../common)
lug_add_sample_benchmark(stress)
