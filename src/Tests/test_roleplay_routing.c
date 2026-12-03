#include "Gameplay/jkRoleplayPure.h"

#include <assert.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <uchar.h>

#define PLATFORM_WSRELAY 1
#define JKPLAYER_NUM_INFOS 4

typedef struct {
    uint32_t flags, playerNetId;
    char16_t player_name[32];
} SithPlayer;

static SithPlayer jkPlayer_playerInfos[] = {
    {1, 1, u"Kyle"}, {1, 5, u"Mara Jade"}, {0, 7, u"Jan"}, {0, 9, u"Mara Jade"}
};
static uint32_t jkPlayer_maxPlayers = JKPLAYER_NUM_INFOS;
static SithPlayer *sithPlayer_g_pLocalPlayer = &jkPlayer_playerInfos[0];
/* Roleplay on in this game: the host's Host > Advanced box (jkRoleplay_IsOn). */
static int rpOn = 1;
static int jkRoleplay_IsOn(void) { return rpOn; }
static int stdComm_WSRelay_bViewer;
static unsigned sends;
static uint32_t recipient;
static char sent[128];

static void rp_notify_local(const char* text) { (void)text; }
static void sithMulti_SendChatTo(const char* text, int team, int raw, uint32_t id)
{
    assert(team == -1 && raw == -1);
    ++sends;
    recipient = id;
    snprintf(sent, sizeof(sent), "%s", text);
}

static int __wcsicmp(const char16_t* a, const char16_t* b)
{
    while (*a && tolower(*a) == tolower(*b)) { ++a; ++b; }
    return tolower(*a) - tolower(*b);
}
static int rp_execute_parsed(const jkRpSlashParsed* parsed);

/* The registry and engine own these resources. Record their lifecycle calls. */
static int cvars, commands, releases;
static int s_cvarAutoThirdPerson, s_cvarHudPrompts, s_cvarCredits;
static char s_cvarRpName[64], s_cvarRpTitle[64];
static struct {
    int pose, orbitCam, hasSavedState, holstered, photoMode, timeActive, peaceMode;
    int poseTrack, emoteTrack, targetThingIdx;
    float timeHour;
    char promptText[8];
} s_rp;
#define CVARFLAG_GLOBAL 1
static void record_cvar(const char* name, const void* value, int flags)
{
    assert(name && value && flags == CVARFLAG_GLOBAL);
    ++cvars;
}
#define sithCvar_RegisterBool(n,d,p,f) record_cvar(n,p,f)
#define sithCvar_RegisterInt(n,d,p,f) record_cvar(n,p,f)
#define sithCvar_RegisterStr(n,d,p,f) record_cvar(n,p,f)
#define sithConsole_RegisterCommand(fn,n,f) (++commands)
static void rp_ensure_player_wallets(void) {}
typedef int SithThing;
static SithThing thing;
static SithThing* rp_get_local_player(void) { return &thing; }
static void rp_set_orbit_cam(SithThing* p, int on) { assert(p == &thing && !on); ++releases; s_rp.orbitCam = 0; }
static int jkRoleplay_StandUp(SithThing* p) { assert(p == &thing && !s_rp.orbitCam); ++releases; s_rp.pose = 0; s_rp.hasSavedState = 0; return 1; }
static void jkRoleplay_SetHolster(SithThing* p, int on) { assert(p == &thing && !on); ++releases; s_rp.holstered = 0; }
static void rp_set_photo_mode(int on) { assert(!on); ++releases; s_rp.photoMode = 0; }
static void rp_restore_time_snapshot_in_place(void) { assert(s_rp.timeActive); ++releases; }
static void rp_free_time_snapshot(void) { ++releases; s_rp.timeActive = 0; }

#include "roleplay_routing.inc"

static int rp_execute_parsed(const jkRpSlashParsed* parsed)
{
    assert(parsed->cmdId == JKRP_CMD_WHISPER);
    rp_cmd_whisper(parsed->args, "Kyle");
    return 1;
}

int main(void)
{
    assert(jkRoleplay_TrySlashChat("/w mara jade: Hello!"));
    assert(sends == 1 && recipient == 5 && !strcmp(sent, "[Whisper] Kyle: Hello!"));
    assert(jkRoleplay_TrySlashChat("/whisper No matching recipient"));
    assert(jkRoleplay_TrySlashChat("/w Jan: inactive"));
    assert(jkRoleplay_TrySlashChat("/w Kyle: self"));
    assert(jkRoleplay_TrySlashChat("/w Mara Jade: "));
    jkPlayer_playerInfos[3].flags = 1;
    assert(jkRoleplay_TrySlashChat("/w Mara Jade: ambiguous"));
    assert(sends == 1);

    jkPlayer_playerInfos[3].flags = 0;
    rpOn = 0;
    assert(jkRoleplay_TrySlashChat("/w Mara Jade: disabled"));
    // Off in this game: a roleplay command says so locally, never as room chat.
    assert(jkRoleplay_TrySlashChat("/dance"));
    assert(jkRoleplay_TrySlashChat("/me waves"));
    assert(!jkRoleplay_TrySlashChat("/notacommand"));
    assert(!jkRoleplay_TrySlashChat("public chat"));
    rpOn = 1;
    stdComm_WSRelay_bViewer = 1;
    assert(jkRoleplay_TrySlashChat("/w Mara Jade: spectator"));
    assert(!jkRoleplay_TrySlashChat("/dance"));
    assert(!jkRoleplay_TrySlashChat("public chat"));
    assert(sends == 1);

    jkRoleplay_StartupCvars();
    jkRoleplay_StartupCommands();
    int firstCommands = commands;
    assert(cvars == 5 && firstCommands > 0); // no rp_enabled: the host decides
    cvars = commands = 0;
    jkRoleplay_StartupCvars();
    jkRoleplay_StartupCommands();
    assert(cvars == 5 && commands == firstCommands);

    s_rp.orbitCam = s_rp.pose = s_rp.hasSavedState = s_rp.holstered = 1;
    s_rp.photoMode = s_rp.timeActive = s_rp.peaceMode = 1;
    strcpy(s_rp.promptText, "sit");
    rp_release_overrides();
    assert(releases == 6 && !s_rp.peaceMode && !s_rp.promptText[0]);
    rp_release_overrides();
    assert(releases == 6);
    puts("Roleplay routing and session lifecycle passed.");
    return 0;
}
