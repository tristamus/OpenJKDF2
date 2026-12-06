// Nothing the page puts over a match being watched may cover the game's own
// text (index.html, "Where the game writes over its own picture"; Antonio,
// 2026-12-06: the box's "Free camera" label sat on a player's chat line).
// The game writes its messages across the top, its gauges in the two bottom
// corners and its scoreboard in a column in the middle. This checks:
//
//  1. that the page's map of those (gameZones and its GAME_* numbers) is the
//     engine's (src/Main/jkDev.c, jkHud.c, jkMain.c, src/Win95/Window.c,
//     src/World/jkPlayer.c), and matches what the game drew on beta;
//  2. every layout the page has for watching, in a real browser at several
//     sizes: the viewing page's box, full screen, Hide all, the room
//     window's preview, the box's own notes, and a phone's touch controls.
//     Every element the page shows over the picture that draws something
//     (text, a background, a border, a picture) must stay off the game's
//     text, unless it says why it may not (data-over-game-text: a window the
//     viewer opens, the phone's buttons, which fade).
//
// A new label over the match fails here until it sits where the game writes
// nothing (or outside the picture). Needs Playwright with Chromium, as
// move-test.mjs does:
//
//   node packaging/wasm/test/game-text-test.mjs
//
// The page is index.html with the lobby's mock-up (lobby-mock.js); the
// box's frame is a stand-in that says it plays the match, as the box's page
// does (jkWatchBoxSays), since the engine's files aren't served here.

import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { createRequire } from 'node:module';
import assert from 'node:assert/strict';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');

const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const mock = readFileSync(new URL('./lobby-mock.js', import.meta.url), 'utf8');
const src = p => readFileSync(new URL('../../../src/' + p, import.meta.url), 'utf8');

let passed = 0, failed = 0;
async function test(name, fn) {
    try {
        await fn();
        passed++;
        console.log('ok   ' + name);
    } catch (err) {
        failed++;
        console.log('FAIL ' + name);
        console.log(err);
    }
}

// ---- 1. The page's map, against the engine's sources.
const consts = (() => {
    const m = /var GAME_HUD_SCALE = (\d+), GAME_LINE = (\d+), GAME_LINES = (\d+), GAME_GAUGE = (\d+), GAME_SCORES = \[(\d+), (\d+), (\d+)\];/.exec(html);
    assert.ok(m, 'index.html has its GAME_* numbers on one line');
    return { hud: +m[1], line: +m[2], lines: +m[3], gauge: +m[4], scores: [+m[5], +m[6], +m[7]] };
})();
const gameZones = new Function('GAME_HUD_SCALE', 'GAME_LINE', 'GAME_LINES', 'GAME_GAUGE', 'GAME_SCORES',
    html.substring(html.indexOf('      function gameZones(w, h) {'), html.indexOf('      // Tells host (the viewing page')) +
    '\nreturn gameZones;')(consts.hud, consts.line, consts.lines, consts.gauge, consts.scores);

