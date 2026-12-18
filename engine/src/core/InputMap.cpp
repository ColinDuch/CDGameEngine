#include <engine/core/InputMap.hpp>
#include <engine/core/Localization.hpp>

#include <algorithm>
#include <ostream>
#include <sstream>
#include <cctype>
#include <array>

namespace {
    // En dessous, on considère que le stick est au repos (il ne revient jamais à 0 pile).
    constexpr float kDeadzone = 0.25f;
    // les caratères ASCII (0 à 127) : la taille de la table de caractère -> touche
    constexpr int KAsciiCount = 128;
}

void InputMap::resetDefaults() {
    auto set = [&](int a, const char* id, const char* label,
                   int key, int alt, int padBtn, int padAxis, float sign) {
        bindings[a] = InputBinding{ id, label, key, alt, padBtn, padAxis, sign };
    };

    set(ACTION_MOVE_FORWARD,   "move_forward",   "Move forward",
        GLFW_KEY_W, -1, -1, GLFW_GAMEPAD_AXIS_LEFT_Y, -1.0f);
    set(ACTION_MOVE_BACKWARD,  "move_backward",  "Move backward",
        GLFW_KEY_S, -1, -1, GLFW_GAMEPAD_AXIS_LEFT_Y,  1.0f);
    set(ACTION_MOVE_LEFT,      "move_left",      "Move left",
        GLFW_KEY_A, -1, -1, GLFW_GAMEPAD_AXIS_LEFT_X, -1.0f);
    set(ACTION_MOVE_RIGHT,     "move_right",     "Move right",
        GLFW_KEY_D, -1, -1, GLFW_GAMEPAD_AXIS_LEFT_X,  1.0f);
    set(ACTION_MOVE_UP,        "move_up",        "Move up",
        GLFW_KEY_SPACE, -1, GLFW_GAMEPAD_BUTTON_A, -1, 1.0f);
    set(ACTION_MOVE_DOWN,      "move_down",      "Move down",
        GLFW_KEY_LEFT_SHIFT, -1, GLFW_GAMEPAD_BUTTON_B, -1, 1.0f);
    set(ACTION_SPRINT,         "sprint",         "Sprint",
        GLFW_KEY_LEFT_CONTROL, -1, GLFW_GAMEPAD_BUTTON_LEFT_THUMB, -1, 1.0f);
    set(ACTION_TOGGLE_CURSOR,  "toggle_cursor",  "Toggle cursor",
        GLFW_KEY_TAB, -1, GLFW_GAMEPAD_BUTTON_BACK, -1, 1.0f);
    set(ACTION_DESELECT,       "deselect",       "Deselect",
        GLFW_KEY_ESCAPE, -1, -1, -1, 1.0f);
    set(ACTION_FOCUS_SELECTION,"focus_selection","Focus selection",
        GLFW_KEY_F, GLFW_KEY_KP_DECIMAL, -1, -1, 1.0f);
    set(ACTION_SNAP_MODIFIER,  "snap_modifier",  "Snap modifier",
        GLFW_KEY_LEFT_SHIFT, GLFW_KEY_RIGHT_SHIFT, -1, -1, 1.0f);
    
    // raccourcis : W / E / R comptent par leur PLACE (une rangée sous la main, Z / E / R en AZERTY),
    // les autres par leur LETTRE (Ctrl+Z est la touche marquée Z, quelque soit le clabvier)
    auto shortcut = [&](int a, const char* id, const char* label, int key, int mods) {
        bindings[a] = InputBinding{ .id = id, .label = label, .key = key, .mods = mods };
    };
    shortcut(ACTION_TOOL_TRANSLATE,     "tool_translate",     "Translation tool",       GLFW_KEY_W, 0);
    shortcut(ACTION_TOOL_ROTATE,        "tool_rotate",        "Rotation tool",          GLFW_KEY_E, 0);
    shortcut(ACTION_TOOL_SCALE,         "tool_scale",         "Scale tool",             GLFW_KEY_R, 0);
    shortcut(ACTION_TOGGLE_ORIENTATION, "toggle_orientation", "Toggle Global / Local",  keyForChar('x'), 0);
    shortcut(ACTION_DUPLICATE,          "duplicate",          "Duplicate selection",    keyForChar('d'), GLFW_MOD_CONTROL);
    shortcut(ACTION_DELETE,             "delete",             "Delete selection",       GLFW_KEY_DELETE, 0);
    shortcut(ACTION_UNDO,               "undo",               "Undo",                   keyForChar('z'), GLFW_MOD_CONTROL);
    shortcut(ACTION_REDO,               "redo",               "Redo",                   keyForChar('y'), GLFW_MOD_CONTROL);
}

