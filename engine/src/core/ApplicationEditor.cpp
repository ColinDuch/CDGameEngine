#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/MathUtils.hpp>

#include <engine/scene/AnimStateMachineSerializer.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

void Application::updateWorldMatrices() {
    const int n = static_cast<int>(sceneObjects.size());
    std::vector<char> state(n, 0);   // 0 = à faire, 1 = en cours, 2 = fait

    std::function<void(int)> solve = [&](int i) {
        if (state[i] == 2) return;

        int parentIdx = sceneObjects[i]->parent;
        if (parentIdx < 0 || parentIdx >= n || parentIdx == i || state[i] == 1) {
            // Racine, index invalide, ou cycle détecté : on détache.
            if (parentIdx != -1 && (parentIdx < 0 || parentIdx >= n || parentIdx == i || state[i] == 1))
                sceneObjects[i]->parent = -1;
            sceneObjects[i]->worldMatrix = sceneObjects[i]->getLocalMatrix();
            state[i] = 2;
            return;
        }

        state[i] = 1;
        solve(parentIdx);
        sceneObjects[i]->worldMatrix = sceneObjects[parentIdx]->worldMatrix * sceneObjects[i]->getLocalMatrix();
        state[i] = 2;
    };

    for (int i = 0; i < n; ++i) solve(i);
}

void Application::setParent(int child, int newParent) {
    const int n = static_cast<int>(sceneObjects.size());
    if (child < 0 || child >= n) return;
    if (newParent == child) return;
    if (newParent >= n) return;

    // Interdit de parenter un objet à l'un de ses propres descendants.
    int guard = 0;
    for (int p = newParent; p >= 0 && guard < n + 1; p = sceneObjects[p]->parent, ++guard) {
        if (p == child) return;
    }

    pushUndo();

    // On mémorise la position MONDE, puis on recalcule la locale pour la conserver.
    glm::mat4 world = sceneObjects[child]->worldMatrix;
    sceneObjects[child]->parent = newParent;

    glm::mat4 local = world;
    if (newParent >= 0) {
        local = glm::inverse(sceneObjects[newParent]->worldMatrix) * world;
    }

    glm::vec3 c0(local[0]), c1(local[1]), c2(local[2]);
    glm::vec3 varScale(glm::length(c0), glm::length(c1), glm::length(c2));

    sceneObjects[child]->position = glm::vec3(local[3]);
    sceneObjects[child]->orientation = glm::normalize(glm::quat_cast(glm::mat3(c0 / varScale.x, c1 / varScale.y, c2 / varScale.z)));
    sceneObjects[child]->scale = varScale;

    updateWorldMatrices();
}

bool Application::isSelected(int i) const {
    return std::find(selectedObjects.begin(), selectedObjects.end(), i) != selectedObjects.end();
}

void Application::selectObject(int i, bool additive, bool range) {
    const int n = static_cast<int>(sceneObjects.size());
    if (i < 0 || i >= n) return;

    if (range && selectedObjectIndex >= 0 && selectedObjectIndex < n) {
        // Plage sur les index bruts (pas l'ordre visuel de l'arbre).
        int varFirst = std::min(selectedObjectIndex, i);
        int varLast = std::max(selectedObjectIndex, i);
        selectedObjects.clear();
        for (int k = varFirst; k <= varLast; ++k) selectedObjects.push_back(k);
    } else if (additive) {
        auto it = std::find(selectedObjects.begin(), selectedObjects.end(), i);
        if (it != selectedObjects.end()) selectedObjects.erase(it);
        else                             selectedObjects.push_back(i);
    } else {
        selectedObjects.assign(1, i);
    }

    selectedObjectIndex = isSelected(i) ? i
                        : (selectedObjects.empty() ? -1 : selectedObjects.back());
    terrainSelected = false;
    sunSelected = false;        // sinon le gizmo reste sur le soleil
}

