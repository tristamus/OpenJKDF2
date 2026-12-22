#ifndef JK_TDIR_H
#define JK_TDIR_H
#include <string.h>

/* TDiR Zone's local settings. The .tdc file belongs to the same player
 * as the .mpc, but has no Force powers section. Never reinterpret .mpc. */
#define JKT_PROFILE_PATH (jkTdir_active ? "player\\%s\\%s.tdc" : "player\\%s\\%s.mpc")
enum { JKT_FIELDS = 10, JKT_FIRST_BIN = 151, JKT_READY_BIN = 161 };
extern int jkTdir_active;
extern int jkTdir_values[JKT_FIELDS];
static const int jkTdir_count[JKT_FIELDS] = {8,8,8,8,8,8,8,2,8,8};

/* The first line of the mod's misc/tdirzone.dat. stdConffile_ReadLine takes
 * off one line ending character, so a file saved with Windows line endings
 * still has its carriage return here. */
static inline int jkTdir_IsMarker(const char *line)
{
    static const char marker[] = "tdir-fighters-v1";
    const size_t n = sizeof(marker) - 1;
    return !strncmp(line, marker, n) && (!line[n] || !strcmp(line + n, "\r"));
}

static inline void jkTdir_Reset(void)
{
    static const int defaults[JKT_FIELDS] = {0,2,0,6,6,6,6,1,5,0};
    memcpy(jkTdir_values, defaults, sizeof(defaults));
}

static inline int jkTdir_Read(const char *line)
{
    /* Validate the entire record before touching the current selection. */
    int next[JKT_FIELDS];
    if (strncmp(line, "tdir1: ", 7)) return 0;
    line += 7;
    for (int i = 0; i < JKT_FIELDS; i++) {
        int v = line[i] - '0';
        if (v < 0 || v >= jkTdir_count[i]) return 0;
        next[i] = v;
    }
    line += JKT_FIELDS;
    if (*line && strcmp(line, "\r")) return 0;
    memcpy(jkTdir_values, next, sizeof(next));
    return 1;
}

static inline void jkTdir_Encode(char *digits)
{
    for (int i = 0; i < JKT_FIELDS; i++)
        digits[i] = '0' + jkTdir_values[i];
    digits[JKT_FIELDS] = '\0';
}
#endif