void InputMap::update(GLFWwindow* window) {
    std::copy(std::begin(values), std::end(values), std::begin(previous));

    // première manette connectée qui expose un mapping standard.
    padConnected = false;
    padName.clear();
    for (int j = GLFW_JOYSTICK_1; j <= GLFW_JOYSTICK_LAST; ++j) {
        if (glfwJoystickIsGamepad(j) && glfwGetGamepadState(j, &pad)) {
            padConnected = true;
            const char* n = glfwGetGamepadName(j);
            padName = n ? n : "Gamepad";
            break;
        }
    }
    
    const int held = heldMods(window);
    for (int i = 0; i < ACTION_COUNT; ++i) {
        // un raccourci veut EXACTEMENT ses Ctrl / Maj / Alt : Ctrl+Z ne part pas sur Ctrl+Maj+Z.
        // la touche elle-même ne compte pas (un craccourci sur Maj gauche tient forcéement Maj)
        InputBinding b = bindings[i];
        if (isShortcut(i) && (held & ~modifierBit(b.key)) != b.mods) {
            b.key = -1;
            b.altKey = -1;
        }
        values[i] = evaluate(b, window, gamepadState());
    }
}

int InputMap::heldMods(GLFWwindow* window) {
    auto down = [&](int key) { return glfwGetKey(window, key) == GLFW_PRESS; };
    int mods = 0;
    if (down(GLFW_KEY_LEFT_CONTROL) || down(GLFW_KEY_RIGHT_CONTROL))    mods |= GLFW_MOD_CONTROL;
    if (down(GLFW_KEY_LEFT_SHIFT)   || down(GLFW_KEY_RIGHT_SHIFT))      mods |= GLFW_MOD_SHIFT;
    if (down(GLFW_KEY_LEFT_ALT)     || down(GLFW_KEY_RIGHT_ALT))        mods |= GLFW_MOD_ALT;
    return mods;
}

int InputMap::modifierBit(int key) {
    switch (key) {
        case GLFW_KEY_LEFT_CONTROL: case GLFW_KEY_RIGHT_CONTROL: return GLFW_MOD_CONTROL;
        case GLFW_KEY_LEFT_SHIFT:   case GLFW_KEY_RIGHT_SHIFT:   return GLFW_MOD_SHIFT;
        case GLFW_KEY_LEFT_ALT:     case GLFW_KEY_RIGHT_ALT:     return GLFW_MOD_ALT;
        default: return 0;  
    }
}

int InputMap::keyForChar(char c) {
    // construire une seule fois (au premier apple, GLFW démarré) : glfwGetKeyName donne
    // le caractère de chaque touche de la zone principale selon la disposition du clavier.
    // le pavé numérique est endehors : ses "1", "2" ... ne doivent pas prendre la place des chiffres
    static const std::array<int, KAsciiCount> table = [] {
        std::array<int, KAsciiCount> t;
        t.fill(-1);
        for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_WORLD_2; ++k) {
            const char* n = glfwGetKeyName(k, 0);
            if (!n || n[0] == '\0' || n[1] != '\0') continue;   // pas un seul caractère (é donne deux octets)
            const unsigned char ch = static_cast<unsigned char>(n[0]);
            if (ch < KAsciiCount && t[ch] < 0) t[ch] = k;
        }
        return t;
    }();

    const unsigned char ch = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(c)));
    if (ch < KAsciiCount && table[ch] >= 0) return table[ch];
    // pas sur ce clavier Maj (les chiffres en AZERTY) : la place américaine, celle du 1 / &
    if (ch >= 'a' && ch <= 'z') return GLFW_KEY_A + (ch - 'a');
    if (ch >= '0' && ch <= '9') return GLFW_KEY_0 + (ch - '0');
    return -1;
}

