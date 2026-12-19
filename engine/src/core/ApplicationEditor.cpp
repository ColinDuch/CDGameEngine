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

void Application::updateCamera(float deltaTime) {
    // Échap : tout désélectionner. Placé ICI et pas dans updateEditorCamera,
    // sinon les gardes (souris sur un panneau, mode jeu, caméra libre) le bloqueraient.
    if (input.wasPressed(ACTION_DESELECT) && !ImGui::GetIO().WantTextInput && ! settingsOpen && !capturingKey()) {
        selectedObjectIndex = -1;
        terrainSelected = false;
        sunSelected = false;
    }

    // On lit les deltas une seule fois (les getters les remettent à zéro).
    float dx     = static_cast<float>(window->getMouseDeltaX());
    float dy     = static_cast<float>(window->getMouseDeltaY());
    float wheel  = static_cast<float>(window->getScrollDelta());
    float wheelX = static_cast<float>(window->getScrollDeltaX());
    // page Paramètres ouverte : on a vidé les deltas (sinon la caméra sauterait à la fermeture), rien ne bouge
    if (settingsOpen) return;
    // en Play avec une caméra de jeu : ni orbite ni vol libre, la caméra suit sa cible
    if (gameCameraActive()) {
        // la souris ne sert à regarder que si elle est capturée (Tab la libère pour l'interface)
        if (window->isCursorLocked()) lookDelta += glm::vec2(dx, dy);
        return;
    }
    // vol en tenant un bouton : on bloque la souris ici,
    // puis le code en vol en dessous fait bouger la caméra 
    updateFlyGesture();

    if (window->isCursorLocked()) {
        // Mode vol libre (Tab) : inchangé.
        camera->processKeyboard(input, deltaTime);
        camera->processMouseMovement(dx, dy);
        camera->processMouseScroll(wheel);

        // Le pivot reste devant la caméra pour que l'orbite reprenne proprement.
        glm::mat4 varViewMtrx = camera->getViewMatrix();
        glm::vec3 varForward = -glm::vec3(varViewMtrx[0][2], varViewMtrx[1][2], varViewMtrx[2][2]);
        orbitTarget = camera->getPosition() + varForward * orbitDistance;
    } else {
        updateEditorCamera(dx, dy, wheel, wheelX);
    }
}

