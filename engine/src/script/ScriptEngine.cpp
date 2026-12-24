#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <engine/script/ScriptEngine.hpp>

#include <engine/audio/AudioSystem.hpp>

#include <engine/core/Localization.hpp>
#include <engine/core/GameInput.hpp>
#include <engine/core/GameCamera.hpp>
#include <engine/core/InputMap.hpp>
#include <engine/core/FileUtils.hpp>

#include <engine/physics/PhysicsWorld.hpp>

#include <engine/renderer/SceneObject.hpp>
#include <engine/renderer/Camera.hpp>

extern "C" {
    #include <lua.h>
    #include <lualib.h>
    #include <lauxlib.h>
}

#include <cctype>
#include <filesystem>
#include <string>
#include <algorithm>

/* 
---------------------------------------------------------------------------
    Helpers internes
---------------------------------------------------------------------------
*/
namespace {

    ScriptEngine* selfFromUpvalue(lua_State* L) {
        return static_cast<ScriptEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
    }

    std::string luaError(lua_State* L) {
        const char* m = lua_tostring(L, -1);
        return m ? std::string(m) : std::string(Lang::tr("unknown Lua error"));
    }

    // "code/exemple.lua:12: le message" on cherche le nombre entre deux :
    void cutErrorLine(std::string& message, int& line) {
        line = 0;
        for (size_t p = message.find(':'); p != std::string::npos; p = message.find(':', p + 1)) {
            size_t end = p + 1;
            while (end < message.size() && std::isdigit(static_cast<unsigned char>(message[end]))) ++end;
            if (end > p + 1 && message.compare(end, 2, ": ") == 0) {
                line = std::stoi(message.substr(p + 1, end - p - 1));
                message.erase(0, end + 2);      // on ne garde que le message 
                break;
            }
        }
    }

    int keyFromName(const std::string& n) {
        // une lettre : la touche qui la porte sue ce clavier (AZERTY ou QUERTY)
        if (n.size() == 1) return InputMap::keyForChar(n[0]);
        std::string s;
        for (char c : n) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (s == "space") return GLFW_KEY_SPACE;
        if (s == "shift") return GLFW_KEY_LEFT_SHIFT;
        if (s == "ctrl" || s == "control") return GLFW_KEY_LEFT_CONTROL;
        if (s == "alt") return GLFW_KEY_LEFT_ALT;
        if (s == "tab") return GLFW_KEY_TAB;
        if (s == "escape" || s == "esc") return GLFW_KEY_ESCAPE;
        if (s == "enter" || s == "return") return GLFW_KEY_ENTER;
        if (s == "up") return GLFW_KEY_UP;
        if (s == "down") return GLFW_KEY_DOWN;
        if (s == "left") return GLFW_KEY_LEFT;
        if (s == "right") return GLFW_KEY_RIGHT;
        return -1;
    }

} // namespace

/*
---------------------------------------------------------------------------
    Cycle de vie
---------------------------------------------------------------------------
*/
ScriptEngine::ScriptEngine(std::vector<std::shared_ptr<SceneObject>>& objects)
    : objects(objects) {}

ScriptEngine::~ScriptEngine() {
    unload();
}

void ScriptEngine::unload() {
    for (auto& in : instances) {
        if (in.L) lua_close(in.L);
    }
    instances.clear();
    for (auto& in : pending) {
        if (in.L) lua_close(in.L);
    }
    pending.clear();
    hudItems.clear();
    sharedValues.clear();
    reportedSounds.clear();   
    attachedSounds.clear();     // les sons eux-mêmes sont arrêtés par AudioSystem::stopAll au Stop
}

// position monde d'un objet. Sans parent, c'est sa position, à jour ; avec un parent, on prend
// sa matrice monde, calculée à l'image précédente (un retard de quelques millisecondes, inaudible)
static glm::vec3 worldPositionOf(const SceneObject& o) {
    return o.parent < 0 ? o.position : glm::vec3(o.getModelMatrix()[3]);
}

void ScriptEngine::updateSounds(float dt) {
    if (!audio) return;
    for (auto it = attachedSounds.begin(); it != attachedSounds.end(); ) {
        const bool objectExists = it->objectIndex >= 0 && it->objectIndex < static_cast<int>(objects.size())
                               && objects[it->objectIndex]->active;
        if (!objectExists || !audio->isSoundPlaying(it->soundId)) {
            audio->stopSound(it->soundId);      // objet détruit : son coupé ; son fini : rien à faire
            it = attachedSounds.erase(it);
        } else {
            audio->setSoundPosition(it->soundId, worldPositionOf(*objects[it->objectIndex]), dt);
            ++it;
        }
    }
}

void ScriptEngine::playStartSounds() {
    for (int i = 0; i < static_cast<int>(objects.size()); ++i) {
        if (objects[i]->sound.playOnStart) playObjectSound(i);
    }
}

bool ScriptEngine::playObjectSound(int index) {
    if (!audio || index < 0 || index >= static_cast<int>(objects.size())) return false;
    const SceneObject& o = *objects[index];
    if (o.sound.empty() || !o.active) return false;

    stopObjectSound(index);     // relnacer = recommencer du début, pas de supersposer deux fois le même son
    const std::string path = (std::filesystem::path(projectRoot) / o.sound.path).string();
    const int id = audio->playSoundTracked(path, worldPositionOf(o), o.sound.options);
    if (id == 0) {
        if (audio->isReady() && reportedSounds.insert(o.sound.path).second) {
            logText += Lang::fmt("Sound source of '%s': cannot read '%s'", o.name.c_str(), o.sound.path.c_str()) + "\n";
        }
        return false;
    }
    attachedSounds.push_back({ id, index, true });      // il suit l'objet, et se coupe si il est détruit
    return true;
}

void ScriptEngine::stopObjectSound(int index) {
    if (!audio) return;
    // erase_if (c++20) : retire de la liste chaque élément pour lequel la lambda répond vrai
    std::erase_if(attachedSounds, [&](const AttachedSound& s) {
        if (s.objectIndex != index || !s.fromSource) return false;
        audio->stopSound(s.soundId);
        return true;
    });
}

