#include <engine/core/FileUtils.hpp>

#include <engine/scene/SceneSerializer.hpp>
#include <engine/scene/JsonWriter.hpp>
#include <engine/scene/JsonParser.hpp>

#include <fstream>
#include <stdexcept>
#include <filesystem>

namespace {
    // Helper : écrit un vec3 comme un tableau JSON [x, y, z].
    void writeVec3(JsonWriter& w, const std::string& key, const glm::vec3& v) {
        w.key(key);
        w.beginArray();
        w.value(static_cast<double>(v.x));
        w.value(static_cast<double>(v.y));
        w.value(static_cast<double>(v.z));
        w.endArray();
    }

    // Helper : lit un tableau JSON [x, y, z] en vec3.
    glm::vec3 readVec3(const JsonValue& arr) {
        return glm::vec3(
            static_cast<float>(arr[0].asDouble()),
            static_cast<float>(arr[1].asDouble()),
            static_cast<float>(arr[2].asDouble())
        );
    }

    // Chemin d'asset relatif au projet : assets/<sub>/<nom de fichier>, sous-dossiers compris
    std::string assetRelPath(const std::string& src, const char* sub) {
        if (src.empty()) return "";
        const std::string folder = std::string("assets/") + sub + "/";
        const std::string path = std::filesystem::path(src).generic_string();
        const size_t at = path.rfind(folder);       // le dernier : le projet peut lui-même être dans un dossier assets
        if (at != std::string::npos) return path.substr(at);
        return folder + std::filesystem::path(src).filename().string();
    }
    

    void writeVec4(JsonWriter& w, const std::string& key, const glm::vec4& v) {
        w.key(key);
        w.beginArray();
        w.value(static_cast<double>(v.x)); w.value(static_cast<double>(v.y));
        w.value(static_cast<double>(v.z)); w.value(static_cast<double>(v.w));
        w.endArray();
    }

    glm::vec4 readVec4(const JsonValue& a) {
        return glm::vec4(
            static_cast<float>(a[0].asDouble()), static_cast<float>(a[1].asDouble()),
            static_cast<float>(a[2].asDouble()), static_cast<float>(a[3].asDouble()));
    }

    // la source sonore, suelement si l'objet en a une : les autres objets restent courts dans le fichier
    void writeSound(JsonWriter& w, const SoundSource& s) {
        if (s.empty()) return;
        w.key("sound");
        w.beginObject();
        w.key("path");        w.value(s.path);
        w.key("volume");      w.value(static_cast<double>(s.options.volume));
        w.key("pitch");       w.value(static_cast<double>(s.options.pitch));
        w.key("loop");        w.value(s.options.loop ? 1 : 0);
        w.key("minDistance"); w.value(static_cast<double>(s.options.minDistance));
        w.key("maxDistance"); w.value(static_cast<double>(s.options.maxDistance));
        w.key("doppler");     w.value(static_cast<double>(s.options.doppler));
        w.key("ui");          w.value(s.options.ui ? 1 : 0);
        w.key("playOnStart"); w.value(s.playOnStart ? 1 : 0);
        w.endObject();
    }

    // absnet : sa valeur par défaut de GameAudio
    SoundSource readSound(const JsonValue& o) {
        SoundSource s;
        if (!o.has("sound")) return s;
        const JsonValue& j = o["sound"];
        auto num = [&](const char* k, float def) {
            return (j.has(k) && j[k].isNumber()) ? static_cast<float>(j[k].asDouble()) : def;
        };
        s.path                = (j.has("path") && j["path"].isString()) ? j["path"].asString() : std::string("");
        s.options.volume      = num("volume", s.options.volume);
        s.options.pitch       = num("pitch", s.options.pitch);
        s.options.loop        = num("loop", s.options.loop ? 1.0f : 0.0f) != 0.0f;
        s.options.minDistance = num("minDistance", s.options.minDistance);
        s.options.maxDistance = num("maxDistance", s.options.maxDistance);
        s.options.doppler     = num("doppler", s.options.doppler);
        s.options.ui          = num("ui", s.options.ui ? 1.0f : 0.0f) != 0.0f;
        s.playOnStart         = num("playOnStart", s.playOnStart ? 1.0f : 0.0f) != 0.0f;
        return s;
    }