float InputMap::evaluate(const InputBinding& b, GLFWwindow* window, const GLFWgamepadstate* pad) {
    float v = 0.0f;
    if (b.key >= 0 && glfwGetKey(window, b.key) == GLFW_PRESS) v = 1.0f;
    if (b.altKey >= 0 && glfwGetKey(window, b.altKey) == GLFW_PRESS) v = 1.0f;
    return std::max(v, padValue(pad, b.padButton, b.padAxis, b.axisSign));
}

float InputMap::padValue(const GLFWgamepadstate* pad, int button, int axis, float sign) {
    if (!pad) return 0.0f;
    float v= 0.0f;
    if (button >= 0 && pad->buttons[button] == GLFW_PRESS) v = 1.0f;
    if (axis >= 0) {
        // les gâchettes reposent à -1, le signe s'en occupe
        const float a = pad->axes[axis] * sign;
        if (a > kDeadzone) v= std::max(v, (a - kDeadzone) / (1.0f - kDeadzone));
    }
    return v;
}

bool  InputMap::isDown(int action) const { return values[action] > 0.5f; }
float InputMap::value(int action)  const { return values[action]; }

bool InputMap::wasPressed(int action) const {
    return values[action] > 0.5f && previous[action] <= 0.5f;
}

std::string InputMap::keyName(int key) {
    if (key < 0) return Lang::tr("None");
    switch (key) {
        case GLFW_KEY_SPACE:         return Lang::tr("Space");
        case GLFW_KEY_ESCAPE:        return Lang::tr("Escape");
        case GLFW_KEY_ENTER:         return Lang::tr("Enter");
        case GLFW_KEY_TAB:           return Lang::tr("Tab");
        case GLFW_KEY_BACKSPACE:     return Lang::tr("Backspace");
        case GLFW_KEY_DELETE:        return Lang::tr("Delete");
        case GLFW_KEY_LEFT:          return Lang::tr("Left");
        case GLFW_KEY_RIGHT:         return Lang::tr("Right");
        case GLFW_KEY_UP:            return Lang::tr("Up");
        case GLFW_KEY_DOWN:          return Lang::tr("Down");
        case GLFW_KEY_LEFT_SHIFT:    return Lang::tr("Left Shift");
        case GLFW_KEY_RIGHT_SHIFT:   return Lang::tr("Right Shift");
        case GLFW_KEY_LEFT_CONTROL:  return Lang::tr("Left Ctrl");
        case GLFW_KEY_RIGHT_CONTROL: return Lang::tr("Right Ctrl");
        case GLFW_KEY_LEFT_ALT:      return Lang::tr("Left Alt");
        case GLFW_KEY_RIGHT_ALT:     return Lang::tr("Right Alt");
        case GLFW_KEY_KP_DECIMAL:    return Lang::fmt("Numpad %s", ".");
        default: break;
    }
    if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F25)
        return "F" + std::to_string(key - GLFW_KEY_F1 + 1);
    if (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_9)
        return Lang::fmt("Numpad %s", std::to_string(key - GLFW_KEY_KP_0).c_str());

    // Touches imprimables : nom dépendant de la disposition clavier (AZERTY, etc.).
    const char* n = glfwGetKeyName(key, 0);
    if (n && *n) {
        std::string s(n);
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    }
    return Lang::fmt("Key %d", key);
}

std::string InputMap::shortcutName(const InputBinding& b) {
    if (b.key < 0) return keyName(b.key);
    std::string s;
    if (b.mods & GLFW_MOD_CONTROL)  s += "Ctrl+";
    if (b.mods & GLFW_MOD_SHIFT)    s += std::string(Lang::tr("Shift")) + "+";
    if (b.mods & GLFW_MOD_ALT)      s += "Alt+";
    return s + keyName(b.key);
}

