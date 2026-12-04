// Tests for the HD menu pictures (Setup > Display > Advanced > HD Menus and
// Backgrounds, src/Gui/jkGUIHd.h) and the HD menu fonts of Jedi Knight and
// Mysteries of the Sith (src/Gui/jkGUIHdFont.h): the files the page names, what the engine knows of
// them, and how the engine fetches them and makes their textures
// (std3D_wasmHdTexture in src/Platform/GL/std3D.c). In Node:
// node packaging/wasm/test/hdmenus-test.mjs
//
// The page's list and the engine's JS are taken from index.html and std3D.c
// as they are; WebGL, fetch, decoding and the clock are made up by the test.

import { readFileSync, existsSync } from 'node:fs';
import { createHash } from 'node:crypto';
import assert from 'node:assert/strict';

const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const std3D = readFileSync(new URL('../../../src/Platform/GL/std3D.c', import.meta.url), 'utf8');
const data = readFileSync(new URL('../../../src/Gui/jkGUIHd_data.h', import.meta.url), 'utf8');
const motsData = readFileSync(new URL('../../../src/Gui/jkGUIHd_motsdata.h', import.meta.url), 'utf8');
const hdc = readFileSync(new URL('../../../src/Gui/jkGUIHd.c', import.meta.url), 'utf8');
const fontData = readFileSync(new URL('../../../src/Gui/jkGUIHdFont_motsdata.h', import.meta.url), 'utf8');
const fontDataJk = readFileSync(new URL('../../../src/Gui/jkGUIHdFont_jkdata.h', import.meta.url), 'utf8');
const fontc = readFileSync(new URL('../../../src/Gui/jkGUIHdFont.c', import.meta.url), 'utf8');
function cut(text, from, to) {
    const a = text.indexOf(from), b = text.indexOf(to, a);
    assert.ok(a >= 0 && b > a, 'has ' + from);
    return text.substring(a, b);
}

const tests = [];
function test(name, fn) { tests.push({ name, fn }); }

const PICTURES = new Function(cut(html, '      var HD_MENU_PICTURES = {', '\n      };\n') + '\n      };\nreturn HD_MENU_PICTURES;')();
const FONTS = new Function(cut(html, '      var HD_MENU_FONTS = {', '\n      };\n') + '\n      };\nreturn HD_MENU_FONTS;')();
const FONT_NAMES = ['small0', 'small1', 'med0', 'med1', 'med2', 'large0', 'large1', 'large2'];
const NAMES = ['bkmain', 'bksingle', 'bkmulti', 'bksetup', 'bkesc', 'bkloading', 'bkfieldlog', 'bkforce', 'bktally',
               'bkbuildmulti', 'bkbuildload'];

// Each game: its sets in the page's list, its data header and the names of the arrays in it
const GAMES = [
    { game: 'Jedi Knight', sets: ['43', 'wide'], data, info: 'jkGuiHd_aPictureInfo', thumbs: 'jkGuiHd_aThumbs' },
    { game: 'Mysteries of the Sith', sets: ['mots-43', 'mots-wide'], data: motsData, info: 'jkGuiHd_aPictureInfoMots',
      thumbs: 'jkGuiHd_aThumbsMots' },
];

// The rows of a game's picture info: name, 4:3 size, wide size, the part under the menu
function info(g) {
    const table = cut(g.data, `${g.info}[JKGUIHD_NUM_PICTURES] = {`, '\n};');
    return [...table.matchAll(/\{ "(\w+)", (\d+), (\d+), (\d+), (\d+), \{ ([\d.]+)f, ([\d.]+)f, ([\d.]+)f, ([\d.]+)f \} \}/g)]
        .map(m => ({ name: m[1], std: [+m[2], +m[3]], wide: [+m[4], +m[5]], part: [+m[6], +m[7], +m[8], +m[9]] }));
}

