#include <engine/renderer/Terrain.hpp>
#include <engine/renderer/BufferUtils.hpp>
#include <engine/renderer/CommandUtils.hpp>

#include <engine/core/MathUtils.hpp>
#include <engine/core/FileUtils.hpp>

#include <stb_image.h>
#include <cstdint>
#include <glm/glm.hpp>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <stdexcept>

// ---- Bruit de Perlin maison (gradients hachés, FBM) ----
namespace {

float noiseHash(int x, int y, int seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 362437u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xffffffu) / float(0x1000000);   // [0,1)
}

glm::vec2 noiseGradient(int x, int y, int seed) {
    float a = noiseHash(x, y, seed) * Math::TWO_PI;     // un angle au hasard sur le tour complet
    return glm::vec2(std::cos(a), std::sin(a));
}

float perlin(float x, float y, int seed) {
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    int x1 = x0 + 1, y1 = y0 + 1;
    float sx = x - x0, sy = y - y0;

    auto fade = [](float t){ return t * t * t * (t * (t * 6 - 15) + 10); };
    float u = fade(sx), v = fade(sy);

    auto dotGrad = [&](int gx, int gy) {
        glm::vec2 g = noiseGradient(gx, gy, seed);
        return g.x * (x - gx) + g.y * (y - gy);
    };

    float n00 = dotGrad(x0, y0), n10 = dotGrad(x1, y0);
    float n01 = dotGrad(x0, y1), n11 = dotGrad(x1, y1);
    float nx0 = n00 + u * (n10 - n00);
    float nx1 = n01 + u * (n11 - n01);
    return nx0 + v * (nx1 - nx0);   // ~ [-0.7, 0.7]
}

float fbm(float x, float y, const NoiseParams& p) {
    float total = 0.0f, amp = 1.0f, freq = 1.0f, norm = 0.0f;
    for (int o = 0; o < p.octaves; ++o) {
        total += perlin(x * freq, y * freq, p.seed + o) * amp;
        norm  += amp;
        amp   *= p.persistence;
        freq  *= p.lacunarity;
    }
    return (norm > 0.0f) ? total / norm : 0.0f;
}

} // namespace

// Valeurs minimales : on divise par elles; elles ne doivent jamais valoir 0.
namespace {
    constexpr float MIN_NOISE_SCALE = 0.001f;   // taille mini des modifs du bruit (unités monde)
    constexpr float MIN_UV_TILING   = 0.001f;   // taille mini d'un carreau de texture (unités monde)
}

void Terrain::generateNoise(const NoiseParams& p) {
    float scale = std::max(p.scale, MIN_NOISE_SCALE); 

    // Limite les octaves à ce que la grille peut représenter (Nyquist) :
    // on n'ajoute pas de détail plus fin que ~2 cellules -> pas d'aliasing,
    // résultat cohérent quelle que soit la résolution.
    float cell = std::min(sizeX / (resX - 1), sizeY / (resY - 1));
    NoiseParams q = p;
    int eff = 1;
    for (int o = 0; o < p.octaves; ++o) {
        float wavelength = scale / std::pow(p.lacunarity, (float)o);
        if (wavelength < 2.0f * cell) break;   // trop fin pour cette grille
        eff = o + 1;
    }
    q.octaves = eff;

    for (int iy = 0; iy < resY; ++iy) {
        for (int ix = 0; ix < resX; ++ix) {
            size_t i = static_cast<size_t>(iy) * resX + ix;
            float wx = vertices[i].position.x;
            float wy = vertices[i].position.y;

            float h = fbm(wx / scale, wy / scale, q) * p.amplitude;   // q, pas p

            if (p.add) heightData[i] += h;
            else       heightData[i]  = h;

            vertices[i].position.z = heightData[i];
        }
    }

    recomputeNormals();
    uploadVertices();
}

Terrain::Terrain(const VulkanContext& ctx, 
                 VkDescriptorPool pool, VkBuffer uniformBuffer,
                 int resX, int resY, float sizeX, float sizeY)
    : ctx(ctx), pool(pool), uniformBuffer(uniformBuffer) {
    rebuild(resX, resY, sizeX, sizeY);
    createUniformSet();
}

