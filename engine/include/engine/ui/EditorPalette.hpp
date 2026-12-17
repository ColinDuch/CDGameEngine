#pragma once

#include <imgui.h>
#include <iterator>

// Couleurs des repères que l'éditeur dessine par-dessu la scène (gizmo, collisions, portée du son...),
// rangées par role et non par teinte : changer de palette les change toutes, partour. Elles sont opaques ;
// la transparence (objet selectioné ou non) s'ajoute au moment de dessisner, avec withAlpha.
struct EditorPalette {
    ImU32 axisX, axisY, axisZ;      // gizmo d'orientation et gizmo de tranformation
    ImU32 colliderStatic;           // collisions : corps statique
    ImU32 colliderDynamic;          //              corps dynamique
    ImU32 colliderChild;            //              enfant (sa forme n'a pas de corps propre)
    ImU32 colliderCharacter;        //              capsule de personnage 
    ImU32 soundMin, soundMax;       // portée d'une source audio
    ImU32 sun, sunSelected;         // gizmo du soleil
    ImU32 brush;                    // cercle du pinceau de terrain
    // ---- Interface ----
    ImU32 textWarning;              // avertissement (« prendra effet au redémarrage »...)
    ImU32 textError;                // erreur
    ImU32 textPrompt;               // invite à agir (« appuie sur une touche... »)
    ImU32 selectionActive;          // Hiérarchie : texte de l'objet actif (celui de l'Inspecteur)
    ImU32 selectionActiveBg;        //              et son fond
    ImU32 selectionOther;           //              texte des autres objets sélectionnés
    ImU32 selectionOtherBg;         //              et leur fond
    ImU32 notify, notifySelected;   // repères de notification de la timeline d'animation
    ImU32 playhead;                 // tête de lecture de la timeline
    ImU32 profilerSlow;             // profileur : étape qui prend une grosse part de l'image
};

// Count doit rester en dernier : c'est le nombre de palettes 
enum class PaletteKind : int { Standard, ColorBlind, Count };

// noms affichés (clés de traduction), dans l'ordre de PaletteKind
inline constexpr const char* PALETTE_NAMES[] = { "Standard", "Colorblind-friendly" };
static_assert(std::size(PALETTE_NAMES) == static_cast<size_t>(PaletteKind::Count),
              "chaque palette doit avoir un nom");

namespace Palettes {
    // les couleurs d'origine de l'éditeur
    inline constexpr EditorPalette STANDARD = {
        .axisX              = IM_COL32(230,  70,  70, 255),
        .axisY              = IM_COL32( 90, 200,  90, 255),
        .axisZ              = IM_COL32( 80, 140, 245, 255),
        .colliderStatic     = IM_COL32( 90, 160, 255, 255),
        .colliderDynamic    = IM_COL32( 80, 230, 120, 255),
        .colliderChild      = IM_COL32(255, 170,  60, 255),
        .colliderCharacter  = IM_COL32(200, 120, 255, 255),
        .soundMin           = IM_COL32(255, 210,  60, 255),
        .soundMax           = IM_COL32( 80, 170, 255, 255),
        .sun                = IM_COL32(255, 190,  40, 255),
        .sunSelected        = IM_COL32(255, 230, 120, 255),
        .brush              = IM_COL32(255, 220,  60, 255),
        .textWarning        = IM_COL32(255, 179,  51, 255),
        .textError          = IM_COL32(255, 102, 102, 255),
        .textPrompt         = IM_COL32(255, 204,  51, 255),
        .selectionActive    = IM_COL32(255, 199,  77, 255),
        .selectionActiveBg  = IM_COL32(115,  84,  26, 255),
        .selectionOther     = IM_COL32(255, 158,  51, 255),
        .selectionOtherBg   = IM_COL32( 70,  52,  16, 255),
        .notify             = IM_COL32( 90, 200, 255, 255),
        .notifySelected     = IM_COL32(255,  90,  90, 255),
        .playhead           = IM_COL32(255, 190,  60, 255),
        .profilerSlow       = IM_COL32(255, 140,  77, 255),
    };

    // Palette d'Okabe et Ito (2008) : des couleurs choisies pour rester distinctes avec les daltonismes
    // les plus courants. Le rouge et le vert des axes X et Y, que beaucoup confondent, deviennent
    // vermillon et jaune (très différents en clarté) ; les lettres X Y Z restent là en plus
    inline constexpr EditorPalette COLOR_BLIND = {
        .axisX              = IM_COL32(213,  94,   0, 255),     // vermillon
        .axisY              = IM_COL32(240, 228,  66, 255),     // jaune
        .axisZ              = IM_COL32(  0, 114, 178, 255),     // bleu
        .colliderStatic     = IM_COL32( 86, 180, 233, 255),     // bleu ciel
        .colliderDynamic    = IM_COL32(  0, 158, 115, 255),     // vert bleuté
        .colliderChild      = IM_COL32(230, 159,   0, 255),     // orange
        .colliderCharacter  = IM_COL32(204, 121, 167, 255),     // pourpre
        .soundMin           = IM_COL32(230, 159,   0, 255),     // orange
        .soundMax           = IM_COL32( 86, 180, 233, 255),     // bleu ciel
        .sun                = IM_COL32(240, 228,  66, 255),     // jaune
        .sunSelected        = IM_COL32(250, 242, 160, 255),     // jaune clair
        .brush              = IM_COL32(240, 228,  66, 255),     // jaune
        .textWarning        = IM_COL32(230, 159,   0, 255),     // orange
        .textError          = IM_COL32(213,  94,   0, 255),     // vermillon
        .textPrompt         = IM_COL32(240, 228,  66, 255),     // jaune
        // sélection : jaune pour l'objet actif, bleu ciel pour les autres (teinte ET clarté différentes)
        .selectionActive    = IM_COL32(240, 228,  66, 255),     // jaune
        .selectionActiveBg  = IM_COL32( 95,  88,  20, 255),     // jaune très sombre
        .selectionOther     = IM_COL32( 86, 180, 233, 255),     // bleu ciel
        .selectionOtherBg   = IM_COL32( 20,  55,  80, 255),     // bleu très sombre
        .notify             = IM_COL32( 86, 180, 233, 255),     // bleu ciel
        .notifySelected     = IM_COL32(230, 159,   0, 255),     // orange
        .playhead           = IM_COL32(240, 228,  66, 255),     // jaune
        .profilerSlow       = IM_COL32(230, 159,   0, 255),     // orange
    };
}

inline const EditorPalette& paletteOf(PaletteKind kind) {
    return kind == PaletteKind::ColorBlind ? Palettes::COLOR_BLIND : Palettes::STANDARD;
}

// pour les fonctions d'ImGui qui veulent un ImVec4 (TextColor, PushStyleColor) : 0..255 -> 0..1
inline ImVec4 asVec4(ImU32 color) {
    return ImGui::ColorConvertU32ToFloat4(color);
}

// la même copuleur avec une autre opacité ( 0 = invisible, 255 = opaque )
inline ImU32 withAlpha(ImU32 color, int alpha) {
    return (color& ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
}