// A WebP file's width and height (RIFF, then a VP8, VP8L or VP8X chunk)
function webpSize(b) {
    assert.equal(b.toString('latin1', 0, 4), 'RIFF');
    assert.equal(b.toString('latin1', 8, 12), 'WEBP');
    const kind = b.toString('latin1', 12, 16);
    if (kind === 'VP8 ') return [b.readUInt16LE(26) & 0x3fff, b.readUInt16LE(28) & 0x3fff];
    if (kind === 'VP8L') { const v = b.readUInt32LE(21); return [(v & 0x3fff) + 1, ((v >> 14) & 0x3fff) + 1]; }
    if (kind === 'VP8X') return [b.readUIntLE(24, 3) + 1, b.readUIntLE(27, 3) + 1];
    throw new Error('not a WebP chunk: ' + kind);
}

test('the page names both sets of both games, 11 pictures each, in the engine\'s order, named by their content', () => {
    assert.deepEqual(Object.keys(PICTURES), ['43', 'wide', 'mots-43', 'mots-wide']);
    const count = +/#define JKGUIHD_NUM_PICTURES \((\d+)\)/.exec(readFileSync(new URL('../../../src/Gui/jkGUIHd.h', import.meta.url), 'utf8'))[1];
    assert.equal(count, NAMES.length);
    for (const set of Object.keys(PICTURES)) {
        assert.equal(PICTURES[set].length, count, set);
        PICTURES[set].forEach((name, i) => {
            // What jkdf2mp-bb-server's build-kit.mjs copies into a kit and _headers keeps a year
            const m = /^rooms\/hdmenu-((?:mots-)?(?:43|wide))-([a-z]+)\.([0-9a-f]{8})\.webp$/.exec(name);
            assert.ok(m, name);
            assert.equal(m[1], set, name);
            assert.equal(m[2], NAMES[i], name + ' is picture ' + i);
            const file = new URL('../' + name, import.meta.url);
            assert.ok(existsSync(file), name + ' is there');
            assert.equal(createHash('sha256').update(readFileSync(file)).digest('hex').slice(0, 8), m[3], name + "'s name matches its content");
        });
    }
});

for (const g of GAMES) test(`${g.game}: the engine's sizes are the files' own, and each wide picture's part under the menu is 4:3 and inside it`, () => {
    const INFO = info(g);
    const [set43, setWide] = g.sets;
    assert.deepEqual(INFO.map(r => r.name), NAMES);
    INFO.forEach((r, i) => {
        assert.deepEqual(webpSize(readFileSync(new URL('../' + PICTURES[set43][i], import.meta.url))), r.std, r.name + ' 4:3');
        assert.deepEqual(webpSize(readFileSync(new URL('../' + PICTURES[setWide][i], import.meta.url))), r.wide, r.name + ' wide');
        assert.ok(Math.abs(r.std[0] / r.std[1] - 4 / 3) < 0.01, r.name + ': the 4:3 picture is 4:3');
        const [x, y, w, h] = r.part;
        assert.ok(Math.abs(w / h - 4 / 3) < 0.01, r.name + ': the part is 4:3');
        assert.ok(x >= 0 && y >= 0 && x + w <= r.wide[0] + 0.5 && y + h <= r.wide[1] + 0.5, r.name + ': the part is inside the picture');
        assert.ok(r.wide[0] / r.wide[1] > 2.2, r.name + ': the wide picture is wide');
    });
    const thumbs = cut(g.data, `${g.thumbs}[JKGUIHD_NUM_PICTURES][16*12*3] = {`, '\n};');
    const rows = thumbs.split('{ // ').slice(1);
    assert.deepEqual(rows.map(r => r.split('\n')[0].trim()), NAMES);
    rows.forEach(r => assert.equal(r.split('\n').slice(1).join('').split(',').filter(v => v.trim() !== '' && v.trim() !== '}').length, 576));
});

