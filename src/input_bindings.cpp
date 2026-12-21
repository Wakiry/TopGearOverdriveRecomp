#include "input_bindings.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "launcher_i18n.hpp"

namespace tgo::input {

namespace i18n = launcher::i18n;

namespace {

// Masques de OSContPad.button.
constexpr uint16_t kButtonMask[kActionCount] = {
    0, 0, 0, 0,
    0x8000, 0x4000, 0x2000, 0x1000, 0x0020, 0x0010,
    0x0008, 0x0004, 0x0002, 0x0001,
    0x0800, 0x0400, 0x0200, 0x0100,
};

const char* const kActionIds[kActionCount] = {
    "stick_up", "stick_down", "stick_left", "stick_right",
    "a", "b", "z", "start", "l", "r",
    "c_up", "c_down", "c_left", "c_right",
    "dpad_up", "dpad_down", "dpad_left", "dpad_right",
};

constexpr float kDeadZone = 0.15f;
constexpr float kPressThreshold = 0.5f;   // axe utilise comme bouton
constexpr Sint16 kCaptureThreshold = 24000; // axe pousse franchement pendant la saisie

Binding key(SDL_Scancode sc) { return { Binding::Key, sc }; }
Binding button(SDL_GameControllerButton b) { return { Binding::Button, b }; }
Binding plus(SDL_GameControllerAxis a) { return { Binding::AxisPlus, a }; }
Binding minus(SDL_GameControllerAxis a) { return { Binding::AxisMinus, a }; }

const char* const kArrowUp = "\xE2\x86\x91", * const kArrowDown = "\xE2\x86\x93";
const char* const kArrowLeft = "\xE2\x86\x90", * const kArrowRight = "\xE2\x86\x92";

// Valeur 0..1 d'une entree de manette (axe dans le sens voulu, zone morte retiree).
float pad_value(SDL_GameController* c, const Binding& b) {
    switch (b.kind) {
        case Binding::Button:
            return SDL_GameControllerGetButton(c, static_cast<SDL_GameControllerButton>(b.code)) ? 1.0f : 0.0f;
        case Binding::AxisPlus:
        case Binding::AxisMinus: {
            const Sint16 raw = SDL_GameControllerGetAxis(c, static_cast<SDL_GameControllerAxis>(b.code));
            float v = raw < 0 ? raw / 32768.0f : raw / 32767.0f;
            if (b.kind == Binding::AxisMinus) v = -v;
            if (v <= kDeadZone) return 0.0f;
            return std::min(1.0f, v);
        }
        default:
            return 0.0f;
    }
}

void apply(int action, float value, PadInput& pad, float stick[4]) {
    if (action < 4) {
        stick[action] = std::max(stick[action], value);
    }
    else if (value > kPressThreshold) {
        pad.buttons |= kButtonMask[action];
    }
}

void finish_stick(const float stick[4], PadInput& pad) {
    const float x = stick[static_cast<int>(Action::StickRight)] - stick[static_cast<int>(Action::StickLeft)];
    const float y = stick[static_cast<int>(Action::StickUp)] - stick[static_cast<int>(Action::StickDown)];
    pad.x = std::clamp(pad.x + x, -1.0f, 1.0f);
    pad.y = std::clamp(pad.y + y, -1.0f, 1.0f);
}

} // namespace

Bindings default_bindings() {
    Bindings b;
    auto set = [&b](Action a, Slots keys, Slots pad) {
        b.keyboard[static_cast<int>(a)] = keys;
        b.pad[static_cast<int>(a)] = pad;
    };
    set(Action::StickUp, { key(SDL_SCANCODE_UP) }, { minus(SDL_CONTROLLER_AXIS_LEFTY) });
    set(Action::StickDown, { key(SDL_SCANCODE_DOWN) }, { plus(SDL_CONTROLLER_AXIS_LEFTY) });
    set(Action::StickLeft, { key(SDL_SCANCODE_LEFT) }, { minus(SDL_CONTROLLER_AXIS_LEFTX) });
    set(Action::StickRight, { key(SDL_SCANCODE_RIGHT) }, { plus(SDL_CONTROLLER_AXIS_LEFTX) });
    set(Action::A, { key(SDL_SCANCODE_X) }, { button(SDL_CONTROLLER_BUTTON_A) });
    set(Action::B, { key(SDL_SCANCODE_C) }, { button(SDL_CONTROLLER_BUTTON_B), button(SDL_CONTROLLER_BUTTON_X) });
    set(Action::Z, { key(SDL_SCANCODE_Z) }, { plus(SDL_CONTROLLER_AXIS_TRIGGERLEFT) });
    set(Action::Start, { key(SDL_SCANCODE_RETURN) }, { button(SDL_CONTROLLER_BUTTON_START) });
    set(Action::L, { key(SDL_SCANCODE_A) }, { button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) });
    set(Action::R, { key(SDL_SCANCODE_S) }, { button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER), plus(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) });
    set(Action::CUp, { key(SDL_SCANCODE_I) }, { minus(SDL_CONTROLLER_AXIS_RIGHTY) });
    set(Action::CDown, { key(SDL_SCANCODE_K) }, { plus(SDL_CONTROLLER_AXIS_RIGHTY) });
    set(Action::CLeft, { key(SDL_SCANCODE_J) }, { minus(SDL_CONTROLLER_AXIS_RIGHTX) });
    set(Action::CRight, { key(SDL_SCANCODE_L) }, { plus(SDL_CONTROLLER_AXIS_RIGHTX) });
    set(Action::DUp, { key(SDL_SCANCODE_T) }, { button(SDL_CONTROLLER_BUTTON_DPAD_UP) });
    set(Action::DDown, { key(SDL_SCANCODE_G) }, { button(SDL_CONTROLLER_BUTTON_DPAD_DOWN) });
    set(Action::DLeft, { key(SDL_SCANCODE_F) }, { button(SDL_CONTROLLER_BUTTON_DPAD_LEFT) });
    set(Action::DRight, { key(SDL_SCANCODE_H) }, { button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) });
    return b;
}

