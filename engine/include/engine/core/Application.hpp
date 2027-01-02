#pragma once

#include <engine/core/Window.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/InputMap.hpp>
#include <engine/core/GameInput.hpp>
#include <engine/core/GameCamera.hpp>
#include <engine/core/FrameProfiler.hpp>
#include <engine/core/EditorNavigation.hpp>
#include <engine/core/ScriptFolder.hpp>

#include <engine/audio/AudioSystem.hpp>

#include <engine/physics/PhysicsWorld.hpp>

#include <engine/renderer/VulkanInstance.hpp>
#include <engine/renderer/Surface.hpp>
#include <engine/renderer/VulkanDevice.hpp>
#include <engine/renderer/Swapchain.hpp>
#include <engine/renderer/DepthResources.hpp>
#include <engine/renderer/RenderPass.hpp>
#include <engine/renderer/Pipeline.hpp>
#include <engine/renderer/Framebuffer.hpp>
#include <engine/renderer/CommandPool.hpp>
#include <engine/renderer/CommandBuffer.hpp>
#include <engine/renderer/SyncObjects.hpp>
#include <engine/renderer/VertexBuffer.hpp>
#include <engine/renderer/IndexBuffer.hpp>
#include <engine/renderer/UniformBuffer.hpp>
#include <engine/renderer/DescriptorSet.hpp>
#include <engine/renderer/Model.hpp>
#include <engine/renderer/Texture.hpp>
#include <engine/renderer/Camera.hpp>
#include <engine/renderer/SceneObject.hpp>
#include <engine/renderer/DescriptorSetLayout.hpp>
#include <engine/renderer/DescriptorPool.hpp>
#include <engine/renderer/Mesh.hpp>
#include <engine/renderer/VulkanContext.hpp>
#include <engine/renderer/Terrain.hpp>
#include <engine/renderer/EnvironmentMap.hpp>
#include <engine/renderer/SkyRenderer.hpp>
#include <engine/renderer/MaterialAsset.hpp>
#include <engine/renderer/SphereGeometry.hpp>
#include <engine/renderer/ShadowMap.hpp>
#include <engine/renderer/BoneBuffer.hpp>

#include <engine/ui/ImGuiLayer.hpp>
#include <engine/ui/EditorPalette.hpp>
#include <engine/ui/ThemeFile.hpp>

#include <engine/scene/GltfExporter.hpp>
#include <engine/scene/SceneSerializer.hpp>

#include <engine/script/ScriptEngine.hpp>

#include <imgui.h>
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>

struct ScriptTab;       // un fichier ouvert dans l'éditeurde scripts, décrit dans ScriptTab.hpp
class TestReport;       // les résultats des tests, décrit dans TestReport.hpp

class Application {
public:
    Application();
    ~Application();

    void run();
    int runTests();     // ./run.sh --test : renvoie le nb de vérifs ratées 
    void setStartupProject(const std::string& path) { startupProject = path; }

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    int selectedObjectIndex = -1;

    int languageIndex = 0;   // case de Lang::LANGUAGES : 0 = English
    

private:
    // les tests auto (ApplicationTests.cpp), chacun dans son dossier
    bool testing = false;   // vrai : lres pref ne sont pas écrites 
    void testNewProject(TestReport& report, const std::string& dir);
    void testSaveAndOpen(TestReport& report, const std::string& dir);
    void testMissingModel(TestReport& report, const std::string& dir);
    void testRelinkModel(TestReport& report, const std::string& dir);
    void testAnimations(TestReport& report, const std::string& dir);
    void testMissingImages(TestReport& report, const std::string& dir);
    void testSharedTextures(TestReport& report, const std::string& dir);
    void testDamagedProject(TestReport& report, const std::string& dir);
    void testSaveInPlay(TestReport& report, const std::string& dir);
    void testUndo(TestReport& report, const std::string& dir);
    void testPrefabs(TestReport& report, const std::string& dir);
    void testSpecialNames(TestReport& report, const std::string& dir);
    void testSpawnOnNotify(TestReport& report, const std::string& dir);
    void testManyMaterials(TestReport& report, const std::string& dir);
    void testSameFileNames(TestReport& report, const std::string& dir);
    void testModelWithFiles(TestReport& report, const std::string& dir);
    void testImagesNextDoor(TestReport& report, const std::string& dir);
    void testSameAnimationNames(TestReport& report, const std::string& dir);
    void testAfterStop(TestReport& report, const std::string& dir);
    void testSaveMessages(TestReport& report, const std::string& dir);
    void testSelection(TestReport& report, const std::string& dir);
    void testTerrain(TestReport& report, const std::string& dir);
    void testScripts(TestReport& report, const std::string& dir);
    void testCharacterBounds(TestReport& report, const std::string& dir);
    void testThemes(TestReport& report, const std::string& dir);
    void testNearestLamps(TestReport& report, const std::string& dir);
    void testLamps(TestReport& report, const std::string& dir);
    void testRecentProjects(TestReport& report, const std::string& dir);
    void drawFrame();
    void recreateSwapchain();

