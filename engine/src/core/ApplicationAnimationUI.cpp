#include <engine/core/Application.hpp>
#include <engine/core/Localization.hpp>
#include <engine/core/UiHelpers.hpp>

#include <engine/renderer/Animation.hpp>

#include <engine/ui/EditorPalette.hpp>

#include <ImGuiFileDialog.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

/*
Le mode éditeur d'animations : panneau et timeline
(clips, chargement, vitesse, fondu, lecture, notifies)
*/

void Application::drawAnimationPanel() {
    if(!showAnimationPanel) return;
    ImGui::Begin(trWin("Animation", "animation").c_str(), &showAnimationPanel, panelFlags);

    if (selectedObjectIndex < 0 || selectedObjectIndex >= static_cast<int>(sceneObjects.size())) {
        ImGui::TextDisabled("%s", Lang::tr("Select an object."));
        ImGui::End();
        return;
    }

    auto& obj =sceneObjects[selectedObjectIndex];
    int meshIdx = obj->meshIndex;
    if (meshIdx < 0 || meshIdx >= static_cast<int>(availableMeshes.size()) || !availableMeshes[meshIdx]->isSkinned()) {
        ImGui::TextDisabled("%s", Lang::tr("This object has no skeleton."));
        ImGui::End();
        return;
    }

    auto& mesh = availableMeshes[meshIdx];
    const auto& clips = mesh->getClips();

    ImGui::TextDisabled("%d %s", static_cast<int>(mesh->getSkeleton().skinnedCount()),Lang::tr("bones"));

    if (ImGui::Button(Lang::tr("Load animation (FBX)..."))) {
        IGFD::FileDialogConfig config;
        config.path = ".";
        ImGuiFileDialog::Instance()->OpenDialog("LoadAnimDlg", Lang::tr("Load animation (FBX)..."), ".fbx,.gltf,.glb,.dae", config);
    }

    ImGui::Separator();

    if (clips.empty()) {
        ImGui::TextDisabled("%s", Lang::tr("No clip. Load an animation file."));
    } else {
        
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##animfilter", Lang::tr("Search..."), animFilter, sizeof(animFilter));

        // comparaison insensible à la casse, sur un fragment quelconque du nom
        auto matches = [&](const std::string& name) {
            if (animFilter[0] == '\0') return true;
            std::string a = name, b = animFilter;
            std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return std::tolower(c); });
            std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return std::tolower(c); });
            return a.find(b) != std::string::npos;
        };

        int nbVisibles = 0;
        for (int k = 0; k < static_cast<int>(clips.size()); ++k) {
            if (matches(clips[k].name)) ++nbVisibles;
        }
        ImGui::TextDisabled("%d / %d %s", nbVisibles, static_cast<int>(clips.size()), Lang::tr("clips"));

        if (ImGui::BeginListBox("##clipslist", ImVec2(-1.0f, 160.0f))) {
            if (matches(Lang::tr("Bind pose"))) {
                if (matches(Lang::tr("Bind pose"))) {
                    if (ImGui::Selectable(Lang::tr("Bind pose"), obj->animClip < 0)) {
                        obj->playClip(-1, 0.0f);
                    }
                }
            }
            for (int k = 0; k <static_cast<int>(clips.size()); ++k) {
                if (!matches(clips[k].name)) continue;

                std::string label = clips[k].name + "##clip" + std::to_string(k);
                if (ImGui::Selectable(label.c_str(), obj->animClip == k)) {
                    obj->playClip(k, obj->animBlendDuration);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%.2f s   %d %s", clips[k].duration, static_cast<int>(clips[k].channels.size()), Lang::tr("channels"));
                }
            }
            ImGui::EndListBox();
        }


        if (obj->animClip >= 0 && obj->animClip < static_cast<int>(clips.size())) {
            const AnimationClip& c= clips[obj->animClip];
            ImGui::Checkbox(Lang::tr("Playing"), &obj->animPlaying);
            ImGui::SameLine();
            ImGui::Checkbox(Lang::tr("Loop"), &obj->animLoop);
            ImGui::SameLine();
            ImGui::Checkbox(Lang::tr("In place"), &mesh->getClipsMutable()[obj->animClip].inPlace);
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", Lang::tr("The body no longer moves away: the movement comes from the physics, not the animation."));
            }
            ImGui::DragFloat(Lang::tr("Speed"), &obj->animSpeed, 0.01f, -3.0f, 3.0f, "%.2f");
            ImGui::SliderFloat(Lang::tr("Time"), &obj->animTime, 0.0f, c.duration > 0.0f ? c.duration : 1.0f, "%.2f s");
            ImGui::DragFloat(Lang::tr("Blend time"), &obj->animBlendDuration, 0.01f, 0.0f, 1.0f, "%.2f s");
            ImGui::TextDisabled("%s : %.2f s, %d %s", c.name.c_str(),c.duration, static_cast<int>(c.channels.size()), Lang::tr("channels"));

            // suppression, avec confirmation : Ctrl+Z ne peut pas la défaire
            if (!isPlaying && ImGui::Button(Lang::tr("Delete clip"))) {
                clipToDelete = obj->animClip;
                ImGui::OpenPopup("###deleteclip");
            }
        }
    }

    // fenêtre de confirmation, hors du bloc du clip : elle reste ouverte même si la sélection change
    const std::string title = std::string(Lang::tr("Delete clip?")) + "###deleteclip";
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const bool valid = clipToDelete >= 0 && clipToDelete < static_cast<int>(clips.size());
        if (valid) {
            ImGui::TextUnformatted(Lang::fmt("Delete the clip '%s'?", clips[clipToDelete].name.c_str()).c_str());
            ImGui::TextDisabled("%s", Lang::tr("Objects playing it return to the bind pose. Saving makes it permanent."));
        }
        if (ImGui::Button(Lang::tr("Remove")) && valid) {
            deleteClip(meshIdx, clipToDelete);
            clipToDelete = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Cancel")) || !valid) {
            clipToDelete = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    ImGui::End();
}