test('the box is offered only with both of the game\'s lists, and the choice is kept with the game\'s settings', () => {
    const offered = new Function('Module', 'n', 'bMots', cut(hdc, 'EM_JS(int, jkGuiHd_wasmOffered, (int n, int bMots), {', '\n});').split('{').slice(1).join('{'));
    assert.equal(offered({ jkHdMenus: { pictures: PICTURES } }, 11, 0), 1, 'Jedi Knight');
    assert.equal(offered({ jkHdMenus: { pictures: PICTURES } }, 11, 1), 1, 'Mysteries of the Sith');
    assert.equal(offered({ jkHdMenus: { pictures: { '43': PICTURES['43'] } } }, 11, 0), 0, 'no wide set');
    assert.equal(offered({ jkHdMenus: { pictures: { '43': PICTURES['43'], wide: PICTURES.wide.slice(1) } } }, 11, 0), 0, 'one short');
    assert.equal(offered({ jkHdMenus: { pictures: { '43': PICTURES['43'], wide: PICTURES.wide } } }, 11, 1), 0,
                 'Mysteries of the Sith with only Jedi Knight\'s (the page before it had its own)');
    assert.equal(offered({ jkHdMenus: { pictures: { 'mots-43': PICTURES['mots-43'], 'mots-wide': PICTURES['mots-wide'].slice(1) } } }, 11, 1), 0,
                 'Mysteries of the Sith one short');
    assert.equal(offered({}, 11, 0), 0, 'an older page');
    assert.match(html, /jkHdMenus: \{ pictures: HD_MENU_PICTURES, fonts: HD_MENU_FONTS \}/);
    assert.match(hdc, /wuRegistry_GetBool\("bHdMenus", 0\)/, 'off until ticked');
    assert.match(hdc, /wuRegistry_SaveBool\("bHdMenus", bEnabled\)/);
    assert.match(hdc, /return !Main_bDroidWorks && jkGuiHd_wasmOffered\(JKGUIHD_NUM_PICTURES, jkGuiHd_IsMots\(\)\);/,
                 'Jedi Knight and Mysteries of the Sith, each with its own sets; not Droidworks');
    assert.match(hdc, /Main_bMotsCompat \? &jkGuiHd_aPictureInfoMots\[picture\] : &jkGuiHd_aPictureInfo\[picture\]/);
    assert.match(hdc, /Main_bMotsCompat \? jkGuiHd_aThumbsMots\[picture\] : jkGuiHd_aThumbs\[picture\]/);
    assert.match(std3D, /std3D_wasmHdTexture\(0, picture, bWide, jkGuiHd_IsMots\(\)\)/);
});

test("the box's hint credits each game's pictures' makers", () => {
    const uni = readFileSync(new URL('../../../resource/ui/openjkdf2.uni', import.meta.url), 'latin1');
    const display = readFileSync(new URL('../../../src/Platform/SDL2/jkGUIDisplay.c', import.meta.url), 'utf8');
    const str = key => (new RegExp('^ *"' + key + '" +0 "([^"]*)"', 'm').exec(uni) || [])[1];
    assert.match(str('GUIEXT_EN_HD_MENUS_HINT'), /JKLE_Cougar.*Shimstock.*JKLE_Cougar/, "Jedi Knight's: JKLE_Cougar's pictures, Shimstock's fonts based on JKLE_Cougar's");
    assert.ok(str('GUIEXT_EN_HD_MENUS_HINT').length <= 74, 'no longer than the longest hint before it');
    assert.match(str('GUIEXT_EN_HD_MENUS_HINT_MOTS'), /Shimstock.*JKLE_Cougar/);
    assert.ok(str('GUIEXT_EN_HD_MENUS_HINT_MOTS').length <= 74, 'no longer than the longest hint before it');
    const count = +/^MSGS (\d+)/m.exec(uni)[1];
    assert.equal(count, uni.split('\n').filter(l => /^ *"[^"]+" +\d+ +"/.test(l)).length, 'MSGS counts every string');
    assert.equal((display.match(/jkGuiHd_IsMots\(\) \? "GUIEXT_EN_HD_MENUS_HINT_MOTS" : "GUIEXT_EN_HD_MENUS_HINT"/g) || []).length, 2);
});