void Application::clearSelection() {
    selectedObjectIndex = -1;
    selectedObjects.clear();        // sinon suppr éfface encore les objs
    terrainSelected = false;
    sunSelected = false;
}

uint32_t Application::claimObjectId(uint32_t wanted) {
    // 0 ou déjà pris (fichier modifié à la main) : on en donne un neuf
    if (wanted == 0 || indexOfObject(wanted) >= 0) return newObjectId();
    if (wanted >= nextObjectId) nextObjectId = wanted + 1;  // les suivants ne le reprendront pas
    return wanted;
}

int Application::indexOfObject(uint32_t id) const {
    if (id == 0) return -1;
    for (size_t i = 0; i < sceneObjects.size(); ++i) {
        if (sceneObjects[i]->id == id) return static_cast<int>(i);
    }
    return -1;
}

std::shared_ptr<Mesh> Application::meshAt(int index) const {
    // -1 veut dire « objet vide ». Un numéro hors de la liste aussi :
    // mieux vaut un objet vide qu'un objet perdu
    if (index < 0 || index >= static_cast<int>(availableMeshes.size())) return nullptr;
    return availableMeshes[index];
}

void Application::placeNewObject(std::shared_ptr<SceneObject> o) {
    pushUndo();     // ctrl z revient à la scene sasn lui
    o->id = newObjectId();
    o->position = orbitTarget;      // au centre de ce que regarde la cam 
    sceneObjects.push_back(o);
    commandBuffer->setSceneObjects(sceneObjects);
    selectObject(static_cast<int>(sceneObjects.size()) -1, false, false);
}

void Application::addEmptyObject() {
    auto o = std::make_shared<SceneObject>(nullptr);
    o->meshIndex = -1;      // obligatoire car si c'est 0 ça serait remplacé par un cube au rechargement 
    o->name = std::string(Lang::tr("Empty")) + " " + std::to_string(sceneObjects.size());
    placeNewObject(o); 
}

void Application::addSoundSource(const std::string& soundPath) {
    auto o = std::make_shared<SceneObject>(nullptr);
    o->meshIndex = -1;  // obj vide 
    o->sound.path = soundPath;
    // nom du fichier, sans dossier ni extension
    o->name = std::filesystem::path(soundPath).stem().string();
    placeNewObject(o);
}

void Application::addLamp(LightSource::Type type) {
    auto o = std::make_shared<SceneObject>(nullptr);
    o->meshIndex = -1;  // obj vide 
    o->light.type = type;
    o->name = std::string(Lang::tr(type == LightSource::Type::Spot ? "Spotlight" : "Lamp")) + " " + std::to_string(sceneObjects.size());
    placeNewObject(o);
}

void Application::addObject(int meshIndex) {
    const std::shared_ptr<Mesh> mesh = meshAt(meshIndex);
    if (!mesh) return;      // numéro invalide : rien à poser 

    auto o = std::make_shared<SceneObject>(mesh);
    o->meshIndex = meshIndex;
    o->name = std::string(Lang::tr(meshNames[meshIndex].c_str())) + " " + std::to_string(sceneObjects.size());
    o->metallic = mesh->getMetallic();
    o->roughness = mesh->getRoughness();
    // Une primitive rçoit le damier projeté. Un modèle garde sa texture lors de l'import
    const bool primitive = !mesh->getBuiltinName().empty();
    o->boxUvScale = primitive ? 1.0f : 0.0f;
    placeNewObject(o);
}