void Application::drawGizmo() {
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::BeginFrame();
    if (isPlaying) return;

    ImGuiIO& io = ImGui::GetIO();
    ImGuizmo::SetRect(0, 0, io.DisplaySize.x, io.DisplaySize.y);

    glm::mat4 view = camera->getViewMatrix();
    glm::mat4 proj = projectionMatrix;
    proj[1][1] *= -1;

    drawAxisGizmo();

    // Cible : le terrain, ou l'objet sélectionné.
    bool objSelected = (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size()));
    if (!terrainSelected && !objSelected && !sunSelected) return;

    int activeId = sunSelected ? -3 : (terrainSelected ? -2 : selectedObjectIndex);
    if (!ImGuizmo::IsUsing() || activeId != gizmoActiveObject) {
        if (sunSelected) {
            // Repère dont l'axe -Z pointe dans la direction d'éclairage.
            glm::vec3 varLightDir = Math::safeNormalize(lightDirection, Math::DOWN);
            glm::vec3 upRef = Math::upReference(varLightDir);
            glm::vec3 varRight = glm::normalize(glm::cross(upRef, varLightDir));
            glm::vec3 varUp = glm::cross(varLightDir, varRight);
            glm::mat4 basis(glm::mat3(varRight, varUp, -varLightDir));
            basis[3] = glm::vec4(sunGizmoPos, 1.0f);
            gizmoMatrix = basis;
        } else {
            gizmoMatrix = terrainSelected ? terrain->getModelMatrix()
                                          : sceneObjects[selectedObjectIndex]->getModelMatrix();
        }
        gizmoActiveObject = activeId;
    }

    ImGuizmo::OPERATION op = ImGuizmo::TRANSLATE;
    if (gizmoOperation == 1) op = ImGuizmo::ROTATE;
    else if (gizmoOperation == 2) op = ImGuizmo::SCALE;

    bool useSnap = input.isDown(ACTION_SNAP_MODIFIER) && !window->isCursorLocked();
    float snapValue = snapTranslate;
    if (gizmoOperation == 1) snapValue = snapRotate;
    else if (gizmoOperation == 2) snapValue = snapScale;
    float snapValues[3] = { snapValue, snapValue, snapValue };

    ImGuizmo::Manipulate(
        glm::value_ptr(view), glm::value_ptr(proj), op, gizmoLocal ? ImGuizmo::LOCAL : ImGuizmo::WORLD,
        glm::value_ptr(gizmoMatrix), nullptr, useSnap ? snapValues : nullptr);

    if (ImGuizmo::IsUsing() && !gizmoWasUsing) pushUndo();
    gizmoWasUsing = ImGuizmo::IsUsing();

    if (ImGuizmo::IsUsing()) {
        glm::vec3 c0(gizmoMatrix[0]), c1(gizmoMatrix[1]), c2(gizmoMatrix[2]);
        glm::vec3 varScale(glm::length(c0), glm::length(c1), glm::length(c2));
        glm::mat3 rot(c0 / varScale.x, c1 / varScale.y, c2 / varScale.z);

        glm::vec3 pos = glm::vec3(gizmoMatrix[3]);
        glm::quat ori = glm::normalize(glm::quat_cast(rot));

        if (sunSelected) {
            sunGizmoPos = glm::vec3(gizmoMatrix[3]);
            lightDirection = -glm::normalize(glm::vec3(gizmoMatrix[2]));   // -Z du repère
        } else if (terrainSelected) {
            terrain->position = pos;
            terrain->orientation = ori;
            terrain->scale = varScale;
        } else {
            auto& obj = sceneObjects[selectedObjectIndex];

            // ImGuizmo rend une matrice MONDE : on la ramène dans l'espace du parent.
            glm::mat4 local = gizmoMatrix;
            int parentIdx = obj->parent;
            if (parentIdx >= 0 && parentIdx < static_cast<int>(sceneObjects.size())) {
                local = glm::inverse(sceneObjects[parentIdx]->worldMatrix) * gizmoMatrix;
            }

            glm::vec3 l0(local[0]), l1(local[1]), l2(local[2]);
            glm::vec3 varLocalScale(glm::length(l0), glm::length(l1), glm::length(l2));
            glm::mat3 lrot(l0 / varLocalScale.x, l1 / varLocalScale.y, l2 / varLocalScale.z);

            obj->position = glm::vec3(local[3]);
            obj->orientation = glm::normalize(glm::quat_cast(lrot));
            obj->scale = varLocalScale;
        }
    }
}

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

    // Composante du rayon en dessous de laquelle il est considéré parallèle à un axe
    // (diviser par elle donnerait des valeurs énormes et imprécises).
    constexpr float PARALLEL_EPSILON = 1e-8f;
    // Déterminant en dessous duquel le rayon est considéré parallèle au plan du triangle.
    constexpr float MIN_DETERMINANT = 1e-12f;

    // rayon contre boîte alignée sur les axes (méthode dite des "slabs")
    // t = position du point d'entrée le long du rayon
    bool rayBox(const glm::vec3& o, const glm::vec3& d, const glm::vec3& bmin, const glm::vec3& bmax, float& t) {
        float tMin = 0.0f, tMax = Math::INF;
        for (int a = 0; a < 3; ++a) {
            if (std::abs(d[a]) < PARALLEL_EPSILON) {
                if (o[a] < bmin[a] || o[a] > bmax[a]) return false;     // parallèle et à côté
                continue;
            }
            float t1 = (bmin[a] - o[a]) / d[a];
            float t2 = (bmax[a] - o[a]) / d[a];
            if (t1 > t2) std::swap(t1, t2);
            tMin = std::max(tMin, t1);
            tMax = std::min(tMax, t2);
            if (tMin > tMax) return false;
        }
        t = tMin;
        return true;
    }

    // Möller-Trumbore : rayon contre triangle, des deux côtés
    bool rayTriangle(const glm::vec3& o, const glm::vec3& d, const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, float& t) {
        const glm::vec3 e1 = b - a;
        const glm::vec3 e2 = c - a;
        const glm::vec3 p = glm::cross(d, e2);
        const float det = glm::dot(e1, p);
        if (std::abs(det) < MIN_DETERMINANT) return false;       // rayon parallèle au triangle 

        const float inv = 1.0f / det;
        const glm::vec3 s = o - a;
        const float u = glm::dot(s, p) * inv;       // coordonnées dans le triangle 
        if (u < 0.0f || u > 1.0f) return false;
        const glm::vec3 q = glm::cross(s, e1);
        const float v =glm::dot(d, q) * inv;
        if (v < 0.0f || u + v > 1.0f) return false;

        t = glm::dot(e2, q) * inv;
        return t > 0.0f;        // devant la caméra seulement
    }

    // w du clip space = profondeur du point devant la caméra.
    // En dessous de ce seuil, le point est derrière (ou collé à) la caméra : pas de projection.
    constexpr float MIN_CLIP_W = 0.0001f;

    // icone obj vide en px meme taille tout le temps 
    constexpr float EMPTY_ICON_RADIUS = 20.0f;
    // Zone ou le clic la sélectionne 
    constexpr float EMPTY_ICON_PICK_RADIUS = 22.0f;

    // icone par défaut  des obj vides = pack de Kenney
    // img blanches 
    constexpr const char* EMPTY_ICON_FILE = "assets/icons/kenney_game-icons/PNG/White/2x/plus.png";
    constexpr const char* SOUND_ICON_FILE = "assets/icons/kenney_game-icons/PNG/White/2x/audioOn.png";
    constexpr const char* ENGINE_ICON_DIR = "assets/icons/kenney_game-icons/PNG/White/2x";

    // Clip space -> pixels à l'écran. Renvoie false si le point est derrière la caméra.
    bool clipToScreen(const glm::vec4& clip, float width, float height, ImVec2& out) {
        if (clip.w <= MIN_CLIP_W) return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;     // écran normalisé, de -1 à 1
        out = ImVec2((ndc.x * 0.5f + 0.5f) * width,         // -1..1 -> 0..largeur
                     (ndc.y * 0.5f + 0.5f) * height);
        return true;
    }
}