await test("the page's map of the game's text is the engine's", () => {
    const dev = src('Main/jkDev.c'), hud = src('Main/jkHud.c'), main = src('Main/jkMain.c');
    const win = src('Win95/Window.c'), player = src('World/jkPlayer.c');
    // hud_scale, as the game starts with it.
    const scale = /sithCvar_RegisterFlex\("hud_scale",\s*([0-9.]+)/.exec(player);
    assert.ok(scale, 'jkPlayer.c registers hud_scale');
    assert.equal(consts.hud, Number(scale[1]), 'GAME_HUD_SCALE is hud_scale');
    // The messages: from 4 down, 5 of them (jkDev_BlitLogToScreenGPU); one
    // more line for one that wraps.
    const blit = dev.substring(dev.indexOf('void jkDev_BlitLogToScreenGPU()'), dev.indexOf('void jkDev_PrintfLog()'));
    assert.match(blit, /v1 = 4;/, 'the messages start 4 down');
    assert.match(blit, /for \(int i = 0; i < 5; i\+\+\)/, 'at most 5 messages');
    assert.ok(consts.lines >= 6, 'GAME_LINES leaves a line for a message on two');
    // The scoreboard: 110 left of the middle, 60 down, 240 wide.
    assert.match(hud, /jkHud_rectViewScores\.x = \(int32_t\)\(Video_modeStruct\.aViewSizes\[Video_modeStruct\.viewSizeIdx\]\.xMax - -0\.5\) - HUD_SCALED\((\d+)\);/);
    assert.equal(consts.scores[0], Number(/xMax - -0\.5\) - HUD_SCALED\((\d+)\)/.exec(hud)[1]));
    assert.equal(consts.scores[2], Number(/jkHud_rectViewScores\.y = HUD_SCALED\((\d+)\);/.exec(hud)[1]));
    assert.equal(consts.scores[0] + consts.scores[1], Number(/jkHud_rectViewScores\.width = HUD_SCALED\((\d+)\);/.exec(hud)[1]));
    // The gauges, at the bottom corners (their bitmaps' size isn't in the
    // sources: 58 to 62 at hud_scale 1, measured below).
    assert.match(hud, /jkHud_leftBlitY = Video_format\.height - HUD_SCALED\(\(\*jkHud_pStatusLeftBm->mipSurfaces\)->format\.height\);/);
    assert.match(hud, /jkHud_rightBlitX = Video_format\.width - HUD_SCALED\(v6->format\.width\);/);
    // The frame the HUD is laid out in: no taller than 960, no smaller than
    // 640 x 480, the window's shape kept.
    const fix = main.substring(main.indexOf('void jkMain_FixRes()'));
    assert.match(fix, /newH = 480\*2;/);
    assert.match(fix, /if \(newW < 640\)\s*newW = 640;/);
    assert.match(fix, /if \(newH < 480\)\s*newH = 480;/);
    assert.match(win, /if \(w < 640 && 640\.0 \/ w > k\)\s*k = 640\.0 \/ w;\s*if \(h < 480 && 480\.0 \/ h > k\)\s*k = 480\.0 \/ h;/);
    assert.match(html, /if \(lh > 960\) \{/);
});

await test('the map holds what the game drew on beta (kit 268, 2026-12-06)', () => {
    // The box's game at 1366 x 768 (Bespin demo): five messages down to 112,
    // the gauges 116 x 120 (left) and 124 x 118 (right), the scoreboard's
    // first letters at 483 and 130 ("Watching: 1" at x 483, "Player
    // Scores" at y 130), its right edge at 943 by the engine's sums.
    const z = gameZones(1366, 768);
    assert.ok(z.top >= 112 + 8, 'messages: ' + z.top);
    assert.ok(z.gauge >= 124 + 4, 'gauges: ' + z.gauge);
    assert.ok(z.scoresL <= 463, 'scoreboard left: ' + z.scoresL);
    assert.ok(z.scoresR >= 943, 'scoreboard right: ' + z.scoresR);
    assert.ok(z.scoresTop <= 120, 'scoreboard top: ' + z.scoresTop);
    // Taller than 960: the frame is 960 tall, stretched.
    const big = gameZones(1920, 1080);
    assert.ok(Math.abs(big.top / 1080 - gameZones(1706.67, 960).top / 960) < 1e-6);
    // A phone held sideways (844 x 390): the frame is 640 x 480 at least,
    // the window's shape kept (1039 x 480), so everything is bigger for its size.
    const phone = gameZones(844, 390);
    assert.ok(Math.abs(phone.top - gameZones(1038.77, 480).top * 390 / 480) < 0.01);
});

// ---- 2. The page's layouts.
const PORT = 8986, ORIGIN = 'http://127.0.0.1:' + PORT;
const page = html.replace('<script>', '<script src="/lobby-mock.js"></script>\n    <script>');
const server = createServer((req, res) => {
    const path = new URL(req.url, ORIGIN).pathname;
    const body = path === '/' ? page : path === '/lobby-mock.js' ? mock : null;
    res.writeHead(body ? 200 : 404, { 'Content-Type': path.endsWith('.js') ? 'text/javascript' : 'text/html' });
    res.end(body || 'not found');
});
await new Promise(resolve => server.listen(PORT, '127.0.0.1', resolve));
const browser = await chromium.launch();

// The box's page, stood in for: once loaded, it says it plays the match,
// and who it follows, as the box's page does (embedSays). Its picture is
// black. The rest of index.html doesn't load in it.
function boxStandIn() {
    if (!/^#watch-[0-9]+-embed$/.test(location.hash) || window.parent === window) return;
    window.stop();
    window.jkWatchKeys = () => null;
    const say = (state, text) => window.parent.jkWatchBoxSays(window, state, text || '');
    setTimeout(() => {
        if (document.documentElement) document.documentElement.style.background = '#000';
        say('live');
        say('follow', 'Following Kyle_Katarn_the_Jedi_Knight_of_the_Republic');
    }, 50);
}

// What the page draws over a picture at rect pic (CSS pixels in the page),
// the game's window being gw x gh: every element under the roots that's
// shown and draws something, with where it is, and the game's text there.
async function overlaps(p, roots, picSel, gameSize) {
    return p.evaluate(({ roots, picSel, gameSize, consts, zonesCode }) => {
        const gameZones = new Function('GAME_HUD_SCALE', 'GAME_LINE', 'GAME_LINES', 'GAME_GAUGE', 'GAME_SCORES',
                                       zonesCode + '\nreturn gameZones;')(consts.hud, consts.line, consts.lines, consts.gauge, consts.scores);
        const pic = picSel === 'window' ? { left: 0, top: 0, width: innerWidth, height: innerHeight } :
                    document.querySelector(picSel).getBoundingClientRect();
        const [gw, gh] = gameSize === 'window' ? [innerWidth, innerHeight] : gameSize;
        const s = pic.width / gw;
        const z = gameZones(gw, gh);
        // Without the few pixels gameZones keeps to spare.
        const spare = z.spare;
        const zones = [
            ['the game\'s messages', pic.left, pic.top, pic.width, (z.top - spare) * s],
            ['the game\'s left gauge', pic.left, pic.top + pic.height - (z.gauge - spare) * s, (z.gauge - spare) * s, (z.gauge - spare) * s],
            ['the game\'s right gauge', pic.left + pic.width - (z.gauge - spare) * s, pic.top + pic.height - (z.gauge - spare) * s, (z.gauge - spare) * s, (z.gauge - spare) * s],
            ['the game\'s scoreboard', pic.left + (z.scoresL + spare) * s, pic.top + (z.scoresTop + spare) * s,
             (z.scoresR - z.scoresL - 2 * spare) * s, pic.height - (z.scoresTop + spare) * s - (z.gauge - spare) * s],
        ];
        function draws(e) {
            const cs = getComputedStyle(e);
            if (/^(svg|img|canvas|button|input|textarea|select)$/i.test(e.tagName)) return true;
            if (cs.backgroundColor !== 'rgba(0, 0, 0, 0)' && cs.backgroundColor !== 'transparent') return true;
            if (cs.backgroundImage !== 'none') return true;
            if (['Top', 'Right', 'Bottom', 'Left'].some(k => parseFloat(cs['border' + k + 'Width']) > 0 && cs['border' + k + 'Style'] !== 'none')) return true;
            return Array.prototype.some.call(e.childNodes, n => n.nodeType === 3 && n.textContent.trim());
        }
        function shown(e) {
            for (let x = e; x && x.nodeType === 1; x = x.parentElement) {
                const cs = getComputedStyle(x);
                if (cs.display === 'none' || cs.visibility === 'hidden') return false;
            }
            return true;
        }
        const out = [], seen = [];
        for (const sel of roots) {
            for (const root of document.querySelectorAll(sel)) {
                for (const e of [root, ...root.querySelectorAll('*')]) {
                    if (e.tagName === 'IFRAME' || e.closest('iframe') || e.id === 'canvas' || e.classList.contains('emscripten_border')) continue;
                    if (e.closest('[data-over-game-text]')) continue;
                    // The picture's own element (the level's picture, black once the game plays).
                    if (e.classList.contains('watch-view') || e.classList.contains('watch-screen')) continue;
                    if (!shown(e) || !draws(e)) continue;
                    // Where it shows: cut to what clips it.
                    const b = e.getBoundingClientRect();
                    const r = { left: Math.max(b.left, 0), top: Math.max(b.top, 0), right: Math.min(b.right, innerWidth), bottom: Math.min(b.bottom, innerHeight) };
                    for (let x = e.parentElement; x && root.contains(x); x = x.parentElement) {
                        const cs = getComputedStyle(x);
                        if (cs.overflowX === 'visible' && cs.overflowY === 'visible') continue;
                        const c = x.getBoundingClientRect();
                        r.left = Math.max(r.left, c.left); r.top = Math.max(r.top, c.top);
                        r.right = Math.min(r.right, c.right); r.bottom = Math.min(r.bottom, c.bottom);
                    }
                    r.width = r.right - r.left;
                    r.height = r.bottom - r.top;
                    if (r.width < 1 || r.height < 1) continue;
                    const cls = String(e.getAttribute('class') || '').trim();
                    seen.push(cls || e.tagName);
                    for (const [what, x, y, w, h] of zones) {
                        const ix = Math.min(r.right, x + w) - Math.max(r.left, x);
                        const iy = Math.min(r.bottom, y + h) - Math.max(r.top, y);
                        if (ix > 0.5 && iy > 0.5) {
                            out.push((cls ? '.' + cls.replace(/\s+/g, '.') : e.tagName) +
                                     ' "' + (e.textContent || '').trim().substring(0, 40) + '" covers ' + what +
                                     ' (' + [r.left, r.top, r.width, r.height].map(Math.round).join(', ') + ')');
                        }
                    }
                }
            }
        }
        return { out, seen };
    }, { roots, picSel, gameSize, consts, zonesCode: html.substring(html.indexOf('      function gameZones(w, h) {'), html.indexOf('      // Tells host (the viewing page')) });
}

async function viewingPage(size) {
    const ctx = await browser.newContext({ viewport: size, deviceScaleFactor: 1, screen: size });
    await ctx.addInitScript(boxStandIn);
    const p = await ctx.newPage();
    const errors = [];
    p.on('pageerror', e => errors.push(String(e)));
    await p.goto(ORIGIN + '/#watch-41');
    // The mock-up doesn't play matches in the box: here it does.
    await p.waitForFunction(() => typeof boxCan === 'function' && document.getElementById('watch').open);
    await p.evaluate(() => { boxCan = () => true; window.jkLobbyMockBox = true; renderWatch(); });
    await p.waitForFunction(() => document.getElementById('watch-screen').classList.contains('box-live'), null, { timeout: 5000 });
    // The Controls, over the match as they are the first time.
    await p.evaluate(() => { if (!watchKeysOn) watchKeysToggle(); else renderWatch(); });
    await p.waitForTimeout(100);
    return { p, ctx, errors };
}
const frameSize = p => p.evaluate(() => { const f = document.querySelector('#watch-screen iframe'); return [parseFloat(f.style.width), parseFloat(f.style.height)]; });

const SIZES = [
    { width: 1366, height: 768 }, { width: 1920, height: 1080 }, { width: 1280, height: 800 },
    { width: 1024, height: 768 }, { width: 860, height: 1000 }, { width: 2560, height: 1080 },
];
for (const size of SIZES) {
    await test(`the viewing page's box at ${size.width} x ${size.height}: nothing over the game's text`, async () => {
        const { p, ctx, errors } = await viewingPage(size);
        try {
            const r = await overlaps(p, ['#watch-screen'], '#watch-screen iframe', await frameSize(p));
            assert.deepEqual(r.out, []);
            assert.ok(r.seen.some(c => /watch-follow/.test(c)), 'who the box follows shows: ' + r.seen.join(' | '));
            // The Controls, unless the picture's sides are too narrow for them.
            const narrow = await p.evaluate(() => document.getElementById('watch-screen').classList.contains('side-narrow'));
            assert.ok(r.seen.some(c => /watch-keys/.test(c)) || narrow, 'the Controls show: ' + r.seen.join(' | '));
            // The label of who it follows: at the bottom, between the gauges.
            const label = await p.evaluate(() => {
                const l = document.querySelector('#watch .watch-follow').getBoundingClientRect();
                const f = document.querySelector('#watch-screen iframe').getBoundingClientRect();
                return { l: l.left - f.left, r: f.right - l.right, b: f.bottom - l.bottom };
            });
            assert.ok(label.b >= 0 && label.b < 20, 'at the bottom: ' + JSON.stringify(label));
            assert.ok(Math.abs(label.l - label.r) < 2, 'in the middle: ' + JSON.stringify(label));
            assert.deepEqual(errors, []);
        } finally {
            await ctx.close();
        }
    });
    await test(`full screen at ${size.width} x ${size.height}: the bar above the picture, the rest off the game's text`, async () => {
        const { p, ctx, errors } = await viewingPage(size);
        try {
            await p.evaluate(() => document.getElementById('watch-screen').requestFullscreen());
            await p.waitForFunction(() => document.getElementById('watch-screen').classList.contains('full'));
            await p.waitForTimeout(150);
            const gs = await frameSize(p);
            const r = await overlaps(p, ['#watch-screen'], '#watch-screen iframe', gs);
            assert.deepEqual(r.out, []);
            for (const c of ['hud-title', 'hud-follow'])
                assert.ok(r.seen.some(x => x.includes(c)), c + ' shows: ' + r.seen.join(' | '));
            // The bar is above the picture, not over it.
            const gap = await p.evaluate(() => document.querySelector('#watch-screen iframe').getBoundingClientRect().top -
                                               document.querySelector('.hud-top').getBoundingClientRect().bottom);
            assert.ok(gap >= 0, 'bar above the picture by ' + gap);
            // Hide all: the picture gets the screen, the way back keeps off its text.
            await p.keyboard.press('u');
            await p.waitForTimeout(150);
            assert.ok(await p.evaluate(() => document.getElementById('watch-screen').classList.contains('bare')));
            const top = await p.evaluate(() => document.querySelector('#watch-screen iframe').getBoundingClientRect().top);
            assert.ok(Math.abs(top - Math.max(0, (size.height - gs[1] * Math.min(size.width / gs[0], size.height / gs[1])) / 2)) < 1, 'picture top ' + top);
            const bare = await overlaps(p, ['#watch-screen'], '#watch-screen iframe', gs);
            assert.deepEqual(bare.out, []);
            assert.ok(bare.seen.some(x => x.includes('hud-bare-hint')), 'the way back shows');
            assert.deepEqual(errors, []);
        } finally {
            await ctx.close();
        }
    });
}

await test("the room window's preview: no badges over the match", async () => {
    const size = { width: 1366, height: 768 };
    const ctx = await browser.newContext({ viewport: size, deviceScaleFactor: 1, screen: size });
    await ctx.addInitScript(boxStandIn);
    const p = await ctx.newPage();
    try {
        await p.goto(ORIGIN + '/#watch-41');
        await p.waitForFunction(() => typeof boxCan === 'function' && document.getElementById('watch').open);
        await p.evaluate(() => { boxCan = () => true; watchDlg.close(); renderRoom(); });
        await p.waitForFunction(() => { const s = document.querySelector('.pv-screen'); return s && s.classList.contains('box-live'); }, null, { timeout: 5000 });
        const r = await overlaps(p, ['.pv-screen'], '.pv-screen iframe', await p.evaluate(() => {
            const f = document.querySelector('.pv-screen iframe');
            return [parseFloat(f.style.width), parseFloat(f.style.height)];
        }));
        assert.deepEqual(r.out, []);
    } finally {
        await ctx.close();
    }
});

await test("what the box's game says sits between its gauges", async () => {
    // The box's page as it is, without a lobby page around it: its note.
    for (const size of [{ width: 1366, height: 768 }, { width: 1920, height: 1080 }, { width: 1024, height: 768 }]) {
        const ctx = await browser.newContext({ viewport: size, deviceScaleFactor: 1 });
        const p = await ctx.newPage();
        try {
            await p.goto(ORIGIN + '/#watch-41-embed');
            await p.waitForFunction(() => typeof Module === 'object' && typeof Module.jkViewNotice === 'function');
            await p.evaluate(() => { embedZoom(); Module.jkViewNotice('Catching up with the match. A long note that keeps going and going to fill the width of the box.'); });
            const r = await overlaps(p, ['#view-note'], 'window', 'window');
            assert.deepEqual(r.out, [], JSON.stringify(size));
            assert.ok(r.seen.length, 'the note shows');
        } finally {
            await ctx.close();
        }
    }
});

const PHONES = {
    'a phone held sideways': { ...devices['Pixel 7'], viewport: { width: 844, height: 390 } },
    'a Galaxy Z Flip 7 held sideways': { ...devices['Pixel 7'], viewport: { width: 915, height: 340 } },
    'a small phone held sideways': { ...devices['Pixel 7'], viewport: { width: 740, height: 360 } },
    'a tablet held sideways': { ...devices['Pixel 7'], viewport: { width: 1180, height: 820 } },
};
for (const [name, dev] of Object.entries(PHONES)) {
    await test(`${name}: the touch controls' labels and notes keep off the game's text`, async () => {
        const ctx = await browser.newContext(dev);
        const p = await ctx.newPage();
        const errors = [];
        p.on('pageerror', e => errors.push(String(e)));
        try {
            await p.goto(ORIGIN + '/');
            await p.waitForFunction(() => typeof touchWatchUpdate === 'function');
            // The game watching a match, live, as touchWatchWanted wants it.
            await p.evaluate(() => {
                pickerWant = { watch: 41 };
                Module._sithControl_WebTouchOn = () => {};
                Module.jkView = { phase: 'live' };
                document.getElementById('zone').hidden = true;
                document.querySelectorAll('dialog[open]').forEach(d => d.close());
                try { localStorage.removeItem(TOUCH_HINTS_KEY); } catch (e) {}
                touchWatchUpdate();
                touchWatch.root.querySelector('.tw-name').textContent = 'Following Kyle_Katarn_of_the_Republic';
                touchWatch.root.querySelector('.tw-sub').textContent = '1 of 6 players';
            });
            assert.ok(await p.evaluate(() => !touchWatch.root.hidden && !touchWatch.hint.hidden), 'the controls and the hint show');
            const r = await overlaps(p, ['.touch-watch', '#view-note'], 'window', 'window');
            assert.deepEqual(r.out, []);
            for (const c of ['tw-pill', 'tw-hint'])
                assert.ok(r.seen.some(x => x.includes(c)), c + ' shows: ' + r.seen.join(' | '));
            // What the game says: where the hint was, in its place.
            await p.evaluate(() => Module.jkViewNotice("This server doesn't pass spectators' messages to its players yet."));
            assert.ok(await p.evaluate(() => touchWatch.hint.hidden), 'the hint gives way');
            const said = await overlaps(p, ['.touch-watch', '#view-note'], 'window', 'window');
            assert.deepEqual(said.out, []);
            assert.ok(said.seen.some(x => x.includes('view-note')), 'the note shows');
            // The note and the pill don't cover each other.
            const apart = await p.evaluate(() => {
                const a = document.getElementById('view-note').getBoundingClientRect();
                const b = touchWatch.root.querySelector('.tw-pill').getBoundingClientRect();
                return a.bottom <= b.top || b.bottom <= a.top;
            });
            assert.ok(apart, 'the note is above the pill');
            // The "running slowly" note covers neither the game's notes nor the
            // controls' buttons (beta, 2026-12-06: it sat on the note), and
            // stays under the game's messages.
            const slow = await p.evaluate(() => {
                showSlowNote(6, ['<b>Graphics acceleration is off</b>, so your browser draws the game on the processor. ' +
                                 'Turn it on in the browser\'s settings, restart the browser and come back.']);
                const notes = document.querySelectorAll('body > .slow-note');
                const n = notes[notes.length - 1].getBoundingClientRect();
                const top = parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--game-top'));
                const gauge = parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--game-gauge'));
                const hit = [];
                for (const e of [document.getElementById('view-note'), ...touchWatch.root.querySelectorAll('.tw-b, .tw-pill')]) {
                    const r = e.getBoundingClientRect();
                    if (!r.width || !r.height || getComputedStyle(e).visibility === 'hidden') continue;
                    if (r.left < n.right && n.left < r.right && r.top < n.bottom && n.top < r.bottom)
                        hit.push((e.id || e.className) + ' ' + [r.left, r.top, r.right, r.bottom].map(Math.round));
                }
                if (n.top < top) hit.push('the game\'s messages: note top ' + Math.round(n.top) + ' < ' + Math.round(top));
                if (n.bottom > innerHeight - gauge && (n.left < gauge || n.right > innerWidth - gauge))
                    hit.push('a gauge: note bottom ' + Math.round(n.bottom));
                return hit;
            });
            assert.deepEqual(slow, []);
            // With the messages open: the pill between their window and the right gauge.
            await p.evaluate(() => touchWatch.root.classList.add('tw-logging'));
            const logging = await overlaps(p, ['.touch-watch .tw-pill'], 'window', 'window');
            assert.deepEqual(logging.out, []);
            assert.deepEqual(errors, []);
        } finally {
            await ctx.close();
        }
    });
}

await browser.close();
server.close();
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
