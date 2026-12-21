#include <engine/core/Application.hpp>
#include <engine/core/Config.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/LoadTimer.hpp>

#include <engine/renderer/UniformBufferObject.hpp>
#include <engine/renderer/GridGeometry.hpp>
#include <engine/renderer/Frustum.hpp>

#include <engine/scene/AnimStateMachineSerializer.hpp>

#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stdexcept>
#include <chrono>
#include <ImGuiFileDialog.h>
#include <ImGuizmo.h>
#include <imgui.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdio>
#include <algorithm>
#include <functional>
#include <string_view>

int Application::createMaterial(const std::string& name) {
    auto varMaterial = std::make_shared<MaterialAsset>(
        vulkanContext, descriptorPool->getHandle(), materialLayout, name);
    materials.push_back(varMaterial);
    refreshMaterialSets();
    return static_cast<int>(materials.size() - 1);
}

// Retire un matériau de la bibliothèque. Les objets et les couches de terrain qui l'utilisaient
// repassent au matériau par défaut (-1), et les numéros des matériaux suivants bassent de 1.
void Application::deleteMaterial(int index) {
    if (index < 0 || index >= static_cast<int>(materials.size())) return;
    pushUndo();     // l'instantané garde le matériau en vie : Ctrl+Z le rend

    // le numéro d'un matériau une foiis celui-ci retiré de la liste
    auto shifted = [index](int m) { return m == index ? -1 : (m > index ? m - 1 : m); };
    for (auto& o : sceneObjects) o->materialIndex = shifted(o->materialIndex);
    for (int& layer : terrain->layerMaterial) layer = shifted(layer);

    materials.erase(materials.begin() + index);
    // la selection passe au matériau suivant, qui a pris sa place (ou au dernier, ou à aucun)
    selectedMaterial = std::min(index, static_cast<int>(materials.size()) - 1);
    refreshMaterialSets();
}

void Application::refreshMaterialSets() {
    std::vector<VkDescriptorSet> sets;
    sets.reserve(materials.size());
    for (const auto& m : materials) sets.push_back(m->getSet());
    commandBuffer->setMaterials(sets, defaultMaterial->getSet());
}

void Application::saveAnimMachines() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(currentProjectDir) / "assets" / "anims";
    for (const auto& sm : animMachines) {
        const fs::path file = dir / AnimStateMachineSerializer::fileNameFor(sm->name);
        try {
            AnimStateMachineSerializer::save(*sm, file.string());
        } catch (const std::exception& e) {
            std::cerr << "[save] " << sm->name << " : " << e.what() << std::endl;
            sceneMessage += " | " + Lang::fmt("State machine not saved: %s", sm->name.c_str());
        }
    }

    // machines supprimées ou renommées : on efface leur ancien fichier,
    // sauf si une machine actuelle porte ce nom (suppression annulée par Ctrl+Z)
    for (const auto& f : pendingMachineDeletes) {
        bool used = false;
        for (const auto& sm : animMachines) {
            if (AnimStateMachineSerializer::fileNameFor(sm->name) == f) used = true;
        }
        std::error_code ec;
        if (!used) fs::remove(dir / f, ec);
    }
    pendingMachineDeletes.clear();
}

void Application::loadAnimMachines() {
    namespace fs = std::filesystem;
    animMachines.clear();
    pendingMachineDeletes.clear();  // un autre projet : rien à supprimer 

    const fs::path dir = fs::path(currentProjectDir) / "assets" / "anims";
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;

    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.path().extension() != ".animsm") continue;
        try {
            std::string warnings;
            animMachines.push_back(AnimStateMachineSerializer::load(entry.path().string(), warnings));
            if (!warnings.empty()) {
                std::cerr << "[load]" << warnings << std::endl;
                sceneMessage += warnings;
            }
        } catch (const std::exception& e) {
            std::cerr << "[load] " << e.what() << std::endl;
            sceneMessage += " | " + Lang::fmt("Unreadable state machine: %s", entry.path().filename().string().c_str());
        }
    }

    // directory_iterator ne garantit aucun ordre : on trie pour un résultat stable
    std::sort(animMachines.begin(), animMachines.end(), [](const auto& a, const auto& b) { return a->name < b->name; }); 
}

std::shared_ptr<AnimStateMachineAsset> Application::findAnimMachine(const std::string& name) const {
    if (name.empty()) return nullptr;
    for (const auto& sm : animMachines) {
        if (sm->name == name) return sm;
    }
    return nullptr;
}

void Application::updateAnimations(float dt) {
    std::vector<VkDescriptorSet> objBoneSets(sceneObjects.size(), VK_NULL_HANDLE);
    size_t slot = 0;

    for (size_t i = 0; i < sceneObjects.size(); ++i) {
        auto& obj = sceneObjects[i];
        int meshIdx = obj->meshIndex;
        if (meshIdx < 0 || meshIdx >= static_cast<int>(availableMeshes.size())) continue;
        if (!obj->active) continue;

        const auto& mesh =availableMeshes[meshIdx];
        if (!mesh || !mesh->isSkinned()) continue;
        if (mesh->getSkeleton().bones.size() > BoneBuffer::MaxBones) continue;

        const auto& clips = mesh->getClips();
        if (isPlaying) stepStateMachine(*obj, clips);
        std::vector<glm::mat4> mats;

        const auto& sk = mesh->getSkeleton();

        if (obj->animClip >= 0 && obj->animClip < static_cast<int>(clips.size())) {
            const AnimationClip& c = clips[obj->animClip];

            if (obj->animPlaying) obj->animTime += dt * obj->animSpeed;

            if (c.duration > 0.0f) {
                if (obj->animLoop) {
                    obj->animTime = std::fmod(obj->animTime, c.duration);
                    if (obj->animTime < 0.0f) obj->animTime += c.duration;
                } else {
                    obj->animTime = std::clamp(obj->animTime, 0.0f, c.duration);
                }
            }
            obj->animJustEnded = obj->animLoop ? (obj->animTime < obj->animLastTime) : (c.duration > 0.0f && obj->animTime >= c.duration - ANIM_TIME_EPSILON);

            // --- notifications : on déclenche celles franchies depuis l'image précédente 
            if (isPlaying && obj->animPlaying && !c.notifies.empty()) {
                float from = obj->animLastTime;
                float to = obj->animTime;

                for (const auto& note : c.notifies) {
                    bool crossed;
                    if (to >= from) {
                        crossed = (note.time > from && note.time <= to);
                    } else {
                        crossed = (note.time > from) || (note.time <= to);
                    }
                    if (crossed) {
                        std::string err;
                        scripts->callNotify(static_cast<int>(i), note.name, err);
                        if (!err.empty()) std::cout << err;
                    }
                }
            }
            obj->animLastTime = obj->animTime;

            Pose pose = c.samplePose(sk, obj->animTime);

            if (obj->animBlend < 1.0f && obj->animPrevClip >= 0 && obj->animPrevClip < static_cast<int>(clips.size())) {
                
                const AnimationClip& p = clips[obj->animPrevClip];
                obj->animPrevTime += dt;
                if (p.duration > 0.0f) obj->animPrevTime = std::fmod(obj->animPrevTime, p.duration);

                Pose prev = p.samplePose(sk, obj->animPrevTime);
                pose = blendPoses(prev, pose, obj->animBlend);

                obj->animBlend += (obj->animBlendDuration > 0.0f) ? dt / obj->animBlendDuration : 1.0f;
                if (obj->animBlend >= 1.0f) {
                    obj->animBlend = 1.0f;
                    obj->animPrevClip = -1;
                }
            }
            mats = sk.skinMatricesFromPose(pose);
        } else {
            mats= sk.skinMatrices();
        }

        if (slot >= bonePool.size()) {
            bonePool.push_back(std::make_unique<BoneBuffer>(vulkanContext, descriptorPool->getHandle(), boneLayout));
        }
        bonePool[slot]->upload(mats);
        objBoneSets[i] = bonePool[slot]->getSet();
        ++slot;
        
    }
    commandBuffer->setBoneSets(objBoneSets);
}

