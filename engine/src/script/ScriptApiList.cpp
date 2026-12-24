#include <engine/script/ScriptEngine.hpp>

#include <engine/core/Localization.hpp>

#include <filesystem>
#include <fstream>
#include <string_view>

/*
L'Api lua, une ligne par fonction, rangé en category
registerApi enregistre chaque fonction de cette liste : une fonction sans sa ligne 
n'existe pas dans lua. Ajouter une fonction = écrire api_sonNom, puis sa ligne ici
pour que tout soit cohérent et à jour.

R"(...)" est une chaine dite « brut » les guillements à l'intérieur n'ont pas besoin de \
*/

const std::vector<LuaApiEntry>& ScriptEngine::apiList() {
    // static : contruite une seule fois au premier appel
    static const std::vector<LuaApiEntry> list = {
        // ---- Objets ----
        { "count", &api_count, "Objects", "", "n",
          "Number of objects in the scene. A destroyed object keeps its slot.",
          "for i = 0, Engine.count() - 1 do Engine.log(i) end" },
        { "find", &api_find, "Objects", R"("name")", "i or nil",
          "Index of the first object with this name (the one shown in the Hierarchy).",
          R"(local player = Engine.find("Player"))" },
        { "getPosition", &api_getPosition, "Objects", "i", "x, y, z",
          "Position of object i, in meters.",
          "local x, y, z = Engine.getPosition(self)" },
        { "setPosition", &api_setPosition, "Objects", "i, x, y, z", "",
          "Moves object i.",
          "Engine.setPosition(self, 0, 0, 2)" },
        { "getRotation", &api_getRotation, "Objects", "i", "x, y, z",
          "Rotation of object i, in degrees (Euler angles).",
          "local rx, ry, rz = Engine.getRotation(self)" },
        { "setRotation", &api_setRotation, "Objects", "i, x, y, z", "",
          "Turns object i, in degrees.",
          "Engine.setRotation(self, 0, 0, 90)" },
        { "spawn", &api_spawn, "Objects", R"("prefab", x, y, z)", "i or nil",
          "Spawns a prefab and returns the index of the new object.",
          R"(local ball = Engine.spawn("Ball", 0, 0, 5))" },
        { "destroy", &api_destroy, "Objects", "i", "",
          "Removes object i until Stop. Its slot stays: other indices do not move.",
          "Engine.destroy(self)" },
        { "exists", &api_exists, "Objects", "i", "bool",
          "False if object i was destroyed or does not exist.",
          R"(if not Engine.exists(enemy) then Engine.log("gone") end)" },

        // ---- Entrées ----
        { "isActionDown", &api_isActionDown, "Input", R"("action")", "bool",
          "The action is held (keyboard or gamepad).",
          R"(if Engine.isActionDown("sprint") then speed = 8 end)" },
        { "wasActionPressed", &api_wasActionPressed, "Input", R"("action")", "bool",
          "The action was pressed this frame: once per press.",
          R"(if Engine.wasActionPressed("jump") then Engine.jump(self, 5) end)" },
        { "wasActionReleased", &api_wasActionReleased, "Input", R"("action")", "bool",
          "The action was released this frame.",
          R"(if Engine.wasActionReleased("attack") then Engine.log("released") end)" },
        { "getActionValue", &api_getActionValue, "Input", R"("action")", "0 to 1",
          "Value from 0 to 1, gradual on a stick or a trigger.",
          R"(local throttle = Engine.getActionValue("sprint"))" },
        { "getAxis", &api_getAxis, "Input", R"("negative", "positive")", "-1 to 1",
          "The second action minus the first: from -1 to 1.",
          R"(local x = Engine.getAxis("move_left", "move_right"))" },
        { "wasSequenceDone", &api_wasSequenceDone, "Input", R"("sequence")", "bool",
          "True on the frame the last step of the sequence is done.",
          R"(if Engine.wasSequenceDone("special") then Engine.log("combo!") end)" },

        // ---- Animation (machine à états) ----
        { "setBool", &api_setBool, "Animation", R"(i, "name", value)", "",
          "Sets a Bool parameter of the animation state machine.",
          R"(Engine.setBool(self, "running", true))" },
        { "setFloat", &api_setFloat, "Animation", R"(i, "name", value)", "",
          "Sets a Float parameter of the animation state machine.",
          R"(Engine.setFloat(self, "speed", 3.5))" },
        { "setTrigger", &api_setTrigger, "Animation", R"(i, "name")", "",
          "Fires a Trigger parameter (reset after use).",
          R"(Engine.setTrigger(self, "jump"))" },
        { "getAnimState", &api_getAnimState, "Animation", "i", "name or nil",
          "Name of the current animation state.",
          "Engine.log(Engine.getAnimState(self))" },

        // ---- Physique ----
        { "move", &api_move, "Physics", "i, vx, vy", "",
          "Desired horizontal speed of a character, in m/s, world axes.",
          "Engine.move(self, 0, 4)" },
        { "jump", &api_jump, "Physics", "i, speed", "",
          "Jumps if the character is on the ground.",
          "Engine.jump(self, 5)" },
        { "isGrounded", &api_isGrounded, "Physics", "i", "bool",
          "The character stands on walkable ground.",
          "if Engine.isGrounded(self) then Engine.jump(self, 5) end" },
        { "getVelocity", &api_getVelocity, "Physics", "i", "vx, vy, vz",
          "Velocity in m/s (0, 0, 0 without physics).",
          "local vx, vy, vz = Engine.getVelocity(self)" },
        { "setVelocity", &api_setVelocity, "Physics", "i, vx, vy, vz", "",
          "Sets the velocity of a dynamic body, in m/s.",
          "Engine.setVelocity(self, 0, 0, 0)" },
        { "addForce", &api_addForce, "Physics", "i, fx, fy, fz", "",
          "Force in newtons, to apply again every frame (thruster, wind).",
          "Engine.addForce(self, 0, 0, 20)" },
        { "addImpulse", &api_addImpulse, "Physics", "i, ix, iy, iz", "",
          "Instant push in N.s (speed gained = impulse / mass).",
          "Engine.addImpulse(self, 0, 0, 5)" },
        { "raycast", &api_raycast, "Physics", "ox, oy, oz, dx, dy, dz, maxDistance",
          "hit, distance, x, y, z, nx, ny, nz, object",
          "Casts a ray. Nothing hit: false. Object -1 is the terrain.",
          "local hit, dist = Engine.raycast(x, y, z, 0, 0, -1, 10)" },
        
                // ---- Caméra de jeu ----
        { "getCameraYaw", &api_getCameraYaw, "Camera", "", "degrees",
          "Horizontal direction of the camera (0 = +X, 90 = +Y): to move a character relative to the view.",
          "local yaw = math.rad(Engine.getCameraYaw())" },
        { "setCameraMode", &api_setCameraMode, "Camera", R"("mode")", "",
          R"("editor", "third_person", "first_person" or "top_down".)",
          R"(Engine.setCameraMode("third_person"))" },
        { "setCameraTarget", &api_setCameraTarget, "Camera", "i", "",
          "The object the camera follows.",
          "Engine.setCameraTarget(self)" },
        { "setCameraDistance", &api_setCameraDistance, "Camera", "meters", "",
          "Distance between the camera and its target.",
          "Engine.setCameraDistance(6)" },
        { "setCameraYaw", &api_setCameraYaw, "Camera", "degrees", "",
          "Turns the camera, for example behind the character.",
          "Engine.setCameraYaw(90)" },
        { "setCameraSensitivity", &api_setCameraSensitivity, "Camera", "mouse, [stick]", "",
          "Mouse in degrees per pixel, stick in degrees per second. Back to the Camera panel values at Stop.",
          "Engine.setCameraSensitivity(0.2)" },
        { "getCameraSensitivity", &api_getCameraSensitivity, "Camera", "", "mouse, stick",
          "Current sensitivities, for an options menu.",
          "local mouse, stick = Engine.getCameraSensitivity()" },
        { "setCameraInvertY", &api_setCameraInvertY, "Camera", "bool", "",
          "Pushing up looks down.",
          "Engine.setCameraInvertY(true)" },

        // ---- HUD (écran virtuel de 1920 x 1080, couleurs de 0 à 1) ----
        { "hudText", &api_hudText, "HUD", R"(x, y, "text", [size], [r, g, b, a], [align])", "",
          R"(Text, 32 px and opaque white by default. align: "left", "center" or "right" of x.)",
          R"(Engine.hudText(960, 40, "Score: 10", 48, 1, 1, 1, 1, "center"))" },
        { "hudRect", &api_hudRect, "HUD", "x, y, width, height, [r, g, b, a], [rounding]", "",
          "Filled rectangle (health bar, background), rounded corners as an option.",
          "Engine.hudRect(40, 40, 300, 24, 0.8, 0.1, 0.1, 1, 6)" },
        { "hudImage", &api_hudImage, "HUD", R"(x, y, width, height, "path", [r, g, b, a])", "",
          "Image of the project, tinted by the color.",
          R"(Engine.hudImage(40, 80, 64, 64, "assets/ui/heart.png"))" },
        { "hudButton", &api_hudButton, "HUD", R"(x, y, width, height, "text", [size])", "clicked, hovered",
          "Button usable with the mouse, the keyboard and the gamepad.",
          R"(if Engine.hudButton(860, 500, 200, 60, "Play") then Engine.setCursorVisible(false) end)" },

        // ---- Jeu ----
        { "setTimeScale", &api_setTimeScale, "Game", "scale", "",
          "1 normal, 0.3 slow motion, 0 pause. Physics, animations and dt follow. Back to 1 at Stop.",
          "Engine.setTimeScale(0)" },
        { "getTimeScale", &api_getTimeScale, "Game", "", "scale",
          "Current speed of time.",
          "local paused = Engine.getTimeScale() == 0" },
        { "setCursorVisible", &api_setCursorVisible, "Game", "bool", "",
          "Frees the mouse to click buttons (true), or captures it again (false).",
          "Engine.setCursorVisible(true)" },
        { "quit", &api_quit, "Game", "", "",
          "Ends the game. In the editor: like Stop, at the end of the frame.",
          "Engine.quit()" },
        { "setShared", &api_setShared, "Game", R"("name", value)", "",
          "Stores a value that every script can read: number, text, true or false. nil erases it. Emptied at Stop.",
          R"(Engine.setShared("score", Engine.getShared("score", 0) + 1))" },
        { "getShared", &api_getShared, "Game", R"("name", [default])", "value",
          "Value stored by setShared, in this script or another one. The default if there is none.",
          R"(local score = Engine.getShared("score", 0))" },

        // ---- Son ----
        { "playSound", &api_playSound, "Sound", R"("path", [options])", "",
          "Plays an effect without position. Options: { volume, pitch, ui }.",
          R"(Engine.playSound("assets/sons/jump.wav", { pitch = 1.1 }))" },
        { "playSoundAt", &api_playSoundAt, "Sound", R"("path", x, y, z, [options])", "",
          "Effect placed in the world, played once. Options: { volume, pitch, minDistance, maxDistance, doppler, ui }.",
          R"(Engine.playSoundAt("assets/sons/boom.wav", x, y, z))" },
        { "playSoundOn", &api_playSoundOn, "Sound", R"(i, "path", [options])", "id or nil",
          "Sound that follows object i. Same options, plus loop.",
          R"(local id = Engine.playSoundOn(self, "assets/sons/motor.wav", { loop = true }))" },
        { "stopSound", &api_stopSound, "Sound", "id", "",
          "Stops a sound started by playSoundOn.",
          "Engine.stopSound(id)" },
        { "playObjectSound", &api_playObjectSound, "Sound", "i", "bool",
          "Starts, from the beginning, the sound source of object i (set in the Inspector).",
          "Engine.playObjectSound(self)" },
        { "stopObjectSound", &api_stopObjectSound, "Sound", "i", "",
          "Stops the sound source of object i, with a short fade.",
          "Engine.stopObjectSound(self)" },
        { "playMusic", &api_playMusic, "Sound", R"("path", [volume], [fade])", "",
          "Looping music. The previous one fades out while this one fades in (1 s by default).",
          R"(Engine.playMusic("assets/sons/theme.ogg", 0.6))" },
        { "stopMusic", &api_stopMusic, "Sound", "[fade]", "",
          "Fades the music out, in seconds (0: cut).",
          "Engine.stopMusic(2)" },
        { "setVolume", &api_setVolume, "Sound", R"("group", volume)", "",
          R"("master", "music" or "effects", from 0 to 1. They multiply. Back to 1 at Stop.)",
          R"(Engine.setVolume("music", 0.5))" },
        { "getVolume", &api_getVolume, "Sound", R"("group")", "volume",
          "Current volume of a group.",
          R"(local v = Engine.getVolume("master"))" },
        { "setListenFromTarget", &api_setListenFromTarget, "Sound", "bool", "",
          "Hear from the head of the followed character, not from the camera.",
          "Engine.setListenFromTarget(true)" },

        // ---- Débogage ----
        { "log", &api_log, "Debug", R"("text")", "",
          "Writes a line in the script console.",
          R"(Engine.log("x = " .. x))" },
        { "isKeyDown", &api_isKeyDown, "Debug", R"("key")", "bool",
          "Raw keyboard key, by its letter (AZERTY or QWERTY). For debugging: actions are better.",
          R"(if Engine.isKeyDown("P") then Engine.log("P") end)" },
    };
    return list;
}

