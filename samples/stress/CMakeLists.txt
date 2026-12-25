lug_add_desktop_sample(stress config/stress.ini ${LUG_HELMET_RESOURCES})
target_sources(stress PRIVATE
    src/Benchmark.cpp include/Benchmark.hpp
    src/HelmetMaterials.cpp include/HelmetMaterials.hpp
    src/HelmetTextures.cpp include/HelmetTextures.hpp
    ../common/RenderStatsOverlay.cpp ../common/RenderStatsOverlay.hpp
    ../common/BoundsOverlay.cpp ../common/BoundsOverlay.hpp ../common/BoundsProjection.hpp
)
target_include_directories(stress PRIVATE ../common "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(stress PRIVATE STRESS_BUILD_TYPE="$<CONFIG>")

# Refresh the revision on each build, including after a commit without reconfiguration.
find_package(Git QUIET)
add_custom_target(stress-revision
    COMMAND "${CMAKE_COMMAND}" "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Revision.cmake"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/StressRevision.hpp"
    VERBATIM
)
add_dependencies(stress stress-revision)