// ---- The textures (std3D_wasmHdTexture)

const hdTextureBody = cut(std3D, 'EM_JS(int, std3D_wasmHdTexture, (int kind, int picture, int bWide, int bMots), {', '\n});').split('{').slice(1).join('{');
assert.ok(!hdTextureBody.includes('\\'), 'no backslashes in EM_JS (emjs-escapes-test)');

// A made-up browser: WebGL with Emscripten's texture table, fetch, decoding,
// each answered when the test says (settle), and a clock.
function browser({ failUrls = [] } = {}) {
    let now = 1000;
    const pending = [];
    const fetched = [], decoded = [], uploads = [], deleted = [], closed = [];
    let textures = 0;
    const gl = {
        TEXTURE_2D: 1, TEXTURE_BINDING_2D: 2, PIXEL_UNPACK_BUFFER_BINDING: 3, PIXEL_UNPACK_BUFFER: 4,
        TEXTURE_MIN_FILTER: 5, TEXTURE_MAG_FILTER: 6, LINEAR: 7, TEXTURE_WRAP_S: 8, TEXTURE_WRAP_T: 9, CLAMP_TO_EDGE: 10,
        RGBA: 11, UNSIGNED_BYTE: 12, LINEAR_MIPMAP_LINEAR: 13,
        lost: false, bound: 'was', pbo: null,
        isContextLost() { return this.lost; },
        createTexture() { return { t: ++textures }; },
        deleteTexture(t) { deleted.push(t.t); },
        getParameter(p) { return p === this.TEXTURE_BINDING_2D ? this.bound : this.pbo; },
        bindTexture(_, t) { this.bound = t; },
        bindBuffer(_, b) { this.pbo = b; },
        params: [],
        texParameteri(_, p, v) { this.params.push([p, v]); },
        texImage2D(...a) { uploads.push(a[5].url); },
        mipmaps: [],
        generateMipmap() { this.mipmaps.push(uploads.at(-1)); },
    };
    const GL = { textures: [null], getNewId(table) { table.push(null); return table.length - 1; } };
    const Module = { ctx: gl, jkHdMenus: { pictures: PICTURES, fonts: FONTS }, jkGl: { rebuilds: 0 } };
    const later = v => new Promise((resolve, reject) => pending.push({ resolve, reject, v }));
    const fetch = url => {
        fetched.push(url);
        return later({ ok: !failUrls.includes(url), status: failUrls.includes(url) ? 404 : 200, blob: () => Promise.resolve({ url }) });
    };
    const decodeOptions = [];
    const createImageBitmap = (blob, opts) => {
        decoded.push(blob.url);
        decodeOptions.push(opts);
        return later({ url: blob.url, close() { closed.push(blob.url); } });
    };
    const console = { warn() {} };
    const fn = new Function('Module', 'GL', 'fetch', 'createImageBitmap', 'performance', 'console', 'kind', 'picture', 'bWide', 'bMots', hdTextureBody);
    const b = {
        Module, GL, gl, fetched, decoded, decodeOptions, uploads, deleted, closed,
        ask: (picture, wide, mots) => fn(Module, GL, fetch, createImageBitmap, { now: () => now }, console, 0, picture, wide ? 1 : 0, mots ? 1 : 0),
        askFont: (font, jk) => fn(Module, GL, fetch, createImageBitmap, { now: () => now }, console, 1, font, 0, jk ? 0 : 1),
        tick: ms => { now += ms; },
        // Answers what's waiting, then lets the promises run
        async settle() {
            for (let i = 0; i < 6; i++) {
                for (const p of pending.splice(0)) p.resolve(p.v);
                await new Promise(r => setImmediate(r));
            }
        },
    };
    return b;
}