std::string InputMap::padButtonName(int b) {
    switch (b) {
        case GLFW_GAMEPAD_BUTTON_A:            return Lang::tr("A / Cross");
        case GLFW_GAMEPAD_BUTTON_B:            return Lang::tr("B / Circle");
        case GLFW_GAMEPAD_BUTTON_X:            return Lang::tr("X / Square");
        case GLFW_GAMEPAD_BUTTON_Y:            return Lang::tr("Y / Triangle");
        case GLFW_GAMEPAD_BUTTON_LEFT_BUMPER:  return "LB";
        case GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER: return "RB";
        case GLFW_GAMEPAD_BUTTON_BACK:         return "Select";
        case GLFW_GAMEPAD_BUTTON_START:        return "Start";
        case GLFW_GAMEPAD_BUTTON_GUIDE:        return "Guide";
        case GLFW_GAMEPAD_BUTTON_LEFT_THUMB:   return "L3";
        case GLFW_GAMEPAD_BUTTON_RIGHT_THUMB:  return "R3";
        case GLFW_GAMEPAD_BUTTON_DPAD_UP:      return Lang::tr("D-Pad Up");
        case GLFW_GAMEPAD_BUTTON_DPAD_RIGHT:   return Lang::tr("D-Pad Right");
        case GLFW_GAMEPAD_BUTTON_DPAD_DOWN:    return Lang::tr("D-Pad Down");
        case GLFW_GAMEPAD_BUTTON_DPAD_LEFT:    return Lang::tr("D-Pad Left");
        default: return "—";
    }
}

int InputMap::pollAnyKey(GLFWwindow* window) {
    for (int k = GLFW_KEY_SPACE; k <= GLFW_KEY_LAST; ++k) {
        if (glfwGetKey(window, k) == GLFW_PRESS) return k;
    }
    return -1;
}

int InputMap::pollAnyPadButton() {
    GLFWgamepadstate pad{};
    for (int j = GLFW_JOYSTICK_1; j <= GLFW_JOYSTICK_LAST; ++j) {
        if (!glfwJoystickIsGamepad(j) || !glfwGetGamepadState(j, &pad)) continue;
        for (int b = 0; b <= GLFW_GAMEPAD_BUTTON_LAST; ++b) {
            if (pad.buttons[b] == GLFW_PRESS) return b;
        }
    }
    return -1;
}

void InputMap::writeTo(std::ostream& os) const {
    for (int i = 0; i < ACTION_COUNT; ++i) {
        const InputBinding& b = bindings[i];
        os << "input." << b.id << "=" << b.key << "," << b.altKey << ","
           << b.padButton << "," << b.padAxis << "," << b.axisSign << "," << b.mods << "\n";
    }
}

bool InputMap::readLine(const std::string& line) {
    const std::string prefix = "input.";
    if (line.rfind(prefix, 0) != 0) return false;

    size_t eq = line.find('=');
    if (eq == std::string::npos) return true;

    std::string id = line.substr(prefix.size(), eq - prefix.size());
    int idx = -1;
    for (int i = 0; i < ACTION_COUNT; ++i) {
        if (id == bindings[i].id) { idx = i; break; }
    }
    if (idx < 0) return true;   // action inconnue ( fichier modifié à la main) : ligne ignorée

    InputBinding& b = bindings[idx];
    std::stringstream ss(line.substr(eq + 1));
    std::string tok;
    int field = 0;
    while (std::getline(ss, tok, ',')) {
        try {
            switch (field) {
                case 0: b.key       = std::stoi(tok); break;
                case 1: b.altKey    = std::stoi(tok); break;
                case 2: b.padButton = std::stoi(tok); break;
                case 3: b.padAxis   = std::stoi(tok); break;
                case 4: b.axisSign  = std::stof(tok); break;
                case 5: b.mods      = std::stoi(tok); break;
                default: break;
            }
        } catch (...) {}
        ++field;
    }
    return true;
}