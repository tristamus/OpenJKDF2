/*
 * Automated regression suite for all engine, COG, 3DO/MAT/cache, MotS gameplay,
 * renderer, timing, audio, networking, physics, and puppet bugfixes ported onto
 * tristamus/OpenJKDF2.
 *
 * Run via: sh packaging/wasm/test/mots-engine-ports-test.sh
 */

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "Dss/sithMulti.h"
#include "Devices/sithComm.h"
#include "Devices/sithSound.h"
#include "Engine/rdPuppet.h"
#include "Engine/sithCamera.h"
#include "Gameplay/sithDuel.h"
#include "Gameplay/sithDuelState.h"
#include "Gameplay/sithInventory.h"
#include "Main/jkRes.h"
#include "Platform/Networking/WSRelay/stdComm_WSRelay.h"
#include "World/sithModel.h"

static int g_checks = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond);            \
            exit(1);                                                           \
        }                                                                      \
    } while (0)

/* --------------------------------------------------------------------------
 * Minimal host/allocator/runtime environment for extracted production code
 * -------------------------------------------------------------------------- */

static int g_liveAllocs = 0;
static void *test_alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (p)
        ++g_liveAllocs;
    return p;
}
static void *test_realloc(void *old, size_t n)
{
    if (!old)
        return test_alloc(n);
    return realloc(old, n ? n : 1);
}
static void test_free(void *p)
{
    if (p) {
        --g_liveAllocs;
        free(p);
    }
}

#undef SITH_ALLOC
#undef SITH_REALLOC
#undef SITH_FREE
#undef RDROID_ALLOC
#undef RDROID_FREE
#undef STD_ALLOC
#undef STD_FREE
#define SITH_ALLOC(sz) test_alloc(sz)
#define SITH_REALLOC(p, sz) test_realloc(p, sz)
#define SITH_FREE(p) test_free(p)
#define RDROID_ALLOC(sz) test_alloc(sz)
#define RDROID_FREE(p) test_free(p)
#define STD_ALLOC(sz) test_alloc(sz)
#define STD_FREE(p) test_free(p)

#undef SITH_ASSERTREL
#undef RD_ASSERTREL
#undef RD_ASSERT
#define SITH_ASSERTREL(c) CHECK(c)
#define RD_ASSERTREL(c) CHECK(c)
#define RD_ASSERT(c) CHECK(c)

#define _memset memset
#define _memcpy memcpy
#define _memcmp memcmp
#define _strcmp strcmp
#define _strlen strlen
#define _strncpy strncpy
#define _atoi atoi
#define _sprintf sprintf

void stdPlatform_Memcpy32(void *dst, const void *src, uint32_t len)
{
    memmove(dst, src, len);
}
void stdPlatform_Memzero32(void *dst, uint32_t len)
{
    memset(dst, 0, len);
}
int stdPlatform_Printf(const char *fmt, ...)
{
    (void)fmt;
    return 0;
}
int stdPrintf(int (*fn)(const char *, ...), const char *file, int line, const char *fmt, ...)
{
    (void)fn;
    (void)file;
    (void)line;
    (void)fmt;
    return 0;
}
int jk_printf(const char *fmt, ...)
{
    (void)fmt;
    return 0;
}
void stdString_SafeStrCopy(char *dst, const char *src, int cap)
{
    if (!dst || cap <= 0)
        return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, (size_t)cap, "%s", src);
}
int stdString_snprintf(char *dst, int cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(dst, (size_t)cap, fmt, ap);
    va_end(ap);
    return r;
}
char *stdFileFromPath(char *path)
{
    char *slash = strrchr(path, '\\');
    char *fslash = strrchr(path, '/');
    if (fslash && (!slash || fslash > slash))
        slash = fslash;
    return slash ? slash + 1 : path;
}
uint32_t stdCalcBitPos(int32_t val)
{
    uint32_t pos = 0;
    uint32_t u = (uint32_t)val;
    while (u > 1) {
        u >>= 1;
        ++pos;
    }
    return pos;
}

/* Borrowed-key hash table using tHashTable from General/stdHashtbl.h */
typedef struct TestHashNode {
    const char *key;
    void *val;
    struct TestHashNode *next;
} TestHashNode;

static unsigned hash_ci(const char *s, int mod)
{
    unsigned h = 2166136261u;
    for (; s && *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c - 'A' + 'a');
        h = (h ^ c) * 16777619u;
    }
    return h % (unsigned)mod;
}
tHashTable *stdHashtbl_New(int size)
{
    tHashTable *ht = (tHashTable *)test_alloc(sizeof(tHashTable));
    ht->numNodes = size > 0 ? size : 64;
    ht->aSymbols = (tHashLink *)test_alloc(sizeof(TestHashNode *) * (size_t)ht->numNodes);
    return ht;
}
void stdHashtbl_Free(tHashTable *ht)
{
    if (!ht)
        return;
    TestHashNode **buckets = (TestHashNode **)ht->aSymbols;
    for (int i = 0; i < ht->numNodes; i++) {
        TestHashNode *cur = buckets[i];
        while (cur) {
            TestHashNode *nxt = cur->next;
            test_free(cur);
            cur = nxt;
        }
    }
    test_free(buckets);
    test_free(ht);
}
void *stdHashtbl_Find(tHashTable *ht, const char *key)
{
    if (!ht || !key)
        return NULL;
    TestHashNode **buckets = (TestHashNode **)ht->aSymbols;
    for (TestHashNode *n = buckets[hash_ci(key, ht->numNodes)]; n; n = n->next) {
        if (strcasecmp(n->key, key) == 0)
            return n->val;
    }
    return NULL;
}
int stdHashtbl_Add(tHashTable *ht, const char *key, void *val)
{
    if (!ht || !key)
        return 0;
    if (stdHashtbl_Find(ht, key))
        return 0;
    TestHashNode **buckets = (TestHashNode **)ht->aSymbols;
    unsigned b = hash_ci(key, ht->numNodes);
    TestHashNode *n = (TestHashNode *)test_alloc(sizeof(TestHashNode));
    n->key = key; /* Borrowed directly from model->filename / sound->sound_fname! */
    n->val = val;
    n->next = buckets[b];
    buckets[b] = n;
    return 1;
}
int stdHashtbl_Remove(tHashTable *ht, const char *key)
{
    if (!ht || !key)
        return 0;
    TestHashNode **buckets = (TestHashNode **)ht->aSymbols;
    unsigned b = hash_ci(key, ht->numNodes);
    TestHashNode **link = &buckets[b];
    while (*link) {
        TestHashNode *n = *link;
        if (strcasecmp(n->key, key) == 0) {
            *link = n->next;
            test_free(n);
            return 1;
        }
        link = &n->next;
    }
    return 0;
}

/* In-memory file table for rdMaterial & sithSound tests */
typedef struct MemFile {
    const uint8_t *data;
    size_t len;
    size_t pos;
    int inUse;
} MemFile;

static MemFile g_memFiles[8];
static const uint8_t *g_virtualFileData = NULL;
static size_t g_virtualFileLen = 0;

static stdFile_t mem_fileOpen(const char *fpath, const char *mode)
{
    (void)mode;
    if (!g_virtualFileData || !fpath)
        return 0;
    if (strstr(fpath, "missing"))
        return 0;
    for (int i = 1; i < 8; i++) {
        if (!g_memFiles[i].inUse) {
            g_memFiles[i].data = g_virtualFileData;
            g_memFiles[i].len = g_virtualFileLen;
            g_memFiles[i].pos = 0;
            g_memFiles[i].inUse = 1;
            return (stdFile_t)i;
        }
    }
    return 0;
}
static size_t mem_fileRead(stdFile_t fd, void *out, size_t len)
{
    if (fd <= 0 || fd >= 8 || !g_memFiles[fd].inUse)
        return 0;
    MemFile *mf = &g_memFiles[fd];
    size_t avail = mf->len - mf->pos;
    size_t n = len < avail ? len : avail;
    if (n)
        memcpy(out, mf->data + mf->pos, n);
    mf->pos += n;
    return n;
}
static int mem_fileClose(stdFile_t fd)
{
    if (fd > 0 && fd < 8)
        g_memFiles[fd].inUse = 0;
    return 0;
}

static HostServices g_hs = {
    .errorPrint = stdPlatform_Printf,
    .fileOpen = mem_fileOpen,
    .fileClose = mem_fileClose,
    .fileRead = mem_fileRead,
};
static HostServices *pSithHS = &g_hs;
static HostServices *rdroid_g_pHS = &g_hs;

