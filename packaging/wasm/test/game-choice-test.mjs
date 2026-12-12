// Tests for the game cards with game files saved in the browser, in
// packaging/wasm/index.html: the window shows a card for each game,
// the one played last first, so a player with both Jedi Knight and
// Mysteries of the Sith saved starts either with one click (Antonio,
// 2026-12-02: it offered only the game saved last). On the A2 page
// (Antonio's pick, 2026-12-12) every window starts with the cards, in
// place of the folder prompt's words, which are in Help: Host shows both
// games (his ask, the same day), Join and a room the game they ask for. Needs Playwright with
// Chromium, as move-test.mjs does:
// node packaging/wasm/test/game-choice-test.mjs
//
// The page is index.html as it is, served on its own (the engine's files
// aren't there, so the game doesn't start). The saved files are put in the
// browser's store by the test, as the page saves them (gameFileStore), with
// made-up GOBs.

import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { createRequire } from 'node:module';
import assert from 'node:assert/strict';
import { makeGob } from './helpers.mjs';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');

const PORT = 8979, ORIGIN = 'http://127.0.0.1:' + PORT;
const WASM = new URL('../', import.meta.url);
const html = readFileSync(new URL('index.html', WASM), 'utf8');
const server = createServer((req, res) => {
    const path = new URL(req.url, ORIGIN).pathname;
    if (path === '/') {
        res.writeHead(200, { 'Content-Type': 'text/html' });
        return res.end(html);
    }
    // The cards' pictures are the rooms' own.
    if (/^\/rooms\/[\w.-]+$/.test(path)) {
        try {
            const body = readFileSync(new URL(path.slice(1), WASM));
            res.writeHead(200, { 'Content-Type': path.endsWith('.jpg') ? 'image/jpeg' : 'image/webp' });
            return res.end(body);
        } catch (e) {}
    }
    res.writeHead(404, { 'Content-Type': 'text/plain' });
    res.end('not found');
});
await new Promise(resolve => server.listen(PORT, '127.0.0.1', resolve));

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

// Each game's files, as the page keeps them: a made-up GOB for each file
// the game needs, and the 4-byte key.
const gob = text => Array.from(makeGob([{ name: 'misc\\x.txt', bytes: Buffer.from(text) }]));
const FILES = {
    jk1: { folder: 'Star Wars Jedi Knight',
           paths: ['episode/JK1.gob', 'episode/JK1CTF.gob', 'episode/JK1MP.gob', 'resource/Res1hi.gob', 'resource/Res2.gob'] },
    mots: { folder: 'Jedi Knight Mysteries of the Sith',
            paths: ['episode/JKM_KFY.goo', 'episode/JKM_MP.goo', 'episode/JKM_SABER.goo', 'episode/JKM.goo',
                    'resource/Jkmres.goo', 'resource/JKMsndLO.goo'] },
};
const DAY = 86400000;

const browser = await chromium.launch();

