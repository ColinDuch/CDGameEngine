#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/LoadTimer.hpp>
#include <engine/core/ProjectFiles.hpp>

#include <engine/renderer/BoneBuffer.hpp>
#include <engine/renderer/MeshCache.hpp>
#include <engine/renderer/Model.hpp>

#include <engine/scene/AnimStateMachineSerializer.hpp>
#include <engine/scene/SceneSerializer.hpp>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <utility>
#include <map>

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
    std::vector<std::pair<int, std::string>> crossedNotifies;   // un numéro de l'objet, nom du notify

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
                    if (crossed) crossedNotifies.push_back({ static_cast<int>(i), note.name });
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
    // une fois la boucle finie : un script peut faire apparaître un objet, et donc agrandir la liste
    for (const auto& [index, name] : crossedNotifies) scripts->callNotify(index, name);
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
    // les animations de l'ancien projet ne doivent pas passer dans le suivant 
    loadAnimations.clear();
    removedClips.clear();
    missingAnimations.clear();
    missingInPlace.clear();
    missingNotifies.clear();

    commandBuffer->setSceneObjects(sceneObjects);
}

bool Application::saveScene() {
    if (currentProjectDir.empty()) {
        sceneMessage = Lang::tr("Pick a folder first with 'Save as...'");
        return false;
    }
    sceneMessage.clear();       // chaque erreur s'ajoute à la suite, sans arrêter le reste  
    try {
        namespace fs = std::filesystem;
        createProjectHierarchy(currentProjectDir);

        // copie un fichier dans assets/sub si il n'es pas déjà présent, et rend le chemin de la copie 
        const auto copyAsset = [&](const std::string& src, const char* sub, bool isModel = false,
                                   const std::vector<std::string>& images = {}) {
            std::error_code ec; 
            if (src.empty() || !fs::exists(src, ec)) return src;
            const fs::path folder = fs::path(currentProjectDir) / "assets" / sub;
            try { 
                return isModel ? copyModel(src, folder, images) : copyImage(src, folder);
            } catch (const std::exception& e) {
                sceneMessage += " | " + Lang::fmt("Copy failed: %s (%s)", src.c_str(), e.what());
                return src;     // raté ? on garde l'ancien chemin d'accès 
            }
        };
        // imaginons que le chemin à écrire soit par hasard hors du projet,
        // et bien on le garde tel quel dans scene.json, et si t'es pas content tu fais avec 
        const auto inProject = [&](const std::string& path) {
            const std::string rel = path.empty() ? path : projectRelativePath(path);
            return rel.empty() ? path : rel;
        };
        const auto isUsed = [&](size_t mesh) {
            return std::any_of(sceneObjects.begin(), sceneObjects.end(),
                               [&](const auto& o) { return o->meshIndex == static_cast<int>(mesh); });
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
        td.visible    = terrainVisible;
        td.blendWidth = terrainRoughness;   // le curseur « Largeur du mélange »

        EnvironmentData ed;
        ed.exposure        = exposure;
        ed.envIntensity    = shininess;
        ed.showSky         = showSky;
        ed.lightDirection  = lightDirection;
        ed.lightColor      = lightColor;
        ed.lightIntensity  = lightIntensity;
        ed.ambientStrength = ambientStrength;
        ed.shadowStrength  = shadowStrength;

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
                mp->setMapPath(i, copyAsset(mp->getMapPath(i), "materiaux"));
                md.mapPaths[i] = inProject(mp->getMapPath(i));
            }
            mats.push_back(md);
        }

        environment->setPath(copyAsset(environment->getPath(), "materiaux"));
        ed.envPath = inProject(environment->getPath());

        auto bakeTexture = [&](const std::string& src) -> std::string {
            if (src.empty()) return std::string();
            std::error_code ec;
            if (!fs::exists(src, ec)) return std::string();
            // écrit par rapport au .emesh, qui est dans assets/models : /texture/exemple.jpg
            const fs::path copy = copyAsset(src, "textures");
            return copy.lexically_relative(fs::path(currentProjectDir) / "assets" / "models").generic_string();
        };

        for (size_t i = 0; i < availableMeshes.size(); ++i) {
            if (!availableMeshes[i]->getBuiltinName().empty()) continue ;
            const std::string src = availableMeshes[i]->getModelPath();
            if (MeshCache::isCacheFile(src)) continue;   // déjà cuit
            if (availableMeshes[i]->isSkinned()) continue; // idem : pas de cuisson

            if (!isUsed(i)) continue;

            std::string base = !src.empty()
                             ? fs::path(src).stem().string()
                             : ((i < meshNames.size() && !meshNames[i].empty())
                                ? fs::path(meshNames[i]).stem().string() : std::string("mesh"));
            for (char& c : base) {
                if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
            }
            if (base.empty()) base = "mesh";

            // un num libre : cet .emesh êut servir à un autre obj, ou à un prefab par exemple 
            size_t number = i;
            fs::path dst;
            do {
                dst = fs::path(currentProjectDir) / "assets" / "models"
                    / (base + "_" + std::to_string(number++) + ".emesh");
            } while (fs::exists(dst));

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
        std::map<std::string, std::string> newNames;    // ancien nom du perso -> nouveau
        for (size_t i = 0; i < availableMeshes.size() && i < meshNames.size(); ++i) {
            Mesh& mesh = *availableMeshes[i];
            if (!mesh.getBuiltinName().empty()) continue;
            if (!mesh.isSkinned() && !isUsed(i)) continue;      // plus aucun obj ne s'en sert
            mesh.setModelPath(copyAsset(mesh.getModelPath(), "models", true, mesh.getImagePaths()));
            mesh.setTexturePath(copyAsset(mesh.getTexturePath(), "textures"));
            if (!mesh.isSkinned()) continue;

            // le nom qu'il aura à la réouverture : ses anims et ses notifies le retrouve avec ce nom
            const std::string name = modelName(mesh.getModelPath());
            newNames[meshNames[i]] = name;
            meshNames[i] = name;
        }
        for (auto& a : loadAnimations) if (newNames.count(a.meshName)) a.meshName = newNames[a.meshName];
        for (auto& rc : removedClips)  if (newNames.count(rc.meshName)) rc.meshName = newNames[rc.meshName];

        // Copie des 4 matériaux du terrain
        for (int i = 0; i < 4; ++i) {
            td.layerMaterial[i] = terrain->layerMaterial[i];
        }

        fs::path hmPath = fs::path(currentProjectDir) / "terrain.bin";
        terrain->saveHeightmap(hmPath.string());

        fs::path scenePath = fs::path(currentProjectDir) / "scene.json";
        for (auto& a : loadAnimations) {
            a.file = copyAsset(a.file, "anims", true);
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
            sceneMessage += " | " + Lang::fmt("Save error: %s", e.what());
        }

        // ce qui manque au chargement est réécrit avec le reste 
        std::vector<AnimationRefData> animationsData = loadAnimations;
        animationsData.insert(animationsData.end(), missingAnimations.begin(), missingAnimations.end());
        inPlaceClips.insert(inPlaceClips.end(), missingInPlace.begin(), missingInPlace.end());
        notifiesData.insert(notifiesData.end(), missingNotifies.begin(), missingNotifies.end());
        
        SceneSerializer::save(scenePath.string(), sceneObjects, availableMeshes, *camera, td, ed, mats, animationsData, notifiesData, removedClips, inPlaceClips, gameCamera, gameAudio);
        std::cout << "[save] " << sceneObjects.size() << " objets -> "
                  << scenePath.string() << std::endl;
        sceneMessage = Lang::fmt("Project saved: %s", currentProjectDir.c_str()) + sceneMessage;
        return true;
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Save error: %s", e.what());
        return false;
    }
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
        sceneMessage.clear();       // on repart de zéro : chqaue erreur s'ajoute à la suite 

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
                    materials[idx]->keepMissingMap(i, md.mapPaths[i]);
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
            sceneObjects.push_back(newObject);
            indexMap[oi] = static_cast<int>(sceneObjects.size()) - 1;
        }

        timer.mark("modeles");

        // animations du projet : d'abord les clips, ensuite l'état de lecture
        removedClips = scene.removedClips;
        restoreClips(scene.animations, scene.inPlaceClips, scene.notifies);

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
                // clip introuvable : on garde son nom pour la save 
                if (varObj->animClip < 0) varObj->missing.animClip = varData.animClipName;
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
            // pas de relief : le terrain reste plat, le reste se charge
            try { 
                terrain->loadHeightmap(hmPath.string());
            } catch (const std::exception&) {
                sceneMessage += " | " + Lang::fmt("Terrain heights not found: %s", td.heightmapFile.c_str()); 
            }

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
            terrainResX         = td.resX;   terrainResY = td.resY;
            terrainSizeX        = td.sizeX; terrainSizeY = td.sizeY;
            terrainUvTiling     = td.uvTiling;
            terrainVisible      = td.visible;
            terrainRoughness    = td.blendWidth;
            commandBuffer->setTerrainMaterial(terrainMetallic, terrainRoughness);

            for (int i = 0; i < 4; ++i) {
                terrain->layerMaterial[i] = td.layerMaterial[i];
            }
        }   // <-- fin du if (scene.terrain.hasTerrain)

        timer.mark("terrain");

        // --- Environnement / éclairage ---
        {
            const EnvironmentData& ed = scene.environment;
            exposure            = ed.exposure;
            shininess           = ed.envIntensity;
            showSky             = ed.showSky;
            lightDirection      = ed.lightDirection;
            lightColor          = ed.lightColor;
            lightIntensity      = ed.lightIntensity;
            ambientStrength     = ed.ambientStrength;
            shadowStrength      = ed.shadowStrength;

            commandBuffer->setSky(skyRenderer.get(), showSky);

            if (ed.envPath.empty()) {
                environment->setDefault();  // sinon le ciel du projet d'avant resterait
            } else {
                try {
                    environment->setTexture(resolve(ed.envPath));
                } catch (const std::exception&) {
                    environment->keepMissing(ed.envPath);
                    sceneMessage += " | " + std::string(Lang::tr("Environment not found"));
                }
            }
        }

        gameCamera = scene.gameCamera;   // après les objets : sa cible est un id d'objet
        gameAudio = scene.gameAudio;
        refreshPrefabs();

        timer.mark("environnement");
        timer.report();

        // les erreurs du chargement restent affichées derrière 
        sceneMessage = Lang::fmt("Scene loaded: %d object(s)", static_cast<int>(sceneObjects.size())) + sceneMessage;
        rememberProject(currentProjectDir);     // bien ouvert : il passe en tête des projets récents
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Load error: %s", e.what());
        // Scène à moitié chargée : plus de projet ouvert, sinon Ctrl+S l'écraserait 
        clearScene();
        currentProjectDir.clear();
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