/*
--------------------------------------------------------------------------
 API exposée à Lua (table globale "Engine")
---------------------------------------------------------------------------
*/
void ScriptEngine::registerApi(lua_State* L) {
    lua_newtable(L);   // Engine = {}

    auto reg = [&](const char* name, lua_CFunction fn) {
        lua_pushstring(L, name);
        lua_pushlightuserdata(L, this);   // upvalue : l'instance du moteur
        lua_pushcclosure(L, fn, 1);
        lua_settable(L, -3);
    };

    // chaque fonction de la liste devient Engine.sonNom dans lua
    for (const LuaApiEntry& entry : apiList()) {
        reg(entry.name, entry.function);
    }
    lua_setglobal(L, "Engine");
}

SceneObject* ScriptEngine::objectAt(lua_State* L, int argIndex) {
    ScriptEngine* self = selfFromUpvalue(L);
    int i = static_cast<int>(luaL_checkinteger(L, argIndex));
    if (i < 0 || i >= static_cast<int>(self->objects.size())) {
        luaL_error(L, Lang::tr("invalid object index: %d"), i);
        return nullptr;   // inatteignable (luaL_error saute)
    }
    return self->objects[i].get();
}

int ScriptEngine::api_count(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    lua_pushinteger(L, static_cast<lua_Integer>(self->objects.size()));
    return 1;
}

// find("Joueur") : l'index du premier objet qui porte ce nom, nil si jamais il n'y en a pas 
int ScriptEngine::api_find(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const char* name = luaL_checkstring(L, 1);
    for (size_t i = 0; i < self->objects.size(); ++i) {
        const SceneObject& o = *self->objects[i];
        if (o.active && o.name == name) {       // un objet détruit ne compte pas 
            lua_pushinteger(L, static_cast<lua_Integer>(i));
            return 1;
        }
    }
    lua_pushnil(L);
    return 1;
}

int ScriptEngine::api_getPosition(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    lua_pushnumber(L, o->position.x);
    lua_pushnumber(L, o->position.y);
    lua_pushnumber(L, o->position.z);
    return 3;
}

int ScriptEngine::api_setPosition(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    o->position = glm::vec3(
        static_cast<float>(luaL_checknumber(L, 2)),
        static_cast<float>(luaL_checknumber(L, 3)),
        static_cast<float>(luaL_checknumber(L, 4)));
    return 0;
}

int ScriptEngine::api_getRotation(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    glm::vec3 e = o->getEulerDegrees();
    lua_pushnumber(L, e.x);
    lua_pushnumber(L, e.y);
    lua_pushnumber(L, e.z);
    return 3;
}

int ScriptEngine::api_setRotation(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    o->setEulerDegrees(glm::vec3(
        static_cast<float>(luaL_checknumber(L, 2)),
        static_cast<float>(luaL_checknumber(L, 3)),
        static_cast<float>(luaL_checknumber(L, 4))));
    return 0;
}

int ScriptEngine::api_log(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    self->logText += luaL_checkstring(L, 1);
    self->logText += "\n";
    return 0;
}

int ScriptEngine::api_isKeyDown(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const char* name = luaL_checkstring(L, 1);
    int key = keyFromName(name);
    if (key < 0) return luaL_error(L, Lang::tr("unknown key: %s"), name);

    bool down = self->windowHandle && glfwGetKey(self->windowHandle, key) == GLFW_PRESS;
    lua_pushboolean(L, down ? 1 : 0);
    return 1;
}

int ScriptEngine::api_setBool(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    const char* name = luaL_checkstring(L, 2);
    if (!o->stateMachine.setBool(name, lua_toboolean(L, 3) != 0))
        return luaL_error(L, Lang::tr("setBool: no Bool parameter '%s'"), name);
    return 0;
}

int ScriptEngine::api_setFloat(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    const char* name = luaL_checkstring(L, 2);
    if (!o->stateMachine.setFloat(name, static_cast<float>(luaL_checknumber(L, 3))))
        return luaL_error(L, Lang::tr("setFloat: no Float parameter '%s'"), name);
    return 0;
}

int ScriptEngine::api_setTrigger(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    const char* name = luaL_checkstring(L, 2);
    if (!o->stateMachine.setTrigger(name))
        return luaL_error(L, Lang::tr("setTrigger: no Trigger parameter '%s'"), name);
    return 0;
}

int ScriptEngine::api_getAnimState(lua_State* L) {
    SceneObject* o = objectAt(L, 1);
    const char* state = o->stateMachine.currentStateName();
    if (state) lua_pushstring(L, state);
    else lua_pushnil(L);
    return 1;
}

/*
---------------------------------------------------------------------------
Actions de jeu (input.json) : clavier et manette confondus
---------------------------------------------------------------------------
*/
namespace {
    // index de l'action nommée à l'argument arg, erreur Lua si inconnue
    int actionArg(lua_State* L, const GameInput* in, int arg) {
        const char* name = luaL_checkstring(L, arg);
        int a = in ? in->find(name) : -1;
        if (a < 0) luaL_error(L, Lang::tr("unknown action: %s"), name);
        return a;
    }
}

int ScriptEngine::api_isActionDown(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    int a = actionArg(L, in, 1);
    lua_pushboolean(L, in->isDown(a) ? 1 : 0);
    return 1;
}

int ScriptEngine::api_wasActionPressed(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    int a = actionArg(L, in, 1);
    lua_pushboolean(L, in->wasPressed(a) ? 1 : 0);
    return 1;
}

int ScriptEngine::api_wasActionReleased(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    int a = actionArg(L, in, 1);
    lua_pushboolean(L, in->wasReleased(a) ? 1 : 0);
    return 1;
}

int ScriptEngine::api_getActionValue(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    int a = actionArg(L, in, 1);
    lua_pushnumber(L, in->value(a));
    return 1;
}

// getAxis("move_left", "move_right") : -1..1, analogique au stick
int ScriptEngine::api_getAxis(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    int negative = actionArg(L, in, 1);
    int positive = actionArg(L, in, 2);
    lua_pushnumber(L, in->value(positive) - in->value(negative));
    return 1;
}

// wasSequenceDone("exemple") : vrai à l'image où la dernière étape est faite
int ScriptEngine::api_wasSequenceDone(lua_State* L) {
    const GameInput* in = selfFromUpvalue(L)->gameInput;
    const char* name = luaL_checkstring(L, 1);
    const int s = in ? in->findSequence(name) : -1;
    if (s < 0) return luaL_error(L, Lang::tr("unknown sequence: %s"), name);
    lua_pushboolean(L, in->sequenceDone(s) ? 1 : 0);
    return 1;
}

