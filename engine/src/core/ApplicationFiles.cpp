#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>

#include <engine/renderer/Model.hpp>

#include <engine/scene/GltfExporter.hpp>
#include <engine/scene/SceneSerializer.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <ImGuiFileDialog.h>
#include <imgui.h>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {
    // affiche la fenêtre de fichiers key si elle ouverte : toujpurs au milieu, assez grande 
    bool showFileDialog(const char* key) {
        constexpr float SCREEN_PART = 0.7f;     // 70 % de l'écran 
        ImGuiFileDialog* dialog = ImGuiFileDialog::Instance();
        if (!dialog->IsOpened(key)) return false;

        // Appearing : seulement quand elle s'ouvre, après on peut la déplcer
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * SCREEN_PART, vp->WorkSize.y * SCREEN_PART), ImGuiCond_Appearing);
        ImGui::SetNextWindowBgAlpha(1.0f);      // opaque : avce le thème Classique on voyait au travers
        // pas d'ancrage ni de place retenue : elle ne peut pas se perdre derrière un paneau
        return dialog->Display(key, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking
                                  | ImGuiWindowFlags_NoSavedSettings);
    }
}

void Application::openImportDialog() {
    // ouvre la fenêtre de choxi. le fichier choisi est traité plus loin
    // là ou la fenêtre "ImportObjDlg" est affiché à chauqe image.
    IGFD::FileDialogConfig config;
    config.path = ".";
    ImGuiFileDialog::Instance()->OpenDialog(
        "ImportObjDlg", Lang::tr("Choose a 3D model"), ".obj,.fbx,.gltf,.glb,.dae,.stl", config
    );
}

void Application::openSoundDialog(bool newObject) {
    if (currentProjectDir.empty()) {
        sceneMessage = Lang::tr("Open or create a project first.");
        return;
    }
    soundDialogNewObject = newObject;

    IGFD::FileDialogConfig config;
    // assets/sons, ou la racine du projet
    const std::filesystem::path sounds = std::filesystem::path(currentProjectDir) / "assets" / "sons";
    config.path = (std::filesystem::exists(sounds) ? sounds : std::filesystem::path(currentProjectDir)).string();
    ImGuiFileDialog::Instance()->OpenDialog("SoundSourceDlg", Lang::tr("Choose a sound..."), 
                                            ".wav,.mp3,.flac,.ogg", config);
}

void Application::drawFileMenu() {
    if (ImGui::BeginMenu(Lang::tr("File"))) {
        if (ImGui::MenuItem(Lang::tr("Save"))) {
            if (currentProjectDir.empty()) {
                IGFD::FileDialogConfig config; config.path = ".";
                ImGuiFileDialog::Instance()->OpenDialog("SaveProjectDlg",
                Lang::tr("Project name and location"), ".*", config);
            } else {
                saveProject();
            }
        }
        if (ImGui::MenuItem(Lang::tr("Save as..."))) {
            IGFD::FileDialogConfig config; config.path = ".";
            ImGuiFileDialog::Instance()->OpenDialog("SaveProjectDlg",
                Lang::tr("Choose the project location"), nullptr, config);
        }
        if (ImGui::MenuItem(Lang::tr("Open a project..."))) {
            IGFD::FileDialogConfig config; config.path = ".";
            ImGuiFileDialog::Instance()->OpenDialog("OpenProjectDlg",
                Lang::tr("Choose the project folder"), nullptr, config);
        }

        ImGui::Separator();

        if (ImGui::MenuItem(Lang::tr("Import a model (.obj, .fbx...)..."))) openImportDialog();

        ImGui::Separator();

        if (ImGui::MenuItem(Lang::tr("Export scene (glTF)"))) {
            IGFD::FileDialogConfig config;
            config.path = currentProjectDir.empty() ? "." : currentProjectDir;
            config.fileName = "scene_export.gltf";
            config.flags = ImGuiFileDialogFlags_ConfirmOverwrite;
            ImGuiFileDialog::Instance()->OpenDialog(
                "ExportGltfDlg", Lang::tr("Export scene (glTF)"), ".gltf", config
            );
        }

        ImGui::Separator();
        if (ImGui::MenuItem(Lang::tr("Save and quit"), nullptr, false, !currentProjectDir.empty())) {
            if (saveProject()) quitting = true;     // raté : on reste ouvert
        }
        if (ImGui::MenuItem(Lang::tr("Quit"))) {
            askQuit = true;
        }

        ImGui::EndMenu();
    }
}