/* Engine globals referenced by extracted functions */
SithWorld *sithWorld_g_pCurrentWorld = NULL;
SithWorld *sithWorld_g_pStaticWorld = NULL;
SithWorld *sithWorld_g_pLastLoadedWorld = NULL;
int sithWorld_bInitted = 0;
int32_t Main_bMotsCompat = 0;
int Main_bHeadless = 1;
int sithNet_isMulti = 0;
int sithNet_isServer = 0;
int sithNet_serverNetId = 1;
int sithNet_tickrate = 50;
uint32_t sithNet_MultiModeFlags = 0;
int g_submodeFlags = 0;
int g_sithMode = 1;
int g_debugmodeFlags = 0;
int stdComm_WSRelay_bViewer = 0;
int stdComm_Imperial_bActive = 0;
int sithComm_version = 6;
int sithComm_msgInProgress = 0;
uint32_t sithTime_g_msecGameTime = 0;
flex32_t sithTime_g_secGameTime = 0.0f;
flex_t sithTime_g_frameTimeFlex = 0.0;
uint32_t sithTime_g_frameTime = 0;
flex_t sithTime_g_fps = 60.0;
flex_d_t sithTime_physicsRolloverFrames = 0.0;
flex_t stdControl_updateKHz = 0.0;
flex_t stdControl_updateHz = 0.0;
flex_t sithControl_turnSecs = 0.0;
static int jkPlayer_bUseOldPlayerPhysics = 0;
static int jkPlayer_bJankyPhysics = 0;
static uint32_t jkPlayer_currentTickIdx = 1;
static uint32_t jkPlayer_maxPlayers = 32;
static int playerThingIdx = 0;
static SithPlayer jkPlayer_playerInfos[32];
static SithThing *sithPlayer_g_pLocalPlayerThing = NULL;

/* COG globals & helpers */
static void *cogparser_nodes_alloc = NULL;
static sith_cog_parser_node *cogparser_topnode = NULL;
static int cogparser_num_nodes = 0;
static int cogparser_current_nodeidx = 0;
char *sithCogParse_lastParsedFile = "INVALID";

static int g_cogGrowCalls = 0;
#ifdef COG_DYNAMIC_STACKS
void sithCogExec_GrowStack(sithCog *pCog, uint32_t newSz)
{
    ++g_cogGrowCalls;
    pCog->stack = (SithCogSymbolValue *)test_realloc(pCog->stack, sizeof(SithCogSymbolValue) * newSz);
    pCog->stackSize = newSz;
}
#endif
int32_t sithCogExec_PopSymbol(sithCog *pCog, SithCogSymbolValue *out)
{
    if (pCog->stackPos < 1)
        return 0;
    *out = pCog->stack[--pCog->stackPos];
    return 1;
}
int32_t sithCogExec_FlexToInt(cog_flex_t v)
{
    return (int32_t)v;
}
int32_t sithCogExec_PopVector(sithCog *pCog, rdVector3 *out)
{
    SithCogSymbolValue sym;
    if (!sithCogExec_PopSymbol(pCog, &sym)) {
        out->x = 0.0f;
        out->y = 0.0f;
        out->z = 0.0f;
        return 0;
    }
    out->x = sym.dataAsFloat[0];
    out->y = sym.dataAsFloat[1];
    out->z = sym.dataAsFloat[2];
    return 1;
}
void sithCogExec_PushStack(sithCog *pCog, SithCogSymbolValue *pValue);
void sithCogExec_PushVector(sithCog *pCog, const rdVector3 *v)
{
    SithCogSymbolValue sym;
    memset(&sym, 0, sizeof(sym));
    sym.type = SITHCOG_VALUE_VECTOR;
    sym.dataAsFloat[0] = v->x;
    sym.dataAsFloat[1] = v->y;
    sym.dataAsFloat[2] = v->z;
    sithCogExec_PushStack(pCog, &sym);
}

/* rdMaterial VBuffer stubs */
tVBuffer *stdDisplay_VBufferNew(tRasterInfo *fmt, int create_ddraw, int gpu_mem, void *pal)
{
    (void)create_ddraw;
    (void)gpu_mem;
    (void)pal;
    tVBuffer *vb = (tVBuffer *)test_alloc(sizeof(tVBuffer));
    vb->format = *fmt;
    uint32_t bppBytes = fmt->format.bpp / 8;
    if (!bppBytes)
        bppBytes = 1;
    uint32_t rawRow = (uint32_t)fmt->width * bppBytes;
    vb->format.rowSize = (rawRow + 3u) & ~3u;
    vb->format.size = vb->format.rowSize * (uint32_t)fmt->height;
    vb->surface_lock_alloc = (char *)test_alloc(vb->format.size ? vb->format.size : 4);
    return vb;
}
int stdDisplay_VBufferSetColorKey(tVBuffer *vb, int key)
{
    if (vb)
        vb->transparent_color = key;
    return 1;
}
int stdDisplay_VBufferLock(tVBuffer *vb)
{
    return vb != NULL;
}
void stdDisplay_VBufferUnlock(tVBuffer *vb)
{
    (void)vb;
}
void stdDisplay_VBufferFree(tVBuffer *vb)
{
    if (!vb)
        return;
    test_free(vb->surface_lock_alloc);
    test_free(vb);
}
void jkgm_populate_shortcuts(tVBuffer *vb, rdDDrawSurface *tex, rdMaterial *mat, int alpha, int mip, int cel)
{
    (void)vb;
    (void)tex;
    (void)mat;
    (void)alpha;
    (void)mip;
    (void)cel;
}

/* sithModel & sithSound stubs */
int rdModel3_bSkipMaterials = 0;
static int g_failModelLoad = 0;
int jkRes_IsPackOutranked(const char *p)
{
    (void)p;
    return 0;
}
void jkRes_SetPackFilter(int mode, const char *p)
{
    (void)mode;
    (void)p;
}
int rdModel3_FitSkeleton(rdModel3 *a, const rdModel3 *b)
{
    (void)a;
    (void)b;
    return 1;
}
int rdModel3_LoadEntry(char *fpath, rdModel3 *model)
{
    if (g_failModelLoad)
        return 0;
    const char *base = stdFileFromPath(fpath);
    stdString_SafeStrCopy(model->filename, base, sizeof(model->filename));
    model->numHNodes = 1;
    model->aHierarchyNodes = (rdHierarchyNode *)test_alloc(sizeof(rdHierarchyNode));
    return 1;
}
void rdModel3_FreeEntryGeometryOnly(rdModel3 *model)
{
    if (model && model->aHierarchyNodes) {
        test_free(model->aHierarchyNodes);
        model->aHierarchyNodes = NULL;
    }
}
// sithModel_Load preloads a model's materials (PR #160); nothing to load here.
void rdModel3_PreloadMaterials(rdModel3 *model)
{
    (void)model;
}
void sithWorld_UpdateLoadProgress(flex_t p)
{
    (void)p;
}
StdConffileEntry stdConffile_g_entry;
int stdConffile_linenum = 1;
__attribute__((noinline)) int stdConffile_ReadArgs(void)
{
    return 0;
}

static tHashTable *sithSound_hashtable = NULL;
static int sithSound_bInit = 0;
static uint32_t sithSound_curDataLoaded = 0;
static uint32_t sithSound_maxDataLoaded = 0x4000000;
static stdFile_t sithSound_FindInSearchPaths(const char *fname, char *outPath, int outSz)
{
    stdString_snprintf(outPath, outSz, "sound\\%s", fname);
    return pSithHS->fileOpen(outPath, "rb");
}
uint32_t stdSound_ParseWav(stdFile_t fd, uint32_t *rate, int32_t *bits, int32_t *stereo, int32_t *seekOff)
{
    (void)fd;
    *rate = 22050;
    *bits = 16;
    *stereo = 0;
    *seekOff = 44;
    return 4410;
}
int sithSound_LoadFileData(sithSound *s)
{
    s->isLoaded |= 1;
    return 1;
}
int sithSound_UnloadData(sithSound *s)
{
    s->isLoaded &= ~1u;
    return 1;
}
stdSound_buffer_t *sithSound_LoadData(sithSound *s)
{
    (void)s;
    return NULL;
}
void sithWorld_FreeEntry(SithWorld *w)
{
    if (!w)
        return;
    if (w->aModels)
        sithModel_FreeWorldModels(w);
    if (w->sounds)
        sithSound_FreeWorldSounds(w);
    test_free(w);
}

/* Inventory, DSS, and sithComm stubs */
SithControlBinding sithInventory_powerKeybinds[SITHINVENTORY_NUM_POWERKEYBINDS];
SithInventoryType sithInventory_g_aTypes[SITHBIN_NUMBINS];
int sithInventory_g_bSendDeactivateMessage = 0;
int sithInventory_bUnkPower = 0;
int sithInventory_008d60f8 = 0;
int sithInventory_008d60fc = 0;
int sithInventory_8339EC = 0;
int sithInventory_8339F4 = 0;
int sithInventory_bRendIsHidden = 0;
int sithInventory_bRendIsHidden2 = 0;
int sithInventory_8339F0 = 0;

