#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/ScriptTab.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/FileUtils.hpp>

#include <engine/script/ScriptEngine.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <TextEditor.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <cctype>
#include <utility>
#include <cstdlib>
#include <system_error>
#include <vector>
#include <exception>

namespace {
    // temps sans taper avant l'enregistrement auto en s
    constexpr double AUTO_SAVE_DELAY = 1.0;
    constexpr double SYNTAX_CHECK_DELAY = 0.5;

    // temps entre deux coups d'oeil au fichier en s
    constexpr double DISK_CHECK_DELAY = 1.0;

    // la place de la pastille devant le nom
    const std::string ERROR_DOT_SPACE = "   ";

    // les scripts modles, dans le dossier du moteur
    constexpr const char* SCRIPT_MODEL_DIR = "templates/scripts";

    // un rond rouge au début du dernier élément dessiné (onglet ou une ligne de la liste)
    void drawErrorDot(ImU32 color) {
        const ImVec2 lo = ImGui::GetItemRectMin();
        const ImVec2 hi = ImGui::GetItemRectMax();
        const float radius = ImGui::GetFontSize() * 0.25f;
        const ImVec2 center(lo.x + ImGui::GetStyle().FramePadding.x + radius, (lo.y + hi.y) * 0.5f);
        ImGui::GetWindowDrawList()->AddCircleFilled(center, radius, color);
    }

    // ce que l'éditeur propose quand on tape 
    void suggestEngine(const TextEditor& editor, TextEditor::AutoCompleteState& state) {
        state.suggestions.clear();
        // ce qu'il y a avent le mot, depuis le débuit de la ligne 
        const TextEditor::DocPos lineStart(state.searchTermStart.line, 0);
        const std::string before = editor.GetSectionText(lineStart, state.searchTermStart);
        const std::string word = lowercase(state.searchTerm);

        // pas après Engine. : on propose  juste Engine si c'est le début du mot
        if (!before.ends_with("Engine.")) {
            const std::string engine = "engine";
            if (word.size() >= 2 && word != engine && engine.starts_with(word) && !before.ends_with(".")) {
                state.suggestions.push_back("Engine");
            }
            return;
        }

        std::vector<const LuaApiEntry*> found;
        for (const auto& entry : ScriptEngine::apiList()) {
            if (entry.name == state.searchTerm) return;     // nom complet : Entrée doit aller à la ligne 
            if (lowercase(entry.name).find(word) != std::string::npos) found.push_back(&entry);
        }

        // celles qui commencent par le mot d'abord, puis par ordre alphabétique 
        std::sort(found.begin(), found.end(), [&](const LuaApiEntry* a, const LuaApiEntry* b) {
            const bool startA = lowercase(a->name).starts_with(word);
            const bool startB = lowercase(b->name).starts_with(word);
            if (startA != startB) return startA;
            return std::string(a->name) < b->name;
        });

        for (const auto& entry : found) {
            state.suggestions.push_back(entry->name);                                       // ce qui est écrit
            state.labels.push_back(std::string(entry->name) + "(" + entry->params + ")");   // ce qui est affiché
        }
    }

    // la fonction Engine sous la souris, nullptr si jamais il n'y en a pas 
    const LuaApiEntry* engineFunctionAtMouse(const TextEditor& editor) {
        const ImVec2 mouse = ImGui::GetMousePos();
        const std::string word = editor.GetWordAtMousePos(mouse);
        if (word.empty()) return nullptr;       // pas sur un mot

        // ce qu'il y a avant le mot, depuis le début de la ligne 
        const TextEditor::DocPos wordStart = editor.FindWordStart(editor.GetDocPosAtMousePos(mouse));
        const TextEditor::DocPos lineStart(wordStart.line, 0);
        if (!editor.GetSectionText(lineStart, wordStart).ends_with("Engine.")) return nullptr;
        for (const auto& entry : ScriptEngine::apiList()) {
            if (word == entry.name) return &entry;
        }
        return nullptr;     // Engine.nimportequoi : rien à explique r
    }