void Application::duplicateSelection() {
    if (selectedObjects.empty()) return;
    const int n = static_cast<int>(sceneObjects.size());

    // On duplique aussi tous les DESCENDANTS des objets sélectionnés.
    std::vector<char> toCopy(n, 0);
    for (int idx : selectedObjects) {
        if (idx >= 0 && idx < n) toCopy[idx] = 1;
    }
    bool changed = true;
    while (changed) {                       // profondeur inconnue : on itère
        changed = false;
        for (int i = 0; i < n; ++i) {
            int parentIdx = sceneObjects[i]->parent;
            if (!toCopy[i] && parentIdx >= 0 && parentIdx < n && toCopy[parentIdx]) { toCopy[i] = 1; changed = true; }
        }
    }

    pushUndo();

    std::vector<int> mapOldNew(n, -1);
    std::vector<int> created;

    for (int i = 0; i < n; ++i) {
        if (!toCopy[i]) continue;
        const auto& src = sceneObjects[i];

        auto copy = std::make_shared<SceneObject>(meshAt(src->meshIndex));
        copy->position =                src->position;
        copy->orientation =             src->orientation;
        copy->scale =                   src->scale;
        copy->meshIndex =               src->meshIndex;
        copy->id =                      newObjectId();   // une copie est un nouvel objet
        copy->bodyType =                src->bodyType;
        copy->mass =                    src->mass;
        copy->collider =                src->collider;
        copy->prefab =                  src->prefab;
        copy->materialIndex =           src->materialIndex;
        copy->metallic =                src->metallic;
        copy->roughness =               src->roughness;
        copy->boxUvScale =              src->boxUvScale;
        copy->sound =                   src->sound;
        copy->light =                   src->light;
        copy->iconPath =                src->iconPath;
        copy->missing =                 src->missing;
        copy->scriptPath =              src->scriptPath;
        copy->parent =                  src->parent;   // corrigé juste après
        copy->name =                    src->name + " copy";
        copy->animClip =                src->animClip;
        copy->animSpeed =               src->animSpeed;
        copy->animPlaying =             src->animPlaying;
        copy->animLoop =                src->animLoop;
        copy->stateMachine.asset =      src->stateMachine.asset;     // la copie partage la machine

        sceneObjects.push_back(copy);
        mapOldNew[i] = static_cast<int>(sceneObjects.size()) - 1;
        created.push_back(mapOldNew[i]);
    }

    // Si le parent a été copié lui aussi, la copie pointe sur LA COPIE du parent.
    for (int newIdx : created) {
        int parentIdx = sceneObjects[newIdx]->parent;
        if (parentIdx >= 0 && parentIdx < n && mapOldNew[parentIdx] >= 0) sceneObjects[newIdx]->parent = mapOldNew[parentIdx];
    }

    selectedObjects = created;
    selectedObjectIndex = created.empty() ? -1 : created.front();

    commandBuffer->setSceneObjects(sceneObjects);
    updateWorldMatrices();
}

void Application::deleteSelection() {
    if (selectedObjects.empty()) return;
    const int n = static_cast<int>(sceneObjects.size());

    // Supprimer un parent supprime ses descendants.
    std::vector<char> doomed(n, 0);
    for (int idx : selectedObjects) {
        if (idx >= 0 && idx < n) doomed[idx] = 1;
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = 0; i < n; ++i) {
            int parentIdx = sceneObjects[i]->parent;
            if (!doomed[i] && parentIdx >= 0 && parentIdx < n && doomed[parentIdx]) { doomed[i] = 1; changed = true; }
        }
    }

    pushUndo();

    // Table ancien -> nouveau : SANS elle, les parents pointent n'importe où.
    std::vector<int> remap(n, -1);
    std::vector<std::shared_ptr<SceneObject>> kept;
    for (int i = 0; i < n; ++i) {
        if (doomed[i]) continue;
        remap[i] = static_cast<int>(kept.size());
        kept.push_back(sceneObjects[i]);
    }
    for (auto& o : kept) {
        o->parent = (o->parent >= 0 && o->parent < n) ? remap[o->parent] : -1;
    }

    sceneObjects.swap(kept);
    selectedObjects.clear();
    selectedObjectIndex = -1;

    commandBuffer->setSceneObjects(sceneObjects);
    updateWorldMatrices();
}