/*
---------------------------------------------------------
Personnage (Physique : personnage dans l'inspecteur)
---------------------------------------------------------
*/

namespace   {
    // l'objet à l'argument 1, qui doit être un personnage 
    uint32_t characterArg(lua_State* L, PhysicsWorld* physics, SceneObject* o) {
        if (!physics || !physics->isCharacter(o->id))
            luaL_error(L, Lang::tr("'%s' is not a Character (Physics, in the Inspector)"), o->name.c_str());
        return o->id;
    }
}

// move(self, vx, vy) : vitesse horizontale voulue en m/s, axes du monde
int ScriptEngine::api_move(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    const uint32_t id = characterArg(L, physics, objectAt(L, 1));
    physics->setCharacterMove(id, glm::vec2(static_cast<float>(luaL_checknumber(L, 2)),
        static_cast<float>(luaL_checknumber(L, 3))));
    return 0;
}

// jump(self, vitesse) : saute si le personnage est au sol
int ScriptEngine::api_jump(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    const uint32_t id = characterArg(L, physics, objectAt(L, 1));
    physics->characterJump(id, static_cast<float>(luaL_checknumber(L, 2)));
    return 0;
}

int ScriptEngine::api_isGrounded(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    const uint32_t id = characterArg(L, physics, objectAt(L, 1));
    lua_pushboolean(L, physics->isCharacterGrounded(id) ? 1 : 0);
    return 1;
}

// getVelocity(i) : vx, vy, vz en m/s ; 0, 0, 0 pour un objet sans physique
int ScriptEngine::api_getVelocity(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    SceneObject* o = objectAt(L, 1);
    glm::vec3 v(0.0f);
    if (physics) physics->getVelocity(o->id, v);
    lua_pushnumber(L, v.x);
    lua_pushnumber(L, v.y);
    lua_pushnumber(L, v.z);
    return 3;
}

// getCameraYaw() : orientation horizontale de la caméra, en degrés (0 = vers +X, 90 = vers +Y)
// sert à déplacer un personnage par rapport à ce que voit le joueur 
int ScriptEngine::api_getCameraYaw(lua_State* L) {
    const Camera* camera = selfFromUpvalue(L)->camera;
    lua_pushnumber(L, camera ? camera->getYaw() : 0.0f);
    return 1;
}

/*
---------------------------------------------------------------------------
Corps dynamique (Physique : Dynamique dans l'inspecteur)
---------------------------------------------------------------------------
*/

namespace {
    // l'objet à l'argument 1, qui doit avoir un corps dynamique ; puis un vecteur en arguments 2 à 4
    uint32_t dynamicArg(lua_State* L, PhysicsWorld* physics, SceneObject* o, glm::vec3& v) {
        if (!physics || !physics->isDynamic(o->id))
            luaL_error(L, Lang::tr("'%s' is not a Dynamic body (Physics, in the Inspector)"), o->name.c_str());
        v = glm::vec3(static_cast<float>(luaL_checknumber(L, 2)),
            static_cast<float>(luaL_checknumber(L, 3)),
            static_cast<float>(luaL_checknumber(L, 4)));
        return o->id;
    }
}

// addForce(i, fx, fy, fz) : force en newtons, à redonner à chaque image (propulseur, vent)
int ScriptEngine::api_addForce(lua_State* L) {
    PhysicsWorld* physics =selfFromUpvalue(L)->physics;
    glm::vec3 f;
    const uint32_t id = dynamicArg(L, physics, objectAt(L, 1), f);
    physics->addForce(id, f);
    return 0;
}

// addImpulse(i, ix, iy, iz) : coup instantané en N.s (vitesse gagnée = impulsion / masse)
int ScriptEngine::api_addImpulse(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    glm::vec3 j;
    const uint32_t id = dynamicArg(L, physics, objectAt(L, 1), j);
    physics->addImpulse(id, j);
    return 0;  
}

// setVelocity(i, vx, vy, vz) : impose la vitesse en m/s
int ScriptEngine::api_setVelocity(lua_State* L) {
    PhysicsWorld* physics = selfFromUpvalue(L)->physics;
    glm::vec3 v;
    const uint32_t id = dynamicArg(L, physics, objectAt(L, 1), v);
    physics->setVelocity(id, v);
    return 0;
}

// raycast(ox, oy, oz, dx, dy, dz, distanceMax)
//  rien touché : false 
//  sinon : true, distance, x, y, z (point), nx, ny, nz (normale), objet (-1 = terrain)
int ScriptEngine::api_raycast(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const glm::vec3 origin(static_cast<float>(luaL_checknumber(L, 1)), static_cast<float>(luaL_checknumber(L, 2)), 
                            static_cast<float>(luaL_checknumber(L, 3)));
    const glm::vec3 dir(static_cast<float>(luaL_checknumber(L, 4)), static_cast<float>(luaL_checknumber(L, 5)),
                        static_cast<float>(luaL_checknumber(L, 6)));
    constexpr double DEFAULT_RAY_DISTANCE = 100.0;      // portée si le script ne la donne pas (mètres)
    const float maxDistance = static_cast<float>(luaL_optnumber(L, 7, DEFAULT_RAY_DISTANCE));
    const PhysicsWorld::RayHit hit =self->physics ? self->physics->raycast(origin, dir, maxDistance)
                                : PhysicsWorld::RayHit{};

    if (!hit.hit) {
        lua_pushboolean(L, 0);
        return 1;
    }

    // l'id stable redevient l'index que les scripts utilisent
    int index = -1;
    for (size_t i = 0; i < self->objects.size(); i++) {
        if (self->objects[i]->id == hit.objectId) {
            index = static_cast<int>(i);
            break;
        }
    }

    // 9 valeurs rendues à Lua : touché, distance, point (3), normal (3), objet.
    constexpr int RAYCAST_RESULTS = 9;
    lua_pushboolean(L,1);
    lua_pushnumber(L, hit.distance);
    lua_pushnumber(L, hit.point.x);     lua_pushnumber(L, hit.point.y);     lua_pushnumber(L, hit.point.z);
    lua_pushnumber(L, hit.normal.x);    lua_pushnumber(L, hit.normal.y);    lua_pushnumber(L, hit.normal.z);
    lua_pushinteger(L, index);
    return RAYCAST_RESULTS;
}