void Application::drawTimelinePanel() {
    if (!showTimelinePanel) return;
    ImGui::Begin(trWin("Timeline", "timeline").c_str(), &showTimelinePanel, panelFlags);

    if (animTargetIndex < 0 || animTargetIndex >= static_cast<int>(sceneObjects.size())
        || sceneObjects[animTargetIndex]->isEmpty()) {
        ImGui::TextDisabled("%s", Lang::tr("No animated object."));
        ImGui::End();
        return;
    }

    auto& obj = sceneObjects[animTargetIndex];
    const auto& mesh = availableMeshes[obj->meshIndex];
    const auto& clips = mesh->getClips();

    if (obj->animClip < 0 || obj->animClip >= static_cast<int>(clips.size())) {
        ImGui::TextDisabled("%s", Lang::tr("Selecte a clip in the Animation panel."));
        ImGui::End();
        return;
    }

    const AnimationClip& clip = clips[obj->animClip];
    float dur = (clip.duration > 0.0f) ? clip.duration : 1.0f;

    // transport
    if (ImGui::Button(obj->animPlaying ? "||" : ">", ImVec2(32, 0))) obj->animPlaying = !obj->animPlaying;
    ImGui::SameLine();
    if (ImGui::Button("|<", ImVec2(32, 0))) obj->animTime = 0.0f;
    ImGui::SameLine();
    ImGui::Checkbox(Lang::tr("Loop"), &obj->animLoop);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::DragFloat(Lang::tr("Speed"), &obj->animSpeed, 0.01f, -3.0f, 3.0f, "x%.2f");
    ImGui::SameLine();
    ImGui::TextDisabled("%.2f / %.2f s  (%d / %d)", obj->animTime, dur,
        static_cast<int>(obj->animTime * clip.fps), static_cast<int>(dur * clip.fps));
    
    // pistes 
    const float trackH = 46.0f;
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    if (width < 40.0f) {ImGui::End(); return; }

    ImVec2 p1 = ImVec2(p0.x + width, p0.y + trackH);
    ImDrawList* dl =ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(28, 28, 32, 255), 3.0f);
    dl->AddRect(p0, p1, IM_COL32(70, 70, 80, 255), 3.0f);

    // Graduations : une par seconde, plus fines toutes les 0.1 s si la place le permet.
    // On compte en entiers (i) au lieu d'additionner des 0.1 : une somme de flottants
    // dérive (0.1 + 0.1 + ... donne 0.99999 et pas 1) et rattait des graduations.
    float pxPerSec = width / dur;
    const int ticksPerSecond = (pxPerSec > 300.0f) ? 10 : 1;
    const int tickCount = static_cast<int>(dur * ticksPerSecond + ANIM_TIME_EPSILON);
    for (int i = 0; i <= tickCount; ++i) {
        float t = static_cast<float>(i) / ticksPerSecond;
        float x = p0.x + (t / dur) * width;
        bool major = (i % ticksPerSecond == 0);     // pile sur uen seconde entière
        dl->AddLine(ImVec2(x, p1.y - (major ? 14.0f : 7.0f)), ImVec2(x, p1.y), IM_COL32(110, 110, 120, 255));
        if (major && pxPerSec > 40.0f) {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%.0f", t);
            dl->AddText(ImVec2(x +3.0f, p0.y + 3.0f), IM_COL32(150, 150, 160, 255), buf);
        }
    }

    // tête de lecture
    float headX = p0.x + (obj->animTime / dur) * width;
    const ImU32 headColor = palette().playhead;
    dl->AddLine(ImVec2(headX - 6.0f, p0.y), ImVec2(headX, p1.y), headColor, 2.0f);
    dl->AddTriangleFilled(ImVec2(headX - 6.0f, p0.y), ImVec2(headX + 6.0f, p0.y), ImVec2(headX, p0.y +9.0f), headColor);

    // marqueurs de notification
    auto& clipsMut = availableMeshes[obj->meshIndex]->getClipsMutable();
    AnimationClip& clipMut = clipsMut[obj->animClip];

    for (int n = 0; n < static_cast<int>(clipMut.notifies.size()); ++n) {
        float nx = p0.x + (clipMut.notifies[n].time / dur) * width;
        bool sel = (n == animSelectedNotify);
        const ImU32 col = sel ? palette().notifySelected : palette().notify;
        // selectionné : couleur, mais auyssi trait plus épais et point plus gros (pixels)
        constexpr float DOT_RADIUS = 5.0f;
        constexpr float DOT_RADIUS_SELECTED = 7.5f;

        dl->AddLine(ImVec2(nx, p0.y + 12.0f), ImVec2(nx, p1.y), col, sel ? 3.0f : 2.0f);
        dl->AddCircleFilled(ImVec2(nx, p0.y + 12.0f), sel ? DOT_RADIUS_SELECTED : DOT_RADIUS, col);
        dl->AddText(ImVec2(nx + 7.0f, p0.y + 16.0f), col, clipMut.notifies[n].name.c_str());
    }

    // zone cliquable
    ImGui::InvisibleButton("##track", ImVec2(width, trackH), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    float mouseT = std::clamp((ImGui::GetIO().MousePos.x - p0.x) / width, 0.0f, 1.0f) * dur;
    // le clic droit pose une notification à l'endroit de la souris 
    if ( ImGui::IsItemClicked(ImGuiMouseButton_Right) && animNotifyName[0] != '\0') {
        clipMut.notifies.push_back({ mouseT, std::string(animNotifyName) });
        animSelectedNotify = static_cast<int>(clipMut.notifies.size()) - 1;
    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        animSelectedNotify = -1;
        float best = 8.0f / width * dur;
        for (int n = 0; n < static_cast<int>(clipMut.notifies.size()); ++n) {
            float d = std::abs(clipMut.notifies[n].time - mouseT);
            if (d < best) {
                best = d;
                animSelectedNotify = n;
            }
        }
        animDraggingNotify =(animSelectedNotify >= 0);
        if (!animDraggingNotify) obj->animPlaying = false;
    }

    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        if (animDraggingNotify && animSelectedNotify >=0 && animSelectedNotify < static_cast<int>(clipMut.notifies.size())) {
            clipMut.notifies[animSelectedNotify].time = mouseT;
        } else {
            obj->animTime = mouseT;
        }
    }

    if (ImGui::IsItemDeactivated()) animDraggingNotify = false;

    ImGui::Separator();
    ImGui::SetNextItemWidth(140.0f);
    ImGui::InputText(Lang::tr("Notify name"), animNotifyName, sizeof(animNotifyName));
    ImGui::SameLine();
    ImGui::TextDisabled("%s", Lang::tr("Right-click the track to add"));

    if (animSelectedNotify >= 0 && animSelectedNotify < static_cast<int>(clipMut.notifies.size())) {
        AnimNotify& note = clipMut.notifies[animSelectedNotify];
        ImGui::SetNextItemWidth(140.0f);
        ImGui::DragFloat(Lang::tr("Notify time"), &note.time, 0.005f, 0.0f, dur, "%.3f s");
        ImGui::SameLine();
        ImGui::TextDisabled("%s %d", Lang::tr("frame"), static_cast<int>(note.time * clipMut.fps));
        ImGui::SameLine();
        if (ImGui::Button(Lang::tr("Delete notify"))) {
            clipMut.notifies.erase(clipMut.notifies.begin() + animSelectedNotify);
            animSelectedNotify = -1;
        }
    }
    
    ImGui::End();
}