// A page with what's given saved: { jk1: { daysAgo, played, missing }, mots: ... }.
// played: days since it was last started, if it has been. missing: one of
// its files has gone from the store.
async function pageWith(saved, device = { viewport: { width: 1280, height: 860 } }) {
    const context = await browser.newContext({ ...device, deviceScaleFactor: 1 });
    const page = await context.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(e.message));
    await page.goto(ORIGIN + '/', { waitUntil: 'load' });
    const entries = {};
    for (const [game, s] of Object.entries(saved)) {
        entries[game] = { ...s, folder: FILES[game].folder,
                          files: FILES[game].paths.map(p => ({ path: p, bytes: gob(p) })).concat([{ path: 'resource/jk_.cd', bytes: [0xC4, 0x32, 0x92, 0x69] }]) };
    }
    await page.evaluate(async entries => {
        const db = await new Promise((resolve, reject) => {
            const r = indexedDB.open('jkdf2mp-game-files', 1);
            r.onupgradeneeded = () => { r.result.createObjectStore('meta', { keyPath: 'game' }); r.result.createObjectStore('data'); };
            r.onsuccess = () => resolve(r.result);
            r.onerror = () => reject(r.error);
        });
        const tx = db.transaction(['meta', 'data'], 'readwrite');
        const played = {};
        for (const [game, e] of Object.entries(entries)) {
            const list = [];
            let bytes = 0;
            e.files.forEach((f, i) => {
                const file = new File([new Uint8Array(f.bytes)], f.path.split('/').pop(), { lastModified: 1000 });
                list.push({ path: f.path, size: file.size, time: file.lastModified });
                bytes += file.size;
                if (!(e.missing && i === 0)) tx.objectStore('data').put({ file }, game + '/' + f.path.toLowerCase());
            });
            // As big as the real ones look, for the sizes on the cards.
            tx.objectStore('meta').put({ game, folder: e.folder, files: list.length, bytes: bytes + (game === 'mots' ? 524288000 : 262144000),
                                         time: Date.now() - e.daysAgo * 86400000, list });
            if (e.played !== undefined) played[game] = Date.now() - e.played * 86400000;
        }
        await new Promise((resolve, reject) => { tx.oncomplete = resolve; tx.onerror = () => reject(tx.error); });
        db.close();
        if (Object.keys(played).length) localStorage.setItem('jkdf2mp-last-played', JSON.stringify(played));
    }, entries);
    await page.reload({ waitUntil: 'load' });
    return { context, page, errors };
}

// The window for either game (openPicker with no game), as Play JKDF2 opened it.
async function openPlay(page) {
    await page.evaluate(() => openPicker(null));
    await page.waitForFunction(() => document.getElementById('picker').open && !document.getElementById('picker').classList.contains('checking'));
}

// What the prompt shows: its title, each card as [game, what it says, its
// button, Last played], and which parts of the folder prompt are in sight.
const shown = page => page.evaluate(() => {
    const p = document.getElementById('picker');
    const seen = e => !!e && !!e.offsetParent;
    return {
        title: document.getElementById('picker-title').textContent,
        cards: Array.from(p.querySelectorAll('.game-card')).filter(seen).map(c => [
            c.dataset.game, c.querySelector('p.fine').textContent,
            c.querySelector('.go .play').textContent, !!c.querySelector('.last'), c.classList.contains('empty')]),
        intro: seen(p.querySelector('.folder-intro')),
        promises: seen(p.querySelector('.promises')),
        chooseFolder: seen(p.querySelector('.actions.picker-intro label.play')),
        playSaved: seen(document.getElementById('play-saved')),
        notNow: seen(p.querySelector('.actions .cancel')),
        more: seen(p.querySelector('.games-more')),
        trust: seen(p.querySelector('.games-trust')),
        save: seen(document.getElementById('save-option')),
        focus: document.activeElement && (document.activeElement.getAttribute('aria-label') || document.activeElement.textContent),
    };
});

const metaOf = (page, game) => page.evaluate(game => new Promise((resolve, reject) => {
    const r = indexedDB.open('jkdf2mp-game-files', 1);
    r.onsuccess = () => {
        const g = r.result.transaction('meta').objectStore('meta').get(game);
        g.onsuccess = () => { resolve(g.result || null); r.result.close(); };
        g.onerror = () => reject(g.error);
    };
}), game);