    // la bulle : les params, l'éxplication, pusi l'exmple
    void drawFunctionTooltip(const LuaApiEntry& entry) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);       // va à la ligne, sinon  la bulle est trop large 

        const std::string signature = std::string("Engine.") + entry.name + "(" + entry.params + ")";
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", signature.c_str());
        if (entry.returns[0] !='\0') ImGui::TextDisabled("-> %s", Lang::tr(entry.returns));

        ImGui::TextUnformatted(Lang::tr(entry.description));
        ImGui::Separator();
        ImGui::TextDisabled("%s", entry.example);

        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // remplit folder avec le contenu du dossier dir : ses .lua, puis chaque sous-dossier
    // Pour un sous-dossier elle s'appelle elle-même c'est une fonction récursive
    void scanScriptFolder(const std::filesystem::path& root, const std::filesystem::path& dir, ScriptFolder& folder) {
        namespace fs = std::filesystem;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.is_directory(ec)) {
                ScriptFolder sub;
                sub.name = entry.path().filename().string();
                scanScriptFolder(root, entry.path(), sub);
                folder.folders.push_back(std::move(sub));
            } else if (entry.path().extension() == ".lua") {
                // relatif au projet, avec des '/' : comme scriptPath scene.json
                folder.files.push_back(fs::relative(entry.path(), root, ec).generic_string());
            }
        }
        // le disque rend les fichiers dans n'importe quel ordre : on trie dossier et fichiers par nom
        std::sort(folder.folders.begin(), folder.folders.end(),
                  [](const ScriptFolder& a, const ScriptFolder& b) { return a.name < b.name; });
        std::sort(folder.files.begin(), folder.files.end());
    }
}

// relit l'arborescence du dossier code/ du projet
void Application::refreshScriptFiles() {
    scriptTree = ScriptFolder{};    // on repart de zéro
    if (currentProjectDir.empty()) return;
    const std::filesystem::path root = currentProjectDir;
    scanScriptFolder(root, root / "code", scriptTree);
}

// ouvre un script dans un oglet ; si il est déjà ouvert on met son onglet devant 
void Application::openScript(const std::string& rel) {
    for (size_t i = 0; i < scriptTabs.size(); ++i) {
        if (scriptTabs[i]->path == rel) {
            selectScriptTab = static_cast<int>(i);
            return;
        }
    }

    auto tab = std::make_unique<ScriptTab>();
    if (!readTextFile(std::filesystem::path(currentProjectDir) / rel, tab->diskText)) {
        scriptStatus = Lang::fmt("Cannot open: %s", rel.c_str());
        return;
    }
    tab->path = rel;
    tab->editor.SetLanguage(TextEditor::LookupLanguage("Lua"));     // les couleur pour Lua 
    // (dans l'éditeur de script pour ne pas que le texte soit tout gris)
    tab->editor.SetText(tab->diskText);
    tab->markSaved();          // tel quel dans le stockage pas de *
    // l'éditeur appelle cette petite focntion à chaque changement du texte 
    ScriptTab* raw = tab.get();
    tab->editor.SetTransactionCallback([raw](const TextEditor::Changes&) { raw->textChanged = true; });
    // la liste des fonctions quand on tape Engine.
    TextEditor::AutoCompleteConfig config;
    config.triggerCodePoints = ".";         // le . ouvre la liste, en plus des lettres 
    config.suggestionWidth = 50;            // largeur en lettres, pour voir les paramètres
    config.noSuggestionsLabel = Lang::tr("No suggestion");
    config.callback = [raw](TextEditor::AutoCompleteState& state) { suggestEngine(raw->editor, state); };
    tab->editor.SetAutoCompleteConfig(&config);
    scriptTabs.push_back(std::move(tab));
    selectScriptTab = static_cast<int>(scriptTabs.size()) -1;
}

