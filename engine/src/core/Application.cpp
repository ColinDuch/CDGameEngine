#include <engine/core/Application.hpp>
#include <engine/core/Config.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/ScriptTab.hpp>
#include <engine/core/MathUtils.hpp>

#include <engine/renderer/UniformBufferObject.hpp>
#include <engine/renderer/GridGeometry.hpp>
#include <engine/renderer/TextureCache.hpp>
#include <engine/renderer/Frustum.hpp>

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <chrono>
#include <ImGuiFileDialog.h>
#include <ImGuizmo.h>
#include <imgui.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdio>
#include <algorithm>
#include <functional>
#include <cstdlib>
#include <thread>

Application::Application() {
    initWindow();
    initVulkanCore();
    initSwapchainResources();
    initRenderResources();
    initScene();
    initCommandsAndSync();
}

Application::~Application() {
    vkDeviceWaitIdle(vulkanDevice->getHandle());
    // Avant ImGui qui les enregistres
    clearUiImages(hudImages);
    clearUiImages(editorIcons);

    if (materialLayout != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(vulkanDevice->getHandle(), materialLayout, nullptr);
        materialLayout = VK_NULL_HANDLE;
    }

    bonePool.clear();
    if (boneLayout) vkDestroyDescriptorSetLayout(vulkanDevice->getHandle(), boneLayout, nullptr);

}

void Application::run() {
    loadPrefs();
    // pas de projet demandé : on rouvre le dernier, si l'option est cochée
    if (startupProject.empty() && reopenLastProject && !recentProjects.empty()) startupProject = recentProjects.front();
    // Projet passé en argument : on l'ouvre directement.
    if (!startupProject.empty()) {
        namespace fs = std::filesystem;
        fs::path p(startupProject);
        if (fs::exists(p / "scene.json")) {
            currentProjectDir = fs::absolute(p).string();
            loadScene();
        } else {
            sceneMessage = Lang::fmt("Invalid project (scene.json not found): %s", startupProject.c_str());
        }
    }

    while (!quitting) {
        const auto frameStart = std::chrono::steady_clock::now();
        window->pollEvents();

        input.update(window->getHandle());
        gameInput.update(window->getHandle(), input.gamepadState());

        // Demande de fermeture (croix ou Échap) : on l'annule et on demande confirmation.
        if (window->shouldClose() || window->shouldExit()) {
            window->cancelClose();
            askQuit = true;
        }

        drawFrame();

        // plafond d'images : en avance sur le ryhtme voulu, on dort jusqu'à l'heure de l'image suivante
        if (fpsCap > 0) {
            const std::chrono::duration<double> frameBudget(1.0 / fpsCap);  // en secondes
            std::this_thread::sleep_until(frameStart
                + std::chrono::duration_cast<std::chrono::steady_clock::duration>(frameBudget));
        }
    }
    // panneaux ouverts, vitesse de vol... : on garde aussi ce qui à chnagé hors de la page
    savePrefs();
}

void Application::initWindow() {
    window = std::make_unique<Window>(Config::WindowWidth, Config::WindowHeight, Config::WindowTitle);
    input.resetDefaults();      // GLFW démarré : les raccourcis peuvent lire la dispositions du clavier
    camera = std::make_unique<Camera>(glm::vec3(2.0f, 2.0f, 2.0f));
}

// la valeur d'une seule ligne "cle=valeur" de preferences.txt, "" si absente
static std::string readPrefLine(const std::string& key) {
    std::ifstream f("preferences.txt");
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind(key, 0) == 0) return line.substr(key.size());
    }
    return "";
}