    // la lumière si l'obj en a une bien sur, tout comme le son
    void writeLight(JsonWriter& w, const LightSource& l) {
        if (l.empty()) return;
        w.key("light");
        w.beginObject();
        w.key("type");          w.value(std::string(LightSource::typeName(l.type)));
        writeVec3(w, "color", l.color);
        w.key("intensity");     w.value(static_cast<double>(l.intensity));
        w.key("range");         w.value(static_cast<double>(l.range));
        w.key("angle");         w.value(static_cast<double>(l.angle));
        w.key("on");            w.value(l.on ? 1 : 0);
        w.endObject();
    }

    LightSource readLight(const JsonValue& o) {
        LightSource l;
        if (!o.has("light")) return l;      // la plupart des obj n'éclairent pas
        const JsonValue& j = o["light"];
        l.type                  = LightSource::typeFromName(j["type"].asString());
        l.color                 = readVec3(j["color"]);
        l.intensity             = static_cast<float>(j["intensity"].asDouble());
        l.range                 = static_cast<float>(j["range"].asDouble());
        if (j.has("angle")) l.angle = static_cast<float>(j["angle"].asDouble());    // les sources de lumières en ont une maintenant (valeur d'angle)
        l.on                    = j["on"].asDouble() != 0.0;
        return l; 
    }

}

