#include <engine/core/Application.hpp>

#include <ImGuizmo.h>
#include <imgui.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

void Application::updateCamera(float deltaTime) {
    // Échap : tout désélectionner. Placé ICI et pas dans updateEditorCamera,
    // sinon les gardes (souris sur un panneau, mode jeu, caméra libre) le bloqueraient.
    if (input.wasPressed(ACTION_DESELECT) && !ImGui::GetIO().WantTextInput && ! settingsOpen && !capturingKey()
        && editorMode != EditorMode::Script) {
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