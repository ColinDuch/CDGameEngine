#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/ScriptTab.hpp>
#include <engine/core/UiHelpers.hpp>

#include <TextEditor.h>
#include <imgui.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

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
    tab->editor.SetReadOnlyEnabled(true);   // temporaire 
    scriptTabs.push_back(std::move(tab));
    selectScriptTab = static_cast<int>(scriptTabs.size()) -1;
}

// à gauche les scripts du projet, un clic ouvre le fichier
void Application::drawScriptFilesPanel() {
    ImGui::Begin(trWin("Scripts", "scriptfiles").c_str(), nullptr, panelFlags);

    if (ImGui::Button(Lang::tr("Refresh")))refreshScriptFiles();
    ImGui::Separator();

    if (scriptFiles.empty()) ImGui::TextDisabled("%", Lang::tr("No script in code/."));
    for (const auto& rel : scriptFiles) {
        if (ImGui::Selectable(rel.c_str())) openScript(rel);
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
            // on lit le nom du fichier, après ###, le chemin complet sert d'identifiant unique 
            const std::string label = std::filesystem::path(tab.path).filename().string() + "###" + tab.path;
            const ImGuiTabItemFlags flags = (i == selectScriptTab) ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(label.c_str(), nullptr, flags)) {
                tab.editor.Render("##text");        // prend tout la place qui reste 
                ImGui::EndTabItem();
            }
        }
        selectScriptTab = -1;       // demande traitée
        ImGui::EndTabBar();
    }
    ImGui::End();
} 