/*
---------------------------------------------------------------------------
Caméra de jeu (panneau Camera) : les réglages d'avant le Play reviennent au Stop
---------------------------------------------------------------------------
*/
// setCameraMode("third_person") : "editor", "third_person", "first_person" ou "top_down"
int ScriptEngine::api_setCameraMode(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const char* name = luaL_checkstring(L, 1);
    if (!self->gameCamera || !GameCamera::modeFromName(name, self->gameCamera->mode))
        return luaL_error(L, Lang::tr("unknown camera mode: %s"), name);
    return 0;
}

// setCameraTarget(i) : l'objet que la caméra suit
int ScriptEngine::api_setCameraTarget(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    SceneObject* o = objectAt(L, 1);
    if (self->gameCamera) self->gameCamera->targetId = o->id;
    return 0;
}

// setCameraDistance(mètres)
int ScriptEngine::api_setCameraDistance(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const float d = static_cast<float>(luaL_checknumber(L, 1));
    if (self->gameCamera) self->gameCamera->distance = std::max(d, 0.5f);
    return 0;
}

// setCameraYaw(degrés) : oriente la caméra, par exemple derrière le personnage
int ScriptEngine::api_setCameraYaw(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->gameCamYaw) *self->gameCamYaw = static_cast<float>(luaL_checknumber(L, 1));
    return 0;
}


// setCameraSensitivity(souris, stick) : degrés par pixel et degrés par seconde.
// Le stick est facultatif : setCameraSensitivity(0.2) ne change que la souris.
// Comme les autres réglages de camera, la valeur du panneau Camera revient au Stop
int ScriptEngine::api_setCameraSensitivity(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (!self->gameCamera) return 0;
    self->gameCamera->mouseSensitivity = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 1)));
    if (!lua_isnoneornil(L, 2)) {
        self->gameCamera->stickSpeed = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 2)));
    }
    return 0;
}

// getCameraSensitivity() -> souris, stick : pour afficher les valeurs dans un menu d'options
int ScriptEngine::api_getCameraSensitivity(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const GameCamera defaults;
    const GameCamera& g = self->gameCamera ? *self->gameCamera : defaults;
    lua_pushnumber(L, g.mouseSensitivity);
    lua_pushnumber(L, g.stickSpeed);
    return 2;
}

// setCameraInvertY(true) : pousser vers le haut fait regarder en bas
int ScriptEngine::api_setCameraInvertY(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->gameCamera) self->gameCamera->invertY = lua_toboolean(L, 1) != 0;
    return 0;
}

// setListenFromTarget(true) : on entend depuis la tête du personnage suivi, et non depuis la caméra
int ScriptEngine::api_setListenFromTarget(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->gameCamera) self->gameCamera->listenFromTarget = lua_toboolean(L, 1) != 0;
    return 0;
}

/*
---------------------------------------------------------------------------
Créer et détruire en jeu
---------------------------------------------------------------------------
*/
// destroy(i) : l'objet disparaît (écran, physique, script) : il revient au Stop
// Sa place reste occupée : les index des autres objets ne bougent pas.
int ScriptEngine::api_destroy(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    SceneObject* o = objectAt(L, 1);
    if (!o->active) return 0;       // déjà détruit
    o->active = false;
    if (self->physics) self->physics->removeBody(o->id);
    return 0;
}

// exists(i) : faux si l'objet a été détruit (ou si l'index n'existe pas) 
int ScriptEngine::api_exists(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const lua_Integer i = luaL_checkinteger(L, 1);
    const bool ok = i >= 0 && i < static_cast<lua_Integer>(self->objects.size()) && self->objects[i]->active;
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

// spawn("Balle", x, y, z) : fait apparaître un prefab, rend l'index du nouvel objet (null si échec)
int ScriptEngine::api_spawn(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const char* name = luaL_checkstring(L, 1);
    const glm::vec3 pos(static_cast<float>(luaL_checknumber(L, 2)), 
                        static_cast<float>(luaL_checknumber(L, 3)),
                        static_cast<float>(luaL_checknumber(L, 4)));

    const int index = self->spawner ? self->spawner(name, pos) : -1;
    if (index < 0) {
        self->logText += Lang::fmt("spawn: prefab '%s' unavailable", name) + "\n";
        lua_pushnil(L);
        return 1;
    }
    if (self->objects[index]->sound.playOnStart) self->playObjectSound(index);  // sa source part avec lui
    lua_pushinteger(L, index);
    return 1;
}

/*
---------------------------------------------------------------------------
HUD : redessiné à chaque image par update(), effacé au début de la suivante
---------------------------------------------------------------------------
*/
// hudText(x, y, "texte", taille, r, g, b, a) : pixels d'un écran 1920 x 1080, couleurs de 0 à 1
// taille 32 et blanc opaque si absents. "center" ou "right" : x est le milieu ou le bord droit
int ScriptEngine::api_hudText(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    HudItem t;
    t.kind = HudItem::Kind::Text;
    t.x = static_cast<float>(luaL_checknumber(L, 1));
    t.y = static_cast<float>(luaL_checknumber(L, 2));
    t.text = luaL_checkstring(L, 3);
    t.size = luaL_optnumber(L, 4, 32.0);
    t.r = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    t.g = static_cast<float>(luaL_optnumber(L, 6, 1.0));
    t.b = static_cast<float>(luaL_optnumber(L, 7, 1.0));
    t.a = static_cast<float>(luaL_optnumber(L, 8, 1.0));

    const std::string align = luaL_optstring(L, 9, "left");
    if (align == "center") t.align = 0.5f;
    else if (align == "right") t.align = 1.0f;

    self->hudItems.push_back(t);
    return 0;
}

// hudRect(x, y, largeur, hauteur, r, g, b, a, arrondi) : rectangle plein
// blanc opaque et coins droits si absents
int ScriptEngine::api_hudRect(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    HudItem t;
    t.kind = HudItem::Kind::Rect;
    t.x = static_cast<float>(luaL_checknumber(L, 1));
    t.y = static_cast<float>(luaL_checknumber(L, 2));
    t.w = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 3)));   // une barre vide : largeur 0
    t.h = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 4)));
    t.r = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    t.g = static_cast<float>(luaL_optnumber(L, 6, 1.0));
    t.b = static_cast<float>(luaL_optnumber(L, 7, 1.0));
    t.a = static_cast<float>(luaL_optnumber(L, 8, 1.0));
    t.rounding = std::max(0.0f, static_cast<float>(luaL_optnumber(L, 9, 0.0)));
    self->hudItems.push_back(t);
    return 0;
}

