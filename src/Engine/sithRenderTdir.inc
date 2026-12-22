/* TDiR already models its charge, shot, muzzle and aura. Tint that light
 * directly instead of spending an extra thing and pulse on a proxy lamp.
 * Never derive remote players' colors from the local player's profile. */
static int sithRender_TdirLight(rdLight *light, const SithThing *thing)
{
    static const struct { const char *prefix; int sized; flex_t power; } families[] = {
        {"beamhead",1,0.69}, {"beamfire",1,0.27}, {"kiorb",1,0.50},
        {"kameball",0,0.55}, {"aura",0,0.46}, {"flyaura",0,0.38}
    };
    static const char *const hues[] = {
        "blue","green","orange","purple","red","silver","teal","yellow"
    };
    static const rdVector3 colors[] = {
        {0.10,0.33,1}, {0.12,1,0.19}, {1,0.39,0.06}, {0.61,0.14,1},
        {1,0.07,0.04}, {0.83,0.90,1}, {0.05,1,0.90}, {1,0.84,0.08}
    };
    if (thing->renderData.type != RD_THING_MODEL3 || !thing->renderData.model3 ||
        (thing->type != SITH_THING_WEAPON && thing->type != SITH_THING_COG)) return 0;
    const char *src = thing->renderData.model3->filename;
    char name[32];
    size_t n=0;
    while (n+1<sizeof(name) && src[n]) {
        char c=src[n];
        name[n++] = c>='A' && c<='Z' ? c+('a'-'A') : c;
    }
    name[n]=0;
    if (n<5 || strcmp(name+n-4,".3do")) return 0;
    name[n-=4]=0;
    if (!strcmp(name,"blast") || !strcmp(name,"renzoku") || !strcmp(name,"homeball")) {
        sithRender_TintLight(light, &colors[name[0]=='h' ? 0 : 7]);
        light->intensity=thing->light * (name[0]=='r' ? 0.5 : 0.78);
        return 1;
    }
    for (size_t i=0; i<sizeof(families)/sizeof(families[0]); ++i) {
        size_t len=strlen(families[i].prefix);
        if (strncmp(name,families[i].prefix,len)) continue;
        int size=0;
        if (families[i].sized) {
            size=name[n-1]-'0';
            if (size<0 || size>4) return 0;
            name[--n]=0;
        }
        for (size_t h=0; h<sizeof(hues)/sizeof(hues[0]); ++h) {
            if (strcmp(name+len,hues[h])) continue;
            sithRender_TintLight(light, &colors[h]);
            flex_t limit=families[i].power + 0.065*size;
            light->intensity=thing->light < limit ? thing->light : limit;
            return 1;
        }
        break;
    }
    return 0;
}