Terrain::~Terrain() {
    destroyGpuBuffers();
    if (uniformLayout) vkDestroyDescriptorSetLayout(ctx.device, uniformLayout, nullptr);
}

void Terrain::rebuild(int newResX, int newResY, float newSizeX, float newSizeY) {
    resX  = std::max(2, newResX);
    resY  = std::max(2, newResY);
    sizeX = newSizeX;
    sizeY = newSizeY;

    heightData.assign(static_cast<size_t>(resX) * resY, 0.0f);   // terrain plat
    generateGeometry();

    vkDeviceWaitIdle(ctx.device);   // les anciens buffers ne doivent plus servir
    destroyGpuBuffers();
    createGpuBuffers();
}

void Terrain::generateGeometry() {
    vertices.resize(static_cast<size_t>(resX) * resY);

    const float dx = sizeX / static_cast<float>(resX - 1);
    const float dy = sizeY / static_cast<float>(resY - 1);
    const float x0 = -sizeX * 0.5f;
    const float y0 = -sizeY * 0.5f;

    for (int iy = 0; iy < resY; ++iy) {
        for (int ix = 0; ix < resX; ++ix) {
            size_t i = static_cast<size_t>(iy) * resX + ix;
            Vertex v{};
            v.position = glm::vec3(x0 + ix * dx, y0 + iy * dy, heightData[i]);
            v.normal   = glm::vec3(0.0f, 0.0f, 1.0f);
            v.tangent  = glm::vec3(1.0f, 0.0f, 0.0f);
            // UV en unités monde -> carreaux de taille fixe, alignés sur l'origine.
            // uvTiling est toujours >= MIN_UV_TILING : setUvTiling est la seule porte d'entrée.
            v.texCoord = glm::vec2(v.position.x / uvTiling, v.position.y / uvTiling);
            vertices[i] = v;
        }
    }

    // 2 triangles par cellule, sens CCW vu de +Z (cull BACK / frontFace CCW).
    indices.clear();
    indices.reserve(static_cast<size_t>(resX - 1) * (resY - 1) * 6);
    for (int iy = 0; iy < resY - 1; ++iy) {
        for (int ix = 0; ix < resX - 1; ++ix) {
            uint32_t v00 = iy * resX + ix;
            uint32_t v10 = iy * resX + (ix + 1);
            uint32_t v01 = (iy + 1) * resX + ix;
            uint32_t v11 = (iy + 1) * resX + (ix + 1);
            indices.push_back(v00); indices.push_back(v10); indices.push_back(v11);
            indices.push_back(v00); indices.push_back(v11); indices.push_back(v01);
        }
    }
    indexCount = static_cast<uint32_t>(indices.size());

    recomputeNormals();   // plat -> +Z partout
}

void Terrain::recomputeNormals() {
    const float dx = sizeX / static_cast<float>(resX - 1);
    const float dy = sizeY / static_cast<float>(resY - 1);

    auto h = [&](int ix, int iy) -> float {
        ix = std::clamp(ix, 0, resX - 1);
        iy = std::clamp(iy, 0, resY - 1);
        return heightData[static_cast<size_t>(iy) * resX + ix];
    };

    for (int iy = 0; iy < resY; ++iy) {
        for (int ix = 0; ix < resX; ++ix) {
            float dzdx = (h(ix + 1, iy) - h(ix - 1, iy)) / (2.0f * dx);
            float dzdy = (h(ix, iy + 1) - h(ix, iy - 1)) / (2.0f * dy);
            glm::vec3 n = glm::normalize(glm::vec3(-dzdx, -dzdy, 1.0f));
            vertices[static_cast<size_t>(iy) * resX + ix].normal = n;
        }
    }
}

void Terrain::uploadVertices() {
    if (!stagingMapped || vertexBuffer == VK_NULL_HANDLE) return;

    VkDeviceSize vSize = vertices.size() * sizeof(Vertex);
    std::memcpy(stagingMapped, vertices.data(), vSize);

    // Le GPU peut encore lire le vertex buffer de l'image précédente :
    // on attend avant d'écraser son contenu.
    vkDeviceWaitIdle(ctx.device);

    CommandUtils::copyBuffer(ctx.device, ctx.commandPool, ctx.graphicsQueue,
                             stagingBuffer, vertexBuffer, vSize);
}

