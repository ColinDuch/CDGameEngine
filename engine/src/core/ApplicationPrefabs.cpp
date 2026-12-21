#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>

#include <engine/scene/SceneSerializer.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <string>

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