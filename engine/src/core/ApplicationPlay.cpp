#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>

#include <engine/script/ScriptEngine.hpp>

#include <imgui.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <string>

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
    saveAllScripts();       // sauvegarde les scripts non enregistré 
    // Instantané de l'état d'édition, pour pouvoir tout restaurer au Stop.
    playObjectCount = sceneObjects.size();  // ce qui sera créé pendant le Play viendra après 
    playNextObjectId = nextObjectId;
    playSnapshot.clear();
    for (const auto& obj : sceneObjects) {
        playSnapshot.push_back({ obj->position, obj->orientation, obj->scale,
                                 obj->animClip, obj->animTime, obj->animSpeed, obj->animLoop, obj->animPlaying });
    }
    terrainSnapshot = { terrain->position, terrain->orientation, terrain->scale };

    playCameraPos   = camera->getPosition();
    playCameraYaw   = camera->getYaw();
    playCameraPitch = camera->getPitch();

    sculptEnabled = false;      // pas d'outils d'édition pendant le jeu
    clearSelection();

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
        scripts->callStart();
    }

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
        sceneObjects[i]->playClip(playSnapshot[i].animClip, 0.0f);
        sceneObjects[i]->animTime    = playSnapshot[i].animTime;
        sceneObjects[i]->animSpeed   = playSnapshot[i].animSpeed;
        sceneObjects[i]->animLoop    = playSnapshot[i].animLoop;
        sceneObjects[i]->animPlaying = playSnapshot[i].animPlaying;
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
        scripts->callUpdate(deltaTime);
    }
}