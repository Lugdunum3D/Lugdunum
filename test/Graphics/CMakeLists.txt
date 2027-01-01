set(SRC_ROOT ${PROJECT_SOURCE_DIR}/Graphics)

# Standalone numerical oracle for the optional Materials validation campaign.
add_executable(lug-pbr-reference EXCLUDE_FROM_ALL MaterialsInspector/reference.cpp)
lug_add_compile_options(lug-pbr-reference)
if(MSVC)
    target_compile_options(lug-pbr-reference PRIVATE /fp:precise)
endif()

set(SRC
    ${SRC_ROOT}/Vulkan/BloomGraph.cpp
    ${SRC_ROOT}/BoundsProjection.cpp
    ${SRC_ROOT}/FrustumCulling.cpp
    ${SRC_ROOT}/PbrColorReference.cpp
    ${SRC_ROOT}/PbrColorReference.hpp
    ${SRC_ROOT}/PbrLightingReference.cpp
    ${SRC_ROOT}/PbrLightingReference.hpp
    ${SRC_ROOT}/PrimitiveBounds.cpp
    ${SRC_ROOT}/RenderScene.cpp
    ${SRC_ROOT}/SceneTest.hpp
    ${SRC_ROOT}/ShadowBenchmark.cpp
    ${SRC_ROOT}/ShadowCascade.cpp
    ${SRC_ROOT}/ShadowCascadeLayout.cpp
    ${SRC_ROOT}/ShadowFilter.cpp
    ${SRC_ROOT}/ShadowMapViewport.cpp
    ${SRC_ROOT}/WorldBounds.cpp
    ${SRC_ROOT}/Vulkan/GpuProfiler.cpp
    ${SRC_ROOT}/Vulkan/PipelineId.cpp
    ${SRC_ROOT}/Vulkan/Queue.cpp
    ${SRC_ROOT}/Vulkan/SwapchainConfig.cpp
    ${SRC_ROOT}/Vulkan/SwapchainStatus.cpp
    ${SRC_ROOT}/Vulkan/Shaders.cpp
    ${SRC_ROOT}/Vulkan/LightGrid.cpp
    ${SRC_ROOT}/Vulkan/ShadowData.cpp
)
source_group("src" FILES ${SRC})

set(SHADERS
    forward/shader.vert
    forward/shader.frag
)

lug_add_test(Graphics
             SOURCES ${SRC}
             SHADERS ${SHADERS}
             DEPENDS lug-system lug-graphics lug-core
)
target_include_directories(runGraphicsUnitTests PRIVATE "${CMAKE_SOURCE_DIR}/samples/common" "${CMAKE_SOURCE_DIR}/src")
target_compile_definitions(runGraphicsUnitTests PRIVATE LUG_TEST_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders/")

if(BUILD_SAMPLES)
    target_sources(runGraphicsUnitTests PRIVATE
        ${SRC_ROOT}/HelloReference.cpp
        ${CMAKE_SOURCE_DIR}/samples/common/LightingPreset.cpp
        ${SRC_ROOT}/MaterialSphere.cpp
        ${CMAKE_SOURCE_DIR}/samples/materials/src/SphereMesh.cpp
    )
    target_include_directories(runGraphicsUnitTests PRIVATE
        "${CMAKE_SOURCE_DIR}/samples/materials/include"
        "${CMAKE_SOURCE_DIR}/samples/hello/include")
endif()
