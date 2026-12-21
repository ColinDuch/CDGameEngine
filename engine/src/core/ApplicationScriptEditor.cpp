#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/ScriptTab.hpp>
#include <engine/core/UiHelpers.hpp>

#include <TextEditor.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <cctype>

// les .lua du dossier code/ du projet, les sous-dossiers sont compris et triés par chemin
void Application::refreshScriptFiles() {
    namespace fs = std::filesystem;
    scriptFiles.clear();
    if (currentProjectDir.empty()) return;

    const fs::path root = currentProjectDir;
    std::error_code ec;     // dossier absnet : la liste reste vide
    for (const auto& entry : fs::recursive_directory_iterator(root / "code", ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".lua") {
            // relatif au projet, avec des '/' :: comme scriptPath dans scene.json
            scriptFiles.push_back(fs::relative(entry.path(), root, ec).generic_string());
        }
    }
    std::sort(scriptFiles.begin(), scriptFiles.end());
}

// ouvre un script dans un oglet ; si il est déjà ouvert on met son onglet devant 
void Application::openScript(const std::string& rel) {
    for (size_t i = 0; i < scriptTabs.size(); ++i) {
        if (scriptTabs[i]->path == rel) {
            selectScriptTab = static_cast<int>(i);
            return;
        }
    }

    std::ifstream f(std::filesystem::path(currentProjectDir) / rel);
    if (!f) {
        scriptStatus = Lang::fmt("Cannot open: %s", rel.c_str());
        return;
    }
    std::stringstream text;
    text << f.rdbuf();      // tout le fichier d'un coup

    auto tab = std::make_unique<ScriptTab>();
    tab->path = rel;
    tab->editor.SetLanguage(TextEditor::LookupLanguage("Lua"));     // les couleur pour Lua 
    // (dans l'éditeur de script pour ne pas que le texte soit tout gris)
    tab->editor.SetText(text.str());
    tab->savedUndoIndex = tab->editor.GetUndoIndex();    // tel quel dans le stockage pas de *
    scriptTabs.push_back(std::move(tab));
    selectScriptTab = static_cast<int>(scriptTabs.size()) -1;
}

// à gauche les scripts du projet, un clic ouvre le fichier
void Application::drawScriptFilesPanel() {
    ImGui::Begin(trWin("Scripts", "scriptfiles").c_str(), nullptr, panelFlags);
    
    // nouveau script : un nom, puis le bouton
    ImGui::SetNextItemWidth(-FLT_MIN);      // toute la largeur
    ImGui::InputTextWithHint("##newscript", Lang::tr("Script name"), &newScriptName);
    if (ImGui::Button(Lang::tr("New script"))) createScript(newScriptName);
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Refresh"))) refreshScriptFiles();
    ImGui::Separator();

    if (scriptFiles.empty()) ImGui::TextDisabled("%s", Lang::tr("No script in code/."));
    for (const auto& rel : scriptFiles) {
        // * si ce fichier est ouvert et pas encore enregistré 
        bool modified = false;
        for (const auto& tab : scriptTabs) {
            if (tab->path == rel && tab->isModified()) modified = true;
        }
        const std::string label = rel + (modified ? " *": "") + "###" + rel;
        if (ImGui::Selectable(label.c_str())) openScript(rel);
    }
    ImGui::End();
}

// au centre les fichiers ouverts avec un onglet chacun
void Application::drawScriptEditorPanel(ImGuiID dockspaceId) {
    // la première fois, la fenêtre se range dan sla zone centrale : ensuite imgui.int retient sa place 
    ImGui::SetNextWindowDockID(dockspaceId, ImGuiCond_FirstUseEver);
    ImGui::Begin(trWin("Script editor", "scipteditor").c_str(), nullptr, panelFlags);

    if (scriptTabs.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("Click a script int the list to open it."));
    } else if (ImGui::BeginTabBar("##scripttabs", ImGuiTabBarFlags_Reorderable)) {
        for (int i = 0; i < static_cast<int>(scriptTabs.size()); ++i) {
            ScriptTab& tab = *scriptTabs[i];
            // le nom affiché change (*), l'identifiant après ### reste le même : l'onglet ne saute pas
            const std::string label = std::filesystem::path(tab.path).filename().string()
                                    + (tab.isModified() ? " *" : "") + "###" + tab.path;
            const ImGuiTabItemFlags flags = (i == selectScriptTab) ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(label.c_str(), nullptr, flags)) {
                // Ctrl+S : enregistre le fichier affiché, si le clavier est dans cette fenêtre
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)
                    && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
                    saveScript(tab);
                }
                if (ImGui::Button(Lang::tr("Save"))) saveScript(tab);
                ImGui::SameLine();
                if (ImGui::Button(Lang::tr("Save all"))) saveAllScripts();
                ImGui::SameLine();
                ImGui::TextDisabled("%s", tab.path.c_str());   // où est le fichier

                tab.editor.Render("##text");    // prend toute la place qui reste
                ImGui::EndTabItem();
            }
        }
        selectScriptTab = -1;   // demande traitée
        ImGui::EndTabBar();
    }
    ImGui::End();
} 

// écrit l'onglet dans son fichier ; l'astérisque disparait 
bool Application::saveScript(ScriptTab& tab) {
    // binary : les fins de lignes restent "\n"
    std::ofstream f(std::filesystem::path(currentProjectDir) / tab.path, std::ios::binary);
    if (!f) {
        scriptStatus = Lang::fmt("Cannot save: %s", tab.path.c_str());
        return false;
    }
    f << tab.editor.GetText();
    tab.savedUndoIndex = tab.editor.GetUndoIndex();      // le nouveau point enregistré
    return true;
}

void Application::saveAllScripts() {
    for (auto& tab : scriptTabs) {
        if (tab->isModified()) saveScript(*tab);
    }
}

// crée code/<nom>.lua avec un modèle de départ et l'ouvre
void Application::createScript(const std::string& name) {
    namespace fs = std::filesystem;
    if (currentProjectDir.empty()) {
        scriptStatus = Lang::tr("Open or create a project first.");
        return;
    }
    // un nom utilisable comme nom de fichier, sinon le reste devient _
    std::string safe = name;
    for (char& c : safe) {
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    }
    if (safe.empty()) {
        scriptStatus = Lang::tr("Type a name for the script.");
        return;
    }

    const std::string rel = "code/" + safe + ".lua";
    const fs::path file = fs::path(currentProjectDir) / rel;
    if (fs::exists(file)) {
        scriptStatus = Lang::fmt("This script already exists: %s", rel.c_str());
        openScript(rel);
        return;
    }

    fs::create_directories(file.parent_path());
    std::ofstream f(file, std::ios::binary);
    f << "-- " << Lang::tr("start(): once on play. update(dt): every frame.") << "\n"
      << "-- " << Lang::tr("All Engine functions are in the Lua help panel.") << "\n\n"
      << "function start()\nend\n\n"
      << "function update(dt)\nend\n";
    f.close();

    newScriptName.clear();
    refreshScriptFiles();
    openScript(rel);
}