#include <engine/core/Application.hpp>
#include <engine/core/Config.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>
#include <engine/core/MathUtils.hpp>

#include <engine/scene/AnimStateMachineSerializer.hpp>

#include <engine/renderer/UniformBufferObject.hpp>
#include <engine/renderer/GriGeometry.hpp>
#include <engine/renderer/Frustum.hpp>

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
}

namespace{
    // icone obj vide en px meme taille tout le temps 
    constexpr float EMPTY_ICON_RADIUS = 20.0f;
    // Zone ou le clic la sélectionne 
    constexpr float EMPTY_ICON_PICK_RADIUS = 22.0f;

    // icone par défaut  des obj vides = pack de Kenney
    // img blanches 
    constexpr const char* EMPTY_ICON_FILE = "assets/icons/kenney_game-icons/PNG/White/2x/plus.png";
    constexpr const char* SOUND_ICON_FILE = "assets/icons/kenney_game-icons/PNG/White/2x/audioOn.png";
    constexpr const char* ENGINE_ICON_DIR = "assets/icons/kenney_game-icons/PNG/White/2x";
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
        copy->iconPath =                src->iconPath;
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
        os.iconPath =           o->iconPath;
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
        varObj->iconPath =              os.iconPath;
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
    terrainLayers = s.layers;
    terrainResX = s.resX;   terrainResY = s.resY;
    terrainSizeX = s.sizeX; terrainSizeY = s.sizeY;
    terrainUvTiling = s.uvTiling;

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

/*
formes de collision en fil de fer, dessinées par-dessus la scène
elles sont déduites des objets eux-mêmes : en play, les objets physiques suivent la physique,
donc on voit exactement les boîtes simulées
*/

// la portée des sources sonores des objets sélectionnés : deux sphères en fil de fer (trois grands
// cercles chacune). Jaune = distance min, plein volume jusque-là ; bleu = distance max, le son ne baisse plus
void Application::drawSoundRanges() {
    const ImGuiIO& io = ImGui::GetIO();
    const float width = io.DisplaySize.x, height = io.DisplaySize.y;
    if (width <= 0.0f || height <= 0.0f) return;

    const glm::mat4 viewProj = projectionMatrix * camera->getViewMatrix();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImU32 minColor = withAlpha(palette().soundMin, 220);
    const ImU32 maxColor = withAlpha(palette().soundMax, 170);
    constexpr int SEGMENTS = 48;            // segments par cercle : une sphère de 50 m reste ronde
    // épaisseurs différentes (pixels) : les deux sphères se distinguent même sans voir les couleurs
    constexpr float MIN_THICKNESS = 2.5f;
    constexpr float MAX_THICKNESS = 1.5f;

    // un cercle de centre c et de rayon r, dans le plan des axes u et v
    auto circle = [&](const glm::vec3& c, const glm::vec3& u, const glm::vec3& v, float r, ImU32 color, float thickness) {
        for (int s = 0; s < SEGMENTS; ++s) {
            const float a0 = Math::TWO_PI * s / SEGMENTS, a1 = Math::TWO_PI * (s + 1) / SEGMENTS;
            ImVec2 p0, p1;      // un segment dont un bout est derrière la caméra n'est pas dessiné
            if (!clipToScreen(viewProj * glm::vec4(c + r * (u * std::cos(a0) + v * std::sin(a0)), 1.0f), width, height, p0)) continue;
            if (!clipToScreen(viewProj * glm::vec4(c + r * (u * std::cos(a1) + v * std::sin(a1)), 1.0f), width, height, p1)) continue;
            dl->AddLine(p0, p1, color, thickness);
        }
    };
    auto sphere = [&](const glm::vec3& c, float r, ImU32 color, float thickness) {
        const glm::vec3 X(1.0f, 0.0f, 0.0f), Y(0.0f, 1.0f, 0.0f), Z(0.0f, 0.0f, 1.0f);
        circle(c, X, Y, r, color, thickness);  // l'horizontale 
        circle(c, X, Z, r, color, thickness);
        circle(c, Y, Z, r, color, thickness);
    };

    for (int i : selectedObjects) {
        if (i < 0 || i >= static_cast<int>(sceneObjects.size())) continue;
        const SceneObject& o = *sceneObjects[i];
        if (o.sound.empty() || !o.active) continue;
        const glm::vec3 center(o.getModelMatrix()[3]);  // position monde, enfant compris
        sphere(center, o.sound.options.minDistance, minColor, MIN_THICKNESS);
        sphere(center, o.sound.options.maxDistance, maxColor, MAX_THICKNESS);
    }
}

// Couleur du fil de fer d'unne cllision, selon son corps : plus vive si 'lobjet est séléctionné.
// Un enfant prend sa propre couleur : sa forme ne crée pas de corps (il suit son parent)
ImU32 Application::colliderColor(const SceneObject& o, bool selected) const {
    constexpr int ALPHA_SELECTED = 255;
    constexpr int ALPHA_NORMAL = 150;
    const EditorPalette& p = palette();
    ImU32 color = p.colliderStatic;
    if (o.bodyType == SceneObject::BodyType::Dynamic)   color = p.colliderDynamic;
    if (o.bodyType == SceneObject::BodyType::Character) color = p.colliderCharacter;
    if (o.parent >= 0)                                  color = p.colliderChild;
    return withAlpha(color, selected ? ALPHA_SELECTED : ALPHA_NORMAL);
}

void Application::drawColliders() {
    if (!showColliders) return;

    const ImGuiIO& io = ImGui::GetIO();
    const float width = io.DisplaySize.x, height = io.DisplaySize.y;
    if (width <= 0.0f || height <= 0.0f) return;

    const glm::mat4 viewProj = projectionMatrix * camera->getViewMatrix();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // un segment du monde vers l'écran ; rien si un bout est derrière la caméra
    auto line3D = [&](const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness) {
       ImVec2 sa, sb;
       if (!clipToScreen(viewProj * glm::vec4(a, 1.0f), width, height, sa)) return;
       if (!clipToScreen(viewProj * glm::vec4(b, 1.0f), width, height, sb)) return;
       dl->AddLine(sa, sb, color, thickness);
    };

    // les 12 arêtes d'une boîte. Un coin est numéroté par 3 bits : bit 0 = x max, bit 1 = y max, bit 2 = z max
    static const int EDGES[12][2] = { {0, 1}, {2, 3}, {4, 5}, {6, 7},      // arêtes selon x
                                      {0, 2}, {1, 3}, {4, 6}, {5, 7},      // selon y
                                      {0, 4}, {1, 5}, {2, 6}, {3, 7} };    // selon z
    
    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        const auto& o = sceneObjects[i];
        if (o->bodyType == SceneObject::BodyType::None) continue;
        if (!o->active) continue;
        if (o->meshIndex < 0 || o->meshIndex >= static_cast<int>(availableMeshes.size())) continue;
        // personnage : capsule debout (violette), comme celle que crée le Play
        if (o->bodyType == SceneObject::BodyType::Character) {
            const bool sel = std::find(selectedObjects.begin(), selectedObjects.end(), i) != selectedObjects.end();
            const ImU32 color = colliderColor(*o, sel);
            const float thick = sel ? 2.0f : 1.0f;

            float r, h;
            glm::vec3 feet;
            characterCapsule(*o, r, h, feet);
            r = std::max(r, 0.05f);
            const glm::vec3 base = o->position + feet;
            const glm::vec3 c0 = base + glm::vec3(0.0f, 0.0f, r);                     // centre de la sphère du bas
            const glm::vec3 c1 = base + glm::vec3(0.0f, 0.0f, std::max(h - r, r));    // ... et du haut

            constexpr int SEG = 24;
            for (int s = 0; s < SEG; ++s) {
                const float a0 = Math::TWO_PI * s / SEG, a1 = Math::TWO_PI * (s + 1) / SEG;
                const glm::vec3 p0(std::cos(a0) * r, std::sin(a0) * r, 0.0f);
                const glm::vec3 p1(std::cos(a1) * r, std::sin(a1) * r, 0.0f);
                line3D(c0 + p0, c0 + p1, color, thick);      // cercle du bas
                line3D(c1 + p0, c1 + p1, color, thick);     // cercle du haut
            }
            for (int s = 0; s < SEG / 2; ++s) {     // demi-cercles des calottes
                const float a0 = Math::PI * s / (SEG / 2), a1 = Math::PI * (s + 1) / (SEG / 2);
                const glm::vec3 x0(std::cos(a0) * r, 0.0f, std::sin(a0) * r), x1(std::cos(a1) * r, 0.0f, std::sin(a1) * r);
                const glm::vec3 y0(0.0f, std::cos(a0) * r, std::sin(a0) * r), y1(0.0f, std::cos(a1) * r, std::sin(a1) * r);
                line3D(c1 + x0, c1 + x1, color, thick);
                line3D(c1 + y0, c1 + y1, color, thick);
                line3D(c0 - x0, c0 - x1, color, thick);
                line3D(c0 - y0, c0 - y1, color, thick);
            }
            for (int s = 0; s < 4; ++s) {       // 4 arêtes verticales
                const float a = Math::HALF_PI * s;
                const glm::vec3 p(std::cos(a) * r, std::sin(a) * r, 0.0f);
                line3D(c0 + p, c1 + p, color, thick);
            }
            continue;
        }

        // sphère : trois grands cercles, comme celle que crée le Play
        if (o->collider == SceneObject::Collider::Sphere) {
            const bool sel = std::find(selectedObjects.begin(), selectedObjects.end(), i) != selectedObjects.end();
            const ImU32 color = colliderColor(*o, sel);
            const float thick = sel ? 2.0f : 1.0f;

            const Mesh& m = *availableMeshes[o->meshIndex];
            const glm::vec3 half = glm::abs((m.getBoundsMax() - m.getBoundsMin()) * 0.5f * o->scale);
            const float r = std::max(half.x, std::max(half.y, half.z));
            const glm::vec3 c = o->position + o->orientation * ((m.getBoundsMin() + m.getBoundsMax()) * 0.5f * o->scale);
            const glm::vec3 ax = o->orientation * glm::vec3(r, 0.0f, 0.0f);
            const glm::vec3 ay = o->orientation * glm::vec3(0.0f, r, 0.0f);
            const glm::vec3 az = o->orientation * glm::vec3(0.0f, 0.0f, r);

            constexpr int SEG = 32;
            for (int s = 0; s < SEG; ++s) {
                const float a0 = Math::TWO_PI * s / SEG, a1 = Math::TWO_PI * (s + 1) / SEG;
                const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
                line3D(c + ax * c0 + ay * s0, c + ax * c1 + ay * s1, color, thick);    // équateur
                line3D(c + ax * c0 + az * s0, c + ax * c1 + az * s1, color, thick);
                line3D(c + ay * c0 + az * s0, c + ay * c1 + az * s1, color, thick);
            }
            continue;
        }

        const Mesh& mesh = *availableMeshes[o->meshIndex];
        const glm::vec3 bmin = mesh.getBoundsMin(), bmax = mesh.getBoundsMax();
        const glm::mat4 mvp = viewProj * o->getModelMatrix();

        ImVec2 pts[8];
        bool front[8];
        for (int c = 0; c < 8; ++c) {
            const glm::vec3 corner((c & 1) ? bmax.x : bmin.x, (c & 2) ? bmax.y : bmin.y, (c & 4) ? bmax.z : bmin.z);
            front[c] = clipToScreen(mvp * glm::vec4(corner, 1.0f), width, height, pts[c]);
        }

        // vert = dynamique, bleu = statique, orange = ignoré (enfant), plus vif si sélectionné
        const bool selected = std::find(selectedObjects.begin(), selectedObjects.end(), i) != selectedObjects.end();
        const ImU32 color = colliderColor(*o, selected);

        for (const auto& e : EDGES) {
            if (front[e[0]] && front[e[1]]) dl->AddLine(pts[e[0]], pts[e[1]], color, selected ? 2.0f : 1.0f);
        }
    }
}