void Terrain::createGpuBuffers() {
    // Vertex buffer HOST_VISIBLE + mappé en permanence (éditable).
    VkDeviceSize vSize = vertices.size() * sizeof(Vertex);

    // Staging : c'est le CPU qui écrit ici, jamais le GPU qui y lit pour dessiner.
    BufferUtils::createBuffer(
        ctx.physicalDevice, ctx.device, vSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        stagingBuffer, stagingMemory
    );
    vkMapMemory(ctx.device, stagingMemory, 0, vSize, 0, &stagingMapped);

    // Vertex buffer DEVICE_LOCAL : lu à ~450 Go/s au lieu de ~10 via le PCIe.
    BufferUtils::createBuffer(
        ctx.physicalDevice, ctx.device, vSize,
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        vertexBuffer, vertexMemory
    );

    uploadVertices();

    // Index buffer statique device-local.
    VkDeviceSize iSize = indices.size() * sizeof(uint32_t);
    BufferUtils::createDeviceLocalBuffer(
        ctx.physicalDevice, ctx.device, ctx.commandPool, ctx.graphicsQueue,
        indices.data(), iSize, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        indexBuffer, indexMemory
    );

    buildShadowIndices();
    createShadowIndexBuffer();
}

// ---- Grille allégée pour la carte d'ombre : un sommet sur `shadowStride`. ----
void Terrain::buildShadowIndices() {
    shadowIndices.clear();
    shadowIndexCount = 0;
    if (resX < 2 || resY < 2) return;

    const int s = std::max(1, shadowStride);

    // On inclut TOUJOURS la dernière colonne et la dernière ligne,
    // sinon le bord du terrain disparaîtrait de l'ombre.
    std::vector<int> cols, rows;
    for (int x = 0; x < resX - 1; x += s) cols.push_back(x);
    cols.push_back(resX - 1);
    for (int y = 0; y < resY - 1; y += s) rows.push_back(y);
    rows.push_back(resY - 1);

    shadowIndices.reserve((cols.size() - 1) * (rows.size() - 1) * 6);

    for (size_t j = 0; j + 1 < rows.size(); ++j) {
        for (size_t i = 0; i + 1 < cols.size(); ++i) {
            uint32_t v00 = static_cast<uint32_t>(rows[j]     * resX + cols[i]);
            uint32_t v10 = static_cast<uint32_t>(rows[j]     * resX + cols[i + 1]);
            uint32_t v01 = static_cast<uint32_t>(rows[j + 1] * resX + cols[i]);
            uint32_t v11 = static_cast<uint32_t>(rows[j + 1] * resX + cols[i + 1]);

            // Même sens que la grille principale (CCW vu de +Z).
            shadowIndices.push_back(v00); shadowIndices.push_back(v10); shadowIndices.push_back(v11);
            shadowIndices.push_back(v00); shadowIndices.push_back(v11); shadowIndices.push_back(v01);
        }
    }
    shadowIndexCount = static_cast<uint32_t>(shadowIndices.size());
}

void Terrain::createShadowIndexBuffer() {
    if (shadowIndices.empty()) return;
    BufferUtils::createDeviceLocalBuffer(
        ctx.physicalDevice, ctx.device, ctx.commandPool, ctx.graphicsQueue,
        shadowIndices.data(), shadowIndices.size() * sizeof(uint32_t),
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        shadowIndexBuffer, shadowIndexMemory
    );
}

void Terrain::destroyShadowIndexBuffer() {
    if (shadowIndexBuffer) { vkDestroyBuffer(ctx.device, shadowIndexBuffer, nullptr); shadowIndexBuffer = VK_NULL_HANDLE; }
    if (shadowIndexMemory) { vkFreeMemory(ctx.device, shadowIndexMemory, nullptr);    shadowIndexMemory = VK_NULL_HANDLE; }
    shadowIndexCount = 0;
}

void Terrain::setShadowStride(int stride) {
    int s = std::max(1, std::min(stride, 16));
    if (s == shadowStride && shadowIndexBuffer != VK_NULL_HANDLE) return;

    shadowStride = s;
    vkDeviceWaitIdle(ctx.device);
    destroyShadowIndexBuffer();
    buildShadowIndices();
    createShadowIndexBuffer();
}

