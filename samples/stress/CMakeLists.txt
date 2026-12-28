lug_add_desktop_sample(stress config/stress.ini ${LUG_HELMET_RESOURCES})
target_link_libraries(stress PRIVATE lug-sample-benchmark)
target_sources(stress PRIVATE
    src/HelmetMaterials.cpp include/HelmetMaterials.hpp
    src/HelmetTextures.cpp include/HelmetTextures.hpp
    ../common/BoundsOverlay.cpp ../common/BoundsOverlay.hpp ../common/BoundsProjection.hpp
)