void Application::drawSunGizmo() {
    if (!showSunGizmo || isPlaying) return;
    if (glm::length(lightDirection) < Math::MIN_DIRECTION_LENGTH) return;    // Pas de soleil à dessiner

    ImGuiIO& io = ImGui::GetIO();
    glm::mat4 vp = projectionMatrix * camera->getViewMatrix();

    auto project = [&](const glm::vec3& w, ImVec2& out) -> bool {
        return clipToScreen(vp * glm::vec4(w, 1.0f), io.DisplaySize.x, io.DisplaySize.y, out);
    };

    glm::vec3 d = glm::normalize(lightDirection);
    glm::vec3 upRef = Math::upReference(d);
    glm::vec3 varRight = glm::normalize(glm::cross(upRef, d));

    const float len = 4.0f;
    const float head = 0.8f;
    glm::vec3 tip = sunGizmoPos + d * len;

    ImU32 col = sunSelected ? palette().sunSelected : withAlpha(palette().sun, 220);
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Trois rayons parallèles (icône de lumière directionnelle).
    for (int i = -1; i <= 1; ++i) {
        glm::vec3 off = varRight * (static_cast<float>(i) * 0.6f);
        ImVec2 a, b;
        if (project(sunGizmoPos + off, a) && project(tip + off, b)) {
            dl->AddLine(a, b, col, (i == 0) ? 3.0f : 1.5f);

            // Pointe de flèche
            ImVec2 h1, h2;
            if (project(tip + off - d * head + varRight * (head * 0.4f), h1) &&
                project(tip + off - d * head - varRight * (head * 0.4f), h2)) {
                dl->AddLine(b, h1, col, (i == 0) ? 3.0f : 1.5f);
                dl->AddLine(b, h2, col, (i == 0) ? 3.0f : 1.5f);
            }
        }
    }

    // Petit disque : le "soleil" lui-même.
    ImVec2 c;
    if (project(sunGizmoPos, c)) {
        dl->AddCircleFilled(c, 7.0f, col);
        dl->AddCircle(c, 11.0f, col, 0, 1.5f);
    }
}