static int g_polledControlFuncs[128];
static int g_maxPolledActivateFunc = -1;
__attribute__((noinline)) void sithControl_RegisterKeyFunction(int funcIdx)
{
    if (funcIdx >= 0 && funcIdx < 128)
        g_polledControlFuncs[funcIdx] = 1;
}
int sithControl_GetKey(int funcIdx, int *outRead)
{
    if (outRead)
        *outRead = 0;
    if (funcIdx >= 0 && funcIdx < 128)
        g_polledControlFuncs[funcIdx]++;
    if (funcIdx >= INPUT_FUNC_ACTIVATE0 && funcIdx > g_maxPolledActivateFunc &&
        funcIdx <= INPUT_FUNC_USELASTSELECTED) {
        g_maxPolledActivateFunc = funcIdx;
    }
    return 0;
}
int sithControl_GetLastSelected(void)
{
    return 0;
}
void sithControl_SetLastSelected(int v)
{
    (void)v;
}
int sithDuelCombat_AllowsBin(const SithThing *p, int bin)
{
    (void)p;
    (void)bin;
    return 1;
}
int sithDuelCombat_Phase(const SithThing *p)
{
    (void)p;
    return 0;
}
int sithThing_MotsTick(int a, int b, flex_t c)
{
    (void)a;
    (void)b;
    (void)c;
    return 1;
}
flex_t sithInventory_ChangeInventory(SithThing *p, int bin, flex_t amt)
{
    if (p && p->actorParams.pPlayer && bin >= 0 && bin < SITHBIN_NUMBINS)
        p->actorParams.pPlayer->aItems[bin].amount += amt;
    return amt;
}
int sithInventory_IsInventoryAvailable(SithThing *p, int bin)
{
    (void)p;
    (void)bin;
    return 1;
}
void sithInventory_SelectPower(SithThing *p, int bin)
{
    if (p && p->actorParams.pPlayer)
        p->actorParams.pPlayer->curPower = bin;
}
void sithInventory_SelectItem(SithThing *p, int bin)
{
    if (p && p->actorParams.pPlayer)
        p->actorParams.pPlayer->curItemID = bin;
}
int sithInventory_SelectWeaponFollowing(int w)
{
    return w;
}
int sithInventory_FindNextTypeID(SithThing *p, int cur, int flag)
{
    (void)p;
    (void)flag;
    return cur;
}
int sithInventory_FindPrevTypeID(SithThing *p, int cur, int flag)
{
    (void)p;
    (void)flag;
    return cur;
}
flex_t sithCog_SendMessage(sithCog *c, int m, int st, int si, int sot, int soi, int p)
{
    (void)c;
    (void)m;
    (void)st;
    (void)si;
    (void)sot;
    (void)soi;
    (void)p;
    return 0.0;
}
void sithCog_ThingSendMessage(SithThing *a, SithThing *b, int msg)
{
    (void)a;
    (void)b;
    (void)msg;
}

static SithMessage sithComm_netMsgTmp;
static SithMessage sithComm_MsgTmpBuf2;
static SithMessage g_lastSentPacket;
static int g_sentPacketCount = 0;
static sithCogMsg_Pair sithComm_aMsgPairs[128];
static uint32_t sithComm_dword_847E84 = 0;
static cogMsg_Handler sithMessage_aTypeFuncs[SITH_NUM_DSS_HANDLERS];
static cogMsg_Handler g_handlerTableAfterCanary = (cogMsg_Handler)(uintptr_t)0xDEADBEEFul;
static int sithMessage_g_inputstream = 1;
static int sithMessage_bStopProcessMessages = 0;

static int g_recvQueueCount = 0;
static SithMessage g_recvQueue[4];
int stdComm_Recv(SithMessage *out)
{
    if (g_recvQueueCount <= 0)
        return 0;
    *out = g_recvQueue[0];
    for (int i = 1; i < g_recvQueueCount; i++)
        g_recvQueue[i - 1] = g_recvQueue[i];
    --g_recvQueueCount;
    return 1;
}
int stdComm_SendToPlayer(SithMessage *m, int to)
{
    (void)to;
    g_lastSentPacket = *m;
    ++g_sentPacketCount;
    return 1;
}
int sithComm_SendMsgToPlayer(SithMessage *m, int to, int stream, int flags)
{
    (void)to;
    (void)stream;
    (void)flags;
    g_lastSentPacket = *m;
    ++g_sentPacketCount;
    return 1;
}
void sithComm_SyncWithPlayers(void) {}
uint32_t sithPlayer_GetPlayerNum(int netId)
{
    for (uint32_t i = 0; i < jkPlayer_maxPlayers; i++) {
        if ((jkPlayer_playerInfos[i].flags & 1) && (int)jkPlayer_playerInfos[i].playerNetId == netId)
            return i;
    }
    return (uint32_t)-1;
}
void sithMulti_QuitPlayer(int id)
{
    (void)id;
}
int stdComm_WSRelay_HoldForTimeline(SithMessage *m)
{
    (void)m;
    return 0;
}
void sithDuel_Process(SithMessage *m)
{
    (void)m;
}
void stdComm_WSRelay_ProcessHits(SithMessage *m)
{
    (void)m;
}
void stdComm_WSRelay_ProcessPov(SithMessage *m)
{
    (void)m;
}

/* DSSThing & jkDSS world/thing helpers */
static SithSector g_testSector = {.id = 3};
static SithThing *g_guidLookupThingA = NULL;
static SithThing *g_guidLookupThingB = NULL;
static int g_itemTakenCount = 0;
static int g_syncScoresCount = 0;

SithThing *sithThing_GetGuidThing(int guid)
{
    if (g_guidLookupThingA && g_guidLookupThingA->guid == guid)
        return g_guidLookupThingA;
    if (g_guidLookupThingB && g_guidLookupThingB->guid == guid)
        return g_guidLookupThingB;
    return NULL;
}
SithSector *sithSector_GetPtrFromIdx(int idx)
{
    return idx == g_testSector.id ? &g_testSector : NULL;
}
void sithThing_SetSector(SithThing *t, SithSector *s, int f)
{
    (void)f;
    t->sector = s;
}
void sithInterp_Snap(SithThing *t)
{
    (void)t;
}
void sithPuppet_ResetTrack(SithThing *t)
{
    (void)t;
}
void sithPlayer_debug_loadauto(SithThing *t)
{
    (void)t;
}
void sithPuppet_SetArmedMode(SithThing *t, int m)
{
    (void)t;
    (void)m;
}
void sithPuppet_SetMoveMode(SithThing *t, int m)
{
    (void)t;
    (void)m;
}
int sithThing_ValidateThingPointer(SithThing *t)
{
    return t != NULL;
}
void sithThing_RemoveThing(SithThing *t)
{
    if (t)
        t->type = SITH_THING_FREE;
}
int sithThing_Reset(SithThing *t)
{
    int savedIdx = t->idx;
    memset(t, 0, sizeof(*t));
    t->idx = savedIdx;
    return 1;
}
SithThing *sithThing_SetThingBasedOn(SithThing *dst, SithThing *tpl)
{
    int savedIdx = dst->idx;
    *dst = *tpl;
    dst->idx = savedIdx;
    dst->pTemplate = tpl;
    return dst;
}
sithCog *sithCog_GetCogByIndex(int idx)
{
    (void)idx;
    return NULL;
}
int sithThing_SetThingModel(SithThing *t, rdModel3 *m)
{
    t->renderData.model3 = m;
    return 1;
}
MATH_FUNC void sithThing_Initialize(SithThing *t)
{
    (void)t;
}
void sithItem_SetItemTaken(SithThing *item, SithThing *actor, int mp)
{
    (void)item;
    (void)actor;
    (void)mp;
    ++g_itemTakenCount;
}
void jkDSS_SendSetSaberInfoMots(SithThing *t, int p)
{
    (void)t;
    (void)p;
}
void jkDSS_SendSetSaberInfo(SithThing *t)
{
    (void)t;
}
void sithMulti_SyncScores(void)
{
    ++g_syncScoresCount;
}

/* SoundMixer, Stepped Update, Physics, rdLight, rdPrimit3 stubs */
static int sithSoundMixer_bOpened = 1;
static int jkGuiSound_numChannels = 32;
static int jkGuiSound_b3DSound = 0;
static uint32_t sithSoundMixer_activeChannels = 0;
static uint32_t sithSoundMixer_dword_836C04 = 0;
static sithPlayingSound sithSoundMixer_aPlayingSounds[SITH_MIXER_NUMPLAYINGSOUNDS];
static SithThing *sithSoundMixer_pFocusedThing = NULL;
static SithCamera g_testCamera;
static SithCamera *sithCamera_g_pCurCamera = &g_testCamera;
static sithPlayingSound g_playingSlot;

#define stdMath_Clamp(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#undef rdVector_Zero3
#undef rdVector_Copy3
#define rdVector_Zero3(v) (*(v) = (rdVector3){0, 0, 0})
#define rdVector_Copy3(d, s) (*(d) = *(s))

