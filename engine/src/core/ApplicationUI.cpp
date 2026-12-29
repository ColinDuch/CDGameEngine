#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/MathUtils.hpp>

#include <engine/renderer/UniformBufferObject.hpp>
#include <engine/renderer/GridGeometry.hpp>
#include <engine/renderer/Frustum.hpp>
#include <engine/renderer/TextureCache.hpp>

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <ImGuiFileDialog.h>
#include <ImGuizmo.h>
#include <imgui.h>
#include <imgui_internal.h> // ImguiDockNode : le rectangle de la vue 3D
#include <algorithm>
#include <cmath>
#include <misc/cpp/imgui_stdlib.h>
#include <cctype>

namespace {
    // l'aide lua exportée, relative au dossier du moteur (comme assets/)
    constexpr const char* LUA_API_DOC_FILE = "docs/API_LUA.md";

}

void Application::drawMenuBar() {
    if (ImGui::BeginMainMenuBar()) {
        drawFileMenu();
        
        if (ImGui::BeginMenu(Lang::tr("Edit"))) {
            if (ImGui::MenuItem(Lang::tr("Undo"), InputMap::shortcutName(input.binding(ACTION_UNDO)).c_str(), false, !isPlaying && !undoStack.empty())) undo();
            if (ImGui::MenuItem(Lang::tr("Redo"), InputMap::shortcutName(input.binding(ACTION_REDO)).c_str(), false, !isPlaying && !redoStack.empty())) redo();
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
            // un script a changé depuis le Play : le jeu utilise encore l'ancien
            if (!playChangedScripts.empty()) {
                std::string names;
                for (const auto& path : playChangedScripts) names += (names.empty() ? "" : ", ") + path;
                ImGui::TextColored(asVec4(palette().textWarning), Lang::tr("Changed: %s"), names.c_str());
                if (ImGui::MenuItem(Lang::tr("Reload"))) reloadChangedScript();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", Lang::tr("The script starts again from zero. Without this, the change is used at the next Play."));
            }
            // en plain écran la console est caché, on montre au moins qu'il y a une erreur
            if (scripts && !scripts->getErrors().empty()) {
                ImGui::TextColored(asVec4(palette().textError), Lang::tr("Script errors: %d"), static_cast<int>(scripts->getErrors().size()));
                if (ImGui::IsItemHovered()) {
                    const ScriptError& error = scripts->getErrors().front();
                    ImGui::SetTooltip("%s:%d %s", error.path.c_str(), error.line, error.message.c_str());
                }
            }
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
        if (ImGui::MenuItem(Lang::tr("Script editor"), nullptr, editorMode == EditorMode::Script))
            setEditorMode(EditorMode::Script);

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
        ImGui::OpenPopup(trWin("Save the current project?", "openproject").c_str());
        requestOpenConfirm = false;
    }

    if (ImGui::BeginPopupModal(trWin("Save the current project?", "openproject").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("%s", Lang::tr("Another project will replace the current one."));
        ImGui::TextDisabled(Lang::tr("Project: %s"), currentProjectDir.c_str());
        // les scipts qui ne sont pas encore écrits popup d'avertissement
        const std::string unsaved = modifiedScriptNames();
        if (!unsaved.empty()) ImGui::TextColored(asVec4(palette().textWarning), Lang::tr("Unsaved scripts: %s"), unsaved.c_str());
        ImGui::Separator();

        // pendingOpenDir vide : c'est donc un nouveau projet qu'on veut 
        const auto replaceProject = [&] {
            if (pendingOpenDir.empty()) askNewProject();
            else                        openProject(pendingOpenDir);
        };

        if (ImGui::Button(Lang::tr("Save then open"))) {
            // l'enregistrement à raté : on reste sur le projet
            if (saveProject()) replaceProject();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Open without saving"))) {
            replaceProject();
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
    } else if (sceneObjects[i]->isMissing()) {
        ImGui::PushStyleColor(ImGuiCol_Text, asVec4(palette().textError));
        pushed = 1;
    }

    // l'obejet actif porte aussi un » devant son nom : on le repère même sans voir les couleurs
    // «» sous linux altgr + z ou x 
    // pareil pour un modèle introuvable 
    std::string label = sceneObjects[i]->isMissing() ? "! " + display : display;
    if (active) label = "» " + label;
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
        const bool missing = m.isMapMissing(i);
        if (m.hasMap(i) || missing) {
            ImGui::SameLine();
            if (ImGui::Button(Lang::tr("Clear"))) m.clearMap(i);
            if (missing) ImGui::TextColored(asVec4(palette().textError), "   ! %s", m.getMapPath(i).c_str());
            else         ImGui::TextDisabled("   %s", m.getMapPath(i).c_str());
        }
        ImGui::PopID();
    }

    ImGui::End();
}

// les raccourcis de l'éditeur, réglables dans paramètres -> controles
void Application::handleEditorShortcuts() {
    // en train d'écrire ou de choisir  une touche : les lettres ne sont pas des racoourcis 
    if (ImGui::GetIO().WantTextInput || capturingKey() || settingsOpen || editorMode == EditorMode::Script) return;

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
    // la zonde d'encrage peint un fond derrière les panneaux : invisible, sinon leur opacité compte deux fois 
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    const ImGuiID dockspaceId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport(), dockFlags);
    ImGui::PopStyleColor();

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
    
    } else if (editorMode == EditorMode::Script) {
        drawScriptFilesPanel();
        drawScriptEditorPanel(dockspaceId);
        drawScriptConsole();
        drawLuaHelpPanel();

    } else {
        drawMaterialPanel();
        drawCameraPanel();
    }
    updateScripts();    // dans tous les modes : la page de paramètres peut couvrir l'éditeur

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
    drawUiTip();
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
    if (environment->getPath().empty()) {
        ImGui::TextDisabled("%s", Lang::tr("(default sky)"));
    } else {
        if (environment->isMissing()) ImGui::TextColored(asVec4(palette().textError), "! %s", environment->getPath().c_str());
        else                          ImGui::TextWrapped("%s", environment->getPath().c_str());
        if (ImGui::Button(Lang::tr("Default sky"))) environment->setDefault();
    }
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

// au prmeier lancement : dit que les paneaux peuvent bouger, et propose de les dévérouiller
void Application::drawUiTip() {
    // on attend un projet ouvert, sinon elle passe par dessus la fenêtre de démmarage 
    if (uiTipSeen || currentProjectDir.empty() || projectFlowBusy) return;
    if (isPlaying || settingsOpen) return;

    // au milieu de l'écran quand elle apparait, ensuite on peut la déplcer 
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::Begin(trWin("Welcome", "uitip").c_str(), nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse
                 | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings);
    
    ImGui::TextUnformatted(Lang::tr("You can arrange the interface your way: drag the tab of a panel to move it."));
    ImGui::TextUnformatted(Lang::tr("It is locked for now, so that nothing moves by accident."));
    ImGui::TextDisabled("%s", Lang::tr("You can change this at any time in Settings > Appearance."));
    ImGui::Separator();

    const bool unlock = ImGui::Button(Lang::tr("Unlock the interface"));
    ImGui::SameLine();
    const bool keep = ImGui::Button(Lang::tr("Keep it locked"));
    if (unlock || keep) {
        uiLocked = keep;
        uiTipSeen = true;
        savePrefs();        // tout suite : elle ne doit jamais revenir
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
    // les erreurs, un clic ouvre le script à la ligne de l'erreur
    if (scripts && !scripts->getErrors().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, asVec4(palette().textError));
        int id = 0;
        for (const auto& error : scripts->getErrors()) {
            std::string label = error.path + ":" + std::to_string(error.line) + "  " + error.message;
            if (error.count > 1) label += "  (X" + std::to_string(error.count) + ")";
            ImGui::PushID(id++);    // deux erreurs peuvent avoir le même texte 
            if (ImGui::Selectable(label.c_str())) showScriptError(error);
            ImGui::PopID();
        }
        ImGui::PopStyleColor();
        ImGui::Separator();
    }

    if (!scripts || scripts->getLog().empty()) {
        ImGui::TextDisabled("%s", Lang::tr("(no message)"));
    } else {
        ImGui::TextUnformatted(scripts->getLog().c_str());
    }

    ImGui::Separator();
    if (ImGui::Button(Lang::tr("Clear"))&& scripts) {
        scripts->clearLog();
        scripts->clearErrors();
    }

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
        // pour les scripts on dit aussi « Enregistrer et redémarrer » 
        const std::string unsaved = modifiedScriptNames();
        if (!unsaved.empty()) ImGui::TextColored(asVec4(palette().textWarning), Lang::tr("Unsaved scripts: %s"), unsaved.c_str());
        ImGui::Separator();

        if (!currentProjectDir.empty()) {
            if (ImGui::Button(Lang::tr("Save and quit"), ImVec2(180, 0))) {
                if (saveProject()) {        // raté : la fnêtre reste ouverte 
                    quitting = true;
                    ImGui::CloseCurrentPopup();
                }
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
    // pour les scripts on dit aussi « Enregistrer et redémarrer » 
    const std::string unsaved = modifiedScriptNames();
    if (!unsaved.empty()) ImGui::TextColored(asVec4(palette().textWarning), Lang::tr("Unsaved scripts: %s"), unsaved.c_str());
    ImGui::Separator();
    auto restart =[&](bool save) {
        if (save && !saveProject()) return;     // raté, on ne rédmarre pas 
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