bool Application::emptyIconPos(const SceneObject& o, ImVec2& out) const {
    const ImGuiIO& io = ImGui::GetIO();
    const glm::mat4 vp = projectionMatrix * camera->getViewMatrix();
    // la 4ème colonne de la matrice monde : vraie position parents compris 
    const glm::vec3 world = glm::vec3(o.getModelMatrix()[3]);
    return clipToScreen(vp * glm::vec4(world, 1.0f), io.DisplaySize.x, io.DisplaySize.y, out); 
}

std::string Application::emptyIconFile(const SceneObject& o) const {
    if (!o.iconPath.empty()) return o.iconPath;     // 1. choisie dans l'inspecteur
    return o.sound.empty() ? EMPTY_ICON_FILE : SOUND_ICON_FILE; // 2. un son ou 3. +
}

void Application::refreshIconChoices() {
    namespace fs = std::filesystem;
    iconChoices.clear();

    // ajooute les .png d'un dossier trié par nom 
    // rel le début du chemin pour l'enregistrment dans scene.json
    auto addFolder = [&](const fs::path& dir, const std::string& rel) {
        std::error_code ec; // dossier absent donc rien à lire
        std::vector<std::string> names;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() == ".png") names.push_back(entry.path().filename().string());
        }
        std::sort(names.begin(), names.end());
        for (const auto& name : names) iconChoices.push_back(rel + "/" + name);
    };

    // icones du projet d'abord puis la suite 
    if (!currentProjectDir.empty()) {
        addFolder(fs::path(currentProjectDir) / "assets" / "icons", "assets/icons");
    }
    addFolder(ENGINE_ICON_DIR, ENGINE_ICON_DIR);
}