test('the picture asked for comes first, one file at a time, and only one texture is made a frame', async () => {
    const b = browser();
    assert.equal(b.ask(3, true), 0, 'nothing yet');
    assert.deepEqual(b.fetched, [PICTURES.wide[3]], 'the one asked for, alone');
    assert.equal(b.ask(3, true), 0);
    assert.equal(b.fetched.length, 1, 'no second file while the first is coming');
    await b.settle();
    const id = b.ask(3, true);
    assert.ok(id > 0, 'its texture, once it has come');
    assert.equal(b.GL.textures[id].t, 1);
    assert.deepEqual(b.uploads, [PICTURES.wide[3]]);
    assert.deepEqual(b.closed, [PICTURES.wide[3]], 'the decoded picture is let go once uploaded');
    assert.equal(b.gl.bound, 'was', 'the texture binding is put back');
    assert.deepEqual(b.fetched, [PICTURES.wide[3], PICTURES.wide[0]], 'then the rest of the set, in order');
    for (let i = 0; i < 30; i++) { await b.settle(); b.ask(3, true); }
    assert.equal(b.fetched.length, 11, 'the whole set, once each');
    assert.equal(b.uploads.length, 11);
    assert.equal(new Set(b.Module.jkHdTex.pics.map(p => p.id)).size, 11);
    assert.equal(b.ask(3, true), id, 'the same texture after');
});

test('another set (the window changed shape) or turning it off lets the textures go', async () => {
    const b = browser();
    b.ask(0, false);
    await b.settle();
    const id = b.ask(0, false);
    assert.ok(id > 0);
    assert.equal(b.ask(0, true), 0, 'the wide set starts over');
    assert.deepEqual(b.deleted, [b.gl.createTexture().t - 1]);
    assert.equal(b.GL.textures[id], null);
    assert.equal(b.fetched.at(-1), PICTURES.wide[0]);
    await b.settle();
    const wid = b.ask(0, true);
    assert.ok(wid > 0);
    b.Module.jkHdTex.free();
    assert.equal(b.GL.textures[wid], null, 'turned off');
    assert.deepEqual(b.Module.jkHdTex.pics, []);
});

test("Mysteries of the Sith gets its own sets, and the other game's set starts over", async () => {
    const b = browser();
    assert.equal(b.ask(4, false, true), 0);
    assert.deepEqual(b.fetched, [PICTURES['mots-43'][4]], 'its 4:3 set');
    await b.settle();
    const id = b.ask(4, false, true);
    assert.ok(id > 0);
    assert.equal(b.ask(4, true, true), 0, 'its wide set starts over');
    assert.equal(b.GL.textures[id], null);
    assert.equal(b.fetched.at(-1), PICTURES['mots-wide'][4]);
    for (let i = 0; i < 30; i++) { await b.settle(); b.ask(4, true, true); }
    assert.equal(b.fetched.filter(u => u.startsWith('rooms/hdmenu-mots-wide-')).length, 11, 'the whole wide set, once each');
    assert.ok(b.fetched.every(u => u.startsWith('rooms/hdmenu-mots-')), "none of Jedi Knight's");
    const wid = b.ask(4, true, true);
    assert.ok(wid > 0);
    assert.equal(b.ask(4, true, false), 0, "Jedi Knight's wide set starts over");
    assert.equal(b.GL.textures[wid], null);
    assert.equal(b.fetched.at(-1), PICTURES.wide[4]);
});