bool Application::mouseRay(glm::vec3& origin, glm::vec3& dir) const {
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsMousePosValid() || io.DisplaySize.x <= 0.0f || io.DisplaySize.y <= 0.0f) return false;

    // du pixel à l'écran [-1, 1], puis retour dans le monde par l'inverse de la caméra
    const glm::vec2 ndc(2.0f * io.MousePos.x / io.DisplaySize.x - 1.0f, 2.0f * io.MousePos.y / io.DisplaySize.y - 1.0f);
    const glm::mat4 invVP = glm::inverse(projectionMatrix * camera->getViewMatrix());
    glm::vec4 pNear = invVP * glm::vec4(ndc.x, ndc.y, 0.0f, 1.0f);
    glm::vec4 pFar = invVP * glm::vec4(ndc.x, ndc.y, 1.0f, 1.0f);
    pNear /= pNear.w;
    pFar /= pFar.w;

    origin = glm::vec3(pNear);
    dir = glm::normalize(glm::vec3(pFar - pNear));
    return true;
}

int Application::pickObject(const glm::vec3& origin, const glm::vec3& dir) const {
    int best = -1;
    float bestDist = Math::INF;

    for (int i = 0; i < static_cast<int>(sceneObjects.size()); ++i) {
        const auto& o = sceneObjects[i];
        if (o->meshIndex < 0 || o->meshIndex >= static_cast<int>(availableMeshes.size())) continue;
        const Mesh& mesh = *availableMeshes[o->meshIndex];

        // le rayon passe dans le repère de l'objet, où sa boîte est alignée sur les axes
        const glm::mat4 inv = glm::inverse(o->getModelMatrix());
        const glm::vec3 localOrigin = glm::vec3(inv * glm::vec4(origin, 1.0f));
        const glm::vec3 localDir = glm::vec3(inv * glm::vec4(dir, 0.0f));       // non normalisé : voir plus bas

        // localDir n'étant pas renormalisé, t désigne le même point qu'en monde :
        // c'est directement la distance depuis la caméra, quelle que soit l'échelle
        float t;
        if (!rayBox(localOrigin, localDir, mesh.getBoundsMin(), mesh.getBoundsMax(), t)) continue;
        if (t >= bestDist) continue;    // même sa boîte est derrière un objet déjà touché
        
        const auto& verts = mesh.getVerticesCPU();
        const auto& idx = mesh.getIndicesCPU();
        if (idx.empty()) {      // pas de géométrie en mémoire : la boîte suffira
            bestDist = t;
            best = i;
            continue;
        }

        // précision : le triangle touché le plus proche
        for (size_t k = 0; k + 2 < idx.size(); k += 3) {
            float tt;
            if (rayTriangle(localOrigin, localDir, verts[idx[k]].position, verts[idx[k + 1]].position, verts[idx[k + 2]].position, tt) && tt < bestDist) {
                bestDist = tt;
                best = i;
            }
        }
        // dans la boîte mais entre les triangles : aucun n'est touché, rien ne change 
    }
    return best;
}