void Application::exportScene(const std::string& path) {
    std::vector<std::vector<Vertex>> meshVertices;
    std::vector<std::vector<uint32_t>> meshIndices;
    std::vector<std::string> meshTexturePaths;

    for (const auto& mesh : availableMeshes) {
        meshVertices.push_back(mesh->getVerticesCPU());
        meshIndices.push_back(mesh->getIndicesCPU());
        meshTexturePaths.push_back(mesh->getTexturePath());
    }

    try {
        GltfExporter::exportScene(path, sceneObjects, meshNames, meshVertices, meshIndices, meshTexturePaths);
        exportMessage = Lang::tr("Export successful!");
    } catch (const std::exception& e) {
        exportMessage = Lang::fmt("Error: %s", e.what());
    }
}

void Application::importObjModel(const std::string& path) {
    try {
        // Crée le mesh depuis le fichier .obj, sans texture (-> damier/magenta automatique).
        auto newMesh = std::make_shared<Mesh>(
            vulkanContext,
            path, "",
            descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
            uniformBuffer->getHandle()
        );

        availableMeshes.push_back(newMesh);

        // Nom lisible = nom du fichier sans le chemin.
        size_t slash = path.find_last_of("/\\");
        std::string name = (slash == std::string::npos) ? path : path.substr(slash + 1);
        meshNames.push_back(name);

        int newMeshIndex = static_cast<int>(availableMeshes.size() - 1);

        // pose tout de usite un objet avec ce modèle 
        addObject(newMeshIndex);

        sceneMessage = Lang::fmt("Model imported: %s", name.c_str());
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Import error: %s", e.what());
    }
}