// hudImage(x, y, largeur, hauteur, "asset/ui/coeur.png", r, g, b, a) : chemin relatif au projet
// la couleur teinte l'image (blanc opaque si absente : l'image telle quelle) 
int ScriptEngine::api_hudImage(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    HudItem t;
    t.kind = HudItem::Kind::Image;
    t.x = static_cast<float>(luaL_checknumber(L, 1));
    t.y = static_cast<float>(luaL_checknumber(L, 2));
    t.w = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 3)));
    t.h = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 4)));
    t.text = luaL_checkstring(L, 5);
    t.r = static_cast<float>(luaL_optnumber(L, 6, 1.0));
    t.g = static_cast<float>(luaL_optnumber(L, 7, 1.0));
    t.b = static_cast<float>(luaL_optnumber(L, 8, 1.0));
    t.a = static_cast<float>(luaL_optnumber(L, 9, 1.0));
    self->hudItems.push_back(t);
    return 0;
}

// apparence des boutons du HUD : tout est ici, pour changer le style à un seul endroit
namespace {
    constexpr float BUTTON_BORDER = 3.0f;               // épaisseur du liseré de survol, en pixel du HUD
    constexpr float BUTTON_BORDER_OPACITY = 0.85f;      // liseré blanc, presque opaque 
    constexpr float BUTTON_ROUNDING = 0.2f;             // rayon des coins, en fraction de la hauteur du bouton
    constexpr float BUTTON_LABEL_SIZE = 0.5f;           // taille du texte si le script n'en donne pas : la moitié de la hauteur
    constexpr float BUTTON_GREY_IDLE = 0.12f;           // gris du fond, de 0 (noir) à 1 (blanc) : au repos...
    constexpr float BUTTON_GREY_HOVER = 0.28f;          // ...survolé ou choisi à la manette : plus clair...
    constexpr float BUTTON_GREY_PRESSED = 0.06f;        // ...enfoncé : le plus sombre, comme s'il s'enfonçait
    constexpr float BUTTON_BLUE_TINT = 1.15f;           // un peu plus de bleu que de rouge et de vert : un gris froid
    constexpr float BUTTON_OPACITY = 0.85f;             // le jeu se devine à travers le bouton
}

// hudButton(x, y, largeur, hauteur, "Texte", taille) : dessine un bouton.
// Rend deux booléens : cliqué à cette image, survolé. Taille du texte : la moitié de la hauteur si absente
int ScriptEngine::api_hudButton(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const float w = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 3)));
    const float h = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 4)));
    const char* label = luaL_checkstring(L, 5);
    const float size = static_cast<float>(luaL_optnumber(L, 6, h * BUTTON_LABEL_SIZE));

    // la souris est-elle dans le rectangle du bouton ? (coordonnées du HUD)
    const bool mouseOver = self->hudMouseX >= x && self->hudMouseX <= x + w
                        && self->hudMouseY >= y && self->hudMouseY <= y + h;
    const int me = self->buttonCount++;            // le numéro de ce bouton dans l'image : 0, 1, 2...
    if (mouseOver) self->navFocus = me;            // la souris et la manette partagent le même choix
    const bool hover = mouseOver || me == self->navFocus;
    const bool pressed = mouseOver && self->hudMouseDown;
    const bool clicked = (mouseOver && self->hudMouseClicked) || (me == self->navFocus && self->navAccept);

    if (hover) {        // liseré : un rectangle blanc un peu plus grand, dessiné AVANT le fond, donc derrière
        HudItem border;
        border.kind = HudItem::Kind::Rect;
        border.x = x - BUTTON_BORDER;
        border.y = y - BUTTON_BORDER;
        border.w = w + 2.0f * BUTTON_BORDER;        // il déborde des deux côtés
        border.h = h + 2.0f * BUTTON_BORDER;
        border.rounding = h * BUTTON_ROUNDING + BUTTON_BORDER;
        border.a = BUTTON_BORDER_OPACITY;
        self->hudItems.push_back(border);
    }

    HudItem bg;
    bg.kind = HudItem::Kind::Rect;
    bg.x = x; bg.y = y; bg.w = w; bg.h = h;
    bg.rounding = h * BUTTON_ROUNDING;
    const float grey = pressed ? BUTTON_GREY_PRESSED : (hover ? BUTTON_GREY_HOVER : BUTTON_GREY_IDLE);
    bg.r = grey;
    bg.g = grey;
    bg.b = grey * BUTTON_BLUE_TINT;
    bg.a = BUTTON_OPACITY;
    self->hudItems.push_back(bg);

    HudItem text;                                   // le texte, centré dans le bouton
    text.kind = HudItem::Kind::Text;
    text.x = x + w * 0.5f;                          // milieu horizontal...
    text.y = y + (h - size) * 0.5f;                 // ...et vertical : autant de marge au-dessus qu'en dessous
    text.size = size;
    text.align = 0.5f;                              // aligné sur son centre
    text.text = label;
    self->hudItems.push_back(text);

    lua_pushboolean(L, clicked ? 1 : 0);
    lua_pushboolean(L, hover ? 1 : 0);
    return 2;
}

/*
---------------------------------------------------------------------------
Déroulement du jeu : pause, ralenti, souris, fin du Play
---------------------------------------------------------------------------
*/
// setTimeScale(s) : 1 normal, 0.3 ralenti, 0 pause. Le dt d'update(), la physique et les animations suivent ;
// update() est toujours appelé (avec dt = 0 en pause) pour lire les touches et dessiner le HUD
int ScriptEngine::api_setTimeScale(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->timeScale) *self->timeScale = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 1)));
    return 0;
}

int ScriptEngine::api_getTimeScale(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    lua_pushnumber(L, self->timeScale ? *self->timeScale : 1.0f);
    return 1;
}

