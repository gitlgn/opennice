/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - names of the controllers, see pads.h.
 * XInput itself has no names. Its function 108 (XInputGetCapabilitiesEx, in xinput1_4.dll since Windows 8, without a name in the
 * headers) tells maker and product; the device of the same numbers in Windows' list of raw input tells the name its maker gave it. */
#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include "pads.h"
#include "menu.h"
#include "log.h"
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { int id; char name[40], shown[48]; } g_dev[4];   /* id: maker << 16 | product, 0 = unknown */

/* those that call themselves only "Controller" */
static const struct { int id; const char *name; } g_known[] = {
    {0x045e028e, "Xbox 360"}, {0x045e028f, "Xbox 360"}, {0x045e0291, "Xbox 360"}, {0x045e02a1, "Xbox 360"}, {0x045e0719, "Xbox 360"},
    {0x045e02d1, "Xbox One"}, {0x045e02dd, "Xbox One"}, {0x045e02e6, "Xbox One"}, {0x045e02fe, "Xbox One"},
    {0x045e02e0, "Xbox One S"}, {0x045e02ea, "Xbox One S"}, {0x045e02fd, "Xbox One S"}, {0x045e0b20, "Xbox One S"},
    {0x045e02e3, "Xbox Elite"}, {0x045e0b00, "Xbox Elite 2"}, {0x045e0b05, "Xbox Elite 2"}, {0x045e0b22, "Xbox Elite 2"},
    {0x045e0b12, "Xbox Series"}, {0x045e0b13, "Xbox Series"}, {0x045e0b0a, "Xbox Adaptive"}, {0x28de11ff, "Steam Input"}};
static const struct { int maker; const char *name; } g_maker[] = {
    {0x045e, "Xbox"}, {0x2dc8, "8BitDo"}, {0x046d, "Logitech"}, {0x1532, "Razer"}, {0x0f0d, "Hori"}, {0x24c6, "PowerA"}, {0x20d6, "PowerA"},
    {0x0e6f, "PDP"}, {0x044f, "Thrustmaster"}, {0x0738, "Mad Catz"}, {0x3537, "GameSir"}, {0x054c, "PlayStation"}, {0x057e, "Nintendo"}};

static void tidy(char *s)                                /* "Controller (8BitDo Ultimate 2C Wireless Controller)" -> "8BitDo Ultimate 2C" */
{
    static const char *const end[] = {" for windows", "controller", "gamepad", "wireless"};
    size_t n, k;
    int i, again = 1;
    if (!_strnicmp(s, "Controller (", 12) && s[n = strlen(s) - 1] == ')')
        s[n] = 0, memmove(s, s + 12, n - 11);
    while (again)
        for (again = 0, i = 0; i < 4; i++) {
            for (n = strlen(s); n && s[n - 1] == ' '; )
                s[--n] = 0;
            k = strlen(end[i]);
            if (n >= k && !_stricmp(s + n - k, end[i]))
                s[n - k] = 0, again = 1;
        }
}

