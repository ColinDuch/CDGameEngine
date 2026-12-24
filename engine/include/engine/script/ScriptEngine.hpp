#pragma once

#include <memory>
#include <string>
#include <vector>
#include <glm/vec3.hpp>
#include <functional>
#include <set>
#include <map>
#include <variant>

struct lua_State;
struct GLFWwindow;
class SceneObject;
class GameInput;
class PhysicsWorld;
class AudioSystem;
class Camera;
struct GameCamera;

// une erreur dans le script pendant le play
struct ScriptError {
    std::string path;       // relatif au projet, ex : code/main.lua
    int line = 0;           // 0 = Lua ne donne pas de ligne
    std::string message;
    int count = 1;          // combien de fois elle est arrivé'
};

// une fonctione de l'api lua, qui enregistre et la docuemnte
// les textes sont en anglais mais la trad doit fonctionné
struct LuaApiEntry {
    const char* name;               // les nom dans lua engine.leNom
    int (*function)(lua_State*);    // la fonction c++ appelée
    const char* category;           // "objets", input, "physics",...
    const char* params;             // lme contenu des paramètres
    const char* returns;            // ce qui est renvoyé "" si rien
    const char* description;        // quelques phrases pour expliqué 
    const char* example;            // une ligne d'exemple, à sopier si besoin 
};

// Un état Lua par script : le script de scène (code/main.lua) et un script
// par objet (SceneObject::scriptPath). Chaque script reçoit un global `self`
// = index de son objet (-1 pour le script de scène).
class ScriptEngine {
public:
    explicit ScriptEngine(std::vector<std::shared_ptr<SceneObject>>& objects);
    ~ScriptEngine();

    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;
    // toute l'api lua, une ligne par fonctione : sert pour enregistrer 
    // dans la doc (paneau d'aide et docs/API_LUA.md) écrit automatiquement car la flemme 
    static const std::vector<LuaApiEntry>& apiList();
    // écrit toute l'API en .md dans la langue de l'interface
    // false si le fichier n'a pas pu être écrit
    static bool writeApiMarkdown(const std::string& path);
    // lit un script sans l'éxécuter : false si il y a une erreur, avec la ligne de l'erreur et le message qui la décrit
    static bool checkSyntax(const std::string& text, const std::string& path, int& line, std::string& message);

    void setWindow(GLFWwindow* w) { windowHandle = w; }
    void setGameInput(const GameInput* g) { gameInput = g; }
    void setPhysics(PhysicsWorld* p) { physics = p; }
    void setAudio(AudioSystem* a) { audio = a; }
    void setCamera(const Camera* c) { camera = c; }
    void setGameCamera(GameCamera* g, float* yaw) { gameCamera = g; gameCamYaw = yaw; }

    // vitesse du temps (0 = pause), demande d'arrêt du Play et souris : possédées par l'app
    using CursorFn = std::function<void(bool visible)>;
    void setPlayControl(float* scale, bool* stop, CursorFn cursor) {
        timeScale = scale; stopRequest = stop; cursorFn = std::move(cursor);
    }

    // la souris dans les coordonnées du HUD (1920 x 1080), donnée avant chaque update()
    void setHudMouse(float x, float y, bool down, bool clicked) {
        hudMouseX = x; hudMouseY = y;   hudMouseDown = down; hudMouseClicked = clicked;
    }

    // navigation des boutons au clavier et à la manette : -1 monter, 1 descendre, accept = valider
    void setHudNav(int move, bool accept) { navMove = move; navAccept = accept; }

    // fait apparaître un prefab en jeu : rend l'index du nouvel objet, -1 si échec
    using SpawnFn = std::function<int(const std::string& prefab, const glm::vec3& position)>;
    void setSpawner(SpawnFn fn) { spawner = std::move(fn); }