    void initWindow();
    void initVulkanCore();
    void initSwapchainResources();
    void initRenderResources();
    void initScene();
    void loadBuiltinMeshes();   // primitives de blockout, toujours disponibles
    void initCommandsAndSync();

    float calculateDeltaTime();
    void updateCamera(float deltaTime);
    void updateEditorCamera(float dx, float dy, float wheel, float wheelX);
    // le bouton qui fait ce geste en ce moment, -1 si le geste n'est pas en cours 
    int activeGestureButton(const MouseGesture& g) const;
    bool mouseNavigating() const;   // un des gestes est en cours : le clic n'est pas pour la scène
    // vol au geste : vérouille le curseur quand le bouton « voler » est pressé 
    // dans la vue, le libère quand il est relaché 
    void updateFlyGesture();
    void updateUniformBuffer();
    std::vector<GpuLight> nearestLamps() const;     // sources de light allumé, les plus proches de la cam d'abord 
    void buildUI();
    void handleEditorShortcuts();
    void drawMenuBar();
    void drawHierarchyPanel();
    void drawInspectorPanel();
    // les sections de l'inspecteur pour le/les objets sélectionnés
    void drawInspectorHeader(const std::shared_ptr<SceneObject>& selected);     // nom, prefab
    void drawInspectorTransform(const std::shared_ptr<SceneObject>& selected);  // outils de transformations
    void drawInspectorTexture(const std::shared_ptr<SceneObject>&selected);     // Texture projetée
    void drawInspectorIcon(const std::shared_ptr<SceneObject>&selected);        // icones d'un obj vide
    void drawInspectorMissing(const std::shared_ptr<SceneObject>& selected);    // modèle introuvable : dit lequel
    void drawInspectorPhysics(const std::shared_ptr<SceneObject>&selected); 
    void drawInspectorScript(const std::shared_ptr<SceneObject>&selected); 
    void drawInspectorSound(const std::shared_ptr<SceneObject>&selected);
    void drawInspectorLight(const std::shared_ptr<SceneObject>& selected);

    // ---- Page Paramètres (plein écran, sous la barre des menus) ----
    // Une rubrique = une fonction de dessin. Count doit rester en dernier : c'est le nombr de rubriques.
    enum class SettingsCategory : int { General, Navigation, Controls, Display, Graphics, Editing, Appearance, Count };
    bool settingsOpen = false;   // la page recouvre l'éditeur
    bool settingsWasOpen = false;   // à l'image précédente : sert à repérer la fermeture
    SettingsCategory settingsCategory = SettingsCategory::General;
    void drawSettingsPage();
    void drawSettingsGeneral();
    void drawSettingsNavigation();
    void drawSettingsControls();
    void drawSettingsDisplay();
    void drawSettingsGraphics();
    void drawSettingsEditing();
    void drawSettingsAppearance();

    void drawFileMenu();
    void drawGizmo();
    bool saveScene();   // false si l'enregitrement est raté
    void loadScene();
    void clearScene();
    void exportScene(const std::string& path);
    void importScene(const std::string& path);
    void drawLightPanel();
    void importObjModel(const std::string& path);
    void openImportDialog();    // la fenêtre de chois du fichier à importer
    // fenetre de choix de son
    // newObject = true : crée une source sonore
    //           = false : on ajout un son sur l'obj
    void openSoundDialog(bool newObject);
    bool soundDialogNewObject = false;
    void drawFileDialogs();
    void drawFpsCounter();
    void drawTerrainPanel();
    void regenerateGrid();
    void drawScriptConsole();
    void drawLuaHelpPanel();        // l'api lua, ses fonctions, description et exemples
    void drawStartupPanel();
    void drawAxisGizmo();

    // ---- Vue 3D : le trou au milieu des panneaux (noeud central du dockspace) ----
    // Les incrustations (gizmo d'orientation, FPS, profileur) s'y placent, comme dans la vue 3D
    // de Blender, au lieu des coins de la fenêtre : un panneau ne les rcouvre plus.
    ImVec2 viewportPos{};           // coint haut-gauche, en pixels
    ImVec2 viewportSize{};          // largeur et hauteur, en pixels
    bool viewportVisible = true;    // faux si une fenêtre y est ancrée ou si elle est trop petite 
    void updateViewportRect(ImGuiID dockspaceId, bool gameView);
    
    bool showCameraPanel = false;
    void drawCameraPanel();
    bool showAudioPanel = true;
    void drawAudioPanel();          // réglages audio du jeu, propres à la scène 
    bool showAnimationPanel = true;
    void drawAnimationPanel();

    void loadPrefs();
    void savePrefs();
    template <class IO> void visitPrefs(IO& io);    // la liste des préférences (ApplicationScene.cpp)

