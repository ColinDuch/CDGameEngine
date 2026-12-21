cmake_minimum_required(VERSION 3.20)
project(GameEngine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optimise par defaut (-O2), en gardant les symboles de debogage (-g) pour les plantages.
# Pour un vrai build Debug : cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Type de compilation" FORCE)
endif()
message(STATUS "Type de compilation : ${CMAKE_BUILD_TYPE}")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Vulkan REQUIRED)
find_package(assimp REQUIRED)
find_package(Lua REQUIRED)

include(FetchContent)

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.4
)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(glfw)

FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
)

FetchContent_MakeAvailable(glm)


# --- Jolt Physics : moteur physique ---
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)        # pas de -Werror chez Jolt
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)             # comme le reste du moteur
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(JPH_USE_VK OFF CACHE BOOL "" FORCE)                  # pas de calcul GPU :
set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)                # il demanderait dxc pour
set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)                 # compiler ses propres shaders
set(JPH_USE_CPU_COMPUTE OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    JoltPhysics
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG v5.6.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR Build          # le CMakeLists de Jolt est dans Build/
)

FetchContent_MakeAvailable(JoltPhysics)


# --- miniaudio : le son, en un seul en-tete (domaine public ou MIT-0) ---
FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.21
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(miniaudio)   # pas de CMakeLists chez lui : on prend juste les fichiers

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/engine/third_party/imgui)
set(IMGUIZMO_DIR ${CMAKE_SOURCE_DIR}/engine/third_party/ImGuizmo/src)
set(IMGUIFILEDIALOG_DIR ${CMAKE_SOURCE_DIR}/engine/third_party/ImGuiFileDialog)
set(IMGUICOLORTEXTEDIT_DIR ${CMAKE_SOURCE_DIR}/engine/third_party/ImGuiColorTextEdit)

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/misc/cpp/imgui_stdlib.cpp
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp
    ${IMGUIZMO_DIR}/ImGuizmo.cpp
    ${IMGUIFILEDIALOG_DIR}/ImGuiFileDialog.cpp
    ${IMGUICOLORTEXTEDIT_DIR}/TextEditor.cpp
)

target_include_directories(imgui PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMGUIZMO_DIR}
    ${IMGUIFILEDIALOG_DIR}
    ${IMGUICOLORTEXTEDIT_DIR}
)

target_link_libraries(imgui PUBLIC glfw Vulkan::Vulkan)

# Opérateurs + - * sur ImVec2, exigés par imgui_internal.h (le rectangle de la vue 3D).
# PUBLIC : tout ce qui utilise ImGui les voit de la même façon, quel que soit l'ordre des include.
target_compile_definitions(imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)

add_subdirectory(engine)
add_subdirectory(game)

target_compile_definitions(engine PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE)