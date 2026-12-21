#include <engine/core/Application.hpp>
#include <engine/core/MathUtils.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <ImGuizmo.h>
#include <imgui.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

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

namespace {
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