MATH_FUNC rdVector3 *rdVector_Sub3(rdVector3 *out, const rdVector3 *a, const rdVector3 *b)
{
    out->x = a->x - b->x;
    out->y = a->y - b->y;
    out->z = a->z - b->z;
    return out;
}
MATH_FUNC flex_t rdVector_Len3(const rdVector3 *v)
{
    return sqrtf(v->x * v->x + v->y * v->y + v->z * v->z);
}
MATH_FUNC flex_t rdVector_Normalize3Acc(rdVector3 *v)
{
    flex_t l = rdVector_Len3(v);
    if (l > 0.0f) {
        v->x /= l;
        v->y /= l;
        v->z /= l;
    }
    return l;
}
MATH_FUNC flex_t rdVector_Normalize3QuickAcc(rdVector3 *v)
{
    return rdVector_Normalize3Acc(v);
}
MATH_FUNC flex_t rdVector_Dot3(const rdVector3 *a, const rdVector3 *b)
{
    return a->x * b->x + a->y * b->y + a->z * b->z;
}

void sithAIAwareness_CreateTransmittingEvent(SithSector *s, rdVector3 *p, int a, flex_t r, SithThing *t)
{
    (void)s;
    (void)p;
    (void)a;
    (void)r;
    (void)t;
}
sithPlayingSound *sithSoundMixer_PlayingSoundFromSound(sithSound *snd, int flags)
{
    memset(&g_playingSlot, 0, sizeof(g_playingSlot));
    g_playingSlot.sound = snd;
    g_playingSlot.flags = flags;
    return &g_playingSlot;
}
void stdSound_BufferSetVolume(stdSound_buffer_t *b, flex_t v)
{
    (void)b;
    (void)v;
}
void *stdSound_BufferQueryInterface(stdSound_buffer_t *b)
{
    (void)b;
    return NULL;
}
void stdSound_3DSetMode(void *o, int m)
{
    (void)o;
    (void)m;
}
void sithSoundMixer_PlayingSoundReset(sithPlayingSound *s)
{
    (void)s;
}
void sithSoundMixer_StopSound(sithPlayingSound *s)
{
    (void)s;
}
void stdSound_CommitDeferredSettings(void) {}
void stdSound_BufferPlay(stdSound_buffer_t *b, int loop)
{
    (void)b;
    (void)loop;
}

/* Stepped frame instrumentation */
typedef struct StepClockSample {
    uint32_t msec;
    flex32_t sec;
} StepClockSample;

static StepClockSample g_controlClockSample;
static StepClockSample g_stepClockSamples[16];
static int g_stepCountObserved = 0;
static flex_d_t g_stepMsRollover = 0.0;

uint32_t sithTime_StepMs(flex_d_t stepSecs)
{
    flex_d_t total = stepSecs * 1000.0 + g_stepMsRollover;
    uint32_t ms = (uint32_t)floor(total + 0.5);
    g_stepMsRollover = total - (flex_d_t)ms;
    return ms;
}
void sithControl_ReadControls(void) {}
void sithControl_Update(flex_t dtFlex, int dtMs)
{
    (void)dtFlex;
    (void)dtMs;
    g_controlClockSample.msec = sithTime_g_msecGameTime;
    g_controlClockSample.sec = sithTime_g_secGameTime;
}
void sithControl_FinishRead(void) {}
void stdComm_WSRelay_MotionFrame(int n)
{
    (void)n;
}
void stdComm_WSRelay_MotionStep(void) {}
void sithInterp_CapturePrev(void) {}
void sithInterp_CaptureCur(void) {}
void sithInterp_FrameStepped(flex_d_t a, flex_d_t b)
{
    (void)a;
    (void)b;
}
void sithSoundMixer_Update(flex_t dt)
{
    (void)dt;
}
void sithEvent_Process(void)
{
    if (g_stepCountObserved < 16) {
        g_stepClockSamples[g_stepCountObserved].msec = sithTime_g_msecGameTime;
        g_stepClockSamples[g_stepCountObserved].sec = sithTime_g_secGameTime;
    }
    ++g_stepCountObserved;
}
void sithAI_Process(void) {}
void sithSurface_Tick(flex_t dt)
{
    (void)dt;
}
MATH_FUNC void sithThing_Update(flex_t dtFlex, int dtMs)
{
    (void)dtFlex;
    (void)dtMs;
}
void sithCog_ProcessCogs(void)
{
    CHECK(fabsf(sithTime_g_secGameTime - (flex32_t)sithTime_g_msecGameTime * 0.001f) < 1e-6f);
}

/* Physics instrumentation */
static flex_t g_airScaledAccelX[8];
static int g_airStepCalls = 0;
static flex_t g_waterScaledAccelX[8];
static int g_waterStepCalls = 0;

void sithPhysics_UpdateAttachedThingPhysics(SithThing *t, flex_t dt)
{
    (void)t;
    (void)dt;
}
void sithPhysics_UpdateUnderwaterThingPhysics(SithThing *t, flex_t dt)
{
    (void)dt;
    t->physicsParams.acceleration.x *= 0.6f;
    if (g_waterStepCalls < 8)
        g_waterScaledAccelX[g_waterStepCalls] = t->physicsParams.acceleration.x;
    ++g_waterStepCalls;
}
void sithPhysics_UpdateThingPhysics(SithThing *t, flex_t dt)
{
    (void)dt;
    t->physicsParams.acceleration.x *= 0.3f;
    if (g_airStepCalls < 8)
        g_airScaledAccelX[g_airStepCalls] = t->physicsParams.acceleration.x;
    ++g_airStepCalls;
}
void sithPhysics_UpdatePlayerPhysics(SithThing *t, flex_t dt)
{
    (void)t;
    (void)dt;
}

unsigned int rdClip_Face3GSRGB(rdClipFrustum *f, rdVector3 *v, flex_t *r, flex_t *g, flex_t *b, int n)
{
    (void)f;
    (void)v;
    (void)r;
    (void)g;
    (void)b;
    return (unsigned int)n;
}

/* Include extracted production engine code */
#include "world_caches.inc"
#include "cog.inc"
#include "rdmodel3_face.inc"
#include "rdmaterial.inc"
#include "gameplay_dss.inc"
#include "engine_misc.inc"

/* --------------------------------------------------------------------------
 * Individual regression tests
 * -------------------------------------------------------------------------- */

static void test_cog_stack_and_parser_and_vectorcross(void)
{
    /* [COG-1] Full stack relocation preserves all SITHCOGVM_MAX_STACKSIZE - 1 symbols */
    sithCog cog;
    memset(&cog, 0, sizeof(cog));
#ifdef COG_DYNAMIC_STACKS
    uint32_t cap = SITHCOGVM_MAX_STACKSIZE + 16;
    cog.stack = (SithCogSymbolValue *)test_alloc(sizeof(SithCogSymbolValue) * cap);
    cog.stackSize = cap;
#endif
    for (uint32_t i = 0; i < SITHCOGVM_MAX_STACKSIZE; i++) {
        SithCogSymbolValue v;
        memset(&v, 0, sizeof(v));
        v.type = SITHCOG_VALUE_INT;
        v.data[0] = (int32_t)(1000 + i);
        sithCogExec_PushStack(&cog, &v);
    }
    CHECK(cog.stackPos == SITHCOGVM_MAX_STACKSIZE);

    SithCogSymbolValue extra;
    memset(&extra, 0, sizeof(extra));
    extra.type = SITHCOG_VALUE_INT;
    extra.data[0] = 99999;
    sithCogExec_PushStack(&cog, &extra);

    CHECK(cog.stackPos == SITHCOGVM_MAX_STACKSIZE);
    for (uint32_t i = 0; i < SITHCOGVM_MAX_STACKSIZE - 1; i++) {
        CHECK(cog.stack[i].type == SITHCOG_VALUE_INT);
        CHECK(cog.stack[i].data[0] == (int32_t)(1001 + i));
    }
    CHECK(cog.stack[SITHCOGVM_MAX_STACKSIZE - 1].data[0] == 99999);

    /* [COG-2] VectorCross(a, b): COG pushes left-to-right (a then b), pops b first then a */
    cog.stackPos = 0;
    rdVector3 vecA = {1.0f, 0.0f, 0.0f};
    rdVector3 vecB = {0.0f, 1.0f, 0.0f};
    sithCogExec_PushVector(&cog, &vecA);
    sithCogExec_PushVector(&cog, &vecB);
    sithCogFunction_VectorCross(&cog);
    rdVector3 crossOut = {0};
    CHECK(sithCogExec_PopVector(&cog, &crossOut) == 1);
    CHECK(fabsf(crossOut.x - 0.0f) < 1e-6f);
    CHECK(fabsf(crossOut.y - 0.0f) < 1e-6f);
    CHECK(fabsf(crossOut.z - 1.0f) < 1e-6f);

    rdVector3 v1 = {2.0f, -3.0f, 4.0f};
    rdVector3 v2 = {-1.0f, 5.0f, 2.0f};
    sithCogExec_PushVector(&cog, &v1);
    sithCogExec_PushVector(&cog, &v2);
    sithCogFunction_VectorCross(&cog);
    CHECK(sithCogExec_PopVector(&cog, &crossOut) == 1);
    CHECK(fabsf(crossOut.x - (-26.0f)) < 1e-5f);
    CHECK(fabsf(crossOut.y - (-8.0f)) < 1e-5f);
    CHECK(fabsf(crossOut.z - 7.0f) < 1e-5f);

#ifdef COG_DYNAMIC_STACKS
    test_free(cog.stack);
#endif

    /* [COG-3] sithCogParse_FreeParseTree resets freed arena and topnode pointers */
    cogparser_nodes_alloc = test_alloc(64);
    sith_cog_parser_node dummyTop;
    cogparser_topnode = &dummyTop;
    cogparser_num_nodes = 128;
    cogparser_current_nodeidx = 37;
    sithCogParse_FreeParseTree();
    CHECK(cogparser_nodes_alloc == NULL);
    CHECK(cogparser_topnode == NULL);
    CHECK(cogparser_num_nodes == 0);
    CHECK(cogparser_current_nodeidx == 0);
}

