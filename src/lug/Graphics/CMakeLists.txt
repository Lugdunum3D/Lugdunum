set(INCROOT ${PROJECT_SOURCE_DIR}/include/lug/Graphics)
set(SRCROOT ${PROJECT_SOURCE_DIR}/src/lug/Graphics)

# all source files
set(SRC
    ${SRCROOT}/Graphics.cpp

    ${SRCROOT}/Loader.cpp
    ${SRCROOT}/Builder/Camera.cpp
    ${SRCROOT}/Builder/Light.cpp
    ${SRCROOT}/Builder/Material.cpp
    ${SRCROOT}/Builder/Mesh.cpp
    ${SRCROOT}/Builder/Scene.cpp
    ${SRCROOT}/Builder/SkyBox.cpp
    ${SRCROOT}/Builder/Texture.cpp

    ${SRCROOT}/Module.cpp
    ${SRCROOT}/Node.cpp
    ${SRCROOT}/GltfLoader.cpp
    ${SRCROOT}/Resource.cpp
    ${SRCROOT}/ResourceManager.cpp

    ${SRCROOT}/Render/Camera/Camera.cpp
    ${SRCROOT}/Render/Camera/Orthographic.cpp
    ${SRCROOT}/Render/Camera/Perspective.cpp

    ${SRCROOT}/Render/Light.cpp
    ${SRCROOT}/Render/Material.cpp
    ${SRCROOT}/Render/Mesh.cpp
    ${SRCROOT}/Render/RenderScene.cpp
    ${SRCROOT}/Render/ShadowCascade.cpp
    ${SRCROOT}/Render/SkyBox.cpp
    ${SRCROOT}/Render/Texture.cpp
    ${SRCROOT}/Render/View.cpp

    ${SRCROOT}/Renderer.cpp

    ${SRCROOT}/Scene/Node.cpp
    ${SRCROOT}/Scene/Scene.cpp

    ${SRCROOT}/Vulkan/API/Builder/Buffer.cpp
    ${SRCROOT}/Vulkan/API/Builder/CommandBuffer.cpp
    ${SRCROOT}/Vulkan/API/Builder/CommandPool.cpp
    ${SRCROOT}/Vulkan/API/Builder/DescriptorPool.cpp
    ${SRCROOT}/Vulkan/API/Builder/DescriptorSet.cpp
    ${SRCROOT}/Vulkan/API/Builder/DescriptorSetLayout.cpp
    ${SRCROOT}/Vulkan/API/Builder/Device.cpp
    ${SRCROOT}/Vulkan/API/Builder/DeviceMemory.cpp
    ${SRCROOT}/Vulkan/API/Builder/Fence.cpp
    ${SRCROOT}/Vulkan/API/Builder/Framebuffer.cpp
    ${SRCROOT}/Vulkan/API/Builder/GraphicsPipeline.cpp
    ${SRCROOT}/Vulkan/API/Builder/Image.cpp
    ${SRCROOT}/Vulkan/API/Builder/ImageView.cpp
    ${SRCROOT}/Vulkan/API/Builder/Instance.cpp
    ${SRCROOT}/Vulkan/API/Builder/PipelineLayout.cpp
    ${SRCROOT}/Vulkan/API/Builder/RenderPass.cpp
    ${SRCROOT}/Vulkan/API/Builder/Sampler.cpp
    ${SRCROOT}/Vulkan/API/Builder/Semaphore.cpp
    ${SRCROOT}/Vulkan/API/Builder/ShaderModule.cpp
    ${SRCROOT}/Vulkan/API/Builder/Surface.cpp
    ${SRCROOT}/Vulkan/API/Builder/Swapchain.cpp

    ${SRCROOT}/Vulkan/API/Buffer.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer/Buffer.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer/DescriptorSet.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer/Image.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer/Pipeline.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer/RenderPass.cpp
    ${SRCROOT}/Vulkan/API/CommandBuffer.cpp
    ${SRCROOT}/Vulkan/API/CommandPool.cpp
    ${SRCROOT}/Vulkan/API/DescriptorPool.cpp
    ${SRCROOT}/Vulkan/API/DescriptorSet.cpp
    ${SRCROOT}/Vulkan/API/DescriptorSetLayout.cpp
    ${SRCROOT}/Vulkan/API/Device.cpp
    ${SRCROOT}/Vulkan/API/DeviceMemory.cpp
    ${SRCROOT}/Vulkan/API/Fence.cpp
    ${SRCROOT}/Vulkan/API/Framebuffer.cpp
    ${SRCROOT}/Vulkan/API/ComputePipeline.cpp
    ${SRCROOT}/Vulkan/API/GraphicsPipeline.cpp
    ${SRCROOT}/Vulkan/API/Image.cpp
    ${SRCROOT}/Vulkan/API/ImageView.cpp
    ${SRCROOT}/Vulkan/API/Instance.cpp
    ${SRCROOT}/Vulkan/API/Loader.cpp
    ${SRCROOT}/Vulkan/API/PipelineLayout.cpp
    ${SRCROOT}/Vulkan/API/QueryPool.cpp
    ${SRCROOT}/Vulkan/API/Queue.cpp
    ${SRCROOT}/Vulkan/API/QueueFamily.cpp
    ${SRCROOT}/Vulkan/API/RTTI/Enum.cpp
    ${SRCROOT}/Vulkan/API/RenderPass.cpp
    ${SRCROOT}/Vulkan/API/Sampler.cpp
    ${SRCROOT}/Vulkan/API/Semaphore.cpp
    ${SRCROOT}/Vulkan/API/ShaderModule.cpp
    ${SRCROOT}/Vulkan/API/Surface.cpp
    ${SRCROOT}/Vulkan/API/Swapchain.cpp

    ${SRCROOT}/Vulkan/Builder/Material.cpp
    ${SRCROOT}/Vulkan/Builder/Mesh.cpp
    ${SRCROOT}/Vulkan/Builder/Texture.cpp
    ${SRCROOT}/Vulkan/Builder/SkyBox.cpp

    ${SRCROOT}/Vulkan/Render/BloomPass.cpp
    ${SRCROOT}/Vulkan/Render/HdrPass.cpp
    ${SRCROOT}/Vulkan/Render/TemporalUpscaler.cpp
    ${SRCROOT}/Vulkan/Render/TemporalUpscaler.hpp
    ${SRCROOT}/Vulkan/Render/ForwardTargets.cpp
    ${SRCROOT}/Vulkan/Render/ShadowMapPass.cpp
    ${SRCROOT}/Vulkan/Render/BufferPool/Bloom.cpp
    ${SRCROOT}/Vulkan/Render/BufferPool/Camera.cpp
    ${SRCROOT}/Vulkan/Render/BufferPool/Light.cpp
    ${SRCROOT}/Vulkan/Render/LightGrid.cpp
    ${SRCROOT}/Vulkan/Render/BufferPool/Material.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetAllocator.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/BloomSampler.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/Camera.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/GuiTexture.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/Light.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/Material.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/MaterialTextures.cpp
    ${SRCROOT}/Vulkan/Render/DescriptorSetCache/SkyBox.cpp
    ${SRCROOT}/Vulkan/Render/Material.cpp
    ${SRCROOT}/Vulkan/Render/SkyBox.cpp

    ${SRCROOT}/Vulkan/Gui.cpp
    ${SRCROOT}/Vulkan/GuiInput.cpp
    ${SRCROOT}/Vulkan/GuiTextures.cpp

    ${SRCROOT}/Vulkan/Render/Mesh.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/BrdfLut.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/IrradianceMap.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/Model.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/PrefilteredMap.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/ShaderBuilder.cpp
    ${SRCROOT}/Vulkan/Render/Pipeline/Skybox.cpp
    ${SRCROOT}/Vulkan/Render/GpuProfiler.cpp
    ${SRCROOT}/Vulkan/Render/Mipmaps.cpp
    ${SRCROOT}/Vulkan/Render/ImageReadback.cpp
    ${SRCROOT}/Vulkan/Render/ToneMappingCapture.cpp
    ${SRCROOT}/Vulkan/Render/Queue.cpp
    ${SRCROOT}/Vulkan/Render/Technique/Forward.cpp
    ${SRCROOT}/Vulkan/Render/Technique/Technique.cpp
    ${SRCROOT}/Vulkan/Render/SkyBox.cpp
    ${SRCROOT}/Vulkan/Render/Texture.cpp
    ${SRCROOT}/Vulkan/Render/View.cpp
    ${SRCROOT}/Vulkan/Render/Window.cpp

    ${SRCROOT}/Vulkan/Renderer.cpp
    ${SRCROOT}/Vulkan/Requirements/Core.hpp
    ${SRCROOT}/Vulkan/Requirements/Requirements.hpp
    ${SRCROOT}/Vulkan/Vulkan.cpp
)
source_group("src" FILES ${SRC})