void Application::clearScene() {
    sceneObjects.clear();
    nextObjectId = 1;

    if (availableMeshes.empty()) {
        loadBuiltinMeshes();
    } else {
        availableMeshes.resize(builtinMeshCount);
        meshNames.resize(builtinMeshCount);
    }

    selectedObjectIndex = -1;
    selectedObjects.clear();

    commandBuffer->setSceneObjects(sceneObjects);
}

void Application::saveScene() {
    if (currentProjectDir.empty()) {
        sceneMessage = Lang::tr("Pick a folder first with 'Save as...'");
        return;
    }
    try {
        namespace fs = std::filesystem;
        createProjectHierarchy(currentProjectDir);

        auto copyAsset = [&](const std::string& src, const char* sub) {
            if (src.empty()) return;
            fs::path s(src);
            std::error_code ec;
            if (!fs::exists(s, ec)) return;

            fs::path d = fs::path(currentProjectDir) / "assets" / sub / s.filename();

            if (fs::exists(d, ec) && fs::equivalent(s, d, ec)) return;

            fs::copy_file(s, d, fs::copy_options::overwrite_existing, ec);
            if (ec) sceneMessage = Lang::fmt("Copy failed: %s (%s)",
                                             s.filename().string().c_str(), ec.message().c_str());

            if (s.extension() == ".obj") {
                fs::path mtl = s; mtl.replace_extension(".mtl");
                if (fs::exists(mtl, ec)) {
                    fs::path dm = fs::path(currentProjectDir) / "assets" / sub / mtl.filename();
                    if (!(fs::exists(dm, ec) && fs::equivalent(mtl, dm, ec)))
                        fs::copy_file(mtl, dm, fs::copy_options::overwrite_existing, ec);
                }
            }
        };

        TerrainData td;
        td.hasTerrain  = true;
        td.resX = terrain->getResX();   td.resY = terrain->getResY();
        td.sizeX = terrain->getSizeX(); td.sizeY = terrain->getSizeY();
        td.uvTiling   = terrain->getUvTiling();
        td.renderMode = commandBuffer->getTerrainRenderMode();
        td.layers     = terrainLayers;
        td.position   = terrain->position;
        td.rotation   = terrain->getEulerDegrees();
        td.scale      = terrain->scale;
        td.heightmapFile = "terrain.bin";

        EnvironmentData ed;
        ed.exposure        = exposure;
        ed.envIntensity    = shininess;
        ed.showSky         = showSky;
        ed.lightDirection  = lightDirection;
        ed.lightColor      = lightColor;
        ed.lightIntensity  = lightIntensity;
        ed.ambientStrength = ambientStrength;

        std::vector<MaterialData> mats;
        for (const auto& mp : materials) {
            MaterialData md;
            const MaterialParams& p = mp->params();
            md.name = mp->getName();
            md.baseColor = p.baseColor;   md.emissive = p.emissive;
            md.metallic = p.metallic;     md.roughness = p.roughness;
            md.aoStrength = p.aoStrength; md.normalStrength = p.normalStrength;
            md.heightScale = p.heightScale;
            md.alphaCutoff = p.alphaCutoff;
            md.uvTiling = p.uvTiling;

            for (int i = 0; i < 8; ++i) {
                const std::string& src = mp->getMapPath(i);
                copyAsset(src, "materiaux");
                md.mapPaths[i] = src.empty() ? std::string("")
                    : "assets/materiaux/" + fs::path(src).filename().string();
            }
            mats.push_back(md);
        }

        const std::string& envSrc = environment->getPath();
        copyAsset(envSrc, "materiaux");
        ed.envPath = envSrc.empty() ? std::string("")
            : "assets/materiaux/" + fs::path(envSrc).filename().string();

        auto bakeTexture = [&](const std::string& src) -> std::string {
            if (src.empty()) return std::string();
            fs::path s(src);
            std::error_code ec;
            if (!fs::exists(s, ec)) return std::string();
            copyAsset(src, "textures");
            return "../textures/" + s.filename().string();
        };

        for (size_t i = 0; i < availableMeshes.size(); ++i) {
            if (!availableMeshes[i]->getBuiltinName().empty()) continue ;
            const std::string src = availableMeshes[i]->getModelPath();
            if (MeshCache::isCacheFile(src)) continue;   // déjà cuit
            if (availableMeshes[i]->isSkinned()) continue; // idem : pas de cuisson

            bool used = false;
            for (const auto& o : sceneObjects) {
                if (o->meshIndex == static_cast<int>(i)) { used = true; break; }
            }
            if (!used) continue;

            std::string base = !src.empty()
                             ? fs::path(src).stem().string()
                             : ((i < meshNames.size() && !meshNames[i].empty())
                                ? fs::path(meshNames[i]).stem().string() : std::string("mesh"));
            for (char& c : base) {
                if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
            }
            if (base.empty()) base = "mesh";

            fs::path dst = fs::path(currentProjectDir) / "assets" / "models"
                         / (base + "_" + std::to_string(i) + ".emesh");

            MeshCacheData data = availableMeshes[i]->toCacheData();
            for (auto& sm : data.subMeshes) {
                sm.diffusePath = bakeTexture(sm.diffusePath);
                sm.normalPath  = bakeTexture(sm.normalPath);
            }

            // Le cache ne doit JAMAIS faire échouer l'enregistrement de la scène.
            try {
                MeshCache::save(dst.string(), data);
                availableMeshes[i]->setModelPath(dst.string());
            } catch (const std::exception& e) {
                sceneMessage += " | " + Lang::fmt("Mesh cache skipped: %s", e.what());
                continue;
            }
            availableMeshes[i]->setModelPath(dst.string());
        }

        // Copie des assets des objets
        for (const auto& mesh : availableMeshes) {
            if (!mesh->getBuiltinName().empty()) continue;
            copyAsset(mesh->getModelPath(),   "models");
            copyAsset(mesh->getTexturePath(), "textures");
        }

        // Copie des 4 matériaux du terrain
        for (int i = 0; i < 4; ++i) {
            td.layerMaterial[i] = terrain->layerMaterial[i];
        }

        fs::path hmPath = fs::path(currentProjectDir) / "terrain.bin";
        terrain->saveHeightmap(hmPath.string());

        fs::path scenePath = fs::path(currentProjectDir) / "scene.json";
        for (auto& a : loadAnimations) {
            copyAsset(a.file, "anims");
        }

        // les clips "sur place"
        std::vector<RemovedClipData> inPlaceClips;
        for (size_t m = 0; m < availableMeshes.size() && m < meshNames.size(); ++m) {
            for (const auto& cl : availableMeshes[m]->getClips()) {
                if (cl.inPlace) inPlaceClips.push_back({ meshNames[m], cl.name });
            }
        }

        std::vector<NotifyData> notifiesData;
        for (size_t m = 0; m <availableMeshes.size(); ++m) {
            if (!availableMeshes[m]->isSkinned()) continue;
            for (const auto& cl : availableMeshes[m]->getClips()) {
                for (const auto& note : cl.notifies) {
                    notifiesData.push_back({meshNames[m], cl.name, note.time, note.name });
                }
            }
        }

        saveAnimMachines();

        try {
            gameInput.save((fs::path(currentProjectDir) / "input.json").string());
        } catch (const std::exception& e) {
            std::cerr << "[save] " << e.what() << std::endl;
        }

        SceneSerializer::save(scenePath.string(), sceneObjects, availableMeshes, *camera, td, ed, mats, loadAnimations, notifiesData, removedClips, inPlaceClips, gameCamera, gameAudio);
        std::cout << "[save] " << sceneObjects.size() << " objets -> "
                  << scenePath.string() << std::endl;
        sceneMessage = Lang::fmt("Project saved: %s", currentProjectDir.c_str());
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Save error: %s", e.what());
    }
}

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
    };

    // Ecriture : écrire "clé=valeur" pour chaque préférence. Un bool s'écrit 0 ou 1.
    struct PrefWriter {
        std::ostream& out;
        void item(std::string_view key, bool& v)        { out << key << '=' << (v ? 1 : 0) << '\n'; }
        void item(std::string_view key, int& v)         { out << key << '=' << v << '\n'; }
        void item(std::string_view key, float& v)       { out << key << '=' << v << '\n'; }
        void item(std::string_view key, std::string& v) { out << key << '=' << v << '\n'; }
    };
}

