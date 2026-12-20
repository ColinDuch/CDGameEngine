#include <engine/core/Application.hpp>
#include <engine/core/Config.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/MathUtils.hpp>
#include <engine/core/EditorPresets.hpp>

#include <engine/renderer/UniformBufferObject.hpp>
#include <engine/renderer/GriGeometry.hpp>
#include <engine/renderer/Frustum.hpp>
#include <engine/renderer/TextureCache.hpp>

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <chrono>
#include <ImGuiFileDialog.h>
#include <ImGuizmo.h>
#include <imgui.h>
#include <imgui_internal.h> // ImguiDockNode : le rectangle de la vue 3D
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdio>
#include <algorithm>
#include <functional>
#include <cmath>
#include <algorithm>
#include <misc/cpp/imgui_stdlib.h>
#include <cctype>
#include <imgui_impl_vulkan.h>

namespace {
    // le texte en minuscule, pour une recherche qui igore les majuscules
    // les lettres accentuées restent telles quelles
    std::string lowercase(std::string text) {
        for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    // l'aide lua exportée, relative au dossier du moteur (comme assets/)
    constexpr const char* LUA_API_DOC_FILE = "docs/API_LUA.md";

    // la liste des préréglages, sur les pages Controles et Naviagtion
    // « Personnalisé » s'affiche quand rien ne correspond, mais ne se choisit pas.
    // Renvoie true si un préréglage vient d'être appliqué 
    bool EditorPresetCombo(InputMap& input, EditorNavigation& nav) {
        const EditorPreset current = detectEditorPreset(input, nav);
        bool applied = false;

        const bool open = ImGui::BeginCombo(Lang::tr("Preset"), Lang::tr(editorPresetName(current)));
        if (!open && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Lang::tr("Keyboard shortcuts and mouse gestures of another program. Gamepad and speeds are kept."));
        }
        if (open) {
            for (int p = 0; p < static_cast<int>(EditorPreset::Count); ++p) {
                const EditorPreset preset = static_cast<EditorPreset>(p);
                const bool selected = preset == current;
                if (ImGui::Selectable(Lang::tr(editorPresetName(preset)), selected) && !selected) {
                    applyEditorPreset(preset, input, nav);
                    applied = true;
                }
            }
            ImGui::EndCombo();
        }
        return applied;
    }
}

void Application::drawMenuBar() {
    if (ImGui::BeginMainMenuBar()) {
        drawFileMenu();
        
        if (ImGui::BeginMenu(Lang::tr("Edit"))) {
            if (ImGui::MenuItem(Lang::tr("Undo"), InputMap::shortcutName(input.binding(ACTION_UNDO)).c_str(), false, !undoStack.empty())) undo();
            if (ImGui::MenuItem(Lang::tr("Redo"), InputMap::shortcutName(input.binding(ACTION_REDO)).c_str(), false, !redoStack.empty())) redo();
            ImGui::EndMenu();
        }

        // AJouter : grisé hors du mode Scène et pendant le pLya
        if (ImGui::BeginMenu(Lang::tr("Add"), editorMode == EditorMode::Scene && !isPlaying)) {
            if (ImGui::MenuItem(Lang::tr("Empty object"))) addEmptyObject();
            if (ImGui::MenuItem(Lang::tr("Sound source..."))) openSoundDialog(true);
            ImGui::Separator();

            // Les primitives : les premiers mesh de la liste
            for (size_t i = 0; i < builtinMeshCount; ++i) {
                if (ImGui::MenuItem(Lang::tr(meshNames[i].c_str()))) addObject(static_cast<int>(i));
            }

            // Les modèles déjà importés : rangé après les primitives 
            const bool hasImported = availableMeshes.size() > builtinMeshCount;
            if (ImGui::BeginMenu(Lang::tr("Imported models"), hasImported)) {
                for (size_t i = builtinMeshCount; i < availableMeshes.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));     // deux fichiers du même nom restent différents 
                    if (ImGui::MenuItem(meshNames[i].c_str())) addObject(static_cast<int>(i));
                    ImGui::PopID();
                }
                ImGui::EndMenu();
            }

            ImGui::Separator();
            if (ImGui::MenuItem(Lang::tr("Import a model (.obj, .fbx...)..."))) openImportDialog();
            ImGui::EndMenu();
        }

        ImGui::Separator();
        if (isPlaying) {
            if (ImGui::MenuItem(Lang::tr("Stop"))) stopPlay();
            if (maximizeOnPlay) ImGui::MenuItem(Lang::tr("Show editor"), nullptr, &showEditorInPlay);
            ImGui::TextDisabled("%s", Lang::tr("  [PLAY MODE]"));
        } else {
            if (ImGui::MenuItem(Lang::tr("Play"))) startPlay();
        }

        ImGui::Separator();
        if (ImGui::MenuItem(Lang::tr("Scene"), nullptr, editorMode == EditorMode::Scene))
            setEditorMode(EditorMode::Scene);
        if (ImGui::MenuItem(Lang::tr("Material editor"), nullptr, editorMode == EditorMode::Material))
            setEditorMode(EditorMode::Material);
        if (ImGui::MenuItem(Lang::tr("Animation editor"), nullptr, editorMode == EditorMode::Animation))
            setEditorMode(EditorMode::Animation); 

        // les panneaux de l'éditeur ; tous les réglages sont dans Paramètres
        if (ImGui::BeginMenu(Lang::tr("Windows"))) {
            ImGui::MenuItem(Lang::tr("Hierarchy"),      nullptr, &showHierarchyPanel);
            ImGui::MenuItem(Lang::tr("Inspector"),      nullptr, &showInspectorPanel);
            ImGui::MenuItem(Lang::tr("Lighting"),       nullptr, &showLightPanel);
            ImGui::MenuItem(Lang::tr("Camera"),         nullptr, &showCameraPanel);
            ImGui::MenuItem(Lang::tr("Audio"),          nullptr, &showAudioPanel);
            ImGui::MenuItem(Lang::tr("Script console"), nullptr, &showScriptConsole);
            ImGui::MenuItem(Lang::tr("Lua help"),       nullptr, &showLuaHelpPanel);
            ImGui::MenuItem(Lang::tr("Animation"),      nullptr, &showAnimationPanel);
            ImGui::MenuItem(Lang::tr("Materials"),      nullptr, &showMaterialPanel);
            ImGui::MenuItem(Lang::tr("Game controls"),  nullptr, &showGameInputPanel);
            ImGui::MenuItem(Lang::tr("Prefabs"),        nullptr, &showPrefabsPanel);
            ImGui::MenuItem(Lang::tr("State machine"),  nullptr, &showStateMachinePanel);
            ImGui::EndMenu();
        }

        // Paramètres : une page plein écran. Pas en Play : elle masquerait le jeu.
        if (ImGui::MenuItem(Lang::tr("Settings"), nullptr, settingsOpen, !isPlaying)) settingsOpen = !settingsOpen;

        ImGui::EndMainMenuBar();
    }
        // --- Popup de confirmation d'ouverture ---
    if (requestOpenConfirm) {
        ImGui::OpenPopup(trWin("Open a scene?", "openscene").c_str());
        requestOpenConfirm = false;
    }

    if (ImGui::BeginPopupModal(trWin("Open a scene?", "openscene").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s", Lang::tr("Opening a scene will replace the current one."));
        ImGui::Text("%s", Lang::tr("Unsaved changes will be lost."));
        ImGui::Separator();

        if (ImGui::Button(Lang::tr("Save then open"))) {
            saveScene();
            loadScene();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Open without saving"))) {
            loadScene();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void Application::drawObjectNode(int i) {
    const int n = static_cast<int>(sceneObjects.size());

    bool hasChild = false;
    for (int k = 0; k < n; ++k) {
        if (sceneObjects[k]->parent == i) { hasChild = true; break; }
    }

    const bool sel    = isSelected(i);
    const bool active = (selectedObjectIndex == i);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow
                             | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (sel) flags |= ImGuiTreeNodeFlags_Selected;
    if (!hasChild) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    const std::string& objName = sceneObjects[i]->name;
    std::string display = objName.empty() ? ("Object " + std::to_string(i)) : objName;

    // Le fond de ImGuiTreeNodeFlags_Selected dépend du thème et peut être
    // invisible : on force en plus une couleur de TEXTE et un fond lisible.
    int pushed = 0;
    if (sel) {
        const EditorPalette& p = palette();
        ImGui::PushStyleColor(ImGuiCol_Text,            asVec4(active ? p.selectionActive   : p.selectionOther));
        ImGui::PushStyleColor(ImGuiCol_Header,          asVec4(active ? p.selectionActiveBg : p.selectionOtherBg));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive,    asVec4(p.selectionActiveBg));
        pushed = 3;
    }

    // l'obejet actif porte aussi un » devant son nom : on le repère même sans voir les couleurs
    // «» sous linux altgr + z ou x 
    const std::string label = active ? "» " + display : display;
    bool open = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<intptr_t>(i)),
                                  flags, "%s", label.c_str());

    if (pushed) ImGui::PopStyleColor(pushed);

    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        ImGuiIO& io = ImGui::GetIO();
        selectObject(i, io.KeyCtrl, io.KeyShift);
    }

    // Source : on tire l'objet.
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload("SCENE_OBJECT", &i, sizeof(int));
        ImGui::TextUnformatted(display.c_str());
        ImGui::EndDragDropSource();
    }
    // Cible : on le lâche sur un autre pour le parenter.
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("SCENE_OBJECT")) {
            setParent(*static_cast<const int*>(pl->Data), i);
        }
        ImGui::EndDragDropTarget();
    }

    if (open && hasChild) {
        for (int k = 0; k < static_cast<int>(sceneObjects.size()); ++k) {
            if (sceneObjects[k]->parent == i) drawObjectNode(k);
        }
        ImGui::TreePop();
    }
}

void Application::drawHierarchyPanel() {
    if (!showHierarchyPanel) return;

    ImGui::Begin(trWin("Hierarchy", "hierarchy").c_str(), &showHierarchyPanel, panelFlags);

    if (ImGui::Selectable(Lang::tr("Terrain (ground)"), terrainSelected)) {
        terrainSelected = true;
        selectedObjectIndex = -1;
        selectedObjects.clear();
    }

    if (ImGui::Selectable(Lang::tr("Sun (light)"), sunSelected)) {
        sunSelected = true;
        terrainSelected = false;
        selectedObjectIndex = -1;
        selectedObjects.clear();
    }

    ImGui::Separator();

    if (ImGui::Button(Lang::tr("Deselect"))) {
        selectedObjectIndex = -1;
        terrainSelected = false;
        sunSelected = false;
    }
    ImGui::Separator();

    ImGui::Text(Lang::tr("Objects (%zu):"), sceneObjects.size());

    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        if (sceneObjects[i]->parent < 0) drawObjectNode(i);
    }

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
        && ImGui::IsMouseClicked(ImGuiMouseButton_Left)
        && !ImGui::IsAnyItemHovered()) {
        selectedObjects.clear();
        selectedObjectIndex = -1;
    }

    // Zone de dépôt "racine" : lâcher un objet ici le détache de son parent.
    ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, 24.0f));
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("SCENE_OBJECT")) {
            setParent(*static_cast<const int*>(pl->Data), -1);
        }
        ImGui::EndDragDropTarget();
    }

    if (!sceneMessage.empty() || !exportMessage.empty()) {
        ImGui::Separator();
        if (!sceneMessage.empty())  ImGui::TextWrapped("%s", sceneMessage.c_str());
        if (!exportMessage.empty()) ImGui::TextWrapped("%s", exportMessage.c_str());
    }

    ImGui::End();
}