void SceneSerializer::save(const std::string& path,
                           const std::vector<std::shared_ptr<SceneObject>>& sceneObjects,
                           const std::vector<std::shared_ptr<Mesh>>& availableMeshes,
                           const Camera& camera,
                           const TerrainData& terrainData,
                           const EnvironmentData& envData,
                           const std::vector<MaterialData>& materialsData, 
                           const std::vector<AnimationRefData>& animationsData,
                           const std::vector<NotifyData>& notifiesData,
                           const std::vector<RemovedClipData>& removedClips,
                           const std::vector<RemovedClipData>& inPlaceClips,
                           const GameCamera& gameCamera,
                           const GameAudio& gameAudio) {
    JsonWriter w;
    w.beginObject();

    // --- Caméra ---
    w.key("camera");
    w.beginObject();
    writeVec3(w, "position", camera.getPosition());
    w.key("yaw");   w.value(static_cast<double>(camera.getYaw()));
    w.key("pitch"); w.value(static_cast<double>(camera.getPitch()));
    w.endObject();

    // --- Objets ---
    w.key("objects");
    w.beginArray();
    for (const auto& obj : sceneObjects) writeObject(w, *obj, availableMeshes);
    w.endArray();

    // --- Terrain ---
    w.key("terrain");
    w.beginObject();
    w.key("resX");          w.value(static_cast<double>(terrainData.resX));
    w.key("resY");          w.value(static_cast<double>(terrainData.resY));
    w.key("sizeX");         w.value(static_cast<double>(terrainData.sizeX));
    w.key("sizeY");         w.value(static_cast<double>(terrainData.sizeY));
    w.key("uvTiling");      w.value(static_cast<double>(terrainData.uvTiling));
    w.key("view");          w.value(std::string(terrainViewName(terrainData.renderMode)));
    writeVec3(w, "position", terrainData.position);
    writeVec3(w, "rotation", terrainData.rotation);
    writeVec3(w, "scale", terrainData.scale);
    w.key("layers");
    w.beginArray();
    w.value(static_cast<double>(terrainData.layers.x));
    w.value(static_cast<double>(terrainData.layers.y));
    w.value(static_cast<double>(terrainData.layers.z));
    w.value(static_cast<double>(terrainData.layers.w));
    w.endArray();
    w.key("heightmapFile"); w.value(terrainData.heightmapFile);
    w.key("visible");       w.value(static_cast<double>(terrainData.visible ? 1 : 0));
    w.key("blendWidth");    w.value(static_cast<double>(terrainData.blendWidth));
    w.key("layerMaterial");
    w.beginArray();
    for (int i = 0; i < 4; ++i) w.value(static_cast<double>(terrainData.layerMaterial[i]));
    w.endArray();
    w.endObject();

    // --- Environnement / éclairage ---
    w.key("environment");
    w.beginObject();
    w.key("envPath");         w.value(envData.envPath);
    w.key("exposure");        w.value(static_cast<double>(envData.exposure));
    w.key("envIntensity");    w.value(static_cast<double>(envData.envIntensity));
    w.key("showSky");         w.value(static_cast<double>(envData.showSky ? 1 : 0));
    writeVec3(w, "lightDirection", envData.lightDirection);
    writeVec3(w, "lightColor",     envData.lightColor);
    w.key("lightIntensity");  w.value(static_cast<double>(envData.lightIntensity));
    w.key("ambientStrength"); w.value(static_cast<double>(envData.ambientStrength));
    w.key("shadowStrength");  w.value(static_cast<double>(envData.shadowStrength));
    w.endObject();

    // --- Matériaux partagés ---
    w.key("materials");
    w.beginArray();
    for (const auto& m : materialsData) {
        w.beginObject();
        w.key("name");              w.value(m.name);
        writeVec4(w, "baseColor", m.baseColor);
        writeVec4(w, "emissive",  m.emissive);
        w.key("metallic");          w.value(static_cast<double>(m.metallic));
        w.key("roughness");         w.value(static_cast<double>(m.roughness));
        w.key("aoStrength");        w.value(static_cast<double>(m.aoStrength));
        w.key("normalStrength");    w.value(static_cast<double>(m.normalStrength));
        w.key("heightScale");       w.value(static_cast<double>(m.heightScale));
        w.key("alphaCutoff");       w.value(static_cast<double>(m.alphaCutoff));
        w.key("uvTiling");          w.value(static_cast<double>(m.uvTiling));
        w.key("maps");
        w.beginArray();
        for (int i = 0; i < 8; ++i) w.value(m.mapPaths[i]);
        w.endArray();
        w.endObject();
    }
    w.endArray();

    w.key("animations");
    w.beginArray();
    for (const auto& a : animationsData) {
        w.beginObject();
        w.key("mesh"); w.value(a.meshName);
        w.key("file"); w.value(assetRelPath(a.file, "anims"));
        w.endObject();
    }
    w.endArray();

    w.key("notifies");
    w.beginArray();
    for (const auto& note : notifiesData) {
        w.beginObject();
        w.key("mesh"); w.value(note.meshName);
        w.key("clip"); w.value(note.clipName);
        w.key("time"); w.value(static_cast<double>(note.time));
        w.key("name"); w.value(note.name);
        w.endObject();
    }
    w.endArray();

    w.key("removedClips");
    w.beginArray();
    for (const auto& rc : removedClips) {
        w.beginObject();
        w.key("mesh"); w.value(rc.meshName);
        w.key("clip"); w.value(rc.clipName);
        w.endObject();
    }
    w.endArray();

    w.key("inPlaceClips");
    w.beginArray();
    for (const auto& ip : inPlaceClips) {
        w.beginObject();
        w.key("mesh"); w.value(ip.meshName);
        w.key("clip"); w.value(ip.clipName);
        w.endObject();
    }
    w.endArray();

    w.key("gameCamera");
    w.beginObject();
    w.key("mode");              w.value(std::string(GameCamera::modeName(gameCamera.mode)));
    w.key("target");            w.value(static_cast<double>(gameCamera.targetId));
    w.key("distance");          w.value(static_cast<double>(gameCamera.distance));
    w.key("height");            w.value(static_cast<double>(gameCamera.height));
    w.key("pitch");             w.value(static_cast<double>(gameCamera.pitch));
    w.key("mouseSensitivity");  w.value(static_cast<double>(gameCamera.mouseSensitivity));
    w.key("stickSpeed");        w.value(static_cast<double>(gameCamera.stickSpeed));
    w.key("invertY");           w.value(gameCamera.invertY ? 1 : 0);    // pas de booleen en JSON c'est 0 ou 1
    w.key("listenFromTarget");  w.value(gameCamera.listenFromTarget ? 1 : 0);
    w.endObject();

    w.key("audio");
    w.beginObject();
    w.key("effectsFollowTime"); w.value(gameAudio.effectsFollowTime ? 1 : 0);
    w.key("musicFollowsTime");  w.value(gameAudio.musicFollowsTime ? 1 : 0);
    w.endObject();

    w.endObject();   // ferme la RACINE

    writeFileSafely(path, w.toString());
}

