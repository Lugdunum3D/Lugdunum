lug_add_desktop_sample(stress config/stress.ini ${LUG_HELMET_RESOURCES})
target_sources(stress PRIVATE ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp)
target_include_directories(stress PRIVATE ../common)