void Application::restoreClips(const std::vector<AnimationRefData>& animations, const std::vector<RemovedClipData>& inPlace,
                               const std::vector<NotifyData>& notifies) {
    for (const auto& ref : animations) {
        std::string full = projectPath(ref.file);
        bool loaded = false;
        for (size_t m = 0; m < availableMeshes.size(); ++m) {
            if (m >= meshNames.size() || meshNames[m] != ref.meshName) continue;
            if (!availableMeshes[m]->isSkinned()) continue;
            try {
                auto varNewClips = Model::loadAnimations(full, availableMeshes[m]->getSkeleton());
                availableMeshes[m]->addClips(varNewClips);
                loadAnimations.push_back({ ref.meshName, full });
                loaded = true;
            } catch (const std::exception& e) {
                sceneMessage += " | " + Lang::fmt("Animation skipped: %s", e.what());
            }
            break;
        }
        if (!loaded) missingAnimations.push_back(ref);
    }

    // clips supprimés dans l'éditeur : retirés une fois tout chargé 
    for (const auto& rc : removedClips) {
        for (size_t m = 0; m < availableMeshes.size() && m < meshNames.size(); ++m) {
            if (meshNames[m] != rc.meshName) continue;
            auto& cl = availableMeshes[m]->getClipsMutable();
            cl.erase(std::remove_if(cl.begin(), cl.end(),
            [&](const AnimationClip& c) { return c.name == rc.clipName; }), cl.end());
        }
    }

    for (const auto& ip : inPlace) {
        bool found = false;
        for (size_t m = 0; m < availableMeshes.size() && m < meshNames.size(); ++m) {
            if (meshNames[m] != ip.meshName) continue;
            for (auto& cl : availableMeshes[m]->getClipsMutable()) {
                if (cl.name == ip.clipName) { cl.inPlace = true; found = true; }
            }
        }
        if (!found) missingInPlace.push_back(ip);
    }

    for (const auto& nd : notifies) {
        bool found = false;
        for (size_t m = 0; m < availableMeshes.size(); ++m) {
            if (m >= meshNames.size() || meshNames[m] != nd.meshName) continue;
            for (auto& cl : availableMeshes[m]->getClipsMutable()) {
                if (cl.name == nd.clipName) { cl.notifies.push_back({ nd.time, nd.name }); found = true; }
            }
            break;
        }
        if (!found) missingNotifies.push_back(nd);
    }
}