void Application::updateViewportPick() {
    if (isPlaying || sculptEnabled || window->isCursorLocked()) return;

    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
    if (mouseNavigating()) return;      // ce clic fait un geste de navigation, pas une sélection
    if (ImGuizmo::IsOver() || ImGuizmo::IsUsing()) return;      // ce clic est pour le gizmo

    // les icônes des obvjets vides d'abord dessiné par desus la scène
    int hit = pickEmptyIcon();
    if (hit < 0) {
        glm::vec3 origin, dir;
        if (!mouseRay(origin, dir)) return;
        hit = pickObject(origin, dir);
    }

    if (hit >= 0) {
        selectObject(hit, io.KeyCtrl, false);   // Ctrl : ajoute ou retire
    } else if (!io.KeyCtrl) {
        selectedObjects.clear();    // clic dans le vide : on désélectionne
        selectedObjectIndex = -1;
    }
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

void Application::drawTerrainPanel() {
    ImGui::Begin(trWin("Terrain", "terrain").c_str());

    int sstride = terrain->getShadowStride();
    if (ImGui::SliderInt(Lang::tr("Shadow mesh stride"), &sstride, 1, 16)) {
        terrain->setShadowStride(sstride);
        commandBuffer->setTerrain(
            terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
            terrain->getIndexCount(), terrain->getUniformSet(),
            terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount()
        );
    }
    ImGui::TextDisabled(Lang::tr("Shadow triangles: %d"), terrain->getShadowIndexCount() / 3);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Brush"));
    ImGui::Checkbox(Lang::tr("Enable sculpt"), &sculptEnabled);

    ImGui::Text("%s", Lang::tr("Mode:"));
    ImGui::RadioButton(Lang::tr("Raise/Lower"), &brushMode, 0);
    ImGui::RadioButton(Lang::tr("Smooth"), &brushMode, 1);
    ImGui::RadioButton(Lang::tr("Flatten"), &brushMode, 2);

    ImGui::DragFloat(Lang::tr("Radius (units)"), &brushRadius, 0.1f, 0.1f, 200.0f);
    ImGui::DragFloat(Lang::tr("Strength"), &brushStrength, 0.1f, 0.1f, 100.0f);

    if (brushMode == 0)
        ImGui::TextDisabled("%s", Lang::tr("LMB: raise  |  RMB: lower"));
    else if (brushMode == 1)
        ImGui::TextDisabled("%s", Lang::tr("LMB: smooth"));
    else
        ImGui::TextDisabled("%s", Lang::tr("LMB: flatten (height of the first clicked point)"));
    ImGui::TextDisabled("%s", Lang::tr("Wheel: adjust radius"));

    ImGui::Separator();

    if (ImGui::Checkbox(Lang::tr("Show ground"), &terrainVisible)) {
        commandBuffer->setTerrainVisible(terrainVisible);
    }
    ImGui::Separator();

    ImGui::Text("%s", Lang::tr("Size (world units)"));
    ImGui::DragFloat(Lang::tr("Width (X)"), &terrainSizeX, 1.0f, 1.0f, 10000.0f);
    ImGui::DragFloat(Lang::tr("Depth (Y)"), &terrainSizeY, 1.0f, 1.0f, 10000.0f);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Resolution (vertices per axis)"));
    ImGui::DragInt(Lang::tr("Vertices X"), &terrainResX, 1.0f, 2, 1024);
    ImGui::DragInt(Lang::tr("Vertices Y"), &terrainResY, 1.0f, 2, 1024);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Texture"));
    if (ImGui::DragFloat(Lang::tr("Tiling (units)"), &terrainUvTiling, 0.1f, 0.1f, 200.0f)) {
        terrain->setUvTiling(terrainUvTiling);
    }

    if (ImGui::Button(Lang::tr("Checker"))) {
        commandBuffer->setTerrainRenderMode(RenderMode::TerrainChecker);
    }

    ImGui::Spacing();
    if (ImGui::Button(Lang::tr("Regenerate terrain"))) {
        terrain->rebuild(terrainResX, terrainResY, terrainSizeX, terrainSizeY);
        commandBuffer->setTerrain(
        terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
        terrain->getIndexCount(), terrain->getUniformSet(),terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount());
    }

    ImGui::TextDisabled(Lang::tr("%d x %d vertices, %d triangles"),
        terrain->getResX(), terrain->getResY(), terrain->getIndexCount() / 3);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Procedural generation (noise)"));
    ImGui::DragFloat(Lang::tr("Amplitude"),   &noiseParams.amplitude,   0.1f,  0.0f, 500.0f);
    ImGui::DragFloat(Lang::tr("Scale"),       &noiseParams.scale,       0.5f,  1.0f, 1000.0f);
    ImGui::DragInt  ("Octaves",               &noiseParams.octaves,     1,     1,    8);
    ImGui::DragFloat(Lang::tr("Persistence"), &noiseParams.persistence, 0.01f, 0.0f, 1.0f);
    ImGui::DragFloat(Lang::tr("Lacunarity"),  &noiseParams.lacunarity,  0.01f, 1.0f, 4.0f);
    ImGui::DragInt  ("Seed",                  &noiseParams.seed);

    if (ImGui::Button(Lang::tr("Random seed"))) {
        noiseParams.seed = rand();
        bool prevAdd = noiseParams.add;
        noiseParams.add = false;
        terrain->generateNoise(noiseParams);
        noiseParams.add = prevAdd;
    }

    if (ImGui::Button(Lang::tr("Randomize all"))) {
        // Helper : réel aléatoire entre a et b.
        auto rnd = [](float a, float b) {
            return a + (b - a) * (rand() / (float)RAND_MAX);
        };
        noiseParams.seed        = rand();
        noiseParams.amplitude   = rnd(5.0f, 40.0f);
        noiseParams.scale       = rnd(15.0f, 120.0f);
        noiseParams.octaves     = 3 + rand() % 4;      // 3 à 6
        noiseParams.persistence = rnd(0.35f, 0.65f);
        noiseParams.lacunarity  = rnd(1.8f, 2.5f);

        bool prevAdd = noiseParams.add;
        noiseParams.add = false;                       // toujours un terrain frais
        terrain->generateNoise(noiseParams);
        noiseParams.add = prevAdd;
    }

    ImGui::Checkbox (Lang::tr("Add to the current terrain"), &noiseParams.add);

    if (ImGui::Button(Lang::tr("Generate terrain (noise)"))) {
        terrain->generateNoise(noiseParams);
    }

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Imported heightmap"));
    ImGui::DragFloat(Lang::tr("Min altitude"), &heightmapMin, 0.1f, -500.0f, 500.0f);
    ImGui::DragFloat(Lang::tr("Max altitude"), &heightmapMax, 0.1f, -500.0f, 500.0f);
    if (ImGui::Button(Lang::tr("Import a heightmap..."))) {
        IGFD::FileDialogConfig config; config.path = ".";
        ImGuiFileDialog::Instance()->OpenDialog("LoadHeightmapDlg",
            Lang::tr("Choose a heightmap (greyscale image)"), ".png,.jpg,.jpeg,.tga,.bmp", config);
    }
    ImGui::TextDisabled("%s", Lang::tr("The heightfield is replaced. Ctrl+Z to undo."));

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Auto texturing (altitude / slope)"));
    if (ImGui::Button(Lang::tr("Enable (auto)"))) {
        commandBuffer->setTerrainRenderMode(RenderMode::TerrainLayers);
    }
    bool changed = false;
    changed |= ImGui::DragFloat(Lang::tr("Layer 1 up to"), &terrainLayers.x, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Layer 2 up to"), &terrainLayers.y, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Layer 3 up to"), &terrainLayers.z, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Slope threshold"),   &terrainLayers.w, 0.01f, 0.0f, 1.0f);
    if (changed) commandBuffer->setTerrainLayers(terrainLayers);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Ground materials (4 layers)"));
    const char* layerNames[4] = { "Layer 0 (low)", "Layer 1", "Layer 2 (slopes)", "Layer 3 (peaks)" };

    for (int i = 0; i < 4; ++i) {
        ImGui::PushID(i);
        int layerMatIdx = terrain->layerMaterial[i];
        std::string current = (layerMatIdx >= 0 && layerMatIdx < static_cast<int>(materials.size()))
            ? materials[layerMatIdx]->getName() : std::string(Lang::tr("(default)"));

        if (ImGui::BeginCombo(Lang::tr(layerNames[i]), current.c_str())) {
            if (ImGui::Selectable(Lang::tr("(default)"), layerMatIdx < 0)) {
                pushUndo();
                terrain->layerMaterial[i] = -1;
            }
            for (size_t k = 0; k < materials.size(); ++k) {
                bool sel = (layerMatIdx == static_cast<int>(k));
                if (ImGui::Selectable(materials[k]->getName().c_str(), sel)) {
                    pushUndo();
                    terrain->layerMaterial[i] = static_cast<int>(k);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    if (ImGui::SliderFloat(Lang::tr("Blend width"), &terrainRoughness, 0.05f, 10.0f)) {
        commandBuffer->setTerrainMaterial(terrainMetallic, terrainRoughness);
    }
    if (ImGui::IsItemActivated()) pushUndo();
    ImGui::End();
}

void Application::updateBrush() {
    brushActive = false;

    if (isPlaying) return;

    if (!terrainVisible) return;
    if (!sculptEnabled) return;
    if (window->isCursorLocked()) return;
    if (ImGuizmo::IsUsing()) return;

    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse) return;
    if (!ImGui::IsMousePosValid()) return;

    float width = io.DisplaySize.x;
    float height = io.DisplaySize.y;
    if (width <= 0.0f || height <= 0.0f) return;

    if (io.MouseWheel != 0.0f) {
        brushRadius += io.MouseWheel;
        if (brushRadius < 0.1f)   brushRadius = 0.1f;
        if (brushRadius > 200.0f) brushRadius = 200.0f;
    }

    glm::vec3 rayOrigin, rayDir;
    if (!mouseRay(rayOrigin, rayDir)) return;
    glm::mat4 view = camera->getViewMatrix();   // encore utilisé pour dessiner le cercle du pinceau

    // Terrain transformé : on passe le rayon en espace LOCAL du terrain.
    glm::mat4 terrainModel = terrain->getModelMatrix();
    glm::mat4 invM = glm::inverse(terrainModel);
    glm::vec3 localRayOrigin = glm::vec3(invM * glm::vec4(rayOrigin, 1.0f));
    glm::vec3 localRayDir = glm::normalize(glm::vec3(invM * glm::vec4(rayDir, 0.0f)));

    glm::vec3 hit;   // espace LOCAL
    if (!terrain->raycast(localRayOrigin, localRayDir, hit)) return;

    brushHitPos = hit;
    brushActive = true;

    // un geste de navigation (Alt + clic avec la souris émulée...) n'est pas un coup de pinceau
    const bool navigating = mouseNavigating();
    if (!navigating && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                        ImGui::IsMouseClicked(ImGuiMouseButton_Right))) pushUndo();

    if (sculptEnabled && !navigating) {    
        float amount = brushStrength * io.DeltaTime;

        if (brushMode == 0) {
            float dir = 0.0f;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))  dir += 1.0f;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) dir -= 1.0f;
            if (dir != 0.0f)
                terrain->sculpt(brushHitPos, brushRadius, dir * amount);
        }
        else if (brushMode == 1) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                terrain->smooth(brushHitPos, brushRadius, amount);
        }
        else if (brushMode == 2) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                flattenTarget = terrain->heightAtWorld(brushHitPos.x, brushHitPos.y);
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                terrain->flatten(brushHitPos, brushRadius, amount, flattenTarget);
        }
    }

    // Anneau : cercle LOCAL drapé, reprojeté via la matrice du terrain (M).
    constexpr int nbSegments = 48;      // cercle assez rond sans coûter cher
    constexpr float RING_LIFT = 0.02f;  // décollé du sol (unités monde) pour ne pas s'y enfoncer
    ImVec2 pts[nbSegments];
    bool ok = true;
    for (int i = 0; i < nbSegments; ++i) {
        float a = (float)i / nbSegments * Math::TWO_PI;
        glm::vec3 wp = hit + glm::vec3(std::cos(a) * brushRadius,
            std::sin(a) * brushRadius, 0.0f);
        wp.z = terrain->heightAtWorld(wp.x, wp.y) + RING_LIFT;

        glm::vec4 clip = projectionMatrix * view * terrainModel * glm::vec4(wp, 1.0f);
        if (!clipToScreen(clip, width, height, pts[i])) { ok = false; break; }
    }
    if (ok) {
        ImGui::GetBackgroundDrawList()->AddPolyline(
            pts, nbSegments, palette().brush, ImDrawFlags_Closed, 2.0f);
    }
}

