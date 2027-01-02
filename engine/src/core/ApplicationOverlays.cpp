#include <engine/core/Application.hpp>
#include <engine/core/MathUtils.hpp>
#include <engine/core/UiHelpers.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <imgui.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

namespace{
    // icone obj vide en px meme taille tout le temps 
    constexpr float EMPTY_ICON_RADIUS = 20.0f;
    // Zone ou le clic la sélectionne 
    constexpr float EMPTY_ICON_PICK_RADIUS = 22.0f;

    // icone par défaut  des obj vides = pack de Kenney
    // img blanches 
    constexpr const char* EMPTY_ICON_FILE   = "assets/icons/kenney_game-icons/PNG/White/2x/plus.png";
    constexpr const char* SOUND_ICON_FILE   = "assets/icons/kenney_game-icons/PNG/White/2x/audioOn.png";
    constexpr const char* MISSING_ICON_FILE = "assets/icons/kenney_game-icons/PNG/White/2x/warning.png";
    constexpr const char* LIGHT_ICON_FILE   = "assets/icons/kenney_game-icons/PNG/White/2x/star.png";
    constexpr const char* ENGINE_ICON_DIR   = "assets/icons/kenney_game-icons/PNG/White/2x";
}

/*
formes de collision en fil de fer, dessinées par-dessus la scène
elles sont déduites des objets eux-mêmes : en play, les objets physiques suivent la physique,
donc on voit exactement les boîtes simulées
*/

// la portée des sources sonores des objets sélectionnés : deux sphères en fil de fer (trois grands
// cercles chacune). Jaune = distance min, plein volume jusque-là ; bleu = distance max, le son ne baisse plus
void Application::drawRanges() {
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
        if (!o.active) continue;
        const glm::vec3 center(o.getModelMatrix()[3]);      // position monde, enfant compris
        if (!o.sound.empty()) {
            sphere(center, o.sound.options.minDistance, minColor, MIN_THICKNESS);
            sphere(center, o.sound.options.maxDistance, maxColor, MAX_THICKNESS);
        }
        // source de lumière : une sphère de sa couleur, c'est la ou s'arrêtera la lumière
        if (!o.light.empty()) {
            const ImU32 color = ImGui::ColorConvertFloat4ToU32(ImVec4(o.light.color.r, o.light.color.g, o.light.color.b, 0.7f));
            // 0.7 pour rendre les cercles un peu transparents 
            sphere(center, o.light.range, color, MAX_THICKNESS);
        }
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

    glm::vec3 d = Math::safeNormalize(lightDirection, Math::DOWN);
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
    if (o.isMissing()) return MISSING_ICON_FILE;    // l'erreur passe avant l'icône choisie 
    if (!o.iconPath.empty()) return o.iconPath;     // 1. choisie dans l'inspecteur
    if (!o.light.empty()) return LIGHT_ICON_FILE;   // 2. la lumière 
    return o.sound.empty() ? EMPTY_ICON_FILE : SOUND_ICON_FILE; // 3. un son ou 4. +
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
        if (i == selectedObjectIndex) color = basePalette().selectionActive;
        else if (isSelected(i))       color = basePalette().selectionOther;
        else if (o.isMissing())       color = basePalette().textError;
        // une lampe allumée à la couleur choisie 
        else if (!o.light.empty() && o.light.on) {
            color = ImGui::ColorConvertFloat4ToU32(ImVec4(o.light.color.r, o.light.color.g, o.light.color.b, 1.0f));
        }
        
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