static void test_rdmodel3_material_bounds(void)
{
    /* [RES-1] Signed material index -1 stays untextured NULL; == sizeMaterials clamps to last */
    rdMaterial mats[3];
    memset(mats, 0, sizeof(mats));
    rdMaterial *ptrs[3] = {&mats[0], &mats[1], &mats[2]};
    rdModel3 model;
    memset(&model, 0, sizeof(model));
    model.sizeMaterials = 3;
    model.aMaterials = ptrs;

    rdFace face;
    memset(&face, 0, sizeof(face));
    extracted_rdModel3_AssignFaceMaterial(&model, &face, 0, "-1");
    CHECK(face.material == NULL);

    extracted_rdModel3_AssignFaceMaterial(&model, &face, 1, "3");
    CHECK(face.material == &mats[2]);

    extracted_rdModel3_AssignFaceMaterial(&model, &face, 2, "99");
    CHECK(face.material == &mats[2]);

    extracted_rdModel3_AssignFaceMaterial(&model, &face, 3, "-7");
    CHECK(face.material == &mats[0]);

    extracted_rdModel3_AssignFaceMaterial(&model, &face, 4, "1");
    CHECK(face.material == &mats[1]);

    model.sizeMaterials = 0;
    model.aMaterials = NULL;
    extracted_rdModel3_AssignFaceMaterial(&model, &face, 5, "0");
    CHECK(face.material == NULL);
}

typedef struct ByteBuf {
    uint8_t *buf;
    size_t len;
    size_t cap;
} ByteBuf;

static void bb_append(ByteBuf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        b->cap = (b->len + n) * 2 + 256;
        b->buf = (uint8_t *)realloc(b->buf, b->cap);
    }
    memcpy(b->buf + b->len, src, n);
    b->len += n;
}

static void cleanup_material(rdMaterial *mat, uint32_t allocTextures)
{
    for (uint32_t i = 0; i < RDMATERIAL_MAX_TEXINFOS; i++) {
        if (mat->texinfos[i])
            test_free(mat->texinfos[i]);
    }
    if (mat->textures) {
        for (uint32_t t = 0; t < allocTextures; t++) {
            for (uint32_t m = 0; m < 4; m++) {
                if (mat->textures[t].texture_struct[m])
                    stdDisplay_VBufferFree(mat->textures[t].texture_struct[m]);
            }
        }
        test_free(mat->textures);
    }
    if (mat->palette_alloc)
        test_free(mat->palette_alloc);
}

static void test_rdmaterial_mip_chains_and_truncated_eof(void)
{
    /* [RES-2] 1. Paletted 8-bit 2-cel MAT with 5 mipmaps (16,8,4,2,1 -> >4 slots) + palette */
    {
        ByteBuf bb = {0};
        rdMaterialHeader mh;
        memset(&mh, 0, sizeof(mh));
        memcpy(mh.magic, "MAT ", 4);
        mh.revision = '2';
        mh.type = 1;
        mh.num_texinfo = 2;
        mh.num_textures = 2;
        mh.texFormat.is16bit = 0;
        mh.texFormat.bpp = 8;
        bb_append(&bb, &mh, sizeof(mh));

        for (int c = 0; c < 2; c++) {
            rdTexinfoHeader th = {0};
            th.texture_type = 8;
            rdTexinfoExtHeader ext = {0};
            ext.unk_0c = c;
            bb_append(&bb, &th, sizeof(th));
            bb_append(&bb, &ext, sizeof(ext));
        }

        for (int c = 0; c < 2; c++) {
            rdTextureHeader txh = {0};
            txh.width = 16;
            txh.height = 16;
            txh.num_mipmaps = 5;
            bb_append(&bb, &txh, sizeof(txh));
            uint32_t w = 16, h = 16;
            for (int m = 0; m < 5; m++) {
                size_t sz = (size_t)w * h;
                uint8_t *px = (uint8_t *)malloc(sz);
                memset(px, (uint8_t)(0x10 * (c + 1) + m), sz);
                bb_append(&bb, px, sz);
                free(px);
                w >>= 1;
                h >>= 1;
            }
        }

        uint8_t pal[0x300];
        for (size_t i = 0; i < sizeof(pal); i++)
            pal[i] = (uint8_t)((i * 7 + 3) & 0xFF);
        bb_append(&bb, pal, sizeof(pal));

        g_virtualFileData = bb.buf;
        g_virtualFileLen = bb.len;

        rdMaterial mat;
        memset(&mat, 0, sizeof(mat));
        CHECK(rdMaterial_LoadEntry_Common("mat\\surplus.mat", &mat, 1, 1, 1) == 1);
        CHECK(mat.num_textures == 2);
        CHECK(mat.textures[0].num_mipmaps == 4);
        CHECK(mat.textures[1].num_mipmaps == 4);
        CHECK(*(uint8_t *)mat.textures[1].texture_struct[0]->surface_lock_alloc == 0x20);
        CHECK(mat.palette_alloc != NULL);
        CHECK(memcmp(mat.palette_alloc, pal, sizeof(pal)) == 0);
        cleanup_material(&mat, 2);
        free(bb.buf);
    }

    /* [RES-2] 2. Rectangular 8x2 16-bit 2-cel MAT with 4 mipmaps (8x2, 4x1, 2x1, 1x1) */
    {
        ByteBuf bb = {0};
        rdMaterialHeader mh;
        memset(&mh, 0, sizeof(mh));
        memcpy(mh.magic, "MAT ", 4);
        mh.revision = '2';
        mh.type = 2;
        mh.num_texinfo = 2;
        mh.num_textures = 2;
        mh.texFormat.is16bit = 1;
        mh.texFormat.bpp = 16;
        bb_append(&bb, &mh, sizeof(mh));

        for (int c = 0; c < 2; c++) {
            rdTexinfoHeader th = {0};
            th.texture_type = 8;
            rdTexinfoExtHeader ext = {0};
            ext.unk_0c = c;
            bb_append(&bb, &th, sizeof(th));
            bb_append(&bb, &ext, sizeof(ext));
        }

        for (int c = 0; c < 2; c++) {
            rdTextureHeader txh = {0};
            txh.width = 8;
            txh.height = 2;
            txh.num_mipmaps = 4;
            bb_append(&bb, &txh, sizeof(txh));
            const size_t mipPixels[4] = {16, 4, 2, 1};
            for (int m = 0; m < 4; m++) {
                uint16_t px[16];
                for (size_t k = 0; k < mipPixels[m]; k++)
                    px[k] = (uint16_t)(0x1100 * (c + 1) + m);
                bb_append(&bb, px, mipPixels[m] * sizeof(uint16_t));
            }
        }

        g_virtualFileData = bb.buf;
        g_virtualFileLen = bb.len;

        rdMaterial mat;
        memset(&mat, 0, sizeof(mat));
        CHECK(rdMaterial_LoadEntry_Common("mat\\rect_tail.mat", &mat, 1, 1, 1) == 1);
        CHECK(mat.num_textures == 2);
        CHECK(mat.textures[0].num_mipmaps == 2);
        CHECK(mat.textures[1].num_mipmaps == 2);
        CHECK(*(uint16_t *)mat.textures[1].texture_struct[0]->surface_lock_alloc == 0x2200);
        cleanup_material(&mat, 2);

        /* [RES-2] 3. Truncated-EOF in mip tail after residentMips > 0 loaded (PR #104 composition) */
        g_virtualFileLen = sizeof(rdMaterialHeader) +
                           2 * (sizeof(rdTexinfoHeader) + sizeof(rdTexinfoExtHeader)) +
                           sizeof(rdTextureHeader) + (16 + 4) * sizeof(uint16_t) + 2;
        memset(&mat, 0, sizeof(mat));
        CHECK(rdMaterial_LoadEntry_Common("mat\\trunc_tail.mat", &mat, 1, 1, 1) == 1);
        CHECK(mat.num_textures == 1);
        CHECK(mat.textures[0].num_mipmaps == 2);
        CHECK(mat.texinfos[0]->texture_ptr == &mat.textures[0]);
        CHECK(mat.texinfos[1]->texture_ptr == &mat.textures[0]);
        cleanup_material(&mat, 2);

        free(bb.buf);
    }
    g_virtualFileData = NULL;
    g_virtualFileLen = 0;
}