test('lost graphics: the textures are made again from the files already fetched', async () => {
    const b = browser();
    b.ask(5, true);
    await b.settle();
    assert.ok(b.ask(5, true) > 0);
    b.Module.jkGl.rebuilds++;
    b.GL.textures.fill(null);  // as std3D_wasmGlPoll does
    b.Module.jkHdTex.free(true);  // as std3D_FreeResources does (std3D_wasmHdFree)
    assert.equal(b.ask(5, true), 0, 'gone with the old graphics');
    let id = 0;
    for (let i = 0; i < 3 && !id; i++) { await b.settle(); id = b.ask(5, true); }
    assert.ok(id > 0, 'made again once the file under way has come');
    assert.equal(b.fetched.filter(u => u === PICTURES.wide[5]).length, 1, 'without fetching it again');
    b.gl.lost = true;
    assert.equal(b.ask(5, true), 0, 'nothing while the graphics are away');
});

test("a file that doesn't come is asked for again later, 4 times at most, and the rest still come", async () => {
    const b = browser({ failUrls: [PICTURES['43'][2]] });
    b.ask(2, false);
    await b.settle();
    assert.equal(b.ask(2, false), 0);
    assert.equal(b.fetched.at(-1), PICTURES['43'][0], 'the next one meanwhile');
    for (let i = 0; i < 200; i++) { await b.settle(); b.ask(2, false); b.tick(5000); }
    assert.equal(b.fetched.filter(u => u === PICTURES['43'][2]).length, 4);
    assert.equal(b.uploads.length, 10);
    assert.equal(b.ask(2, false), 0, 'the game\'s own picture stays');
});

test('a page without the lists, or a picture past them, gets nothing and fetches nothing', () => {
    const b = browser();
    delete b.Module.jkHdMenus;
    assert.equal(b.ask(0, false), 0);
    b.Module.jkHdMenus = { pictures: PICTURES };
    assert.equal(b.ask(11, false), 0);
    assert.deepEqual(b.fetched, []);
});

// ---- The HD menu fonts of Jedi Knight and Mysteries of the Sith (jkGUIHdFont.h)

// Each game: its list in the page's HD_MENU_FONTS, its data header and the names in it
const FONT_GAMES = [
    { game: 'Jedi Knight', key: 'jk', data: fontDataJk, tag: 'Jk', macro: 'JK' },
    { game: 'Mysteries of the Sith', key: 'mots', data: fontData, tag: 'Mots', macro: 'MOTS' },
];

// The header's fonts: name, strip size, check, atlas size, letters (and their table)
function fontInfo(g) {
    const table = cut(g.data, `jkGuiHdFont_aInfo${g.tag}[JKGUIHDFONT_NUM_FONTS] = {`, '\n};');
    return [...table.matchAll(new RegExp(`\\{ "(\\w+)", (\\d+), (\\d+), 0x([0-9a-f]{8})u, (\\d+), (\\d+), (\\d+), jkGuiHdFont_aGlyphs${g.tag}_(\\w+) \\}`, 'g'))]
        .map(m => {
            const glyphs = [...cut(g.data, `jkGuiHdFont_aGlyphs${g.tag}_${m[8]}[`, '\n};').matchAll(/\{(\d+),(\d+),(\d+),(\d+)\}/g)]
                .map(x => x.slice(1).map(Number));
            const declared = +new RegExp(`jkGuiHdFont_aGlyphs${g.tag}_${m[8]}\\[(\\d+)\\]`).exec(g.data)[1];
            return { name: m[1], strip: [+m[2], +m[3]], check: m[4], atlas: [+m[5], +m[6]], count: +m[7], table: m[8], glyphs, declared };
        });
}

test('the page names both games\' HD fonts', () => {
    assert.deepEqual(Object.keys(FONTS), FONT_GAMES.map(g => g.key));
});