const char* action_id(Action a) { return kActionIds[static_cast<int>(a)]; }

std::string action_label(Action a) {
    using i18n::tr;
    switch (a) {
        case Action::StickUp: return std::string("Stick ") + kArrowUp;
        case Action::StickDown: return std::string("Stick ") + kArrowDown;
        case Action::StickLeft: return std::string("Stick ") + kArrowLeft;
        case Action::StickRight: return std::string("Stick ") + kArrowRight;
        case Action::A: return "A";
        case Action::B: return "B";
        case Action::Z: return "Z";
        case Action::Start: return "Start";
        case Action::L: return "L";
        case Action::R: return "R";
        case Action::CUp: return std::string("C ") + kArrowUp;
        case Action::CDown: return std::string("C ") + kArrowDown;
        case Action::CLeft: return std::string("C ") + kArrowLeft;
        case Action::CRight: return std::string("C ") + kArrowRight;
        case Action::DUp: return std::string(tr("croix")) + " " + kArrowUp;
        case Action::DDown: return std::string(tr("croix")) + " " + kArrowDown;
        case Action::DLeft: return std::string(tr("croix")) + " " + kArrowLeft;
        case Action::DRight: return std::string(tr("croix")) + " " + kArrowRight;
        default: return "?";
    }
}

std::string binding_id(const Binding& b) {
    switch (b.kind) {
        case Binding::Key: {
            const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(b.code));
            return name != nullptr && name[0] != '\0' ? std::string("key:") + name : "key:#" + std::to_string(b.code);
        }
        case Binding::Button: {
            const char* name = SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(b.code));
            return std::string("button:") + (name != nullptr ? name : "?");
        }
        case Binding::AxisPlus:
        case Binding::AxisMinus: {
            const char* name = SDL_GameControllerGetStringForAxis(static_cast<SDL_GameControllerAxis>(b.code));
            return std::string("axis:") + (b.kind == Binding::AxisPlus ? "+" : "-") + (name != nullptr ? name : "?");
        }
        default:
            return "";
    }
}

bool parse_binding(const std::string& text, Binding& out) {
    if (text.empty()) {
        out = {};
        return true;
    }
    if (text.rfind("key:#", 0) == 0) {
        out = { Binding::Key, std::atoi(text.c_str() + 5) };
        return out.code > 0 && out.code < SDL_NUM_SCANCODES;
    }
    if (text.rfind("key:", 0) == 0) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(text.c_str() + 4);
        if (sc == SDL_SCANCODE_UNKNOWN) return false;
        out = key(sc);
        return true;
    }
    if (text.rfind("button:", 0) == 0) {
        const SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(text.c_str() + 7);
        if (b == SDL_CONTROLLER_BUTTON_INVALID) return false;
        out = button(b);
        return true;
    }
    if (text.rfind("axis:", 0) == 0 && text.size() > 6 && (text[5] == '+' || text[5] == '-')) {
        const SDL_GameControllerAxis a = SDL_GameControllerGetAxisFromString(text.c_str() + 6);
        if (a == SDL_CONTROLLER_AXIS_INVALID) return false;
        out = text[5] == '+' ? plus(a) : minus(a);
        return true;
    }
    return false;
}

