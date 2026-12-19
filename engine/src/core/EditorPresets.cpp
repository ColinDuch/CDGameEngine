#include <engine/core/EditorPresets.hpp>

namespace {
    // aucun bouton : le geste est désactivé
    constexpr MouseGesture NO_GESTURE { -1, 0 };

    // la navigation de Maya, reprise par Unity et Unreal : tout passe par Alt.
    // panMods : ALt pour Maya, 0 pour Unity et Unreal (le clic molette seul déplace)
    void altNavigation(EditorNavigation& nav, int panMods) {
        nav.orbit       = { GLFW_MOUSE_BUTTON_LEFT,     GLFW_MOD_ALT };
        nav.orbitAlt    = NO_GESTURE;
        nav.pan         = { GLFW_MOUSE_BUTTON_MIDDLE,   panMods };
        nav.zoom        = { GLFW_MOUSE_BUTTON_RIGHT,    GLFW_MOD_ALT };
        // Alt + clic gauche tourne déjà : l'émulateur en ferait AUSSI un clic molette
        nav.emulate3Button = false;
    }

    // Unity, Unreal et Godot : on vole en tenant le clic droit.
    // E monte et Q descend. Ce sont des places sur le clavier E et A en AZERTY.
    // Les touches du moteur (Espcae et Maj) restent en 2e touhce.
    void rightClickFly(InputMap& keys, EditorNavigation& nav) {
        nav.fly         = { GLFW_MOUSE_BUTTON_RIGHT, 0 };
        nav.orbitAlt    = NO_GESTURE;       // sinon le clic droit tournerait et volerait 

        InputBinding& up = keys.binding(ACTION_MOVE_UP);
        up.altKey   = up.key;       // Espace passe en 2ème touche 
        up.key      = GLFW_KEY_E;

        InputBinding& down = keys.binding(ACTION_MOVE_DOWN);
        down.altKey = down.key;     // Maj passe en 2ème touche
        down.key    = GLFW_KEY_Q;
    }

    // les touches et les gestes d'un préréglages, construits dans des réglages neufs.
    // Chaque préréglages ne décrit que ce qui diffère du préréglage Moteur
    void buildPreset(EditorPreset preset, InputMap& keys, EditorNavigation& nav) {
        keys.resetDefaults();       // = les touches du préréglage Moteur
        nav = EditorNavigation{};   // = ses gestes 

        // une touche retrouvée par sa lettre, la même en AZERTY et en QUERTY
        auto letter = [](char c) { return InputMap::keyForChar(c); };
        auto setKey = [&keys](int action, int key, int mods = 0, int altKey = -1) {
            InputBinding& b = keys.binding(action);
            b.key       = key;
            b.altKey    = altKey;
            b.mods      = mods;
        };

        switch (preset) {
            case EditorPreset::Engine:
                break;      // tout est déjà en place
            
            case EditorPreset::Blender:
                setKey(ACTION_TOOL_TRANSLATE,       letter('g'));
                setKey(ACTION_TOOL_ROTATE,          letter('r'));
                setKey(ACTION_TOOL_SCALE,           letter('s'));
                setKey(ACTION_TOGGLE_ORIENTATION,   letter(','));
                setKey(ACTION_DUPLICATE,            letter('d'), GLFW_MOD_SHIFT);
                setKey(ACTION_DELETE,               letter('x'), 0, GLFW_KEY_DELETE);
                setKey(ACTION_REDO,                 letter('z'), GLFW_MOD_CONTROL | GLFW_MOD_SHIFT);
                setKey(ACTION_FOCUS_SELECTION,      GLFW_KEY_KP_DECIMAL, 0, GLFW_KEY_F);  // F : portables sans pavé
                setKey(ACTION_SNAP_MODIFIER,        GLFW_KEY_LEFT_CONTROL, 0, GLFW_KEY_RIGHT_CONTROL);
                nav.orbitAlt = NO_GESTURE;          // le clic droit de Blender ouvre un menu
                break;
            
            case EditorPreset::Maya:
                setKey(ACTION_TOGGLE_ORIENTATION, -1);
                setKey(ACTION_DELETE,             GLFW_KEY_DELETE, 0, GLFW_KEY_BACKSPACE);
                setKey(ACTION_REDO,               letter('z'), GLFW_MOD_SHIFT);
                setKey(ACTION_FOCUS_SELECTION,    GLFW_KEY_F);
                setKey(ACTION_SNAP_MODIFIER,      letter('x'));     // X tenu : aimanter à la grille
                altNavigation(nav, GLFW_MOD_ALT);
                break;

            case EditorPreset::Unity:
                setKey(ACTION_FOCUS_SELECTION,    GLFW_KEY_F);
                setKey(ACTION_SNAP_MODIFIER,      GLFW_KEY_LEFT_CONTROL, 0, GLFW_KEY_RIGHT_CONTROL);
                altNavigation(nav, 0);
                rightClickFly(keys, nav);
                break;

            case EditorPreset::Unreal:
                setKey(ACTION_TOGGLE_ORIENTATION, -1);      // Ctrl + ` : touche morte en AZERTY
                setKey(ACTION_DUPLICATE,          letter('w'), GLFW_MOD_CONTROL);
                setKey(ACTION_FOCUS_SELECTION,    GLFW_KEY_F);
                altNavigation(nav, 0);
                rightClickFly(keys, nav);
                break;

            case EditorPreset::Godot:
                setKey(ACTION_TOGGLE_ORIENTATION, letter('t'));
                rightClickFly(keys, nav);
                break;      // la souris de Godot est déjà celle du moteur

            case EditorPreset::Count:
                break;      // pas un préréglage
        }
    }