void Application::drawFileDialogs() {
    if (showFileDialog("ImportObjDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            std::string filePath = ImGuiFileDialog::Instance()->GetFilePathName();
            importObjModel(filePath);
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("ExportGltfDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            exportScene(ImGuiFileDialog::Instance()->GetFilePathName());
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("LoadHeightmapDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            pushUndo();
            std::string path = ImGuiFileDialog::Instance()->GetFilePathName();
            std::string err;
            if (terrain->loadHeightmapImage(path, heightmapMin, heightmapMax, err))
                sceneMessage = Lang::fmt("Heightmap imported: %s", path.c_str());
            else
                sceneMessage = Lang::fmt("Heightmap error: %s", err.c_str());
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("SaveProjectDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            pendingProjectParent = ImGuiFileDialog::Instance()->GetCurrentPath();
            askProjectName = true;            // le flux continue avec la saisie du nom
        } else {
            projectFlowBusy = false;          // annulé -> la modale revient
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("OpenProjectDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            const std::string dir = ImGuiFileDialog::Instance()->GetCurrentPath();
            if (!std::filesystem::exists(std::filesystem::path(dir) / "scene.json")) {
                // pas un projet : on garde celui ouvert
                sceneMessage = Lang::fmt("Invalid project (scene.json not found): %s", dir.c_str());
            } else if (currentProjectDir.empty()) {
                openProject(dir);       // rien à enregistrer
            } else {
                pendingOpenDir = dir;   // on demande d'abord
                requestOpenConfirm = true;
            }
        }
        projectFlowBusy = false;
        ImGuiFileDialog::Instance()->Close();
    }

    if (askProjectName) {
        ImGui::OpenPopup(trWin("Project name", "projectname").c_str());
        askProjectName = false;
        saveAsError.clear();
    }
    ImGui::SetNextWindowBgAlpha(1.0f);      // opaque, sinon elle est difficilement lisible
    if (ImGui::BeginPopupModal(trWin("Project name", "projectname").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(Lang::tr("Location: %s"), pendingProjectParent.c_str());
        ImGui::InputText(Lang::tr("Folder name"), projectNameBuf, sizeof(projectNameBuf));
        if (!saveAsError.empty()) ImGui::TextColored(asVec4(palette().textWarning), "%s", saveAsError.c_str());
        ImGui::Spacing();
        if (ImGui::Button(Lang::tr("Create"))) {
            std::string name = projectNameBuf;
            if (!name.empty()) {
                saveProjectAs((std::filesystem::path(pendingProjectParent) / name).string());
                if (saveAsError.empty()) {      // refusé : la fenêtre reste ouverte pour changer le nom
                    projectFlowBusy = false;
                    ImGui::CloseCurrentPopup();
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) {
            projectFlowBusy = false; 
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (showFileDialog("LoadEnvDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            std::string varPath = ImGuiFileDialog::Instance()->GetFilePathName();
            try {
                environment->setTexture(varPath);
                sceneMessage = Lang::fmt("Environment loaded: %s", varPath.c_str());
            } catch (const std::exception& e) {
                sceneMessage = Lang::fmt("Environment error: %s", e.what());
            }
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("LoadMapDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk() &&
            selectedMaterial >= 0 && selectedMaterial < static_cast<int>(materials.size())) {
            try {
                materials[selectedMaterial]->setMap(
                    mapToLoad, ImGuiFileDialog::Instance()->GetFilePathName());
            } catch (const std::exception& e) {
                sceneMessage = Lang::fmt("Texture error: %s", e.what());
            }
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("LoadAnimDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            std::string varPath = ImGuiFileDialog::Instance()->GetFilePathName();
            int meshIdx =(selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size()))
                    ? sceneObjects[selectedObjectIndex]->meshIndex : -1;
            if (meshIdx >= 0 && meshIdx < static_cast<int>(availableMeshes.size())) {
                try {
                    auto newClips = Model::loadAnimations(varPath, availableMeshes[meshIdx]->getSkeleton());
                    availableMeshes[meshIdx]->addClips(newClips);

                    // recharger un fichier fait revenir ses clips, même s'ils avaient été supprimés
                    for (const auto& c : newClips) {
                        removedClips.erase(std::remove_if(removedClips.begin(), removedClips.end(),
                        [&](const RemovedClipData& rc) { return rc.meshName == meshNames[meshIdx] 
                        && rc.clipName == c.name; }), removedClips.end());
                    }

                    loadAnimations.push_back({ meshNames[meshIdx], varPath });
                    sceneMessage = Lang::fmt("Clips added: %d", static_cast<int>(newClips.size()));
                } catch (const std::exception& e) {
                    sceneMessage = Lang::fmt("Animation: %s", e.what());
                }
            }
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("LinkScriptDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            const std::string chosen = ImGuiFileDialog::Instance()->GetFilePathName();
            const std::string rel = projectRelativePath(chosen);
            if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
                if (rel.empty()) {
                    sceneMessage = Lang::fmt("The script must be inside the project: %s", chosen.c_str());
                } else {
                    sceneObjects[selectedObjectIndex]->scriptPath = rel;
                    sceneMessage = Lang::fmt("Script assigned: %s", rel.c_str());
                }
            }
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (showFileDialog("SoundSourceDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            const std::string chosen = ImGuiFileDialog::Instance()->GetFilePathName();
            const std::string rel = projectRelativePath(chosen);
            if (rel.empty()) {
                sceneMessage = Lang::fmt("The sound must be inside the project: %s", chosen.c_str());
            } else if (soundDialogNewObject) {
                addSoundSource(rel);        // menu d'ajout
            } else if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
                pushUndo();
                sceneObjects[selectedObjectIndex]->sound.path = rel;
            }
        }
        // toujours remis à false 
        // sinon le prochain choisir un son créerait un objet
        soundDialogNewObject = false;
        ImGuiFileDialog::Instance()->Close();
    }

}

// Chemin d'un fichier relatif au projet, avec des '/' (comme dans scene.json) ;
// vide si il est hors du projet : le projet ne serait plus transportable 
std::string Application::projectRelativePath(const std::string& chosen) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path rel = fs::relative(fs::path(chosen), fs::path(currentProjectDir), ec);
    if (ec || rel.empty() || rel.string().rfind("..", 0) == 0) return "";
    return rel.generic_string();
}

void Application::createProjectHierarchy(const std::string& dir) {
    namespace fs = std::filesystem;
    fs::create_directories(fs::path(dir) / "assets" / "models");
    fs::create_directories(fs::path(dir) / "assets" / "textures");
    fs::create_directories(fs::path(dir) / "assets" / "materiaux");
    fs::create_directories(fs::path(dir) / "assets" / "anims");
    fs::create_directories(fs::path(dir) / "assets" / "sons");
    fs::create_directories(fs::path(dir) / "code");
    fs::path mainLua = fs::path(dir) / ScriptEngine::MAIN_SCRIPT;
    // seuelement pour un nouveau projet : si l'utilisateur l'a supprimé, on ne le remet pas 
    const bool newProject = !fs::exists(fs::path(dir) / "scene.json");
    if (newProject && !fs::exists(mainLua)) {
        std::ofstream f(mainLua);
        f << "-- " << Lang::tr("Scene script.") << "\n"
          << "-- " << Lang::tr("start() runs on Play, update(dt) runs every frame.") << "\n\n"
          << "function start()\n"
          << "    Engine.log(\"" << Lang::tr("Script started:") << " \" .. Engine.count() .. \" "
          << Lang::tr("object(s)") << "\")\n"
             "end\n\n"
             "function update(dt)\n"
             "    if Engine.count() > 0 then\n"
             "        local rx, ry, rz = Engine.getRotation(0)\n"
             "        Engine.setRotation(0, rx, ry, rz + 90 * dt)\n"
             "    end\n"
             "end\n";
    }
}

void Application::drawStartupPanel() {
    if (!currentProjectDir.empty() || projectFlowBusy) return;
    // on laisee la place à la fenêtre « Quitter ? », sinon celle-ci la femre tout de suite
    if (askQuit || ImGui::IsPopupOpen(trWin("Quit?", "quit").c_str())) return;

    ImGui::OpenPopup(trWin("Start", "startup").c_str());

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(1.0f);      // opaque, sinon elle est difficilement lisible 

    if (ImGui::BeginPopupModal(trWin("Start", "startup").c_str(), nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {

        ImGui::Text("%s", Lang::tr("No project open."));
        ImGui::TextDisabled("%s", Lang::tr("Scripts and saving require a project."));
        // un projet qui n'a pas pu s'oucvrir : on dit pourquoi 
        if (!sceneMessage.empty()) ImGui::TextColored(asVec4(palette().textWarning), "%s", sceneMessage.c_str());
        ImGui::Separator();

        if (ImGui::Button(Lang::tr("New project..."), ImVec2(190, 0))) {
            IGFD::FileDialogConfig config; config.path = ".";
            ImGuiFileDialog::Instance()->OpenDialog("SaveProjectDlg",
                Lang::tr("Choose the project location"), nullptr, config);
            projectFlowBusy = true;
            ImGui::CloseCurrentPopup();       // libère le sélecteur
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Open a project..."), ImVec2(190, 0))) {
            IGFD::FileDialogConfig config; config.path = ".";
            ImGuiFileDialog::Instance()->OpenDialog("OpenProjectDlg",
                Lang::tr("Choose the project folder"), nullptr, config);
            projectFlowBusy = true;
            ImGui::CloseCurrentPopup();
        }

        ImGui::SameLine();
        // rien à enregistrer sans projet : pas besoin de demnander 
        if (ImGui::Button(Lang::tr("Quit"), ImVec2(100, 0))) quitting = true;
        ImGui::EndPopup();
    }
}

// fichier enregistrer tout le travail, la scène et les scripts 
bool Application::saveProject() {
    const bool sceneSaved = saveScene();
    saveAllScripts();
    const std::string unsaved = modifiedScriptNames();      // un script encore modifié = raté 
    if (!unsaved.empty()) sceneMessage = Lang::fmt("Unsaved scripts: %s", unsaved.c_str());
    return sceneSaved && unsaved.empty();
}

// remplace le projet actuel par celui sélectionné
void Application::openProject(const std::string& dir) {
    // on lit d'abord : si le fichier est abîmé, on garde le projet ouvert
    try {
        SceneSerializer::load((std::filesystem::path(dir) / "scene.json").string());
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Load error: %s", e.what());
        return;
    }

    closeAllScripts();      // les ongltes ouverts du projet pécédent
    currentProjectDir = dir;
    loadScene();
    refreshScriptFiles();   // la liste du nouveau projet
}

// Enregistrer sous : copie tout le projet dans un nouveau dossier, et continue dans la copie
void Application::saveProjectAs(const std::string& dir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    saveAsError.clear();

    // un dossier déjà rempli : on écraserait ce qu'il y a dedans 
    if (fs::exists(dir, ec) && !fs::is_empty(dir,ec)) {
        saveAsError = Lang::tr("This folder is not empty: choose another name.");
        return;
    }

    const std::string oldDir = currentProjectDir;   // vide = premier projet donc rien à copier
    if (!oldDir.empty()) {
        // dans le projet pas possible car il se copierait lui-même
        if (!projectRelativePath(dir).empty()) {
            saveAsError = Lang::tr("Choose a folder outside the current project.");
            return;
        }
        fs::create_directories(dir, ec);
        for (const auto& entry : fs::directory_iterator(oldDir, ec)) {
            if (entry.path().filename() == ".git") continue;    // l'historique de Git reste dans l'ancien projet
            fs::copy(entry.path(), fs::path(dir) / entry.path().filename(), fs::copy_options::recursive, ec);
            if (ec) break;
        }
        if (ec) {       // copie raté on ne change pas de projet
            saveAsError = Lang::fmt("Copy failed: %s (%s)", dir.c_str(), ec.message().c_str());
            return;
        }
    }

    // la scène et les scripts modifiés s'écrivent dans la copie, l'ancien projet ne change pas 
    currentProjectDir = dir;
    const bool saved = saveProject();
    // on recharge pour le ne plus dépendre des fichier de l'ancien projet
    if (saved && !oldDir.empty()) loadScene();
    refreshScriptFiles();   // la liste des scripts nouveau projet 
}