// à gauche les scripts du projet, un clic ouvre le fichier
void Application::drawScriptFilesPanel() {
    ImGui::Begin(trWin("Scripts", "scriptfiles").c_str(), nullptr, panelFlags);
    
    // nouveau script : un nom, puis le bouton
    ImGui::SetNextItemWidth(-FLT_MIN);      // toute la largeur
    ImGui::InputTextWithHint("##newscript", Lang::tr("Script name"), &newScriptName);
    if (ImGui::Button(Lang::tr("New script"))) ImGui::OpenPopup("scriptmodels");
    std::string model;
    if (pickScriptModel(model)) createScript(newScriptName, model);
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Refresh"))) refreshScriptFiles();
    ImGui::Separator();

    // pas de script de scène : on propose de le créer, sinon il faut deviner son nom
    const std::filesystem::path mainScript = std::filesystem::path(currentProjectDir) / ScriptEngine::MAIN_SCRIPT;
    if (!currentProjectDir.empty() && !std::filesystem::exists(mainScript)) {
        if (ImGui::Button(Lang::tr("Create the scene script"))) createScript("main", "");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", Lang::tr("code/main.lua: runs for the whole scene, without being attached to an object."));
    }

    if (scriptTree.folders.empty() && scriptTree.files.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("No script in code/."));
    } else {
        ImGui::SetNextItemOpen(true, ImGuiCond_Once);       // code/ ouvert au premier affichage 
        if (ImGui::TreeNode("code")) {
            drawScriptFolder(scriptTree);
            ImGui::TreePop();
        }
    }
    ImGui::End();
}

// un dossier de la liste : ses ous-dossiers (repliables), puis ses fichiers
// Elle s'appelle elle même pour chaque sous-dossier ouvert
void Application::drawScriptFolder(const ScriptFolder& folder) {
    for (const auto& sub : folder.folders) {
        if (ImGui::TreeNode(sub.name.c_str())) {
            drawScriptFolder(sub);
            ImGui::TreePop();
        }
    }
    for (const auto& rel : folder.files) {
        // * si ce fichier est ouvert et pas encore enregistré
        bool modified = false;
        bool error = false;     // pastille rouge si il y en a une dedans
        for (const auto& tab : scriptTabs) {
            if (tab->path != rel) continue;
            modified = tab->isModified();
            error = tab->hasError();
        }
        const std::string name = std::filesystem::path(rel).filename().string();
        const std::string label = (error ? ERROR_DOT_SPACE : "") + name + (modified ? " *" : "") + "###" + rel;
        const bool clicked = ImGui::Selectable(label.c_str());
        if (error) drawErrorDot(palette().textError);
        if (clicked) openScript(rel);
    }
}