    void loadProject(const std::string& projectDir, std::string& outStatus);
    void callStart();
    void callUpdate(float dt);
    void unload();
    void callNotify(int objectIndex, const std::string& notifyName);
    void addObjectScript(int objectIndex);   // objet apparu en jeu

    // les scipts modiifés depuis que le jeu les a chargé
    std::vector<std::string> changedScripts() const;
    // relance un script de zéro sur tous ses obj. false si il y a une faute
    bool restartScript(const std::string& path);

    // à chaque image en Play : les sons accrochés suivent leurs objet ; objet détruit ou son finit = on oublie
    void updateSounds(float dt);    // dt : durée de l'image, pour le doppler

    // sources sonores des objets (Inspecteur). Au play : toutes celles qui jouent au démarrage 
    // playObjectSound relance de début une source déjà en cours ; false si l'objet n'a pas de source
    void playStartSounds();
    bool playObjectSound(int index);
    void stopObjectSound(int index);

    bool hasScript() const { return !instances.empty(); }
    int  scriptCount() const { return static_cast<int>(instances.size()); }

    const std::string& getLog() const { return logText; }
    const std::vector<ScriptError>& getErrors() const { return errors; }

    // le HUD est pensé pour un écran virtuel de 1920 x 1080 pixels (le Full HD, le plus courant) ;
    // drawHud l'étire à la taille réelle de la fenêtre. Les scripts placent tout dans ces unités-là
    static constexpr float HUD_WIDTH  = 1920.0f;
    static constexpr float HUD_HEIGHT = 1080.0f;
    // le script de scène, le seul qui n'est pas ataché à un objet
    static constexpr const char* MAIN_SCRIPT = "code/main.lua";

    // HUD : ce que les scripts affichent à cette image, en pixels d'un écran 1920 x 1080,
    // dans l'ordre des appels : un rectangle puis texte, le texte est devant 
    struct HudItem {
        enum class Kind { Text, Rect, Image };
        Kind kind = Kind::Text;
        float x = 0.0f, y = 0.0f;
        float w = 0.0f, h = 0.0f;   // rectangle et image 
        float rounding = 0.0f;      // rectangle : rayon des coins
        float size = 32.0f;         // texte : hauteur en pixels
        float align = 0.0f;         // texte : 0 gauche, 0.5 centre, 1 droite (x est ce point-là)
        float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
        std::string text;   // texte, ou chemin de l'image dans le projet
    };
    const std::vector<HudItem>& getHudItems() const { return hudItems; }
    

    void clearLog() { logText.clear(); }
    void clearErrors() { errors.clear(); }

private:
    struct Instance {
        lua_State* L = nullptr;
        int objectIndex = -1;      // -1 = script de scène
        std::string path;
        bool ok = false;
    };

    bool openScript(const std::string& path, int objectIndex);
    void startInstance(Instance& in);
    void startPending();
    void addError(const std::string& path, std::string message);    // ajoute à la liste, ou compte si elle y est déjà 
    bool instanceActive(const Instance& in) const;  // son objet n'a pas été détruit
    void registerApi(lua_State* L);