await test('with nothing saved, both cards ask for their folders, with the save box', async () => {
    const { context, page, errors } = await pageWith({});
    try {
        await openPlay(page);
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards, [['jk1', 'Not saved in this browser yet', 'Choose its folder', false, true],
                                   ['mots', 'Not saved in this browser yet', 'Choose its folder', false, true]]);
        assert.equal(s.intro || s.promises || s.chooseFolder || s.notNow, false, "the folder prompt's words are in Help");
        assert.equal(s.more || s.trust || s.playSaved, false);
        assert.equal(s.save, true);
        assert.equal(s.focus, 'Choose your Jedi Knight folder');
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

await test('with both saved, a card for each, the one saved last first until one has been played', async () => {
    const { context, page, errors } = await pageWith({ jk1: { daysAgo: 1 }, mots: { daysAgo: 4 } });
    try {
        await openPlay(page);
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards.map(c => c[0]), ['jk1', 'mots']);
        assert.match(s.cards[0][1], /^Saved \w+ \d+ · 250 MB$/);
        assert.match(s.cards[1][1], /^Saved \w+ \d+ · 500 MB$/);
        assert.deepEqual(s.cards.map(c => [c[2], c[3], c[4]]), [['Play', false, false], ['Play', false, false]]);
        assert.equal(s.intro || s.promises || s.chooseFolder || s.playSaved, false, 'the folder prompt is put away');
        assert.equal(s.more, true);
        assert.equal(s.notNow || s.trust || s.save, false, 'the close box closes it; nothing to save');
        assert.equal(s.focus, 'Play Jedi Knight');
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

await test('the game played last comes first, marked Last played', async () => {
    const { context, page } = await pageWith({ jk1: { daysAgo: 1, played: 2 }, mots: { daysAgo: 4, played: 0.5 } });
    try {
        await openPlay(page);
        const s = await shown(page);
        assert.deepEqual(s.cards.map(c => [c[0], c[3]]), [['mots', true], ['jk1', false]]);
        assert.equal(s.focus, 'Play Mysteries of the Sith');
    } finally {
        await context.close();
    }
});

for (const [only, other] of [['jk1', 'mots'], ['mots', 'jk1']]) {
    await test('with only ' + only + ' saved, its card plays and the other asks for its folder', async () => {
        const { context, page } = await pageWith({ [only]: { daysAgo: 2 } });
        try {
            await openPlay(page);
            const s = await shown(page);
            assert.equal(s.title, 'Choose your game');
            assert.deepEqual(s.cards.map(c => [c[0], c[2], c[4]]), [[only, 'Play', false], [other, 'Choose its folder', true]]);
            assert.equal(s.cards[1][1], 'Not saved in this browser yet');
            assert.equal(s.cards[0][3], false, 'nothing to say Last played against');
            // Choosing its folder opens the browser's window for a folder.
            const chooser = page.waitForEvent('filechooser', { timeout: 3000 });
            await page.locator('.game-card.empty label').click();
            await chooser;
            assert.equal(await page.locator('#picker-result').textContent(), 'Waiting for the folder you choose...');
        } finally {
            await context.close();
        }
    });
}

await test('Play starts that game from its saved files, and starting notes it was played', async () => {
    const { context, page, errors } = await pageWith({ jk1: { daysAgo: 1 }, mots: { daysAgo: 4 } });
    try {
        await openPlay(page);
        await page.locator('.game-card[data-game=mots] .play').click();
        await page.waitForFunction(() => !document.getElementById('mod-choice').hidden, null, { timeout: 15000 });
        assert.equal(await page.locator('#picker-title').textContent(), 'Ready to play Mysteries of the Sith');
        assert.equal(await page.locator('#saved-games').isVisible(), false);
        // The engine isn't here, so the game itself doesn't come up.
        await page.locator('#mod-choice .actions .play').click();
        await page.waitForFunction(() => localStorage.getItem('jkdf2mp-last-played'), null, { timeout: 15000 });
        const played = await page.evaluate(() => JSON.parse(localStorage.getItem('jkdf2mp-last-played')));
        assert.ok(Math.abs(played.mots - Date.now()) < 60000, JSON.stringify(played));
        assert.equal(played.jk1, undefined);
        assert.deepEqual(errors.filter(e => !/openjkdf2|engine|wasm/i.test(e)), []);
    } finally {
        await context.close();
    }
});

await test('Remove takes one game off, and with none left both cards ask for their folders', async () => {
    const { context, page } = await pageWith({ jk1: { daysAgo: 1 }, mots: { daysAgo: 4 } });
    try {
        await openPlay(page);
        await page.locator('.game-card[data-game=jk1] .text-button').click();
        let s = await shown(page);
        assert.deepEqual(s.cards.map(c => [c[0], c[2]]), [['mots', 'Play'], ['jk1', 'Choose its folder']]);
        assert.equal(s.focus, 'Play Mysteries of the Sith');
        await page.waitForFunction(() => new Promise(resolve => {
            const r = indexedDB.open('jkdf2mp-game-files', 1);
            r.onsuccess = () => { const g = r.result.transaction('meta').objectStore('meta').get('jk1'); g.onsuccess = () => { resolve(!g.result); r.result.close(); }; };
        }));
        assert.ok(await metaOf(page, 'mots'));
        await page.locator('.game-card[data-game=mots] .text-button').click();
        s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards.map(c => [c[0], c[2], c[4]]), [['jk1', 'Choose its folder', true], ['mots', 'Choose its folder', true]]);
        assert.equal(s.save, true);
        assert.equal(s.focus, 'Choose your Jedi Knight folder');
        // Opened again, the same.
        await page.locator('#picker .close').click();
        await openPlay(page);
        assert.deepEqual((await shown(page)).cards.map(c => c[4]), [true, true]);
    } finally {
        await context.close();
    }
});

await test("files that went missing say so, and the other game's card stays", async () => {
    const { context, page } = await pageWith({ jk1: { daysAgo: 1, missing: true }, mots: { daysAgo: 4 } });
    try {
        await openPlay(page);
        await page.locator('.game-card[data-game=jk1] .play').click();
        await page.waitForFunction(() => document.querySelector('#saved-files.gone') && !document.getElementById('saved-files').hidden);
        await page.waitForFunction(() => document.querySelectorAll('.game-card').length === 2 &&
                                         document.querySelector('.game-card[data-game=jk1]').classList.contains('empty'));
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards.map(c => [c[0], c[2]]), [['mots', 'Play'], ['jk1', 'Choose its folder']]);
        assert.match(await page.locator('#saved-files').textContent(), /Jedi Knight files saved in this browser couldn't be found/);
    } finally {
        await context.close();
    }
});

await test('a room still starts its own game straight away', async () => {
    const { context, page } = await pageWith({ jk1: { daysAgo: 1 }, mots: { daysAgo: 4 } });
    try {
        await page.locator('[data-opens-room="sith-asteroid"]').first().click();
        await page.locator('#room [data-act="host"]').click();
        await page.waitForFunction(() => !document.getElementById('mod-choice').hidden ||
                                         /Starting/.test(document.getElementById('picker-title').textContent), null, { timeout: 15000 });
        assert.equal(await page.locator('#saved-games').isVisible(), false);
        assert.match(await page.locator('#picker-title').textContent(), /Mysteries of the Sith/);
    } finally {
        await context.close();
    }
});

await test("the A2 page's Join, with no game's files saved: Jedi Knight's card alone, and its folder", async () => {
    const { context, page, errors } = await pageWith({});
    try {
        await page.locator('[data-a2-join]').click();
        await page.waitForFunction(() => document.getElementById('picker').open && !document.getElementById('picker').classList.contains('checking'));
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards, [['jk1', 'Not saved in this browser yet', 'Choose its folder', false, true]]);
        assert.equal(s.save, true);
        const chooser = page.waitForEvent('filechooser', { timeout: 3000 });
        await page.locator('.game-card label.play').click();
        await chooser;
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

await test("the A2 page's Join, with one game's files saved: straight to that game's start window", async () => {
    const { context, page, errors } = await pageWith({ mots: { daysAgo: 3 } });
    try {
        await page.locator('[data-a2-join]').click();
        await page.waitForFunction(() => !document.getElementById('mod-choice').hidden, null, { timeout: 15000 });
        assert.match(await page.locator('#picker-title').textContent(), /Mysteries of the Sith/);
        assert.equal(await page.evaluate(() => pickerWant.lobbyRoom), 'sith-asteroid');
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

// Host shows both games' cards, as Play JKDF2 did on the old page
// (Antonio, 2026-12-12: "when someone taps on "Host a game", they can
// choose"); the card's game is hosted in that game's room.
await test("the A2 page's Host, with both saved: both cards, the one played last first; its Play hosts that game", async () => {
    const { context, page, errors } = await pageWith({ jk1: { daysAgo: 1, played: 3 }, mots: { daysAgo: 4, played: 1 } });
    try {
        await page.locator('[data-a2-host]').click();
        await page.waitForFunction(() => document.getElementById('picker').open && !document.getElementById('picker').classList.contains('checking') &&
                                         document.querySelectorAll('.game-card').length === 2);
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        assert.deepEqual(s.cards.map(c => [c[0], c[2], c[3]]), [['mots', 'Play', true], ['jk1', 'Play', false]]);
        await page.locator('.game-card[data-game=mots] .play').click();
        await page.waitForFunction(() => !document.getElementById('mod-choice').hidden, null, { timeout: 15000 });
        assert.match(await page.locator('#picker-title').textContent(), /Mysteries of the Sith/);
        assert.deepEqual(await page.evaluate(() => [pickerWant.game, pickerWant.lobbyRoom]), ['mots', 'sith-asteroid']);
        assert.equal(await page.locator('#saved-games').isVisible(), false);
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

await test("the A2 page's Host, with one game saved: the other's card asks for its folder, for a game in its room", async () => {
    const { context, page, errors } = await pageWith({ mots: { daysAgo: 3 } });
    try {
        await page.locator('[data-a2-host]').click();
        await page.waitForFunction(() => document.getElementById('picker').open && !document.getElementById('picker').classList.contains('checking') &&
                                         document.querySelectorAll('.game-card').length === 2);
        const s = await shown(page);
        assert.equal(s.title, 'Choose your game');
        const byGame = Object.fromEntries(s.cards.map(c => [c[0], [c[2], c[4]]]));
        assert.deepEqual(byGame, { mots: ['Play', false], jk1: ['Choose its folder', true] });
        const chooser = page.waitForEvent('filechooser', { timeout: 3000 });
        await page.locator('.game-card[data-game=jk1] label.play').click();
        await chooser;
        assert.deepEqual(await page.evaluate(() => [pickerWant.game, pickerWant.lobbyRoom]), ['jk1', 'nar-shaddaa']);
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

for (const [name, device] of [['an upright Android phone', devices['Pixel 7']], ['an iPhone', devices['iPhone 13']]]) {
    await test(name + ': both cards and their Play buttons fit the screen as the prompt opens', async () => {
        const { context, page } = await pageWith({ jk1: { daysAgo: 1 }, mots: { daysAgo: 4 } }, device);
        try {
            await openPlay(page);
            await page.waitForFunction(() => document.getElementById('picker').open && !document.getElementById('picker').classList.contains('checking'));
            const l = await page.evaluate(() => {
                const body = document.querySelector('#picker .body').getBoundingClientRect();
                return { body: { top: body.top, bottom: body.bottom },
                         plays: Array.from(document.querySelectorAll('.game-card .play')).map(b => {
                             const r = b.getBoundingClientRect();
                             return { top: r.top, bottom: r.bottom, left: r.left, right: r.right };
                         }),
                         stacked: getComputedStyle(document.querySelector('.game-cards')).gridTemplateColumns.split(' ').length === 1,
                         pageWide: document.documentElement.scrollWidth <= innerWidth };
            });
            assert.equal(l.plays.length, 2);
            for (const b of l.plays) assert.ok(b.top >= l.body.top && b.bottom <= l.body.bottom, 'in sight: ' + JSON.stringify(l));
            assert.equal(l.stacked, true, 'one card under the other');
            assert.equal(l.pageWide, true);
        } finally {
            await context.close();
        }
    });
}

await browser.close();
server.close();
console.log(passed + ' passed, ' + failed + ' failed');
process.exit(failed ? 1 : 0);