void Application::drawAxisGizmo() {
    if (!showAxisGizmo || !viewportVisible) return;

    constexpr float size            = 55.0f;    // rayon du widget (pixels)
    constexpr float MARGIN          = 25.0f;    // écart avec les bords de la vue (pixels)
    constexpr float LINE_WIDTH      = 3.0f;     // épaisseur des axes (pixels)
    constexpr float TIP_RADIUS      = 9.0f;     // boudt d'un axe positif, avec sa lettre (pixels)
    constexpr float BACK_RADIUS     = 7.0f;     // bout d'un axe négatif, sans lettre (pixels)
    constexpr float BACK_OUTLINE    = 2.0f;     // contour coloré du bout négatif (pixels)

    // coin haut-droit de la vue 3D, et non de la fenêtre : il suit la taille des panneaux
    const ImVec2 center(viewportPos.x + viewportSize.x - size - MARGIN, viewportPos.y + size + MARGIN);

    glm::mat3 viewRot(camera->getViewMatrix());   // rotation monde -> vue

    struct Axis { glm::vec3 dir; ImU32 col; const char* name; };
    const Axis axes[3] = {
        { glm::vec3(1,0,0), palette().axisX, "X" },
        { glm::vec3(0,1,0), palette().axisY, "Y" },
        { glm::vec3(0,0,1), palette().axisZ, "Z" },
    };

    struct Tip { ImVec2 p; float depth; ImU32 col; const char* name; bool positive; };
    Tip tips[6];
    for (int i = 0; i < 3; ++i) {
        glm::vec3 axisView = viewRot * axes[i].dir;
        for (int j = 0; j < 2; ++j) {
            float sign = (j == 0) ? 1.0f : -1.0f;
            glm::vec3 axisDir = axisView * sign;
            Tip& t = tips[i * 2 + j];
            t.p = ImVec2(center.x + axisDir.x * size, center.y - axisDir.y * size); // écran : y vers le bas
            t.depth = axisDir.z;  // vue : +z = vers la caméra
            t.col = axes[i].col;
            t.name = axes[i].name;
            t.positive = (j == 0);
        }
    }

    // Du plus lointain au plus proche, pour que les axes se recouvrent correctement.
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 6; ++j)
            if (tips[j].depth < tips[i].depth) std::swap(tips[i], tips[j]);

    // derrière les fenêtres : une fenêtre flottante posée dessus le cache, et non l'inverse
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (int i = 0; i < 6; ++i) {
        const Tip& t = tips[i];
        if (t.positive) {
            dl->AddLine(center, t.p, t.col, LINE_WIDTH);
            dl->AddCircleFilled(t.p, TIP_RADIUS, t.col);
            ImVec2 textSize = ImGui::CalcTextSize(t.name);
            dl->AddText(ImVec2(t.p.x - textSize.x * 0.5f, t.p.y - textSize.y * 0.5f),
                IM_COL32(20, 20, 20, 255), t.name);
        } else {
            dl->AddCircleFilled(t.p, BACK_RADIUS, IM_COL32(35, 35, 35, 190));
            dl->AddCircle(t.p, BACK_RADIUS, t.col, 0, BACK_OUTLINE);
        }
    }
}

