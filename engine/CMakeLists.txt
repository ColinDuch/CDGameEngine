add_library(engine STATIC
    src/core/Window.cpp
    src/core/Application.cpp
    src/core/Localization.cpp
    src/core/InputMap.cpp
    src/core/ApplicationUI.cpp
    src/core/ApplicationSettings.cpp
    src/core/ApplicationInspector.cpp
    src/core/ApplicationAnimationUI.cpp
    src/core/ApplicationHud.cpp
    src/core/ApplicationTerrainUI.cpp
    src/core/ApplicationEditor.cpp
    src/core/ApplicationCamera.cpp
    src/core/ApplicationViewport.cpp
    src/core/ApplicationOverlays.cpp
    src/core/ApplicationScene.cpp
    src/core/ApplicationPlay.cpp
    src/core/ApplicationPrefs.cpp
    src/core/ApplicationFiles.cpp
    src/core/ApplicationPrefabs.cpp
    src/core/ApplicationScriptEditor.cpp
    src/core/ApplicationStateMachine.cpp
    src/core/GameInput.cpp
    src/core/ApplicationGameInput.cpp
    src/core/EditorPresets.cpp
    src/core/ProjectFiles.cpp
    src/core/ApplicationTests.cpp

    src/audio/AudioSystem.cpp

    src/ui/ImGuiLayer.cpp
    src/ui/EditorTheme.cpp
    src/ui/ThemeFile.cpp

    src/script/ScriptEngine.cpp
    src/script/ScriptApiList.cpp

    src/physics/PhysicsWorld.cpp

    src/renderer/VulkanInstance.cpp
    src/renderer/Surface.cpp
    src/renderer/VulkanDevice.cpp
    src/renderer/Swapchain.cpp
    src/renderer/RenderPass.cpp
    src/renderer/Pipeline.cpp
    src/renderer/Framebuffer.cpp
    src/renderer/CommandPool.cpp
    src/renderer/CommandBuffer.cpp
    src/renderer/SyncObjects.cpp
    src/renderer/VertexBuffer.cpp
    src/renderer/UniformBuffer.cpp
    src/renderer/DescriptorSet.cpp
    src/renderer/IndexBuffer.cpp
    src/renderer/BufferUtils.cpp
    src/renderer/Model.cpp
    src/renderer/Texture.cpp
    src/renderer/DepthResources.cpp
    src/renderer/CommandUtils.cpp
    src/renderer/Camera.cpp
    src/renderer/SceneObject.cpp
    src/renderer/MaterialAsset.cpp
    src/renderer/ShadowMap.cpp
    src/renderer/Mesh.cpp
    src/renderer/DescriptorSetLayout.cpp
    src/renderer/DescriptorPool.cpp
    src/renderer/Terrain.cpp
    src/renderer/EnvironmentMap.cpp
    src/renderer/SkyRenderer.cpp
    src/renderer/MeshCache.cpp
    src/renderer/TextureCache.cpp
    src/renderer/BoneBuffer.cpp
    src/renderer/Animation.cpp
    src/renderer/AnimStateMachine.cpp

    src/scene/Base64.cpp
    src/scene/JsonWriter.cpp
    src/scene/GltfExporter.cpp
    src/scene/JsonParser.cpp
    src/scene/SceneSerializer.cpp
    src/scene/AnimStateMachineSerializer.cpp
)

target_include_directories(engine
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(engine
    PUBLIC Vulkan::Vulkan glfw glm::glm imgui
)

target_include_directories(engine PUBLIC ${LUA_INCLUDE_DIR})
target_link_libraries(engine PUBLIC ${LUA_LIBRARIES})
target_link_libraries(engine PRIVATE Jolt)    # seul le moteur voit Jolt, pas le jeu

# miniaudio : seul AudioSystem.cpp l'inclut. dl : il charge le pilote son (PipeWire, PulseAudio, ALSA) a l'execution
target_include_directories(engine PRIVATE ${miniaudio_SOURCE_DIR})
target_link_libraries(engine PRIVATE ${CMAKE_DL_LIBS})

target_compile_features(engine PUBLIC cxx_std_20)

# en-tête précompilés : biblio analysé une seule fois 
#seulement pour le moteur donc privé
target_precompile_headers(engine PRIVATE src/pch.hpp)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(engine PRIVATE
        -Wunused-variable          # une variable declaree et jamais lue
        -Wunused-but-set-variable  # ecrite mais jamais relue -> le cas du 'key'
        -Wunused-function
        -Wreturn-type              # fonction qui oublie de retourner
        -Wparentheses              # priorites douteuses, ternaires suspectes
        -Wmisleading-indentation   # un if sans accolades qui ment sur sa portee
    )
    # miniaudio est du code externe : on ne veut pas ses avertissements
    set_source_files_properties(src/audio/AudioSystem.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()