    bool sameGesture(const MouseGesture& a, const MouseGesture& b) {
        return a.button == b.button && a.mods == b.mods;
    }
}

const char* editorPresetName(EditorPreset preset) {
    switch (preset) {
        case EditorPreset::Engine:  return "Engine";
        case EditorPreset::Blender: return "Blender";
        case EditorPreset::Maya:    return "Maya";
        case EditorPreset::Unity:   return "Unity";
        case EditorPreset::Unreal:  return "Unreal Engine";
        case EditorPreset::Godot:   return "Godot";
        case EditorPreset::Custom:  return "Custom";
    }
    return "Custom";
}

void applyEditorPreset(EditorPreset preset, InputMap& input, EditorNavigation& nav) {
    InputMap keys;
    EditorNavigation gestures;
    buildPreset(preset, keys, gestures);

    // le clavier suelemnet : la manette reste celle de l'utilisateur
    for (int i = 0; i < ACTION_COUNT; ++i) {
        InputBinding& b = input.binding(i);
        const InputBinding& p = keys.binding(i);
        b.key       = p.key;
        b.altKey    = p.altKey;
        b.mods      = p.mods;
    }
    // les gestes seuelement : les vitesses restent celles de l'utilisateur 
    nav.orbit           = gestures.orbit;
    nav.orbitAlt        = gestures.orbitAlt;
    nav.pan             = gestures.pan;
    nav.zoom            = gestures.zoom;
    nav.fly             = gestures.fly;
    nav.emulate3Button  = gestures.emulate3Button;
}

EditorPreset detectEditorPreset(const InputMap& input, const EditorNavigation& nav) {
    for (int p = 0; p < static_cast<int>(EditorPreset::Count); ++p) {
        InputMap keys;
        EditorNavigation gestures;
        buildPreset(static_cast<EditorPreset>(p), keys, gestures);

        bool same = sameGesture(nav.orbit,      gestures.orbit)
                 && sameGesture(nav.orbitAlt,   gestures.orbitAlt)
                 && sameGesture(nav.pan,        gestures.pan)
                 && sameGesture(nav.zoom,       gestures.zoom)
                 && sameGesture(nav.fly,        gestures.fly)
                 && nav.emulate3Button == gestures.emulate3Button;
        
        for (int i = 0; same && i < ACTION_COUNT; ++i) {
            const InputBinding& a = input.binding(i);
            const InputBinding& b = keys.binding(i);
            same = a.key == b.key && a.altKey == b.altKey && a.mods == b.mods;
        }
        if (same) return static_cast<EditorPreset>(p);
    }
    return EditorPreset::Custom;
}