int Application::activeGestureButton(const MouseGesture& g) const {
    const int held = InputMap::heldMods(window->getHandle());
    const int button = editorNav.buttonFor(g, held);
    if (button < 0 || glfwGetMouseButton(window->getHandle(), button) != GLFW_PRESS) return -1;
    // en sculpture, le clic droit seul creuse le terrain
    if (sculptEnabled && button == GLFW_MOUSE_BUTTON_RIGHT && held == 0) return -1;
    // le clic gauche sur le gizmo le manipule
    if (button == GLFW_MOUSE_BUTTON_LEFT && (ImGuizmo::IsOver() || ImGuizmo::IsUsing())) return -1;
    return button;
}

bool Application::mouseNavigating() const {
    for (const MouseGesture* g : { &editorNav.orbit, &editorNav.orbitAlt, &editorNav.pan, &editorNav.zoom, &editorNav.fly }) {
        if (activeGestureButton(*g) >= 0) return true;
    }
    return false;
}

void Application::updateFlyGesture() {
    if (flyButton < 0) {
        // départ : curseur libre, pas en vole ni en Play
        // et un clic commencé dans la vue, pas sur un panneau
        if (window->isCursorLocked() || isPlaying || ImGui::GetIO().WantCaptureMouse) return;
        const int button = activeGestureButton(editorNav.fly);
        if (button < 0) return;
        flyButton = button;
        window->setCursorLocked(true);
    } else if (glfwGetMouseButton(window->getHandle(), flyButton) != GLFW_PRESS) {
        // fin : le bouton qui a lancé vol est relaché 
        flyButton = -1;
        window->setCursorLocked(false);
    }
}