void Terrain::destroyGpuBuffers() {
    destroyShadowIndexBuffer();
    if (stagingMapped) { vkUnmapMemory(ctx.device, stagingMemory); stagingMapped = nullptr; }
    if (stagingBuffer) { vkDestroyBuffer(ctx.device, stagingBuffer, nullptr); stagingBuffer = VK_NULL_HANDLE; }
    if (stagingMemory) { vkFreeMemory(ctx.device, stagingMemory, nullptr);    stagingMemory = VK_NULL_HANDLE; }
    if (vertexBuffer) { vkDestroyBuffer(ctx.device, vertexBuffer, nullptr); vertexBuffer = VK_NULL_HANDLE; }
    if (vertexMemory) { vkFreeMemory(ctx.device, vertexMemory, nullptr);   vertexMemory = VK_NULL_HANDLE; }
    if (indexBuffer)  { vkDestroyBuffer(ctx.device, indexBuffer, nullptr);  indexBuffer = VK_NULL_HANDLE; }
    if (indexMemory)  { vkFreeMemory(ctx.device, indexMemory, nullptr);     indexMemory = VK_NULL_HANDLE; }
}

void Terrain::setUvTiling(float worldUnitsPerTile) {
    uvTiling = std::max(worldUnitsPerTile, MIN_UV_TILING);
    for (auto& v : vertices) {
        v.texCoord = glm::vec2(v.position.x / uvTiling, v.position.y / uvTiling);
    }
    uploadVertices();
}

float Terrain::heightAtWorld(float wx, float wy) const {
    if (resX < 2 || resY < 2) return 0.0f;

    float fx = (wx + sizeX * 0.5f) / sizeX * (resX - 1);
    float fy = (wy + sizeY * 0.5f) / sizeY * (resY - 1);

    if (!(fx >= 0.0f && fx <= resX - 1)) return 0.0f;   // attrape NaN + hors-terrain
    if (!(fy >= 0.0f && fy <= resY - 1)) return 0.0f;

    int ix = std::clamp(static_cast<int>(std::floor(fx)), 0, resX - 1);
    int iy = std::clamp(static_cast<int>(std::floor(fy)), 0, resY - 1);
    int ix1 = std::min(ix + 1, resX - 1);
    int iy1 = std::min(iy + 1, resY - 1);
    float tx = fx - ix, ty = fy - iy;

    float h00 = heightData[static_cast<size_t>(iy)  * resX + ix];
    float h10 = heightData[static_cast<size_t>(iy)  * resX + ix1];
    float h01 = heightData[static_cast<size_t>(iy1) * resX + ix];
    float h11 = heightData[static_cast<size_t>(iy1) * resX + ix1];

    float h0 = h00 * (1 - tx) + h10 * tx;
    float h1 = h01 * (1 - tx) + h11 * tx;
    return h0 * (1 - ty) + h1 * ty;
}

// ---- Raycast souris -> terrain ----
// On avance le long du rayon par pas réguliers jusqu'à passer sous le sol,
// puis on affine le point d'impact par dichotomie.
namespace {
    // Pas minimum (unités monde). Le pas normal est la taille d'une case de la grille,
    // mais jamais plus petit : sinon un terrain très fin coûterais trop de pas.
    constexpr float RAY_MIN_STEP = 0.25f;
    // nombre max de pas : avec le pas minimum, le rayon porte au moins 1000 unités.
    constexpr int RAY_MAX_STEPS = 4000;
    // Dichotomie : chaque itération coupe l'intervale en deux.
    // 24 itérations = pas divisé par 2^24 (~16 millions) : largement assez précis.
    constexpr int RAY_REFINE_ITERATIONS = 24;
}