static int device_name(int id, char *out, int size)      /* 0 = it has none that says anything */
{
    typedef BOOLEAN (WINAPI *product_string)(HANDLE, void *, ULONG);
    HMODULE m = LoadLibraryA("hid.dll");
    product_string get = m ? (product_string)(void *)GetProcAddress(m, "HidD_GetProductString") : NULL;
    RAWINPUTDEVICELIST *l;
    UINT n = 0, i, got;
    out[0] = 0;
    if (!get || GetRawInputDeviceList(NULL, &n, sizeof *l) || !n || (l = malloc(n * sizeof *l)) == NULL)
        return 0;
    got = GetRawInputDeviceList(l, &n, sizeof *l);
    for (i = 0; got != (UINT)-1 && i < got && !out[0]; i++) {
        RID_DEVICE_INFO d = {sizeof d};
        wchar_t path[400], w[128] = L"";
        UINT a = sizeof d, b = 400;
        HANDLE h;
        if (l[i].dwType != RIM_TYPEHID || GetRawInputDeviceInfoW(l[i].hDevice, RIDI_DEVICEINFO, &d, &a) == (UINT)-1)
            continue;
        if (d.hid.usUsagePage != 1 || (d.hid.usUsage != 4 && d.hid.usUsage != 5) || (int)(d.hid.dwVendorId << 16 | d.hid.dwProductId) != id)
            continue;
        if (GetRawInputDeviceInfoW(l[i].hDevice, RIDI_DEVICENAME, path, &b) == (UINT)-1)
            continue;
        if ((h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL)) == INVALID_HANDLE_VALUE)
            continue;
        if (get(h, w, sizeof w - sizeof *w) && WideCharToMultiByte(1252, 0, w, -1, out, size, NULL, NULL))
            tidy(out);
        else
            out[0] = 0;
        CloseHandle(h);
    }
    free(l);
    return out[0] != 0;
}

static void name_it(int slot)
{
    char *s = g_dev[slot].name, full[128];
    int i, id = g_dev[slot].id;
    s[0] = 0;
    for (i = 0; i < (int)(sizeof g_known / sizeof *g_known); i++)
        if (g_known[i].id == id)
            snprintf(s, sizeof g_dev->name, "%s", g_known[i].name);
    if (!s[0] && id && device_name(id, full, sizeof full))
        snprintf(s, sizeof g_dev->name, "%.39s", full);
    for (i = 0; !s[0] && i < (int)(sizeof g_maker / sizeof *g_maker); i++)
        if (g_maker[i].maker == (id >> 16 & 0xffff))
            snprintf(s, sizeof g_dev->name, "%s", g_maker[i].name);
    if (!s[0])
        snprintf(s, sizeof g_dev->name, "Controller %d", slot + 1);
}

void pad_found(int slot)
{
    typedef struct { XINPUT_CAPABILITIES caps; WORD maker, product, version; DWORD more; } caps_ex;
    typedef DWORD (WINAPI *ask)(DWORD, DWORD, DWORD, caps_ex *);
    HMODULE m = LoadLibraryA("xinput1_4.dll");
    ask get = m ? (ask)(void *)GetProcAddress(m, (const char *)108) : NULL;
    caps_ex c;
    memset(&c, 0, sizeof c);
    g_dev[slot].id = get && get(1, (DWORD)slot, 0, &c) == ERROR_SUCCESS ? (int)((DWORD)c.maker << 16 | c.product) : 0;
    name_it(slot);
    log_line("controller %d is %s (%08x)", slot + 1, g_dev[slot].name, g_dev[slot].id);
}

const char *pad_name(int slot)                           /* two of the same kind get their numbers */
{
    int i, same = 0;
    for (i = 0; i < 4; i++)
        same += i != slot && g_pads >> i & 1 && !strcmp(g_dev[i].name, g_dev[slot].name);
    if (!same)
        return g_dev[slot].name;
    snprintf(g_dev[slot].shown, sizeof g_dev->shown, "%s (%d)", g_dev[slot].name, slot + 1);
    return g_dev[slot].shown;
}

int pad_chosen(void)
{
    int i, at = g_set.controller - 1, id = g_set.controller_id;
    if (at < 0)
        return -1;
    if (g_pads >> at & 1 && (!id || g_dev[at].id == id))
        return at;
    for (i = 0; id && i < 4; i++)                        /* it came back with another number */
        if (g_pads >> i & 1 && g_dev[i].id == id)
            return g_set.controller = i + 1, i;
    return -1;
}

int pad_next(int from, int dir)
{
    int n = from;
    while ((n += dir) >= 0 && n <= 4)
        if (!n || g_pads >> (n - 1) & 1)
            return n;
    return from;
}

void pad_choose(int setting)
{
    g_set.controller = setting;
    g_set.controller_id = setting ? g_dev[setting - 1].id : 0;
}
