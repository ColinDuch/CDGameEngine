#include <engine/renderer/Mesh.hpp>
#include <engine/renderer/TextureCache.hpp>
#include <engine/renderer/BufferUtils.hpp>

#include <filesystem>

// ---- Buffers de géométrie partagés (vertex + index), créés une fois. ----
void Mesh::createGeometry(const VulkanContext& ctx,
                          const std::vector<Vertex>& verts,
                          const std::vector<uint32_t>& inds) {
    verticesCPU = verts;
    indicesCPU = inds;

    // le dessin tourne le personnage avec ses os, la capsule ne le faisait pas donc on le fait ici 
    // Y-up, Z-up tout ça c'est expliqué dans mesh.hpp
    restPositions.clear();
    if (isSkinned()) {
        const std::vector<glm::mat4> bones = skeleton.skinMatrices();   // pose repos
        restPositions.reserve(verticesCPU.size());
        for (size_t i = 0; i < verticesCPU.size(); ++i) {
            // le même calcul que skinned.vert 
            const VertexSkin& s = skins[i];
            glm::mat4 m(0.0f);
            for (int k = 0; k < 4; ++k) m += s.weights[k] * bones[s.boneIds[k]];
            const bool attached = s.weights.x + s.weights.y + s.weights.z + s.weights.w > 0.0001f;
            const glm::vec3 p = verticesCPU[i].position;
            restPositions.push_back(attached ? glm::vec3(m * glm::vec4(p, 1.0f)) : p);
        }
    }

    // Boîte englobante locale, pour le frustum culling.
    if (verticesCPU.empty()) {
        boundsMin = boundsMax = glm::vec3(0.0f);
    } else {
        boundsMin = boundsMax = shownPosition(0);
        for (uint32_t i = 0; i < verticesCPU.size(); ++i) {
            boundsMin = glm::min(boundsMin, shownPosition(i));
            boundsMax = glm::max(boundsMax, shownPosition(i));
        }
    }

    vertexBuffer = std::make_shared<VertexBuffer>(ctx, verticesCPU);
    indexBuffer = std::make_shared<IndexBuffer>(ctx, indicesCPU);
}

// ---- Crée un sous-mesh : textures (ou damier) + descriptor set + renderMode. ----
void Mesh::addSubMesh(const VulkanContext& ctx,
                      uint32_t indexOffset, uint32_t indexCount,
                      const std::string& diffusePath, const std::string& normalPath,
                      const glm::vec3& baseColor, bool hasUVSub, bool referencesTexture,
                      float metallic, float roughness,
                      VkDescriptorPool descriptorPool, VkDescriptorSetLayout descriptorSetLayout,
                      VkBuffer uniformBuffer) {
    SubMeshRender sub;
    sub.indexOffset = indexOffset;
    sub.indexCount = indexCount;
    sub.baseColor = baseColor;
    sub.metallic = metallic;
    sub.roughness = roughness;
    sub.diffusePath = diffusePath;
    sub.normalPath = normalPath;
    sub.referencesTexture = referencesTexture;
    sub.blockoutTexture= (diffusePath == TextureCache::BLOCKOUT);

    // Texture diffuse : la vraie, sinon un damier. Partagées via le cache.
    sub.texture = diffusePath.empty() ? TextureCache::getChecker(ctx)
                                      : TextureCache::get(ctx, diffusePath);

    // Normal map : la vraie, sinon une normale plate par défaut.
    sub.normalTexture = normalPath.empty() ? TextureCache::getFlatNormal(ctx)
                                           : TextureCache::get(ctx, normalPath, false);     // donnée
    sub.hasNormalMap = !normalPath.empty();

    // Diagnostic + rendu, décidé par sous-mesh :
    if (!hasUVSub) {
        sub.renderMode = RenderMode::NoUV;                  // pas d'UV -> damier magenta/noir (priorité absolue)
    } else if (referencesTexture) {
        // Le .mtl référence une texture :
        if (!diffusePath.empty()) {
            sub.renderMode = RenderMode::Texture;           // ... fichier présent -> texture
        } else {
            sub.renderMode = RenderMode::MissingTexture;    // ... fichier manquant -> damier gris/blanc (alarme)
        }
    } else {
        sub.renderMode = RenderMode::MaterialColor;         // aucune texture référencée -> couleur Kd du matériau
    }

    sub.descriptorSet = std::make_unique<DescriptorSet>(
        ctx.device, descriptorPool, descriptorSetLayout,
        uniformBuffer,
        sub.texture->getImageView(), sub.texture->getSampler(),
        sub.normalTexture->getImageView(), sub.normalTexture->getSampler()
    );

    subMeshes.push_back(std::move(sub));
}

