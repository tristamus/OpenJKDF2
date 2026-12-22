/* Included in jkGUIBuildMulti.c. Native 640x480 menu space is scaled by
 * the engine in both the desktop and browser renderers. */
static int jkTdir_sample;
static const char16_t *const jkTdir_labels[] = {
    u"Orb", u"Beam", u"Heavy", u"Charge", u"Level up", u"Flight", u"Boost",
    u"Orb style", u"Beam style", u"Heavy style"
};
static const char16_t *const jkTdir_colors[] = {
    u"Blue",u"Green",u"Orange",u"Purple",u"Red",u"Silver",u"Teal",u"Yellow"
};
static const char16_t *const jkTdir_moves[] = {
    u"Kamehameha",u"Big Bang",u"Final Flash",u"Galik Gun",
    u"Special Beam",u"Masenko",u"Finger Beam",u"One hand"
};
static const unsigned char jkTdir_rgb[8][3] = {
    {54,124,255},{68,239,82},{255,122,24},{193,80,248},
    {255,45,47},{199,211,228},{22,229,219},{255,226,38}
};
static const unsigned char jkTdir_glyphs[10][8] = {
    {60,126,223,191,191,255,126,60}, {0,0,4,254,255,4,0,0},
    {0,4,254,127,255,126,4,0}, {6,12,24,63,126,12,24,48},
    {24,60,102,195,24,60,102,195}, {1,7,31,127,60,112,64,0},
    {0,68,102,51,51,102,68,0}, {24,60,60,24,129,195,102,60},
    {2,6,14,254,254,14,6,2}, {6,15,31,62,124,248,240,96}
};

static int jkTdir_Ink(int r, int g, int b)
{
    const rdColor24 *p = (const rdColor24*)jkGui_stdBitmaps[JKGUI_BM_BK_BUILD_MULTI]->palette;
    int best = 0, score = 200000;
    if (!p) return 15;
    for (int i=1; i<256; i++) {
        int dr=p[i].r-r, dg=p[i].g-g, db=p[i].b-b;
        int d=dr*dr+dg*dg+db*db;
        if (d<score) { score=d; best=i; }
    }
    return best;
}

static void jkTdir_Box(tVBuffer *v, int x, int y, int w, int h, int ink)
{
    rdRect r = {x,y,w,h};
    stdDisplay_VBufferFill(v,ink,&r);
}

static int jkTdir_ColorIndex(int row)
{
    int c = jkTdir_values[row];
    /* TDiR uses 6 for yellow auras. The previously omitted teal is last. */
    return row >= 3 && c >= 6 ? 13-c : c;
}

static void jkTdir_Draw(jkGuiElement *el, jkGuiMenu *menu, tVBuffer *v, BOOL redraw)
{
    int bg=jkTdir_Ink(5,10,22), row=jkTdir_Ink(16,28,49), focus=jkTdir_Ink(32,53,73);
    int white=jkTdir_Ink(255,255,255), gold=jkTdir_Ink(255,193,73);
    int s=jkTdir_sample>=7 ? jkTdir_sample-7 : jkTdir_sample;
    const unsigned char *c=jkTdir_rgb[jkTdir_ColorIndex(s)];
    int hue=jkTdir_Ink(c[0],c[1],c[2]), edge=jkTdir_Ink(c[0]/2,c[1]/2,c[2]/2);
    (void)redraw;
    jkTdir_Box(v,el->rect.x,el->rect.y,el->rect.width,el->rect.height,bg);
    /* The same palette as the native GUI, with a bright core and colored falloff. */
    jkTdir_Box(v,18,69,278,2,hue);
    stdFont_Draw1(v,menu->fonts[0],28,82,95,jkTdir_labels[s],1);
    int half = s==2 ? 9 : 5;
    for (int y=-13;y<=13;y++) {
        int a=y<0?-y:y;
        int x=0;
        while ((x+1)*(x+1)+y*y<=169) x++;
        if (s==1 || s==2)
            jkTdir_Box(v,136,90+y,142-a*2,1,a>half+2?bg:a>half?edge:a<2?white:hue);
        int cx=(s==1 || s==2)?135:205;
        jkTdir_Box(v,cx-x,90+y,2*x+1,1,a>10?edge:hue);
        if (a<6) jkTdir_Box(v,cx-6+a,90+y,13-2*a,1,white);
        if (s>=3) {
            jkTdir_Box(v,cx-24+a/2,90+y,2,1,hue);
            jkTdir_Box(v,cx+22-a/2,90+y,2,1,hue);
        }
    }
    for (int i=0;i<JKT_FIELDS;i++) {
        int y=112+i*29, idx=jkTdir_values[i], ink=gold;
        const char16_t *value;
        if (i<7) {
            int color=jkTdir_ColorIndex(i);
            const unsigned char *rgb=jkTdir_rgb[color];
            ink=jkTdir_Ink(rgb[0],rgb[1],rgb[2]);
            value=jkTdir_colors[color];
        } else if (i==7) {
            value=idx?u"One hand":u"Two hands";
        } else value=jkTdir_moves[idx];
        jkTdir_Box(v,18,y,278,27,i==jkTdir_sample?focus:row);
        for (int a=0;a<8;a++) {
            for (int b=0;b<8;b++) {
                if (jkTdir_glyphs[i][a] & (128>>b))
                    jkTdir_Box(v,44+2*b,y+5+2*a,2,2,ink);
            }
        }
        for (int a=-5;a<=5;a++) {
            int b=a<0?-a:a;
            jkTdir_Box(v,25+b,y+13+a,3,1,gold);
            jkTdir_Box(v,286-b,y+13+a,3,1,gold);
        }
        stdFont_Draw1(v,menu->fonts[0],64,y+5,99,jkTdir_labels[i],1);
        stdFont_Draw1(v,menu->fonts[0],169,y+5,111,value,1);
    }
}

static int jkTdir_Click(jkGuiElement *el, jkGuiMenu *menu, int32_t x, int32_t y, BOOL redraw)
{
    if (y<112 || y>=402) return 0;
    int row=(y-112)/29, n=jkTdir_count[row];
    jkTdir_sample=row;
    jkTdir_values[row]=(jkTdir_values[row]+(x<154?n-1:1))%n;
    jkGuiRend_PlayWav(menu->soundClick);
    jkGuiRend_UpdateAndDrawClickable(el,menu,1);
    return 0;
}

static void jkTdir_Layout(void)
{
    jkGuiElement *b=jkGuiBuildMulti_buttons;
    b[1].bIsVisible=b[2].bIsVisible=b[4].bIsVisible=b[5].bIsVisible=0;
    b[0].rect.x=245;
    b[3].rect.y=74;
    b[11].bIsVisible=b[12].bIsVisible=0;
    rdRect panel={14,65,286,341};
    b[7].rect=panel;
    b[7].drawFuncOverride=jkTdir_Draw;
    b[7].clickHandlerFunc=jkTdir_Click;
    b[14].wstr=u"Reset kit";
    b[14].rect.x=235;
    jkTdir_sample=1;
}
