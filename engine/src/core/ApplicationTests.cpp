#include <engine/core/Application.hpp>
#include <engine/core/FileUtils.hpp>
#include <engine/core/ScriptTab.hpp>
#include <engine/core/TestReport.hpp>

#include <engine/renderer/TextureCache.hpp>

#include <glm/glm.hpp>

#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

/*
Les tests auto : ./run.sh --test (sur linux)
Chaque scénario fait ce qu'on ferait à la mano dans l'éditeur, puis vérifie.
Tout se passe dans un dossier temporaire : les vrais proket ne sont jamais touchés
*/
namespace {
    // Les nb passent par du text dans scene.json : on accepte  un écart minuscule
    bool isClose(float a, float b) { return std::abs(a - b) < 0.001f; }
    bool isClose(const glm::vec3& a, const glm::vec3& b) { return glm::length(a - b) < 0.001f; }

    // cache un fichier en le renommant, comme s'il avait disparu ; renvoie où il est passé
    std::filesystem::path hideFile(const std::filesystem::path& file) {
        const std::filesystem::path hidden = file.string() + ".cache";
        std::filesystem::rename(file, hidden);
        return hidden;
    }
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
    run(&Application::testRelinkModel,      "choisir");
    run(&Application::testAnimations,       "animations");
    run(&Application::testMissingImages,    "images");
    run(&Application::testSharedTextures,   "partage");
    run(&Application::testDamagedProject,   "abime");
    run(&Application::testSaveInPlay,       "play");
    run(&Application::testUndo,             "annuler");
    run(&Application::testPrefabs,          "prefabs");
    run(&Application::testSpecialNames,     "noms");
    run(&Application::testSpawnOnNotify,    "apparition");
    run(&Application::testManyMaterials,    "beaucoup");
    run(&Application::testSameFileNames,    "memes_noms");
    run(&Application::testModelWithFiles,   "avec_bin");
    run(&Application::testImagesNextDoor,   "voisin");
    run(&Application::testSameAnimationNames, "memes_anims");
    run(&Application::testAfterStop,        "stop");
    run(&Application::testSaveMessages,     "messages");
    run(&Application::testSelection,        "selection");
    run(&Application::testTerrain,          "terrain");
    run(&Application::testScripts,          "scripts");
    run(&Application::testCharacterBounds,  "redresse");
    run(&Application::testNearestLamps,     "proches");
    run(&Application::testThemes,           "themes");
    run(&Application::testLamps,            "lampes");
    run(&Application::testRecentProjects,   "recents");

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

void Application::testRelinkModel(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Choisir le fichier d'un modèle introuvable");
    createProject(dir);
    const fs::path source = fs::path(dir) / "cone_test.fbx";
    fs::copy_file("assets/models/Primitive_Cone.fbx", source);
    importObjModel(source.string());
    if (!report.check(sceneObjects.size() == 2, "le modèle est importé")) return;
    selectObject(1, false, false);
    duplicateSelection();
    saveProject();

    // le fichier est toujours là, mais sous un autre nom
    const fs::path model = sceneObjects[1]->getMesh()->getModelPath();
    const fs::path renamed = model.parent_path() / "autre_nom.emesh";
    fs::rename(model, renamed);
    openProject(dir);
    if (!report.check(sceneObjects.size() == 3, "les deux objets sont toujours là")) return;
    report.check(sceneObjects[1]->isMissing() && sceneObjects[2]->isMissing(), "ils sont signalés tous les deux");

    relinkModel(sceneObjects[1]->missing.modelPath, "pas_un_modele.fbx");
    report.check(sceneObjects[1]->isMissing(), "un mauvais fichier ne change rien");

    const std::string wanted = sceneObjects[1]->missing.modelPath;
    relinkModel(wanted, renamed.string());
    report.check(!sceneObjects[1]->isMissing() && !sceneObjects[2]->isMissing(), "les deux reviennent d'un coup");
    saveProject();
    openProject(dir);
    if (!report.check(sceneObjects.size() == 3, "ils sont encore là à la réouverture")) return;
    report.check(!sceneObjects[1]->isMissing() && !sceneObjects[2]->isMissing(), "avec leur modèle");
}

void Application::testAnimations(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Animations et notifies");
    createProject(dir);
    // un tout petit personnage : un triangle, deux os et une animation, « Marche »
    importObjModel("tests/personnage.gltf");
    if (!report.check(sceneObjects.size() == 2, "le personnage est importé")) return;

    // vrai si le personnage de l'objet 1 a encore tout ce qu'on lui a donné
    const auto complete = [&] {
        if (sceneObjects.size() != 2 || sceneObjects[1]->isMissing()) return false;
        const auto& clips = sceneObjects[1]->getMesh()->getClips();
        if (clips.size() != 1 || clips[0].notifies.size() != 1) return false;
        return clips[0].inPlace && clips[0].notifies[0].name == "pas"
            && isClose(clips[0].notifies[0].time, 0.5f) && sceneObjects[1]->animClip == 0;
    };
    auto& clips = sceneObjects[1]->getMesh()->getClipsMutable();
    if (!report.check(clips.size() == 1, "il a une animation")) return;
    clips[0].notifies.push_back({ 0.5f, "pas" });
    clips[0].inPlace = true;
    sceneObjects[1]->animClip = 0;
    report.check(complete(), "un notify, « sur place » et l'animation jouée");
    saveProject();
    openProject(dir);
    report.check(complete(), "tout est là à la réouverture");

    const fs::path model = fs::path(dir) / "assets" / "models" / "personnage.gltf";
    const fs::path hidden = hideFile(model);
    openProject(dir);
    saveProject();              // c'est ici qu'on perdait tout
    fs::rename(hidden, model);
    openProject(dir);
    report.check(complete(), "tout revient avec le fichier");

    const fs::path renamed = model.parent_path() / "heros.gltf";
    fs::rename(model, renamed);
    openProject(dir);
    if (!report.check(sceneObjects.size() == 2 && sceneObjects[1]->isMissing(), "le personnage est signalé")) return;
    const std::string wanted = sceneObjects[1]->missing.modelPath;
    relinkModel(wanted, renamed.string());
    report.check(complete(), "tout revient avec « Choisir le fichier », même sous un autre nom");
    saveProject();
    openProject(dir);
    report.check(complete(), "et c'est encore là à la réouverture");
}

void Application::testMissingImages(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Texture et ciel introuvables");
    createProject(dir);
    const int m = createMaterial("Herbe");
    materials[m]->setMap(MAP_ALBEDO, "assets/Materiaux/herbe.jpg");
    environment->setTexture("assets/Materiaux/sable.jpg");
    saveProject();
    openProject(dir);
    if (!report.check(materials.size() == 1, "le matériau est gardé")) return;
    report.check(materials[0]->hasMap(MAP_ALBEDO), "sa texture aussi");
    report.check(!environment->isMissing() && !environment->getPath().empty(), "le ciel aussi");

    // les copies du projet, pas les fichiers du moteur
    const fs::path folder = fs::path(dir) / "assets" / "materiaux";
    const fs::path hiddenMap = hideFile(folder / "herbe.jpg");
    const fs::path hiddenSky = hideFile(folder / "sable.jpg");
    openProject(dir);
    if (!report.check(materials.size() == 1, "le matériau reste sans sa texture")) return;
    report.check(materials[0]->isMapMissing(MAP_ALBEDO), "la texture est signalée");
    report.check(environment->isMissing(), "le ciel est signalé");
    saveProject();

    fs::rename(hiddenMap, folder / "herbe.jpg");
    fs::rename(hiddenSky, folder / "sable.jpg");
    openProject(dir);
    if (!report.check(materials.size() == 1, "le matériau a survécu à la sauvegarde")) return;
    report.check(materials[0]->hasMap(MAP_ALBEDO), "la texture revient avec son fichier");
    report.check(!environment->isMissing() && !environment->getPath().empty(), "le ciel aussi");

    createProject(dir + "_suivant");
    report.check(environment->getPath().empty(), "le ciel ne passe pas dans le projet suivant");
}

void Application::testSharedTextures(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Textures partagées");
    createProject(dir);
    const std::string image = (fs::path(dir) / "image.jpg").string();
    fs::copy_file("assets/Materiaux/herbe.jpg", image);
    const int a = createMaterial("A");
    const int b = createMaterial("B");

    const std::size_t before = TextureCache::liveCount();
    materials[a]->setMap(MAP_ALBEDO, image);
    materials[b]->setMap(MAP_ALBEDO, image);
    report.check(TextureCache::liveCount() == before + 1, "deux matériaux avec la même image la chargent une fois");
    materials[b]->setMap(MAP_ROUGHNESS, image);
    report.check(TextureCache::liveCount() == before + 2, "en couleur et en donnée, ce sont deux textures");
    materials[b]->clearMap(MAP_ROUGHNESS);
    materials[a]->clearMap(MAP_ALBEDO);
    report.check(TextureCache::liveCount() == before + 1, "effacée d'un matériau, elle reste pour l'autre");

    // l'image est modifiée dans un autre logiciel, puis choisie à nouveau
    fs::last_write_time(image, fs::last_write_time(image) + std::chrono::seconds(5));
    materials[a]->setMap(MAP_ALBEDO, image);
    report.check(TextureCache::liveCount() == before + 2, "une image modifiée est relue");
    materials[a]->clearMap(MAP_ALBEDO);
    materials[b]->clearMap(MAP_ALBEDO);
    report.check(TextureCache::liveCount() == before, "plus personne ne s'en sert : elle est libérée");
}

void Application::testDamagedProject(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Projet abîmé");
    createProject(dir);
    sceneObjects[0]->name = "Témoin";
    saveProject();

    // un scene.json coupé au milieu, comme après un plantage
    const fs::path damaged = dir + "_coupe";
    fs::create_directories(damaged);
    std::string scene;
    report.check(readTextFile(fs::path(dir) / "scene.json", scene), "scene.json se lit");
    const std::string half = scene.substr(0, scene.size() / 2);
    writeFileSafely((damaged / "scene.json").string(), half);
    openProject(damaged.string());
    report.check(currentProjectDir == dir, "on reste sur le projet ouvert");
    report.check(sceneObjects.size() == 1 && sceneObjects[0]->name == "Témoin", "avec sa scène");
    std::string after;
    readTextFile(damaged / "scene.json", after);
    report.check(after == half, "le fichier abîmé n'est pas touché");

    // sans le relief, le reste doit s'ouvrir quand même
    fs::remove(fs::path(dir) / "terrain.bin");
    openProject(dir);
    report.check(currentProjectDir == dir && sceneObjects.size() == 1, "un projet sans terrain.bin s'ouvre");
}

void Application::testSaveInPlay(TestReport& report, const std::string& dir) {
    report.scenario("Enregistrer pendant le Play");
    createProject(dir);
    const glm::vec3 before(1.0f, 2.0f, 3.0f);
    sceneObjects[0]->position = before;
    startPlay();
    report.check(isPlaying, "le jeu est lancé");
    sceneObjects[0]->position = glm::vec3(0.0f, 0.0f, -50.0f);      // il est tombé

    saveProject();
    report.check(!isPlaying, "enregistrer arrête le jeu");
    report.check(isClose(sceneObjects[0]->position, before), "l'objet est revenu à sa place");
    openProject(dir);
    report.check(sceneObjects.size() == 1 && isClose(sceneObjects[0]->position, before),
                 "c'est la scène d'avant le Play qui est écrite");
}

void Application::testUndo(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Dupliquer et annuler");
    createProject(dir);
    selectObject(0, false, false);
    duplicateSelection();
    if (!report.check(sceneObjects.size() == 2, "l'objet est dupliqué")) return;
    report.check(sceneObjects[0]->id != sceneObjects[1]->id, "la copie a son propre identifiant");
    undo();
    report.check(sceneObjects.size() == 1, "annuler retire la copie");
    redo();
    report.check(sceneObjects.size() == 2, "rétablir la remet");
    selectObject(1, false, false);
    deleteSelection();
    report.check(sceneObjects.size() == 1, "supprimer l'enlève");
    undo();
    report.check(sceneObjects.size() == 2, "annuler la rend");

    // un objet introuvable doit survivre à tout ça aussi
    const fs::path source = fs::path(dir) / "cone_test.fbx";
    fs::copy_file("assets/models/Primitive_Cone.fbx", source);
    importObjModel(source.string());
    if (!report.check(sceneObjects.size() == 3, "le modèle est importé")) return;
    saveProject();
    hideFile(sceneObjects[2]->getMesh()->getModelPath());
    openProject(dir);
    if (!report.check(sceneObjects.size() == 3, "il est introuvable, mais toujours là")) return;
    const std::string wanted = sceneObjects[2]->missing.modelPath;
    selectObject(2, false, false);
    duplicateSelection();
    if (!report.check(sceneObjects.size() == 4, "il est dupliqué")) return;
    report.check(sceneObjects[3]->missing.modelPath == wanted, "la copie sait ce qui lui manque");
    undo();
    report.check(sceneObjects.size() == 3 && sceneObjects[2]->missing.modelPath == wanted, "l'original aussi, après avoir annulé");
}

void Application::testPrefabs(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Prefabs");
    createProject(dir);
    sceneObjects[0]->bodyType = SceneObject::BodyType::Dynamic;
    report.check(createPrefab(0, "Caisse"), "le prefab est créé");
    const int index = instantiatePrefab("Caisse", glm::vec3(4.0f, 0.0f, 1.0f));
    if (!report.check(index == 1 && sceneObjects.size() == 2, "il se pose dans la scène")) return;
    report.check(isClose(sceneObjects[1]->position, glm::vec3(4.0f, 0.0f, 1.0f)), "au bon endroit");
    report.check(sceneObjects[1]->bodyType == SceneObject::BodyType::Dynamic, "avec sa physique");

    const fs::path source = fs::path(dir) / "cone_test.fbx";
    fs::copy_file("assets/models/Primitive_Cone.fbx", source);
    importObjModel(source.string());
    if (!report.check(sceneObjects.size() == 3, "le modèle est importé")) return;
    report.check(createPrefab(2, "Cone"), "un prefab avec ce modèle est créé");
    hideFile(sceneObjects[2]->getMesh()->getModelPath());
    openProject(dir);
    const size_t count = sceneObjects.size();
    report.check(instantiatePrefab("Cone", glm::vec3(0.0f)) == -1, "il est refusé si son modèle manque");
    report.check(sceneObjects.size() == count, "et rien n'est ajouté à la scène");
}

void Application::testSpecialNames(TestReport& report, const std::string& dir) {
    report.scenario("Noms avec des guillemets");
    createProject(dir);
    const std::string name = "Porte\t\"rouge\" \\";
    sceneObjects[0]->name = name;
    createMaterial(name);
    saveProject();
    createProject(dir + "_autre");
    openProject(dir);
    if (!report.check(currentProjectDir == dir, "le projet se rouvre")) return;
    report.check(sceneObjects.size() == 1 && sceneObjects[0]->name == name, "l'objet a gardé son nom");
    report.check(materials.size() == 1 && materials[0]->getName() == name, "le matériau aussi");
}

void Application::testSpawnOnNotify(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Faire apparaître un objet pendant un notify");
    createProject(dir);
    importObjModel("tests/personnage.gltf");
    if (!report.check(sceneObjects.size() == 2, "le personnage est importé")) return;
    sceneObjects[1]->getMesh()->getClipsMutable()[0].notifies.push_back({ 0.5f, "tir" });
    sceneObjects[1]->animClip = 0;
    saveProject();
    createPrefab(0, "Balle");
    std::ofstream script(fs::path(dir) / "code" / "main.lua");
    script << "function onNotify(name, i) Engine.spawn('Balle', 0, 0, 5) end\n";
    script.close();

    const std::size_t undoBefore = undoStack.size();
    startPlay();
    for (int i = 0; i < 12; ++i) updateAnimations(0.2f);    // l'animation dure 1 s : elle passe plusieurs fois
    report.check(sceneObjects.size() > 2, "les objets apparaissent");
    sceneObjects[0]->position.z = -50.0f;
    pushUndo();     // comme un réglage touché dans l'inspecteur pendant le jeu
    stopPlay();
    report.check(sceneObjects.size() == 2, "ils disparaissent à l'arrêt");
    report.check(undoStack.size() == undoBefore, "le jeu ne laisse rien dans l'historique");
}

void Application::testManyMaterials(TestReport& report, const std::string& dir) {
    report.scenario("Beaucoup de matériaux");
    createProject(dir);
    for (int i = 0; i < 500; ++i) createMaterial("Matériau " + std::to_string(i));
    report.check(materials.size() == 500, "500 matériaux tiennent en mémoire");
}

void Application::testSameFileNames(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Fichiers différents du même nom");
    createProject(dir);
    // hors du projet : deux dossiers, avec les mêmes noms dedans
    const fs::path mur = dir + "_mur";
    const fs::path sol = dir + "_sol";
    fs::create_directories(mur);
    fs::create_directories(sol);
    fs::copy_file("assets/Materiaux/herbe.jpg", mur / "couleur.jpg");
    fs::copy_file("assets/Materiaux/sable.jpg", sol / "couleur.jpg");
    fs::copy_file("assets/models/Primitive_Cone.fbx", mur / "piece.fbx");
    fs::copy_file("assets/models/Primitive_Cube.fbx", sol / "piece.fbx");

    materials[createMaterial("Mur")]->setMap(MAP_ALBEDO, (mur / "couleur.jpg").string());
    materials[createMaterial("Sol")]->setMap(MAP_ALBEDO, (sol / "couleur.jpg").string());
    materials[createMaterial("Mur 2")]->setMap(MAP_ALBEDO, (mur / "couleur.jpg").string());
    saveProject();
    openProject(dir);
    if (!report.check(materials.size() == 3, "les trois matériaux sont là")) return;

    std::string herbe, sable, first, second;
    readTextFile("assets/Materiaux/herbe.jpg", herbe);
    readTextFile("assets/Materiaux/sable.jpg", sable);
    readTextFile(materials[0]->getMapPath(MAP_ALBEDO), first);
    readTextFile(materials[1]->getMapPath(MAP_ALBEDO), second);
    report.check(first == herbe && second == sable, "chacun a gardé son image");
    report.check(materials[2]->getMapPath(MAP_ALBEDO) == materials[0]->getMapPath(MAP_ALBEDO), "la même image n'est copiée qu'une fois");

    // enregistrer encore ne doit pas refaire des copies
    const auto countFiles = [&] {
        int count = 0;
        for (const auto& entry : fs::recursive_directory_iterator(fs::path(dir) / "assets")) count += entry.is_regular_file();
        return count;
    };
    const int before = countFiles();
    saveProject();
    saveProject();
    report.check(countFiles() == before, "enregistrer encore ne crée pas de copie");

    // deux modèles du même nom, le premier écrit dans une séance d'avant avec le numéro du suivant
    importObjModel((mur / "piece.fbx").string());
    if (!report.check(sceneObjects.size() == 2, "le premier modèle est importé")) return;
    const size_t cone = sceneObjects[1]->getMesh()->getIndexCount();
    saveProject();
    const fs::path model = sceneObjects[1]->getMesh()->getModelPath();
    const fs::path next = model.parent_path() / ("piece_" + std::to_string(availableMeshes.size()) + ".emesh");
    fs::rename(model, next);
    openProject(dir);
    relinkModel(sceneObjects[1]->missing.modelPath, next.string());
    importObjModel((sol / "piece.fbx").string());
    if (!report.check(sceneObjects.size() == 3 && !sceneObjects[1]->isMissing(), "le deuxième aussi")) return;
    const size_t cube = sceneObjects[2]->getMesh()->getIndexCount();
    saveProject();
    openProject(dir);
    if (!report.check(sceneObjects.size() == 3 && !sceneObjects[1]->isMissing() && !sceneObjects[2]->isMissing(), "les deux se rouvrent")) return;
    report.check(cone != cube && sceneObjects[1]->getMesh()->getIndexCount() == cone
                 && sceneObjects[2]->getMesh()->getIndexCount() == cube, "chacun avec sa forme");
}

void Application::testImagesNextDoor(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Personnage dont les images sont dans un dossier voisin");
    createProject(dir);
    // rangé comme beaucoup de packs : source/perso.gltf et textures/peau.png
    const fs::path pack = dir + "_pack";
    fs::create_directories(pack);
    fs::copy("tests/avec_bin", pack / "source", fs::copy_options::recursive);
    fs::rename(pack / "source" / "images", pack / "textures");
    std::string text;
    readTextFile(pack / "source" / "perso.gltf", text);
    text.replace(text.find("images/peau.png"), std::string("images/peau.png").size(), "../textures/peau.png");
    std::ofstream(pack / "source" / "perso.gltf", std::ios::binary) << text;

    const auto hasImage = [&] {
        return sceneObjects.size() == 2 && !sceneObjects[1]->isMissing()
            && !sceneObjects[1]->getMesh()->getSubMeshes()[0].diffusePath.empty();
    };
    importObjModel((pack / "source" / "perso.gltf").string());
    if (!report.check(hasImage(), "il est importé avec son image")) return;
    saveProject();
    fs::remove_all(pack);
    openProject(dir);
    report.check(hasImage(), "il a encore son image à la réouverture");
    saveProjectAs(dir + "_copie");
    report.check(hasImage(), "et dans une copie du projet");
}

void Application::testSameAnimationNames(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Deux animations du même nom");
    createProject(dir);
    importObjModel("tests/personnage.gltf");
    if (!report.check(sceneObjects.size() == 2, "le personnage est importé")) return;

    // deux « repos.gltf » différents, dans deux dossiers
    std::string text;
    readTextFile("tests/personnage.gltf", text);
    for (const char* folder : { "_a", "_b" }) {
        const fs::path file = fs::path(dir + folder) / "repos.gltf";
        fs::create_directories(file.parent_path());
        writeFileSafely(file.string(), text + (folder[1] == 'b' ? "\n" : ""));
        restoreClips({ { meshNames.back(), file.string() } }, {}, {});
    }
    const auto count = [&] { return sceneObjects[1]->getMesh()->getClips().size(); };
    if (!report.check(count() == 3, "ses deux animations sont chargées")) return;
    const std::string name = sceneObjects[1]->getMesh()->getClips()[2].name;
    saveProject();
    fs::remove_all(dir + "_a");
    fs::remove_all(dir + "_b");
    openProject(dir);
    if (!report.check(sceneObjects.size() == 2 && count() == 3, "elles sont là toutes les deux à la réouverture")) return;
    report.check(sceneObjects[1]->getMesh()->getClips()[2].name == name, "et la deuxième a gardé son nom");
}

void Application::testModelWithFiles(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Personnage avec des fichiers à côté");
    createProject(dir);
    // le même personnage, avec sa géométrie dans un .bin et une image dans un sous-dossier
    const fs::path source = dir + "_source";
    fs::copy("tests/avec_bin", source, fs::copy_options::recursive);
    importObjModel((source / "perso.gltf").string());
    if (!report.check(sceneObjects.size() == 2 && sceneObjects[1]->getMesh()->isSkinned(), "le personnage est importé")) return;
    sceneObjects[1]->getMesh()->getClipsMutable()[0].notifies.push_back({ 0.25f, "premier" });

    // un autre personnage du même nom, avec un .bin du même nom mais différent
    const fs::path other = dir + "_autre";
    fs::copy("tests/avec_bin", other, fs::copy_options::recursive);
    std::ofstream(other / "geometrie perso.bin", std::ios::binary | std::ios::app) << "autre";
    importObjModel((other / "perso.gltf").string());
    if (!report.check(sceneObjects.size() == 3, "l'autre du même nom aussi")) return;
    sceneObjects[2]->getMesh()->getClipsMutable()[0].notifies.push_back({ 0.75f, "second" });
    saveProject();

    // les originaux disparaissent : le projet doit se suffire à lui-même
    fs::remove_all(source);
    fs::remove_all(other);
    const auto complete = [&] {
        if (sceneObjects.size() != 3) return false;
        const char* names[] = { "premier", "second" };
        for (int i = 0; i < 2; ++i) {
            const auto& o = sceneObjects[i + 1];
            if (o->isMissing() || o->getMesh()->getSubMeshes()[0].diffusePath.empty()) return false;
            const auto& clips = o->getMesh()->getClips();
            if (clips.size() != 1 || clips[0].notifies.size() != 1 || clips[0].notifies[0].name != names[i]) return false;
        }
        return true;
    };
    openProject(dir);
    report.check(complete(), "les deux se rouvrent avec leur image et leurs notifies");
    report.check(createPrefab(1, "Perso") && instantiatePrefab("Perso", glm::vec3(0.0f)) == 3, "un prefab le retrouve");
    sceneObjects.pop_back();

    saveProjectAs(dir + "_copie");
    fs::remove_all(dir);
    openProject(dir + "_copie");
    report.check(complete(), "« Enregistrer sous » emmène tout");
}

void Application::testAfterStop(TestReport& report, const std::string& dir) {
    report.scenario("Le personnage après Stop");
    createProject(dir);
    importObjModel("tests/personnage.gltf");
    if (!report.check(sceneObjects.size() == 2, "le personnage est importé")) return;
    // une machine à états qui joue son clip deux fois plus vite, une seule fois
    auto machine = std::make_shared<AnimStateMachineAsset>();
    machine->name = "Machine";
    AnimState state;
    state.name = "Attaque";
    state.clipName = sceneObjects[1]->getMesh()->getClips()[0].name;
    state.speed = 2.0f;
    state.loop = false;
    machine->states.push_back(state);
    machine->touch();
    animMachines.push_back(machine);
    SceneObject& perso = *sceneObjects[1];
    perso.stateMachine.asset = machine;
    perso.animClip = -1;

    startPlay();
    updateAnimations(0.1f);
    report.check(perso.animClip == 0 && isClose(perso.animSpeed, 2.0f), "pendant le jeu, la machine choisit le clip");
    stopPlay();
    report.check(perso.animClip == -1, "à l'arrêt, il retrouve son clip d'avant");
    report.check(isClose(perso.animSpeed, 1.0f) && perso.animLoop, "sa vitesse et sa boucle aussi");
}

void Application::testSaveMessages(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Une copie ratée est signalée");
    createProject(dir);
    fs::create_directories(dir + "_source");
    fs::copy_file("assets/Materiaux/herbe.jpg", dir + "_source/image.jpg");
    fs::copy_file("assets/Materiaux/herbe.jpg", dir + "_source/autre.jpg");
    fs::create_directories(fs::path(dir) / "assets" / "materiaux" / "image.jpg");   // un dossier prend la place
    fs::create_directories(fs::path(dir) / "assets" / "materiaux" / "autre.jpg");
    materials[createMaterial("A")]->setMap(MAP_ALBEDO, dir + "_source/image.jpg");
    materials.back()->setMap(MAP_ROUGHNESS, dir + "_source/autre.jpg");
    report.check(saveProject(), "le projet est enregistré quand même");
    report.check(sceneMessage.find("image.jpg") != std::string::npos, "le message parle de l'image");
    report.check(sceneMessage.find("autre.jpg") != std::string::npos, "et de la deuxième aussi");
    materials.back()->clearMap(MAP_ALBEDO);
    materials.back()->clearMap(MAP_ROUGHNESS);
    saveProject();
    report.check(sceneMessage.find("image.jpg") == std::string::npos, "et il disparaît une fois réglé");
}

void Application::testSelection(TestReport& report, const std::string& dir) {
    report.scenario("Sélection");
    createProject(dir);
    addEmptyObject();
    selectObject(0, false, false);
    selectObject(1, true, false);
    report.check(selectedObjects.size() == 2, "deux objets sélectionnés");
    clearSelection();
    deleteSelection();
    report.check(sceneObjects.size() == 2, "désélectionner puis supprimer n'efface rien");
    sunSelected = true;
    selectObject(0, false, false);
    report.check(!sunSelected, "choisir un objet lâche le soleil");
}

void Application::testTerrain(TestReport& report, const std::string& dir) {
    report.scenario("Terrain et ombres");
    createProject(dir);
    shadowStrength = 0.2f;
    terrainVisible = false;
    terrainRoughness = 3.0f;    // le curseur « Largeur du mélange »
    saveProject();
    createProject(dir + "_autre");
    report.check(terrainVisible && isClose(shadowStrength, 0.6f) && isClose(terrainRoughness, 0.85f),
                 "un nouveau projet a les réglages par défaut");
    openProject(dir);
    report.check(isClose(shadowStrength, 0.2f), "la force de l'ombre est enregistrée");
    report.check(!terrainVisible, "le sol caché aussi");
    report.check(isClose(terrainRoughness, 3.0f), "et la largeur du mélange");

    const std::vector<float> before = terrain->heights();
    pushUndo();
    terrainRoughness = 5.0f;
    terrain->generateNoise(noiseParams);
    report.check(terrain->heights() != before, "le bruit change le relief");
    undo();
    report.check(terrain->heights() == before, "Annuler rend le relief d'avant");
    report.check(isClose(terrainRoughness, 3.0f), "et la largeur du mélange");
}

void Application::testScripts(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Enregistrer un script");
    createProject(dir);
    const fs::path file = fs::path(dir) / "code" / "main.lua";
    openScript("code/main.lua");
    if (!report.check(scriptTabs.size() == 1, "le script s'ouvre")) return;
    ScriptTab& tab = *scriptTabs[0];
    std::string text;
    tab.editor.SetText("-- un");
    report.check(saveScript(tab) && readTextFile(file, text) && text == tab.editor.GetText(), "il est enregistré");

    // un dossier prend la place du fichier temporaire : l'écriture rate, comme avec un disque plein
    const std::string saved = text;
    fs::create_directories(file.string() + ".tmp");
    tab.editor.SetText("-- deux");
    report.check(!saveScript(tab), "une écriture ratée est signalée");
    report.check(readTextFile(file, text) && text == saved, "et l'ancien script n'a pas bougé");
    fs::remove(file.string() + ".tmp");
    report.check(saveScript(tab), "une fois réglé, il s'enregistre");
}

void Application::testCharacterBounds(TestReport& report, const std::string& dir) {
    namespace fs = std::filesystem;
    report.scenario("Personnage redressé par ses os");
    createProject(dir);
    // le même personnage, mais un os le tourne d'un quart de tour : ses points et son image ne sont plus au même endroit
    std::string text;
    readTextFile("tests/personnage.gltf", text);
    const std::string bone = "\"name\":\"Os1\",";
    const size_t place = text.find(bone);
    if (!report.check(place != std::string::npos, "le fichier de test a son os")) return;
    text.insert(place + bone.size(), "\"rotation\":[0.7071068,0,0,0.7071068],");
    const std::string file = (fs::path(dir) / "tourne.gltf").string();
    writeFileSafely(file, text);
    importObjModel(file);
    if (!report.check(sceneObjects.size() == 2, "le personnage est importé")) return;

    // dans le fichier il va de z = 0 à 2, à l'écran de y = -2 à 0
    const Mesh& mesh = *sceneObjects[1]->getMesh();
    report.check(isClose(mesh.getBoundsMin(), glm::vec3(0.0f, -2.0f, 0.0f))
                 && isClose(mesh.getBoundsMax(), glm::vec3(1.0f, 0.0f, 0.0f)), "sa boîte est là où on le voit");
    sceneObjects[0]->position = glm::vec3(50.0f, 0.0f, 0.0f);   // le cube gênerait le clic
    sceneObjects[1]->position = glm::vec3(0.0f);
    updateWorldMatrices();
    report.check(pickObject(glm::vec3(0.5f, -0.3f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)) == 1, "un clic sur lui le sélectionne");
    report.check(pickObject(glm::vec3(0.5f, -5.0f, 0.5f), glm::vec3(0.0f, 1.0f, 0.0f)) == -1, "un clic à côté ne touche rien");
}

void Application::testLamps(TestReport& report, const std::string& dir) {
    report.scenario("Lampes");
    createProject(dir);
    addLamp();
    if (!report.check(sceneObjects.size() == 2 && !sceneObjects[1]->light.empty(), "la lampe est ajoutée")) return;
    sceneObjects[1]->light.color = glm::vec3(0.1f, 0.2f, 0.9f);
    sceneObjects[1]->light.intensity = 12.0f;
    sceneObjects[1]->light.range = 25.0f;
    sceneObjects[1]->light.on = false;
    const auto same = [&](int i) {      // les réglages faits juste au-dessus
        const LightSource& l = sceneObjects[i]->light;
        return l.type == LightSource::Type::Point && isClose(l.color, glm::vec3(0.1f, 0.2f, 0.9f))
            && isClose(l.intensity, 12.0f) && isClose(l.range, 25.0f) && !l.on;
    };

    selectObject(1, false, false);
    duplicateSelection();
    report.check(sceneObjects.size() == 3 && same(2), "sa copie a les mêmes réglages");
    undo();
    report.check(sceneObjects.size() == 2 && same(1), "Annuler enlève la copie et garde la lampe");
    saveProject();
    openProject(dir);
    report.check(sceneObjects.size() == 2 && same(1), "elle est pareille à la réouverture");
    report.check(sceneObjects[0]->light.empty(), "le cube n'éclaire pas");
    addLamp(LightSource::Type::Spot);
    sceneObjects[2]->light.angle = 30.0f;
    saveProject();
    openProject(dir);
    report.check(sceneObjects.size() == 3 && sceneObjects[2]->light.type == LightSource::Type::Spot
                 && isClose(sceneObjects[2]->light.angle, 30.0f), "un projecteur garde son angle à la réouverture");
}

void Application::testNearestLamps(TestReport& report, const std::string& dir) {
    report.scenario("Les lampes envoyées à la carte graphique");
    createProject(dir);
    const glm::vec3 eye = camera->getPosition();
    // 40 lampes, de la plus loin (40 m) à la plus proche (1 m)
    for (int i = 40; i >= 1; --i) {
        addLamp();
        sceneObjects.back()->position = eye + glm::vec3(static_cast<float>(i), 0.0f, 0.0f);
    }
    updateWorldMatrices();
    std::vector<GpuLight> lamps = nearestLamps();
    report.check(lamps.size() == 32, "32 lampes au maximum");
    const auto away = [&](size_t i) { return lamps[i].positionRange.x - eye.x; };
    report.check(isClose(away(0), 1.0f) && isClose(away(lamps.size() - 1), 32.0f), "ce sont les plus proches de la caméra");

    sceneObjects.back()->light.on = false;
    lamps = nearestLamps();
    report.check(isClose(away(0), 2.0f), "une lampe éteinte n'est pas envoyée");

    // la lampe à 2 m, accrochée au cube : elle le suit
    SceneObject& lamp = *sceneObjects[39];
    lamp.parent = 0;
    lamp.position = glm::vec3(0.0f, 0.0f, 1.0f);
    sceneObjects[0]->position = eye;
    updateWorldMatrices();
    lamps = nearestLamps();
    report.check(isClose(glm::vec3(lamps[0].positionRange), eye + glm::vec3(0.0f, 0.0f, 1.0f)), "une lampe accrochée suit son objet");
}

void Application::testThemes(TestReport& report, const std::string&) {
    report.scenario("Thèmes");
    // les thèmes sont dans le dossier du moteur : un nom libre pour ne pas toucher à ceux de l'utilisateur
    const std::string name = freeThemeName("test_automatique");
    ThemeFile written;
    written.theme = Themes::UNITY;
    written.theme.accent = IM_COL32(252, 238, 10, 255);
    written.theme.opacity = 0.75f;
    written.colors.push_back({ ImGuiCol_Button, IM_COL32(1, 2, 3, 255) });
    report.check(saveThemeFile(name, written), "le thème est écrit");

    ThemeFile read;
    const bool loaded = loadThemeFile(name, read);
    report.check(deleteThemeFile(name), "son fichier est supprimé");
    if (!report.check(loaded, "il est relu")) return;
    report.check(read.theme.panel == written.theme.panel && read.theme.accent == written.theme.accent, "avec les mêmes couleurs");
    report.check(isClose(read.theme.opacity, 0.75f), "la même opacité");
    report.check(read.colors.size() == 1 && read.colors[0].index == ImGuiCol_Button
                 && read.colors[0].color == written.colors[0].color, "et la couleur choisie à la main");

    applyTheme("un thème qui n'existe pas");
    report.check(currentTheme == "Classic", "un thème introuvable revient à Classique");
    report.check(!validThemeName("a/b") && !validThemeName("") && validThemeName("Mon thème"), "les mauvais noms sont refusés");
}

void Application::testRecentProjects(TestReport& report, const std::string& dir) {
    report.scenario("Projets récents");
    recentProjects.clear();
    createProject(dir + "_1");
    createProject(dir + "_2");
    openProject(dir + "_1");
    report.check(recentProjects.size() == 2, "un projet rouvert n'est pas en double");
    report.check(!recentProjects.empty() && recentProjects[0] == dir + "_1", "le dernier ouvert est en premier");
    rememberProject(dir + "_1/");
    report.check(recentProjects.size() == 2, "un « / » au bout ne fait pas de doublon");
    for (int i = 0; i < 20; ++i) rememberProject(dir + "_" + std::to_string(100 + i));
    report.check(recentProjects.size() == MAX_RECENT_PROJECTS, "la liste ne dépasse pas sa limite");
    report.check(!recentFound[0], "un projet qui n'existe pas est signalé");
}