# all header files
set(INC
    ${INCROOT}/Export.hpp
    ${INCROOT}/Graphics.hpp
    ${INCROOT}/Graphics.inl
    ${INCROOT}/Loader.hpp
    ${INCROOT}/GltfLoader.hpp
    ${INCROOT}/Resource.hpp
    ${INCROOT}/Resource.inl
    ${INCROOT}/ResourceManager.hpp
    ${INCROOT}/ResourceManager.inl

    ${INCROOT}/Builder/Camera.hpp
    ${INCROOT}/Builder/Camera.inl
    ${INCROOT}/Builder/Light.hpp
    ${INCROOT}/Builder/Light.inl
    ${INCROOT}/Builder/Material.hpp
    ${INCROOT}/Builder/Material.inl
    ${INCROOT}/Builder/Mesh.hpp
    ${INCROOT}/Builder/Mesh.inl
    ${INCROOT}/Builder/Scene.hpp
    ${INCROOT}/Builder/Scene.inl
    ${INCROOT}/Builder/Texture.hpp
    ${INCROOT}/Builder/Texture.inl
    ${INCROOT}/Builder/SkyBox.hpp
    ${INCROOT}/Builder/SkyBox.inl

    ${INCROOT}/Module.hpp
    ${INCROOT}/Module.inl
    ${INCROOT}/Node.hpp
    ${INCROOT}/Node.inl

    ${INCROOT}/Render/Camera/Camera.hpp
    ${INCROOT}/Render/Camera/Camera.inl
    ${INCROOT}/Render/Camera/Orthographic.hpp
    ${INCROOT}/Render/Camera/Orthographic.inl
    ${INCROOT}/Render/Camera/Perspective.hpp
    ${INCROOT}/Render/Camera/Perspective.inl

    ${INCROOT}/Render/DirtyObject.hpp
    ${INCROOT}/Render/DirtyObject.inl
    ${INCROOT}/Render/FrameScenes.hpp
    ${INCROOT}/Render/Light.hpp
    ${INCROOT}/Render/Light.inl
    ${INCROOT}/Render/Material.hpp
    ${INCROOT}/Render/Material.inl
    ${INCROOT}/Render/Mesh.hpp
    ${INCROOT}/Render/Mesh.inl
    ${INCROOT}/Render/RenderScene.hpp
    ${INCROOT}/Render/ShadowCascade.hpp
    ${INCROOT}/Render/ShadowMapStats.hpp
    ${INCROOT}/Render/SkyBox.hpp
    ${INCROOT}/Render/SkyBox.inl
    ${INCROOT}/Render/Target.hpp
    ${INCROOT}/Render/Target.inl
    ${INCROOT}/Render/Technique/Type.hpp
    ${INCROOT}/Render/Texture.hpp
    ${INCROOT}/Render/View.hpp
    ${INCROOT}/Render/View.inl
    ${INCROOT}/Render/Visibility.hpp
    ${INCROOT}/Render/Window.hpp

    ${INCROOT}/Renderer.hpp
    ${INCROOT}/Renderer.inl
    ${INCROOT}/FrameStatus.hpp
    ${INCROOT}/RenderStats.hpp

    ${INCROOT}/Scene/Node.hpp
    ${INCROOT}/Scene/Node.inl
    ${INCROOT}/Scene/Scene.hpp
    ${INCROOT}/Scene/Scene.inl

    ${INCROOT}/Vulkan/API/Builder/Buffer.hpp
    ${INCROOT}/Vulkan/API/Builder/Buffer.inl
    ${INCROOT}/Vulkan/API/Builder/CommandBuffer.hpp
    ${INCROOT}/Vulkan/API/Builder/CommandBuffer.inl
    ${INCROOT}/Vulkan/API/Builder/CommandPool.hpp
    ${INCROOT}/Vulkan/API/Builder/CommandPool.inl
    ${INCROOT}/Vulkan/API/Builder/DescriptorPool.hpp
    ${INCROOT}/Vulkan/API/Builder/DescriptorPool.inl
    ${INCROOT}/Vulkan/API/Builder/DescriptorSet.hpp
    ${INCROOT}/Vulkan/API/Builder/DescriptorSet.inl
    ${INCROOT}/Vulkan/API/Builder/DescriptorSetLayout.hpp
    ${INCROOT}/Vulkan/API/Builder/DescriptorSetLayout.inl
    ${INCROOT}/Vulkan/API/Builder/Device.hpp
    ${INCROOT}/Vulkan/API/Builder/Device.inl
    ${INCROOT}/Vulkan/API/Builder/DeviceMemory.hpp
    ${INCROOT}/Vulkan/API/Builder/DeviceMemory.inl
    ${INCROOT}/Vulkan/API/Builder/Fence.hpp
    ${INCROOT}/Vulkan/API/Builder/Fence.inl
    ${INCROOT}/Vulkan/API/Builder/Framebuffer.hpp
    ${INCROOT}/Vulkan/API/Builder/Framebuffer.inl
    ${INCROOT}/Vulkan/API/Builder/GraphicsPipeline.hpp
    ${INCROOT}/Vulkan/API/Builder/GraphicsPipeline.inl
    ${INCROOT}/Vulkan/API/Builder/Image.hpp
    ${INCROOT}/Vulkan/API/Builder/Image.inl
    ${INCROOT}/Vulkan/API/Builder/ImageView.hpp
    ${INCROOT}/Vulkan/API/Builder/ImageView.inl
    ${INCROOT}/Vulkan/API/Builder/Instance.hpp
    ${INCROOT}/Vulkan/API/Builder/Instance.inl
    ${INCROOT}/Vulkan/API/Builder/PipelineLayout.hpp
    ${INCROOT}/Vulkan/API/Builder/PipelineLayout.inl
    ${INCROOT}/Vulkan/API/Builder/RenderPass.hpp
    ${INCROOT}/Vulkan/API/Builder/Sampler.hpp
    ${INCROOT}/Vulkan/API/Builder/Sampler.inl
    ${INCROOT}/Vulkan/API/Builder/Semaphore.hpp
    ${INCROOT}/Vulkan/API/Builder/ShaderModule.hpp
    ${INCROOT}/Vulkan/API/Builder/Surface.hpp
    ${INCROOT}/Vulkan/API/Builder/Surface.inl
    ${INCROOT}/Vulkan/API/Builder/Swapchain.hpp
    ${INCROOT}/Vulkan/API/Builder/Swapchain.inl

    ${INCROOT}/Vulkan/API/Buffer.hpp
    ${INCROOT}/Vulkan/API/Buffer.inl
    ${INCROOT}/Vulkan/API/CommandBuffer/Buffer.inl
    ${INCROOT}/Vulkan/API/CommandBuffer/DescriptorSet.inl
    ${INCROOT}/Vulkan/API/CommandBuffer/Image.inl
    ${INCROOT}/Vulkan/API/CommandBuffer/Pipeline.inl
    ${INCROOT}/Vulkan/API/CommandBuffer/RenderPass.inl
    ${INCROOT}/Vulkan/API/CommandBuffer.hpp
    ${INCROOT}/Vulkan/API/CommandPool.hpp
    ${INCROOT}/Vulkan/API/CommandPool.inl
    ${INCROOT}/Vulkan/API/DescriptorPool.hpp
    ${INCROOT}/Vulkan/API/DescriptorSet.hpp
    ${INCROOT}/Vulkan/API/DescriptorSetLayout.hpp
    ${INCROOT}/Vulkan/API/DescriptorSetLayout.inl
    ${INCROOT}/Vulkan/API/Device.hpp
    ${INCROOT}/Vulkan/API/Device.inl
    ${INCROOT}/Vulkan/API/DeviceMemory.hpp
    ${INCROOT}/Vulkan/API/DeviceMemory.inl
    ${INCROOT}/Vulkan/API/Fence.hpp
    ${INCROOT}/Vulkan/API/Fence.inl
    ${INCROOT}/Vulkan/API/Framebuffer.hpp
    ${INCROOT}/Vulkan/API/ComputePipeline.hpp
    ${INCROOT}/Vulkan/API/GraphicsPipeline.hpp
    ${INCROOT}/Vulkan/API/Image.hpp
    ${INCROOT}/Vulkan/API/Image.inl
    ${INCROOT}/Vulkan/API/ImageView.hpp
    ${INCROOT}/Vulkan/API/ImageView.inl
    ${INCROOT}/Vulkan/API/Instance.hpp
    ${INCROOT}/Vulkan/API/Instance.inl
    ${INCROOT}/Vulkan/API/Loader.hpp
    ${INCROOT}/Vulkan/API/PipelineLayout.hpp
    ${INCROOT}/Vulkan/API/PipelineLayout.inl
    ${INCROOT}/Vulkan/API/QueryPool.hpp
    ${INCROOT}/Vulkan/API/Queue.hpp
    ${INCROOT}/Vulkan/API/QueueFamily.hpp
    ${INCROOT}/Vulkan/API/QueueFamily.inl
    ${INCROOT}/Vulkan/API/RTTI/Enum.hpp
    ${INCROOT}/Vulkan/API/RenderPass.hpp
    ${INCROOT}/Vulkan/API/Sampler.hpp
    ${INCROOT}/Vulkan/API/Semaphore.hpp
    ${INCROOT}/Vulkan/API/ShaderModule.hpp
    ${INCROOT}/Vulkan/API/Surface.hpp
    ${INCROOT}/Vulkan/API/Swapchain.hpp
    ${INCROOT}/Vulkan/API/Swapchain.inl

    ${INCROOT}/Vulkan/Builder/Material.hpp
    ${INCROOT}/Vulkan/Builder/Mesh.hpp
    ${INCROOT}/Vulkan/Builder/SkyBox.hpp
    ${INCROOT}/Vulkan/Builder/Texture.hpp

    ${INCROOT}/Vulkan/Render/BloomPass.hpp
    ${INCROOT}/Vulkan/Render/HdrPass.hpp
    ${INCROOT}/Vulkan/Render/ForwardTargets.hpp
    ${INCROOT}/Vulkan/Render/RenderResolution.hpp
    ${INCROOT}/Vulkan/Render/TemporalJitter.hpp
    ${INCROOT}/Vulkan/Render/ShadowMapPass.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/BufferPool.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/BufferPool.inl
    ${INCROOT}/Vulkan/Render/BufferPool/Bloom.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/Camera.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/Chunk.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/Chunk.inl
    ${INCROOT}/Vulkan/Render/BufferPool/Light.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/LightData.hpp
    ${INCROOT}/Vulkan/Render/LightGrid.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/Material.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/SubBuffer.hpp
    ${INCROOT}/Vulkan/Render/BufferPool/SubBuffer.inl
    ${INCROOT}/Vulkan/Render/DescriptorSetAllocator.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/BloomSampler.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/Camera.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/DescriptorSet.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/DescriptorSet.inl
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/DescriptorSetCache.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/GuiTexture.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/Light.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/Material.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/MaterialTextures.hpp
    ${INCROOT}/Vulkan/Render/DescriptorSetCache/SkyBox.hpp
    ${INCROOT}/Vulkan/Render/Material.hpp
    ${INCROOT}/Vulkan/Render/SkyBox.hpp

    ${INCROOT}/Vulkan/Gui.hpp

    ${INCROOT}/Vulkan/Render/Mesh.hpp
    ${INCROOT}/Vulkan/Render/Mesh.inl
    ${INCROOT}/Vulkan/Render/Pipeline.hpp
    ${INCROOT}/Vulkan/Render/Pipeline.inl
    ${INCROOT}/Vulkan/Render/PipelineId.hpp
    ${INCROOT}/Vulkan/Render/GpuProfiler.hpp
    ${INCROOT}/Vulkan/Render/SwapchainChanges.hpp
    ${INCROOT}/Vulkan/Render/SwapchainConfig.hpp
    ${INCROOT}/Vulkan/Render/SwapchainStatus.hpp
    ${INCROOT}/Vulkan/Render/ImageReadback.hpp
    ${INCROOT}/Vulkan/Render/ToneMappingCapture.hpp
    ${INCROOT}/Vulkan/Render/Queue.hpp
    ${INCROOT}/Vulkan/Render/Technique/Forward.hpp
    ${INCROOT}/Vulkan/Render/Technique/MotionHistory.hpp
    ${INCROOT}/Vulkan/Render/Technique/Technique.hpp
    ${INCROOT}/Vulkan/Render/Texture.hpp
    ${INCROOT}/Vulkan/Render/Texture.inl
    ${INCROOT}/Vulkan/Render/View.hpp
    ${INCROOT}/Vulkan/Render/View.inl
    ${INCROOT}/Vulkan/Render/Window.hpp
    ${INCROOT}/Vulkan/Render/Window.inl

    ${INCROOT}/Vulkan/Renderer.hpp
    ${INCROOT}/Vulkan/Renderer.inl
    ${INCROOT}/Vulkan/Vulkan.hpp
)
source_group("inc" FILES ${INC})

