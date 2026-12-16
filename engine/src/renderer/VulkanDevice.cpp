#include <engine/renderer/VulkanDevice.hpp>
#include <stdexcept>
#include <set>
#include <iostream>
#include <algorithm>
#include <cctype>

VulkanDevice::VulkanDevice(VkInstance instance, VkSurfaceKHR surface, const std::string& wantedGpu) : instance(instance), surface(surface) {

    pickPhysicalDevice(wantedGpu);
    createLogicalDevice();
}

VulkanDevice::~VulkanDevice() {
    vkDestroyDevice(device, nullptr);
}

namespace {
    std::string lowercase(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    const char* deviceTypeName(VkPhysicalDeviceType t) {
        switch (t) {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:      return "carte dediee";
            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:    return "integre au processur";
            case VK_PHYSICAL_DEVICE_TYPE_CPU:               return "rendu par le processeur";
            case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:       return "virtuel";
            default:                                        return "autre";
        }
    }
}

void VulkanDevice::pickPhysicalDevice(const std::string& wantedGpu) {
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);

    if (deviceCount == 0) {
        throw std::runtime_error("failed to find GPUs with Vulkan support!");
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());

    const std::string wanted = lowercase(wantedGpu);
    int bestScore = -1;
    VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
    VkPhysicalDevice wantedDevice = VK_NULL_HANDLE;

    // le journal liste tout : c'est la qu'on trouve le nom exact à demander
    std::cout << "GPU trouves :" << std::endl;
    for (const auto& candidate : devices) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(candidate, &props);
        const bool usable = isDeviceSuitable(candidate);
        std::cout << "  - " << props.deviceName << " (" << deviceTypeName(props.deviceType) << ")"
                  << (usable ? "" : " : inutilisable") << std::endl;
        if (!usable) continue;

        usableGpuNames.push_back(props.deviceName);
        if (!wanted.empty() && wantedDevice == VK_NULL_HANDLE
            && lowercase(props.deviceName).find(wanted) != std::string::npos) {
            wantedDevice = candidate;       // le premier dont le nom contient le morceau demandé
        }

        const int score = rateDeviceSuitability(candidate);
        if (score > bestScore) {
            bestScore = score;
            bestDevice = candidate;
        }
    }

    if (bestDevice == VK_NULL_HANDLE) {
        throw std::runtime_error("failed to find a suitable GPU!");
    }
    if (!wanted.empty() && wantedDevice == VK_NULL_HANDLE) {
        std::cout << "GPU demande \"" << wantedGpu << "\" introuvable ou inutilisable : choix automatique" << std::endl;
    }

    physicalDevice = (wantedDevice != VK_NULL_HANDLE) ? wantedDevice : bestDevice;
    queueFamilyIndices = findQueueFamilies(physicalDevice);

    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(physicalDevice, &props);
    gpuName = props.deviceName;
    std::cout << "GPU sélectionné : " << gpuName << (wantedDevice != VK_NULL_HANDLE ? "(demandé)" : " (automatique)") << std::endl;
}

bool VulkanDevice::isDeviceSuitable(VkPhysicalDevice candidate) {
    QueueFamilyIndices indices = findQueueFamilies(candidate);
    bool extensionsSupported = checkDeviceExtensionSupport(candidate);

    return indices.isComplete() && extensionsSupported;
}

int VulkanDevice::rateDeviceSuitability(VkPhysicalDevice candidate) {
    VkPhysicalDeviceProperties deviceProperties;
    vkGetPhysicalDeviceProperties(candidate, &deviceProperties);

    int score = 0;

    if (deviceProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
        score += 1000;
    } else if (deviceProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
        score += 100;
    }

    score += deviceProperties.limits.maxImageDimension2D;

    return score;
}

bool VulkanDevice::checkDeviceExtensionSupport(VkPhysicalDevice candidate) {
    uint32_t extensionCount;
    vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, nullptr);

    std::vector<VkExtensionProperties> availableExtensions(extensionCount);
    vkEnumerateDeviceExtensionProperties(candidate, nullptr, &extensionCount, availableExtensions.data());

    std::set<std::string> requiredExtensions(deviceExtensions.begin(), deviceExtensions.end());

    for (const auto& extension : availableExtensions) {
        requiredExtensions.erase(extension.extensionName);
    }

    return requiredExtensions.empty();
}

QueueFamilyIndices VulkanDevice::findQueueFamilies(VkPhysicalDevice candidate) {
    QueueFamilyIndices indices;

    uint32_t queueFamilyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueFamilyCount, nullptr);

    std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueFamilyCount, queueFamilies.data());

    int i = 0;
    for (const auto& queueFamily : queueFamilies) {
        if (queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            indices.graphicsFamily = i;
        }

        VkBool32 presentSupport = false;
        vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &presentSupport);

        if (presentSupport) {
            indices.presentFamily = i;
        }

        if (indices.isComplete()) {
            break;
        }

        i++;
    }

    return indices;
}

void VulkanDevice::createLogicalDevice() {
    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
    std::set<uint32_t> uniqueQueueFamilies = {
        queueFamilyIndices.graphicsFamily.value(),
        queueFamilyIndices.presentFamily.value()
    };

    float queuePriority = 1.0f;
    for (uint32_t queueFamily : uniqueQueueFamilies) {
        VkDeviceQueueCreateInfo queueCreateInfo{};
        queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueCreateInfo.queueFamilyIndex = queueFamily;
        queueCreateInfo.queueCount = 1;
        queueCreateInfo.pQueuePriorities = &queuePriority;
        queueCreateInfos.push_back(queueCreateInfo);
    }

    // filrtage anisotrope : activé seulement si la carte le propose (presque toutes, MoltenVK compris)
    VkPhysicalDeviceFeatures supported{};
    vkGetPhysicalDeviceFeatures(physicalDevice, &supported);

    VkPhysicalDeviceFeatures deviceFeatures{};
    if (supported.samplerAnisotropy) {
        deviceFeatures.samplerAnisotropy = VK_TRUE;
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(physicalDevice, &props);
        maxAnisotropy = props.limits.maxSamplerAnisotropy;
    }

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size());
    createInfo.pQueueCreateInfos = queueCreateInfos.data();
    createInfo.pEnabledFeatures = &deviceFeatures;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size());
    createInfo.ppEnabledExtensionNames = deviceExtensions.data();
    createInfo.enabledLayerCount = 0;

    if (vkCreateDevice(physicalDevice, &createInfo, nullptr, &device) != VK_SUCCESS) {
        throw std::runtime_error("failed to create logical device!");
    }

    vkGetDeviceQueue(device, queueFamilyIndices.graphicsFamily.value(), 0, &graphicsQueue);
    vkGetDeviceQueue(device, queueFamilyIndices.presentFamily.value(), 0, &presentQueue);
}