bool ScriptEngine::writeApiMarkdown(const std::string& path) {
    namespace fs = std::filesystem;
    std::error_code ec;   // le dossier existe déjà : pas une erreur 
    fs::create_directories(fs::path(path).parent_path(), ec);

    std::ofstream out(path);
    if (!out) return false;

    out << "# " << Lang::tr("Lua API: the Engine table") << "\n\n";
    out << "_" << Lang::tr("Generated by CDGameEngine from the API list (Lua help panel): do not edit by hand.") << "_\n";

    std::string_view category;    // la catégorie en cours
    for (const LuaApiEntry& entry : apiList()) {
        // nouvelle catégorie : un titre de niveau 2
        if (category != entry.category) {
          category = entry.category;
          out << "\n## " << Lang::tr(entry.category) << "\n";
        }
        // la fonction : un tritre de nv 3 puis sa signature puis la description et enfin l'exemple 
        out << "\n### `Engine." << entry.name << "(" << entry.params << ")`";
        if (entry.returns[0] != '\0') out << " -> `" << Lang::tr(entry.returns) << "`";
        out << "\n\n" << Lang::tr(entry.description) << "\n\n";
        out << "```lua\n" << entry.example << "\n```\n";
    }
    return out.good();    // false si une écriture a échoué (disque plein, ou pour une autre raison)
}