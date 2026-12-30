#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/MathUtils.hpp>
#include <engine/core/UiHelpers.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <ImGuiFileDialog.h>
#include <ImGuizmo.h>
#include <imgui.h>
#include <glm/glm.hpp>

#include <cmath>
#include <cstdlib>
#include <string>

/*
Le terrain dans l'éditeur : panneau terrain (taille, résolution, bruit, ...)
et le pinceau de scult (rayon, cercle)
*/

void Application::drawTerrainPanel() {
    ImGui::Begin(trWin("Terrain", "terrain").c_str());

    int sstride = terrain->getShadowStride();
    if (ImGui::SliderInt(Lang::tr("Shadow mesh stride"), &sstride, 1, 16)) {
        terrain->setShadowStride(sstride);
        commandBuffer->setTerrain(
            terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
            terrain->getIndexCount(), terrain->getUniformSet(),
            terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount()
        );
    }
    ImGui::TextDisabled(Lang::tr("Shadow triangles: %d"), terrain->getShadowIndexCount() / 3);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Brush"));
    ImGui::Checkbox(Lang::tr("Enable sculpt"), &sculptEnabled);

    ImGui::Text("%s", Lang::tr("Mode:"));
    ImGui::RadioButton(Lang::tr("Raise/Lower"), &brushMode, 0);
    ImGui::RadioButton(Lang::tr("Smooth"), &brushMode, 1);
    ImGui::RadioButton(Lang::tr("Flatten"), &brushMode, 2);

    ImGui::DragFloat(Lang::tr("Radius (units)"), &brushRadius, 0.1f, 0.1f, 200.0f);
    ImGui::DragFloat(Lang::tr("Strength"), &brushStrength, 0.1f, 0.1f, 100.0f);

    if (brushMode == 0)
        ImGui::TextDisabled("%s", Lang::tr("LMB: raise  |  RMB: lower"));
    else if (brushMode == 1)
        ImGui::TextDisabled("%s", Lang::tr("LMB: smooth"));
    else
        ImGui::TextDisabled("%s", Lang::tr("LMB: flatten (height of the first clicked point)"));
    ImGui::TextDisabled("%s", Lang::tr("Wheel: adjust radius"));

    ImGui::Separator();

    if (ImGui::Checkbox(Lang::tr("Show ground"), &terrainVisible)) {
        commandBuffer->setTerrainVisible(terrainVisible);
    }
    ImGui::Separator();

    ImGui::Text("%s", Lang::tr("Size (world units)"));
    ImGui::DragFloat(Lang::tr("Width (X)"), &terrainSizeX, 1.0f, 1.0f, 10000.0f);
    ImGui::DragFloat(Lang::tr("Depth (Y)"), &terrainSizeY, 1.0f, 1.0f, 10000.0f);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Resolution (vertices per axis)"));
    ImGui::DragInt(Lang::tr("Vertices X"), &terrainResX, 1.0f, 2, 1024);
    ImGui::DragInt(Lang::tr("Vertices Y"), &terrainResY, 1.0f, 2, 1024);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Texture"));
    if (ImGui::DragFloat(Lang::tr("Tiling (units)"), &terrainUvTiling, 0.1f, 0.1f, 200.0f)) {
        terrain->setUvTiling(terrainUvTiling);
    }

    if (ImGui::Button(Lang::tr("Checker"))) {
        commandBuffer->setTerrainRenderMode(RenderMode::TerrainChecker);
    }

    ImGui::Spacing();
    if (ImGui::Button(Lang::tr("Regenerate terrain"))) {
        pushUndo();
        terrain->rebuild(terrainResX, terrainResY, terrainSizeX, terrainSizeY);
        commandBuffer->setTerrain(
        terrain->getVertexBufferHandle(), terrain->getIndexBufferHandle(),
        terrain->getIndexCount(), terrain->getUniformSet(),terrain->getShadowIndexBufferHandle(), terrain->getShadowIndexCount());
    }

    ImGui::TextDisabled(Lang::tr("%d x %d vertices, %d triangles"),
        terrain->getResX(), terrain->getResY(), terrain->getIndexCount() / 3);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Procedural generation (noise)"));
    ImGui::DragFloat(Lang::tr("Amplitude"),   &noiseParams.amplitude,   0.1f,  0.0f, 500.0f);
    ImGui::DragFloat(Lang::tr("Scale"),       &noiseParams.scale,       0.5f,  1.0f, 1000.0f);
    ImGui::DragInt  ("Octaves",               &noiseParams.octaves,     1,     1,    8);
    ImGui::DragFloat(Lang::tr("Persistence"), &noiseParams.persistence, 0.01f, 0.0f, 1.0f);
    ImGui::DragFloat(Lang::tr("Lacunarity"),  &noiseParams.lacunarity,  0.01f, 1.0f, 4.0f);
    ImGui::DragInt  ("Seed",                  &noiseParams.seed);

    if (ImGui::Button(Lang::tr("Random seed"))) {
        pushUndo();
        noiseParams.seed = rand();
        bool prevAdd = noiseParams.add;
        noiseParams.add = false;
        terrain->generateNoise(noiseParams);
        noiseParams.add = prevAdd;
    }

    if (ImGui::Button(Lang::tr("Randomize all"))) {
        pushUndo();
        // Helper : réel aléatoire entre a et b.
        auto rnd = [](float a, float b) {
            return a + (b - a) * (rand() / (float)RAND_MAX);
        };
        noiseParams.seed        = rand();
        noiseParams.amplitude   = rnd(5.0f, 40.0f);
        noiseParams.scale       = rnd(15.0f, 120.0f);
        noiseParams.octaves     = 3 + rand() % 4;      // 3 à 6
        noiseParams.persistence = rnd(0.35f, 0.65f);
        noiseParams.lacunarity  = rnd(1.8f, 2.5f);

        bool prevAdd = noiseParams.add;
        noiseParams.add = false;                       // toujours un terrain frais
        terrain->generateNoise(noiseParams);
        noiseParams.add = prevAdd;
    }

    ImGui::Checkbox (Lang::tr("Add to the current terrain"), &noiseParams.add);

    if (ImGui::Button(Lang::tr("Generate terrain (noise)"))) {
        pushUndo();
        terrain->generateNoise(noiseParams);
    }

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Imported heightmap"));
    ImGui::DragFloat(Lang::tr("Min altitude"), &heightmapMin, 0.1f, -500.0f, 500.0f);
    ImGui::DragFloat(Lang::tr("Max altitude"), &heightmapMax, 0.1f, -500.0f, 500.0f);
    if (ImGui::Button(Lang::tr("Import a heightmap..."))) {
        IGFD::FileDialogConfig config; config.path = ".";
        ImGuiFileDialog::Instance()->OpenDialog("LoadHeightmapDlg",
            Lang::tr("Choose a heightmap (greyscale image)"), ".png,.jpg,.jpeg,.tga,.bmp", config);
    }
    ImGui::TextDisabled("%s", Lang::tr("The heightfield is replaced. Ctrl+Z to undo."));

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Auto texturing (altitude / slope)"));
    if (ImGui::Button(Lang::tr("Enable (auto)"))) {
        commandBuffer->setTerrainRenderMode(RenderMode::TerrainLayers);
    }
    bool changed = false;
    changed |= ImGui::DragFloat(Lang::tr("Layer 1 up to"), &terrainLayers.x, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Layer 2 up to"), &terrainLayers.y, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Layer 3 up to"), &terrainLayers.z, 0.1f, -100.0f, 100.0f);
    changed |= ImGui::DragFloat(Lang::tr("Slope threshold"),   &terrainLayers.w, 0.01f, 0.0f, 1.0f);
    if (changed) commandBuffer->setTerrainLayers(terrainLayers);

    ImGui::Separator();
    ImGui::Text("%s", Lang::tr("Ground materials (4 layers)"));
    const char* layerNames[4] = { "Layer 0 (low)", "Layer 1", "Layer 2 (slopes)", "Layer 3 (peaks)" };

    for (int i = 0; i < 4; ++i) {
        ImGui::PushID(i);
        int layerMatIdx = terrain->layerMaterial[i];
        std::string current = (layerMatIdx >= 0 && layerMatIdx < static_cast<int>(materials.size()))
            ? materials[layerMatIdx]->getName() : std::string(Lang::tr("(default)"));

        if (ImGui::BeginCombo(Lang::tr(layerNames[i]), current.c_str())) {
            if (ImGui::Selectable(Lang::tr("(default)"), layerMatIdx < 0)) {
                pushUndo();
                terrain->layerMaterial[i] = -1;
            }
            for (size_t k = 0; k < materials.size(); ++k) {
                bool sel = (layerMatIdx == static_cast<int>(k));
                if (ImGui::Selectable(materials[k]->getName().c_str(), sel)) {
                    pushUndo();
                    terrain->layerMaterial[i] = static_cast<int>(k);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    if (ImGui::SliderFloat(Lang::tr("Blend width"), &terrainRoughness, 0.05f, 10.0f)) {
        commandBuffer->setTerrainMaterial(terrainMetallic, terrainRoughness);
    }
    if (ImGui::IsItemActivated()) pushUndo();
    ImGui::End();
}

void Application::updateBrush() {
    brushActive = false;

    if (isPlaying) return;

    if (!terrainVisible) return;
    if (!sculptEnabled) return;
    if (window->isCursorLocked()) return;
    if (ImGuizmo::IsUsing()) return;

    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse) return;
    if (!ImGui::IsMousePosValid()) return;

    float width = io.DisplaySize.x;
    float height = io.DisplaySize.y;
    if (width <= 0.0f || height <= 0.0f) return;

    if (io.MouseWheel != 0.0f) {
        brushRadius += io.MouseWheel;
        if (brushRadius < 0.1f)   brushRadius = 0.1f;
        if (brushRadius > 200.0f) brushRadius = 200.0f;
    }

    glm::vec3 rayOrigin, rayDir;
    if (!mouseRay(rayOrigin, rayDir)) return;
    glm::mat4 view = camera->getViewMatrix();   // encore utilisé pour dessiner le cercle du pinceau

    // Terrain transformé : on passe le rayon en espace LOCAL du terrain.
    glm::mat4 terrainModel = terrain->getModelMatrix();
    glm::mat4 invM = glm::inverse(terrainModel);
    glm::vec3 localRayOrigin = glm::vec3(invM * glm::vec4(rayOrigin, 1.0f));
    glm::vec3 localRayDir = glm::normalize(glm::vec3(invM * glm::vec4(rayDir, 0.0f)));

    glm::vec3 hit;   // espace LOCAL
    if (!terrain->raycast(localRayOrigin, localRayDir, hit)) return;

    brushHitPos = hit;
    brushActive = true;

    // un geste de navigation (Alt + clic avec la souris émulée...) n'est pas un coup de pinceau
    const bool navigating = mouseNavigating();
    if (!navigating && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                        ImGui::IsMouseClicked(ImGuiMouseButton_Right))) pushUndo();

    if (sculptEnabled && !navigating) {    
        float amount = brushStrength * io.DeltaTime;

        if (brushMode == 0) {
            float dir = 0.0f;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))  dir += 1.0f;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) dir -= 1.0f;
            if (dir != 0.0f)
                terrain->sculpt(brushHitPos, brushRadius, dir * amount);
        }
        else if (brushMode == 1) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                terrain->smooth(brushHitPos, brushRadius, amount);
        }
        else if (brushMode == 2) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                flattenTarget = terrain->heightAtWorld(brushHitPos.x, brushHitPos.y);
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                terrain->flatten(brushHitPos, brushRadius, amount, flattenTarget);
        }
    }

    // Anneau : cercle LOCAL drapé, reprojeté via la matrice du terrain (M).
    constexpr int nbSegments = 48;      // cercle assez rond sans coûter cher
    constexpr float RING_LIFT = 0.02f;  // décollé du sol (unités monde) pour ne pas s'y enfoncer
    ImVec2 pts[nbSegments];
    bool ok = true;
    for (int i = 0; i < nbSegments; ++i) {
        float a = (float)i / nbSegments * Math::TWO_PI;
        glm::vec3 wp = hit + glm::vec3(std::cos(a) * brushRadius,
            std::sin(a) * brushRadius, 0.0f);
        wp.z = terrain->heightAtWorld(wp.x, wp.y) + RING_LIFT;

        glm::vec4 clip = projectionMatrix * view * terrainModel * glm::vec4(wp, 1.0f);
        if (!clipToScreen(clip, width, height, pts[i])) { ok = false; break; }
    }
    if (ok) {
        ImGui::GetBackgroundDrawList()->AddPolyline(
            pts, nbSegments, palette().brush, ImDrawFlags_Closed, 2.0f);
    }
}