Application::Snapshot Application::captureState() {
    Snapshot s;

    for (const auto& o : sceneObjects) {
        ObjectState os;
        os.meshIndex =          o->meshIndex;
        os.id =                 o->id;
        os.bodyType =           o->bodyType;
        os.mass =               o->mass;
        os.collider =           o->collider;
        os.prefab =             o->prefab;
        os.position =           o->position;
        os.orientation =        o->orientation;
        os.scale =              o->scale;
        os.scriptPath =         o->scriptPath;
        os.metallic =           o->metallic;
        os.roughness =          o->roughness;
        os.name =               o->name;
        os.parent =             o->parent;
        os.materialIndex =      o->materialIndex;
        os.boxUvScale =         o->boxUvScale;
        os.sound =              o->sound;
        os.light =              o->light;
        os.iconPath =           o->iconPath;
        os.missing =            o->missing;
        os.animClip =           o->animClip;
        os.animSpeed =          o->animSpeed;
        os.animPlaying =        o->animPlaying;
        os.animLoop =           o->animLoop;
        os.stateMachine =       o->stateMachine.asset;
        s.objects.push_back(os);      // LE PUSH_BACK EN DERNIER, toujours
    }

    s.resX = terrain->getResX();   s.resY = terrain->getResY();
    s.sizeX = terrain->getSizeX(); s.sizeY = terrain->getSizeY();
    s.uvTiling = terrain->getUvTiling();
    s.terrainRenderMode = commandBuffer->getTerrainRenderMode();
    s.layers = terrainLayers;
    s.blendWidth = terrainRoughness;
    s.tPos = terrain->position; s.tOri = terrain->orientation; s.tScale = terrain->scale;
    s.materials = materials;
    std::copy(std::begin(terrain->layerMaterial), std::end(terrain->layerMaterial), s.layerMaterial);

    // Le relief n'est recopié que s'il a changé depuis le dernier instantané.
    if (heightsCache && heightsCacheVersion == terrain->getVersion()) {
        s.heights = heightsCache;
    } else {
        s.heights = std::make_shared<std::vector<float>>(terrain->heights());
        heightsCache = s.heights;
        heightsCacheVersion = terrain->getVersion();
    }
    s.heightsVersion = terrain->getVersion();

    s.lightDirection = lightDirection; s.lightColor = lightColor;
    s.lightIntensity = lightIntensity; s.ambientStrength = ambientStrength;
    s.shininess = shininess;
    for (const auto& m : animMachines) s.machines.push_back({ m, *m});
    s.gameActions = gameInput.getActions();
    s.gameSequences = gameInput.getSequences();
    return s;
}