void Application::initVulkanCore() {
    auto requiredExtensions = Window::getRequiredVulkanExtensions();
    vulkanInstance = std::make_unique<VulkanInstance>(requiredExtensions);

    surface = std::make_unique<Surface>(vulkanInstance->getHandle(), window->getHandle());

    // le GPU voulu : la variable CDGE_GPU (un test ponctuel), sinon le choix de Parametres.
    // loadPrefs() ne tourne qu'au debut de run(), trop tard : on lit cette seule ligne ici
    gpuPreference = readPrefLine("gpu=");
    const char* gpuEnv = std::getenv("CDGE_GPU");
    gpuAtStartup = gpuEnv ? gpuEnv : gpuPreference;
    vulkanDevice = std::make_unique<VulkanDevice>(vulkanInstance->getHandle(), surface->getHandle(), gpuAtStartup);
    vulkanContext.physicalDevice = vulkanDevice->getPhysicalDevice();
    vulkanContext.device = vulkanDevice->getHandle();
    vulkanContext.graphicsQueue = vulkanDevice->getGraphicsQueue();

    // filtrage anisotrope : lu ici pour la même raison que le GPU (les textures se créent avant loadPrefs).
    // Borné par la carte ; une valeur illisible donne 0, ramené à 1 = désactivé
    const std::string aniso = readPrefLine("anisotropy=");
    if (!aniso.empty()) anisotropy = std::atoi(aniso.c_str());
    anisotropyAtStartup = anisotropy;
    vulkanContext.anisotropy = std::clamp(static_cast<float>(anisotropy), 1.0f, vulkanDevice->getMaxAnisotropy());
}



void Application::initSwapchainResources() {
    swapchain = std::make_unique<Swapchain>(
        vulkanDevice->getPhysicalDevice(), vulkanDevice->getHandle(),
        surface->getHandle(), window->getHandle(), vulkanDevice->getQueueFamilyIndices()
    );

    depthResources = std::make_unique<DepthResources>(
        vulkanContext, swapchain->getExtent()
    );

    renderPass = std::make_unique<RenderPass>(
        vulkanDevice->getHandle(), swapchain->getImageFormat(), depthResources->getFormat()
    );
}