bool Terrain::raycast(const glm::vec3& ro, const glm::vec3& rd, glm::vec3& outHit) const {
    auto inside = [&](const glm::vec3& p) {
        return p.x >= -sizeX * 0.5f && p.x <= sizeX * 0.5f &&
               p.y >= -sizeY * 0.5f && p.y <= sizeY * 0.5f;
    };

    float cell = std::min(sizeX / (resX - 1), sizeY / (resY - 1));
    float dt = std::max(cell, RAY_MIN_STEP);

    float t = 0.0f;
    float prevDiff = ro.z - heightAtWorld(ro.x, ro.y);

    for (int i = 0; i < RAY_MAX_STEPS; ++i) {
        t += dt;
        glm::vec3 varPoint = ro + rd * t;
        float diff = varPoint.z - heightAtWorld(varPoint.x, varPoint.y);

        if (prevDiff > 0.0f && diff <= 0.0f && inside(varPoint)) {
            float a = t - dt, b = t;
            for (int k = 0; k < RAY_REFINE_ITERATIONS; ++k) {
                float m = 0.5f * (a + b);
                glm::vec3 pm = ro + rd * m;
                float d = pm.z - heightAtWorld(pm.x, pm.y);
                if (d > 0.0f) a = m; else b = m;
            }
            outHit = ro + rd * (0.5f * (a + b));
            return true;
        }
        prevDiff = diff;
    }
    return false;
}

void Terrain::sculpt(const glm::vec3& center, float radius, float amount) {
    if (radius <= 0.0f) return;

    auto gx = [&](float wx){ return (wx + sizeX * 0.5f) / sizeX * (resX - 1); };
    auto gy = [&](float wy){ return (wy + sizeY * 0.5f) / sizeY * (resY - 1); };

    int minIx = std::clamp(static_cast<int>(std::floor(gx(center.x - radius))), 0, resX - 1);
    int maxIx = std::clamp(static_cast<int>(std::ceil (gx(center.x + radius))), 0, resX - 1);
    int minIy = std::clamp(static_cast<int>(std::floor(gy(center.y - radius))), 0, resY - 1);
    int maxIy = std::clamp(static_cast<int>(std::ceil (gy(center.y + radius))), 0, resY - 1);

    float r2 = radius * radius;

    for (int iy = minIy; iy <= maxIy; ++iy) {
        for (int ix = minIx; ix <= maxIx; ++ix) {
            size_t i = static_cast<size_t>(iy) * resX + ix;
            float wx = vertices[i].position.x;
            float wy = vertices[i].position.y;
            float d2 = (wx - center.x) * (wx - center.x) + (wy - center.y) * (wy - center.y);
            if (d2 > r2) continue;

            float t = std::sqrt(d2) / radius;   // 0 au centre, 1 au bord
            float varFallOf = 1.0f - t * t;     // dôme
            varFallOf = varFallOf * varFallOf; // bords plus doux

            heightData[i] += amount * varFallOf;
            vertices[i].position.z = heightData[i];
        }
    }

    recomputeNormals();
    uploadVertices();
}

void Terrain::smooth(const glm::vec3& center, float radius, float strength) {
    if (radius <= 0.0f) return;

    auto gx = [&](float wx){ return (wx + sizeX * 0.5f) / sizeX * (resX - 1); };
    auto gy = [&](float wy){ return (wy + sizeY * 0.5f) / sizeY * (resY - 1); };

    int minIx = std::clamp(static_cast<int>(std::floor(gx(center.x - radius))), 0, resX - 1);
    int maxIx = std::clamp(static_cast<int>(std::ceil (gx(center.x + radius))), 0, resX - 1);
    int minIy = std::clamp(static_cast<int>(std::floor(gy(center.y - radius))), 0, resY - 1);
    int maxIy = std::clamp(static_cast<int>(std::ceil (gy(center.y + radius))), 0, resY - 1);

    float r2 = radius * radius;

    // Copie en lecture seule : on moyenne sur l'état AVANT édition (pas de biais).
    std::vector<float> src = heightData;
    auto H = [&](int ix, int iy) -> float {
        ix = std::clamp(ix, 0, resX - 1);
        iy = std::clamp(iy, 0, resY - 1);
        return src[static_cast<size_t>(iy) * resX + ix];
    };

    for (int iy = minIy; iy <= maxIy; ++iy) {
        for (int ix = minIx; ix <= maxIx; ++ix) {
            size_t i = static_cast<size_t>(iy) * resX + ix;
            float wx = vertices[i].position.x;
            float wy = vertices[i].position.y;
            float d2 = (wx - center.x) * (wx - center.x) + (wy - center.y) * (wy - center.y);
            if (d2 > r2) continue;

            float t = std::sqrt(d2) / radius;
            float varFallOf = 1.0f - t * t; varFallOf = varFallOf * varFallOf;

            float avg = (H(ix-1,iy) + H(ix+1,iy) + H(ix,iy-1) + H(ix,iy+1)
                       + H(ix-1,iy-1) + H(ix+1,iy-1) + H(ix-1,iy+1) + H(ix+1,iy+1)
                       + H(ix,iy)) / 9.0f;

            float k = std::clamp(varFallOf * strength, 0.0f, 1.0f);
            heightData[i] += (avg - heightData[i]) * k;
            vertices[i].position.z = heightData[i];
        }
    }

    recomputeNormals();
    uploadVertices();
}