void Application::updateEditorCamera(float dx, float dy, float wheel, float wheelX) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse) return;
    if (isPlaying) return;

    // Axes de la caméra lus dans la matrice de vue (indépendant de la convention).
    glm::mat4 varViewMtrx = camera->getViewMatrix();
    glm::vec3 right   =  glm::vec3(varViewMtrx[0][0], varViewMtrx[1][0], varViewMtrx[2][0]);
    glm::vec3 upVec   =  glm::vec3(varViewMtrx[0][1], varViewMtrx[1][1], varViewMtrx[2][1]);
    glm::vec3 forward = -glm::vec3(varViewMtrx[0][2], varViewMtrx[1][2], varViewMtrx[2][2]);

    // les trois gestes de navigation, partagés par la souris et le pavé tactile
    auto orbit = [&](float dYaw, float dPitch) {
        const float yaw   = camera->getYaw() - dYaw;
        const float pitch = glm::clamp(camera->getPitch() - dPitch, -Camera::PITCH_LIMIT, Camera::PITCH_LIMIT);
        camera->setState(camera->getPosition(), yaw, pitch);            // 1) on oriente
        glm::mat4 varViewMtrx2 = camera->getViewMatrix();
        glm::vec3 forward2 = -glm::vec3(varViewMtrx2[0][2], varViewMtrx2[1][2], varViewMtrx2[2][2]);
        camera->setState(orbitTarget - forward2 * orbitDistance, yaw, pitch); // 2) on repositionne
    };
    auto pan = [&](float px, float py) {                                // en pixels (ou équivalent)
        const float k = orbitDistance * editorNav.panPerPixel;
        const glm::vec3 offset = (-right * px + upVec * py) * k;
        orbitTarget += offset;
        camera->setState(camera->getPosition() + offset, camera->getYaw(), camera->getPitch());
    };
    auto zoom = [&](float steps) {                                      // > 0 = rapprocher
        // chaque cran garde (100 - zommPercent) % de la distance : 10 % -> x0.9 par cran.
        // Multiplier (plutôt que retirer des mètres) donne la même sensation de près comme de loin
        const float keep = 1.0f - editorNav.zoomPercent / 100.0f;
        orbitDistance = glm::clamp(orbitDistance * std::pow(keep, steps),
                                   EditorNavigation::MIN_DISTANCE, EditorNavigation::MAX_DISTANCE);
        camera->setState(orbitTarget - forward * orbitDistance, camera->getYaw(), camera->getPitch());
    };

    // --- Glisser : les gestes de Paramètres -> Navigation ---
    if (dx != 0.0f || dy != 0.0f) {
        if (activeGestureButton(editorNav.pan) >= 0) {
            pan(dx, dy);
            return;
        }
        if (activeGestureButton(editorNav.zoom) >= 0) {
            zoom(-dy * editorNav.dragZoomPerPixel);
            return;
        }
        if (activeGestureButton(editorNav.orbit) >= 0 || activeGestureButton(editorNav.orbitAlt) >= 0) {
            orbit(dx * editorNav.orbitDegPerPixel, dy * editorNav.orbitDegPerPixel);
            return;
        }
    }

    // --- Pavé tactile : deux doigts (le défilement), hors sculpt où il règle le pinceau ---
    if (trackpadMode && !sculptEnabled && (wheel != 0.0f || wheelX != 0.0f)) {
        if (io.KeyCtrl) zoom(wheel);                      // les pincements arrivent souvent ainsi
        else if (io.KeyShift) pan(-wheelX * editorNav.trackpadPanPixels, -wheel * editorNav.trackpadPanPixels);
        else orbit(-wheelX * editorNav.trackpadOrbitDeg, -wheel * editorNav.trackpadOrbitDeg);
        return;
    }

    // --- Zoom : molette (sauf en mode sculpt, où elle règle le pinceau) ---
    if (wheel != 0.0f && !sculptEnabled) zoom(wheel);

    // --- L'orbite suit la sélection (recalée seulement quand elle CHANGE) ---
    if (orbitAroundSelection) {
        int cur = terrainSelected ? -2 : selectedObjectIndex;
        if (cur != lastOrbitSelection) {
            lastOrbitSelection = cur;
            if (selectedObjectIndex >= 0 && selectedObjectIndex < static_cast<int>(sceneObjects.size()))
                orbitTarget = sceneObjects[selectedObjectIndex]->position;
            else if (terrainSelected)
                orbitTarget = terrain->position;
        }
    }

    // --- F ou pavé numérique "." : centrer sur la sélection ---
    if (input.wasPressed(ACTION_FOCUS_SELECTION) && !io.WantTextInput&& !capturingKey()) {
        if (terrainSelected) {
            orbitTarget = terrain->position;
        } else if (selectedObjectIndex >= 0 &&
            selectedObjectIndex < static_cast<int>(sceneObjects.size())) {
            orbitTarget = sceneObjects[selectedObjectIndex]->position;
        }
        camera->setState(orbitTarget - forward * orbitDistance,
            camera->getYaw(), camera->getPitch());
    }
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