SceneData SceneSerializer::load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        throw std::runtime_error("Impossible d'ouvrir le fichier : " + path);
    }
    std::string content((std::istreambuf_iterator<char>(file)),
                        std::istreambuf_iterator<char>());

    JsonValue root = JsonParser::parse(content);

    SceneData scene;

    if (root.has("camera")) {
        const JsonValue& cam =  root["camera"];
        scene.cameraPosition =  readVec3(cam["position"]);
        scene.cameraYaw   =     static_cast<float>(cam["yaw"].asDouble());
        scene.cameraPitch =     static_cast<float>(cam["pitch"].asDouble());
    }

    if (root.has("objects")) {
        const JsonValue& objects = root["objects"];
        for (size_t i = 0; i < objects.size(); i++) {
            scene.objects.push_back(readObject(objects[i]));
        }
    }

    if (root.has("terrain")) {
        const JsonValue& t = root["terrain"];
        scene.terrain.hasTerrain = true;
        scene.terrain.resX =            static_cast<int>(t["resX"].asDouble());
        scene.terrain.resY =            static_cast<int>(t["resY"].asDouble());
        scene.terrain.sizeX =           static_cast<float>(t["sizeX"].asDouble());
        scene.terrain.sizeY =           static_cast<float>(t["sizeY"].asDouble());
        scene.terrain.uvTiling =        static_cast<float>(t["uvTiling"].asDouble());
        scene.terrain.renderMode =      (t.has("view") && t["view"].isString()) ? terrainViewFromName(t["view"].asString())
                                                                                : RenderMode::TerrainLayers;
        scene.terrain.position =        readVec3(t["position"]);
        scene.terrain.rotation =        readVec3(t["rotation"]);
        scene.terrain.scale =           readVec3(t["scale"]);
        const JsonValue& L =            t["layers"];
        scene.terrain.layers =          glm::vec4(
            static_cast<float>(L[0].asDouble()), static_cast<float>(L[1].asDouble()),
            static_cast<float>(L[2].asDouble()), static_cast<float>(L[3].asDouble()));
        scene.terrain.heightmapFile =   t["heightmapFile"].asString();
        if (t.has("visible"))       scene.terrain.visible = t["visible"].asDouble() != 0.0;
        if (t.has("blendWidth"))    scene.terrain.blendWidth = static_cast<float>(t["blendWidth"].asDouble());
        if (t.has("layerMaterial")) {
            const JsonValue& lm = t["layerMaterial"];
            for (int i = 0; i < 4 && i < static_cast<int>(lm.size()); ++i)
                scene.terrain.layerMaterial[i] = static_cast<int>(lm[i].asDouble());
        }
    }

    if (root.has("environment")) {
        const JsonValue& e = root["environment"];
        scene.environment.envPath =         e["envPath"].asString();
        scene.environment.exposure =        static_cast<float>(e["exposure"].asDouble());
        scene.environment.envIntensity =    static_cast<float>(e["envIntensity"].asDouble());
        scene.environment.showSky =         e["showSky"].asDouble() != 0.0;
        scene.environment.lightDirection =  readVec3(e["lightDirection"]);
        scene.environment.lightColor =      readVec3(e["lightColor"]);
        scene.environment.lightIntensity =  static_cast<float>(e["lightIntensity"].asDouble());
        scene.environment.ambientStrength = static_cast<float>(e["ambientStrength"].asDouble());
        if (e.has("shadowStrength")) scene.environment.shadowStrength = static_cast<float>(e["shadowStrength"].asDouble());
    }

    if (root.has("materials")) {
        const JsonValue& arr = root["materials"];
        for (size_t i = 0; i < arr.size(); ++i) {
            const JsonValue& e = arr[i];
            MaterialData m;
            m.name =            e["name"].asString();
            m.baseColor =       readVec4(e["baseColor"]);
            m.emissive =        readVec4(e["emissive"]);
            m.metallic =        static_cast<float>(e["metallic"].asDouble());
            m.roughness =       static_cast<float>(e["roughness"].asDouble());
            m.aoStrength =      static_cast<float>(e["aoStrength"].asDouble());
            m.normalStrength =  static_cast<float>(e["normalStrength"].asDouble());
            m.heightScale =     static_cast<float>(e["heightScale"].asDouble());
            m.alphaCutoff =     static_cast<float>(e["alphaCutoff"].asDouble());
            m.uvTiling =        static_cast<float>(e["uvTiling"].asDouble());
            const JsonValue& maps = e["maps"];
            for (int k = 0; k < 8 && k < static_cast<int>(maps.size()); ++k)
                m.mapPaths[k] = maps[k].asString();
            scene.materials.push_back(m);
        }
    }

    if (root.has("animations")) {
        const JsonValue& arr = root["animations"];
        for (size_t i = 0; i< arr.size(); ++i) {
            const JsonValue& a= arr[i];
            AnimationRefData ref;
            ref.meshName = a.has("mesh") ? a["mesh"].asString() : std::string("");
            ref.file = a.has("file") ? a["file"].asString() : std::string("");
            if (ref.meshName.empty() || ref.file.empty()) continue;
            scene.animations.push_back(ref);
        }
    }

    if (root.has("notifies")) {
        const JsonValue& arr = root["notifies"];
        for (size_t i = 0; i < arr.size(); ++i) {
            const JsonValue& n = arr[i];
            NotifyData nd;
            nd.meshName = n.has("mesh") ? n["mesh"].asString() : std::string("");
            nd.clipName = n.has("clip") ? n["clip"].asString() : std::string("");
            nd.time =     n.has("time") ? static_cast<float>(n["time"].asDouble()) : 0.0f;
            nd.name =     n.has("name") ? n["name"].asString() : std::string("");
            if (nd.meshName.empty() || nd.clipName.empty() || nd.name.empty()) continue;
            scene.notifies.push_back(nd);
        }
    }

    if (root.has("inPlaceClips") && root["inPlaceClips"].isArray()) {
        for (const auto& r : root["inPlaceClips"].asArray()) {
            RemovedClipData ip;
            ip.meshName = (r.has("mesh") && r["mesh"].isString()) ? r["mesh"].asString() : std::string("");
            ip.clipName = (r.has("clip") && r["clip"].isString()) ? r["clip"].asString() : std::string("");
            if (!ip.meshName.empty() && !ip.clipName.empty()) scene.inPlaceClips.push_back(ip);
        }
    }

    if (root.has("gameCamera") && root["gameCamera"].isObject()) {
        const JsonValue& g = root["gameCamera"];
        auto num = [&](const char* k, float def) {
            return (g.has(k) && g[k].isNumber()) ? static_cast<float>(g[k].asDouble()) : def;
        };
        if (g.has("mode") && g["mode"].isString()) GameCamera::modeFromName(g["mode"].asString(), scene.gameCamera.mode);
        scene.gameCamera.targetId = static_cast<uint32_t>(num("target", 0.0f));
        scene.gameCamera.distance = num("distance", 5.0f);
        scene.gameCamera.height   = num("height", 1.6f);
        scene.gameCamera.pitch    = num("pitch", -15.0f);
        const GameCamera defaults;      // champs absent : valeurs par defaut
        scene.gameCamera.mouseSensitivity = num("mouseSensitivity", defaults.mouseSensitivity);
        scene.gameCamera.stickSpeed       = num("stickSpeed", defaults.stickSpeed);
        scene.gameCamera.invertY          = num("invertY", 0.0f) != 0.0f;
        scene.gameCamera.listenFromTarget = num("listenFromTarget", 0.0f) != 0.0f;
    }

    // absnent : les valeurs par défaut de GameAudio
    if (root.has("audio")) {
        const JsonValue& a = root["audio"];
        auto flag = [&](const char* k, bool def) {
            return (a.has(k) && a[k].isNumber()) ? a[k].asDouble() != 0.0 : def;
        };
        scene.gameAudio.effectsFollowTime = flag("effectsFollowTime", scene.gameAudio.effectsFollowTime);
        scene.gameAudio.musicFollowsTime  = flag("musicFollowsTime", scene.gameAudio.musicFollowsTime);
    }

    return scene;
}