// setCursorVisible(true) : la souris est libre pour cliquer sur les boutons, la caméra ne tourne plus
int ScriptEngine::api_setCursorVisible(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->cursorFn) self->cursorFn(lua_toboolean(L, 1) != 0);
    return 0;
}

// quit() : fin du jeu. Dans l'éditeur, comme stop, à la fin de l'image (jamais au milieu des scripts)
int ScriptEngine::api_quit(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->stopRequest) *self->stopRequest = true;
    return 0;
}

/*
--------------------------------------------------------------------------
Son
--------------------------------------------------------------------------
*/

// définie un peu plus bas ; cette déclaration suffit pour l'utiliser dès ici 
static AudioSystem::SoundOptions readSoundOptions(lua_State* L, int first);

// playSound("assets/sons/saut.wav", [options]) : chemin relatif au projet. WAV, MP3, FLAC ou encore OGG.
// options : la table { volume, pitch, ui }, une hauteur de 1.2 joue plus aigu (et plus vite).
// ui = true : son d'interface, que la pause et le ralenti du jeu n'affectent pas (menus)
int ScriptEngine::api_playSound(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const std::string rel = luaL_checkstring(L, 1);
    const AudioSystem::SoundOptions options = readSoundOptions(L, 2);
    if (!self->audio) return 0;

    const std::string path = (std::filesystem::path(self->projectRoot) / rel).string();
    if (!self->audio->playSound(path, options) && self->reportedSounds.insert(rel).second) {
        self->logText += Lang::fmt("playSound: cannot read '%s'", rel.c_str()) + "\n";
    }
    return 0;
}

// Options d'un son, dans la table (facultative) de l'argument n° first :
//   { volume = 0.8, pitch = 1.2, loop = true, minDistance = 2, maxDistance = 30, doppler = 0.5, ui = true }
// chaque champ est facultatif, dans n'importe quel ordre ; sans table : les valeurs par défaut
static AudioSystem::SoundOptions readSoundOptions(lua_State* L, int first) {
    AudioSystem::SoundOptions o;
    if (lua_isnoneornil(L, first)) return o;        // pas de table : un son ordinaire
    luaL_checktype(L, first, LUA_TTABLE);           // autre chose (un nombre...) : erreur Lua claire

    // lua_getfield pose la valeur du champ sur la pile : on la lit, puis on la retire
    auto number = [&](const char* key, float& out) {
        lua_getfield(L, first, key);
        if (lua_isnumber(L, -1)) out = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    };
    auto flag = [&](const char* key, bool& out) {
        lua_getfield(L, first, key);
        out = lua_toboolean(L, -1) != 0;            // absent = nil = false
        lua_pop(L, 1);
    };
    number("volume",      o.volume);
    number("pitch",       o.pitch);
    number("minDistance", o.minDistance);
    number("maxDistance", o.maxDistance);
    number("doppler",     o.doppler);
    flag("loop", o.loop);                           // absent : joué une fois
    flag("ui",   o.ui);                             // absent : un son du jeu
    return o;
}

// Engine.playSoundAt("chemin", x, y, z, [options]) : un effet posé dans le monde, joué une fois.
// options : la table { volume, pitch, minDistance, maxDistance, doppler, ui }
int ScriptEngine::api_playSoundAt(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const std::string rel = luaL_checkstring(L, 1);
    const glm::vec3 pos(static_cast<float>(luaL_checknumber(L, 2)),
                        static_cast<float>(luaL_checknumber(L, 3)),
                        static_cast<float>(luaL_checknumber(L, 4)));
    const AudioSystem::SoundOptions options = readSoundOptions(L, 5);
    if (!self->audio) return 0;

    const std::string path = (std::filesystem::path(self->projectRoot) / rel).string();
    if (!self->audio->playSoundAt(path, pos, options) && self->reportedSounds.insert(rel).second) {
                self->logText += Lang::fmt("playSoundAt: cannot read '%s'", rel.c_str()) + '\n';
    }
    return 0;
}

// Engine.playSoundOn(i, "chemin", [options]) : un son qui suit l'objet i.
// options : la table { volume, pitch, loop, minDistance, maxDistance, doppler, ui }.
// Rend un numéro pour Engine.stopSound, ou nil si le son n'a pas pu démarrer
int ScriptEngine::api_playSoundOn(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    SceneObject* o = objectAt(L, 1);
    const int index = static_cast<int>(luaL_checkinteger(L, 1));
    const std::string rel = luaL_checkstring(L, 2);
    const AudioSystem::SoundOptions options = readSoundOptions(L, 3);
    if (!self->audio || !self->audio->isReady() || !o->active) { lua_pushnil(L); return 1; }

    const std::string path = (std::filesystem::path(self->projectRoot) / rel).string();
    const int id = self->audio->playSoundTracked(path, worldPositionOf(*o), options);
    if (id == 0) {
        if (self->reportedSounds.insert(rel).second) {
            self->logText += Lang::fmt("playSoundOn: cannot read '%s'", rel.c_str()) + "\n";
        }
        lua_pushnil(L);
        return 1;
    }
    self->attachedSounds.push_back({ id, index });
    lua_pushinteger(L, id);
    return 1;
}

// Engine.playObjectSound(i) : lance (ou relance du début) la source sonore de l'objet i.
// réglé dans l'Inspecteur. Rend false si l'objet n'a pas de source
int ScriptEngine::api_playObjectSound(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    objectAt(L, 1);     // vérifie le numéro (erreur lua claire si il n'existe pas )
    lua_pushboolean(L, self->playObjectSound(static_cast<int>(luaL_checkinteger(L, 1))));
    return 1;
}

// Engine.stopObjectSound(i) : arrête la source de l'objet i (avec un fondu court)
int ScriptEngine::api_stopObjectSound(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    objectAt(L, 1);
    self->stopObjectSound(static_cast<int>(luaL_checkinteger(L, 1)));
    return 0;
}

// Engine.stopSound(numéro) : arrête un son lancé par playSoundOn (un numéro inconnu ne fait rien)
int ScriptEngine::api_stopSound(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    if (self->audio) self->audio->stopSound(id);
    return 0;
}