// ---- Construction commune depuis un MeshCacheData (projet ou cache d'import). ----
void Mesh::buildFromCache(const VulkanContext& ctx,
                          const MeshCacheData& cached,
                          const std::string& cacheFilePath,
                          VkDescriptorPool descriptorPool,
                          VkDescriptorSetLayout descriptorSetLayout,
                          VkBuffer uniformBuffer) {
    hasUV = cached.hasUV;
    createGeometry(ctx, cached.vertices, cached.indices);

    // Chemins relatifs = relatifs au .emesh lui-même ; absolus = laissés tels quels.
    std::filesystem::path baseDir = std::filesystem::path(cacheFilePath).parent_path();
    auto resolveTex = [&](const std::string& p) -> std::string {
        if (p.empty()) return p;
        std::filesystem::path fp(p);
        std::filesystem::path full = fp.is_absolute()
                                   ? fp : (baseDir / fp).lexically_normal();
        std::error_code ec;
        if (!std::filesystem::exists(full, ec)) return std::string();  // -> damier d'alarme
        return full.string();
    };

    for (const auto& sm : cached.subMeshes) {
        std::string diffuse = !texturePath.empty() ? texturePath : resolveTex(sm.diffusePath);
        bool refTex = !texturePath.empty() || sm.referencesTexture;

        addSubMesh(ctx, sm.indexOffset, sm.indexCount,
                   diffuse, resolveTex(sm.normalPath), sm.baseColor, hasUV, refTex,
                   sm.metallic, sm.roughness,
                   descriptorPool, descriptorSetLayout, uniformBuffer);
    }
}

// ---- Constructeur public "fichier" : .emesh, cache d'import, ou Assimp. ----
Mesh::Mesh(const VulkanContext& ctx,
           const std::string& modelPath, const std::string& texturePath,
           VkDescriptorPool descriptorPool, VkDescriptorSetLayout descriptorSetLayout,
           VkBuffer uniformBuffer, bool yUpToZUp)
    : texturePath(texturePath), modelPath(modelPath), yUpToZUp(yUpToZUp) {

    // 1. Géométrie de projet déjà cuite : rien à importer.
    if (MeshCache::isCacheFile(modelPath)) {
        // un .emesh garde la géométrie d'origine (voir toCacheData) : on redresse au chargement 
        MeshCacheData data =MeshCache::load(modelPath);
        if (yUpToZUp) {
            for (auto& v : data.vertices) {
                v.position = glm::vec3(v.position.x, -v.position.z, v.position.y);
                v.normal = glm::vec3(v.normal.x, -v.normal.z, v.normal.y);
                v.tangent = glm::vec3(v.tangent.x, -v.tangent.z, v.tangent.y);
            }
        }
        buildFromCache(ctx, data, modelPath, descriptorPool, descriptorSetLayout, uniformBuffer);
        return;

    }

    // 2. Cache d'import à jour : on saute complètement Assimp.
    const std::string cachePath = MeshCache::cachePathFor(modelPath);
    if (!yUpToZUp && MeshCache::isFresh(cachePath, modelPath)) {    // le cache ne connaît pas le redressement 
        MeshCacheData cached;
        bool ok = false;
        try { cached = MeshCache::load(cachePath); ok = true; }
        catch (const std::exception&) { ok = false; }   // cache corrompu -> Assimp

        if (ok) {
            buildFromCache(ctx, cached, cachePath,
                           descriptorPool, descriptorSetLayout, uniformBuffer);
            return;
        }
    }

    // 3. Import Assimp (lent), puis écriture du cache pour la prochaine fois.
    Model model(modelPath, yUpToZUp);
    hasUV = model.getHasUV();
    skeleton = model.getSkeleton();
    skins = model.getSkins();
    clips = model.getClips();
    createSkinBuffer(ctx);
    createGeometry(ctx, model.getVertices(), model.getIndices());

    const auto& materials = model.getMaterials();

    for (const auto& sm : model.getSubMeshes()) {
        const Material& mat = materials[sm.materialIndex];

        // Texture explicite (param) prioritaire, sinon celle du .mtl de ce matériau.
        std::string diffuse = !texturePath.empty() ? texturePath : mat.diffuseTexturePath;
        bool refTex = !texturePath.empty() || mat.referencesTexture;

        addSubMesh(ctx, sm.indexOffset, sm.indexCount,
                   diffuse, mat.normalTexturePath, mat.baseColor, hasUV, refTex,
                   mat.metallic, mat.roughness,
                   descriptorPool, descriptorSetLayout, uniformBuffer);
    }

    if (skins.empty() && !yUpToZUp) {
            // Le cache est un confort : s'il échoue, on continue sans bruit.
        try {
            MeshCacheData d = toCacheData();
            std::filesystem::path modelDir = std::filesystem::path(modelPath).parent_path();
            auto makeAbs = [&](std::string& p) {
                if (p.empty()) return;
                std::filesystem::path fp(p);
                if (!fp.is_absolute()) p = (modelDir / fp).lexically_normal().string();
            };
            for (auto& sm : d.subMeshes) { makeAbs(sm.diffusePath); makeAbs(sm.normalPath); }
            MeshCache::save(cachePath, d);
        } catch (const std::exception&) {
        }
    }
}