    bool sunSelected = false;
    bool showSunGizmo = true;
    glm::vec3 sunGizmoPos{0.0f, 0.0f, 8.0f};   // ancrage visuel (n'affecte pas l'éclairage)
    void drawSunGizmo();
    // Objets vides : une icone dans la vue, à la place de la forme qu'ils n'ont pas 
    void drawEmptyIcons();
    bool emptyIconPos(const SceneObject& o, ImVec2& out) const;     // false si derruère la cam 
    int pickEmptyIcon() const;      // l'objet vide sous la souris, -1 sinon
    std::string emptyIconFile(const SceneObject& o) const;      // le fichier de son icone
    std::vector<std::string> iconChoices;       // les icones proposé dans l'inspecteur
    void refreshIconChoices();                  // relit les dossier d'icones
    void drawColliders();   // formes physiques en fil de fer
    void drawRanges();  // portée des sources sonores et lumineuses sélectionnées : deux sphères en fil de fer
    bool showColliders = true;
    // capsule d'un personnage, déduite de son mesh : partagée par le Play et l'affichage
    void characterCapsule(const SceneObject& o, float& radius, float& height, glm::vec3& feet) const;
    void addPhysicsBody(const SceneObject& o);  // son corps en Play, s'il en a un

    bool askQuit = false;     // la popup doit s'ouvrir
    bool quitting = false;    // sortie confirmée
    // choix du GPU : "" = automatique. Lu dans preferences.txt AVANT de créer le GPU (voir initVulkanCore)
    std::string gpuPreference;
    std::string gpuAtStartup;       // ce qui a été demandé au démarrage : un autre choix demande de redemarrer
    // filtrage anisotrope : 1 = désactivé, sinon 2, 4, 8 ou 16 échantillons. Comme le GPU, lu
    // avant la création des textures (void initVulkanCore) : un changement s'applique au redémarrage 
    static constexpr int DEFAULT_ANISOTROPY = 16;   // le plus net avec un cout négilgable sur une carte récente 
    int anisotropy = DEFAULT_ANISOTROPY;
    int anisotropyAtStartup = DEFAULT_ANISOTROPY;
    bool askRestart = false;        // la popup "Redémarrer ?" doit s'ouvrir
    bool restartRequested = false;  // main() relancera le moteur après sa fermeture
    void drawRestartPopup();
public:
    bool wantsRestart() const { return restartRequested; }
    const std::string& getProjectDir() const { return currentProjectDir; }
private:
    void drawQuitPopup();

    glm::vec3 orbitTarget{0.0f};
    float orbitDistance = 10.0f;
    float cameraNear   = 0.1f;
    float cameraFar    = 10000.0f;
    // bornes des plans de coupe (unités monde), pour les curseurs et pour preferences.txt
    static constexpr float CAMERA_MIN_NEAR = 0.01f;     // plus près, la profondeur perd de sa précision
    static constexpr float CAMERA_MAX_NEAR = 100.0f;
    static constexpr float CAMERA_MIN_FAR  = 10.0f;
    static constexpr float CAMERA_MAX_FAR  = 200000.0f;
    float shadowRadius = 60.0f;
    bool shadowAutoRadius = true;
    // nombre d'images par secondes (Paramètres -> Graphismes)
    bool vsync = true;              // attendre l'écran : rien de gaspillé
    int fpsCap = 0;                 // plafond d'images par secondes, 0 = aucun
    static constexpr int MAX_FPS_CAP = 1000;
    bool swapchainDirty = false;    // à recréer à la fin de l'image (changement de vsync)

    void updateBrush();
    bool brushActive = false;
    glm::vec3 brushHitPos{0.0f};
    float brushRadius = 5.0f;
    float brushStrength = 10.0f;
    bool sculptEnabled = false;
    int brushMode = 0;  // 0 = monter/descendre, 1 = lisser, 2 = aplanir
    float flattenTarget = 0.0f; // hauteur de référence capturée au clic (mode aplanir)
    NoiseParams noiseParams;
    float heightmapMin = 0.0f;
    float heightmapMax = 30.0f;

    std::unique_ptr<Window> window;
    std::unique_ptr<VulkanInstance> vulkanInstance;
    std::unique_ptr<Surface> surface;
    std::unique_ptr<VulkanDevice> vulkanDevice;
    VulkanContext vulkanContext;
    std::unique_ptr<Swapchain> swapchain;
    std::unique_ptr<DepthResources> depthResources;
    std::unique_ptr<RenderPass> renderPass;
    std::unique_ptr<UniformBuffer> uniformBuffer;
    std::unique_ptr<CommandPool> commandPool;
    std::unique_ptr<ImGuiLayer> imguiLayer;
    std::unique_ptr<DescriptorSetLayout> descriptorSetLayout;
    std::unique_ptr<DescriptorPool> descriptorPool;
    std::unique_ptr<Pipeline> pipeline;
    std::unique_ptr<Pipeline> gridPipeline;
    std::unique_ptr<Pipeline> transparentPipeline;
    std::unique_ptr<VertexBuffer> gridVertexBuffer;
    uint32_t gridVertexCount = 0;
    std::shared_ptr<Texture> gridDummyTexture;      // partagée avec TextureCache
    std::shared_ptr<Texture> gridDummyNormal;
    std::unique_ptr<DescriptorSet> gridDescriptorSet;
    std::unique_ptr<Framebuffer> framebuffer;
    std::unique_ptr<EnvironmentMap> environment;
    std::unique_ptr<ShadowMap> shadowMap;
    glm::mat4 lightSpaceMatrix{1.0f};
    std::unique_ptr<SkyRenderer> skyRenderer;
    bool showSky = true;
    std::unique_ptr<Pipeline> terrainPipeline;

