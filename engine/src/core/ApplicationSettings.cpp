#include <engine/core/Application.hpp>
#include <engine/core/EditorPresets.hpp>
#include <engine/core/InputMap.hpp>
#include <engine/core/Localization.hpp>

#include <engine/ui/EditorPalette.hpp>
#include <engine/ui/EditorTheme.hpp>
#include <engine/ui/ThemeFile.hpp>
#include <engine/ui/ThemeColorList.hpp>

#include <misc/cpp/imgui_stdlib.h>
#include <ImGuizmo.h>
#include <imgui.h>

#include <iterator>     // std::size
#include <string>
#include <algorithm>
#include <string_view>
#include <vector>

/*
La page Paramètres et tout ce qu'elle contient et applique (langues, thèmes, palette)
Tout est enregistré dans preferences.txt 
*/

namespace {
    // les thèmes du moteur et bien on les affiche dans l'ordre de la liste parce j'ai décidé 
    constexpr const char* ENGINE_THEMES[] = { "Dark", "Light", "Classic", "Blender", "Unity", "Unreal Engine", "High contrast" };

    bool isEngineTheme(const std::string& name) {
        for (const char* engineName : ENGINE_THEMES) {
            if (name == engineName) return true;
        }
        return false;
    }
    // un carré de couleur et son nom : un clic ouvre le sélecteur. true si la couleur change 
    bool editThemeColor(const char* label, ImU32& color) {
        bool changed = false;
        ImGui::PushID(label);
        if (ImGui::ColorButton("##color", screenColor(color), ImGuiColorEditFlags_NoTooltip)) ImGui::OpenPopup("picker");
        ImGui::SameLine();
        ImGui::TextUnformatted(Lang::tr(label));
        if (ImGui::BeginPopup("picker")) {
            ImVec4 c = asVec4(color);
            if (ImGui::ColorPicker3("##picker", &c.x, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_DisplayHex)) {
                color = ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, 1.0f));
                changed = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return changed;
    }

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
void Application::applyTheme(const std::string& name) {
    currentTheme = name;
    // Les thèmes d'ImGui (ils sont sympa mais bon on veut du fun nous) ne changent que les couleurs donc on remet aussi leurs formes
    // sinon ils gardent celle qui thème d'avant et bah en fait c'est pas les même donc on les change aussi voilà
    applyThemeShape(Themes::DEFAULT_ROUNDING, Themes::DEFAULT_SPACING);

    ThemeFile chosen;
    bool imguiColors = false;       // true : les couleurs d'ImGui telles quelles, sans calcul
    if      (name == "Dark")            { ImGui::StyleColorsDark();     imguiColors = true; }
    else if (name == "Light")           { ImGui::StyleColorsLight();    imguiColors = true; }
    else if (name == "Classic")         { ImGui::StyleColorsClassic();  imguiColors = true; }
    else if (name == "Blender")         chosen.theme = Themes::BLENDER;
    else if (name == "Unity")           chosen.theme = Themes::UNITY;
    else if (name == "Unreal Engine")   chosen.theme = Themes::UNREAL;
    else if (name == "High contrast")   chosen = { Themes::HIGH_CONTRAST, Themes::HIGH_CONTRAST_COLORS };
    else if (!loadThemeFile(name, chosen)) {
        // bon et si le fichier il est plus là, eh bien on revient sur le thème... Classique ! pareil si on ne peut pas le lire
        ImGui::StyleColorsClassic();
        imguiColors = true;
        currentTheme = "Classic";
    }

    if (imguiColors) chosen.theme = themeFromStyle();   // pour avoir de quoi remplir les réglages 
    else             applyEditorTheme(chosen.theme, chosen.colors);
    themeEdit = chosen;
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
    if (ImGui::Checkbox(Lang::tr("Reopen the last project at launch"), &reopenLastProject)) savePrefs();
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
    ImGui::SeparatorText(Lang::tr("Scripts"));
    ImGui::Checkbox(Lang::tr("Save scripts automatically"), &autoSaveScripts);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", Lang::tr("Writes the file 1 second after the last key press."));
}

void Application::drawThemeSettings() {
    EditorTheme& t = themeEdit.theme;
    bool changed = false;
    // | et pas || : avec ||, les réglages suivants ne serait plus dessiné dès que tu changes un truc 
    changed |= editThemeColor("Background", t.background);
    changed |= editThemeColor("Panels",     t.panel);
    changed |= editThemeColor("Text",       t.text);
    changed |= editThemeColor("Accent",     t.accent);

    float percent = t.opacity * 100.0f;     // plsu parlant que 0.85 ou je ne sais quoi 
    if (ImGui::SliderFloat(Lang::tr("Opacity"), &percent, Themes::MIN_OPACITY * 100.0f, 100.0f, "%.0f %%")) {
        t.opacity = percent / 100.0f;
        changed = true;
    }
    changed |= ImGui::SliderFloat(Lang::tr("Rounding"), &t.rounding, 0.0f, Themes::MAX_ROUNDING, "%.0f px");
    changed |= ImGui::SliderFloat(Lang::tr("Spacing"), &t.spacing, Themes::MIN_SPACING, Themes::MAX_SPACING, "%.0f px");

    if (changed) themeChanged();

    // on écrit le fichier une fois la souris relachée, pas a chaque image 
    if (themeUnsaved && !ImGui::IsAnyItemActive()) {
        themeUnsaved = false;
        if (saveThemeFile(currentTheme, themeEdit)) savePrefs();
        else sceneMessage = Lang::fmt("Cannot save: %s", currentTheme.c_str());
    }
}

void Application::themeChanged() {
    // un thème moteur ne change jamais : on fait une copie et les modif se font dessus 
    if (isEngineTheme(currentTheme)) currentTheme = freeThemeName(Lang::tr("Custom"));
    applyEditorTheme(themeEdit.theme, themeEdit.colors);
    themeUnsaved = true; 
}

void Application::drawThemeColors() {
    constexpr float AUTO_COLUMN = 280.0f;       // où commence « auto », en pixels
    std::vector<ThemeColor>& colors = themeEdit.colors;
    std::string_view group;
    bool open = false;
    bool changed = false;

    for (const ThemeColorInfo& info : THEME_COLORS) {
        if (group != info.group) {      // un nouveau groupe : son titre, replié par défaut 
            group = info.group;
            open = ImGui::CollapsingHeader(Lang::tr(info.group));
        }
        if (!open) continue;

        ImGui::PushID(info.index);      // plusieurs couleurs s'appellent « Normal »
        const auto it = std::find_if(colors.begin(), colors.end(),
                                     [&](const ThemeColor& c) { return c.index == info.index; });
        const bool chosen = it != colors.end();     // sinon elle est calculée
        ImU32 color = chosen ? it->color : shownColor(info.index);

        if (editThemeColor(info.label, color)) {
            if (chosen) it->color = color;
            else        colors.push_back({ info.index, color });
            changed = true;
        } else {
            ImGui::SameLine(AUTO_COLUMN);
            if (!chosen) {
                ImGui::TextDisabled("%s", Lang::tr("auto"));
            } else if (ImGui::SmallButton(Lang::tr("Back to auto"))) {
                colors.erase(it);
                changed = true;
            }
        }
        ImGui::PopID();
    }
    if (changed) themeChanged();
}

void Application::drawThemeButtons() {
    const bool engineTheme = isEngineTheme(currentTheme);

    if (ImGui::Button(Lang::tr("Duplicate theme"))) {
        currentTheme = freeThemeName(engineTheme ? std::string(Lang::tr("Custom")) : currentTheme);
        applyEditorTheme(themeEdit.theme, themeEdit.colors);
        themeUnsaved = true;        // drawThemeSettings écrira le fichier comme un grand 
    }
    if (engineTheme) {
        ImGui::TextDisabled("%s", Lang::tr("Change a setting to make your own copy."));
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Rename theme"))) {
        themeNewName = currentTheme;
        ImGui::OpenPopup("renametheme");
    }
    ImGui::SameLine();
    if (ImGui::Button(Lang::tr("Delete theme"))) ImGui::OpenPopup("deletetheme");
    ImGui::TextDisabled(Lang::tr("Saved in themes/%s.txt"), currentTheme.c_str());

    if (ImGui::BeginPopup("renametheme")) {
        ImGui::InputText(Lang::tr("Name"), &themeNewName);
        // pourquoi ton nom il va pas ou nullptr si il est good
        const char* problem = nullptr;
        if (!validThemeName(themeNewName)) problem = Lang::tr("This name cannot be used.");
        else if (themeNewName != currentTheme && (isEngineTheme(themeNewName) || freeThemeName(themeNewName) != themeNewName))
                 problem = Lang::tr("This name is already taken.");

        if (problem) {
            ImGui::TextColored(asVec4(palette().textWarning), "%s", problem);
        } else if (ImGui::Button(Lang::tr("Confirm"))) {
            if (themeNewName == currentTheme || renameThemeFile(currentTheme, themeNewName)) {
                currentTheme = themeNewName;
                savePrefs();
            } else {
                sceneMessage = Lang::fmt("Cannot save: %s", themeNewName.c_str());
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopup("deletetheme")) {
        ImGui::Text(Lang::tr("Delete \"%s\"?"), currentTheme.c_str());
        ImGui::TextDisabled("%s", Lang::tr("Ctrl+Z cannot undo this."));
        if (ImGui::Button(Lang::tr("Confirm"))) {
            deleteThemeFile(currentTheme);
            themeUnsaved = false;       // sinon on réécrirait le fichier juste après et c'est pas ce qu'on veut
            applyTheme("Classic");
            savePrefs();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void Application::drawSettingsAppearance() {
    if (ImGui::BeginCombo(Lang::tr("Theme"), Lang::tr(currentTheme.c_str()))) {
        // relu à chaque ouverture comme ça ton fichier il apprait tout seul comme par magie sauf que la c'est du code (dingue je sais)
        if (ImGui::IsWindowAppearing()) themeFiles = listThemeFiles();

        for (const char* name : ENGINE_THEMES) {
            if (ImGui::Selectable(Lang::tr(name), currentTheme == name)) applyTheme(name);
        }
        if (!themeFiles.empty()) ImGui::Separator();
        for (const std::string& name : themeFiles) {
            if (isEngineTheme(name)) continue;      // imaginons pour la science bien sur, qu'un thème que l'user a fait porte exactement le même nom :
            // et bien on s'en fous ça ne le remplacera pas 
            if (ImGui::Selectable(name.c_str(), currentTheme == name)) applyTheme(name);
        }
        ImGui::EndCombo();
    }
    drawThemeButtons();
    drawThemeSettings();
    ImGui::Separator();
    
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
    // replié par défaut : la plupart du temps, les réglages du dessus suffisent 
    if (ImGui::CollapsingHeader(Lang::tr("Detailed colors"))) {
        ImGui::Indent();
        drawThemeColors();
        ImGui::Unindent();
    }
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