for (const g of FONT_GAMES) {
    test(`the page names ${g.game}'s 8 HD fonts in the engine's order, named by their content`, () => {
        const count = +/#define JKGUIHDFONT_NUM_FONTS \((\d+)\)/.exec(readFileSync(new URL('../../../src/Gui/jkGUIHdFont.h', import.meta.url), 'utf8'))[1];
        assert.equal(count, FONT_NAMES.length);
        assert.equal(FONTS[g.key].length, FONT_NAMES.length);
        FONTS[g.key].forEach((url, i) => {
            const m = new RegExp(`^rooms/hdfont-${g.key}-([a-z0-9]+)\\.([0-9a-f]{8})\\.webp$`).exec(url);
            assert.ok(m, url);
            assert.equal(m[1], FONT_NAMES[i]);
            const file = new URL('../' + url, import.meta.url);
            assert.ok(existsSync(file), url + ' is there');
            assert.equal(createHash('sha256').update(readFileSync(file)).digest('hex').slice(0, 8), m[2], url + "'s name matches its content");
        });
    });

    test(`each of ${g.game}'s HD fonts is 4 times its strip, its letters in order, each inside the atlas the page names`, () => {
        const fonts = fontInfo(g);
        assert.deepEqual(fonts.map(f => f.name), FONT_NAMES);
        fonts.forEach((f, i) => {
            assert.equal(f.table, f.name);
            assert.equal(f.glyphs.length, f.count, f.name + ': its letters');
            assert.equal(f.declared, f.count);
            const size = webpSize(readFileSync(new URL('../' + FONTS[g.key][i], import.meta.url)));
            assert.deepEqual(size, f.atlas, f.name + ": the atlas's size");
            assert.ok(f.atlas[0] <= 4096, f.name + ': no wider than 4096 (graphics cards)');
            let lastEnd = 0;
            for (const [x, w, ax, ay] of f.glyphs) {
                assert.ok(x >= lastEnd && w > 0 && x + w <= f.strip[0], f.name + ': letters left to right, not overlapping, in the strip');
                lastEnd = x + w;
                assert.ok(ax >= 8 && ay >= 8 && ax + w * 4 + 8 <= f.atlas[0] && ay + f.strip[1] * 4 + 8 <= f.atlas[1], f.name + ': a letter in the atlas, 8 clear pixels round it');
            }
        });
        assert.match(g.data, new RegExp(`#define JKGUIHDFONT_${g.macro}_PALETTE_CHECK \\(0x[0-9a-f]{8}u\\)`));
    });
}

test("each game's fonts are its own: checks, colours and files differ from the other's", () => {
    const [jk, mots] = FONT_GAMES.map(fontInfo);
    jk.forEach((f, i) => assert.notEqual(f.check, mots[i].check, f.name));
    const pal = g => /_PALETTE_CHECK \((0x[0-9a-f]{8})u\)/.exec(g.data)[1];
    assert.notEqual(pal(FONT_GAMES[0]), pal(FONT_GAMES[1]));
    FONTS.jk.forEach(u => assert.ok(!FONTS.mots.includes(u)));
    assert.match(fontc, /jkGuiHdFont_IsMots\(\) \? &jkGuiHdFont_aInfoMots\[font\] : &jkGuiHdFont_aInfoJk\[font\]/);
    assert.match(fontc, /jkGuiHdFont_IsMots\(\) \? JKGUIHDFONT_MOTS_PALETTE_CHECK : JKGUIHDFONT_JK_PALETTE_CHECK/);
    assert.match(std3D, /std3D_wasmHdTexture\(1, i, 0, Main_bMotsCompat \? 1 : 0\)/);
});