void Terrain::flatten(const glm::vec3& center, float radius, float strength, float target) {
    if (radius <= 0.0f) return;

    auto gx = [&](float wx){ return (wx + sizeX * 0.5f) / sizeX * (resX - 1); };
    auto gy = [&](float wy){ return (wy + sizeY * 0.5f) / sizeY * (resY - 1); };

    int minIx = std::clamp(static_cast<int>(std::floor(gx(center.x - radius))), 0, resX - 1);
    int maxIx = std::clamp(static_cast<int>(std::ceil (gx(center.x + radius))), 0, resX - 1);
    int minIy = std::clamp(static_cast<int>(std::floor(gy(center.y - radius))), 0, resY - 1);
    int maxIy = std::clamp(static_cast<int>(std::ceil (gy(center.y + radius))), 0, resY - 1);

    float r2 = radius * radius;

    for (int iy = minIy; iy <= maxIy; ++iy) {
        for (int ix = minIx; ix <= maxIx; ++ix) {
            size_t i = static_cast<size_t>(iy) * resX + ix;
            float wx = vertices[i].position.x;
            float wy = vertices[i].position.y;
            float d2 = (wx - center.x) * (wx - center.x) + (wy - center.y) * (wy - center.y);
            if (d2 > r2) continue;

            float t = std::sqrt(d2) / radius;
            float varFallOf = 1.0f - t * t; varFallOf = varFallOf * varFallOf;

            float k = std::clamp(varFallOf * strength, 0.0f, 1.0f);
            heightData[i] += (target - heightData[i]) * k;
            vertices[i].position.z = heightData[i];
        }
    }

    recomputeNormals();
    uploadVertices();
}

glm::mat4 Terrain::getModelMatrix() const {
    glm::mat4 m = glm::translate(glm::mat4(1.0f), position);
    m = m * glm::mat4_cast(orientation);
    m = glm::scale(m, scale);
    return m;
}

glm::vec3 Terrain::getEulerDegrees() const {
    return glm::degrees(glm::eulerAngles(orientation));
}

void Terrain::setEulerDegrees(const glm::vec3& deg) {
    orientation = glm::quat(glm::radians(deg));
}

void Terrain::saveHeightmap(const std::string& path) const {
    // les hauteurs telles qu'elles sont en mémoires, vues comme une suite d'octets 
    const std::string bytes(reinterpret_cast<const char*>(heightData.data()), heightData.size() * sizeof(float));
    writeFileSafely(path, bytes);
}

void Terrain::loadHeightmap(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Impossible de lire le relief : " + path);
    f.read(reinterpret_cast<char*>(heightData.data()),
           static_cast<std::streamsize>(heightData.size() * sizeof(float)));

    for (size_t i = 0; i < heightData.size() && i < vertices.size(); ++i)
        vertices[i].position.z = heightData[i];

    recomputeNormals();
    uploadVertices();
}

void Terrain::setHeights(const std::vector<float>& h) {
    if (h.size() != heightData.size()) return;

    heightData = h;
    // Resynchronise la géométrie : sans ça, les données changent mais pas l'affichage.
    for (size_t i = 0; i < heightData.size() && i < vertices.size(); ++i) {
        vertices[i].position.z = heightData[i];
    }

    markHeightsChanged();
    recomputeNormals();
    uploadVertices();
}

