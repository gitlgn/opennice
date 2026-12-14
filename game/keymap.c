/* SPDX-License-Identifier: GPL-3.0-or-later
 * opeNice2 - keys and gamepad inputs of the driver, see keymap.h */
#include "keymap.h"
#include <windows.h>
#include <xinput.h>
#include <string.h>

#define DEFAULTS {                                                                                                       \
    {{VK_LEFT, 'A'}, {VK_RIGHT, 'D'}, {VK_UP, 'W'}, {VK_DOWN, 'S'}, {VK_SPACE, 0}, {'E', 0}, {'Q', 0}, {'N', VK_SHIFT},     \
     {VK_CONTROL, 'F'}, {'X', 0}, {'C', 0}, {'R', 0}, {'H', 0}, {VK_F1, 'V'}},                                            \
    {{PAD_LX_LEFT, 0}, {PAD_LX_RIGHT, 0}, {PAD_RT, 0}, {PAD_LT, 0}, {13, 0} /* A */, {15, 0} /* X */, {14, 0} /* B */,     \
     {2, 0} /* cross down */, {10, 0} /* RB */, {4, 0} /* cross right */, {3, 0} /* cross left */, {6, 0} /* Back */,     \
     {9, 0} /* LB */, {16, 0} /* Y */}}
unsigned char g_bind[2][CTLS][2] = DEFAULTS;
static const unsigned char g_default[2][CTLS][2] = DEFAULTS;

static const char *const g_file_name[CTLS] = {"left", "right", "gas", "brake", "handbrake", "gearup", "geardown", "nitro", "fire",
                                              "nextweapon", "lastweapon", "reset", "horn", "camera"};

const char *bind_action(int what, int german)
{
    static const char *const en[CTLS] = {"Steer left", "Steer right", "Throttle", "Brake, reverse", "Handbrake", "Gear up", "Gear down", "Nitro",
                                         "Fire weapon", "Next weapon", "Previous weapon", "Back onto the road", "Horn", "Camera"};
    static const char *const de[CTLS] = {"Links lenken", "Rechts lenken", "Gas", "Bremse, r\xfc" "ckw\xe4rts", "Handbremse", "Gang hoch", "Gang runter", "Nitro",
                                         "Waffe feuern", "N\xe4" "chste Waffe", "Vorige Waffe", "Zur\xfc" "ck zur Stra\xdf" "e", "Hupe", "Kamera"};
    return what >= 0 && what < CTLS ? (german ? de : en)[what] : "";
}

const char *bind_input(int dev, int code, int german)
{
    static char t[48];
    int i;
    if (!code)
        return german ? "keine" : "none";
    if (dev == BIND_PAD) {
        static const char *const en[PAD_INPUTS] = {"", "cross up", "cross down", "cross left", "cross right", "Start", "Back", "left stick pressed", "right stick pressed",
            "LB", "RB", "", "", "A", "B", "X", "Y", "LT", "RT", "left stick left", "left stick right", "left stick down", "left stick up",
            "right stick left", "right stick right", "right stick down", "right stick up"};
        static const char *const de[PAD_INPUTS] = {"", "Kreuz hoch", "Kreuz runter", "Kreuz links", "Kreuz rechts", "Start", "Back", "linker Stick gedr\xfc" "ckt", "rechter Stick gedr\xfc" "ckt",
            "LB", "RB", "", "", "A", "B", "X", "Y", "LT", "RT", "linker Stick links", "linker Stick rechts", "linker Stick runter", "linker Stick hoch",
            "rechter Stick links", "rechter Stick rechts", "rechter Stick runter", "rechter Stick hoch"};
        return code > 0 && code < PAD_INPUTS ? (german ? de : en)[code] : "?";
    }
    {
        static const struct { int vk; const char *en, *de; } named[] = {
            {VK_LEFT, "Left", "Links"}, {VK_RIGHT, "Right", "Rechts"}, {VK_UP, "Up", "Hoch"}, {VK_DOWN, "Down", "Runter"},
            {VK_SPACE, "Space", "Leertaste"}, {VK_SHIFT, "Shift", "Umschalt"}, {VK_CONTROL, "Ctrl", "Strg"}, {VK_RETURN, "Enter", "Enter"},
            {VK_TAB, "Tab", "Tab"}, {VK_BACK, "Backspace", "R\xfc" "cktaste"}, {VK_INSERT, "Insert", "Einfg"}, {VK_DELETE, "Delete", "Entf"},
            {VK_HOME, "Home", "Pos1"}, {VK_END, "End", "Ende"}, {VK_PRIOR, "Page up", "Bild hoch"}, {VK_NEXT, "Page down", "Bild runter"},
            {VK_CAPITAL, "Caps Lock", "Feststell"}, {VK_PAUSE, "Pause", "Pause"}, {VK_CLEAR, "Num 5", "Num 5"},
            {VK_MULTIPLY, "Num *", "Num *"}, {VK_DIVIDE, "Num /", "Num /"}, {VK_DECIMAL, "Num ,", "Num ,"}};
        for (i = 0; i < (int)(sizeof named / sizeof *named); i++)
            if (named[i].vk == code)
                return german ? named[i].de : named[i].en;
    }
    if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z'))
        t[0] = (char)code, t[1] = 0;
    else if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9)
        snprintf(t, sizeof t, "Num %d", code - VK_NUMPAD0);
    else if (code >= VK_F1 && code <= VK_F24)
        snprintf(t, sizeof t, "F%d", code - VK_F1 + 1);
    else if (!GetKeyNameTextA((LONG)(MapVirtualKeyA((UINT)code, MAPVK_VK_TO_VSC) << 16), t, sizeof t) || !t[0])
        snprintf(t, sizeof t, "%s %d", german ? "Taste" : "key", code);
    return t;
}

