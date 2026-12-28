#include <engine/core/Application.hpp>
#include <engine/core/TestReport.hpp>

#include <glm/glm.hpp>

#include <cmath>
#include <exception>
#include <filesystem>
#include <string>

/*
Les tests auto : ./run.sh --test (sur linux)
Chaque scénario fait ce qu'on ferait à la mano dans l'éditeur, puis vérifie.
Tout se passe dans un dossier temporaire : les vrais proket ne sont jamais touchés
*/
namespace {
    // Les nb passent par du text dans scene.json : on accepte  un écart minuscule
    bool isClose(float a, float b) { return std::abs(a - b) < 0.001f; }
    bool isClose(const glm::vec3& a, const glm::vec3& b) { return glm::length(a - b) < 0.001f; }
}

int Application::runTests() {
    namespace fs = std::filesystem;
    testing = true;     // les préférences ne sont plus écrites 
    glfwHideWindow(window->getHandle());

    const fs::path root = fs::temp_directory_path() / "CDGameEngineTests";
    std::error_code ec;
    fs::remove_all(root, ec);   // les restes de la dernière fois
    fs::create_directories(root);

    TestReport report;
    // un scénario qui plante ne doit pas empêcher les autres 
    const auto run = [&](void (Application::*test)(TestReport&, const std::string&), const char* folder) {
        try {
            (this->*test)(report, (root / folder).string());
        } catch (const std::exception& e) {
            report.check(false, std::string("erreur : ") + e.what());
        }
    };
    run(&Application::testNewProject,       "nouveau");
    run(&Application::testSaveAndOpen,      "rouvrir");
    run(&Application::testMissingModel,     "modele");

    fs::remove_all(root, ec);
    return report.print();
}

void Application::testNewProject(TestReport& report, const std::string& dir) {
    report.scenario("Nouveau projet");
    // on salit tout d'abord : rien de tout ça ne doit rester
    createMaterial("Ancien");
    lightIntensity = 0.1f;
    selectedObjects = { 0 };
    selectedObjectIndex = 0;

    createProject(dir);
    report.check(currentProjectDir == dir, "le nouveau projet est ouvert");
    report.check(sceneObjects.size() == 1, "un seul objet, le cube");
    report.check(materials.empty(), "aucun matériau");
    report.check(isClose(lightIntensity, 1.0f), "la lumière est celle par défaut");
    report.check(selectedObjects.empty() && selectedObjectIndex == -1, "rien n'est sélectionné");
}

void Application::testSaveAndOpen(TestReport& report, const std::string& dir) {
    report.scenario("Enregistrer puis rouvrir");
    createProject(dir);
    sceneObjects[0]->name = "Caisse";
    sceneObjects[0]->position = glm::vec3(1.5f, -2.0f, 3.25f);
    sceneObjects[0]->bodyType = SceneObject::BodyType::Dynamic;
    lightIntensity = 0.25f;
    materials[createMaterial("Rouille")]->params().roughness = 0.8f;
    report.check(saveProject(), "l'enregistrement marche");

    openProject(dir);
    if (!report.check(sceneObjects.size() == 1, "un seul objet")) return;
    report.check(sceneObjects[0]->name == "Caisse", "le nom est gardé");
    report.check(isClose(sceneObjects[0]->position, glm::vec3(1.5f, -2.0f, 3.25f)), "la position est gardée");
    report.check(sceneObjects[0]->bodyType == SceneObject::BodyType::Dynamic, "la physique est gardée");
    report.check(isClose(lightIntensity, 0.25f), "la lumière est gardée");
    if (!report.check(materials.size() == 1, "un seul matériau")) return;
    report.check(isClose(materials[0]->params().roughness, 0.8f), "la rugosité est gardée");
}

void Application::testMissingModel(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Modèle introuvable");
    createProject(dir);
    const fs::path source = fs::path(dir) / "cone_test.fbx";
    fs::copy_file("assets/models/Primitive_Cone.fbx", source);
    importObjModel(source.string());
    // si l'import a raté, le dernier objet est le cube : on ne doit pas toucher à son fichier, il est au moteur
    if (!report.check(sceneObjects.size() == 2, "le modèle est importé")) return;
    sceneObjects.back()->position = glm::vec3(3.0f, 4.0f, 5.0f);
    saveProject();

    // on cache son fichier
    const fs::path model = sceneObjects.back()->getMesh()->getModelPath();
    const fs::path hidden = model.string() + ".cache";
    fs::rename(model, hidden);
    openProject(dir);
    if (!report.check(sceneObjects.size() == 2, "l'objet est toujours dans la scène")) return;
    report.check(sceneObjects.back()->isMissing(), "il est signalé comme introuvable");
    saveProject();

    // et on le remet
    fs::rename(hidden, model);
    openProject(dir);
    if (!report.check(sceneObjects.size() == 2, "il a survécu à la sauvegarde")) return;
    report.check(!sceneObjects.back()->isMissing(), "il est revenu avec son fichier");
    report.check(isClose(sceneObjects.back()->position, glm::vec3(3.0f, 4.0f, 5.0f)), "il est à sa place");
}