// Page Paramètres : recouvre toute la zone sous la barre de menus.
// Rubriques à gauche, contenu de la rubrique choisie à droite.
void Application::drawSettingsPage() {
    constexpr float SIDEBAR_WIDTH = 200.0f;     // largeur de la liste des rubriques (pixels)

    // Échap ferme la page, sauf pendant la capture d'une touche (Échap l'annule)
    // (ni quand une liste déroulante ou une popup est ouverte : Échap la ferme, elle)
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !capturingKey()
        && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        settingsOpen = false;
        return;
    }
    // la page a besoin de la souris : pas de caméra libre (Tab) tant qu'elle est ouverte
    if (window->isCursorLocked()) window->setCursorLocked(false);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
                                 | ImGuiWindowFlags_NoDocking   | ImGuiWindowFlags_NoSavedSettings;
    ImGui::Begin("###settingspage", nullptr, flags);

    // en-tête : le titre à gauche, Fermer collé à droite
    ImGui::TextUnformatted(Lang::tr("Settings"));
    const char* closeLabel = Lang::tr("Close (Esc)");
    const float closeWidth = ImGui::CalcTextSize(closeLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SameLine(ImGui::GetContentRegionMax().x - closeWidth);
    if (ImGui::Button(closeLabel)) settingsOpen = false;
    ImGui::Separator();

    // colonne de gauche : les rubriques, dans l'ordre de l'enum
    static const char* const names[] = { "General", "Navigation", "Controls", "Display", "Graphics", "Editing", "Appearance" };
    static_assert(std::size(names) == static_cast<size_t>(SettingsCategory::Count),
                  "chaque rubrique de SettingsCategory doit avoir un nom");
    ImGui::BeginChild("##categories", ImVec2(SIDEBAR_WIDTH, 0.0f), ImGuiChildFlags_Borders);
    for (int i = 0; i < static_cast<int>(SettingsCategory::Count); ++i) {
        const bool selected = static_cast<int>(settingsCategory) == i;
        if (ImGui::Selectable(Lang::tr(names[i]), selected)) settingsCategory = static_cast<SettingsCategory>(i);
    }
    ImGui::EndChild();
    ImGui::SameLine();

    // colonne de droite : le contenu, qui défile s'il est trop long
    ImGui::BeginChild("##content", ImVec2(0.0f, 0.0f));
    switch (settingsCategory) {
        case SettingsCategory::General:    drawSettingsGeneral();    break;
        case SettingsCategory::Navigation: drawSettingsNavigation(); break;
        case SettingsCategory::Controls:   drawSettingsControls();   break;
        case SettingsCategory::Display:    drawSettingsDisplay();    break;
        case SettingsCategory::Graphics:   drawSettingsGraphics();   break;
        case SettingsCategory::Editing:    drawSettingsEditing();    break;
        case SettingsCategory::Appearance: drawSettingsAppearance(); break;
        case SettingsCategory::Count:      break;
    }
    ImGui::EndChild();

    ImGui::End();
}

// Langue de l'interface. Un index inconnu (preferences.txt abimé) = anglais.
void Application::applyLanguage(int index) {
    if (index < 0 || index >= Lang::LANGUAGE_COUNT) index = 0;
    languageIndex = index;
    Lang::load(Lang::LANGUAGES[index].file);
}

// Thème de couleurs. Remplace les couleurs, y compris celles changées dans "Couleurs avancées".
void Application::applyTheme(Theme t) {
    currentTheme = t;
    switch (t) {
        case Theme::Dark:    ImGui::StyleColorsDark();    break;
        case Theme::Light:   ImGui::StyleColorsLight();   break;
        case Theme::Classic: ImGui::StyleColorsClassic(); break;
        case Theme::Count:   break;
    }
}

void Application::applyPalette(PaletteKind kind) {
    paletteKind = kind;
    // ImGuizmo a ses propres couleurs : ses flèches prennent celles des axes de la palette.
    // Les plans (déplacement sur deux axes à la fois) gardent la transparence d'ImGuizmo
    constexpr float PLANE_ALPHA = 0.38f;
    const EditorPalette& p = palette();
    ImGuizmo::Style& style = ImGuizmo::GetStyle();
    const ImU32 axes[3] = { p.axisX, p.axisY, p.axisZ };
    for (int i = 0; i < 3; ++i) {
        const ImVec4 c = ImGui::ColorConvertU32ToFloat4(axes[i]);
        style.Colors[ImGuizmo::DIRECTION_X + i] = c;
        style.Colors[ImGuizmo::PLANE_X + i] = ImVec4(c.x, c.y, c.z, PLANE_ALPHA);
    }
}

void Application::drawSettingsGeneral() {
    // chaque langue est affichée sous son propre nom
    if (ImGui::BeginCombo(Lang::tr("Language"), Lang::LANGUAGES[languageIndex].name)) {
        for (int i = 0; i < Lang::LANGUAGE_COUNT; ++i) {
            if (ImGui::Selectable(Lang::LANGUAGES[i].name, i == languageIndex)) {
                applyLanguage(i);
                savePrefs();
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::Checkbox(Lang::tr("Maximize on Play"), &maximizeOnPlay)) savePrefs();
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Lang::tr("In Play, hides the editor panels, the grid and the collisions: only the game and its HUD remain."));
    }
}

void Application::drawSettingsNavigation() {
    ImGui::Checkbox(Lang::tr("Orbit around selection"), &orbitAroundSelection);

    if (ImGui::Checkbox(Lang::tr("Trackpad mode"), &trackpadMode)) savePrefs();
    if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Lang::tr("Two fingers: orbit. Shift + two fingers: pan. Ctrl + two fingers: zoom."));
    }
    bool save = false;

    // les gestes de souris : un bouton, avec exactement les Ctrl / Maj / Alt cochés
    ImGui::SeparatorText(Lang::tr("Mouse"));
    if (EditorPresetCombo(input, editorNav)) save = true;
    struct ButtonChoice { int button; const char* name; };
    static constexpr ButtonChoice MOUSE_BUTTONS[] = {
        { -1,                         "(none)" },
        { GLFW_MOUSE_BUTTON_LEFT,     "Left click" },
        { GLFW_MOUSE_BUTTON_MIDDLE,   "Middle click" },
        { GLFW_MOUSE_BUTTON_RIGHT,    "Right click" },
    };
    constexpr float BUTTON_COMBO_WIDTH = 140.0f;    // pixels : "Clic molette" en entier
    if (ImGui::BeginTable("##gestures", 5, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn(Lang::tr("Gesture"));
        ImGui::TableSetupColumn(Lang::tr("Button"));
        ImGui::TableSetupColumn("Ctrl");
        ImGui::TableSetupColumn(Lang::tr("Shift"));
        ImGui::TableSetupColumn("Alt");
        ImGui::TableHeadersRow();

        auto gestureRow = [&](const char* label, MouseGesture& g) {
            ImGui::PushID(label);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(Lang::tr(label));

            ImGui::TableNextColumn();
            const char* current = "?";
            for (const auto& c : MOUSE_BUTTONS) if (c.button == g.button) current = c.name;
            ImGui::SetNextItemWidth(BUTTON_COMBO_WIDTH);
            if (ImGui::BeginCombo("##button", Lang::tr(current))) {
                for (const auto& c : MOUSE_BUTTONS) {
                    if (ImGui::Selectable(Lang::tr(c.name), c.button == g.button)) { g.button = c.button; save = true; }
                }
                ImGui::EndCombo();
            }

            // CheckboxFlags : la case allume ou éteint ce bit de g.mods (voir |= et &)
            for (int mod : { GLFW_MOD_CONTROL, GLFW_MOD_SHIFT, GLFW_MOD_ALT }) {
                ImGui::TableNextColumn();
                ImGui::PushID(mod);
                if (ImGui::CheckboxFlags("##mod", &g.mods, mod)) save = true;
                ImGui::PopID();
            }
            ImGui::PopID();
        };
        gestureRow("Orbit",          editorNav.orbit);
        gestureRow("Orbit (second)", editorNav.orbitAlt);
        gestureRow("Pan",            editorNav.pan);
        gestureRow("Zoom",           editorNav.zoom);
        gestureRow("Fly (hold)",     editorNav.fly);
        ImGui::EndTable();
    }
    if (ImGui::Checkbox(Lang::tr("Emulate 3-button mouse"), &editorNav.emulate3Button)) save = true;
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", Lang::tr("Alt + left click acts as the middle click: for a mouse without a clickable wheel, or a trackpad."));
    }

    // vitesses de la caméra de l'éditeur : enregistrées à la fin du geste, pas à chaque image du glisser
    ImGui::SeparatorText(Lang::tr("Speeds"));
    auto slider = [&](const char* label, float* v, float lo, float hi, const char* format) {
        ImGui::SliderFloat(label, v, lo, hi, format);
        if (ImGui::IsItemDeactivatedAfterEdit()) save = true;
    };
    slider(Lang::tr("Orbit speed"), &editorNav.orbitDegPerPixel, 0.05f, 1.5f, "%.2f deg/px");
    // le déplacement s'affiche en millimètres : 0.0015 m = 1.5 mm, plus lisible
    float panMm = editorNav.panPerPixel * 1000.0f;
    slider(Lang::tr("Pan speed"), &panMm, 0.3f, 6.0f, "%.1f mm/px");
    editorNav.panPerPixel = panMm / 1000.0f;
    slider(Lang::tr("Zoom per notch"), &editorNav.zoomPercent, 2.0f, 40.0f, "%.0f %%");
    slider(Lang::tr("Drag zoom speed"), &editorNav.dragZoomPerPixel, 0.01f, 0.2f, "%.2f");
    slider(Lang::tr("Trackpad orbit"), &editorNav.trackpadOrbitDeg, 1.0f, 20.0f, "%.1f deg");
    slider(Lang::tr("Trackpad pan"), &editorNav.trackpadPanPixels, 5.0f, 60.0f, "%.0f px");
    if (ImGui::Button(Lang::tr("Reset navigation"))) {
        editorNav = EditorNavigation{};     // une structure neuve : les valeurs par défaut
        save = true;
    }
    if (save) savePrefs();

    // la caméra de l'éditeur (pas celle du jeu, réglée dans le panneau Caméra avec la scène)
    ImGui::SeparatorText(Lang::tr("Editor camera"));
    ImGui::DragFloat(Lang::tr("Near plane"), &cameraNear, 0.01f, CAMERA_MIN_NEAR, CAMERA_MAX_NEAR, "%.3f");
    ImGui::DragFloat(Lang::tr("Far plane"),  &cameraFar,  10.0f, CAMERA_MIN_FAR,  CAMERA_MAX_FAR,  "%.0f");
    float sp = camera->getMovementSpeed();
    if (ImGui::DragFloat(Lang::tr("Fly speed"), &sp, 0.5f, 0.1f, 2000.0f, "%.1f")) camera->setMovementSpeed(sp);
}

// ce qui s'affiche par-dessus la scène dans l'éditeur
void Application::drawSettingsDisplay() {
    // la grille est reconstruite à la fin du geste, pas à chaque image du glisser
    ImGui::SeparatorText(Lang::tr("Reference grid"));
    ImGui::Checkbox(Lang::tr("Show grid"), &gridVisible);
    ImGui::DragInt(Lang::tr("Extent (tiles)"), &gridHalfSize, 1.0f, GRID_MIN_EXTENT, GRID_MAX_EXTENT);
    if (ImGui::IsItemDeactivatedAfterEdit()) regenerateGrid();
    ImGui::DragFloat(Lang::tr("Step (units)"), &gridStep, 0.1f, GRID_MIN_STEP, GRID_MAX_STEP);
    if (ImGui::IsItemDeactivatedAfterEdit()) regenerateGrid();

    ImGui::SeparatorText(Lang::tr("On-screen helpers"));
    ImGui::Checkbox(Lang::tr("World axes"), &showAxisGizmo);
    ImGui::Checkbox(Lang::tr("Sun gizmo"), &showSunGizmo);
    ImGui::Checkbox(Lang::tr("FPS counter"), &showFpsCounter);
    ImGui::Checkbox(Lang::tr("Profiler"), &showProfiler);
    ImGui::Checkbox(Lang::tr("Show collisions"), &showColliders);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Wireframe of the physics shapes: green for dynamic, blue for static"));
}