/*
place la caméra à distance du centre, en le regardant
on lit l'axe avant dans la matrice de vue
*/
void Application::frameOrbit(const glm::vec3& center, float distance, float yaw, float pitch) {
    orbitTarget = center;
    orbitDistance = distance;

    camera->setState(center, yaw, pitch);
    glm::mat4 varViewMtrx = camera->getViewMatrix();
    glm::vec3 varForward = -glm::vec3(varViewMtrx[0][2], varViewMtrx[1][2], varViewMtrx[2][2]);
    camera->setState(center - varForward * distance, yaw, pitch);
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

bool Application::gameCameraActive() const {
    return isPlaying && gameCamera.mode != GameCamera::Mode::Editor && indexOfObject(gameCamera.targetId) >=0;
}

// l'oreille : sur la caméra, ou sur la cible suivie si la scène le damande. On prend le même point
// que la caméra vise (la tête, à gameCamera.height) ; à la première personne, c'est la caméra elle-même
glm::vec3 Application::listenerPosition() const {
    if (gameCameraActive() && gameCamera.listenFromTarget) {
        const auto& target = sceneObjects[indexOfObject(gameCamera.targetId)];
        return target->position + glm::vec3(0.0f, 0.0f, gameCamera.height);
    }
    return camera->getPosition();
}

void Application::updateGameCamera(float dt) {
    // la cible n'est cachée qu'à la première personne : on repart de zéro à chaque image
    for (auto& o : sceneObjects) o->hiddenInView = false;
    if (!gameCameraActive()) return;
    const auto& target = sceneObjects[indexOfObject(gameCamera.targetId)];

    // --- regarder autour : la souris, puis les actions look_* (flèches, stick droit) ---
    const float ySign = gameCamera.invertY ? -1.0f : 1.0f;
    gameCamYaw   -= lookDelta.x * gameCamera.mouseSensitivity;          // souris à droite : on tourne à droite
    gameCamPitch += lookDelta.y * gameCamera.mouseSensitivity * ySign;  // souris en haut : on regarde en haut
    lookDelta = glm::vec2(0.0f);

    const int l = gameInput.find("look_left"), r = gameInput.find("look_right");
    const int u = gameInput.find("look_up"), d = gameInput.find("look_down");
    float sx = 0.0f, sy = 0.0f;
    if (l >= 0 && r >= 0 && u >= 0 && d >= 0) {
        sx = gameInput.value(r) - gameInput.value(l);
        sy = gameInput.value(u) - gameInput.value(d);
    }

    gameCamYaw   -= sx * gameCamera.stickSpeed * dt;
    gameCamPitch += sy * gameCamera.stickSpeed * dt * ySign;

    const bool firstPerson = gameCamera.mode == GameCamera::Mode::FirstPerson;
    if (gameCamera.mode == GameCamera::Mode::TopDown) gameCamPitch = gameCamera.pitch;   // vue de dessus : angle fixe
    // à la première personne, on peut regarder ses pieds ; derrière le personnage, non
    gameCamPitch = firstPerson 
        ? glm::clamp(gameCamPitch, -GameCamera::FIRST_PERSON_PITCH_LIMIT, GameCamera::FIRST_PERSON_PITCH_LIMIT)
        : glm::clamp(gameCamPitch, GameCamera::THIRD_PERSON_PITCH_MIN, GameCamera::THIRD_PERSON_PITCH_MAX);

    const glm::vec3 pivot = target->position + glm::vec3(0.0f, 0.0f, gameCamera.height);
    const float yaw = glm::radians(gameCamYaw), pitch = glm::radians(gameCamPitch);
    const glm::vec3 front(std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch));

    // première personne : la caméra est dans les yeux, et le corps est caché (pas son ombre)
    if (firstPerson) {
        target->hiddenInView = true;
        camera->setState(pivot, gameCamYaw, gameCamPitch);
        return;
    }

    // troisième personne et vue de dessus : la caméra recule depuis le point visé,
    // dans la direction opposée à son regard. Un obstacle sur le trajet la ramène devant lui.
    float wanted = gameCamera.distance;
    const PhysicsWorld::RayHit hit = physics.raycast(pivot, -front, gameCamera.distance + GameCamera::WALL_MARGIN, target->id);
    if (hit.hit) wanted = std::max(hit.distance - GameCamera::WALL_MARGIN, GameCamera::MIN_DISTANCE);

    // se rapprocher : tout de suite (sinon on verrait à travers le mur) ; s'éloigner : en douceur
    if (wanted < gameCamDist) gameCamDist = wanted;
    else gameCamDist += (wanted - gameCamDist) * std::min(1.0f, GameCamera::RETURN_SPEED * dt);

    camera->setState(pivot - front * gameCamDist, gameCamYaw, gameCamPitch);
}