// IO = PrefReader ou PrefWriter. Le compilateur fabrique une version de cette fonction pour chacun.
template <class IO>
void Application::visitPrefs(IO& io) {
    // ---- Général ----
    io.item("language",             languageIndex);
    io.item("maximizeplay",         maximizeOnPlay);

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

    // ---- Apparence ----
    // le thème est un enum : on passe par un int (vérifié au chargement, dans loadPrefs)
    int theme = static_cast<int>(currentTheme);
    io.item("theme",               theme);
    currentTheme = static_cast<Theme>(theme);
    int paletteIndex = static_cast<int>(paletteKind);       // un enum aussi meêm méthode
    io.item("palette",             paletteIndex);
    paletteKind = static_cast<PaletteKind>(paletteIndex);
    io.item("ui_locked",           uiLocked);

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
    const int theme = static_cast<int>(currentTheme);
    if (theme < 0 || theme >= static_cast<int>(Theme::Count)) currentTheme = Theme::Classic;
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
    std::ofstream f("preferences.txt");
    if (!f) return;
    PrefWriter writer{ f };
    visitPrefs(writer);
    input.writeTo(f);
}

void Application::loadScene() {

    LoadTimer timer;    // temps de chaque phase, affiché à la fin

    try {
        namespace fs = std::filesystem;
        fs::path scenePath = fs::path(currentProjectDir) / "scene.json";
        std::cout << "[load] fichier : " << scenePath.string() << std::endl;
        SceneData scene = SceneSerializer::load(scenePath.string());

        auto resolve = [&](const std::string& p) { return projectPath(p); };

        // 1. Vider la scène actuelle.
        clearScene();

        // 2. Restaurer la caméra.
        camera->setState(scene.cameraPosition, scene.cameraYaw, scene.cameraPitch);

        timer.mark("scene.json");

        // --- Matériaux partagés (avant les objets, qui les référencent) ---
        materials.clear();
        for (const auto& md : scene.materials) {
            int idx = createMaterial(md.name);
            MaterialParams& p = materials[idx]->params();
            p.baseColor = md.baseColor;   p.emissive = md.emissive;
            p.metallic = md.metallic;     p.roughness = md.roughness;
            p.aoStrength = md.aoStrength; p.normalStrength = md.normalStrength;
            p.heightScale = md.heightScale;
            p.alphaCutoff = md.alphaCutoff;
            p.uvTiling = md.uvTiling;
            materials[idx]->uploadParams();

            for (int i = 0; i < 8; ++i) {
                if (md.mapPaths[i].empty()) continue;
                try {
                    materials[idx]->setMap(i, resolve(md.mapPaths[i]));
                } catch (const std::exception&) {
                    sceneMessage += " | " + Lang::fmt("Map not found: %s", md.mapPaths[i].c_str());
                }
            }
        }
        refreshMaterialSets();
        selectedMaterial = materials.empty() ? -1 : 0;

        // --- Machines à états (avant les objets, qui les référencent) ---
        loadAnimMachines();

        // --- Actions de jeu : input.json, sinon celles par défaut ---
        gameInput.resetDefaults();
        const fs::path inputFile = fs::path(currentProjectDir) / "input.json";
        std::error_code inputEc;
        if (fs::exists(inputFile, inputEc)) {
            try {
                gameInput.load(inputFile.string());
            } catch (const std::exception& e) {
                std::cerr << "[load] " << e.what() << std::endl;
                sceneMessage += std::string(" | ") + Lang::tr("Game input unreadable, defaults used");
            }
        }

        timer.mark("materiaux, machines, actions");

        // Un mesh cassé fait sauter un objet : les index se décalent, il faut une table.
        std::vector<int> indexMap(scene.objects.size(), -1);

        // 3. Recréer chaque objet : un Mesh depuis les chemins, puis un SceneObject.
        for (size_t oi = 0; oi < scene.objects.size(); ++oi) {
            auto newObject = createObject(scene.objects[oi], true);
            if (!newObject) continue;   // modèle introuvable : on saute cet objet, le reste se charge 
            sceneObjects.push_back(newObject);
            indexMap[oi] = static_cast<int>(sceneObjects.size()) - 1;
        }

        timer.mark("modeles");

        // animations du projet : d'abord les clips, ensuite l'état de lecture
        loadAnimations.clear();
        for (const auto& ref : scene.animations) {
            std::string full = resolve(ref.file);
            for (size_t m = 0; m < availableMeshes.size(); ++m) {
                if (m >= meshNames.size() || meshNames[m] != ref.meshName) continue;
                if (!availableMeshes[m]->isSkinned()) continue;
                try {
                    auto varNewClips = Model::loadAnimations(full, availableMeshes[m]->getSkeleton());
                    availableMeshes[m]->addClips(varNewClips);
                    loadAnimations.push_back({ ref.meshName, full });
                } catch (const std::exception& e) {
                    sceneMessage += " | " + Lang::fmt("Animation skipped: %s", e.what());
                }
                break;
            }
        }

        // clips supprimés dans l'éditeur : retirés une fois tout chargé 
        removedClips = scene.removedClips;
        for (const auto& rc : removedClips) {
            for (size_t m = 0; m < availableMeshes.size() && m < meshNames.size(); ++m) {
                if (meshNames[m] != rc.meshName) continue;
                auto& cl = availableMeshes[m]->getClipsMutable();
                cl.erase(std::remove_if(cl.begin(), cl.end(),
                [&](const AnimationClip& c) { return c.name == rc.clipName; }), cl.end());
            }
        }

        for (const auto& ip : scene.inPlaceClips) {
            for (size_t m = 0; m < availableMeshes.size() && m < meshNames.size(); ++m) {
                if (meshNames[m] != ip.meshName) continue;
                for (auto& cl : availableMeshes[m]->getClipsMutable()) {
                    if (cl.name == ip.clipName) cl.inPlace = true;
                }
            }
        }

        for (const auto& nd : scene.notifies) {
            for (size_t m = 0; m < availableMeshes.size(); ++m) {
                if (m >= meshNames.size() || meshNames[m] != nd.meshName) continue;
                for (auto& cl :availableMeshes[m]->getClipsMutable()) {
                    if (cl.name == nd.clipName) cl.notifies.push_back({ nd.time, nd.name });
                }
                break;
            }
        }

        // les clips existent maintenant : on peut les trouver par nom
        for (size_t oi = 0; oi < scene.objects.size(); ++oi) {
            int k = indexMap[oi];
            if (k < 0) continue;
            auto& varObj = sceneObjects[k];
            const auto& varData = scene.objects[oi];
            varObj->animSpeed = varData.animSpeed;
            varObj->animLoop = varData.animLoop;
            varObj->animPlaying = varData.animPlaying;
            varObj->stateMachine.asset = findAnimMachine(varData.stateMachine);
            varObj->animClip = -1;
            if (!varData.animClipName.empty() && varObj->meshIndex >=0 && varObj->meshIndex < static_cast<int>(availableMeshes.size())) {
                const auto& varClip =availableMeshes[varObj->meshIndex]->getClips();
                for (size_t c = 0; c < varClip.size(); ++c) {
                    if (varClip[c].name == varData.animClipName) { varObj->animClip = static_cast<int>(c); break; }
                }
            }
        }

        commandBuffer->setSceneObjects(sceneObjects);
        for (size_t k = 0; k < sceneObjects.size(); ++k) {
            std::cout << "[load] apres boucle, objet " << k
                      << " materialIndex = " << sceneObjects[k]->materialIndex << std::endl;
        }

        // Seconde passe : les parents, traduits via la table d'index.
        for (size_t oi = 0; oi < scene.objects.size(); ++oi) {
            int newIdx = indexMap[oi];
            if (newIdx < 0) continue;
            int oldParent = scene.objects[oi].parent;
            sceneObjects[newIdx]->parent =
                (oldParent >= 0 && oldParent < static_cast<int>(indexMap.size()))
                ? indexMap[oldParent] : -1;
        }
        updateWorldMatrices();

        timer.mark("animations");

        if (scene.terrain.hasTerrain) {
            const TerrainData& td = scene.terrain;

            terrain->rebuild(td.resX, td.resY, td.sizeX, td.sizeY);

            fs::path hmPath = fs::path(currentProjectDir) / td.heightmapFile;
            terrain->loadHeightmap(hmPath.string());

            terrain->position = td.position;
            terrain->setEulerDegrees(td.rotation);
            terrain->scale = td.scale;
            terrain->setUvTiling(td.uvTiling);

            terrainLayers = td.layers;
            commandBuffer->setTerrainLayers(td.layers);
            commandBuffer->setTerrainRenderMode(td.renderMode);

            commandBuffer->setTerrain(
                terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
                terrain->getIndexCount(), terrain->getUniformSet(),terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount());

            // Reflété dans l'UI
            terrainResX = td.resX;   terrainResY = td.resY;
            terrainSizeX = td.sizeX; terrainSizeY = td.sizeY;
            terrainUvTiling = td.uvTiling;

            for (int i = 0; i < 4; ++i) {
                terrain->layerMaterial[i] = td.layerMaterial[i];
            }
        }   // <-- fin du if (scene.terrain.hasTerrain)

        timer.mark("terrain");

        // --- Environnement / éclairage ---
        {
            const EnvironmentData& ed = scene.environment;
            exposure = ed.exposure;
            shininess = ed.envIntensity;
            showSky = ed.showSky;
            lightDirection = ed.lightDirection;
            lightColor = ed.lightColor;
            lightIntensity = ed.lightIntensity;
            ambientStrength = ed.ambientStrength;

            commandBuffer->setSky(skyRenderer.get(), showSky);

            if (!ed.envPath.empty()) {
                try {
                    environment->setTexture(resolve(ed.envPath));
                } catch (const std::exception&) {
                    sceneMessage += " | " + std::string(Lang::tr("Environment not found"));
                }
            }
        }

        gameCamera = scene.gameCamera;   // après les objets : sa cible est un id d'objet
        gameAudio = scene.gameAudio;
        refreshPrefabs();

        timer.mark("environnement");
        timer.report();

        sceneMessage = Lang::fmt("Scene loaded: %d object(s)", static_cast<int>(scene.objects.size()));
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Load error: %s", e.what());
    }

    for(size_t k = 0; k < sceneObjects.size(); ++k) {
        int meshIdx = sceneObjects[k]->meshIndex;
        std::cout << "[obj] " << k << " '" << sceneObjects[k]->name << "' meshIndex=" <<meshIdx;
        if (meshIdx >= 0 && meshIdx < static_cast<int>(availableMeshes.size())) {
            const auto& sk = availableMeshes[meshIdx]->getSkeleton();
            std::cout << " -> '" << meshNames[meshIdx] << "'"
                      << (availableMeshes[meshIdx]->isSkinned() ? " [skinne]" : "")
                      << " noeuds=" << sk.bones.size()
                      << " pesés=" << sk.skinnedCount();
        } else if (sceneObjects[k]->isEmpty()) {
            std::cout << "-> objet vide";
        } else {
            std::cout << "   HORS BORNES";      // problèmes si numéro inconnu
        }
        std::cout << std::endl;
    }

    undoStack.clear();
    redoStack.clear();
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
                                            ".wav,.map3,.flac,.ogg", config);
}