void Application::initRenderResources() {
    uniformBuffer = std::make_unique<UniformBuffer>(vulkanContext);

    commandPool = std::make_unique<CommandPool>(
        vulkanDevice->getHandle(), vulkanDevice->getQueueFamilyIndices().graphicsFamily.value()
    );

    vulkanContext.commandPool = commandPool->getHandle();

    imguiLayer = std::make_unique<ImGuiLayer>(
        window->getHandle(), vulkanInstance->getHandle(), vulkanDevice->getPhysicalDevice(),
        vulkanDevice->getHandle(), vulkanDevice->getQueueFamilyIndices().graphicsFamily.value(),
        vulkanDevice->getGraphicsQueue(), renderPass->getHandle(),
        static_cast<uint32_t>(swapchain->getImageViews().size()), commandPool->getHandle()
    );

    descriptorSetLayout = std::make_unique<DescriptorSetLayout>(vulkanDevice->getHandle());
    descriptorPool = std::make_unique<DescriptorPool>(vulkanDevice->getHandle(), Config::DescriptorPoolCapacity);
    environment = std::make_unique<EnvironmentMap>(vulkanContext, descriptorPool->getHandle());
    shadowMap = std::make_unique<ShadowMap>(vulkanContext, ShadowMap::DEFAULT_SIZE);
    environment->setShadowMap(shadowMap->getImageView(), shadowMap->getSampler());

    // Matériaux : le layout doit exister AVANT la création des pipelines.
    materialLayout = MaterialAsset::createLayout(vulkanDevice->getHandle());
    defaultMaterial = std::make_unique<MaterialAsset>(
        vulkanContext, descriptorPool->getHandle(), materialLayout, "Default");

    skyRenderer = std::make_unique<SkyRenderer>(
        vulkanDevice->getHandle(), renderPass->getHandle(), environment->getLayout());

    boneLayout = BoneBuffer::createLayout(vulkanDevice->getHandle());
    shadowMap->createSkinnedPipeline(boneLayout);

    pipeline = std::make_unique<Pipeline>(
        vulkanDevice->getHandle(), renderPass->getHandle(),
        swapchain->getExtent(), descriptorSetLayout->getHandle(),
        environment->getLayout(), materialLayout
    );

    transparentPipeline = std::make_unique<Pipeline>(
        vulkanDevice->getHandle(), renderPass->getHandle(),
        swapchain->getExtent(), descriptorSetLayout->getHandle(),
        environment->getLayout(), materialLayout,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        "shaders/vert.spv", "shaders/frag.spv",
        1, true
    );

    skinnedPipeline = std::make_unique<Pipeline>(
        vulkanDevice->getHandle(), renderPass->getHandle(), swapchain->getExtent(),
        descriptorSetLayout->getHandle(),
        environment->getLayout(),
        materialLayout,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        "shaders/skinned_vert.spv", "shaders/frag.spv",
        1,
        false,
        boneLayout
    );

    auto gridVerts = generateGridVertices(10, 1.0f);
    gridVertexCount = static_cast<uint32_t>(gridVerts.size());
    gridVertexBuffer = std::make_unique<VertexBuffer>(vulkanContext, gridVerts);

    gridPipeline = std::make_unique<Pipeline>(
        vulkanDevice->getHandle(), renderPass->getHandle(), swapchain->getExtent(),
        descriptorSetLayout->getHandle(),
        environment->getLayout(), materialLayout,
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST
    );

    terrain = std::make_unique<Terrain>(
        vulkanContext,
        descriptorPool->getHandle(), uniformBuffer->getHandle(),
        terrainResX, terrainResY, terrainSizeX, terrainSizeY
    );

    // Pipeline du terrain : set 0 = UBO (getUniformLayout), set 1 = environnement + ombre,
    // sets 2 à 5 = les 4 matéraiux des couches (d'où les 4 en dernier argument).
    terrainPipeline = std::make_unique<Pipeline>(
        vulkanDevice->getHandle(), renderPass->getHandle(), swapchain->getExtent(),
        terrain->getUniformLayout(), environment->getLayout(),
        materialLayout,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        "shaders/terrain_vert.spv", "shaders/terrain_frag.spv",
        4);

    // Descriptor set dédié à la grille : UBO (binding 0) + textures bidon.
    // Jamais échatillonnées (le mode Grid sort avant), mais Vulkan veut des textures valides.
    // On réutilise celles du cache, partagées avec les meshes.
    gridDummyTexture = TextureCache::getChecker(vulkanContext);
    gridDummyNormal  = TextureCache::getFlatNormal(vulkanContext);
    gridDescriptorSet = std::make_unique<DescriptorSet>(
        vulkanDevice->getHandle(), descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
        uniformBuffer->getHandle(),
        gridDummyTexture->getImageView(), gridDummyTexture->getSampler(),
        gridDummyNormal->getImageView(), gridDummyNormal->getSampler()
    );

    framebuffer = std::make_unique<Framebuffer>(
        vulkanDevice->getHandle(), renderPass->getHandle(),
        swapchain->getImageViews(), depthResources->getImageView(), swapchain->getExtent()
    );
}

void Application::loadBuiltinMeshes() {

    // --- Primitives de blockout : damier gris, disponibles dès le démarrage. ---
    struct PrimitiveDef { const char* file; const char* name; };
    static const PrimitiveDef kPrimitives[] = {
        { "assets/models/Primitive_Cube.fbx",     "Cube" },
        { "assets/models/Primitive_Sphere.fbx",   "Sphere" },
        { "assets/models/Primitive_Cylinder.fbx", "Cylinder" },
        { "assets/models/Primitive_Cone.fbx",     "Cone" },
        { "assets/models/Primitive_Pyramid.fbx",  "Pyramid" },
        { "assets/models/Primitive_Slope.fbx",    "Slope" },
        { "assets/models/Primitive_Plane.fbx",    "Plane" },
        { "assets/models/Primitive_Capsule.fbx",  "Capsule" },
    };
    const std::string kBlockoutTex = TextureCache::BLOCKOUT;    // damier généré : cases de 0.5 m

    for (const auto& p : kPrimitives) {
        try {
            auto mesh = std::make_shared<Mesh>(
                vulkanContext, p.file, kBlockoutTex,
                descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
                uniformBuffer->getHandle()
            );
            mesh->setBuiltinName(p.name);
            availableMeshes.push_back(mesh);
            meshNames.push_back(p.name);
        } catch (const std::exception& e) {
            std::cerr << "Primitive ignoree : " << p.file << " (" << e.what() << ")" << std::endl;
        }
    }

    for (size_t i= 0; i < availableMeshes.size(); ++i) {
        std::cout <<"[lib] " <<i << " : "
            << (i < meshNames.size() ? meshNames[i] : std::string("<NO NAME"))
            << (availableMeshes[i]->isSkinned() ? "   [skinne]" : "") << std::endl;
    }
    std::cout <<"[lib] " <<availableMeshes.size() << " meshes / " << meshNames.size() << " names" << std::endl;
    builtinMeshCount = availableMeshes.size();

}