// au centre les fichiers ouverts avec un onglet chacun
void Application::drawScriptEditorPanel(ImGuiID dockspaceId) {
    // la première fois, la fenêtre se range dan sla zone centrale : ensuite imgui.int retient sa place 
    ImGui::SetNextWindowDockID(dockspaceId, ImGuiCond_FirstUseEver);
    ImGui::Begin(trWin("Script editor", "scripteditor").c_str(), nullptr, panelFlags);

    if (scriptTabs.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("Click a script in the list to open it."));
    } else if (ImGui::BeginTabBar("##scripttabs", ImGuiTabBarFlags_Reorderable)) {
        int closeNow = -1;      // onglet à fermer après la boucle 
        for (int i = 0; i < static_cast<int>(scriptTabs.size()); ++i) {
            ScriptTab& tab = *scriptTabs[i];
            // le nom affiché change (*), l'identifiant après ### reste le même : l'onglet ne saute pas
            const std::string label = (tab.hasError() ? ERROR_DOT_SPACE : "")
                                    + std::filesystem::path(tab.path).filename().string()
                                    + (tab.isModified() ? " *" : "") + "###" + tab.path;
            const ImGuiTabItemFlags flags = (i == selectScriptTab) ? ImGuiTabItemFlags_SetSelected : 0;
            bool open = true;       // passe à false quand on clique sur la croix
            const bool shown = ImGui::BeginTabItem(label.c_str(), &open, flags);
            if (tab.hasError()) drawErrorDot(palette().textError);  // tout de suite après l'onglet
            if (shown) {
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

                // modifié ici et ailleurs : on choisit la version à garder
                if (tab.diskChanged) {
                    ImGui::TextColored(asVec4(palette().textWarning), "%s", Lang::tr("This script was also changed in another program."));
                    if (ImGui::Button(Lang::tr("Take the other version"))) reloadScript(tab);
                    ImGui::SameLine();
                    if (ImGui::Button(Lang::tr("Keep mine"))) {
                        tab.diskChanged = false;
                        saveScript(tab);
                    }
                }

                // prend toute la place qui reste, moisn une ligne en bas pour l'erreur
                tab.editor.Render("##text", ImVec2(0.0f, -ImGui::GetTextLineHeightWithSpacing()));
                // la souris s'arrête sur une fonction Engine : on l'explique dans une bulle 
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                    if (const LuaApiEntry* entry = engineFunctionAtMouse(tab.editor)) drawFunctionTooltip(*entry);
                }
                if (tab.errorMessage.empty()) {
                    ImGui::TextDisabled("%s", Lang::tr("No syntax error"));
                } else {
                    ImGui::TextColored(asVec4(palette().textError), Lang::tr("Line %d: %s"), tab.errorLine, tab.errorMessage.c_str());
                    // Lua s'arrête à la première erreur, on previent qu'il peut en rester
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", Lang::tr("There may be others."));
                }
                ImGui::EndTabItem();
            }
            if (!open) {
                // enregistrement auto: on attend pas 1s, et on ne demande rien
                if (autoSaveScripts && tab.isModified()) saveScript(tab);
                if (tab.isModified()) {     // modifié : on demande d'abord
                    scriptTabToClose = i;
                    askCloseScript = true;
                } else {
                    closeNow = i;
                }
            }
        }
        selectScriptTab = -1;   // demande traitée
        ImGui::EndTabBar();
        if (closeNow >= 0) scriptTabs.erase(scriptTabs.begin() + closeNow);
    }

    // fermer un onglet modifié : « Enregistrer les modifications ? »
    const std::string title = std::string(Lang::tr("Save changes?")) + "###closescript";
    if (askCloseScript) {
        ImGui::OpenPopup(title.c_str());
        askCloseScript = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool valid = scriptTabToClose >= 0 && scriptTabToClose < static_cast<int>(scriptTabs.size());
        if (valid) {
            const std::string name = std::filesystem::path(scriptTabs[scriptTabToClose]->path).filename().string();
            ImGui::TextUnformatted(Lang::fmt("Save the changes to %s?", name.c_str()).c_str());
        }
        ImGui::Separator();
        if (ImGui::Button(Lang::tr("Save"))) {
            // l'enregistrement a échoué : on garde l'onglet, pour ne rien perdre
            if (valid && saveScript(*scriptTabs[scriptTabToClose])) {
                scriptTabs.erase(scriptTabs.begin() + scriptTabToClose);
            }
            scriptTabToClose = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Don't save"))) {
            if (valid) scriptTabs.erase(scriptTabs.begin() + scriptTabToClose);
            scriptTabToClose = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) {
            scriptTabToClose = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
}

// regarde si un autre logiciel a changé le fichier
void Application::checkScriptOnDisk(ScriptTab& tab) {
    std::string disk;
    if (!readTextFile(std::filesystem::path(currentProjectDir) / tab.path, disk)) return;   // effacé, on garde l'onglet
    if (disk == tab.diskText) return;       // rien de nouveau 
    tab.diskText = disk;

    if (disk == tab.editor.GetText()) {     // le même text des deux cotés
        tab.markSaved();
        tab.diskChanged = false;
    } else if (tab.isModified() || tab.textChanged) {
        tab.diskChanged = true;             // modifié des deux cotés, on demande 
    } else {
        reloadScript(tab);
    } 
}

// remplace le texte de l'onglet par celui du fichier
void Application::reloadScript(ScriptTab& tab) {
    const TextEditor::DocPos cursor = tab.editor.GetMainCursorPosition();
    tab.editor.SetText(tab.diskText);
    tab.editor.SetCursor(cursor);           // on remet le curseur ou il était 
    tab.markSaved();
    tab.diskChanged = false;
    tab.needsCheck = true;
}

// écrit l'onglet dans son fichier ; l'astérisque disparait 
bool Application::saveScript(ScriptTab& tab) {
    checkScriptOnDisk(tab);                 // on vérifie avant, sinon on écraserait le travail fait ailleurs
    if (tab.diskChanged) {
        scriptStatus = Lang::fmt("Not saved, changed in another program: %s", tab.path.c_str());
        return false;
    }

    // binary : les fins de lignes restent "\n"
    const std::string text = tab.editor.GetText();
    try {
        writeFileSafely((std::filesystem::path(currentProjectDir) / tab.path).string(), text);
    } catch (const std::exception&) {       // une couille ? bah l'ancien fichier bouge pas on va pas tout cassé 
        scriptStatus = Lang::fmt("Cannot save: %s", tab.path.c_str());
        return false;
    }
    tab.diskText = text;
    tab.markSaved();                        // le nouveau point enregistré 
    return true;
}

void Application::saveAllScripts() {
    for (auto& tab : scriptTabs) {
        if (tab->isModified()) saveScript(*tab);
    }
}

// La liste des scripts modèles : true quand on vient d'en choisir un
// modle = le fichier chosii, vide pour un script vide
bool Application::pickScriptModel(std::string& model) {
    if (!ImGui::BeginPopup("scriptmodels")) return false;
    bool picked = false;
    if (ImGui::Selectable(Lang::tr("Empty script"))) {
        model.clear();
        picked = true;
    }

    // un fichier .lua dasn le dossier = une ligne dans la liste 
    std::vector<std::filesystem::path> files;
    std::error_code ec;     // pas de dossier : la liste reste vide, sans planter 
    for (const auto& entry : std::filesystem::directory_iterator(SCRIPT_MODEL_DIR, ec)) {
        if (entry.path().extension() == ".lua") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    if (!files.empty()) ImGui::Separator();
    for (const auto& file : files) {
        const std::string name = file.stem().string();  // le nom sans .lua
        if (ImGui::Selectable(Lang::tr(name.c_str()))) {
            model = file.string();
            picked = true;
        }
    }
    ImGui::EndPopup();
    return picked;
}

// écrit un nouveau script dans le projet : une copie du modèle, ou un script vide 
bool Application::writeNewScript(const std::string& rel, const std::string& model) {
    std::string text;
    if (model.empty()) {
        text = std::string("-- ") + Lang::tr("start(): once on play. update(dt): every frame.") + "\n"
             + "-- " + Lang::tr("self: the index of the object that has this script.") + "\n"
             + "-- " + Lang::tr("All Engine functions are in the Lua help panel.") + "\n\n"
             + "function start()\nend\n\n"
             + "function update(dt)\nend\n";
    } else if (!readTextFile(model, text)) {
        return false;
    }

    const std::filesystem::path file = std::filesystem::path(currentProjectDir) / rel;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream f(file, std::ios::binary);
    f << text;
    f.close();
    return !f.fail();       // disque plein, dossier protégé, tout ça tout ça 
}

// crée code/<nom>.lua avec un modèle de départ et l'ouvre
void Application::createScript(const std::string& name, const std::string& model) {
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

    if (!writeNewScript(rel, model)) {
        scriptStatus = Lang::fmt("Cannot save: %s", rel.c_str());
        return;
    }

    newScriptName.clear();
    refreshScriptFiles();
    openScript(rel);
}

// changement de projet : on ferme les onglets, l'enregistrement se fait si on le veut
// (sinon un onglet enregistré plus tard s'écrirait dans le nouveau projet)
void Application::closeAllScripts() {
    scriptTabs.clear();
    selectScriptTab = -1;
    scriptTree = ScriptFolder{};
}

// les noms des scripts modifié et pas encore enregsitré séparé par une virgule
std::string Application::modifiedScriptNames() const {
    std::string names;
    for (const auto& tab : scriptTabs) {
        if (!tab->isModified()) continue;
        if (!names.empty()) names += ", ";
        names += std::filesystem::path(tab->path).filename().string();
    }
    return names;
}

// à chque image : on met à jour l'* de chaque onglet, puis on enregistre si l'option est cochée
void Application::updateScripts() {
    const double now = ImGui::GetTime();
    // une fois par seconde suffit, pas à chaque image
    const bool lookAtDisk = now >= nextDiskCheck;
    if (lookAtDisk) nextDiskCheck = now + DISK_CHECK_DELAY;
    // pendant le Play : les scripts que le jeu n'a pas encore pris en compte 
    if (!isPlaying) playChangedScripts.clear();
    else if (lookAtDisk) playChangedScripts = scripts->changedScripts();
    for (auto& tab : scriptTabs) {
        if (tab->textChanged) {
            tab->textChanged = false;
            tab->modified = tab->editor.GetText() != tab->savedText;
            tab->lastEdit = now;        // la seconde d'attente revient à 0
            tab->needsCheck = true;
        }
        // on attends une petite pause, sinon tout clignote en rouge pendant qu'on tape du code 
        if (tab->needsCheck && now - tab->lastEdit >= SYNTAX_CHECK_DELAY) checkScript(*tab);
        if (lookAtDisk) checkScriptOnDisk(*tab);
        // pas d'enregistrement auto tant qu'on a pas choisi la version à garder
        if (autoSaveScripts && tab->isModified() && !tab->diskChanged && now - tab->lastEdit >= AUTO_SAVE_DELAY) {
            // raté pour toute raison on réesssaie dans 1s pas à chauqe image
            if (!saveScript(*tab)) tab->lastEdit = now;
        }
    }
}

// cherche une erreur de synatxe et met sas ligne en rouge 
void Application::checkScript(ScriptTab& tab) {
    tab.needsCheck = false;
    tab.editor.ClearMarkers();      // on enlève les anciennes lignes rouges 
    if (ScriptEngine::checkSyntax(tab.editor.GetText(), tab.path, tab.errorLine, tab.errorMessage)) return;
    markScriptError(tab);
}

// la ligne de l'erreur en rouge, et ou elle commence en orange
void Application::markScriptError(ScriptTab& tab) {
    // Lua compte à partir de 1, l'éditeur à partir de 0. Un peu transparent pour lire le texte
    const ImU32 red = ImGui::GetColorU32(basePalette().textError, 0.35f);
    if (tab.errorLine > 0) tab.editor.AddMarker(tab.errorLine - 1, red, red, tab.errorMessage, tab.errorMessage);

    // "(to close 'if' at line 2)" : Lua dit aussi ou ça commence, on le met en orange pour que ce soit lisible
    const std::string startText = "at line ";
    const size_t p = tab.errorMessage.find(startText);
    if (p == std::string::npos) return;
    const int start = std::atoi(tab.errorMessage.c_str() + p + startText.size());
    const ImU32 orange = ImGui::GetColorU32(basePalette().textWarning, 0.25f);
    if (start > 0 && start != tab.errorLine) tab.editor.AddMarker(start - 1, orange, orange, tab.errorMessage, tab.errorMessage);
}

// clic sur une erreur dans la console : on ouvre le script à la bonne ligne 
void Application::showScriptError(const ScriptError& error) {
    setEditorMode(EditorMode::Script);
    openScript(error.path);
    if (selectScriptTab < 0) return;    // le fichier n'existe plus 
    
    ScriptTab& tab = *scriptTabs[selectScriptTab];
    tab.needsCheck = false;     // sinon la vérif de la synatxe enlève la ligne en rouge 
    tab.errorLine = error.line;
    tab.errorMessage = error.message;
    tab.editor.ClearMarkers();
    markScriptError(tab);
    if (error.line > 0) {
        tab.editor.SetCursor(TextEditor::DocPos(error.line - 1, 0));
        tab.editor.ScrollToLine(error.line - 1);
    }
}

// bouton recharger pendant le play : le jeu prends les dernier scripts modifiés 
void Application::reloadChangedScript() {
    saveAllScripts();       // le jeu lit les fichiers, pas les onglets 
    for (const auto& path : scripts->changedScripts()) scripts->restartScript(path);
    playChangedScripts = scripts->changedScripts();     // reste ceux qui ont une faute 
}