void Application::drawSettingsGraphics() {
    // un réglage lu au démarrage a changé : on le dit, et on propose de redémarrer.
    // PushID : deux boutons "Redémarrer maintenant" dans la même fenêtre doivent avoir des ID distincts
    auto restartNotice = [&](const char* id) {
        ImGui::PushID(id);
        ImGui::TextColored(asVec4(palette().textWarning), "%s", Lang::tr("Takes effect after a restart."));
        if (!isPlaying && ImGui::Button(Lang::tr("Restart now"))) askRestart = true;
        ImGui::PopID();
    };
    // GPU : une liste des GPU utilisables, "Automatique" en premier
    ImGui::SeparatorText(Lang::tr("Graphics card"));
    ImGui::TextDisabled(Lang::tr("In use: %s"), vulkanDevice->getGpuName().c_str());
    const char* shown = gpuPreference.empty() ? Lang::tr("Automatic") : gpuPreference.c_str();
    if (ImGui::BeginCombo(Lang::tr("GPU"), shown)) {
        if (ImGui::Selectable(Lang::tr("Automatic"), gpuPreference.empty())) {
            gpuPreference.clear();
            savePrefs();
        }
        for (const auto& name : vulkanDevice->getUsableGpuNames()) {
            if (ImGui::Selectable(name.c_str(), name == gpuPreference)) {
                gpuPreference = name;
                savePrefs();
            }
        }
        ImGui::EndCombo();
    }
    // il faut redémarrer si le choix ne correspond pas au GPU qui tourne
    const bool needRestart = gpuPreference.empty() ? !gpuAtStartup.empty()
                                                   : gpuPreference != vulkanDevice->getGpuName();
    if (needRestart) restartNotice("gpu");

    // images par seconde : au-delà de ce que l'écran affiche, elles sont calculées pour rien
    ImGui::SeparatorText(Lang::tr("Frame rate"));
    if (ImGui::Checkbox(Lang::tr("VSync"), &vsync)) {
        swapchain->setVsync(vsync);
        swapchainDirty = true;      // recréée à la fin de l'image, comme après un redimensionnement
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Waits for the screen: as many frames per second as it can show, nothing wasted, no tearing."));
    // 0 = pas de plafond : le format affiche alors "Illimité" au lieu du nombre
    ImGui::DragInt(Lang::tr("FPS cap"), &fpsCap, 1.0f, 0, MAX_FPS_CAP,
                   fpsCap == 0 ? Lang::tr("Unlimited") : "%d FPS");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("The engine waits between two frames when it is ahead. Useful on battery. 0 = no cap."));

    // filtrage anisotrope : les textures restent nettes de biais et au loin.
    // Les niveaux au-delà du maximum de la carte ne sont pas proposés
    ImGui::SeparatorText(Lang::tr("Textures"));
    static constexpr int ANISOTROPY_LEVELS[] = { 1, 2, 4, 8, 16 };
    const float maxAnisotropy = vulkanDevice->getMaxAnisotropy();
    auto anisotropyName = [](int level) {
        return level <= 1 ? std::string(Lang::tr("Off")) : std::to_string(level) + "x";
    };
    if (ImGui::BeginCombo(Lang::tr("Anisotropic filtering"), anisotropyName(anisotropy).c_str())) {
        for (int level : ANISOTROPY_LEVELS) {
            if (level > maxAnisotropy) break;
            if (ImGui::Selectable(anisotropyName(level).c_str(), level == anisotropy)) {
                anisotropy = level;
                savePrefs();        // lu au prochain démarrage, comme le GPU
            }
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Keeps textures sharp when seen at a grazing angle (floors, walls). Higher = sharper, negligible cost on a recent card."));
    if (maxAnisotropy <= 1.0f) ImGui::TextDisabled("%s", Lang::tr("Not supported by this graphics card."));
    if (anisotropy != anisotropyAtStartup) restartNotice("anisotropy");

    // zone couverte par la carte d'ombres autour du regard. Auto : elle grandit avec l'altitude
    ImGui::SeparatorText(Lang::tr("Shadows"));
    ImGui::Checkbox(Lang::tr("Auto shadow radius"), &shadowAutoRadius);
    ImGui::DragFloat(Lang::tr("Shadow radius"), &shadowRadius, 1.0f, 1.0f, 2000.0f, "%.0f");
}

void Application::drawSettingsEditing() {
    ImGui::SeparatorText(Lang::tr("Snap / Alignment (Shift)"));
    ImGui::TextDisabled("%s", Lang::tr("Hold Shift while manipulating."));
    ImGui::TextDisabled("%s", Lang::tr("Ctrl+click a slider to type a value."));
    ImGui::SliderFloat(Lang::tr("Translation (tiles)"), &snapTranslate, 0.1f, 20.0f, "%.2f");
    ImGui::SliderFloat(Lang::tr("Rotation (degrees)"), &snapRotate, 1.0f, 180.0f, "%.0f");
    ImGui::SliderFloat(Lang::tr("Scale (step)"), &snapScale, 0.05f, 5.0f, "%.2f");
}

void Application::drawSettingsAppearance() {
    // les noms dans l'ordre de l'anum Theme
    static const char* const themeNames[] = { "Dark", "Light", "Classic" };
    static_assert(std::size(themeNames) == static_cast<size_t>(Theme::Count),
                  "chaque thème doit avoir un nom");
    const int current = static_cast<int>(currentTheme);
    if (ImGui::BeginCombo(Lang::tr("Theme"), Lang::tr(themeNames[current]))) {
        for (int i = 0; i < static_cast<int>(Theme::Count); ++i) {
            if (ImGui::Selectable(Lang::tr(themeNames[i]), i == current)) applyTheme(static_cast<Theme>(i));
        }
        ImGui::EndCombo();
    }
    
    // palette des repères de l'éditeur, indépendante du thème de l'interface
    const int currentPalette = static_cast<int>(paletteKind);
    if (ImGui::BeginCombo(Lang::tr("Editor colors"), Lang::tr(PALETTE_NAMES[currentPalette]))) {
        for (int i = 0; i < static_cast<int>(PaletteKind::Count); ++i) {
            if (ImGui::Selectable(Lang::tr(PALETTE_NAMES[i]), i == currentPalette)) applyPalette(static_cast<PaletteKind>(i));
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Colors of the gizmos, collisions and sound ranges. Colorblind-friendly: stays distinct with the most common forms of color blindness."));

    ImGui::Checkbox(Lang::tr("Lock the interface"), &uiLocked);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Panels can no longer be undocked, split or resized."));
    // l'éditeur de style d'ImGui : un outil de développeur, replié par défaut
    if (ImGui::CollapsingHeader(Lang::tr("Advanced colors"))) {
        ImGui::ShowStyleEditor();
    }
}

void Application::drawInspectorPanel() {
    if (!showInspectorPanel) return;

    ImGui::Begin(trWin("Inspector", "inspector").c_str(), &showInspectorPanel, panelFlags);

    if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
        auto& selected = sceneObjects[selectedObjectIndex];

        char nameBuf[128];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", selected->name.c_str());
        if (ImGui::InputText(Lang::tr("Name"), nameBuf, sizeof(nameBuf))) {
            selected->name = nameBuf;
        }
        if (ImGui::IsItemActivated()) pushUndo();

        // ---- Prefab ----
        if (!selected->prefab.empty()) ImGui::TextDisabled(Lang::tr("Prefab: %s"), selected->prefab.c_str());
        if (!isPlaying && ImGui::Button(Lang::tr("Create prefab"))) {
            prefabNameBuf = selected->prefab.empty() ? selected->name : selected->prefab;
            ImGui::OpenPopup("###createprefab");
        }
        const bool prefabExists = !selected->prefab.empty() &&
            std::find(prefabNames.begin(), prefabNames.end(), selected->prefab) != prefabNames.end();
        if (!isPlaying && prefabExists) {
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Update prefab"))) createPrefab(selectedObjectIndex, selected->prefab);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("Replaces the prefab with this object. Objects already placed do not change."));
            }
        }
        const std::string prefabTitle = std::string(Lang::tr("Create prefab")) + "###createprefab";
        if (ImGui::BeginPopupModal(prefabTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::InputText(Lang::tr("Name"), &prefabNameBuf);
            const bool exists = std::find(prefabNames.begin(), prefabNames.end(), prefabNameBuf) != prefabNames.end();
            if (exists) ImGui::TextColored(asVec4(palette().textWarning), "%s", Lang::tr("This prefab exists: it will be replaced."));
            ImGui::TextDisabled("%s", Lang::tr("The project is saved first."));
            if (ImGui::Button(Lang::tr("Create")) && !prefabNameBuf.empty()) {
                createPrefab(selectedObjectIndex, prefabNameBuf);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Cancel"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        ImGui::Separator();

        ImGui::TextDisabled("ID %u", selected->id);

        ImGui::TextDisabled("materialIndex = %d  |  parent = %d",
                            selected->materialIndex, selected->parent);

        // repère des axes, au-dessus des outils : comme << Transform Orientation >> dans Blender
        const char* orientations[] = { Lang::tr("Global"), Lang::tr("Local") };
        int orientation = gizmoLocal ? 1 : 0;
        if (ImGui::Combo(Lang::tr("Orientation"), &orientation, orientations, IM_ARRAYSIZE(orientations))) {
            gizmoLocal = (orientation == 1);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", Lang::tr("Global: the gizmo follows the world axes. Local: it turns with the object. Scale is always local."));
        }

        // un outil par ligne, avec son raccourci dans une colonne à part
        ImGui::Text("%s", Lang::tr("Manipulation:"));
        if (ImGui::BeginTable("##gizmotools", 2, ImGuiTableFlags_SizingFixedFit)) {
            for (int i = 0; i < IM_ARRAYSIZE(GIZMO_TOOLS); ++i) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::RadioButton(Lang::tr(GIZMO_TOOLS[i].name), gizmoOperation == i)) gizmoOperation = i;
                ImGui::TableNextColumn();
                ImGui::TextDisabled("%s", InputMap::shortcutName(input.binding(GIZMO_TOOLS[i].action)).c_str());
            }
            ImGui::EndTable();
        }

        ImGui::Separator();
        ImGui::Text(Lang::tr("Transform of object %d"), selectedObjectIndex);

        ImGui::SliderFloat3(Lang::tr("Position"), &selected->position.x, -10.0f, 10.0f);
        if (ImGui::IsItemActivated()) pushUndo();

        glm::vec3 euler = selected->getEulerDegrees();
        if (ImGui::SliderFloat3(Lang::tr("Rotation"), &euler.x, -180.0f, 180.0f)) {
            selected->setEulerDegrees(euler);
        }
        if (ImGui::IsItemActivated()) pushUndo();

        ImGui::SliderFloat3(Lang::tr("Scale"), &selected->scale.x, 0.1f, 3.0f);
        if (ImGui::IsItemActivated()) pushUndo();

        ImGui::Separator();
        // Texture projetée : seulement pour un objet qu'on dessine 
        if (!selected->isEmpty()) { 
            bool boxUV = selected->boxUvScale > 0.0f;
            if (ImGui::Checkbox(Lang::tr("Projected texture (blockout)"), &boxUV)) {
                pushUndo();
                selected->boxUvScale = boxUV ? 1.0f : 0.0f;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("Unchecked: the texture follows the model's UVs. Primitives have no texture of their own and show the missing-texture checker."));
            }
            if (boxUV) {
                ImGui::DragFloat(Lang::tr("Tile size"), &selected->boxUvScale,
                                0.05f, 0.05f, 50.0f, "%.2f");
                if (ImGui::IsItemActivated()) pushUndo();
            } 
        } else {
            // obj vide : icone qui le montre dans la vue
            // un clic sur l'apperçu ouvre la grille des icones 
            ImGui::Text("%s", Lang::tr("Icon"));
            ImGui::SameLine();

            // icones blanches, teinte à la couleur du texte
            // sinon elle seraient invisible
            const ImVec4 tint = ImGui::GetStyleColorVec4(ImGuiCol_Text);
            const ImVec4 noBackground(0.0f, 0.0f, 0.0, 0.0f);
            constexpr float PREVIEW_SIZE = 32.0f;   // px
            
            bool openPicker = false;
            const UiImage& current = loadUiImage(editorIcons, emptyIconFile(*selected));
            if (current.set != VK_NULL_HANDLE) {
                openPicker = ImGui::ImageButton("##currenticon", current.id(), ImVec2(PREVIEW_SIZE, PREVIEW_SIZE),
                                                ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), noBackground, tint);
            } else {
                openPicker = ImGui::Button(Lang::tr("Choose an icon..."));      // img introuvable
            }
            if (openPicker) {
                refreshIconChoices();   // relu à chaque ouverture : un PNG ajouté apprait de suite
                ImGui::OpenPopup("##iconpicker");
            }
            if (!selected->iconPath.empty()) {
                ImGui::SameLine();
                if (ImGui::Button(Lang::tr("Default icon"))) { pushUndo(); selected->iconPath.clear(); }
            }

            // la grille : un clic choisit l'icone et ferme la fenêtre
            if (ImGui::BeginPopup("##iconpicker")) {
                constexpr float CELL_SIZE = 40.0f;  // px
                constexpr int COLUMNS = 8;
                int shown = 0;      // icones affichées 
                for (size_t k = 0; k < iconChoices.size(); ++k) {
                    const UiImage& choice = loadUiImage(editorIcons, iconChoices[k]);
                    if (choice.set == VK_NULL_HANDLE) continue;    // img illisble

                    if (shown % COLUMNS != 0) ImGui::SameLine();
                    ++ shown;

                    ImGui::PushID(static_cast<int>(k));
                    if (ImGui::ImageButton("##icon", choice.id(), ImVec2(CELL_SIZE, CELL_SIZE), 
                                           ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), noBackground, tint)) {
                        pushUndo();
                        selected->iconPath = iconChoices[k];
                        ImGui::CloseCurrentPopup();
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", iconChoices[k].c_str());
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
        }       // fin de : pas un objet vide

        // ---- Orientation du modèle ----
        if (selected->meshIndex >= 0 && selected->meshIndex < static_cast<int>(availableMeshes.size())
            && availableMeshes[selected->meshIndex]->getBuiltinName().empty() && !isPlaying) {
            bool yUp = availableMeshes[selected->meshIndex]->isYUpToZUp();
            if (ImGui::Checkbox(Lang::tr("Y-up model (straighten)"), &yUp)) setModelYUp(selected->meshIndex, yUp);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("For models exported lying down (Mixamo, glTF...). Applies to every object using this model."));
            }
        } 

        // ---- Physique ----
        ImGui::Separator();
        if (!selected->isEmpty()) {     // sans forme pas de physique 
            const char* types[] = { Lang::tr("None"), Lang::tr("Static"), Lang::tr("Dynamic"), Lang::tr("Character") };
            int type = static_cast<int>(selected->bodyType);
            if (ImGui::Combo(Lang::tr("Physics"), &type, types, 4)) {
                pushUndo();
                selected->bodyType = static_cast<SceneObject::BodyType>(type);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("None: no collision. Static: solid, never moves. Dynamic: falls and collides. Character: walks and stays upright."));
            }
            if (selected->bodyType == SceneObject::BodyType::Static || selected->bodyType == SceneObject::BodyType::Dynamic) {
                const char* shapes[] = { Lang::tr("Box"), Lang::tr("Sphere") };
                int shape = static_cast<int>(selected->collider);
                if (ImGui::Combo(Lang::tr("Shape"), &shape, shapes, 2)) {
                    pushUndo();
                    selected->collider = static_cast<SceneObject::Collider>(shape);
                }
            }
            if (selected->bodyType == SceneObject::BodyType::Dynamic) {
                ImGui::DragFloat(Lang::tr("Mass (kg)"),  & selected->mass, 0.1f, 0.01f, 100000.0f, "%.2f");
                if (ImGui::IsItemActivated()) pushUndo();
            }
            if (selected->bodyType != SceneObject::BodyType::None && selected->parent >= 0) {
                ImGui::TextColored(asVec4(palette().textWarning), "%s", Lang::tr("Ignored: child objects have no physics yet."));
            }
        }

        // ---- Script ----
        ImGui::Separator();
        ImGui::Text("%s", Lang::tr("Script"));
        if (selected->scriptPath.empty()) ImGui::TextDisabled("%s", Lang::tr("(none)"));
        else                              ImGui::TextWrapped("%s", selected->scriptPath.c_str());

        if (ImGui::Button(Lang::tr("Create a script for this object"))) {
            if (currentProjectDir.empty()) {
                sceneMessage = Lang::tr("Open or create a project first.");
            } else {
                std::string safe = selected->name.empty() ? "object" : selected->name;
                for (char& ch : safe) {
                    if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
                }
                std::string rel ="code/" + safe + ".lua";
                std::filesystem::path p = std::filesystem::path(currentProjectDir) / rel;
                std::filesystem::create_directories(p.parent_path());
                if (!std::filesystem::exists(p)) {
                    std::ofstream f(p);
                    f << "-- " << Lang::tr("Script attached to an object. 'self' is the index of this object.") << "\n"
                      << "-- " << Lang::tr("start(): once on play. update(dt): every frame.") << "\n"
                      << "--\n"
                      << "-- " << Lang::tr("Engine API: log, count,") << "\n"
                         "--    getPosition(self) -> x, y, z        setPostion(self, x, y, z)\n"
                      << "--    getRotation(self) -> rx, ry, rz     setRotation(self, rx, ry, rz) -- "
                      << Lang::tr("degrees, Z-up") << "\n"
                         "--    isKeyDown(\"W\") / (\"up\") / (\"space\")\n"
                         "--    setBool(self, name, v)  setFloat(self, name, v) setTrigger(self, name)\n"
                      << "--    getAnimState(self) -> " << Lang::tr("name of the current state") << "\n\n"
                         "function start()\n"
                         "end\n\n"
                         "function update(dt)\n"
                         "end\n";
                }
                selected->scriptPath = rel;
                sceneMessage = Lang::fmt("Script assigned: %s", rel.c_str());
            }
        }

        if (ImGui::Button(Lang::tr("Link a script..."))) {
            if (currentProjectDir.empty()) {
                sceneMessage = Lang::tr("Open or create a project first.");
            } else {
                IGFD::FileDialogConfig config;
                config.path = (std::filesystem::path(currentProjectDir) / "code").string();
                ImGuiFileDialog::Instance()->OpenDialog("LinkScriptDlg", Lang::tr("Link a script..."), ".lua", config);
            }
        }

        if (!selected->scriptPath.empty()) {
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Remove"))) selected->scriptPath.clear();
        }
        
        // ---- Source sonore ----
        // PushID : "Supprimer" existe déjà pour le script, dans la même fenêtre
        ImGui::PushID("sound");
        ImGui::Separator();
        ImGui::Text("%s", Lang::tr("Sound source"));
        SoundSource& snd = selected->sound;
        if (snd.empty()) ImGui::TextDisabled("%s", Lang::tr("(none)"));
        else             ImGui::TextWrapped("%s", snd.path.c_str());

        if (ImGui::Button(Lang::tr("Choose a sound..."))) openSoundDialog(false);

        if (!snd.empty()) {
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Remove"))) { pushUndo(); snd.path.clear(); }
            // écoute hors du Play, avec les réglages du moment : après un changement, réécouter
            if (!isPlaying) {
                ImGui::SameLine();
                const bool listening = previewSoundId != 0 && previewObjectId == selected->id;
                if (ImGui::Button(listening ? Lang::tr("Stop") : Lang::tr("Listen"))) {
                    if (listening) stopPreviewSound();
                    else startPreviewSound(*selected);
                }
            }

            // IsItemActivated : un seul Ctrl+Z pour tout un glissement du curseur
            ImGui::SliderFloat(Lang::tr("Volume"), &snd.options.volume, 0.0f, 2.0f, "%.2f");
            if (ImGui::IsItemActivated()) pushUndo();
            ImGui::SliderFloat(Lang::tr("Sound pitch"), &snd.options.pitch, 0.25f, 4.0f, "%.2f");
            if (ImGui::IsItemActivated()) pushUndo();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("1 = normal. Higher is higher-pitched and faster."));

            // DragFloatRange2 : deux valeurs liées, le min ne peut pas dépasser le max.
            // Min au moins 10 cm : en dessous, le son n'est audible que collé à l'objet
            constexpr float MIN_SOURCE_DISTANCE = 0.1f;     // mètres
            ImGui::DragFloatRange2(Lang::tr("Distances"), &snd.options.minDistance, &snd.options.maxDistance,
                                   0.1f, MIN_SOURCE_DISTANCE, 1000.0f, "min %.2f m", "max %.1f m", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemActivated()) pushUndo();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Full volume up to min, then quieter with distance. Beyond max, it stops getting quieter."));

            ImGui::SliderFloat(Lang::tr("Doppler"), &snd.options.doppler, 0.0f, 2.0f, "%.2f");
            if (ImGui::IsItemActivated()) pushUndo();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Pitch change when the sound or the listener moves fast. 1 = realistic, 0 = none (music), 2 = exaggerated."));

            // copie locale : l'instantané d'annulation doit être pris AVANT le changement
            bool loop = snd.options.loop;
            if (ImGui::Checkbox(Lang::tr("Loop"), &loop)) { pushUndo(); snd.options.loop = loop; }
            ImGui::SameLine();
            bool onStart = snd.playOnStart;
            if (ImGui::Checkbox(Lang::tr("Play on start"), &onStart)) { pushUndo(); snd.playOnStart = onStart; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Unchecked: the sound waits for a script (Engine.playObjectSound)."));
            bool ui = snd.options.ui;
            if (ImGui::Checkbox(Lang::tr("Interface sound"), &ui)) { pushUndo(); snd.options.ui = ui; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Ignores the game's pause and slow motion."));
        }
        ImGui::PopID();

        // ---- Suppression (un seul bouton) ----
        ImGui::Separator();
        if (ImGui::Button(Lang::tr("Delete this object"))) {
            if (!isSelected(selectedObjectIndex)) selectedObjects.assign(1, selectedObjectIndex);
            deleteSelection();
        }

    } else if (terrainSelected) {
        ImGui::Text("%s", Lang::tr("Terrain (ground)"));
        ImGui::SliderFloat3(Lang::tr("Position"), &terrain->position.x, -100.0f, 100.0f);
        if (ImGui::IsItemActivated()) pushUndo();
        glm::vec3 eulerDeg = terrain->getEulerDegrees();
        if (ImGui::SliderFloat3(Lang::tr("Rotation"), &eulerDeg.x, -180.0f, 180.0f)) terrain->setEulerDegrees(eulerDeg);
        if (ImGui::IsItemActivated()) pushUndo();
        ImGui::SliderFloat3(Lang::tr("Scale"), &terrain->scale.x, 0.1f, 10.0f);
        if (ImGui::IsItemActivated()) pushUndo();
    } else {
        ImGui::TextDisabled("%s", Lang::tr("No object selected"));
    }

    ImGui::End();
}

void Application::drawMaterialPanel() {
    if (!showMaterialPanel) return;

    ImGui::Begin(trWin("Materials", "materials").c_str(), &showMaterialPanel, panelFlags);

    // --- Bibliothèque ---
    ImGui::InputText("##matname", materialNameBuf, sizeof(materialNameBuf));
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("New"))) {
        pushUndo();
        selectedMaterial = createMaterial(materialNameBuf);
    }

    ImGui::BeginChild("##matlist", ImVec2(0, 110), true);
    for (size_t i = 0; i < materials.size(); ++i) {
        std::string label = materials[i]->getName() + "##m" + std::to_string(i);
        if (ImGui::Selectable(label.c_str(), selectedMaterial == static_cast<int>(i))) {
            selectedMaterial = static_cast<int>(i);
        }
    }
    ImGui::EndChild();

    if (selectedMaterial < 0 || selectedMaterial >= static_cast<int>(materials.size())) {
        ImGui::TextDisabled("%s", Lang::tr("Select or create a material."));
        ImGui::End();
        return;
    }

    // --- Suppression, avec confirmation : on dit ce qui perdra ce matériau ---
    if (ImGui::Button(Lang::tr("Delete material"))) ImGui::OpenPopup("##deletematerial");
    if (ImGui::BeginPopupModal("##deletematerial", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        int objectUses = 0, layerUses = 0;
        for (const auto& o : sceneObjects) if (o->materialIndex == selectedMaterial) ++objectUses;
        for (int layer : terrain->layerMaterial) if (layer == selectedMaterial) ++layerUses;

        ImGui::Text(Lang::tr("Delete \"%s\"?"), materials[selectedMaterial]->getName().c_str());
        ImGui::Text(Lang::tr("Used by %d object(s) and %d terrain layer(s): they will get the default material."),
                    objectUses, layerUses);
        ImGui::TextDisabled("%s", Lang::tr("Ctrl+Z brings it back."));

        bool deleted = false;
        if (ImGui::Button(Lang::tr("Confirm"))) {
            deleteMaterial(selectedMaterial);
            deleted = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();

        // le matériau affiché n'existe plus : le panneau se redessine à l'image suivante
        if (deleted) { ImGui::End(); return; }
    }

    MaterialAsset& m = *materials[selectedMaterial];
    MaterialParams& p = m.params();
    bool changed = false;

    ImGui::Separator();

    // --- Assignation à l'objet sélectionné ---
    // --- Objets utilisant ce matériau (cochable, marche dans les deux modes) ---
    ImGui::Text("%s", Lang::tr("Applied to"));

    ImGui::BeginChild("##matobjs", ImVec2(0, 130), true);
    if (sceneObjects.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("No object in the scene."));
    }
    for (size_t i = 0; i < sceneObjects.size(); ++i) {
        int matIdx = sceneObjects[i]->materialIndex;
        bool uses = (matIdx == selectedMaterial);

        const std::string& objName = sceneObjects[i]->name;
        std::string lbl = (objName.empty() ? ("Object " + std::to_string(i)) : objName)
                        + "##mo" + std::to_string(i);

        if (ImGui::Checkbox(lbl.c_str(), &uses)) {
            pushUndo();
            sceneObjects[i]->materialIndex = uses ? selectedMaterial : -1;
        }
        // Signale l'objet qui porte DÉJÀ un autre matériau.
        if (!uses && matIdx >= 0 && matIdx < static_cast<int>(materials.size())) {
            ImGui::SameLine();
            ImGui::TextDisabled("(-> %s)", materials[matIdx]->getName().c_str());
        }
    }
    ImGui::EndChild();

    if (ImGui::Button(Lang::tr("Apply to all"))) ImGui::OpenPopup("##applyall");
    if (ImGui::BeginPopupModal("##applyall", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(Lang::tr("Assign this material to all %d objects?"),
                    static_cast<int>(sceneObjects.size()));
        if (ImGui::Button(Lang::tr("Confirm"))) {
            pushUndo();
            for (auto& o : sceneObjects) o->materialIndex = selectedMaterial;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Remove from all"))) {
        pushUndo();
        for (auto& o : sceneObjects)
            if (o->materialIndex == selectedMaterial) o->materialIndex = -1;
    }

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Factors"));

    changed |= ImGui::ColorEdit3(Lang::tr("Base color"), &p.baseColor.x);
    if (ImGui::IsItemActivated()) pushUndo();
    changed |= ImGui::SliderFloat(Lang::tr("Opacity"), &p.baseColor.a, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat(Lang::tr("Metallic"), &p.metallic, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat(Lang::tr("Roughness"), &p.roughness, 0.04f, 1.0f);
    changed |= ImGui::SliderFloat(Lang::tr("AO strength"), &p.aoStrength, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat(Lang::tr("Normal strength"), &p.normalStrength, 0.0f, 3.0f);
    changed |= ImGui::ColorEdit3(Lang::tr("Emissive"), &p.emissive.x);
    changed |= ImGui::SliderFloat(Lang::tr("Emissive intensity"), &p.emissive.a, 0.0f, 10.0f);
    changed |= ImGui::SliderFloat(Lang::tr("Height scale"), &p.heightScale, 0.0f, 0.3f);
    changed |= ImGui::SliderFloat(Lang::tr("UV tiling"), &p.uvTiling, 0.1f, 50.0f);

    if (changed) m.uploadParams();

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Texture maps"));

    for (int i = 0; i < MAP_COUNT; ++i) {
        ImGui::PushID(i);
        ImGui::Text("%s", Lang::tr(MapSlotNames[i]));
        ImGui::SameLine(200);
        if (ImGui::Button(Lang::tr("Load..."))) {
            mapToLoad = i;
            IGFD::FileDialogConfig config;
            config.path = "assets";
            ImGuiFileDialog::Instance()->OpenDialog("LoadMapDlg",
                Lang::tr("Choose a texture"), ".png,.jpg,.jpeg,.tga,.bmp", config);
        }
        if (m.hasMap(i)) {
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Clear"))) m.clearMap(i);
            ImGui::TextDisabled("   %s", m.getMapPath(i).c_str());
        }
        ImGui::PopID();
    }

    ImGui::End();
}

// les raccourcis de l'éditeur, réglables dans paramètres -> controles
void Application::handleEditorShortcuts() {
    // en train d'écrire ou de choisir  une touche : les lettres ne sont pas des racoourcis 
    if (ImGui::GetIO().WantTextInput || capturingKey() || settingsOpen) return;

    if (input.wasPressed(ACTION_TOGGLE_CURSOR)) window->toggleCursorLock();
    if (isPlaying) return;

    // caméra libre (Tab) : les touches servent à voler. Sinon, en AZERTY, Ctrl (sprint)
    // + Z (avancer) annulait, et Ctrl + D (sprint à droite) dupliquait la sélection
    if (window->isCursorLocked()) return;

    // dans tous les modes : les matériaux aussi s'annulent
    if (input.wasPressed(ACTION_UNDO)) undo();
    if (input.wasPressed(ACTION_REDO)) redo();

    // le reste agit sur les objets : seulement en mode scène
    if (editorMode != EditorMode::Scene) return;
    if (input.wasPressed(ACTION_DUPLICATE)) duplicateSelection();
    if (input.wasPressed(ACTION_DELETE))    deleteSelection();
    if (input.wasPressed(ACTION_TOGGLE_ORIENTATION)) gizmoLocal = !gizmoLocal;

    for (int i = 0; i < IM_ARRAYSIZE(GIZMO_TOOLS); ++i) {
        if (input.wasPressed(GIZMO_TOOLS[i].action)) gizmoOperation = i;
    }
}

void Application::buildUI() {
    updateWorldMatrices();
    imguiLayer->beginFrame();

    ImGuiDockNodeFlags dockFlags = ImGuiDockNodeFlags_PassthruCentralNode;
    if (uiLocked) {
        dockFlags |= ImGuiDockNodeFlags_NoUndocking
                   | ImGuiDockNodeFlags_NoDockingSplit
                   | ImGuiDockNodeFlags_NoResize;
    }

    // Un ID de dockspace PAR MODE : chaque mode garde sa propre disposition.
    const ImGuiID dockspaceId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), dockFlags);

    handleEditorShortcuts();

    drawMenuBar();

    // en Play, la vue jeu : seuls la barre de menus (Stop) et le HUD restent
    const bool gameView = isPlaying && maximizeOnPlay && !showEditorInPlay;
    updateViewportRect(dockspaceId, gameView);
    commandBuffer->setGridVisible(gridVisible && !gameView);

    // en refermant la page, on enregistre tous les réglages d'un coup
    if (settingsWasOpen && ! settingsOpen) savePrefs();
    settingsWasOpen = settingsOpen;

    if (settingsOpen) {
        drawSettingsPage();    // la page recouvre tout pas de panneaux derrière
    } else if (gameView) {
        // rien : pas de panneaux, pas de fil de fer
    } else if (editorMode == EditorMode::Scene) {
        drawHierarchyPanel();
        drawInspectorPanel();
        drawLightPanel();
        drawTerrainPanel();
        drawCameraPanel();
        drawAudioPanel();
        drawScriptConsole();
        drawLuaHelpPanel();
        updateBrush();
        drawSunGizmo();
        drawEmptyIcons();
        drawGizmo();
        drawColliders();
        drawSoundRanges();
        updateViewportPick();   // après le gizmo : il a la priorité sur le clic
        drawGameInputPanel();
        drawPrefabsPanel();
    } else if (editorMode == EditorMode::Animation) {
        drawHierarchyPanel();
        drawAnimationPanel();
        drawTimelinePanel();
        drawCameraPanel();
        drawStateMachinePanel();

    } else {
        drawMaterialPanel();
        drawCameraPanel();
    }

    // État transmis au rendu, chaque frame et dans les deux modes.
    commandBuffer->setTerrainModel(terrain->getModelMatrix());
    
    // zone d'ombre qui suit le regard 
    glm::mat4 camView = camera->getViewMatrix();
    glm::vec3 camFwd = -glm::vec3(camView[0][2], camView[1][2], camView[2][2]);
    glm::vec3 camPos = camera->getPosition();

    float effRadius = shadowRadius;
    if(terrain && shadowAutoRadius) {
        float ground = terrain->heightAtWorld(camPos.x, camPos.y);
        float alt = std::max(0.0f, camPos.z - ground);
        effRadius = std::clamp(shadowRadius + alt * 1.2f, shadowRadius, 1500.0f);
    }

    glm::vec3 shadowCenter = camPos + camFwd * (effRadius * 0.6f);
    if (terrain) {
        shadowCenter.z = terrain->heightAtWorld(shadowCenter.x, shadowCenter.y);
    }

    // ancrage sur la grille des texels
    {
        glm::vec3 sdir = Math::safeNormalize(lightDirection, Math::DOWN);
        glm::vec3 sup = Math::upReference(sdir);
        
        glm::mat4 lightView = glm::lookAt(shadowCenter -sdir * (shadowRadius * 2.0f),
                                         shadowCenter, sup);
        // taille d'un texel = largeur couverte (le diamètre) / nombre de texels
        const float texel = 2.0f * shadowRadius / shadowMap->getSize();

        glm::vec3 varLightSpacePose = glm::vec3(lightView * glm::vec4(shadowCenter,1.0f));
        varLightSpacePose.x = std::floor(varLightSpacePose.x / texel) * texel;
        varLightSpacePose.y = std::floor(varLightSpacePose.y / texel) * texel;
        shadowCenter = glm::vec3(glm::inverse(lightView) * glm::vec4(varLightSpacePose, 1.0f));

    }

    lightSpaceMatrix = ShadowMap::computeLightSpace(lightDirection, shadowCenter, effRadius);

    commandBuffer->setShadow(shadowMap.get(), lightSpaceMatrix);

    VkDescriptorSet layerSets[4];
    for (int i = 0; i < 4; ++i) {
        int layerMatIdx = terrain->layerMaterial[i];
        layerSets[i] = (layerMatIdx >= 0 && layerMatIdx < static_cast<int>(materials.size()))
                     ? materials[layerMatIdx]->getSet() : defaultMaterial->getSet();
    }

    commandBuffer->setTerrainLayerSets(layerSets);
    std::vector<int> opaqueOrder, transparentOrder;

    Frustum frustum = Frustum::fromMatrix(projectionMatrix * camera->getViewMatrix());
    culledCount = 0;

    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        // Objet vide : il n'entre pas dans les lites à dessiner 
        if (sceneObjects[i]->isEmpty()) continue;
        // --- Frustum culling : boîte locale transformée dans le monde. ---
        if (frustumCullingEnabled) {
            const auto& mesh = sceneObjects[i]->getMesh();
            if (mesh) {
                glm::mat4 varModel = sceneObjects[i]->getModelMatrix();
                glm::vec3 lo = mesh->getBoundsMin();
                glm::vec3 hi = mesh->getBoundsMax();

                glm::vec3 wmin(Math::INF), wmax(-Math::INF);
                for (int c = 0; c < 8; ++c) {
                    glm::vec3 corner((c & 1) ? hi.x : lo.x,
                                     (c & 2) ? hi.y : lo.y,
                                     (c & 4) ? hi.z : lo.z);
                    glm::vec3 w = glm::vec3(varModel * glm::vec4(corner, 1.0f));
                    wmin = glm::min(wmin, w);
                    wmax = glm::max(wmax, w);
                }

                if (!frustum.intersectsAABB(wmin, wmax)) { ++culledCount; continue; }
            }
        }

        int layerMatIdx = sceneObjects[i]->materialIndex;
        bool transp = false;
        if (layerMatIdx >= 0 && layerMatIdx < static_cast<int>(materials.size())) {
            transp = materials[layerMatIdx]->isTransparent();
        }
        (transp ? transparentOrder : opaqueOrder).push_back(i);
    }

    std::sort(transparentOrder.begin(), transparentOrder.end(), [&](int a, int b) {
        glm::vec3 da = sceneObjects[a]->position - camPos;
        glm::vec3 db = sceneObjects[b]->position - camPos;
        return glm::dot(da, da) > glm::dot(db, db);   // du plus loin au plus proche
    });

    // mode anim : le perso seul, pas de terrain
    if (editorMode == EditorMode::Animation) {
        opaqueOrder.clear();
        transparentOrder.clear();
        if (animTargetIndex >= 0 && animTargetIndex <static_cast<int>(sceneObjects.size()))
            opaqueOrder.push_back(animTargetIndex);
    }
    commandBuffer->setTerrainVisible(editorMode != EditorMode::Animation && terrainVisible);

    commandBuffer->setDrawOrder(opaqueOrder, transparentOrder);

    drawnCount = static_cast<int>(opaqueOrder.size() + transparentOrder.size());

    commandBuffer->setSkinned(skinnedPipeline->getHandle(), skinnedPipeline->getLayout());
    
    // Le ciel est à l'infini : on retire la TRANSLATION de la vue avant d'inverser.
    // Sinon, caméra loin de l'origine (ou grand far plane) = annulation catastrophique
    // en float32 dans sky.frag, et le ciel se pixellise en gros carrés.
    glm::mat4 skyView = glm::mat4(glm::mat3(camera->getViewMatrix()));
    commandBuffer->setSkyMatrix(glm::inverse(projectionMatrix * skyView));
    commandBuffer->setSkyExposure(exposure);

    drawStartupPanel();
    drawFileDialogs();
    if (!settingsOpen) drawFpsCounter();     // il recouvrirait le bouton fermer
    drawQuitPopup();
    drawRestartPopup();
    drawHud();
}

void Application::drawLightPanel() {
    if (!showLightPanel) return;

    ImGui::Begin(trWin("Lighting", "lighting").c_str(), &showLightPanel, panelFlags);

    ImGui::Text("%s", Lang::tr("Directional light"));
    ImGui::SliderFloat3(Lang::tr("Direction"), &lightDirection.x, -1.0f, 1.0f);
    ImGui::ColorEdit3(Lang::tr("Color"), &lightColor.x);
    ImGui::SliderFloat(Lang::tr("Intensity"), &lightIntensity, 0.0f, 3.0f);
    ImGui::SliderFloat(Lang::tr("Ambient"), &ambientStrength, 0.0f, 1.0f);
    ImGui::SliderFloat(Lang::tr("Shadow strength"), &shadowStrength, 0.0f, 1.0f);
    ImGui::SliderFloat(Lang::tr("Environment intensity"), &shininess, 0.0f, 3.0f);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Environment"));
    if (environment->getPath().empty()) ImGui::TextDisabled("%s", Lang::tr("(default sky)"));
    else                                ImGui::TextWrapped("%s", environment->getPath().c_str());
    if (ImGui::Button(Lang::tr("Load an environment..."))) {
        IGFD::FileDialogConfig config; config.path = "assets/textures";
        ImGuiFileDialog::Instance()->OpenDialog("LoadEnvDlg",
            Lang::tr("Choose an environment image (equirectangular)"), ".hdr,.jpg,.jpeg,.png", config);
    }
    if (ImGui::Checkbox(Lang::tr("Show sky"), &showSky)) {
        commandBuffer->setSky(skyRenderer.get(), showSky);
    }

    ImGui::End();
}

void Application::updateViewportRect(ImGuiID dockspaceId, bool gameView) {
    // en dessous de cette taille (pixels), la vue est trop petite pour ses incrustations
    constexpr float VIEWPORT_MIN_SIZE = 150.0f;

    // par défaut : toute la fenêtre sous la barre des menus
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    viewportPos = vp->WorkPos;
    viewportSize = vp->WorkSize;
    viewportVisible = true;
    if (gameView) return;       // vue jeu : aucun paneau, toute la fenêtre est la vue

    const ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(dockspaceId);
    if (!central) return;
    viewportPos = central->Pos;
    viewportSize = central->Size;

    // une fenêtre ancrée au centre (l'import, par exmple) recouvre toute la vue 
    const bool covered = central->Windows.Size > 0;
    const bool tooSmall = viewportSize.x < VIEWPORT_MIN_SIZE || viewportSize.y < VIEWPORT_MIN_SIZE;
    viewportVisible = !covered && !tooSmall;
}

void Application::drawFpsCounter() {
    if (!showFpsCounter && !showProfiler) return;

    if (!viewportVisible) return;   // vue recouverte : il flotterait au-dessus d'une fenêtre 

    ImGuiIO& io = ImGui::GetIO();

    // en haut à gauche de la vue 3D, comme les statistiques de Blender : le gizmo a le coin droit
    constexpr float MARGIN = 10.0f;         // écrat avec les bords de la vue (pixels)
    constexpr float BG_ALPHA = 0.35f;       // fond semi-transparent : la scène reste visible derrière
    ImGui::SetNextWindowPos(ImVec2(viewportPos.x + MARGIN, viewportPos.y + MARGIN), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(BG_ALPHA);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration
                           | ImGuiWindowFlags_NoDocking
                           | ImGuiWindowFlags_AlwaysAutoResize
                           | ImGuiWindowFlags_NoSavedSettings
                           | ImGuiWindowFlags_NoFocusOnAppearing
                           | ImGuiWindowFlags_NoNav
                           | ImGuiWindowFlags_NoMove
                           | ImGuiWindowFlags_NoBringToFrontOnFocus;    // reste sous les fenêtres flottantes

    if (ImGui::Begin("FPS Overlay", nullptr, flags)) {
        ImGui::Text(Lang::tr("%.1f FPS"), io.Framerate);
        ImGui::Text(Lang::tr("%.2f ms/frame"), 1000.0f / io.Framerate);

        // détail par étape : ce qui coûte vraiment, en millisecondes (les FPS trompent)
        if (showProfiler) {
            ImGui::Separator();
            const double total = std::max(profiler.total(), 0.001);
            for (int s = 0; s < FrameProfiler::Count; ++s) {
                const double ms = profiler.average(s);
                const double share = ms / total;
                constexpr double SLOW_SHARE = 0.3;      // plus de 30% de l'image : mis en avant
                const ImVec4 color = share > SLOW_SHARE ? asVec4(palette().profilerSlow) : ImGui::GetStyleColorVec4(ImGuiCol_Text);
                ImGui::TextColored(color, "%6.2f ms %3.0f%%  %s", ms, 100.0 * share, Lang::tr(FrameProfiler::name(s)));
            }
            ImGui::Separator();
            ImGui::Text(Lang::tr("Objects: %d   drawn: %d   culled: %d"),
                        static_cast<int>(sceneObjects.size()), drawnCount, culledCount);
            ImGui::Checkbox(Lang::tr("Frustum culling"), &frustumCullingEnabled);
        }
    }
    ImGui::End();
}

void Application::drawScriptConsole() {
    if (!showScriptConsole) return;

    ImGui::Begin(trWin("Script console", "scriptconsole").c_str(), &showScriptConsole, panelFlags);

    ImGui::TextWrapped(Lang::tr("Camera: %s"), camDebug.c_str());
    ImGui::Separator();

    ImGui::TextWrapped(Lang::tr("Status: %s"),
                       scriptStatus.empty() ? Lang::tr("(not started yet)") : scriptStatus.c_str());
    ImGui::Text(Lang::tr("Active script: %s"),
                (scripts && scripts->hasScript()) ? Lang::tr("yes") : Lang::tr("no"));
    ImGui::Separator();

    if (!scripts || scripts->getLog().empty()) {
        ImGui::TextDisabled("%s", Lang::tr("(no message)"));
    } else {
        ImGui::TextUnformatted(scripts->getLog().c_str());
    }

    ImGui::Separator();
    if (ImGui::Button(Lang::tr("Clear")) && scripts) scripts->clearLog();

    ImGui::End();
}

// l'aide de l'api lua, lue dans la même liste que celle qui enregistre les fonctions 
void Application::drawLuaHelpPanel() {
    if (!showLuaHelpPanel) return;

    ImGui::Begin(trWin("Lua help", "luahelp").c_str(), &showLuaHelpPanel, panelFlags);

    // recherche: un bout de nom, ou un mot de la description dans la langue affiché 
    ImGui::SetNextItemWidth(-FLT_MIN);      // tout la largeur du panneau
    ImGui::InputTextWithHint("##search", Lang::tr("Search..."), &luaHelpSearch);
    const std::string search = lowercase(luaHelpSearch);

    // Toute l'aide dans un fichier, à lire hors moteur (github, éditeur de texte, peut-être d'autres trucs mais la je ne sais pas)
    if (ImGui::Button(Lang::tr("Export to docs/API_LUA.md"))) {
        luaHelpMessage = ScriptEngine::writeApiMarkdown(LUA_API_DOC_FILE)
                        ? Lang::fmt("Written: %s", LUA_API_DOC_FILE)
                        : Lang::fmt("Cannot write %s", LUA_API_DOC_FILE);
    }
    if (!luaHelpMessage.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", luaHelpMessage.c_str());
    }

    std::string_view category;      // la catégorie en cours, vide au départ
    bool categoryOpen = false;      // sa section déplié ? ou non

    for (const LuaApiEntry& entry : ScriptEngine::apiList()) {
        const char* description = Lang::tr(entry.description);

        // pendant la recherche on ne prends que ce qui correspond 
        if (!search.empty()
            && lowercase(entry.name).find(search) == std::string::npos
            && lowercase(description).find(search) == std::string::npos) continue;
        
        // première fonction d'une nouvelle catégorie  :son titre est repliable 
        // pendant une recherche, les sections s'ouvrent seules pour montrer les résultat
        if (category != entry.category) {
            category = entry.category;
            if (!search.empty()) ImGui::SetNextItemOpen(true);
            categoryOpen = ImGui::CollapsingHeader(Lang::tr(entry.category));
        }
        if (!categoryOpen) continue;

        ImGui::PushID(entry.name);      // chaque bouton copier doit être distinct

        // la signature, dasn la couleur d'accent du thème, puis celle renvoyé 
        const std::string signature = std::string("Engine.") + entry.name + "(" + entry.params + ")";
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", signature.c_str());
        if (entry.returns[0] != '\0') {
            ImGui::SameLine();
            ImGui::TextDisabled("-> %s", Lang::tr(entry.returns));
        }
        ImGui::TextWrapped("%s", description);

        // l'exemple, avec un bouton qui le copie 
        if (ImGui::SmallButton(Lang::tr("Copy"))) ImGui::SetClipboardText(entry.example);
        ImGui::SameLine();
        ImGui::TextUnformatted(entry.example);
        ImGui::Spacing();

        ImGui::PopID();
    }
    ImGui::End();
}

// une case de touche (Paramètres -> Contrôles et Contrôles du jeu). PushID : plusieurs cases par ligne
Application::BindingClick Application::bindingCell(const char* id, const std::string& name, bool waiting, bool empty) {
    BindingClick click = BindingClick::None;
    ImGui::PushID(id);
    const float clearWidth = ImGui::GetFrameHeight();   // un bouton carré
    const float buttonWidth = ImGui::GetContentRegionAvail().x - clearWidth - ImGui::GetStyle().ItemSpacing.x;

    // en attente : l'invite, dans la couleur de la palette, sur le bouton lui-même
    if (waiting) ImGui::PushStyleColor(ImGuiCol_Text, asVec4(palette().textPrompt));
    const std::string label = (waiting ? std::string(Lang::tr("Press...")) : name) + "##bind";
    if (ImGui::Button(label.c_str(), ImVec2(buttonWidth, 0.0f))) click = BindingClick::Button;
    if (waiting) ImGui::PopStyleColor();
    if (waiting && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Click again to cancel"));

    ImGui::SameLine();
    ImGui::BeginDisabled(empty);
    // Alt+Maj+; = × sur linux en tout cas
    if (ImGui::Button("×", ImVec2(clearWidth, 0.0f))) click = BindingClick::Clear;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", Lang::tr("No key for this action"));

    ImGui::PopID();
    return click;
}

void Application::drawSettingsControls() {
    // les touches de l'éditeur (pas celles du jeu : elles appartiennent au projet, panneau Contrôles du jeu)

    if (input.gamepadConnected()) {
        ImGui::TextDisabled(Lang::tr("Gamepad: %s"), input.gamepadName().c_str());
    } else {
        ImGui::TextDisabled("%s", Lang::tr("No gamepad detected"));
    }
    // un préréglage change aussi les gestes de souris (page Nav)
    if (EditorPresetCombo(input, editorNav)) {
        rebindAction = -1;
        savePrefs();
    }
    ImGui::Separator();

    // capture de la nouvelle touche / du nouveau bouton : la case attendue affiche l'invite (bindingCell).
    // Échap est une touche comme les autres : on annule en recliquant sur la case
    if (rebindAction >= 0) {
        InputBinding& bind = input.binding(rebindAction);
        if (rebindPad) {
            const int b = InputMap::pollAnyPadButton();
            if (b >= 0) { bind.padButton = b; rebindAction = -1; savePrefs(); }
        } else {
            const int k = InputMap::pollAnyKey(window->getHandle());
            // Ctrl / Maj / Alt seuls ne font pas un raccourci : on attend la touche qui va avec
            const bool onlyModifier = InputMap::isShortcut(rebindAction) && InputMap::modifierBit(k) != 0;
            if (k >= 0 && !onlyModifier) {
                // la nouvelle touche remplace tout le clavier : ce qu'on voit est ce qui marche
                bind.key = k;
                bind.altKey = -1;
                bind.mods = InputMap::isShortcut(rebindAction) ? InputMap::heldMods(window->getHandle()) : 0;
                rebindAction = -1;
                savePrefs();
            }
        }
    }

    if (ImGui::BeginTable("##bindings", 3,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders)) {
        ImGui::TableSetupColumn(Lang::tr("Action"),  ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(Lang::tr("Key"),     ImGuiTableColumnFlags_WidthFixed, 130.0f);
        ImGui::TableSetupColumn(Lang::tr("Gamepad"), ImGuiTableColumnFlags_WidthFixed, 150.0f);
        ImGui::TableHeadersRow();

        for (int i = 0; i < ACTION_COUNT; ++i) {
            ImGui::PushID(i);
            InputBinding& bind = input.binding(i);

            // une ligne de titre avant chaque partie
            if (i == 0 || i == ACTION_FIRST_SHORTCUT) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::SeparatorText(Lang::tr(i == 0 ? "Camera": "Shortcuts"));
            }
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(Lang::tr(bind.label));

            // clic : capturer (recliquer annule). Croix : plus de touche
            ImGui::TableSetColumnIndex(1);
            const bool waitingKey = rebindAction == i && !rebindPad;
            switch (bindingCell("key", InputMap::shortcutName(bind), waitingKey, bind.key < 0 && bind.altKey < 0)) {
                case BindingClick::Button: rebindAction = waitingKey ? -1 : i; rebindPad = false; break;
                case BindingClick::Clear:  bind.key = -1; bind.altKey = -1; bind.mods = 0; rebindAction = -1; savePrefs(); break;
                case BindingClick::None:   break;
            }

            ImGui::TableSetColumnIndex(2);
            const bool waitingPad = rebindAction == i && rebindPad;
            switch (bindingCell("pad", InputMap::padButtonName(bind.padButton), waitingPad, bind.padButton < 0)) {
                case BindingClick::Button: rebindAction = waitingPad ? -1 : i; rebindPad = true; break;
                case BindingClick::Clear:  bind.padButton = -1; rebindAction = -1; savePrefs(); break;
                case BindingClick::None:   break;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    ImGui::Separator();
    if (ImGui::Button(Lang::tr("Reset to defaults"))) {
        input.resetDefaults();
        savePrefs();
    }

}

// Réglages audio du jeu, propres à la scène : ils sont enregistrés dans scene.json
void Application::drawAudioPanel() {
    if (!showAudioPanel) return;
    ImGui::Begin(trWin("Audio", "audio").c_str(), &showAudioPanel, panelFlags);

    // le temps du jeu : Engine.setTimeScale (0 = pause, 0.3 = ralenti, 2 = accéléré)
    ImGui::SeparatorText(Lang::tr("Game time"));
    ImGui::Checkbox(Lang::tr("Effects follow game time"), &gameAudio.effectsFollowTime);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Paused with the game, slower and lower in slow motion. Interface sounds (ui = true) are never affected."));
    ImGui::Checkbox(Lang::tr("Music follows game time"), &gameAudio.musicFollowsTime);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Unchecked: the music keeps playing in the pause menu and keeps its speed in slow motion."));

    ImGui::End();
}

void Application::drawCameraPanel() {
    if (!showCameraPanel) return;

    ImGui::Begin(trWin("Camera", "camera").c_str(), &showCameraPanel, panelFlags);

    ImGui::Text("%s", Lang::tr("Exposure"));
    ImGui::SliderFloat("##exposition", &exposure, 0.01f, 5.0f, "%.3f", ImGuiSliderFlags_Logarithmic);
    if (ImGui::IsItemActivated()) pushUndo();

    ImGui::Separator();

    glm::vec3 p = camera->getPosition();
    ImGui::Text(Lang::tr("Position: %.2f  %.2f  %.2f"), p.x, p.y, p.z);
    ImGui::Text(Lang::tr("Yaw / Pitch: %.1f  %.1f"), camera->getYaw(), camera->getPitch());
    ImGui::Text(Lang::tr("Field of view: %.1f"), camera->getFov());
    ImGui::TextDisabled(Lang::tr("Orbit distance: %.2f"), orbitDistance);
    
    // ---- Caméra de jeu ----
    ImGui::SeparatorText(Lang::tr("Game camera"));    
    const char* modes[] = { Lang::tr("Editor camera"), Lang::tr("Third person"), Lang::tr("First person"), Lang::tr("Top-down") };
    int mode = static_cast<int>(gameCamera.mode);
    if (ImGui::Combo(Lang::tr("Mode"), &mode, modes, 4)) gameCamera.mode = static_cast<GameCamera::Mode>(mode);

    if (gameCamera.mode != GameCamera::Mode::Editor) {
        const int ti = indexOfObject(gameCamera.targetId);
        if (ImGui::BeginCombo(Lang::tr("Target"), ti >= 0 ? sceneObjects[ti]->name.c_str() : Lang::tr("(none)"))) {
            for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
                ImGui::PushID(i);
                if (ImGui::Selectable(sceneObjects[i]->name.c_str(), i == ti)) gameCamera.targetId = sceneObjects[i]->id;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        const bool firstPerson = gameCamera.mode == GameCamera::Mode::FirstPerson;
        if (!firstPerson) ImGui::DragFloat(Lang::tr("Distance"), &gameCamera.distance, 0.05f, 0.5f, 100.0f, "%.2f m");
        ImGui::DragFloat(firstPerson ? Lang::tr("Eye height") : Lang::tr("Height"), &gameCamera.height, 0.02f, -5.0f, 10.0f, "%.2f m");
        ImGui::DragFloat(gameCamera.mode == GameCamera::Mode::TopDown ? Lang::tr("Fixed angle") : Lang::tr("Pitch"),
                         &gameCamera.pitch, 0.5f, -Camera::PITCH_LIMIT, Camera::PITCH_LIMIT, "%.0f deg");
        if (gameCamera.mode != GameCamera::Mode::TopDown) {     // vue de dessus : angle fixe, on ne regarde pas autour
            ImGui::DragFloat(Lang::tr("Mouse sensitivity"), &gameCamera.mouseSensitivity, 0.005f, 0.02f, 1.0f, "%.3f deg/px");
            ImGui::DragFloat(Lang::tr("Stick speed"), &gameCamera.stickSpeed, 1.0f, 20.0f, 500.0f, "%.0f deg/s");
            ImGui::Checkbox(Lang::tr("Invert vertical axis"), &gameCamera.invertY);
        }
        if (!firstPerson) {     // à la première personne, la caméra est déjà dans la tête
            ImGui::Checkbox(Lang::tr("Listen from the target"), &gameCamera.listenFromTarget);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("Sounds are heard from the target's head instead of the camera. Left and right still follow the screen."));
            }
        }
        if (ti < 0) {
            ImGui::TextColored(asVec4(palette().textWarning), "%s", Lang::tr("No target: the editor camera stays in Play."));
        }
    }

    ImGui::End();
}

void Application::drawQuitPopup() {
    if (askQuit) {
        ImGui::OpenPopup(trWin("Quit?", "quit").c_str());
        askQuit = false;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal(trWin("Quit?", "quit").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s", Lang::tr("Close the engine?"));
        if (currentProjectDir.empty()) {
            ImGui::TextDisabled("%s", Lang::tr("No project open: nothing will be saved."));
        } else {
            ImGui::TextDisabled(Lang::tr("Project: %s"), currentProjectDir.c_str());
        }
        ImGui::Separator();

        if (!currentProjectDir.empty()) {
            if (ImGui::Button(Lang::tr("Save and quit"), ImVec2(180, 0))) {
                saveScene();
                quitting = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
        }

        if (ImGui::Button(Lang::tr("Quit without saving"), ImVec2(190, 0))) {
            quitting = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();

        if (ImGui::Button(Lang::tr("Cancel"), ImVec2(100, 0))) {
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void Application::drawAnimationPanel() {
    if(!showAnimationPanel) return;
    ImGui::Begin(trWin("Animation", "animation").c_str(), &showAnimationPanel, panelFlags);

    if (selectedObjectIndex < 0 || selectedObjectIndex >= static_cast<int>(sceneObjects.size())) {
        ImGui::TextDisabled("%s", Lang::tr("Select an object."));
        ImGui::End();
        return;
    }

    auto& obj =sceneObjects[selectedObjectIndex];
    int meshIdx = obj->meshIndex;
    if (meshIdx < 0 || meshIdx >= static_cast<int>(availableMeshes.size()) || !availableMeshes[meshIdx]->isSkinned()) {
        ImGui::TextDisabled("%s", Lang::tr("This object has no skeleton."));
        ImGui::End();
        return;
    }

    auto& mesh = availableMeshes[meshIdx];
    const auto& clips = mesh->getClips();

    ImGui::TextDisabled("%d %s", static_cast<int>(mesh->getSkeleton().skinnedCount()),Lang::tr("bones"));

    if (ImGui::Button(Lang::tr("Load animation (FBX)..."))) {
        IGFD::FileDialogConfig config;
        config.path = ".";
        ImGuiFileDialog::Instance()->OpenDialog("LoadAnimDlg", Lang::tr("Load animation (FBX)..."), ".fbx,.gltf,.glb,.dae", config);
    }

    ImGui::Separator();

    if (clips.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("No clip. Load an animation file."));
    } else {
        
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##animfilter", Lang::tr("Search..."), animFilter, sizeof(animFilter));

        // comparaison insensible à la casse, sur un fragment quelconque du nom
        auto matches = [&](const std::string& name) {
            if (animFilter[0] == '\0') return true;
            std::string a = name, b = animFilter;
            std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return std::tolower(c); });
            std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return std::tolower(c); });
            return a.find(b) != std::string::npos;
        };

        int nbVisibles = 0;
        for (int k = 0; k < static_cast<int>(clips.size()); ++k) {
            if (matches(clips[k].name)) ++nbVisibles;
        }
        ImGui::TextDisabled("%d / %d %s", nbVisibles, static_cast<int>(clips.size()), Lang::tr("clips"));

        if (ImGui::BeginListBox("##clipslist", ImVec2(-1.0f, 160.0f))) {
            if (matches(Lang::tr("Bind pose"))) {
                if (matches(Lang::tr("Bind pose"))) {
                    if (ImGui::Selectable(Lang::tr("Bind pose"), obj->animClip < 0)) {
                        obj->playClip(-1, 0.0f);
                    }
                }
            }
            for (int k = 0; k <static_cast<int>(clips.size()); ++k) {
                if (!matches(clips[k].name)) continue;

                std::string label = clips[k].name + "##clip" + std::to_string(k);
                if (ImGui::Selectable(label.c_str(), obj->animClip == k)) {
                    obj->playClip(k, obj->animBlendDuration);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%.2f s   %d %s", clips[k].duration, static_cast<int>(clips[k].channels.size()), Lang::tr("channels"));
                }
            }
            ImGui::EndListBox();
        }


        if (obj->animClip >= 0 && obj->animClip < static_cast<int>(clips.size())) {
            const AnimationClip& c= clips[obj->animClip];
            ImGui::Checkbox(Lang::tr("Playing"), &obj->animPlaying);
            ImGui::SameLine();
            ImGui::Checkbox(Lang::tr("Loop"), &obj->animLoop);
            ImGui::SameLine();
            ImGui::Checkbox(Lang::tr("In place"), &mesh->getClipsMutable()[obj->animClip].inPlace);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("The body no longer moves away: the movement comes from the physics, not the animation."));
            }
            ImGui::DragFloat(Lang::tr("Speed"), &obj->animSpeed, 0.01f, -3.0f, 3.0f, "%.2f");
            ImGui::SliderFloat(Lang::tr("Time"), &obj->animTime, 0.0f, c.duration > 0.0f ? c.duration : 1.0f, "%.2f s");
            ImGui::DragFloat(Lang::tr("Blend time"), &obj->animBlendDuration, 0.01f, 0.0f, 1.0f, "%.2f s");
            ImGui::TextDisabled("%s : %.2f s, %d %s", c.name.c_str(),c.duration, static_cast<int>(c.channels.size()), Lang::tr("channels"));

            // suppression, avec confirmation : Ctrl+Z ne peut pas la défaire
            if (!isPlaying && ImGui::Button(Lang::tr("Delete clip"))) {
                clipToDelete = obj->animClip;
                ImGui::OpenPopup("###deleteclip");
            }
        }
    }

    // fenêtre de confirmation, hors du bloc du clip : elle reste ouverte même si la sélection change
    const std::string title = std::string(Lang::tr("Delete clip?")) + "###deleteclip";
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool valid = clipToDelete >= 0 && clipToDelete < static_cast<int>(clips.size());
        if (valid) {
            ImGui::TextUnformatted(Lang::fmt("Delete the clip '%s'?", clips[clipToDelete].name.c_str()).c_str());
            ImGui::TextDisabled("%s", Lang::tr("Objects playing it return to the bind pose. Saving makes it permanent."));
        }
        if (ImGui::Button(Lang::tr("Remove")) && valid) {
            deleteClip(meshIdx, clipToDelete);
            clipToDelete = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel")) || !valid) {
            clipToDelete = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::End();
}

void Application::drawTimelinePanel() {
    if (!showTimelinePanel) return;
    ImGui::Begin(trWin("Timeline", "timeline").c_str(), &showTimelinePanel, panelFlags);

    if (animTargetIndex < 0 || animTargetIndex >= static_cast<int>(sceneObjects.size())) {
        ImGui::TextDisabled("%s", Lang::tr("No animated object."));
        ImGui::End();
        return;
    }

    auto& obj = sceneObjects[animTargetIndex];
    const auto& mesh = availableMeshes[obj->meshIndex];
    const auto& clips = mesh->getClips();

    if (obj->animClip < 0 || obj->animClip >= static_cast<int>(clips.size())) {
        ImGui::TextDisabled("%s", Lang::tr("Selecte a clip in the Animation panel."));
        ImGui::End();
        return;
    }

    const AnimationClip& clip = clips[obj->animClip];
    float dur = (clip.duration > 0.0f) ? clip.duration : 1.0f;

    // transport
    if (ImGui::Button(obj->animPlaying ? "||" : ">", ImVec2(32, 0))) obj->animPlaying = !obj->animPlaying;
    ImGui::SameLine();
    if (ImGui::Button("|<", ImVec2(32, 0))) obj->animTime = 0.0f;
    ImGui::SameLine();
    ImGui::Checkbox(Lang::tr("Loop"), &obj->animLoop);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::DragFloat(Lang::tr("Speed"), &obj->animSpeed, 0.01f, -3.0f, 3.0f, "x%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled("%.2f / %.2f s  (%d / %d)", obj->animTime, dur,
        static_cast<int>(obj->animTime * clip.fps), static_cast<int>(dur * clip.fps));
    
    // pistes 
    const float trackH = 46.0f;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    if (width < 40.0f) {ImGui::End(); return; }

    ImVec2 p1 = ImVec2(p0.x + width, p0.y + trackH);
    ImDrawList* dl =ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(28, 28, 32, 255), 3.0f);
    dl->AddRect(p0, p1, IM_COL32(70, 70, 80, 255), 3.0f);

    // Graduations : une par seconde, plus fines toutes les 0.1 s si la place le permet.
    // On compte en entiers (i) au lieu d'additionner des 0.1 : une somme de flottants
    // dérive (0.1 + 0.1 + ... donne 0.99999 et pas 1) et rattait des graduations.
    float pxPerSec = width / dur;
    const int ticksPerSecond = (pxPerSec > 300.0f) ? 10 : 1;
    const int tickCount = static_cast<int>(dur * ticksPerSecond + ANIM_TIME_EPSILON);
    for (int i = 0; i <= tickCount; ++i) {
        float t = static_cast<float>(i) / ticksPerSecond;
        float x = p0.x + (t / dur) * width;
        bool major = (i % ticksPerSecond == 0);     // pile sur uen seconde entière
        dl->AddLine(ImVec2(x, p1.y - (major ? 14.0f : 7.0f)), ImVec2(x, p1.y), IM_COL32(110, 110, 120, 255));
        if (major && pxPerSec > 40.0f) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%.0f", t);
            dl->AddText(ImVec2(x +3.0f, p0.y + 3.0f), IM_COL32(150, 150, 160, 255), buf);
        }
    }

    // tête de lecture
    float headX = p0.x + (obj->animTime / dur) * width;
    const ImU32 headColor = palette().playhead;
    dl->AddLine(ImVec2(headX - 6.0f, p0.y), ImVec2(headX, p1.y), headColor, 2.0f);
    dl->AddTriangleFilled(ImVec2(headX - 6.0f, p0.y), ImVec2(headX + 6.0f, p0.y), ImVec2(headX, p0.y +9.0f), headColor);

    // marqueurs de notification
    auto& clipsMut = availableMeshes[obj->meshIndex]->getClipsMutable();
    AnimationClip& clipMut = clipsMut[obj->animClip];

    for (int n = 0; n < static_cast<int>(clipMut.notifies.size()); ++n) {
        float nx = p0.x + (clipMut.notifies[n].time / dur) * width;
        bool sel = (n == animSelectedNotify);
        const ImU32 col = sel ? palette().notifySelected : palette().notify;
        // selectionné : couleur, mais auyssi trait plus épais et point plus gros (pixels)
        constexpr float DOT_RADIUS = 5.0f;
        constexpr float DOT_RADIUS_SELECTED = 7.5f;

        dl->AddLine(ImVec2(nx, p0.y + 12.0f), ImVec2(nx, p1.y), col, sel ? 3.0f : 2.0f);
        dl->AddCircleFilled(ImVec2(nx, p0.y + 12.0f), sel ? DOT_RADIUS_SELECTED : DOT_RADIUS, col);
        dl->AddText(ImVec2(nx + 7.0f, p0.y + 16.0f), col, clipMut.notifies[n].name.c_str());
    }

    // zone cliquable
    ImGui::InvisibleButton("##track", ImVec2(width, trackH), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    float mouseT = std::clamp((ImGui::GetIO().MousePos.x - p0.x) / width, 0.0f, 1.0f) * dur;
    // le clic droit pose une notification à l'endroit de la souris 
    if ( ImGui::IsItemClicked(ImGuiMouseButton_Right) && animNotifyName[0] != '\0') {
        clipMut.notifies.push_back({ mouseT, std::string(animNotifyName) });
        animSelectedNotify = static_cast<int>(clipMut.notifies.size()) - 1;
    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        animSelectedNotify = -1;
        float best = 8.0f / width * dur;
        for (int n = 0; n < static_cast<int>(clipMut.notifies.size()); ++n) {
            float d = std::abs(clipMut.notifies[n].time - mouseT);
            if (d < best) {
                best = d;
                animSelectedNotify = n;
            }
        }
        animDraggingNotify =(animSelectedNotify >= 0);
        if (!animDraggingNotify) obj->animPlaying = false;
    }

    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (animDraggingNotify && animSelectedNotify >=0 && animSelectedNotify < static_cast<int>(clipMut.notifies.size())) {
            clipMut.notifies[animSelectedNotify].time = mouseT;
        } else {
            obj->animTime = mouseT;
        }
    }

    if (ImGui::IsItemDeactivated()) animDraggingNotify = false;

    ImGui::Separator();
    ImGui::SetNextItemWidth(140.0f);
    ImGui::InputText(Lang::tr("Notify name"), animNotifyName, sizeof(animNotifyName));
    ImGui::SameLine();
    ImGui::TextDisabled("%s", Lang::tr("Right-click the track to add"));

    if (animSelectedNotify >= 0 && animSelectedNotify < static_cast<int>(clipMut.notifies.size())) {
        AnimNotify& note = clipMut.notifies[animSelectedNotify];
        ImGui::SetNextItemWidth(140.0f);
        ImGui::DragFloat(Lang::tr("Notify time"), &note.time, 0.005f, 0.0f, dur, "%.3f s");
        ImGui::SameLine();
        ImGui::TextDisabled("%s %d", Lang::tr("frame"), static_cast<int>(note.time * clipMut.fps));
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Delete notify"))) {
            clipMut.notifies.erase(clipMut.notifies.begin() + animSelectedNotify);
            animSelectedNotify = -1;
        }
    }
    
    ImGui::End();
}

void Application::drawPrefabsPanel() {
    if (!showPrefabsPanel) return;
    ImGui::Begin(trWin("Prefabs", "prefabs").c_str(), &showPrefabsPanel, panelFlags);

    if (prefabNames.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("No prefab. Select an object, then Create prefab in the Inspector."));
        ImGui::End();
        return;
    }

    ImGui::TextDisabled("%s", Lang::tr("Double-click: place it at the center of the view. Right-click: delete."));
    bool openDelete = false;
    for (const auto& name : prefabNames) {
        ImGui::Selectable(name.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !isPlaying) {
            pushUndo();
            const int index = instantiatePrefab(name, orbitTarget);   // là où regarde la caméra
            if (index >= 0) selectObject(index, false, false);
                }
        if (!isPlaying && ImGui::BeginPopupContextItem()) {     // clic droit sur le nom
            if (ImGui::MenuItem(Lang::tr("Delete prefab"))) {
                prefabToDelete = name;
                openDelete = true;
            }
            ImGui::EndPopup();
        }
    }

    // confirmation, hors de la boucle : la liste change quand on supprime
    if (openDelete) ImGui::OpenPopup("###deleteprefab");
    const std::string title = std::string(Lang::tr("Delete prefab?")) + "###deleteprefab";
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(Lang::fmt("Delete the prefab '%s'?", prefabToDelete.c_str()).c_str());
        ImGui::TextDisabled("%s", Lang::tr("Objects already placed stay in the scene. Ctrl+Z cannot undo this."));
        if (ImGui::Button(Lang::tr("Remove"))) {
            deletePrefab(prefabToDelete);
            prefabToDelete.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) {
            prefabToDelete.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// le HUD des scripts : un écran de 1920 x 1080, étiré à la taille de la fenêtre.
// Dessiné derrière les panneaux de l'éditeur, devant la scène 
void Application::drawHud() {
    if (!isPlaying || !scripts) return;

    // ombre portée sous les textes : elle les garde lisibles sur un fond clair (ciel, neige)
    constexpr float SHADOW_OFFSET = 0.05f;      // décalage vers le bas à droite, en fraction de la taille du texte...
    constexpr float SHADOW_MIN = 1.0f;          // ...mais au moins 1 pixel, sinon elle disparaît sur un petit texte
    constexpr float SHADOW_OPACITY = 0.6f;      // noire, à 60 % de l'opacité du texte
    const ImU32 MISSING_IMAGE = IM_COL32(255, 0, 255, 255);     // magenta : la couleur des textures manquantes

    ImFont* font = imguiLayer->getHudFont();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // facteurs d'étirement : un pixel du HUD vaut sx pixels de la fenêtre en largeur, sy en hauteur
    const float sx = vp->WorkSize.x / ScriptEngine::HUD_WIDTH;
    const float sy = vp->WorkSize.y / ScriptEngine::HUD_HEIGHT;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    for (const auto& it : scripts->getHudItems()) {
        const ImVec2 pos(vp->WorkPos.x + it.x * sx, vp->WorkPos.y + it.y * sy);
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(it.r, it.g, it.b, it.a));

        if (it.kind == ScriptEngine::HudItem::Kind::Image) {
            if (it.w <= 0.0f || it.h <= 0.0f) continue;
            const ImVec2 end(pos.x + it.w * sx, pos.y + it.h * sy);
            const UiImage& img = loadUiImage(hudImages, it.text);
            if (img.set == VK_NULL_HANDLE) {
                dl->AddRectFilled(pos, end, MISSING_IMAGE);
            } else {
                // ImGui désigne une texture par un nombre : on lui donne le descriptor set Vulkan de l'image
                const ImTextureID id = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(img.set));
                // (0,0)-(1,1) : toute l'image, du coin haut gauche au coin bas droit ; color la teinte 
                dl->AddImage(id, pos, end, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
            }
            continue;
        }

        if (it.kind == ScriptEngine::HudItem::Kind::Rect) {
            if (it.w <= 0.0f || it.h <= 0.0f) continue;
            const ImVec2 end(pos.x + it.w * sx, pos.y + it.h * sy);
            dl->AddRectFilled(pos, end, color, it.rounding * sy);
            continue;
        }

        // texte : sa taille suit la hauteur de la fenêtre, comme tout le HUD
        const float size = it.size * sy;
        ImVec2 p = pos;
        // aligné au centre (0.5) ou à droite (1) : on recule de cette part de la largeur mesurée du texte
        if (it.align > 0.0f) p.x -= font->CalcTextSizeA(size, FLT_MAX, 0.0f, it.text.c_str()).x * it.align;

        const float shadow = std::max(SHADOW_MIN, size * SHADOW_OFFSET);
        const ImU32 shadowColor = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, it.a * SHADOW_OPACITY));
        dl->AddText(font, size, ImVec2(p.x + shadow, p.y + shadow), shadowColor, it.text.c_str());
        dl->AddText(font, size, p, color, it.text.c_str());
    }
}

// une img chargée 1 seule fois dans ce cache
// introuvable : on s'en souvient aussi pour pas réessayer 
const Application::UiImage& Application::loadUiImage(UiImageCache& cache ,const std::string& rel) {
    auto it = cache.find(rel);
    if (it != cache.end()) return it->second;

    UiImage img;
    try {
        img.texture = TextureCache::get(vulkanContext, projectPath(rel));
        img.set = ImGui_ImplVulkan_AddTexture(img.texture->getImageView(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    } catch (const std::exception& e) {
        img = UiImage{};
        std::cerr << "[image] " << rel << " : " << e.what() << std::endl;
    }
    return cache.emplace(rel, img).first->second;
}

// au Stop et à la fermeture : le GPU doit d'abord avoir fini de les dessiner
void Application::clearUiImages(UiImageCache& cache) {
    if (cache.empty()) return;
    vkDeviceWaitIdle(vulkanDevice->getHandle());
    for (auto& [rel, img] : cache) {
        if (img.set != VK_NULL_HANDLE) ImGui_ImplVulkan_RemoveTexture(img.set);
    }
    cache.clear();
}

// "Redemarrer ?" : comme Quitter, mais dans main() relance le moteur sur le même projet
void Application::drawRestartPopup() {
    const std::string title = std::string(Lang::tr("Restart?")) + "###restart";
    if (askRestart) {
        ImGui::OpenPopup(title.c_str());
        askRestart = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;

    ImGui::Text("%s", Lang::tr("The engine closes and reopens with the chosen GPU."));
    ImGui::Separator();
    auto restart =[&](bool save) {
        if (save) saveScene();
        restartRequested = true;
        quitting = true;            // la boucle de run() s'arrête à la fin de cette image
        ImGui::CloseCurrentPopup();
    };
    if (!currentProjectDir.empty()) {
        if (ImGui::Button(Lang::tr("Save and restart"))) restart(true);
        ImGui::SameLine();
    }
    if (ImGui::Button(Lang::tr("Restart without saving"))) restart(false);
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Cancel"))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}