    static SceneObject* objectAt(lua_State* L, int argIndex);
    static int api_count(lua_State* L);
    static int api_find(lua_State* L);
    static int api_setShared(lua_State* L);
    static int api_getShared(lua_State* L);
    static int api_getPosition(lua_State* L);
    static int api_setPosition(lua_State* L);
    static int api_getRotation(lua_State* L);
    static int api_setRotation(lua_State* L);
    static int api_log(lua_State* L);
    static int api_isKeyDown(lua_State* L);
    static int api_setBool(lua_State* L);
    static int api_setFloat(lua_State* L);
    static int api_setTrigger(lua_State* L);
    static int api_getAnimState(lua_State* L);
    static int api_isActionDown(lua_State* L);
    static int api_wasActionPressed(lua_State* L);
    static int api_wasActionReleased(lua_State* L);
    static int api_getActionValue(lua_State* L);
    static int api_getAxis(lua_State* L);
    static int api_wasSequenceDone(lua_State* L);
    static int api_move(lua_State* L);
    static int api_jump(lua_State* L);
    static int api_isGrounded(lua_State* L);
    static int api_getVelocity(lua_State* L);
    static int api_getCameraYaw(lua_State* L);
    static int api_addForce(lua_State* L);
    static int api_addImpulse(lua_State* L);
    static int api_setVelocity(lua_State* L);
    static int api_raycast(lua_State* L);
    static int api_setCameraMode(lua_State* L);
    static int api_setCameraTarget(lua_State* L);
    static int api_setCameraDistance(lua_State* L);
    static int api_setCameraYaw(lua_State* L);
    static int api_destroy(lua_State* L);
    static int api_exists(lua_State* L);
    static int api_spawn(lua_State* L);
    static int api_hudText(lua_State* L);
    static int api_hudRect(lua_State* L);
    static int api_hudImage(lua_State* L);
    static int api_hudButton(lua_State* L);
    static int api_setTimeScale(lua_State* L);
    static int api_getTimeScale(lua_State* L);
    static int api_setCursorVisible(lua_State* L);
    static int api_quit(lua_State* L);
    static int api_playSound(lua_State* L);
    static int api_playSoundAt(lua_State* L);
    static int api_playSoundOn(lua_State* L);
    static int api_stopSound(lua_State* L);
    static int api_playObjectSound(lua_State* L);
    static int api_stopObjectSound(lua_State* L);
    static int api_playMusic(lua_State* L);
    static int api_stopMusic(lua_State* L);
    static int api_setVolume(lua_State* L);
    static int api_getVolume(lua_State* L);
    static int api_setCameraSensitivity(lua_State* L);
    static int api_getCameraSensitivity(lua_State* L);
    static int api_setCameraInvertY(lua_State* L);
    static int api_setListenFromTarget(lua_State* L);

    std::vector<Instance> instances;
    std::vector<Instance> pending;      // ouverts pendant une boucle : rejoignent instances à la fin
    std::string projectRoot;
    std::vector<std::shared_ptr<SceneObject>>& objects;
    GLFWwindow* windowHandle = nullptr;
    const GameInput* gameInput = nullptr;
    PhysicsWorld* physics = nullptr;
    AudioSystem* audio = nullptr;
    std::set<std::string> reportedSounds;   // sons introuvables déjà signalés : une ligne, pas une par image
    // sons accrochés à un objet par playSoundOn : updateSound() les déplace vace lui
    struct AttachedSound { 
        int soundId;
        int objectIndex;
        bool fromSource = false;        // la source de l'objet (et non un playSoundOn)
    };
    std::vector<AttachedSound> attachedSounds;
    const Camera* camera = nullptr;
    GameCamera* gameCamera = nullptr;
    float* gameCamYaw = nullptr;
    SpawnFn spawner;
    float* timeScale = nullptr;
    bool* stopRequest = nullptr;
    CursorFn cursorFn;
    float hudMouseX = -1.0f, hudMouseY = -1.0f;     // -1 : souris capturée, pas sur le HUD
    bool hudMouseDown = false;
    bool hudMouseClicked = false;
    int navMove = 0;            // donné avant update(), appliqué au début de callUpdate
    bool navAccept = false;
    int navFocus = -1;          // bouton choisi au clavier ou à la manette, -1 : aucun
    int buttonCount = 0;        // boutons dessinés à cette image, dans l'ordre des appels
    std::string logText;
    std::vector<ScriptError> errors;        // les erreurs dpuis le dernier play
    std::map<std::string, std::string> loadedCode;  // chemin -> texte utilisé par le jeu
    std::vector<HudItem> hudItems;
    // une valeur partagée entre les scripts : un seul de ces types à la fois 
    using SharedValue = std::variant<bool, long long, double, std::string>;
    std::map<std::string, SharedValue> sharedValues;     // nom -> valeur, vidé au Stop
};