void Application::initScene() {

    loadBuiltinMeshes();

    // Un objet au centre pour ne pas démarrer sur une scène vide.
    if (!availableMeshes.empty()) {
        auto obj = std::make_shared<SceneObject>(availableMeshes[0]);
        obj->position = glm::vec3(0.0f);
        obj->meshIndex = 0;
        obj->id = newObjectId();
        obj->name = meshNames[0];
        sceneObjects.push_back(obj);
    }

    scripts = std::make_unique<ScriptEngine>(sceneObjects);
    scripts->setWindow(window->getHandle());
    scripts->setGameInput(&gameInput);
    scripts->setPhysics(&physics);
    audio = std::make_unique<AudioSystem>();
    scripts->setAudio(audio.get());
    scripts->setCamera(camera.get());
    scripts->setGameCamera(&gameCamera, &gameCamYaw);
    scripts->setPlayControl(&timeScale, &stopRequested, [this](bool visible) {
        window->setCursorLocked(!visible);
    });
    scripts->setSpawner([this](const std::string& name, const glm::vec3& position) {
        return spawnPrefab(name, position);
    });

    orbitDistance = glm::length(camera->getPosition() - orbitTarget);

    {
        std::vector<Vertex> sv;
        std::vector<uint32_t> si;
        generateSphere(sv, si, 64, 32, 1.0f);
        previewIndexCount = static_cast<uint32_t>(si.size());
        previewSphere = std::make_shared<Mesh>(
            vulkanContext, sv, si, std::string{}, std::string{},
            descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
            uniformBuffer->getHandle());
    }
}

void Application::initCommandsAndSync() {
    commandBuffer = std::make_unique<CommandBuffer>(
        vulkanDevice->getHandle(), commandPool->getHandle(),
        renderPass->getHandle(), pipeline->getHandle(),
        framebuffer->getHandles(), swapchain->getExtent(),
        pipeline->getLayout(),
        sceneObjects
    );

    commandBuffer->setMaterials({}, defaultMaterial->getSet());
    commandBuffer->setTransparentPipeline(transparentPipeline->getHandle());

    commandBuffer->setTerrainPipeline(
        terrainPipeline->getHandle(), terrainPipeline->getLayout());

    commandBuffer->setTerrain(
        terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
        terrain->getIndexCount(), terrain->getUniformSet(),terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount());
    
    commandBuffer->setEnvironment(environment->getSet());
    commandBuffer->setSky(skyRenderer.get(), showSky);

    commandBuffer->setGrid(
        gridPipeline->getHandle(),
        gridVertexBuffer->getHandle(),
        gridVertexCount,
        gridDescriptorSet->getHandle()
    );

    syncObjects = std::make_unique<SyncObjects>(
        vulkanDevice->getHandle(), static_cast<uint32_t>(swapchain->getImageViews().size())
    );

}

float Application::calculateDeltaTime() {
    static auto lastFrameTime = std::chrono::high_resolution_clock::now();
    auto currentFrameTime = std::chrono::high_resolution_clock::now();
    float deltaTime = std::chrono::duration<float>(currentFrameTime - lastFrameTime).count();
    lastFrameTime = currentFrameTime;
    return deltaTime;
}

