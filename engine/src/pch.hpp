// En-tête précompilé : analyse une seule fois pour tout le moteur
// seuelemnt des biblio qui ne changent jamais. Aucune en-tête du moteur ici
// chaque fichier garde ses propres #include
#pragma once 

// biblio standard
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Vulkan avant GLFW : GLFW déclare ses fonctions Vulkan que si vulkan.h est déjà là
#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

// GLM
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

// ImGui
#include <imgui.h>