const char *bind_text(int dev, int what, int german)
{
    static char t[2][96];
    static int which;
    const unsigned char *b = g_bind[dev][what];
    char *o = t[which ^= 1];
    if (!b[0])
        snprintf(o, 96, "%s", bind_input(dev, 0, german));
    else if (!b[1])
        snprintf(o, 96, "%s", bind_input(dev, b[0], german));
    else {
        snprintf(o, 96, "%s, ", bind_input(dev, b[0], german));
        snprintf(o + strlen(o), 96 - strlen(o), "%s", bind_input(dev, b[1], german));
    }
    return o;
}

int bind_allowed(int dev, int code)
{
    static const int kept[] = {VK_ESCAPE, VK_F2, VK_F3, VK_F4, VK_F6, VK_F7, VK_F8, VK_F10, VK_F11, VK_F12, VK_OEM_PLUS, VK_ADD, VK_OEM_MINUS,
                               VK_SUBTRACT, VK_MENU, VK_LWIN, VK_RWIN, VK_APPS, VK_NUMLOCK, VK_SNAPSHOT};
    int i;
    if (dev == BIND_PAD)                                 /* Start: pause; right stick pressed: the mark for the log */
        return code > 0 && code < PAD_INPUTS && code != 5 && code != 8 && code != 11 && code != 12;
    if (code <= VK_XBUTTON2 || code > 255)
        return 0;
    for (i = 0; i < (int)(sizeof kept / sizeof *kept); i++)
        if (kept[i] == code)
            return 0;
    return 1;
}

int bind_has(int dev, int what, int code)
{
    return code && (g_bind[dev][what][0] == code || g_bind[dev][what][1] == code);
}

int bind_set(int dev, int what, int code)
{
    unsigned char *b = g_bind[dev][what];
    int i, lost = -1;
    if (!bind_allowed(dev, code))
        return -1;
    for (i = 0; i < CTLS; i++) {
        unsigned char *o = g_bind[dev][i];
        if (i == what || !bind_has(dev, i, code))
            continue;
        if (o[0] == code)
            o[0] = o[1];
        o[1] = 0, lost = i;
    }
    if (b[0] == code)                                    /* the same once more: it alone */
        b[1] = 0;
    else
        b[1] = b[0], b[0] = (unsigned char)code;
    return lost;
}

void bind_default(int dev) { memcpy(g_bind[dev], g_default[dev], sizeof g_bind[dev]); }

int bind_analog(int code) { return code >= PAD_LT && code < PAD_INPUTS; }

float bind_pad(const void *gamepad, int code)
{
    const XINPUT_GAMEPAD *p = gamepad;
    const float dead = 0.15f;
    float v;
    if (code <= 0 || code >= PAD_INPUTS)
        return 0;
    if (code <= 16)
        return p->wButtons & 1 << (code - 1) ? 1.0f : 0.0f;
    if (code == PAD_LT || code == PAD_RT)
        return (code == PAD_LT ? p->bLeftTrigger : p->bRightTrigger) / 255.0f;
    v = (code <= PAD_LY_UP ? (code <= PAD_LX_RIGHT ? p->sThumbLX : p->sThumbLY) : (code <= PAD_RX_RIGHT ? p->sThumbRX : p->sThumbRY)) / 32767.0f;
    v = (code - PAD_LX_LEFT) % 2 ? v : -v;               /* left and down are the negative side */
    v = v > 1 ? 1 : v;
    return v < dead ? 0 : (v - dead) / (1 - dead);
}

int bind_put(const char *name, int n)
{
    int dev, i;
    if (!strncmp(name, "keys_", 5))
        dev = BIND_KEYS;
    else if (!strncmp(name, "pad_", 4))
        dev = BIND_PAD;
    else
        return 0;
    name = strchr(name, '_') + 1;
    for (i = 0; i < CTLS; i++)
        if (!strcmp(name, g_file_name[i])) {
            int a = n & 255, b = n >> 8 & 255;
            g_bind[dev][i][0] = (unsigned char)(bind_allowed(dev, a) ? a : 0);
            g_bind[dev][i][1] = (unsigned char)(bind_allowed(dev, b) && b != a ? b : 0);
            if (!g_bind[dev][i][0])
                g_bind[dev][i][0] = g_bind[dev][i][1], g_bind[dev][i][1] = 0;
            return 1;
        }
    return 0;
}

void bind_save(FILE *f)
{
    int dev, i;
    for (dev = 0; dev < 2; dev++)
        for (i = 0; i < CTLS; i++)
            fprintf(f, "%s_%s=%d\n", dev ? "pad" : "keys", g_file_name[i], g_bind[dev][i][0] | g_bind[dev][i][1] << 8);
}