# Dependencies
find_package(GLTF2-Loader REQUIRED)
find_package(Threads REQUIRED)

# Dear ImGui
set(IMGUI_DIR "${LUG_THIRDPARTY_DIR}/imgui")
set(IMGUI_FREETYPE_DIR "${IMGUI_DIR}/misc/freetype")
if(NOT EXISTS "${IMGUI_DIR}/imgui.h")
    message(FATAL_ERROR "Missing Dear ImGui. See step 2 in README.md.")
endif()
file(STRINGS "${IMGUI_DIR}/imgui.h" IMGUI_VERSION_LINE REGEX "^#define IMGUI_VERSION_NUM +[0-9]+")
if(NOT IMGUI_VERSION_LINE MATCHES " +19310$")
    message(FATAL_ERROR "Expected Dear ImGui v1.93.1. Run git -C thirdparty/imgui switch --detach v1.93.1")
endif()

set(IMGUI_SOURCE_FILES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_demo.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_FREETYPE_DIR}/imgui_freetype.cpp"
)

if(LUG_COMPILER_GCC)
    set_source_files_properties(${IMGUI_SOURCE_FILES}
        PROPERTIES COMPILE_FLAGS -Wno-error=maybe-uninitialized)
endif()

# Define the target
lug_add_library(lug-graphics
    SOURCES
        ${SRC}
        ${INC}
        ${IMGUI_SOURCE_FILES}
    DEPENDS
        lug-window
        lug-system
        lug-math
    EXTERNAL_LIBS
        ${GLTF2-LOADER_LIBRARY}
        Vulkan::Headers
        unofficial::shaderc::shaderc
        Freetype::Freetype
        Threads::Threads
)

target_include_directories(lug-graphics
    PUBLIC
        "${GLTF2-LOADER_INCLUDE_DIR}"
        "${IMGUI_DIR}"
    PRIVATE
        "${IMGUI_FREETYPE_DIR}"
)

target_compile_definitions(lug-graphics PUBLIC IMGUI_ENABLE_FREETYPE IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

# Export ImGui symbols from lug-graphics on Windows
if(WIN32 AND BUILD_SHARED_LIBS)
    target_compile_definitions(lug-graphics
        PRIVATE
            "IMGUI_API=__declspec(dllexport)"
        INTERFACE
            "IMGUI_API=__declspec(dllimport)"
    )
endif()
