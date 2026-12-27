set(SRC_ROOT ${PROJECT_SOURCE_DIR}/Graphics)

set(SRC
    ${SRC_ROOT}/BoundsProjection.cpp
    ${SRC_ROOT}/FrustumCulling.cpp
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
    ${SRC_ROOT}/Vulkan/Queue.cpp
    ${SRC_ROOT}/Vulkan/Shaders.cpp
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
target_include_directories(runGraphicsUnitTests PRIVATE "${CMAKE_SOURCE_DIR}/samples/common")
target_compile_definitions(runGraphicsUnitTests PRIVATE LUG_TEST_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders/")
