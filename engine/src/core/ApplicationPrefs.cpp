#include <engine/core/Application.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <algorithm>
#include <fstream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

/// ---- Préférences (preferences.txt) ----
// visitPrefs liste CHAQUE préférence une seule fois : sa clé dans le fichier et sa variable.
// Elle est écrite une fois mais sert deux fois : avec une lecture (chargement) et une écriture
// (enregistrement). Une clé ne peut donc plsu être écrite différemment des deux côtés.
namespace {
    // Lecteur : reçoit UNE ligne "clé=valeur" et ne remplit que la variable de cette clé.
    struct PrefReader {
        const std::string& line;

        // le texte après "clé=", ou nullptr si la ligne n'est pas celle de cette clé
        const char* valueOf(std::string_view key) const {
            const std::string_view l = line;
            if (!l.starts_with(key) || l.size() <= key.size() || l[key.size()] != '=') return nullptr;
            return line.c_str() + key.size() + 1;
        }
        // une valeur illisible (fichier abîmé) laisse simplement la valeur pas défaut
        void item(std::string_view key, bool& v)        { if (auto s = valueOf(key)) v = (s[0] == '1'); }
        void item(std::string_view key, int& v)         { if (auto s = valueOf(key)) try { v = std::stoi(s); } catch (...) {} }
        void item(std::string_view key, float& v)       { if (auto s = valueOf(key)) try { v = std::stof(s); } catch (...) {} }
        void item(std::string_view key, std::string& v) { if (auto s = valueOf(key)) v = s; }
        // une liste : la même clé sur plusieurs lignes, chacune ajoute un élément
        void item(std::string_view key, std::vector<std::string>& v) { if (auto s = valueOf(key)) v.push_back(s); }
    };

    // Ecriture : écrire "clé=valeur" pour chaque préférence. Un bool s'écrit 0 ou 1.
    struct PrefWriter {
        std::ostream& out;
        void item(std::string_view key, bool& v)        { out << key << '=' << (v ? 1 : 0) << '\n'; }
        void item(std::string_view key, int& v)         { out << key << '=' << v << '\n'; }
        void item(std::string_view key, float& v)       { out << key << '=' << v << '\n'; }
        void item(std::string_view key, std::string& v) { out << key << '=' << v << '\n'; }
        void item(std::string_view key, std::vector<std::string>& v) { for (const auto& s : v) out << key << '=' << s << '\n'; }
    };
}