    VkDescriptorSetLayout materialLayout = VK_NULL_HANDLE;
    std::unique_ptr<MaterialAsset> defaultMaterial;
    std::vector<std::shared_ptr<MaterialAsset>> materials;

    int  selectedMaterial = -1;

    // selectedObjectIndex reste l'objet ACTIF (Inspecteur, gizmo).
    // selectedObjects est l'ensemble de la sélection.
    std::vector<int> selectedObjects;

    bool isSelected(int i) const;
    void selectObject(int i, bool additive, bool range);
    void clearSelection();      // plus rien de selectionné : ni obj, ni terrain, ni soleil
    // --- sélection dans la scène ---
    bool mouseRay(glm::vec3& origin, glm::vec3& dir) const;     // rayon caméra -> curseur
    int pickObject(const glm::vec3& origin, const glm::vec3& dir) const;    // -1 si rien
    void updateViewportPick();      // clic gauche dans la scène 
    void duplicateSelection();
    void deleteSelection();
    void addEmptyObject();
    void addObject(int meshIndex);      // un objet avec ce mesh (primitive ou modèle importé)
    // pose un objet neuf : anulable, au centre de la vue, sélectionneé 
    void placeNewObject(std::shared_ptr<SceneObject> o);
    void addSoundSource(const std::string& soundPath);      // obj vide mais en son
    void addLamp(LightSource::Type type = LightSource::Type::Point);     // obj vide mais en lumière 

    // --- identifiants stables des objets ---
    uint32_t nextObjectId = 1;
    uint32_t newObjectId() { return nextObjectId++; }
    uint32_t claimObjectId(uint32_t wanted);    // garde wanted s'il est libre, sinon un neuf
    int indexOfObject(uint32_t id) const;   // -1 si absent

    int  mapToLoad = 0;
    char materialNameBuf[64] = "Nouveau materiau";
    bool showMaterialPanel = true;

    void drawMaterialPanel();
    void refreshMaterialSets();
    int  createMaterial(const std::string& name);
    void deleteMaterial(int index);     // annulable : l'instantané garde le matériau en vie

    std::unique_ptr<Terrain> terrain;
    int terrainResX = 128;
    int terrainResY = 128;
    float terrainSizeX = 100.0f;
    float terrainSizeY = 100.0f;
    float terrainUvTiling = 10.0f;

    float terrainMetallic  = 0.0f;
    float terrainRoughness = 0.85f;

    glm::vec4 terrainLayers = glm::vec4(0.0f, 5.0f, 10.0f, 0.6f);
    bool terrainSelected = false;

    bool gridVisible = true;
    int gridHalfSize = 10;    // étendue en carreaux depuis le centre
    float gridStep = 1.0f;      // espacement des lignes (unités monde)
    // bornes de la grille, pour les curseurs et pour preferences.txt
    static constexpr int    GRID_MIN_EXTENT = 1;        // carreaux
    static constexpr int    GRID_MAX_EXTENT = 500;
    static constexpr float  GRID_MIN_STEP   = 0.1f;     // unités monde
    static constexpr float  GRID_MAX_STEP   = 50.0f;

    std::vector<std::shared_ptr<Mesh>> availableMeshes;
    // le mesh à ce numéro de la liste, ou nullptr pour -1 (objet vide)
    std::shared_ptr<Mesh> meshAt(int index) const;
    std::vector<std::string> meshNames;
    size_t builtinMeshCount = 0;

    bool uiLocked = true;
    bool uiTipSeen = false;         // la fenêtre de bienvenue a déjà été montrée 
    void drawUiTip();               // dit que les panneaux peuvent bouger, une seule fois  
    ImGuiWindowFlags panelFlags = 0;
    bool showHierarchyPanel = true;
    bool showInspectorPanel = true;
    bool showLightPanel = false;
    // Thèmes de couleurs de l'ui : un de ceux du moteur, ou alors un du dossier themes/ 
    std::string currentTheme = "Classic";       // celui qu'ImGuiLayer applique au démarage (mais on est pas sectaire tu peux le changer)
    std::vector<std::string> themeFiles;        // les noms qu'on aurait apparement trouvé dans themes/
    void applyTheme(const std::string& name);   // une couille ? on revient sur le classique 
    ThemeFile themeEdit;                        // les réglages du thème affiché, ceux qu'on modifie
    bool themeUnsaved = false;                  // modifié mais pas encore écrit dasn son fichier
    void drawThemeSettings();                   // les 4 couleurs et les 3 curseurs 
    void themeChanged();                        // applique themeEdit ; un thème du moteur devient « personnalisé »
    std::string themeNewName;                   // son nouveaux nom écrit dans la fenêtre Renommer
    void drawThemeButtons();                    // duppliquer, renommer, supprimer tout ça tout ça
    void drawThemeColors();                     // les couleurs détaillées, chacune en auto ou choisie