test('the fonts are offered only with the page\'s list of 8 for the game', () => {
    const offered = new Function('Module', 'n', 'bMots', cut(fontc, 'EM_JS(int, jkGuiHdFont_wasmOffered, (int n, int bMots), {', '\n});').split('{').slice(1).join('{'));
    for (const bMots of [0, 1]) {
        const key = bMots ? 'mots' : 'jk', other = bMots ? 'jk' : 'mots';
        assert.equal(offered({ jkHdMenus: { pictures: PICTURES, fonts: FONTS } }, 8, bMots), 1, key);
        assert.equal(offered({ jkHdMenus: { pictures: PICTURES } }, 8, bMots), 0);
        assert.equal(offered({ jkHdMenus: { pictures: PICTURES, fonts: { [key]: FONTS[key].slice(1), [other]: FONTS[other] } } }, 8, bMots), 0);
        assert.equal(offered({ jkHdMenus: { pictures: PICTURES, fonts: { [other]: FONTS[other] } } }, 8, bMots), 0, 'only the other game\'s');
        assert.equal(offered({}, 8, bMots), 0);
    }
});

test('a font is fetched only when asked for, with mipmaps and its colours as they are, apart from the pictures', async () => {
    const b = browser();
    assert.equal(b.askFont(6), 0, 'nothing yet');
    assert.deepEqual(b.fetched, [FONTS.mots[6]], 'the one asked for, alone');
    await b.settle();
    const id = b.askFont(6);
    assert.ok(id > 0);
    assert.deepEqual(b.decodeOptions, [{ premultiplyAlpha: 'none' }], 'decoded with its colours not multiplied by its alpha');
    assert.deepEqual(b.gl.mipmaps, [FONTS.mots[6]], 'with mipmaps');
    assert.ok(b.gl.params.some(([p, v]) => p === b.gl.TEXTURE_MIN_FILTER && v === b.gl.LINEAR_MIPMAP_LINEAR));
    for (let i = 0; i < 10; i++) { await b.settle(); b.askFont(6); }
    assert.deepEqual(b.fetched, [FONTS.mots[6]], 'not the rest of the fonts');
    assert.equal(b.ask(0, true, true), 0, 'a picture');
    assert.equal(b.fetched.at(-1), PICTURES['mots-wide'][0], 'comes as before');
    assert.equal(b.askFont(6), id, 'the font stays');
    await b.settle();
    assert.ok(b.ask(0, true, true) > 0);
    assert.deepEqual(b.decodeOptions.at(-1), undefined, 'pictures decoded as before');
    assert.equal(b.gl.mipmaps.length, 1, 'pictures without mipmaps');
    b.Module.jkHdFontTex.free();
    assert.equal(b.GL.textures[id], null, 'turned off');
    assert.equal(b.askFont(9), 0, 'no such font');
});

test("Jedi Knight's fonts come from its own list, and switching games lets the other's go", async () => {
    const b = browser();
    assert.equal(b.askFont(2, true), 0, 'nothing yet');
    assert.deepEqual(b.fetched, [FONTS.jk[2]], "Jedi Knight's med0, alone");
    await b.settle();
    const id = b.askFont(2, true);
    assert.ok(id > 0);
    assert.deepEqual(b.gl.mipmaps, [FONTS.jk[2]], 'with mipmaps');
    assert.equal(b.askFont(2), 0, "Mysteries of the Sith's: not Jedi Knight's");
    assert.equal(b.GL.textures[id], null, "Jedi Knight's let go");
    assert.equal(b.fetched.at(-1), FONTS.mots[2]);
});

test('the box turned off lets the fonts go too, and lost graphics take their textures', () => {
    assert.match(hdc, /Module\.jkHdFontTex && Module\.jkHdFontTex\.free\) Module\.jkHdFontTex\.free\(\);/);
    assert.match(hdc, /jkGuiHdFont_Forget\(\);/);
    assert.match(std3D, /if \(Module\.jkHdFontTex\) Module\.jkHdFontTex\.free\(true\);/);
});

let failed = 0;
for (const t of tests) {
    try {
        await t.fn();
        console.log('ok   ' + t.name);
    } catch (e) {
        failed++;
        console.log('FAIL ' + t.name + '\n     ' + (e && e.stack || e));
    }
}
console.log(failed ? `${failed} of ${tests.length} failed` : `all ${tests.length} passed`);
process.exit(failed ? 1 : 0);