static void test_world_model_and_sound_overflow_pages(void)
{
    /* [RES-3] Non-moving sithModelPage overflow growth & Cog PopModel3 */
    CHECK(sithModel_Startup() == 1);

    SithWorld *staticW = (SithWorld *)test_alloc(sizeof(SithWorld));
    staticW->level_type_maybe = 1;
    CHECK(sithModel_AllocWorldModels(staticW, 1) == 1);
    sithWorld_g_pStaticWorld = staticW;
    sithWorld_g_pLastLoadedWorld = staticW;
    rdModel3 *st0 = sithModel_Load("stat0.3do", 1);
    rdModel3 *st1 = sithModel_Load("stat1.3do", 1);
    CHECK(st0 != NULL && st1 != NULL);
    CHECK(st0->id == 0x8000);
    CHECK(st1->id == 0x8001);

    SithWorld *curW = (SithWorld *)test_alloc(sizeof(SithWorld));
    CHECK(sithModel_AllocWorldModels(curW, 2) == 1);
    sithWorld_g_pCurrentWorld = curW;
    sithWorld_g_pLastLoadedWorld = curW;

    rdModel3 *loaded[40];
    for (int i = 0; i < 40; i++) {
        char name[32];
        snprintf(name, sizeof(name), "skin_%02d.3do", i);
        loaded[i] = sithModel_Load(name, 1);
        CHECK(loaded[i] != NULL);
        CHECK(loaded[i]->id == i);
    }
    CHECK(loaded[0] == &curW->aModels[0]);
    CHECK(loaded[1] == &curW->aModels[1]);
    for (int i = 0; i < 40; i++)
        CHECK(sithModel_GetModelByIndex(i) == loaded[i]);
    CHECK(sithModel_GetModelByIndex(0x8001) == st1);
    CHECK(sithModel_GetModelByIndex(-1) == NULL);

    sithCog cog;
    memset(&cog, 0, sizeof(cog));
#ifdef COG_DYNAMIC_STACKS
    cog.stack = (SithCogSymbolValue *)test_alloc(sizeof(SithCogSymbolValue) * 8);
    cog.stackSize = 8;
#endif
    SithCogSymbolValue sym = {.type = SITHCOG_VALUE_INT, .data = {35}};
    sithCogExec_PushStack(&cog, &sym);
    CHECK(sithCogExec_PopModel3(&cog) == loaded[35]);
    sym.data[0] = 0x8001;
    sithCogExec_PushStack(&cog, &sym);
    CHECK(sithCogExec_PopModel3(&cog) == st1);

    /* [RES-4] Non-moving sithSoundPage overflow growth & Cog PopSound */
    uint8_t dummyWav[64] = {0};
    g_virtualFileData = dummyWav;
    g_virtualFileLen = sizeof(dummyWav);
    sithSound_hashtable = stdHashtbl_New(256);
    sithSound_bInit = 1;
    Main_bMotsCompat = 1;

    CHECK(sithSound_New(curW, 2) == 1);
    sithSound *sndPtrs[270];
    for (int i = 0; i < 270; i++) {
        char sname[32];
        snprintf(sname, sizeof(sname), "s_%03d.wav", i);
        sndPtrs[i] = sithSound_Load(sname, 0);
        CHECK(sndPtrs[i] != NULL);
        CHECK(sndPtrs[i]->id == i);
    }
    CHECK(sndPtrs[0] == &curW->sounds[0]);
    for (int i = 0; i < 270; i++)
        CHECK(sithSound_GetFromIdx(i) == sndPtrs[i]);
    sym.data[0] = 265;
    sithCogExec_PushStack(&cog, &sym);
    CHECK(sithCogExec_PopSound(&cog) == sndPtrs[265]);

#ifdef COG_DYNAMIC_STACKS
    test_free(cog.stack);
#endif
    sithWorld_Shutdown();
    CHECK(sithWorld_g_pCurrentWorld == NULL);
    CHECK(sithWorld_g_pStaticWorld == NULL);
    stdHashtbl_Free(sithSound_hashtable);
    sithSound_hashtable = NULL;
    sithSound_bInit = 0;
    sithModel_Shutdown();
    Main_bMotsCompat = 0;
    g_virtualFileData = NULL;
    g_virtualFileLen = 0;
}

static void test_inventory_backpack_team_and_dss(void)
{
    /* [GAME-1] sithInventory_KeybindInit & 32-hotkey loop bound (never polls 74 = USELASTSELECTED) */
    memset(sithInventory_g_aTypes, 0, sizeof(sithInventory_g_aTypes));
    for (int i = 0; i < 33; i++) {
        sithInventory_powerKeybinds[i].enabled = 1;
        sithInventory_powerKeybinds[i].binding = 99;
        sithInventory_powerKeybinds[i].idk = 1;
    }
    for (int i = 0; i < 32; i++)
        sithInventory_g_aTypes[i].flags = 0x100 | SITHINVENTORY_TYPE_REGISTERED;

    memset(g_polledControlFuncs, 0, sizeof(g_polledControlFuncs));
    CHECK(sithInventory_KeybindInit() == 32);
    CHECK(sithInventory_powerKeybinds[32].enabled == 0);
    CHECK(sithInventory_powerKeybinds[32].idk == 0);
    sithInventory_powerKeybinds[32].enabled = 1;

    SithPlayer localPlr;
    memset(&localPlr, 0, sizeof(localPlr));
    SithThing playerThing;
    memset(&playerThing, 0, sizeof(playerThing));
    playerThing.type = SITH_THING_PLAYER;
    playerThing.actorParams.pPlayer = &localPlr;

    memset(g_polledControlFuncs, 0, sizeof(g_polledControlFuncs));
    sithInventory_HandleInvSkillKeys(&playerThing, 0.016f);
    for (int i = 0; i < 32; i++)
        CHECK(g_polledControlFuncs[INPUT_FUNC_ACTIVATE0 + i] == 1);
    /* QOL_IMPROVEMENTS polls USELASTSELECTED (74) twice (item + skill), NOT a 3rd time via slot 32! */
    CHECK(g_polledControlFuncs[INPUT_FUNC_USELASTSELECTED] == 2);
    sithInventory_powerKeybinds[32].enabled = 0;

    /* Also verify SITH_AF_CONTROLSDISABLED path ignores slot 32 */
    sithInventory_powerKeybinds[32].enabled = 1;
    sithInventory_powerKeybinds[32].binding = 5;
    sithInventory_powerKeybinds[32].idk = 1;
    playerThing.actorParams.flags = SITH_AF_CONTROLSDISABLED;
    sithInventory_HandleInvSkillKeys(&playerThing, 0.016f);
    CHECK(sithInventory_powerKeybinds[32].idk == 1);
    sithInventory_powerKeybinds[32].enabled = 0;
    sithInventory_powerKeybinds[32].idk = 0;

    /* [GAME-2] Backpack clamping & deferred itemParams.flags mutation on bad packet */
    SithThing bp;
    memset(&bp, 0, sizeof(bp));
    bp.type = SITH_THING_ITEM;
    bp.guid = 500;
    bp.sector = &g_testSector;
    bp.moveType = SITH_MT_PHYSICS;
    bp.itemParams.flags = SITH_ITEM_BACKPACK;
    bp.itemParams.numBins = 25;
    CHECK(sithInventory_GetNumBackpackItems(&bp) == 16);
    CHECK(sithInventory_GetBackpackItemID(&bp, 16) == -1);

    g_sentPacketCount = 0;
    sithDSSThing_UpdateState(&bp, -1, 1);
    CHECK(g_sentPacketCount == 1);
    CHECK(g_lastSentPacket.netMsg.cogMsgId == DSS_SYNCTHING);

    SithThing targetItem;
    memset(&targetItem, 0, sizeof(targetItem));
    targetItem.type = SITH_THING_ITEM;
    targetItem.guid = 501;
    targetItem.sector = &g_testSector;
    targetItem.moveType = SITH_MT_PHYSICS;
    targetItem.itemParams.flags = 0x4u;
    targetItem.physicsParams.flags = 0xAA55u;
    g_guidLookupThingA = &targetItem;

    {
        NETMSG_START;
        NETMSG_PUSHS32(targetItem.guid);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS16(g_testSector.id);
        NETMSG_PUSHS16(0);
        rdVector3 zero = {0, 0, 0};
        NETMSG_PUSHVEC3(zero);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHF32(0.0f);
        NETMSG_PUSHS32(SITH_ITEM_BACKPACK | 0x4u);
        NETMSG_PUSHS16(17);
        NETMSG_PUSHS32(0x1234u);
        NETMSG_END(DSS_SYNCTHING);
        CHECK(sithDSSThing_ProcessStateUpdate(&sithComm_netMsgTmp) == 0);
        CHECK(targetItem.itemParams.flags == 0x4u);
        CHECK(targetItem.physicsParams.flags == 0xAA55u);
    }

    /* [GAME-3] Validate MotS team skin BEFORE mutating teamNum in jkDSS_ProcessSetTeam */
    Main_bMotsCompat = 1;
    sithNet_isServer = 1;
    sithNet_MultiModeFlags = MULTIMODEFLAG_TEAMS | MULTIMODEFLAG_100;
    memset(jkPlayer_playerInfos, 0, sizeof(jkPlayer_playerInfos));
    jkPlayer_playerInfos[0].teamNum = 1;
    g_syncScoresCount = 0;

    {
        NETMSG_START;
        NETMSG_PUSHS16(0);
        NETMSG_PUSHS16(2);
        NETMSG_PUSHS16(99);
        NETMSG_END(DSS_SETTEAM);
        CHECK(jkDSS_ProcessSetTeam(&sithComm_netMsgTmp) == 0);
        CHECK(jkPlayer_playerInfos[0].teamNum == 1);
        CHECK(g_syncScoresCount == 0);
    }
    {
        NETMSG_START;
        NETMSG_PUSHS16(0);
        NETMSG_PUSHS16(3);
        NETMSG_PUSHS16(4);
        NETMSG_END(DSS_SETTEAM);
        CHECK(jkDSS_ProcessSetTeam(&sithComm_netMsgTmp) == 1);
        CHECK(jkPlayer_playerInfos[0].teamNum == 3);
        CHECK(g_syncScoresCount == 1);
    }

    /* [GAME-4] sithDSSThing_Take requires actorId == -1 for MotS no-actor host take */
    SithThing pickup;
    memset(&pickup, 0, sizeof(pickup));
    pickup.type = SITH_THING_ITEM;
    pickup.guid = 777;
    g_guidLookupThingA = &pickup;
    g_guidLookupThingB = NULL;
    g_itemTakenCount = 0;

    SithThing staleActor;
    memset(&staleActor, 0, sizeof(staleActor));
    staleActor.guid = 888;
    sithDSSThing_Take(&pickup, &staleActor, 1);
    CHECK(g_itemTakenCount == 0);

    sithDSSThing_Take(&pickup, NULL, 1);
    CHECK(g_itemTakenCount == 1);

    /* [UP-1] sithAnimclassMode.keyframe has 45 submode slots on runtime builds */
    CHECK(sizeof(((sithAnimclassMode *)0)->keyframe) / sizeof(SithPuppetClassSubmode) == 45);

    /* [UP-2] sithDSSThing_ProcessFullDescription resolves 0x8000 static-world templates */
    SithWorld curWorld, staticWorld;
    memset(&curWorld, 0, sizeof(curWorld));
    memset(&staticWorld, 0, sizeof(staticWorld));
    SithThing curThings[4];
    SithThing curTemplates[2];
    SithThing staticTemplates[4];
    memset(curThings, 0, sizeof(curThings));
    memset(curTemplates, 0, sizeof(curTemplates));
    memset(staticTemplates, 0, sizeof(staticTemplates));
    for (int i = 0; i < 4; i++)
        curThings[i].idx = i;
    staticTemplates[2].type = SITH_THING_COG;
    staticTemplates[2].collideSize = 3.25f;
    curWorld.aThings = curThings;
    curWorld.numThingsLoaded = 4;
    curWorld.aThingTemplates = curTemplates;
    curWorld.numThingTemplates = 2;
    staticWorld.aThingTemplates = staticTemplates;
    staticWorld.numThingTemplates = 4;
    sithWorld_g_pCurrentWorld = &curWorld;
    sithWorld_g_pStaticWorld = &staticWorld;
    sithNet_isMulti = 1;
    g_submodeFlags = 8;
    sithComm_version = 0x7D6;

    {
        NETMSG_START;
        NETMSG_PUSHS16(1);
        NETMSG_PUSHS16(SITH_THING_FREE + 2);
        NETMSG_PUSHS16((int16_t)0x8002);
        NETMSG_PUSHS32(11);
        NETMSG_PUSHS32(22);
        rdVector3 zero = {0, 0, 0};
        NETMSG_PUSHVEC3(zero);
        NETMSG_PUSHVEC3(zero);
        NETMSG_PUSHVEC3(zero);
        NETMSG_PUSHVEC3(zero);
        NETMSG_PUSHS16(g_testSector.id);
        NETMSG_PUSHU32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHS32(0);
        NETMSG_PUSHF32(0.0f);
        NETMSG_PUSHU8(0);
        NETMSG_PUSHS16(0);
        NETMSG_PUSHF32(3.25f);
        NETMSG_PUSHF32(0.0f);
        NETMSG_PUSHU32(0);
        NETMSG_END(DSS_THINGFULLDESC);
        CHECK(sithDSSThing_ProcessFullDescription(&sithComm_netMsgTmp) == 1);
        CHECK(curThings[1].pTemplate == &staticTemplates[2]);
        CHECK(curThings[1].guid == 22);
    }

    sithWorld_g_pCurrentWorld = NULL;
    sithWorld_g_pStaticWorld = NULL;
    sithNet_isMulti = 0;
    sithNet_isServer = 0;
    g_submodeFlags = 0;
    Main_bMotsCompat = 0;
    g_guidLookupThingA = NULL;
}