void SceneSerializer::writeObject(JsonWriter& w, const SceneObject& obj,
                                  const std::vector<std::shared_ptr<Mesh>>& availableMeshes) {
    std::string clipName = obj.missing.animClip;        // vide si rien ne manque 
    if (obj.animClip >= 0 && obj.meshIndex >= 0 && obj.meshIndex < static_cast<int>(availableMeshes.size())) {
        const auto& cl = availableMeshes[obj.meshIndex]->getClips();
        if (obj.animClip < static_cast<int>(cl.size())) clipName = cl[obj.animClip].name;
    }
    w.beginObject();
    if (obj.meshIndex >= 0 && obj.meshIndex < static_cast<int>(availableMeshes.size())) {
        const auto& mesh = availableMeshes[obj.meshIndex];
        if (!mesh->getBuiltinName().empty()) {
            w.key("modelPath"); w.value("builtin:" + mesh->getBuiltinName());
            w.key("texturePath"); w.value(std::string(""));
        } else {
            w.key("modelPath"); w.value(assetRelPath(mesh->getModelPath(), "models"));
            w.key("texturePath"); w.value(assetRelPath(mesh->getTexturePath(), "textures"));
            w.key("yUpToZUp"); w.value(mesh->isYUpToZUp() ? 1 : 0);
        }
    } else if (obj.isMissing()) {
        // modèle introuvable : on réécrit ce qui était dans le fichier
        w.key("modelPath");     w.value(obj.missing.modelPath);
        w.key("texturePath");   w.value(obj.missing.texturePath);
        w.key("yUpToZUp");      w.value(obj.missing.yUpToZUp ? 1 : 0);
    } else {
        // Objet vide : un mot réservé à la place du modèle
        w.key("modelPath");     w.value(std::string(SceneObject::EMPTY_MODEL_PATH));
        w.key("texturePath");   w.value(std::string(""));
    }
    w.key("scriptPath");    w.value(obj.scriptPath);
    writeVec3(w, "position", obj.position);
    writeVec3(w, "rotation", obj.getEulerDegrees());
    writeVec3(w, "scale", obj.scale);
    w.key("metallic");      w.value(static_cast<double>(obj.metallic));
    w.key("roughness");     w.value(static_cast<double>(obj.roughness));
    w.key("boxUvScale");    w.value(static_cast<double>(obj.boxUvScale));
    w.key("materialIndex"); w.value(static_cast<double>(obj.materialIndex));
    w.key("parent");        w.value(static_cast<double>(obj.parent));
    w.key("name");          w.value(obj.name);
    w.key("id");            w.value(static_cast<double>(obj.id));
    w.key("body");          w.value(std::string(SceneObject::bodyTypeName(obj.bodyType)));
    w.key("mass");          w.value(static_cast<double>(obj.mass));
    w.key("collider");      w.value(std::string(SceneObject::colliderName(obj.collider)));
    w.key("animClip");      w.value(clipName);
    w.key("animSpeed");     w.value(static_cast<double>(obj.animSpeed));
    w.key("animLoop");      w.value(static_cast<double>(obj.animLoop ? 1 : 0));
    w.key("animPlaying");   w.value(static_cast<double>(obj.animPlaying ? 1 : 0));
    w.key("stateMachine");  w.value(obj.stateMachine.asset ? obj.stateMachine.asset->name : std::string(""));
    w.key("prefab");        w.value(obj.prefab);
    writeSound(w, obj.sound);
    writeLight(w, obj.light);
    w.key("icon");          w.value(obj.iconPath);
    w.endObject();
}

