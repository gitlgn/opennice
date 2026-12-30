/* SPDX-License-Identifier: GPL-3.0-or-later
 * opennice - see steam.h. Steam lists its libraries in steamapps\libraryfolders.vdf, and each library has one
 * steamapps\appmanifest_<number>.acf per app with the name of its folder. */
#include "steam.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int read_file(const char *path, char *out, size_t size)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f)
        return 0;
    n = fread(out, 1, size - 1, f);
    out[n] = 0;
    fclose(f);
    return 1;
}

static const char *quoted(const char *s, const char *key, char *out, size_t size)   /* "key"  "value"; NULL = no more */
{
    char want[40], raw[260];
    wchar_t wide[260];
    const char *a, *b;
    size_t n = 0;
    snprintf(want, sizeof want, "\"%s\"", key);
    if ((s = strstr(s, want)) == NULL || (a = strchr(s + strlen(want), '"')) == NULL || (b = strchr(a + 1, '"')) == NULL)
        return NULL;
    for (a++; a < b && n + 1 < sizeof raw; a++)          /* \\ stands for one \ */
        if (!(a[0] == '\\' && a[1] == '\\'))
            raw[n++] = *a;
    raw[n] = 0;
    out[0] = 0;                                          /* Steam writes UTF-8, the program opens files in Windows' code page */
    if (!MultiByteToWideChar(CP_UTF8, 0, raw, -1, wide, 260) || !WideCharToMultiByte(CP_ACP, 0, wide, -1, out, (int)size, NULL, NULL))
        snprintf(out, size, "%s", raw);
    return b + 1;
}

int steam_folder(int app, const char *kind, int n, char *out, size_t size)
{
    static char vdf[65536];
    char steam[260], lib[260], path[400], acf[4096], dir[120];
    DWORD len = sizeof steam;
    const char *at = vdf;
    int alone;
    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", RRF_RT_REG_SZ, NULL, steam, &len) != ERROR_SUCCESS)
        return 0;
    snprintf(path, sizeof path, "%s\\steamapps\\libraryfolders.vdf", steam);
    alone = !read_file(path, vdf, sizeof vdf);           /* no list: only Steam's own folder */
    while (alone || (at = quoted(at, "path", lib, sizeof lib)) != NULL) {
        if (alone)
            snprintf(lib, sizeof lib, "%s", steam), alone = 0, at = "";
        snprintf(path, sizeof path, "%s\\steamapps\\appmanifest_%d.acf", lib, app);
        if (!read_file(path, acf, sizeof acf) || !quoted(acf, "installdir", dir, sizeof dir) || !dir[0] || n--)
            continue;
        snprintf(out, size, "%s\\steamapps\\%s\\%s", lib, kind, dir);
        for (; *out; out++)
            if (*out == '/')
                *out = '\\';
        return 1;
    }
    return 0;
}