// playMusic("assets/musiques/theme.wav", volume, fondu) : en boucle, fondu en secondes (1 si absent).
// La musique précédente s'efface pendant que la nouvelle monte ; redemander la même ne la relance pas
int ScriptEngine::api_playMusic(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const std::string rel = luaL_checkstring(L, 1);
    const float volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
    const float fade = static_cast<float>(luaL_optnumber(L, 3, 1.0));
    if (!self->audio) return 0;

    const std::string path = (std::filesystem::path(self->projectRoot) / rel).string();
    if (!self->audio->playMusic(path, volume, fade) && self->reportedSounds.insert(rel).second) {
        self->logText += Lang::fmt("playMusic: cannot read '%s'", rel.c_str()) + "\n"; 
    }
    return 0;
}

// stopMusic(fondu) : la musique s'efface en "fondu" secondes (1 si absent, 0 : coupure nette)
int ScriptEngine::api_stopMusic(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    if (self->audio) self->audio->stopMusic(static_cast<float>(luaL_optnumber(L, 1, 1.0)));
    return 0;
}

namespace {
    // "master", "music" ou encore "effects" : erreur Lua claire sinon
    AudioSystem::Group volumeGroup(lua_State* L, int arg) {
        const std::string g = luaL_checkstring(L, arg);
        if (g == "master")  return AudioSystem::Group::Master;
        if (g == "music")   return AudioSystem::Group::Music;
        if (g == "effects") return AudioSystem::Group::Effects;
        luaL_error(L, "volume : '%s' inconnu (master, music ou effects)", g.c_str());
        return AudioSystem::Group::Master;
    }
}

// setVolume("music", 0.5) : de 0 à 1. Les volumes se multiplient : master agit sur tout
int ScriptEngine::api_setVolume(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const AudioSystem::Group g = volumeGroup(L, 1);
    const float v = static_cast<float>(luaL_checknumber(L, 2));
    if (self->audio) self->audio->setVolume(g, v);
    return 0;
}

int ScriptEngine::api_getVolume(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const AudioSystem::Group g = volumeGroup(L, 1);
    lua_pushnumber(L, self->audio ? self->audio->getVolume(g) : 1.0f);
    return 1;
}

// setShared("score", 5) : range une valeur que tous les scripts peuvnet lire, nil l'efface
int ScriptEngine::api_setShared(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const char* name = luaL_checkstring(L, 1);
    switch (lua_type(L, 2)) {
        case LUA_TNIL:      self->sharedValues.erase(name); break;
        case LUA_TBOOLEAN:  self->sharedValues[name] = lua_toboolean(L, 2) != 0; break;
        case LUA_TSTRING:   self->sharedValues[name] = std::string(lua_tostring(L, 2)); break;
        case LUA_TNUMBER:
            // 5 reste 5, sinon le score s'affiche 5.0
            if (lua_isinteger(L, 2)) self->sharedValues[name] = static_cast<long long>(lua_tointeger(L, 2));
            else                     self->sharedValues[name] = static_cast<double>(lua_tonumber(L, 2));
            break;
        default:    // uen table ou une fonction appartient à son script : on ne peut pas la donner à un autre 
            return luaL_error(L, Lang::tr("setShared: '%s' must be a number, a text, true, false or nil"), name);
    }
    return 0;
} 

// getShared("score", 5) : la valeur rangée, sinon celle par défaut (nil si on n'en donne pas)
int ScriptEngine::api_getShared(lua_State* L) {
    ScriptEngine* self = selfFromUpvalue(L);
    const auto it = self->sharedValues.find(luaL_checkstring(L, 1));
    if (it == self->sharedValues.end()) {
        lua_settop(L, 2);       // garde juste le nom et la valeur par défaut, nil si elle manque 
        return 1;               // rend celle au dessus : la valeur par défaut
    }
    // la valeur a un seul type à la fois : get_if rend nullptr si ce n'est pas le bon
    const SharedValue& value = it->second;
    if (const bool* b = std::get_if<bool>(&value))                  lua_pushboolean(L, *b ? 1 : 0);
    else if (const long long* n = std::get_if<long long>(&value))   lua_pushinteger(L, *n);
    else if (const double* d = std::get_if<double>(&value))         lua_pushnumber(L, *d);
    else                                                            lua_pushstring(L, std::get<std::string>(value).c_str());
    return 1;
}

/*
---------------------------------------------------------------------------
Chargement : un état Lua par script
---------------------------------------------------------------------------
*/

bool ScriptEngine::checkSyntax(const std::string& text, const std::string& path, int& line, std::string& message) {
    line = 0;
    message.clear();

    lua_State* L = luaL_newstate();
    // Lua lit le texte mais ne lance rien. Le @ dit que c'est un nom de fichier
    const bool ok = luaL_loadbuffer(L, text.data(), text.size(), ("@" + path).c_str()) == LUA_OK;
    if (!ok) message = luaError(L);
    lua_close(L);
    if (ok) return true;

    cutErrorLine(message, line);
    return false;
}

// garde une erreur pour la console. La même deux fois = on compte , pas deux lignes
void ScriptEngine::addError(const std::string& path, std::string message) {
    int line = 0;
    cutErrorLine(message, line);
    for (auto& e : errors) {
        if (e.path == path && e.line == line && e.message == message) { e.count++; return; }
    }
    errors.push_back({ path, line, message });
}

// path est relatif au projet
bool  ScriptEngine::openScript(const std::string& path, int objectIndex) {
    std::string code;
    if (!readTextFile(std::filesystem::path(projectRoot) / path, code)) {
        addError(path, Lang::tr("not found"));
        return false;
    }
    loadedCode[path] = code;        // pour savoir plus tard si il a changé 

    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    registerApi(L);

    lua_pushinteger(L, objectIndex);
    lua_setglobal(L, "self");       // index de l'objet portant ce script (-1 = scène)

    // on lit, puis on lance, le chemin court car Lua coupe les chemins trop longs
    if (luaL_loadbuffer(L, code.data(), code.size(), ("@" + path).c_str()) != LUA_OK
        || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        addError(path, luaError(L));
        lua_close(L);
        return false;
    }

    Instance in;
    in.L = L;
    in.objectIndex = objectIndex;
    in.path = path;
    in.ok = true;
    pending.push_back(in);      // pas dans instances car on est peut-être en train de la parcourir
    return true;
}