SceneObjectData SceneSerializer::readObject(const JsonValue& o) {
    SceneObjectData data;
    data.modelPath =        o["modelPath"].asString();
    data.yUpToZUp =         o.has("yUpToZUp") && o["yUpToZUp"].isNumber() && o["yUpToZUp"].asDouble() != 0.0;
    data.texturePath =      o["texturePath"].asString();
    data.position =         readVec3(o["position"]);
    data.rotation =         readVec3(o["rotation"]);
    data.scale =            readVec3(o["scale"]);
    data.scriptPath =       o.has("scriptPath") ? o["scriptPath"].asString() : std::string("");
    data.metallic =         o.has("metallic") ? static_cast<float>(o["metallic"].asDouble()) : 0.0f;
    data.roughness =        o.has("roughness") ? static_cast<float>(o["roughness"].asDouble()) : 0.5f;
    data.boxUvScale =       o.has("boxUvScale") ? static_cast<float>(o["boxUvScale"].asDouble()) : 0.0f;
    data.materialIndex =    o.has("materialIndex") ? static_cast<int>(o["materialIndex"].asDouble()) : -1;
    data.parent =           o.has("parent") ? static_cast<int>(o["parent"].asDouble()) : -1;
    data.name =             o.has("name") ? o["name"].asString() : std::string("");
    data.id =               (o.has("id") && o["id"].isNumber()) ? static_cast<uint32_t>(o["id"].asDouble()) : 0;
    data.bodyType =         SceneObject::bodyTypeFromName(o.has("body") && o["body"].isString() ? o["body"].asString() : "");
    data.mass =             (o.has("mass") && o["mass"].isNumber()) ? static_cast<float>(o["mass"].asDouble()) : 1.0f;
    data.collider =         SceneObject::colliderFromName(o.has("collider") && o["collider"].isString() ? o["collider"].asString() : "");
    data.animClipName =     o.has("animClip") ? o["animClip"].asString() : std::string("");
    data.animSpeed =        o.has("animSpeed") ? static_cast<float>(o["animSpeed"].asDouble()) : 1.0f;
    data.animLoop =         o.has("animLoop") ? (o["animLoop"].asDouble() != 0.0) : true;
    data.animPlaying =      o.has("animPlaying") ? (o["animPlaying"].asDouble() != 0.0) : true;
    data.stateMachine =     o.has("stateMachine") ? o["stateMachine"].asString() : std::string("");
    data.prefab =           (o.has("prefab") && o["prefab"].isString()) ? o["prefab"].asString() : std::string("");
    data.sound =            readSound(o);
    data.light =            readLight(o);
    data.iconPath =         (o.has("icon") && o["icon"].isString()) ? o["icon"].asString() : std::string("");
    return data;
}

void SceneSerializer::savePrefab(const std::string& path, const SceneObject& obj,
                                 const std::vector<std::shared_ptr<Mesh>>& availableMeshes) {
    
    JsonWriter w;
    w.beginObject();
    w.key("version"); w.value(1);
    w.key("object");
    writeObject(w, obj, availableMeshes);
    w.endObject();

    writeFileSafely(path, w.toString());
}

SceneObjectData SceneSerializer::loadPrefab(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) throw std::runtime_error("Impossible d'ouvrir : " + path);
    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    const JsonValue root = JsonParser::parse(content);
    if (!root.isObject() || !root.has("object")) throw std::runtime_error("Prefab invalide : " + path);
    return readObject(root["object"]);
}