std::string binding_name(const Binding& b) {
    switch (b.kind) {
        case Binding::Key: {
            const SDL_Keycode k = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(b.code));
            const char* name = SDL_GetKeyName(k);
            if (name == nullptr || name[0] == '\0') name = SDL_GetScancodeName(static_cast<SDL_Scancode>(b.code));
            if (b.code == SDL_SCANCODE_RETURN) return i18n::tr("Entrée");
            if (b.code == SDL_SCANCODE_UP) return kArrowUp;
            if (b.code == SDL_SCANCODE_DOWN) return kArrowDown;
            if (b.code == SDL_SCANCODE_LEFT) return kArrowLeft;
            if (b.code == SDL_SCANCODE_RIGHT) return kArrowRight;
            return name != nullptr && name[0] != '\0' ? name : "#" + std::to_string(b.code);
        }
        case Binding::Button:
            switch (b.code) {
                case SDL_CONTROLLER_BUTTON_A: return "A";
                case SDL_CONTROLLER_BUTTON_B: return "B";
                case SDL_CONTROLLER_BUTTON_X: return "X";
                case SDL_CONTROLLER_BUTTON_Y: return "Y";
                case SDL_CONTROLLER_BUTTON_BACK: return "Back";
                case SDL_CONTROLLER_BUTTON_GUIDE: return "Guide";
                case SDL_CONTROLLER_BUTTON_START: return "Start";
                case SDL_CONTROLLER_BUTTON_LEFTSTICK: return "L3";
                case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return "R3";
                case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "LB";
                case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "RB";
                case SDL_CONTROLLER_BUTTON_DPAD_UP: return std::string(i18n::tr("croix")) + " " + kArrowUp;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return std::string(i18n::tr("croix")) + " " + kArrowDown;
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return std::string(i18n::tr("croix")) + " " + kArrowLeft;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return std::string(i18n::tr("croix")) + " " + kArrowRight;
                default: {
                    const char* name = SDL_GameControllerGetStringForButton(static_cast<SDL_GameControllerButton>(b.code));
                    return name != nullptr ? name : "?";
                }
            }
        case Binding::AxisPlus:
        case Binding::AxisMinus: {
            const bool pos = b.kind == Binding::AxisPlus;
            switch (b.code) {
                case SDL_CONTROLLER_AXIS_LEFTX: return std::string("LS ") + (pos ? kArrowRight : kArrowLeft);
                case SDL_CONTROLLER_AXIS_LEFTY: return std::string("LS ") + (pos ? kArrowDown : kArrowUp);
                case SDL_CONTROLLER_AXIS_RIGHTX: return std::string("RS ") + (pos ? kArrowRight : kArrowLeft);
                case SDL_CONTROLLER_AXIS_RIGHTY: return std::string("RS ") + (pos ? kArrowDown : kArrowUp);
                case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return "LT";
                case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return "RT";
                default: return "?";
            }
        }
        default:
            return "";
    }
}

void read_keyboard(const Bindings& b, const Uint8* keys, PadInput& pad) {
    float stick[4]{};
    for (int a = 0; a < kActionCount; a++) {
        for (const Binding& slot : b.keyboard[a]) {
            if (slot.kind == Binding::Key && slot.code > 0 && slot.code < SDL_NUM_SCANCODES && keys[slot.code]) {
                apply(a, 1.0f, pad, stick);
            }
        }
    }
    finish_stick(stick, pad);
}

void read_controller(const Bindings& b, SDL_GameController* c, PadInput& pad) {
    float stick[4]{};
    for (int a = 0; a < kActionCount; a++) {
        for (const Binding& slot : b.pad[a]) {
            apply(a, pad_value(c, slot), pad, stick);
        }
    }
    finish_stick(stick, pad);
}

bool is_menu_event(const SDL_Event& ev) {
    if (ev.type == SDL_KEYDOWN) {
        return ev.key.repeat == 0 && ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE;
    }
    if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        return ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK || ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE;
    }
    return false;
}

std::optional<Binding> binding_from_event(const SDL_Event& ev, bool keyboard) {
    if (keyboard) {
        if (ev.type != SDL_KEYDOWN || ev.key.repeat != 0) return std::nullopt;
        const SDL_Scancode sc = ev.key.keysym.scancode;
        if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_F11 || (sc >= SDL_SCANCODE_F5 && sc <= SDL_SCANCODE_F8) ||
            sc == SDL_SCANCODE_DELETE || sc == SDL_SCANCODE_BACKSPACE) {
            return std::nullopt;
        }
        return key(sc);
    }
    if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        const auto b = static_cast<SDL_GameControllerButton>(ev.cbutton.button);
        if (b == SDL_CONTROLLER_BUTTON_BACK || b == SDL_CONTROLLER_BUTTON_GUIDE) return std::nullopt;
        return button(b);
    }
    if (ev.type == SDL_CONTROLLERAXISMOTION) {
        const auto a = static_cast<SDL_GameControllerAxis>(ev.caxis.axis);
        if (ev.caxis.value > kCaptureThreshold) return plus(a);
        if (ev.caxis.value < -kCaptureThreshold && a != SDL_CONTROLLER_AXIS_TRIGGERLEFT && a != SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
            return minus(a);
        }
    }
    return std::nullopt;
}

} // namespace tgo::input
