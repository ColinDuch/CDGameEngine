#include <engine/core/Application.hpp>
#include <engine/core/InputMap.hpp>
#include <engine/core/UiHelpers.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <ImGuiFileDialog.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>      // InputText avec std::string (le nom du prefab)

#include <algorithm>     // std::find
#include <cctype>       // std::isalnum
#include <cstdio>       // std::snprintf
#include <filesystem>
#include <fstream>
#include <string>

/*
L'Inspecteur : les réglages de l'objet sélectionné  (ou le terrain)
*/

void Application::drawInspectorPanel() {
    if (!showInspectorPanel) return;

    ImGui::Begin(trWin("Inspector", "inspector").c_str(), &showInspectorPanel, panelFlags);

    if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
        auto& selected = sceneObjects[selectedObjectIndex];
        
        drawInspectorHeader(selected);

        drawInspectorTransform(selected);

        ImGui::Separator();
        // un objet qu'on dessine a une texture un obj vide une icone 
        // modèle introuvable d'abord : lui non plus n'a pas de mesh
        if (selected->isMissing())      drawInspectorMissing(selected);
        else if (!selected->isEmpty())  drawInspectorTexture(selected);
        else                            drawInspectorIcon(selected);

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
        if (!selected->isEmpty()) drawInspectorPhysics(selected);     // sans forme pas de physique 

        drawInspectorScript(selected);
        drawInspectorSound(selected);
        drawInspectorLight(selected);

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

void Application::drawInspectorHeader(const std::shared_ptr<SceneObject>& selected) {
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
}

void Application::drawInspectorTransform(const std::shared_ptr<SceneObject>& selected) {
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
}

void Application::drawInspectorTexture(const std::shared_ptr<SceneObject>& selected) {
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
}

void Application::drawInspectorMissing(const std::shared_ptr<SceneObject>& selected) {
    ImGui::TextUnformatted(Lang::tr("This model could not be loaded:"));
    ImGui::PushStyleColor(ImGuiCol_Text, asVec4(palette().textError));
    ImGui::TextWrapped("%s", selected->missing.modelPath.c_str());
    ImGui::PopStyleColor();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", Lang::tr("The object is kept as is. Choose the file, or put it back and reopen the project."));
    ImGui::PopStyleColor();
    if (!isPlaying && ImGui::Button(Lang::tr("Choose the file..."))) {
        relinkPath = selected->missing.modelPath;   // la selection peut changer pendant qu'on cherche le fichier 
        IGFD::FileDialogConfig config;
        config.path = currentProjectDir.empty() ? "." : currentProjectDir;
        ImGuiFileDialog::Instance()->OpenDialog("RelinkModelDlg", Lang::tr("Choose a 3D model"),
                                                ".obj,.fbx,.gltf,.glb,.dae,.stl,.emesh", config);
    }
}

void Application::drawInspectorIcon(const std::shared_ptr<SceneObject>& selected) {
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
}

void Application::drawInspectorPhysics(const std::shared_ptr<SceneObject>& selected) {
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

void Application::drawInspectorScript(const std::shared_ptr<SceneObject>& selected) {
    // ---- Script ----
    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Script"));
    if (selected->scriptPath.empty()) ImGui::TextDisabled("%s", Lang::tr("(none)"));
    else                              ImGui::TextWrapped("%s", selected->scriptPath.c_str());
    // ouvre ce script dans l'éditeur de scripts
    if (!selected->scriptPath.empty() && ImGui::Button(Lang::tr("Edit script"))) {
        setEditorMode(EditorMode::Script);
        openScript(selected->scriptPath);
    }

    if (ImGui::Button(Lang::tr("Create a script for this object"))) {
        if (currentProjectDir.empty()) sceneMessage = Lang::tr("Open or create a project first.");
        else                           ImGui::OpenPopup("scriptmodels");
    }
    std::string model;
    if (pickScriptModel(model)) {
        std::string safe = selected->name.empty() ? "object" : selected->name;
        for (char& ch : safe) {
            if (!std::isalnum(static_cast<unsigned char>(ch))) ch = '_';
        }
        const std::string rel = "code/" + safe + ".lua";
        if (std::filesystem::exists(std::filesystem::path(currentProjectDir) / rel)) {
            // on n'écrase jamais un script, l'objet prends celui qui existe 
            selected->scriptPath = rel;
            sceneMessage = Lang::fmt("This script already exists: %s", rel.c_str());
        } else if (writeNewScript(rel, model)) {
            selected->scriptPath = rel;
            sceneMessage = Lang::fmt("Script assigned: %s", rel.c_str());
            refreshScriptFiles();
        } else {
            sceneMessage = Lang::fmt("Cannot save: %s", rel.c_str());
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
}

void Application::drawInspectorSound(const std::shared_ptr<SceneObject>& selected) {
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
}

void Application::drawInspectorLight(const std::shared_ptr<SceneObject>& selected) {
    // ---- Lumières ---
    // PushID : "Sipprimer" existe déjà pour les script et les sons, dans la même fenêtre 
    ImGui::PushID("light");
    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Light source"));
    LightSource& light = selected->light;

    if (light.empty()) {
        if (ImGui::Button(Lang::tr("Add a light"))) {
            pushUndo();
            light.type = LightSource::Type::Point;
        }
    } else {
        // copie locale : pour que si on Ctrl+Z on ne se retrouve pas avec un mauvaise version 
        bool on = light.on;
        if (ImGui::Checkbox(Lang::tr("On"), &on)) { pushUndo(); light.on = on; }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Remove"))) { pushUndo(); light = LightSource{}; }

        // Lampe ou projecteur : on garde la couleur ou l'intensité et la portée en changeant de l'un à l'autre 
        const  bool spot = light.type == LightSource::Type::Spot;
        if (ImGui::RadioButton(Lang::tr("Lamp"), !spot) && spot) { pushUndo(); light.type = LightSource::Type::Point; }
        ImGui::SameLine();
        if (ImGui::RadioButton(Lang::tr("Spotlight"), spot) && !spot) { pushUndo(); light.type = LightSource::Type::Spot; }

        // la couleur change dès le 1er clic : elle passe aussi par une copie 
        glm::vec3 color = light.color;
        const bool changed = ImGui::ColorEdit3(Lang::tr("Color"), &color.x);
        if (ImGui::IsItemActivated()) pushUndo();
        if (changed) light.color = color;

        // IsItemActivated : un seul ctrl+z pour tout un glissement 
        ImGui::DragFloat(Lang::tr("Intensity"), &light.intensity, 0.1f, 0.0f, 1000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemActivated()) pushUndo();
        ImGui::DragFloat(Lang::tr("Range"), &light.range, 0.1f, 0.1f, 1000.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemActivated()) pushUndo();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", Lang::tr("Beyond this distance, it lights nothing."));
        if (light.type == LightSource::Type::Spot) {
            ImGui::DragFloat(Lang::tr("Angle"), &light.angle, 0.5f, 1.0f, 170.0f, "%.0f°",  ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemActivated()) pushUndo();
        }
    }
    ImGui::PopID();
}