static int g_msg64Calls = 0;
static int handle_msg64(SithMessage *m)
{
    (void)m;
    ++g_msg64Calls;
    return 1;
}

static void test_sithcomm_bounds_and_dss_str(void)
{
    /* [NET-1] Bound handler registration and dispatch to 0..64 (< 65, not DSS_MAX = 66) */
    memset(sithMessage_aTypeFuncs, 0, sizeof(sithMessage_aTypeFuncs));
    sithMessage_RegisterFunction(-1, handle_msg64);
    sithMessage_RegisterFunction(65, handle_msg64);
    CHECK(g_handlerTableAfterCanary == (cogMsg_Handler)(uintptr_t)0xDEADBEEFul);
    sithMessage_RegisterFunction(64, handle_msg64);
    CHECK(sithMessage_aTypeFuncs[64] == handle_msg64);

    jkPlayer_playerInfos[0].flags = 1;
    jkPlayer_playerInfos[0].playerNetId = 7;

    SithMessage m65;
    memset(&m65, 0, sizeof(m65));
    m65.netMsg.idx = 7;
    m65.netMsg.cogMsgId = 65;
    g_recvQueue[0] = m65;
    g_recvQueueCount = 1;
    sithMessage_ProcessMessages();
    CHECK(g_msg64Calls == 0);
    CHECK(sithMessage_Process(&m65) == 1);

    SithMessage mNeg = m65;
    mNeg.netMsg.cogMsgId = -1;
    CHECK(sithMessage_Process(&mNeg) == 1);
    CHECK(g_msg64Calls == 0);

    SithMessage m64 = m65;
    m64.netMsg.cogMsgId = 64;
    g_recvQueue[0] = m64;
    g_recvQueueCount = 1;
    sithMessage_ProcessMessages();
    CHECK(g_msg64Calls == 1);

    CHECK(strcmp(sithDSS_IdToStr(65), "DSS_MAX") == 0);
    CHECK(strcmp(sithDSS_IdToStr(DSS_MAX), "UNK_TOOLARGE") == 0);
    CHECK(strcmp(sithDSS_IdToStr(-1), "UNK_TOOSMAll") == 0);
}