void Application::updateUniformBuffer() {
    UniformBufferObject ubo{};
    ubo.view = camera->getViewMatrix();

    VkExtent2D extent = swapchain->getExtent();
    ubo.proj = glm::perspective(glm::radians(camera->getFov()), extent.width / (float)extent.height, cameraNear, cameraFar);
    ubo.proj[1][1] *= -1;

    projectionMatrix = ubo.proj;

    ubo.lightDirection = Math::safeNormalize(lightDirection, Math::DOWN);
    ubo.lightColor = lightColor;
    ubo.lightIntensity = lightIntensity;
    ubo.ambientStrength = ambientStrength;
    ubo.cameraPosition = camera->getPosition();
    ubo.shininess = shininess;
    ubo.exposure = exposure;
    ubo.lightSpace = lightSpaceMatrix;
    // Aucune passe d'ombre n'est enregistrée en aperçu de matériau : la shadow map
    // contient encore la scène. On projette hors de sa zone pour que
    // shadowFactor() renvoie 1.0 partout.
    if (editorMode == EditorMode::Material) {
        ubo.lightSpace = glm::translate(glm::mat4(1.0f), glm::vec3(1.0e6f));
    }
    ubo.shadowStrength = shadowStrength;

    // en aperçu de matériaux, pas de source de lumières : la boule de matériaux n'est pas dans la scène 
    if (editorMode != EditorMode::Material) {
        const std::vector<GpuLight> lamps = nearestLamps();
        ubo.lightCount = static_cast<int>(lamps.size());
        std::copy(lamps.begin(), lamps.end(), ubo.lights);
    }

    uniformBuffer->update(ubo);
}

std::vector<GpuLight> Application::nearestLamps() const {
    std::vector<GpuLight> lamps;
    for (const auto& o : sceneObjects) {
        const LightSource& l = o->light;
        if (l.empty() || !l.on || !o->active) continue;
        // wolrdMatrix[3] : sa place dans le monde, même si elle est accrochée à un autre obj
        lamps.push_back({ glm::vec4(glm::vec3(o->getModelMatrix()[3]), l.range), glm::vec4(l.color, l.intensity) });
    }

    const glm::vec3 eye = camera->getPosition();
    const auto distance = [&](const GpuLight& l) { return glm::length(glm::vec3(l.positionRange) - eye); };
    std::sort(lamps.begin(), lamps.end(), [&](const auto& a, const auto& b) { return distance(a) < distance(b); });
    if (lamps.size() > MAX_LIGHTS) lamps.resize(MAX_LIGHTS);        // les plus loins sont laissé de coté sinon ça boufferais trop de ressources 
    return lamps;
}