void Application::drawFileMenu() {
    if (ImGui::BeginMenu(Lang::tr("File"))) {
        if (ImGui::MenuItem(Lang::tr("Save"))) {
            if (currentProjectDir.empty()) {
                IGFD::FileDialogConfig config; config.path = ".";
                ImGuiFileDialog::Instance()->OpenDialog("SaveProjectDlg",
                Lang::tr("Project name and location"), ".*", config);
            } else {
                saveScene();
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
            saveScene();
            quitting = true;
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
    if (ImGuiFileDialog::Instance()->Display("ImportObjDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            std::string filePath = ImGuiFileDialog::Instance()->GetFilePathName();
            importObjModel(filePath);
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (ImGuiFileDialog::Instance()->Display("ExportGltfDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            exportScene(ImGuiFileDialog::Instance()->GetFilePathName());
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (ImGuiFileDialog::Instance()->Display("LoadHeightmapDlg")) {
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

    if (ImGuiFileDialog::Instance()->Display("SaveProjectDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            pendingProjectParent = ImGuiFileDialog::Instance()->GetCurrentPath();
            askProjectName = true;            // le flux continue avec la saisie du nom
        } else {
            projectFlowBusy = false;          // annulé -> la modale revient
        }
        ImGuiFileDialog::Instance()->Close();
    }

    if (ImGuiFileDialog::Instance()->Display("OpenProjectDlg")) {
        if (ImGuiFileDialog::Instance()->IsOk()) {
            currentProjectDir = ImGuiFileDialog::Instance()->GetCurrentPath();
            loadScene();
        }
        projectFlowBusy = false;
        ImGuiFileDialog::Instance()->Close();
    }

    if (askProjectName) {
        ImGui::OpenPopup(trWin("Project name", "projectname").c_str());
        askProjectName = false;
    }

    if (ImGui::BeginPopupModal(trWin("Project name", "projectname").c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(Lang::tr("Location: %s"), pendingProjectParent.c_str());
        ImGui::InputText(Lang::tr("Folder name"), projectNameBuf, sizeof(projectNameBuf));
        ImGui::Spacing();
        if (ImGui::Button(Lang::tr("Create"))) {
            std::string name = projectNameBuf;
            if (!name.empty()) {
                currentProjectDir = (std::filesystem::path(pendingProjectParent) / name).string();
                saveScene();
                projectFlowBusy = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel"))) {
            projectFlowBusy = false; 
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGuiFileDialog::Instance()->Display("LoadEnvDlg")) {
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

    if (ImGuiFileDialog::Instance()->Display("LoadMapDlg")) {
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

    if (ImGuiFileDialog::Instance()->Display("LoadAnimDlg")) {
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

    if (ImGuiFileDialog::Instance()->Display("LinkScriptDlg")) {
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

    if (ImGuiFileDialog::Instance()->Display("SoundSourceDlg")) {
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
    fs::path mainLua = fs::path(dir) / "code" / "main.lua";
    if (!fs::exists(mainLua)) {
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

// le corps physique d'un objet en Play : au lancement, et pour ce qui apparaît pendant le jeu
void Application::addPhysicsBody(const SceneObject& o) {
    if (o.bodyType == SceneObject::BodyType::None) return;
    if (o.parent >= 0) return;      // un enfant suit son parent : pas encore géré
    if (o.meshIndex < 0 || o.meshIndex >= static_cast<int>(availableMeshes.size())) return;

    if (o.bodyType == SceneObject::BodyType::Character) {
        float radius, height;
        glm::vec3 feet;
        characterCapsule(o, radius, height, feet);
        physics.addCharacter(o.id, o.position, o.orientation, radius, height, feet);
        return;
    }

    // boîte ou sphère ajustée au mesh
    const Mesh& mesh = *availableMeshes[o.meshIndex];
    const glm::vec3 center = (mesh.getBoundsMin() + mesh.getBoundsMax()) * 0.5f * o.scale;
    const glm::vec3 half = (mesh.getBoundsMax() - mesh.getBoundsMin()) * 0.5f * o.scale;
    const auto shape = (o.collider == SceneObject::Collider::Sphere) ? PhysicsWorld::Shape::Sphere : PhysicsWorld::Shape::Box;
    physics.addBody(o.id, shape, o.position, o.orientation, center, half,
                    o.bodyType == SceneObject::BodyType::Dynamic, o.mass);
}

void Application::startPlay() {
    settingsOpen = false;   // le bouton Play reste accessible depuis la page Paramètres
    stopPreviewSound();     // l'écoute de l'inspecteur laisse la place au jeu
    // Instantané de l'état d'édition, pour pouvoir tout restaurer au Stop.
    playObjectCount = sceneObjects.size();  // ce qui sera créé pendant le Play viendra après 
    playNextObjectId = nextObjectId;
    playSnapshot.clear();
    for (const auto& obj : sceneObjects) {
        playSnapshot.push_back({ obj->position, obj->orientation, obj->scale });
    }
    terrainSnapshot = { terrain->position, terrain->orientation, terrain->scale };

    playCameraPos   = camera->getPosition();
    playCameraYaw   = camera->getYaw();
    playCameraPitch = camera->getPitch();

    sculptEnabled = false;      // pas d'outils d'édition pendant le jeu
    terrainSelected = false;
    selectedObjectIndex = -1;

    isPlaying = true;
    showEditorInPlay = false;   // chaque Play commence en vue jeu
    timeScale = 1.0f;
    stopRequested = false;
    physics.beginPlay();

    // la caméra de l'éditeur est mise de côté ; la caméra de jeu part dans la même direction
    gameCameraBeforPlay = gameCamera;
    editorCamPos = camera->getPosition();
    editorCamYaw = camera->getYaw();
    editorCamPitch= camera->getPitch();
    gameCamYaw = editorCamYaw;
    gameCamPitch = gameCamera.pitch;
    gameCamDist = gameCamera.distance;
    lookDelta = glm::vec2(0.0f);
    // la caméra de jeu : la souris est capturée pour regarder autour (Tab la libère)
    if (gameCameraActive()) window->setCursorLocked(true);

    // le terrain affiché devient solide
    if (terrain && terrainVisible) {
        physics.addTerrain(terrain->heights(), terrain->getResX(), terrain->getResY(),
                        terrain->getSizeX(), terrain->getSizeY(),
                        terrain->position, terrain->orientation, terrain->scale);
    }

    // les objets dotés d'un corps physique (inspecteur)
    for (const auto& o : sceneObjects) addPhysicsBody(*o);

    for (auto& o : sceneObjects) o->stateMachine.reset();

    scripts->clearLog();
    scriptStatus.clear();
    if (currentProjectDir.empty()) {
        scriptStatus = Lang::tr("No project open.");
    } else {
        scripts->loadProject(currentProjectDir, scriptStatus);
        scripts->playStartSounds();     // avant start()( : un script peut ainsi arrêter uen source)
        std::string err;
        scripts->callStart(err);
        if (!err.empty()) scriptStatus += "\n" + err;
    }

}

void Application::startPreviewSound(const SceneObject& o) {
    stopPreviewSound();
    const std::string path = (std::filesystem::path(currentProjectDir) / o.sound.path).string();
    previewSoundId = audio->playSoundTracked(path, glm::vec3(o.getModelMatrix()[3]), o.sound.options);
    previewObjectId = o.id;
    if (previewSoundId == 0 && audio->isReady()) {
        sceneMessage = Lang::fmt("Cannot read the sound: %s", o.sound.path.c_str());
    }
}

void Application::stopPreviewSound() {
    if (previewSoundId != 0) audio->stopSound(previewSoundId);
    previewSoundId = 0;
}

void Application::updatePreviewSound(float dt) {
    if (previewSoundId == 0) return;
    const int i = indexOfObject(previewObjectId);
    if (i < 0 || !audio->isSoundPlaying(previewSoundId)) {      // objet supprimé, ou son fini
        stopPreviewSound();
        return;
    }
    audio->setSoundPosition(previewSoundId, glm::vec3(sceneObjects[i]->getModelMatrix()[3]), dt);
}

void Application::stopPlay() {
    isPlaying = false;
    physics.endPlay();
    clearUiImages(hudImages);   // au Stop on dégages les img du HUD
    audio->stopAll();
    for (auto g : {AudioSystem::Group::Master, AudioSystem::Group::Music, AudioSystem::Group::Effects }) {
        audio->setVolume(g, 1.0f);      // les réglages du jeu ne sont plus pris en compte au Stop
    }

    gameCamera = gameCameraBeforPlay;   // réglages d'avant le Play
    camera->setState(editorCamPos, editorCamYaw, editorCamPitch);   // la caméra de l'éditeur revient 
    window->setCursorLocked(false);     // la souris est rendue 
    for (auto& o : sceneObjects) o->hiddenInView = false;   // tout redevient visible

    // les objets créés pendant le Play disparaissent, les objets détruits reviennent 
    if (sceneObjects.size() > playObjectCount) sceneObjects.resize(playObjectCount);
    for (auto& o : sceneObjects) o->active = true;
    nextObjectId = playNextObjectId;
    selectedObjects.erase(std::remove_if(selectedObjects.begin(), selectedObjects.end(), 
        [&](int i) { return i >= static_cast<int>(sceneObjects.size()); }), selectedObjects.end());
    if (selectedObjectIndex >= static_cast<int>(sceneObjects.size())) selectedObjectIndex = -1;
    commandBuffer->setSceneObjects(sceneObjects);

    // Restauration : l'état d'édition doit être intact.
    for (size_t i = 0; i < sceneObjects.size() && i < playSnapshot.size(); ++i) {
        sceneObjects[i]->position    = playSnapshot[i].position;
        sceneObjects[i]->orientation = playSnapshot[i].orientation;
        sceneObjects[i]->scale       = playSnapshot[i].scale;
    }
    terrain->position    = terrainSnapshot.position;
    terrain->orientation = terrainSnapshot.orientation;
    terrain->scale       = terrainSnapshot.scale;

    camera->setState(playCameraPos, playCameraYaw, playCameraPitch);

    scripts->unload();

}

// navigation des menus du HUD, touches fixes comme dans la plupart des jeux :
// flèches haut / bas, croix et stick gauche pour choisir ; Entrée et A (croix sur Playstation) pour valider.
// un appui = un pas : on ne compte que l'image où la touche s'enfonce
void Application::readHudNav(int& move, bool& accept) {
    constexpr float STICK_THRESHOLD = 0.5f;     // le stick compte comme une flèche une fois poussé à plus de la moitié 
    GLFWwindow* w = window->getHandle();
    bool up = glfwGetKey(w, GLFW_KEY_UP) == GLFW_PRESS;
    bool down = glfwGetKey(w, GLFW_KEY_DOWN) == GLFW_PRESS;
    bool ok = glfwGetKey(w, GLFW_KEY_ENTER) == GLFW_PRESS || glfwGetKey(w, GLFW_KEY_KP_ENTER) == GLFW_PRESS;

    if (const GLFWgamepadstate* pad = input.gamepadState()) {
        up   = up   || pad->buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP]   == GLFW_PRESS || pad->axes[GLFW_GAMEPAD_AXIS_LEFT_Y] < -STICK_THRESHOLD;
        down = down || pad->buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] == GLFW_PRESS || pad->axes[GLFW_GAMEPAD_AXIS_LEFT_Y] > STICK_THRESHOLD;
        ok   = ok   || pad->buttons[GLFW_GAMEPAD_BUTTON_A]         == GLFW_PRESS;
    }   

    move = (up && !navUpWas) ? -1 : ((down && !navDownWas) ? 1 : 0);
    accept = ok && !navAcceptWas;
    navUpWas = up;
    navDownWas = down;
    navAcceptWas = ok;
}

void Application::updateGameplay(float deltaTime) {
    if (scripts && scripts->hasScript()) {
        // la souris pour les boutons du HUD : seulement libre, et pas sur un panneau de l'éditeur
        const ImGuiIO& io = ImGui::GetIO();
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        if (!window->isCursorLocked() && !io.WantCaptureMouse && vp->WorkSize.x > 0.0f && vp->WorkSize.y > 0.0f) {
            scripts->setHudMouse((io.MousePos.x - vp->WorkPos.x) * ScriptEngine::HUD_WIDTH / vp->WorkSize.x, 
                                 (io.MousePos.y - vp->WorkPos.y) * ScriptEngine::HUD_HEIGHT / vp->WorkSize.y,
                                  io.MouseDown[0], ImGui::IsMouseClicked(ImGuiMouseButton_Left));
        } else {
            scripts->setHudMouse(-1.0f, -1.0f, false, false);
        }
        int navMove = 0;
        bool navAccept = false;
        readHudNav(navMove, navAccept);
        scripts->setHudNav(navMove, navAccept);
        std::string err;
        scripts->callUpdate(deltaTime, err);
        if (!err.empty()) scriptStatus = err;
    }
}

void Application::drawStartupPanel() {
    if (!currentProjectDir.empty() || projectFlowBusy) return;

    ImGui::OpenPopup(trWin("Start", "startup").c_str());

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal(trWin("Start", "startup").c_str(), nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {

        ImGui::Text("%s", Lang::tr("No project open."));
        ImGui::TextDisabled("%s", Lang::tr("Scripts and saving require a project."));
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

        ImGui::EndPopup();
    }
}

void Application::deleteClip(int meshIdx, int clipIdx) {
    if (meshIdx < 0 || meshIdx >= static_cast<int>(availableMeshes.size())) return;
    auto& clips = availableMeshes[meshIdx]->getClipsMutable();
    if (clipIdx < 0 || clipIdx >= static_cast<int>(clips.size())) return;

    // le clip peut venir du modèle lui-même ou d'un fichier qui en contient d'autres :
    // on le note pour le retirer aussi aux prochains chargements 
    removedClips.push_back({ meshNames[meshIdx], clips[clipIdx].name });
    sceneMessage = Lang::fmt("Clip removed: %s", clips[clipIdx].name.c_str());
    clips.erase(clips.begin() + clipIdx);

    // les objets de ce mesh désignent leurs clips par index : ceux d'après se décalent 
    auto fix = [clipIdx](int& c) {
        if (c == clipIdx) c = -1;   // il jouait ce clip : retour à la pose de référence
        else if (c > clipIdx) --c;
    };
    for (auto& o : sceneObjects) {
        if (o->meshIndex != meshIdx) continue;
        fix(o->animClip);
        fix(o->animPrevClip);
    }

    // l'historique d'annulation garde les anciens index de clips : il ne serait plus juste
    undoStack.clear();
    redoStack.clear();
}

void Application::setModelYUp(int meshIdx, bool on) {
    if (meshIdx < 0 || meshIdx >= static_cast<int>(availableMeshes.size())) return;
    const std::shared_ptr<Mesh> old = availableMeshes[meshIdx];
    if (old->isYUpToZUp() == on) return;

    std::shared_ptr<Mesh> fresh;
    try {
        fresh = std::make_shared<Mesh>(vulkanContext, old->getModelPath(), old->getTexturePath(), 
                                        descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
                                        uniformBuffer->getHandle(), on);
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Reload failed: %s", e.what());
        return;
    }
    fresh->setBuiltinName(old->getBuiltinName());
    fresh->getClipsMutable() = old->getClips();     // animations chargées à part, notifications, "sur place"

    // le GPU dessine peut-être encore avec l'ancien modèle : on attend qu'il ait fini
    vkDeviceWaitIdle(vulkanDevice->getHandle());
    availableMeshes[meshIdx] = fresh;
    for (auto& o : sceneObjects) {
        if (o->meshIndex == meshIdx) o->setMesh(fresh);
    }
    commandBuffer->setSceneObjects(sceneObjects);
}

std::string Application::projectPath(const std::string& rel) const {
    if (rel.empty()) return rel;    // pas de fichier : surtout pas le dossier du projet lui même 
    namespace fs = std::filesystem;
    const fs::path candidate = fs::path(currentProjectDir) / rel;
    std::error_code ec;
    if (fs::exists(candidate, ec)) return candidate.string();
    return rel;     // repli : chemin relatif au moteur (primitives intégrées), ou absolu
}

std::shared_ptr<SceneObject> Application::createObject(const SceneObjectData& d, bool keepId) {
    const std::string modelPath = projectPath(d.modelPath);
    const std::string texturePath = projectPath(d.texturePath);
    int meshIndex = -1;
    // Objet vide : aucun modèle à chercher ni à charger. meshIndex reste à -1
    const bool empty = (d.modelPath == SceneObject::EMPTY_MODEL_PATH);

    // une primitive : par son nom
    if (d.modelPath.rfind("builtin:", 0) == 0) {
        const std::string bn = d.modelPath.substr(8);
        for (size_t i = 0; i < availableMeshes.size(); ++i) {
            if (availableMeshes[i]->getBuiltinName() == bn) {
                meshIndex = static_cast<int>(i);
                break;
            }
        }
        if (meshIndex < 0) {
            sceneMessage += " | " + Lang::fmt("Unknown primitive: %s", bn.c_str());
            return nullptr;
        }
    }

    // un modèle importé : même fichier, même texture, même redressement 
    if (!empty && meshIndex < 0) {
        for (size_t i = 0; i < availableMeshes.size(); ++i) {
            if (availableMeshes[i]->getModelPath() == modelPath && 
                availableMeshes[i]->getTexturePath() == texturePath && 
                (!availableMeshes[i]->getBuiltinName().empty() || availableMeshes[i]->isYUpToZUp() == d.yUpToZUp)) {
                    meshIndex = static_cast<int>(i);
                    break;
            }
        }
    }

    // pas encore chargé : on le charge 
    if (!empty && meshIndex < 0) {
        try {
            auto newMesh = std::make_shared<Mesh>(vulkanContext, modelPath, texturePath,
                                                  descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
                                                  uniformBuffer->getHandle(), d.yUpToZUp);
            availableMeshes.push_back(newMesh);
            meshNames.push_back(std::filesystem::path(modelPath).stem().string());
            meshIndex = static_cast<int>(availableMeshes.size()) -1;
        } catch (const std::exception& e) {
            sceneMessage += " | " + Lang::fmt("Mesh skipped: %s (%s)", d.modelPath.c_str(), e.what());
            return nullptr;
        }
    }

    auto o = std::make_shared<SceneObject>(meshAt(meshIndex));
    o->position =               d.position;
    o->setEulerDegrees(d.rotation);
    o->scale =                  d.scale;
    o->meshIndex =              meshIndex;
    o->id =                     keepId ? claimObjectId(d.id) : newObjectId();
    o->bodyType =               d.bodyType;
    o->mass =                   d.mass;
    o->collider =               d.collider;
    o->name =                   d.name.empty() ? ("Object " + std::to_string(sceneObjects.size())) : d.name;
    o->metallic =               d.metallic;
    o->roughness =              d.roughness;
    o->boxUvScale =             d.boxUvScale;
    o->scriptPath =             d.scriptPath;
    o->materialIndex =          d.materialIndex;
    o->prefab =                 d.prefab;
    o->sound =                  d.sound;
    o->iconPath =               d.iconPath;

    // animation et machine à états : utilisables tout de suite si les clips sont déjà chargés 
    // (au chargement d'une scène, ils sont recalés ensuite, une fois les fichiers d'animations lus)
    o->animSpeed = d.animSpeed;
    o->animLoop = d.animLoop;
    o->animPlaying = d.animPlaying;
    // un objet vide n'a pas de mesh donc pas d'anims
    if (!o->isEmpty()) {
        const auto& clips = o->getMesh()->getClips();
        for (size_t c = 0; c < clips.size(); ++c) {
            if (clips[c].name == d.animClipName) { o->animClip = static_cast<int>(c); break; }
        }
    }
    o->stateMachine.asset = findAnimMachine(d.stateMachine);
    return o;
}

/*
-----------------------------------------------------------------------------
Prefabs : assets/prefabs/<nom>.prefab, un objet décrit comme dans scene.json
-----------------------------------------------------------------------------
*/
namespace {
    // un nom de prefab utilisable comme nom de fichier
    std::string prefabFileName(std::string name) {
        for (char& c : name) {
            if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
        }
        return name.empty() ? std::string("Prefab") : name;
    }
}

void Application::refreshPrefabs() {
    namespace fs = std::filesystem;
    prefabNames.clear();
    std::error_code ec;
    const fs::path dir = fs::path(currentProjectDir) / "assets" / "prefabs";
    if (currentProjectDir.empty() || !fs::is_directory(dir, ec)) return;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".prefab") prefabNames.push_back(entry.path().stem().string());
    }
    std::sort(prefabNames.begin(), prefabNames.end());
}

bool Application::createPrefab(int objectIndex, const std::string& wanted) {
    namespace fs = std::filesystem;
    if (objectIndex < 0 || objectIndex >= static_cast<int>(sceneObjects.size())) return false;
    if (currentProjectDir.empty()) {
        sceneMessage = Lang::tr("Save the project before creating a prefab.");
        return false;
    }

    // le projet est enregistré d'abord : les fichiers du modèle sont copiés dans assets/,
    // là où le prefab ira les chercher
    saveScene();

    const std::string name = prefabFileName(wanted);
    const fs::path dir = fs::path(currentProjectDir) / "assets" / "prefabs";
    std::error_code ec;
    fs::create_directories(dir, ec);
    try {
        SceneObject& obj = *sceneObjects[objectIndex];
        obj.prefab = name;  // l'objet d'origine en devient une instance
        SceneSerializer::savePrefab((dir / (name + ".prefab")).string(), obj, availableMeshes);
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Prefab not saved: %s", e.what());
        return false;
    }
    refreshPrefabs();
    sceneMessage = Lang::fmt("Prefab created: %s", name.c_str());
    return true;
}

// supprime le fichier du prefab. Les objets déjà placés restent (ce sont des copies) : ils oublient juste leur origine
bool Application::deletePrefab(const std::string& name) {
    namespace fs = std::filesystem;
    const fs::path file = fs::path(currentProjectDir) / "assets" / "prefabs" / (name + ".prefab");
    std::error_code ec;
    if (currentProjectDir.empty() || !fs::remove(file, ec)) {
        sceneMessage = Lang::fmt("Prefab not deleted: %s", name.c_str());
        return false;
    }
    for (auto& o : sceneObjects) {
        if (o->prefab == name) o->prefab.clear();
    }
    refreshPrefabs();
    sceneMessage = Lang::fmt("Prefab deleted: %s", name.c_str());
    return true;
}

int Application::instantiatePrefab(const std::string& name, const glm::vec3& position) {
    namespace fs = std::filesystem;
    const fs::path file = fs::path(currentProjectDir) / "assets" / "prefabs" / (name + ".prefab");

    SceneObjectData data;
    try {
        data = SceneSerializer::loadPrefab(file.string());
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Prefab unreadable: %s", e.what());
        return -1;
    }
    data.position = position;   // là où on le place
    data.parent = -1;       // un prefab arrive seul (pas encore d'enfants)
    data.prefab = name;

    auto o = createObject(data, false);     // un id neuf : c'est un nouvel objet
    if (!o) return -1;
    sceneObjects.push_back(o);
    commandBuffer->setSceneObjects(sceneObjects);
    return static_cast<int>(sceneObjects.size()) - 1;
}

// un prefab qui apparaît pendant le Play : l'objet, son corps physique, sa machine à états
int Application::spawnPrefab(const std::string& name, const glm::vec3& position) {
    if (!isPlaying) return -1;
    const int index = instantiatePrefab(name, position);
    if (index < 0) return -1;

    SceneObject& o = *sceneObjects[index];
    addPhysicsBody(o);
    o.stateMachine.reset();
    std::string err;
    scripts->addObjectScript(index, err);
    if (!err.empty()) scriptStatus += "\n" + err;
    return index;
}