// ---- Constructeur public "mémoire" (import glTF) : un seul sous-mesh. ----
Mesh::Mesh(const VulkanContext& ctx,
           const std::vector<Vertex>& verts, const std::vector<uint32_t>& inds,
           const std::string& texturePath,
           std::string modelPath,
           VkDescriptorPool descriptorPool, VkDescriptorSetLayout descriptorSetLayout,
           VkBuffer uniformBuffer)
    : texturePath(texturePath), modelPath(std::move(modelPath)) {

    hasUV = true;   // les meshes importés en glTF portent des UV (0,0 par défaut au pire)
    createGeometry(ctx, verts, inds);

    addSubMesh(ctx, 0, static_cast<uint32_t>(inds.size()),
               texturePath, "", glm::vec3(1.0f), true, !texturePath.empty(),
               0.0f, 0.5f,
               descriptorPool, descriptorSetLayout, uniformBuffer);
}

// ---- Seuls skinBuffer/skinMemory sont des handles bruts : le reste est en shared_ptr. ----
Mesh::~Mesh() {
    if (device == VK_NULL_HANDLE) return;   // aucun buffer de skinning créé
    if (skinBuffer) { vkDestroyBuffer(device, skinBuffer, nullptr); skinBuffer = VK_NULL_HANDLE; }
    if (skinMemory) { vkFreeMemory(device, skinMemory, nullptr);    skinMemory = VK_NULL_HANDLE; }
}

// ---- Extraction de la géométrie vers le cache binaire. ----
MeshCacheData Mesh::toCacheData() const {
    MeshCacheData d;
    d.vertices = verticesCPU;
    // un modèle redressé est enregistré dans son sens d'origine : le redressement est 
    // refait au chargement, sinon il serait appliqué deux fois
    if (yUpToZUp) {
        for (auto& v : d.vertices) {
            v.position = glm::vec3(v.position.x, v.position.z, -v.position.y);
            v.normal = glm::vec3(v.normal.x, v.normal.z, -v.normal.y);
            v.tangent = glm::vec3(v.tangent.x, v.tangent.z, -v.tangent.y);
        }
    }
    d.indices  = indicesCPU;
    d.hasUV    = hasUV;

    for (const auto& s : subMeshes) {
        MeshCacheSubMesh c;
        c.indexOffset = s.indexOffset;
        c.indexCount  = s.indexCount;
        c.baseColor   = s.baseColor;
        c.metallic    = s.metallic;
        c.roughness   = s.roughness;
        c.referencesTexture = s.referencesTexture;
        c.diffusePath = s.diffusePath;
        c.normalPath  = s.normalPath;
        d.subMeshes.push_back(std::move(c));
    }
    return d;
}

void Mesh::createSkinBuffer(const VulkanContext& ctx) {
    if (skins.empty()) return;
    device = ctx.device;
    BufferUtils::createDeviceLocalBuffer(
        ctx.physicalDevice, ctx.device, ctx.commandPool, ctx.graphicsQueue,
        skins.data(), skins.size() * sizeof(VertexSkin),
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        skinBuffer, skinMemory);
}