void Application::regenerateGrid() {
    auto gridVerts = generateGridVertices(gridHalfSize, gridStep);
    gridVertexCount = static_cast<uint32_t>(gridVerts.size());

    vkDeviceWaitIdle(vulkanDevice->getHandle());
    gridVertexBuffer = std::make_unique<VertexBuffer>(vulkanContext, gridVerts);

    commandBuffer->setGrid(
        gridPipeline->getHandle(),
        gridVertexBuffer->getHandle(),
        gridVertexCount,
        gridDescriptorSet->getHandle()
    );
}
void Application::drawFrame() {
    float deltaTime = calculateDeltaTime();

    profiler.begin();
    
    updateCamera(deltaTime);

    profiler.mark(FrameProfiler::Input);

    const float gameDt = isPlaying ? deltaTime * timeScale : deltaTime;     // le temps du jeu, 0 en pause
    if (isPlaying) updateGameplay(gameDt);
    if (isPlaying && stopRequested) stopPlay();     // Engine.quit : après les scripts, jamais pendant
    audio->update();        // libère les sons terminés
    // pause, relenti ou accéléré : les sons suivent le temps du jeu, slon les réglages
    audio->setGameTime(isPlaying ? timeScale : 1.0f, gameAudio);

    profiler.mark(FrameProfiler::Scripts);

    if (isPlaying) {
        physics.step(gameDt);       // après les scripts, avant les animations
        // les objets suivent leur corps physique
        for (auto& o : sceneObjects) physics.getTransform(o->id, o->position, o->orientation);
        updateGameCamera(deltaTime); // après la physique : elle suit la position finale
        scripts->updateSounds(deltaTime);     // les sons accroché suivent leurs objet
    }

    // l'oreille, une fois la caméra à sa place définitive pour cette image. Elle regarde toujours
    // comme la caméra : un son à gauche de l'écran s'entend à gauche, même posée sur la cible
    // en Play, sa vitesse donne l'effet Doppler ; hors Play, la caméra de l'éditeur (souvent rapide,
    // en vol libre) est considérée immobile : l'écoute de l'Inspecteur ne change pas de hauteur
    audio->setListener(listenerPosition(), camera->getFront(), isPlaying ? deltaTime : 0.0f);
    updatePreviewSound(deltaTime);

    profiler.mark(FrameProfiler::Physics);
    
    updateAnimations(gameDt);
    updateUniformBuffer();

    profiler.mark(FrameProfiler::Animations);

    VkDevice device = vulkanDevice->getHandle();
    VkFence fence = syncObjects->getInFlightFence();

    vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX);

    uint32_t imageIndex;
    VkResult result = vkAcquireNextImageKHR(device, swapchain->getHandle(), UINT64_MAX,
        syncObjects->getImageAvailableSemaphore(), VK_NULL_HANDLE, &imageIndex);

    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        recreateSwapchain();
        return;
    } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        throw std::runtime_error("failed to acquire swap chain image!");
    }

    vkResetFences(device, 1, &fence);

    profiler.mark(FrameProfiler::GpuWait);

    buildUI();

    bool preview = (editorMode == EditorMode::Material);
    VkDescriptorSet matSet = defaultMaterial->getSet();
    if (selectedMaterial >= 0 && selectedMaterial < static_cast<int>(materials.size()))
        matSet = materials[selectedMaterial]->getSet();

    commandBuffer->setPreview(preview,
        previewSphere->getVertexBufferHandle(), previewSphere->getIndexBufferHandle(),
        previewIndexCount, previewSphere->getDescriptorSetHandle(), matSet);

    bool previewTransp = false;
    if (selectedMaterial >= 0 && selectedMaterial < static_cast<int>(materials.size())) {
        previewTransp = materials[selectedMaterial]->isTransparent();
    }
    commandBuffer->setPreviewTransparent(previewTransp);

    profiler.mark(FrameProfiler::Interface);

    commandBuffer->recordFrame(imageIndex, [this](VkCommandBuffer cmd) {
        imguiLayer->render(cmd);
    });

    profiler.mark(FrameProfiler::Recording);

    VkSemaphore waitSemaphores[] = { syncObjects->getImageAvailableSemaphore() };
    VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
    VkSemaphore signalSemaphores[] = { syncObjects->getRenderFinishedSemaphore(imageIndex) };

    VkCommandBuffer cmdBuffer = commandBuffer->getHandles()[imageIndex];

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &cmdBuffer;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = signalSemaphores;

    if (vkQueueSubmit(vulkanDevice->getGraphicsQueue(), 1, &submitInfo, fence) != VK_SUCCESS) {
        throw std::runtime_error("failed to submit draw command buffer!");
    }

    VkSwapchainKHR swapchains[] = { swapchain->getHandle() };

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = signalSemaphores;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = swapchains;
    presentInfo.pImageIndices = &imageIndex;

    result = vkQueuePresentKHR(vulkanDevice->getPresentQueue(), &presentInfo);

    profiler.mark(FrameProfiler::Submit);
    profiler.endFrame();

    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || window->wasResized() || swapchainDirty) {
        window->resetResizedFlag();
        swapchainDirty = false;
        recreateSwapchain();
    } else if (result != VK_SUCCESS) {
        throw std::runtime_error("failed to present swap chain image!");
    }
}

void Application::recreateSwapchain() {
    int width = 0, height = 0;
    glfwGetFramebufferSize(window->getHandle(), &width, &height);
    while (width == 0 || height == 0) {
        glfwGetFramebufferSize(window->getHandle(), &width, &height);
        glfwWaitEvents();
    }

    vkDeviceWaitIdle(vulkanDevice->getHandle());

    swapchain->recreate();
    depthResources->recreate(swapchain->getExtent());
    framebuffer->recreate(renderPass->getHandle(), swapchain->getImageViews(), depthResources->getImageView(), swapchain->getExtent());
    commandBuffer->updateFramebuffers(framebuffer->getHandles(), swapchain->getExtent());
}