void Application::relinkModel(const std::string& oldPath, const std::string& file) {
    // un des objs qui attendent ce modèle : il sait avec quelle texture et redressement le charger
    const auto waiting = std::find_if(sceneObjects.begin(), sceneObjects.end(),
                                      [&](const auto& o) { return o->missing.modelPath == oldPath; }); 
    if (oldPath.empty() || waiting == sceneObjects.end()) return;
    const MissingModel wanted = (*waiting)->missing;

    const auto load = [&](const std::string& path) {
        return std::make_shared<Mesh>(vulkanContext, path, projectPath(wanted.texturePath),
                                      descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
                                      uniformBuffer->getHandle(), wanted.yUpToZUp);
    };

    std::shared_ptr<Mesh> mesh;
    std::filesystem::path source = file;    // le fichier chargé pour de bon
    try {
        mesh = load(file);      // on essaie d'abord : si jamais il est illisible, on ne touche à rien

        // les animations d'un personnage portent le nom de son fichier : si le fichier a changé de nom,
        // on en fait une copie avec l'ancien nom, sinon plus rien ne les retrouve
        const std::filesystem::path old = oldPath;
        if (mesh->isSkinned() && source.stem() != old.stem()) {
            const std::filesystem::path folder = std::filesystem::path(currentProjectDir) / "assets" / "models";
            source = copyModel(file, folder, mesh->getImagePaths(), old.stem().string());
            mesh = load(source.string());
        }
    } catch (const std::exception& e) {
        sceneMessage = Lang::fmt("Import error: %s", e.what());
        return;     // rien n'a changé : les objs attendent toujours
    }

    availableMeshes.push_back(mesh);
    // un personnage garde son nom, c'est lui qui retrouvre ses anims 
    meshNames.push_back(mesh->isSkinned() ? modelName(oldPath) : source.stem().string());
    const int meshIndex = static_cast<int>(availableMeshes.size()) -1;

    // exchange : prend la liste et laisse une liste vide à la place 
    auto animations = std::exchange(missingAnimations, {});
    auto inPlace    = std::exchange(missingInPlace, {});
    auto notifies   = std::exchange(missingNotifies, {});
    restoreClips(animations, inPlace, notifies);

    int count = 0;
    const auto& clips = mesh->getClips();
    for (auto& o : sceneObjects) {
        if (o->missing.modelPath != oldPath) continue;
        const std::string clipName = o->missing.animClip;
        o->missing = {};        // plus rien ne manque 
        o->setMesh(mesh);
        o->meshIndex = meshIndex;
        for (size_t c = 0; c < clips.size(); ++c) {
            if (clips[c].name == clipName) { o->animClip = static_cast<int>(c); break; }
        }
        // le nouveauu fichier n'a pas de clip : on garde son nom pour la save
        if (o->animClip < 0) o->missing.animClip = clipName;
        ++count;
    }
    commandBuffer->setSceneObjects(sceneObjects);

    // l'historique du Ctrl+Z garde l'ancien état des objs, sans leur modèles : il ne serait plus juste
    undoStack.clear();
    redoStack.clear();
    sceneMessage = Lang::fmt("Model found for %d object(s)", count);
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
    bool missing = false;   // modèle introuvable : on garde l'objet quand même 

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
            missing = true;
        }
    }

    // un modèle importé : même fichier, même texture, même redressement 
    if (!empty && !missing && meshIndex < 0) {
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
    if (!empty && !missing && meshIndex < 0) {
        try {
            auto newMesh = std::make_shared<Mesh>(vulkanContext, modelPath, texturePath,
                                                  descriptorPool->getHandle(), descriptorSetLayout->getHandle(),
                                                  uniformBuffer->getHandle(), d.yUpToZUp);
            availableMeshes.push_back(newMesh);
            meshNames.push_back(modelName(modelPath));
            meshIndex = static_cast<int>(availableMeshes.size()) -1;
        } catch (const std::exception& e) {
            sceneMessage += " | " + Lang::fmt("Model not loaded: %s (%s)", d.modelPath.c_str(), e.what());
            missing = true;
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
    o->light =                  d.light;
    o->iconPath =               d.iconPath;
    if (missing) o->missing = { d.modelPath, d.texturePath, d.yUpToZUp, d.animClipName };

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