bool Terrain::loadHeightmapImage(const std::string& path, float minHeight, float maxHeight,
                                 std::string& outError) {
    int w = 0, h = 0, channels = 0;

    // On lit en 16 bits si l'image l'est (les heightmaps 8 bits font des marches).
    std::vector<float> img;
    if (stbi_is_16_bit(path.c_str())) {
        stbi_us* data = stbi_load_16(path.c_str(), &w, &h, &channels, 1);
        if (!data) { outError = stbi_failure_reason(); return false; }
        img.resize(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < img.size(); ++i) img[i] = data[i] / 65535.0f;
        stbi_image_free(data);
    } else {
        stbi_uc* data = stbi_load(path.c_str(), &w, &h, &channels, 1);
        if (!data) { outError = stbi_failure_reason(); return false; }
        img.resize(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < img.size(); ++i) img[i] = data[i] / 255.0f;
        stbi_image_free(data);
    }

    if (w < 2 || h < 2) { outError = "image trop petite"; return false; }

    // Échantillonnage bilinéaire de l'image vers la grille du terrain.
    auto sample = [&](float u, float v) -> float {
        float fx = std::clamp(u, 0.0f, 1.0f) * (w - 1);
        float fy = std::clamp(v, 0.0f, 1.0f) * (h - 1);
        int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
        int x1 = std::min(x0 + 1, w - 1),          y1 = std::min(y0 + 1, h - 1);
        float tx = fx - x0, ty = fy - y0;

        float p00 = img[static_cast<size_t>(y0) * w + x0];
        float p10 = img[static_cast<size_t>(y0) * w + x1];
        float p01 = img[static_cast<size_t>(y1) * w + x0];
        float p11 = img[static_cast<size_t>(y1) * w + x1];
        return (p00 * (1 - tx) + p10 * tx) * (1 - ty)
             + (p01 * (1 - tx) + p11 * tx) * ty;
    };

    std::vector<float> newHeights(static_cast<size_t>(resX) * resY);
    for (int iy = 0; iy < resY; ++iy) {
        for (int ix = 0; ix < resX; ++ix) {
            float u = static_cast<float>(ix) / (resX - 1);
            float v = 1.0f - static_cast<float>(iy) / (resY - 1);   // image : origine en haut
            newHeights[static_cast<size_t>(iy) * resX + ix] =
                minHeight + sample(u, v) * (maxHeight - minHeight);
        }
    }

    setHeights(newHeights);   // resynchronise géométrie + normales + GPU
    return true;
}

void Terrain::createUniformSet() {
    // 1) Le plan du tirroir : une seule case (binding 0), l'UBO,
    //    lue par terrain.vert (matrices) et terrain.frag (lumière).
    VkDescriptorSetLayoutBinding uboBinding{};
    uboBinding.binding          = 0;
    uboBinding.descriptorType   = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    uboBinding.descriptorCount  = 1;
    uboBinding.stageFlags       = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo info{};
    info.sType                  = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount           = 1;
    info.pBindings              = &uboBinding;
    if (vkCreateDescriptorSetLayout(ctx.device, &info, nullptr, &uniformLayout) != VK_SUCCESS)
        throw std::runtime_error("Terrain : echec du layout uniforme");

    // 2) Le tirroir lui-même, pris dans le pool.
    VkDescriptorSetAllocateInfo alloc{};
    alloc.sType                 = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc.descriptorPool        = pool;
    alloc.descriptorSetCount    = 1;
    alloc.pSetLayouts           = &uniformLayout;
    if (vkAllocateDescriptorSets(ctx.device, &alloc, &uniformSet) != VK_SUCCESS)
        throw std::runtime_error("Terrain : echec du set uniforme");

    // 3) On range l'UBO dans le case 0. Une seule fois : le buffer ne change jamais.
    VkDescriptorBufferInfo buf{};
    buf.buffer                  = uniformBuffer;
    buf.offset                  = 0;
    buf.range                   = VK_WHOLE_SIZE;

    VkWriteDescriptorSet write{};
    write.sType                 = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet                = uniformSet;
    write.dstBinding            = 0;
    write.descriptorType        = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.descriptorCount       = 1;
    write.pBufferInfo           = &buf;
    vkUpdateDescriptorSets(ctx.device, 1, &write, 0, nullptr);
}