void Application::applySnapshot(const Snapshot& s) {
    // --- Objets ---
    sceneObjects.clear();
    for (const auto& os : s.objects) {
        auto varObj = std::make_shared<SceneObject>(meshAt(os.meshIndex));
        varObj->meshIndex =             os.meshIndex;
        varObj->id =                    claimObjectId(os.id);
        varObj->bodyType =              os.bodyType;
        varObj->mass =                  os.mass;
        varObj->collider =              os.collider;
        varObj->prefab =                os.prefab;
        varObj->position =              os.position;
        varObj->orientation =           os.orientation;
        varObj->scale =                 os.scale;
        varObj->scriptPath =            os.scriptPath;
        varObj->parent =                os.parent;
        varObj->materialIndex =         os.materialIndex;
        sceneObjects.push_back(varObj);
        varObj->metallic =              os.metallic;
        varObj->roughness =             os.roughness;
        varObj->name =                  os.name;
        varObj->boxUvScale =            os.boxUvScale;
        varObj->sound =                 os.sound;
        varObj->light =                 os.light;
        varObj->iconPath =              os.iconPath;
        varObj->missing =               os.missing;
        varObj->animClip =              os.animClip;
        varObj->animSpeed =             os.animSpeed;
        varObj->animPlaying =           os.animPlaying;
        varObj->animLoop =              os.animLoop;
        varObj->stateMachine.asset =    os.stateMachine;
        varObj->stateMachine.reset();
    }
    commandBuffer->setSceneObjects(sceneObjects);
    updateWorldMatrices();
    if (selectedObjectIndex >= static_cast<int>(sceneObjects.size())) selectedObjectIndex = -1;
    selectedObjects.clear();

    // --- Terrain : géométrie (seulement si elle a changé) ---
    if (s.resX != terrain->getResX() || s.resY != terrain->getResY() ||
        s.sizeX != terrain->getSizeX() || s.sizeY != terrain->getSizeY()) {
        terrain->rebuild(s.resX, s.resY, s.sizeX, s.sizeY);
        commandBuffer->setTerrain(
            terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
            terrain->getIndexCount(), terrain->getUniformSet(),terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount());
    }

    // --- Relief ---
    if (s.heights && s.heights->size() == terrain->heights().size()) {
        terrain->setHeights(*s.heights);
        heightsCache = s.heights;
        heightsCacheVersion = terrain->getVersion();
    }

    terrain->position = s.tPos; terrain->orientation = s.tOri; terrain->scale = s.tScale;
    // ---- Matériaux : la liste, puis les couches du terrain qui la référencent ----
    materials = s.materials;
    std::copy(std::begin(s.layerMaterial), std::end(s.layerMaterial), terrain->layerMaterial);
    if (selectedMaterial >= static_cast<int>(materials.size())) {
        selectedMaterial = static_cast<int>(materials.size()) - 1;  // -1 si la liste est vide
    }
    refreshMaterialSets();

    terrain->setUvTiling(s.uvTiling);
    commandBuffer->setTerrainRenderMode(s.terrainRenderMode);
    commandBuffer->setTerrainLayers(s.layers);

    // --- Réglages reflétés dans l'UI ---
    terrainLayers       = s.layers;
    terrainRoughness    = s.blendWidth;
    commandBuffer->setTerrainMaterial(terrainMetallic, terrainRoughness);
    terrainResX         = s.resX;   terrainResY = s.resY;
    terrainSizeX        = s.sizeX; terrainSizeY = s.sizeY;
    terrainUvTiling     = s.uvTiling;

    lightDirection = s.lightDirection; lightColor = s.lightColor;
    lightIntensity = s.lightIntensity; ambientStrength = s.ambientStrength;
    shininess = s.shininess;

    // --- Machines à états : mêmes objets, contenu restauré ---
    animMachines.clear();
    for (const auto& ms : s.machines) {
        // le nom change : l'ancien fichier devra disparaître au prochain save
        if (ms.asset->name != ms.content.name) 
            pendingMachineDeletes.push_back(AnimStateMachineSerializer::fileNameFor(ms.asset->name));
        ms.asset->restoreFrom(ms.content);
        animMachines.push_back(ms.asset);
    }
    smUndoRef = nullptr; // le panneau reprend sa copie de référence sans créer d'entrée
    smRenameTarget = nullptr;   // et recharge le nom affiché
    gameInput.getActions() = s.gameActions;
    gameInput.getSequences() = s.gameSequences;
}

void Application::pushUndo() {
    pushUndo(captureState());
}

void Application::pushUndo(Snapshot s) {
    if (isPlaying) return;      // les positions du jeu ne vont pas dans l'historique
    undoStack.push_back(std::move(s));
    if (undoStack.size() > UNDO_LIMIT) undoStack.erase(undoStack.begin());
    redoStack.clear();
}

void Application::undo() {
    if (undoStack.empty()) { sceneMessage = Lang::tr("Nothing to undo."); return; }
    redoStack.push_back(captureState());
    applySnapshot(undoStack.back());
    undoStack.pop_back();
    sceneMessage = Lang::fmt("Undone (%d left)", static_cast<int>(undoStack.size()));
}

void Application::redo() {
    if (redoStack.empty()) { sceneMessage = Lang::tr("Nothing to redo."); return; }
    undoStack.push_back(captureState());
    applySnapshot(redoStack.back());
    redoStack.pop_back();
    sceneMessage = Lang::tr("Redone.");
}