    // couleurs des repères de l'éditeur (gizmo, collisions, portée du son) : Standard ou Daltonien
    PaletteKind paletteKind = PaletteKind::Standard;
    // sur les panneaux : des textes plus foncés si le thèmes est clair
    const EditorPalette& palette() const  { return paletteOf(paletteKind, !isDark(themeEdit.theme)); }
    // sur la scène et dans l'éditeur de texte, qui reste sombre toujours les mêmes
    const EditorPalette& basePalette() const { return paletteOf(paletteKind); }
    void applyPalette(PaletteKind kind);        // aussi les couleurs du gizmo de transformation (ImGuizmo)
    ImU32 colliderColor(const SceneObject& o, bool selected) const;
    void applyLanguage(int index);
    std::string sceneFilePath = "scene.json";
    std::string sceneMessage;
    bool requestOpenConfirm = false;
    bool showFpsCounter = true;
    bool showProfiler = false;  // détail des étapes sous le compteur FPS
    FrameProfiler profiler;
    int drawnCount = 0;         // objets envoyés au dessin à cette image
    bool showScriptConsole = true;
    bool showLuaHelpPanel = false;
    std::string luaHelpSearch;      // le texte de recherche du panneau d'aide lua
    std::string luaHelpMessage;     // le résultat du dernier export Markdown

    glm::vec3 lightDirection{-0.5f, -1.0f, -0.3f};
    glm::vec3 lightColor{1.0f, 1.0f, 1.0f};
    float lightIntensity = 1.0f;
    float ambientStrength = 0.2f;
    float shadowStrength = 0.6f;
    float shininess = 1.0f;
    glm::mat4 projectionMatrix{1.0f};
    glm::mat4 gizmoMatrix{1.0f};   // matrice persistante du gizmo pendant la manipulation
    int gizmoActiveObject = -1;    // objet dont gizmoMatrix reflète l'état courant

    bool terrainVisible = true;

    struct GizmoTool { const char* name; InputAction action; };
    static constexpr GizmoTool GIZMO_TOOLS[] = {
        { "Translation", ACTION_TOOL_TRANSLATE},
        { "Rotation",    ACTION_TOOL_ROTATE},
        { "Scale",       ACTION_TOOL_SCALE},
    };
    int gizmoOperation = 0; // index dans GIZMO_TOOLS : 0 = translation, 1 = rotation, 2 = échelle
    bool gizmoLocal = false;    // axes du gizmo : false = ceux du monde (global), true = ceux de l'objet (local)
    float snapTranslate = 1.0f;   // pas de translation = 1 carreau de grille
    float snapRotate = 45.0f;     // pas de rotation en degrés
    float snapScale = 0.25f;      // pas d'échelle
    bool autoSaveScripts = false; // enregistre les scripts automatiquement 1s après la dernière modif

    std::string exportMessage;

    std::vector<std::shared_ptr<SceneObject>> sceneObjects;

    std::unique_ptr<CommandBuffer> commandBuffer;
    std::unique_ptr<SyncObjects> syncObjects;
    std::unique_ptr<Camera> camera;

    std::string currentProjectDir;   // dossier du projet courant (vide = pas encore choisi)
    void createProjectHierarchy(const std::string& dir);
    std::string projectRelativePath(const std::string& chosen) const;   // "" si hors du projet
    std::string startupProject;

    std::string pendingProjectParent;
    bool askProjectName = false;
    char projectNameBuf[128] = "MonNiveau";

    struct ObjectSnapshot {
        glm::vec3 position;
        glm::quat orientation;
        glm::vec3 scale;
        // la machine à états les change pendant le play
        int animClip = -1;
        float animTime = 0.0f;
        float animSpeed = 1.0f;
        bool animLoop = true;
        bool animPlaying = true;
    };

    bool isPlaying = false;
    std::vector<ObjectSnapshot> playSnapshot;
    size_t playObjectCount = 0;     // nombre d'objets au début du Play
    uint32_t playNextObjectId = 1;  // les ids donnés en Play sont rendus au Stop
    ObjectSnapshot terrainSnapshot;
    glm::vec3 playCameraPos{0.0f};
    float playCameraYaw = 0.0f;
    float playCameraPitch = 0.0f;

    void startPlay();

    // écoute d'une source sonore hors deu Play (bouton de l'Inspecteur) : elle part de l'objet et le suit, 
    // la caméra de l'éditeur sert d'oreille 
    int previewSoundId = 0;         // 0 = aucune écoute en cours 
    uint32_t previewObjectId = 0;   // l'objet écouté (son id : il ne bouge pas si la liste change)
    void startPreviewSound(const SceneObject& o);
    void stopPreviewSound();
    void updatePreviewSound(float dt);      // à chaque image : suit l'objet, s'arrête si il disparait

    void stopPlay();
    void updateGameplay(float deltaTime);
    void readHudNav(int& move, bool& accept);   // flèches / croix / stick, Entrée / A
    bool navUpWas = false, navDownWas = false, navAcceptWas = false;
    void drawHud();     // les textes des scripts, par-dessus le jeu
    float timeScale = 1.0f;     // Engine.setTimeScale : 0 = pause
    bool stopRequested = false;   // Engine.quit : Stop à la fin de l'image

