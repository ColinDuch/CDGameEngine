#include <engine/ui/ImGuiLayer.hpp>

#include <engine/renderer/CommandUtils.hpp>

#include <engine/core/Config.hpp>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <filesystem>


ImGuiLayer::ImGuiLayer(GLFWwindow* window, VkInstance instance, VkPhysicalDevice physicalDevice,
                        VkDevice device, uint32_t graphicsQueueFamily, VkQueue graphicsQueue,
                        VkRenderPass renderPass, uint32_t imageCount, VkCommandPool commandPool)
    : device(device) {

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    // premier lancmeent : pas encore de disposition enregistrée, on prend celle du moteur
    const char* defaultLayout = "assets/editor_layout.ini";
    if (!std::filesystem::exists(io.IniFilename) && std::filesystem::exists(defaultLayout)) {
        ImGui::LoadIniSettingsFromDisk(defaultLayout);
    }
    
    ImGui::StyleColorsClassic();

    // la police de l'éditeur d'abord (elle reste celle par défaut), puis celle du HUD
    io.Fonts->AddFontDefault();
    const char* hudFontPath = "engine/third_party/imgui/misc/fonts/Roboto-Medium.ttf";
    if (std::filesystem::exists(hudFontPath)) hudFont = io.Fonts->AddFontFromFileTTF(hudFontPath);
    if (!hudFont) hudFont = io.Fonts->AddFontDefaultVector();   // intégrée : marche partout 

    ImGui_ImplGlfw_InitForVulkan(window, true);

    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.ApiVersion = VK_API_VERSION_1_3;
    initInfo.Instance = instance;
    initInfo.PhysicalDevice = physicalDevice;
    initInfo.Device = device;
    initInfo.QueueFamily = graphicsQueueFamily;
    initInfo.Queue = graphicsQueue;
    initInfo.DescriptorPoolSize = Config::ImGuiTextureCapacity;     // ImGui crée et détruit sa réserve
    initInfo.MinImageCount = imageCount;
    initInfo.ImageCount = imageCount;
    initInfo.PipelineInfoMain.RenderPass = renderPass;
    initInfo.PipelineInfoMain.Subpass = 0;
    initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

    ImGui_ImplVulkan_Init(&initInfo);
}

ImGuiLayer::~ImGuiLayer() {
    vkDeviceWaitIdle(device);
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void ImGuiLayer::beginFrame() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGuiLayer::render(VkCommandBuffer commandBuffer) {
    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commandBuffer);
}