// IO = PrefReader ou PrefWriter. Le compilateur fabrique une version de cette fonction pour chacun.
template <class IO>
void Application::visitPrefs(IO& io) {
    // ---- Général ----
    io.item("language",             languageIndex);
    io.item("maximizeplay",         maximizeOnPlay);
    io.item("reopen_last",          reopenLastProject);
    io.item("recent_project",       recentProjects);    // une ligne par projet

    // ---- Navigation ----
    io.item("orbit_selection",      orbitAroundSelection);
    io.item("trackpad",             trackpadMode);
    io.item("nav_orbit",            editorNav.orbitDegPerPixel);
    io.item("nav_pan",              editorNav.panPerPixel);
    io.item("nav_zoom",             editorNav.zoomPercent);
    io.item("nav_dragzoom",         editorNav.dragZoomPerPixel);
    io.item("nav_trackpad_orbit",   editorNav.trackpadOrbitDeg);
    io.item("nav_trackpad_pan",     editorNav.trackpadPanPixels);
    // gestes de souris : le bouton (-1 = aucun) et les Ctrl / Maj / Alt (GLFW_MOD_*)
    auto gesture = [&](const std::string& key, MouseGesture& g) {
        io.item(key + "_button", g.button);
        io.item(key + "_mods",   g.mods);
    };
    gesture("gesture_orbit",        editorNav.orbit);
    gesture("gesture_orbit_alt",    editorNav.orbitAlt);
    gesture("gesture_pan",          editorNav.pan);
    gesture("gesture_zoom",         editorNav.zoom);
    gesture("gesture_fly",          editorNav.fly);
    io.item("nav_emulate3",         editorNav.emulate3Button);
    io.item("camera_near",          cameraNear);
    io.item("camera_far",           cameraFar);
    // la vitesse de vol vit dans la caméra : on passe par une copie, lue puis rendue
    float flySpeed = camera->getMovementSpeed();
    io.item("fly_speed",           flySpeed);
    camera->setMovementSpeed(flySpeed);

    // ---- Affichage ----
    io.item("grid",                 gridVisible);
    io.item("grid_extent",          gridHalfSize);
    io.item("grid_step",            gridStep);
    io.item("world_axes",           showAxisGizmo);
    io.item("sun_gizmo",            showSunGizmo);
    io.item("fps_counter",          showFpsCounter);
    io.item("profiler",             showProfiler);
    io.item("colliders",            showColliders);

    // ---- Graphismes ----
    io.item("gpu",                  gpuPreference);
    io.item("shadow_auto",          shadowAutoRadius);
    io.item("shadow_radius",        shadowRadius);
    io.item("vsync",                vsync);
    io.item("fps_cap",              fpsCap);
    io.item("anisotropy",           anisotropy);

    // ---- Édition ----
    io.item("snap_translate",       snapTranslate);
    io.item("snap_rotate",          snapRotate);
    io.item("snap_scale",           snapScale);
    io.item("gizmo_local",          gizmoLocal);
    io.item("auto_save_scripts",    autoSaveScripts);

    // ---- Apparence ----
    io.item("theme",               currentTheme);           // donc son nom en fait il est vérifié par applyTheme, dinguerie
    int paletteIndex = static_cast<int>(paletteKind);       // un enum aussi meêm méthode
    io.item("palette",             paletteIndex);
    paletteKind = static_cast<PaletteKind>(paletteIndex);
    io.item("ui_locked",           uiLocked);
    io.item("ui_tip_seen",         uiTipSeen);

    // ---- Panneaux ouverts (menu Fenêtres) ----
    io.item("panel_hierarchy",     showHierarchyPanel);
    io.item("panel_inspector",     showInspectorPanel);
    io.item("panel_lighting",      showLightPanel);
    io.item("panel_camera",        showCameraPanel);
    io.item("panel_audio",         showAudioPanel);
    io.item("panel_console",       showScriptConsole);
    io.item("panel_lua_help",      showLuaHelpPanel);
    io.item("panel_animation",     showAnimationPanel);
    io.item("panel_materials",     showMaterialPanel);
    io.item("panel_game_controls", showGameInputPanel);
    io.item("panel_prefabs",       showPrefabsPanel);
    io.item("panel_state_machine", showStateMachinePanel);
}

void Application::loadPrefs() {
    std::ifstream f("preferences.txt");
    if (f) {
        std::string line;
        while (std::getline(f, line)) {
            if (input.readLine(line)) continue;     // les touches de l'éditeur ont leur propre format 
            PrefReader reader{ line };
            visitPrefs(reader);
        }
    }

    // vérifications : un fichier modifié à la main ou abîmé ne doit rien casser
    const int paletteIndex = static_cast<int>(paletteKind);
    if (paletteIndex < 0 || paletteIndex >= static_cast<int>(PaletteKind::Count)) paletteKind = PaletteKind::Standard;
    gridHalfSize = std::clamp(gridHalfSize, GRID_MIN_EXTENT, GRID_MAX_EXTENT);
    gridStep     = std::clamp(gridStep, GRID_MIN_STEP, GRID_MAX_STEP);
    cameraNear   = std::clamp(cameraNear, CAMERA_MIN_NEAR, CAMERA_MAX_NEAR);
    cameraFar    = std::clamp(cameraFar, CAMERA_MIN_FAR, CAMERA_MAX_FAR);

    // appliquer ce qui ne se lit pas directement à chaque image 
    applyLanguage(languageIndex);       // vérifi l'index, puis charge le fichier
    applyTheme(currentTheme);
    applyPalette(paletteKind);
    regenerateGrid();
    fpsCap = std::clamp(fpsCap, 0, MAX_FPS_CAP);
    swapchain->setVsync(vsync);
    swapchainDirty = true;      // la chaîne d'affichage prend le mode choisi à la fin de la première image 
}

void Application::savePrefs() {
    if (testing) return;        // les tests ne touchent pas aux réglages de l'user 
    std::ofstream f("preferences.txt");
    if (!f) return;
    PrefWriter writer{ f };
    visitPrefs(writer);
    input.writeTo(f);
}