    // images affiché par ImGui : le HUD et les Icônes de l'éditeur
    // chargées à la première demande, libérées au Stop
    struct UiImage {
        std::shared_ptr<Texture> texture;       // nullptr : fichier introuvable
        VkDescriptorSet set = VK_NULL_HANDLE;   // ce que ImGui dessine
        // numéro ImGui pour désigné l'image 
        ImTextureID id() const { return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(set)); }
    };
    using UiImageCache = std::unordered_map<std::string, UiImage>;
    UiImageCache hudImages;     // le HUD appartient au jeu donc il disparait au Stop
    UiImageCache editorIcons;   // les icones éditeur gardé jusqu'à la fermeture
    const UiImage& loadUiImage(UiImageCache& cache, const std::string& rel);
    void clearUiImages(UiImageCache& cache);

    std::unique_ptr<ScriptEngine> scripts;
    std::unique_ptr<AudioSystem> audio;     // effets sonores et musique 

    std::string scriptStatus;

    bool projectFlowBusy = false;   // un dialogue de projet est en cours

    bool showAxisGizmo = true;

    std::string camDebug;

    struct ObjectState {
        uint32_t id = 0;
        SceneObject::BodyType bodyType = SceneObject::BodyType::None;
        float mass = 1.0f;
        SceneObject::Collider collider = SceneObject::Collider::Box;
        std::string prefab;
        int meshIndex = 0;
        glm::vec3 position{0.0f};
        glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
        std::string scriptPath;
        float metallic = 0.0f;
        float roughness = 0.5f;
        std::string name;
        int parent = -1;
        int materialIndex = -1;
        float boxUvScale = 0.0f;
        int animClip = -1;
        float animSpeed = 1.0f;
        bool animPlaying = true;
        bool animLoop = true;
        std::shared_ptr<const AnimStateMachineAsset> stateMachine;
        SoundSource sound;
        LightSource light;
        std::string iconPath;
        MissingModel missing;
    };

    struct MachineState {
        std::shared_ptr<AnimStateMachineAsset> asset;   // quelle machine
        AnimStateMachineAsset content;  // son contenu à cet instant
    };

    struct Snapshot {
        std::vector<ObjectState> objects;
        int   resX = 128, resY = 128;
        float sizeX = 100.0f, sizeY = 100.0f, uvTiling = 10.0f;
        RenderMode terrainRenderMode = RenderMode::TerrainChecker;
        glm::vec4 layers{0.0f, 5.0f, 10.0f, 0.6f};
        glm::vec3 tPos{0.0f}, tScale{1.0f};
        glm::quat tOri{1.0f, 0.0f, 0.0f, 0.0f};
        std::shared_ptr<std::vector<float>> heights;
        float blendWidth = 0.85f;
        uint64_t heightsVersion = 0;
        glm::vec3 lightDirection{0.0f}, lightColor{1.0f};
        float lightIntensity = 1.0f, ambientStrength = 0.2f, shininess = 32.0f;
        std::vector<MachineState> machines;
        // la bibliothèque de matériaux : shared_ptr, la copie est légère et garde en vie 
        // un matériau supprimé tant que Ctrl+Z peut la rendre
        std::vector<std::shared_ptr<MaterialAsset>> materials;
        int layerMaterial[4] = { -1, -1, -1, -1 };  // matériau de chaque couche du terrain
        std::vector<GameAction> gameActions;
        std::vector<GameSequence> gameSequences;
    };

    // Nombre max d'actions annulables (Ctrl+Z). Au-delà, la plus ancienne est oubliée.
    static constexpr size_t UNDO_LIMIT = 50;

    std::vector<Snapshot> undoStack, redoStack;
    std::shared_ptr<std::vector<float>> heightsCache;
    uint64_t heightsCacheVersion = 0;
    bool gizmoWasUsing = false;

    Snapshot captureState();
    void applySnapshot(const Snapshot& s);
    void pushUndo();
    void pushUndo(Snapshot s);     // empile un état déjà capturé
    void undo();
    void redo();

    float exposure = 1.0f;

    enum class EditorMode { Scene, Material, Animation, Script };
    EditorMode editorMode = EditorMode::Scene;
    void setEditorMode(EditorMode m);
    void frameOrbit(const glm::vec3& center, float distance, float yaw, float pitch);

    // ---- Editeur de scripts (mode script) ----
    ScriptFolder scriptTree;                            // l'arborescence de code/
    std::vector<std::unique_ptr<ScriptTab>> scriptTabs; // les fichier opuvert, un par onglet
    int selectScriptTab = -1;                           // onglet à mettre devant à la prochaine image -1 = rien
    void refreshScriptFiles();
    void openScript(const std::string& rel);
    void drawScriptFilesPanel();
    void drawScriptEditorPanel(ImGuiID dockspaceId);
    void drawScriptFolder(const ScriptFolder& folder);  // un dossier de la liste, et ses sous dossiers

    bool saveScript(ScriptTab& tab);            // écrit le fichier : false si impossible
    void saveAllScripts();                      // tous les onglet modifiés 
    void closeAllScripts();                     // changement de projet, ferme sans enregistrer
    void createScript(const std::string& name, const std::string& model);   // code/<nom>.lua avec un modèle
    bool pickScriptModel(std::string& model);   // la liste des modèles : true quand on vient d'en chosir un
    bool writeNewScript(const std::string& rel, const std::string& model);  // écrit le fichier : false si impossible
    std::string newScriptName;                  // le nom du nouveau script
    int scriptTabToClose = -1;                    // onglet modifié dont on demande l'enregistrement (-1 si aucun)
    bool askCloseScript = false;                // la fenêtre enregitrer les modification s'ouvre si oui
    std::string modifiedScriptNames() const;     
    bool saveProject();                         // enregistre la scène et les scripts
    void openProject(const std::string& dir);   // ferme le projet actuelle et charge celui sélectionné
    std::string pendingOpenDir;                 // le projet chosi, en attendant la réponse de l'utilisateur
    void saveProjectAs(const std::string& dir); // copie le projet dans un nouveau dossier et continue dedans 
    void createProject(const std::string& dir); // écrit un projet tout neuf puis l'ouvre 
    void askNewProject();                       // ouvre le choix du dossier pour un nouveau projet
    bool creatingProject = false;               // la fenêtre du nom sert à créer (true) ou à Enregistrer sous (false)
    std::string saveAsError;                    // affiché dans la fenêtre du nom, vide si tout va bien 
    static constexpr size_t MAX_RECENT_PROJECTS = 10;
    std::vector<std::string> recentProjects;    // les derniers projets ouverts, le plus récent en 1er
    std::vector<bool> recentFound;              // même ordre : false si le dossier est introuvable 
    bool reopenLastProject = false;             // au lancement, rouvre le premier projet de la liste 
    void rememberProject(const std::string& dir);   // le met en tête de liste 
    void refreshRecentProjects();               // regarde lesquels existent encore 
    std::string drawRecentProjects();           // dessine la liste et renvoie le dossier cliqué (text vide si on a pas cliqué)
    void updateScripts();                       // à chaque image l'* et l'enregistrement auto
    void checkScript(ScriptTab& tab);           // charche les erreurs de synatxe et met la ligen en rouge
    void markScriptError(ScriptTab& tab);       // met la ligne d'erreur en rouge
    void showScriptError(const ScriptError& error);     // ouvre le script à la ligne de l'erreur 
    void checkScriptOnDisk(ScriptTab& tab);     // reagdre si un autre logiciel a changé le fichier
    void reloadScript(ScriptTab& tab);          // rempalce le etxte par celui du fichier
    double nextDiskCheck = 0.0;                 // l'ehure du prochain coup d'oeil au fichier 
    std::vector<std::string> playChangedScripts;// scripts modifié pendant le Play
    void reloadChangedScript();                 // bouton Recharger : le jeu prends les nouveaux scripts  

    std::shared_ptr<Mesh> previewSphere;
    uint32_t previewIndexCount = 0;
    glm::vec3 savedCamPos{0.0f};
    float savedCamYaw = 0.0f, savedCamPitch = 0.0f;
    float savedOrbitDistance = 10.0f;
    int animTargetIndex = -1;
    bool showTimelinePanel = true;
    void drawTimelinePanel();

    bool orbitAroundSelection = true;
    bool trackpadMode = false;      // deux doigts = orbite, Maj = déplacement, Ctrl = zoom
    EditorNavigation editorNav;     // vitesse de la caméra de l'éditeur (paramètres)
    int flyButton = -1;             // bouton qui tient le vol au gest, -1 on vole différement 
    bool maximizeOnPlay = true;     // en Play : le jeu, son HUD et la barre des menus seulement
    bool showEditorInPlay = false;  // panneaux réaffichés pendant ce Play (barre des menus)

    GameCamera gameCamera;
    GameAudio gameAudio;            // réglages audio de la scène (panneau audio)
    GameCamera gameCameraBeforPlay; // réglages rendus au Stop (les scripts peuvent les changer)
    float gameCamYaw = 0.0f;        // orientation pendant le Play
    float gameCamPitch = 0.0f;      // ... et son inclinaison, que le joueur change
    float gameCamDist = 0.0f;       // distance réelle : raccourcie par les murs 
    glm::vec2 lookDelta{ 0.0f };    // mouvement de souris de l'image, en pixels
    glm::vec3 editorCamPos{ 0.0f }; // caméra de l'éditeur, rendue au Stop
    float editorCamYaw = 0.0f, editorCamPitch = 0.0f;
    bool gameCameraActive() const;
    glm::vec3 listenerPosition() const;     // la caméra, ou la tête de la cible (listenFromTarget)
    void updateGameCamera(float dt);

    InputMap input;
    GameInput gameInput;    // actions de jeu du projet (input.json)
    PhysicsWorld physics;   // Jolt : initialisé avec l'application
    int  rebindAction = -1;    // action en cours de réassignation (-1 = aucune)
    bool rebindPad = false;    // true = on attend un bouton de manette
    bool showGameInputPanel = false;
    void drawGameInputPanel();
    int gameRebindAction = -1;      // action de jeu en cours de capture (-1 = aucune)
    int gameRebindSlot = 0;     // 0 = touche, 1 = seconde touche, 2 = bouton de manette
    std::string gameRenameOld;      // nom d'une action avant son renommage
    bool capturingKey() const { return rebindAction >= 0 || gameRebindAction >= 0; }
    // une case de touche, commune aux deux panneaux de contrôle : le bouton et sa croix pour la vider.
    // En attente, le bouton affiche l'invit à la place du nom : rien ne bouge dans le tableau
    enum class BindingClick { None, Button, Clear };
    BindingClick bindingCell(const char* id, const std::string& name, bool waiting, bool empty);
    bool frustumCullingEnabled = true;
    int  culledCount = 0;
    int  lastOrbitSelection = -999;

    void updateWorldMatrices();
    void setParent(int child, int newParent);
    void drawObjectNode(int i);

    VkDescriptorSetLayout boneLayout = VK_NULL_HANDLE;
    std::unique_ptr<Pipeline> skinnedPipeline;

    /*
    pool de BoneBuffer par objet skinné
    on ne les détruit jamais, pour ne pas épuiser le descriptor pool
    */
    std::vector<std::unique_ptr<BoneBuffer>> bonePool;
    void updateAnimations(float dt);
    std::vector<AnimationRefData> loadAnimations;
    std::vector<RemovedClipData> removedClips;   // clips supprimés, retirés à chaque chargement
    // au chargement, ce qui n'a pas trouvé son modèle ou son clip : la save le réécrit tel quel
    std::vector<AnimationRefData> missingAnimations;
    std::vector<RemovedClipData> missingInPlace;    // les clips sur place 
    std::vector<NotifyData> missingNotifies;
    // remet sur le modèle leurs anims, clips et notifies ; ce qui n'a pas de place va dans missing
    void restoreClips(const std::vector<AnimationRefData>& animations, const std::vector<RemovedClipData>& inPlace,
                      const std::vector<NotifyData>& notifies);
    std::string relinkPath;     // le modèle introuvable dont on choisit le fichier
    void relinkModel(const std::string& oldPath, const std::string& file);  // donne ce fichier à tous les objs qui l'attendaient
    void deleteClip(int meshIdx, int clipIdx);
    void setModelYUp(int meshIdx, bool on);     // recharge un modèle, redressé ou non 

    // un chemin du projet (asset/...) en chemin utilisable ; repli sur le chemin tel quel
    std::string projectPath(const std::string& rel) const;
    // crée un objet depuis sa description (scène ou prefab), sans l'ajouter à la scène.
    // keepId : garder l'id de la description (chargement) ou en donner un neuf (nouvel objet).
    // modèle introuvable : un objet sans mesh (isMissing) ; la raison est ajoutée à sceneMessage
    std::shared_ptr<SceneObject> createObject(const SceneObjectData& d, bool keepId);

    // --- prefabs : des modèles d'objets, dans assets/prefabs ---
    std::vector<std::string> prefabNames;   // les prefabs du projet, triés 
    void refreshPrefabs();
    bool createPrefab(int objectIndex, const std::string& name);
    bool deletePrefab(const std::string& name);
    std::string prefabToDelete;     // en attente de confirmation
    int instantiatePrefab(const std::string& name, const glm::vec3& position);  // index, -1 si échec
    int spawnPrefab(const std::string& name, const glm::vec3& position);    // en Play : avec physique 
    bool showPrefabsPanel = true;
    void drawPrefabsPanel();
    std::string prefabNameBuf;  // saisie du nom d'un nouveau prefab
    
    int clipToDelete = -1;  // clip en attente de confirmation
    std::vector<std::shared_ptr<AnimStateMachineAsset>> animMachines;   // assets partagés
    void saveAnimMachines();
    void loadAnimMachines();
    std::shared_ptr<AnimStateMachineAsset> findAnimMachine(const std::string& name) const;

    bool showStateMachinePanel = true;
    void drawStateMachinePanel();
    void renameAnimMachine(AnimStateMachineAsset& sm, const std::string& wanted);
    std::string smRenameBuf;    // saisie du nom en cours
    const AnimStateMachineAsset* smRenameTarget = nullptr;
    int smLastObject = -1;      // objet suivi pendant le Play
    void deleteAnimMachine(AnimStateMachineAsset* sm);
    std::vector<std::string> pendingMachineDeletes;     // fichiers à supprimer au prochain save
    const AnimStateMachineAsset* smUndoRef = nullptr;   // machine suivie par l'undo du panneau
    AnimStateMachineAsset smUndoCopy;   // son contenu avant la dernière édition

    char animFilter[64] = "";

    int animSelectedNotify = -1;
    bool animDraggingNotify = false; // on déplace la notification, pas la tête de lecture
    char animNotifyName[48] = "hit";

};