void Application::drawEmptyIcons() {
    if (isPlaying) return;      // en jeu invisible

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    // la couleur du texte du th-me, un peu trnaparent 
    const ImU32 normal = withAlpha(ImGui::GetColorU32(ImGuiCol_Text), 160);

    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        const SceneObject& o = *sceneObjects[i];
        if (!o.isEmpty() || !o.active) continue;

        ImVec2 c;
        if (!emptyIconPos(o, c)) continue;      // derrière la cam

        // meme couleurs que hiérarchie : l'objet actif et les autres sélectionnés 
        ImU32 color = normal;
        if (i == selectedObjectIndex) color = palette().selectionActive;
        else if (isSelected(i))       color = palette().selectionOther;
        
        // icone choisie sinon haut parleur pour les sons ou +
        const UiImage& icon = loadUiImage(editorIcons, emptyIconFile(o));
        const float r = EMPTY_ICON_RADIUS;

        if (icon.set != VK_NULL_HANDLE) {
            // img blanche × couleur = icone couleur
            const ImTextureID id = static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(icon.set));
            dl->AddImage(id, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r),
                         ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), color);
        } else {
            // Img introuvable on dessine une croix
            dl->AddCircle(c, r, color, 0, 1.5f);
            dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), color, 1.5f);
            dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), color, 1.5f);
        }
    }
}

int Application::pickEmptyIcon() const {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    int best = -1;
    // comparaison des distances au ²
    // départ à la limite seuel une icone à moisn de EMPTY_ICON_PICK_RADIUS est prise 
    float bestDist2 = EMPTY_ICON_RADIUS * EMPTY_ICON_PICK_RADIUS;

    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        const SceneObject& o = *sceneObjects[i];
        if (!o.isEmpty() || !o.active) continue;

        ImVec2 c;
        if (!emptyIconPos(o, c)) continue;

        const float dx = c.x - mouse.x;
        const float dy = c.y - mouse.y;
        const float dist2 = dx * dx + dy * dy;
        if (dist2 < bestDist2) {
            bestDist2 = dist2;
            best = i;
        }
    }
    return best;
}

void Application::setEditorMode(EditorMode m) {
    if (m == editorMode) return;

    // on quitte la scène et on change l'orientation de la caméra
    if (m == EditorMode::Scene) {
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
    } else {
        camera->setState(savedCamPos, savedCamYaw, savedCamPitch);
        orbitDistance = savedOrbitDistance;
    }

    editorMode = m;
}