static void test_voice_gate_clocks_physics_render_and_puppet(void)
{
    /* [AUD-1] Voice cooldown gate runs unless HIGHPRIO or HIGHEST_PRIO is set */
    sithSound hurtSnd;
    memset(&hurtSnd, 0, sizeof(hurtSnd));
    hurtSnd.sound_len = 500;

    SithThing actor;
    memset(&actor, 0, sizeof(actor));
    actor.type = SITH_THING_PLAYER;
    sithTime_g_msecGameTime = 1000;

    CHECK(sithSoundMixer_PlaySoundThing(&hurtSnd, &actor, 1.0f, 1.0f, 100.0f, SITHSOUNDFLAG_VOICE) != NULL);
    CHECK(actor.actorParams.field_1BC == 1500);
    sithTime_g_msecGameTime = 1200;
    CHECK(sithSoundMixer_PlaySoundThing(&hurtSnd, &actor, 1.0f, 1.0f, 100.0f, SITHSOUNDFLAG_VOICE) == NULL);
    CHECK(sithSoundMixer_PlaySoundThing(&hurtSnd, &actor, 1.0f, 1.0f, 100.0f,
                                        SITHSOUNDFLAG_VOICE | SITHSOUNDFLAG_HIGHPRIO) != NULL);

    /* [TIME-1] Synchronize sithTime_g_secGameTime with sithTime_g_msecGameTime across substeps */
    sithTime_physicsRolloverFrames = 0.0;
    g_stepMsRollover = 0.0;
    sithTime_g_frameTime = 20;
    sithTime_g_frameTimeFlex = 0.020;
    sithTime_g_msecGameTime = 1020;
    sithTime_g_secGameTime = 1.020f;
    g_stepCountObserved = 0;

    extracted_sithMain_SteppedUpdate();
    CHECK(g_stepCountObserved == 3);
    CHECK(g_controlClockSample.msec == 1000);
    CHECK(fabsf(g_controlClockSample.sec - 1.000f) < 1e-6f);
    for (int i = 0; i < 3; i++) {
        CHECK(fabsf(g_stepClockSamples[i].sec - (flex32_t)g_stepClockSamples[i].msec * 0.001f) < 1e-6f);
        if (i > 0)
            CHECK(g_stepClockSamples[i].msec > g_stepClockSamples[i - 1].msec);
    }
    CHECK(sithTime_g_msecGameTime == 1020);
    CHECK(fabsf(sithTime_g_secGameTime - 1.020f) < 1e-6f);

    sithTime_physicsRolloverFrames = 0.0;
    sithTime_g_frameTime = 1;
    sithTime_g_frameTimeFlex = 0.001;
    sithTime_g_msecGameTime = 2005;
    sithTime_g_secGameTime = 2.005f;
    g_stepCountObserved = 0;
    extracted_sithMain_SteppedUpdate();
    CHECK(g_stepCountObserved == 0);
    CHECK(g_controlClockSample.msec == 2005);
    CHECK(fabsf(g_controlClockSample.sec - 2.005f) < 1e-6f);

    /* [UP-7] Fixed-step player air & water acceleration does not compound across substeps */
    SithSector airSec = {0};
    SithSector waterSec = {.flags = SITH_SECTOR_UNDERWATER};
    SithThing plr;
    memset(&plr, 0, sizeof(plr));
    plr.type = SITH_THING_PLAYER;
    plr.sector = &airSec;
    plr.physicsParams.acceleration.x = 10.0f;
    sithNet_isMulti = 1;
    jkPlayer_bUseOldPlayerPhysics = 0;
    g_airStepCalls = 0;
    for (int s = 0; s < 3; s++)
        sithPhysics_UpdateThing(&plr, (flex_t)DELTA_PHYSTICK_FPS);
    CHECK(g_airStepCalls == 3);
    for (int s = 0; s < 3; s++)
        CHECK(fabsf(g_airScaledAccelX[s] - 3.0f) < 1e-5f);
    CHECK(fabsf(plr.physicsParams.acceleration.x - 10.0f) < 1e-5f);

    plr.sector = &waterSec;
    g_waterStepCalls = 0;
    for (int s = 0; s < 3; s++)
        sithPhysics_UpdateThing(&plr, (flex_t)DELTA_PHYSTICK_FPS);
    CHECK(g_waterStepCalls == 3);
    for (int s = 0; s < 3; s++)
        CHECK(fabsf(g_waterScaledAccelX[s] - 6.0f) < 1e-5f);
    sithNet_isMulti = 0;

    /* [REND-1] rdLight_CalcVertexIntensities accepts NULL base light array */
    rdVector3 vPos[2] = {{0, 0, 0}, {1, 0, 0}};
    rdVector3 vNorm[2] = {{0, 0, 1}, {0, 0, 1}};
    flex_t outLight[2] = {99.0f, 99.0f};
    rdLight_CalcVertexIntensities(NULL, NULL,
#ifdef JKM_LIGHTING
                                  NULL,
#endif
                                  0, vNorm, vPos, NULL, outLight, 2, 0.0f);
    CHECK(outLight[0] == 0.0f && outLight[1] == 0.0f);

    /* [REND-2] rdPrimit3_ClipFaceRGB writes distinct clamped RGB channels via typed iterators */
    rdVector3 inVerts[3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}};
    flex_t inR[3] = {0.2f, 0.9f, -0.5f};
    flex_t inG[3] = {0.3f, 0.4f, 0.5f};
    flex_t inB[3] = {0.8f, 0.1f, 0.2f};
    flex_t inDyn[3] = {0.1f, 0.3f, 0.2f};
    int posIdx[3] = {2, 0, 1};
    rdVector3 outVerts[3] = {0};
    flex_t outR[3] = {0}, outG[3] = {0}, outB[3] = {0};
    rdMeshinfo srcMesh = {
        .numVertices = 3,
        .vertexPosIdx = posIdx,
        .aVertices = inVerts,
        .paDynamicLight = inDyn,
        .paRedIntensities = inR,
        .paGreenIntensities = inG,
        .paBlueIntensities = inB,
    };
    rdMeshinfo dstMesh = {
        .aVertices = outVerts,
        .paRedIntensities = outR,
        .paGreenIntensities = outG,
        .paBlueIntensities = outB,
    };
    extracted_rdPrimit3_ClipFaceRGB(NULL, &srcMesh, &dstMesh);
    CHECK(dstMesh.numVertices == 3);
    CHECK(fabsf(outR[0] - 0.0f) < 1e-6f && fabsf(outR[1] - 0.3f) < 1e-6f && fabsf(outR[2] - 1.0f) < 1e-6f);
    CHECK(fabsf(outG[0] - 0.7f) < 1e-6f && fabsf(outG[1] - 0.4f) < 1e-6f && fabsf(outG[2] - 0.7f) < 1e-6f);
    CHECK(fabsf(outB[0] - 0.4f) < 1e-6f && fabsf(outB[1] - 0.9f) < 1e-6f && fabsf(outB[2] - 0.4f) < 1e-6f);

    /* [UP-11] Protected COG track handles invalidate when slot is reused or freed */
    rdModel3 dummyModel;
    memset(&dummyModel, 0, sizeof(dummyModel));
    dummyModel.numHNodes = 4;
    rdThing parentRd;
    memset(&parentRd, 0, sizeof(parentRd));
    parentRd.model3 = &dummyModel;
    rdPuppet *pup = (rdPuppet *)test_alloc(sizeof(rdPuppet));
    rdPuppet_NewEntry(pup, &parentRd);

    rdKeyframe kfBlock, kfSlash;
    memset(&kfBlock, 0, sizeof(kfBlock));
    memset(&kfSlash, 0, sizeof(kfSlash));
    kfBlock.fps = 20.0f;
    kfSlash.fps = 25.0f;

    int slot = rdPuppet_AddTrack(pup, &kfBlock, 1, 2);
    CHECK(slot == 0);
    int hBlock = rdPuppet_CreateProtectedHandle(pup, slot);
    CHECK(hBlock >= RDPUPPET_MAX_TRACKS);
    CHECK(rdPuppet_ResolveProtectedHandle(pup, hBlock) == 0);

    rdPuppet_RemoveTrack(pup, 0);
    CHECK(rdPuppet_ResolveProtectedHandle(pup, hBlock) == -1);
    CHECK(rdPuppet_AddTrack(pup, &kfSlash, 1, 2) == 0);
    CHECK(rdPuppet_ResolveProtectedHandle(pup, hBlock) == -1);

    rdPuppet_Free(pup);
}

/* Baked light on each corner survives independently under colored point and
 * directional lights. The third vertex lies outside both lights' radius. */
static void test_arch_vertex_colors(void)
{
    rdVector3 positions[] = {{0, 0, 0}, {0, 0, 0}, {0, 0, -4}};
    rdVector3 normals[] = {{0, 0, 1}, {0, 0, -1}, {0, 0, 1}};
    rdVector3 lamps[] = {{0, 0, 1}, {0, 0, 1}};
    rdLight red = {.type = 2, .intensity = .5f, .minRadius = 2, .rgb = {1, 0, 0}};
    rdLight blue = {.type = 3, .intensity = .6f, .minRadius = 2, .rgb = {0, 0, 1},
                    .cosAngleY = .5f, .cosAngleX = .9f};
    rdLight* sources[] = {&red, &blue};
    flex_t r[] = {.1f, .4f, .8f}, g[] = {.2f, .3f, .6f}, b[] = {.3f, .1f, .2f};
    flex_t outR[3], outG[3], outB[3];
    int savedCompat = Main_bMotsCompat;
#ifdef JKM_LIGHTING
    rdVector3 dirs[] = {{0, 0, 0}, {0, 0, -1}}; /* spot faces away from the panel */
#endif
    for (int mots = 0; mots <= 1; mots++) {
        Main_bMotsCompat = mots;
        rdLight_CalcVertexIntensitiesRGBFromBase(sources, lamps,
#ifdef JKM_LIGHTING
            dirs,
#endif
            2, normals, positions, r, g, b, outR, outG, outB, 3, .1f);
        CHECK(fabsf(outR[0] - .5f) < 1e-6f && outG[0] == g[0]);
#ifdef JKM_LIGHTING
        CHECK(fabsf(outB[0] - (mots ? .3f : .8f)) < 1e-6f);
#else
        CHECK(fabsf(outB[0] - .8f) < 1e-6f);
#endif
        for (int i = 1; i < 3; ++i)
            CHECK(outR[i] == r[i] && outG[i] == g[i] && outB[i] == b[i]);
    }
    Main_bMotsCompat = savedCompat;
}

int main(void)
{
    test_cog_stack_and_parser_and_vectorcross();
    test_rdmodel3_material_bounds();
    test_arch_vertex_colors();
    test_rdmaterial_mip_chains_and_truncated_eof();
    test_world_model_and_sound_overflow_pages();
    test_inventory_backpack_team_and_dss();
    test_sithcomm_bounds_and_dss_str();
    test_voice_gate_clocks_physics_render_and_puppet();

    CHECK(g_liveAllocs == 0);
    printf("PASS: all %d checks passed (0 leaked allocations)\n", g_checks);
    return 0;
}