void ScriptEngine::loadProject(const std::string& projectDir, std::string& outStatus) {
    unload();
    errors.clear();     // nouveau Play, on repart de zéro
    loadedCode.clear();
    projectRoot = projectDir;
    namespace fs = std::filesystem;

    int loaded = 0 ;

    // Script de scène (optionnel).
    if (fs::exists(fs::path(projectDir) / MAIN_SCRIPT)) {
        if (openScript(MAIN_SCRIPT, -1)) loaded++;
    }

    // Un script par objet.
    for (size_t i = 0; i < objects.size(); ++i) {
        const std::string& rel = objects[i]->scriptPath;
        if (rel.empty()) continue;
        if (openScript(rel, static_cast<int>(i))) loaded++;
    }

    instances.swap(pending); // personne ne parcourt instance ici car ils y vont directement
    outStatus = Lang::fmt("%d script(s) loaded", loaded);
}

std::vector<std::string> ScriptEngine::changedScripts() const {
    std::vector<std::string> changed;
    for (const auto& [path, code] : loadedCode) {
        std::string disk;
        if (readTextFile(std::filesystem::path(projectRoot) / path, disk) && disk != code) changed.push_back(path);
    }
    return changed;
}

bool ScriptEngine::restartScript(const std::string& path) {
    // on oublie ses acniennes erreurs, il a peut-être été corrigé
    errors.erase(std::remove_if(errors.begin(), errors.end(),
                 [&](const ScriptError& e) { return e.path == path; }), errors.end());
    
    std::string code;
    if (!readTextFile(std::filesystem::path(projectRoot) / path, code)) {
        addError(path, Lang::tr("not found"));
        return false;
    }
    // une faute de syntaxe : on touche à rien, l'ancien continue de tourner
    int line = 0;
    std::string message;
    if (!checkSyntax(code, path, line, message)) {
        errors.push_back({ path, line, message });
        return false;
    }

    const int count = static_cast<int>(objects.size());     // un script peut créer des obj pendant la boucle
    for (int i = -1; i < count; ++i) {
        const bool uses = (i < 0) ? path == MAIN_SCRIPT 
                                  : (objects[i]->active && objects[i]->scriptPath == path);
        if (!uses || !openScript(path, i)) continue;

        const Instance fresh = pending.back();              // celui qu'openScript vient d'ajouter
        pending.pop_back();
        auto old = std::find_if(instances.begin(), instances.end(),
                                [&](const Instance& in) { return in.objectIndex == i; });
        if (old != instances.end()) {
            lua_close(old->L);                              // on ferme l'ancien et on prends sa place 
            *old = fresh;
            startInstance(*old);
        } else {                                            // il avait raté au Play, il démarre maintenant 
            instances.push_back(fresh); 
            startInstance(instances.back());
        }
        startPending();
    }
    return true;
}

bool ScriptEngine::instanceActive(const Instance& in) const {
    if (in.objectIndex < 0) return true;    // script de scène
    return in.objectIndex < static_cast<int>(objects.size()) && objects[in.objectIndex]->active;
}

/*
---------------------------------------------------------------------------
Appels par frame
---------------------------------------------------------------------------
*/
void ScriptEngine::startInstance(Instance& in) {
    if (!in.ok || !instanceActive(in)) return;
    lua_getglobal(in.L, "start");
    if (!lua_isfunction(in.L, -1)) { lua_pop(in.L, 1); return; }
    if (lua_pcall(in.L, 0, 0, 0) != LUA_OK) {
        addError(in.path, luaError(in.L));
        lua_pop(in.L, 1);
        in.ok = false;
    }
}

void ScriptEngine::callStart() {
    for (auto& in : instances) startInstance(in);
    startPending();
}

// les scripts d'un objet apparu en jeu : ouvert maintenant, démarre à la fin de la boucle en cours
void ScriptEngine::startPending() {
    while (!pending.empty()) {
        std::vector<Instance> fresh;
        fresh.swap(pending);    // un start() peut lui-même faire apparaître des objets
        for (auto& in : fresh) {
            startInstance(in);
            instances.push_back(in);
        }
    }
}

// le script d'un objet apparu en jeu : ouvert maintenant, démarre à la fin de la boucle en cours
void  ScriptEngine::addObjectScript(int objectIndex) {
    if (objectIndex < 0 || objectIndex >= static_cast<int>(objects.size())) return;
    const std::string& rel = objects[objectIndex]->scriptPath;
    if (rel.empty() || projectRoot.empty()) return;
    openScript(rel, objectIndex);
}

void ScriptEngine::callUpdate(float dt) {
    hudItems.clear();       // chaque image, les scripts redessinent leur HUD
    // les boutons de l'image précédente : la flèche passe au suivant, en boucle
    if (buttonCount == 0) navFocus = -1;    // plus de menu : on oublie le choix
    else if (navFocus >= buttonCount) navFocus = buttonCount -1;
    if (navMove != 0 && buttonCount > 0) {
        navFocus = (navFocus < 0) ? 0 : (navFocus + navMove + buttonCount) % buttonCount;
    }
    buttonCount = 0;
    for (auto& in : instances) {
        if (!in.ok || !instanceActive(in)) continue;
        lua_getglobal(in.L, "update");
        if (!lua_isfunction(in.L, -1)) { lua_pop(in.L, 1); continue; }
        lua_pushnumber(in.L, dt);
        if (lua_pcall(in.L, 1, 0, 0) != LUA_OK) {
            addError(in.path, luaError(in.L));
            lua_pop(in.L, 1);
            in.ok = false;
        }
    }
    startPending();
}

void ScriptEngine::callNotify(int objectIndex, const std::string& notifyName) {
    for (auto& in : instances) {
        if (!in.ok || !instanceActive(in)) continue;
        // -1 = script de scène (reçoit toutes les notifications)
        if (in.objectIndex != objectIndex && in.objectIndex != -1) continue;

        lua_getglobal(in.L, "onNotify");
        if (!lua_isfunction(in.L, -1)) { lua_pop(in.L, 1); continue; }
        
        lua_pushstring(in.L, notifyName.c_str());
        lua_pushinteger(in.L, objectIndex);
        if (lua_pcall(in.L, 2, 0, 0) != LUA_OK) {
            addError(in.path, luaError(in.L));
            lua_pop(in.L, 1);
            in.ok = false;
        }
    }
}