// personnage : capsule debout, haute comme le mesh, épaisse comme sa profondeur
// (la largeur compte les bras écartés de la T-pose, la profondeur non)
void Application::characterCapsule(const SceneObject& o, float& radius, float& height, glm::vec3& feet) const {
    const Mesh& mesh = *availableMeshes[o.meshIndex];
    const glm::vec3 bmin = mesh.getBoundsMin(), bmax = mesh.getBoundsMax();
    const glm::vec3 ext = (bmax - bmin) * glm::abs(o.scale);     // tailles du mesh, échelle appliquée
    const glm::mat3 rot = glm::mat3_cast(o.orientation);

    // quel axe du mesh pointe vers le haut du monde ? Un modèle importé en Y-up et
    // redressé par une rotation a sa hauteur sur Y, pas sur Z. rot[a] = où va l'axe a.
    int up = 2;
    float best = -1.0f;
    for (int a = 0; a < 3; ++a) {
        if (std::abs(rot[a].z) > best) {
            best = std::abs(rot[a].z);
            up = a;
        }
    }
    height = ext[up];
    // l'épaisseur : la plus petite des deux autres tailles (la profondeur, pas les bras)
    radius = std::min(0.5f * std::min(ext[(up + 1) % 3], ext[(up + 2) % 3]), 0.5f * height);

    // les pieds : le point le plus bas de la boîte tournée, au centre horizontal,
    // en axes du MONDE par rapport à la position de l'objet (la capsule ne tourne pas)
    glm::vec3 lo(Math::INF), hi(-Math::INF);
    for (int c = 0; c < 8; ++c) {
        const glm::vec3 corner((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z);
        const glm::vec3 p = rot * (corner * o.scale);
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    feet = glm::vec3(0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), lo.z);
}

void Application::setEditorMode(EditorMode m) {
    if (m == editorMode) return;

    // on quitte la scène et on change l'orientation de la caméra
    if (editorMode == EditorMode::Scene) {
        savedCamPos = camera->getPosition();
        savedCamYaw = camera->getYaw();
        savedCamPitch = camera->getPitch();
        savedOrbitDistance = orbitDistance;
    }

    if (m == EditorMode::Material) {
        frameOrbit(glm::vec3(0.0f), 3.5f, 150.0f, -20.0f);
    
    } else if (m == EditorMode::Animation) {
        // édition du perso s'il a un squelette
        animTargetIndex = -1;
        if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
            int meshIdx = sceneObjects[selectedObjectIndex]->meshIndex;
            if (meshIdx >= 0 && meshIdx < static_cast<int>(availableMeshes.size()) && availableMeshes[meshIdx]->isSkinned()) {
                animTargetIndex = selectedObjectIndex;
            }
        }

        glm::vec3 center(0.0f);
        float dist = 3.5f;
        if (animTargetIndex >= 0) {
            const auto& obj = sceneObjects[animTargetIndex];
            const auto& mesh = availableMeshes[obj->meshIndex];
            glm::vec3 lo = mesh->getBoundsMin() * obj->scale;
            glm::vec3 hi = mesh->getBoundsMax() * obj->scale;
            center = obj->position + (lo + hi) *0.5f;
            float radius = glm::length(hi - lo) * 0.5f;
            dist = std::max(1.0f, radius * 2.2f);
        }
        frameOrbit(center , dist, 150.0f, -10.0f);
    } else if (m == EditorMode::Scene) {
        camera->setState(savedCamPos, savedCamYaw, savedCamPitch);
        orbitDistance = savedOrbitDistance;
    }

    // la liste des scripts à jour lors des entré dans l'éditeur de script
    if (m == EditorMode::Script) refreshScriptFiles();
    // on quitte les scripts on enregistre sur le disque 
    if (editorMode == EditorMode::Script) saveAllScripts();

    editorMode = m;
}
