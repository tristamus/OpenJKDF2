// Tests for Remove mods in the start window (Choose your mods), in
// packaging/wasm/index.html: players gather mods they no longer want to see
// there (Antonio, 2026-12-02), so a line at the top switches the window to
// picking mods to take out of this browser, then asks once more. Needs
// Playwright with Chromium, as move-test.mjs does:
// node packaging/wasm/test/remove-mods-test.mjs
//
// The page is index.html as it is, served on its own (the engine's files
// aren't there, so the game doesn't start). The game files saved in the
// browser (gameFileStore), the mods from hosts and the Mod Library's (the
// store mods.js keeps them in) are put there by the test, with made-up
// GOBs, and the page starts from them as Play does (startSaved). Choosing
// the folder again is onFolderPicked with made-up files. The Mod Library's
// maps (maps.js's store) are put there too for the tests of a mod's maps,
// with the library's list served as the site does (INDEX).

import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { createRequire } from 'node:module';
import assert from 'node:assert/strict';
import { makeGob } from './helpers.mjs';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');

const PORT = 8981, ORIGIN = 'http://127.0.0.1:' + PORT;
const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
// The Mod Library's list of a game's mods, as the site's Worker serves it
// (/levels/mods/all/<game>.json), or nothing when INDEX.down.
const INDEX = { down: false, asked: 0, mods: {} };
const server = createServer((req, res) => {
    const path = new URL(req.url, ORIGIN).pathname;
    const m = /^\/levels\/mods\/all\/(jk1|mots)\.json$/.exec(path);
    if (m) {
        INDEX.asked++;
        if (INDEX.down) {
            res.writeHead(503, { 'Content-Type': 'text/plain' });
            return res.end('down');
        }
        res.writeHead(200, { 'Content-Type': 'application/json' });
        return res.end(JSON.stringify({ v: 1, game: m[1], mods: INDEX.mods[m[1]] || [] }));
    }
    const body = path === '/' ? html : null;
    res.writeHead(body ? 200 : 404, { 'Content-Type': 'text/html' });
    res.end(body || 'not found');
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

const gob = text => Array.from(makeGob([{ name: 'cog\\' + text.replace(/\W/g, '_') + '.cog', bytes: Buffer.from('# ' + text) }]));
const CD = [0xC4, 0x32, 0x92, 0x69];
const GAMES = {
    jk1: { folder: 'Star Wars Jedi Knight',
           paths: ['episode/JK1.gob', 'episode/JK1CTF.gob', 'episode/JK1MP.gob', 'resource/Res1hi.gob', 'resource/Res2.gob'],
           mods: ['mods/SaberX/saberx.gob', 'Old Mod/old.gob', 'Pack/a.gob', 'Pack/b.gob'] },
    mots: { folder: 'Jedi Knight Mysteries of the Sith',
            paths: ['episode/JKM_KFY.goo', 'episode/JKM_MP.goo', 'episode/JKM_SABER.goo', 'episode/JKM.goo',
                    'resource/Jkmres.goo', 'resource/JKMsndLO.goo'],
            mods: ['MotsMod/m.goo'] },
};
// Every file of a game's folder: [path, bytes].
function folderOf(game) {
    const g = GAMES[game];
    return g.paths.concat(g.mods).map(p => [p, gob(p)]).concat([['resource/jk_.cd', CD]]);
}
const packOf = name => Array.from(makeGob([{ name: 'cog/' + name + '.cog', bytes: Buffer.from('# ' + name) }]));
const sha = c => c.repeat(64);
const meta = (game, name, s, used, extra = {}) =>
    ({ key: game + '/' + name.toLowerCase() + '/' + s, game, name, ext: game === 'mots' ? 'goo' : 'gob', sha256: s,
       size: 100, used, ...extra });
// The mods from hosts and the Mod Library: Host One twice (hosted under two
// names), Host Two, and SBX from the Mod Library with Host One's pack.
const STORED = [
    [meta('jk1', 'Host One', sha('a'), 40), packOf('one')],
    [meta('jk1', 'Host One Again', sha('a'), 30), packOf('one')],
    [meta('jk1', 'Host Two', sha('d'), 20), packOf('two')],
    [meta('jk1', 'SBX', sha('a'), 10, { lib: 634, title: 'SBX', kind: 'gameplay' }), packOf('sbx')],
    [meta('mots', 'MotS Host', sha('e'), 50), packOf('mots')],
];

const browser = await chromium.launch();

// A page with both games' files saved, and the mods from hosts and the
// Mod Library.
async function newPage(device = { viewport: { width: 1280, height: 860 } }, stored = STORED, maps = []) {
    const context = await browser.newContext({ ...device, deviceScaleFactor: 1 });
    const page = await context.newPage();
    const errors = [];
    page.on('pageerror', e => errors.push(e.message));
    await page.goto(ORIGIN + '/', { waitUntil: 'load' });
    await page.evaluate(async ({ games, stored, savedMaps }) => {
        function open(name, make) {
            return new Promise((resolve, reject) => {
                const r = indexedDB.open(name, 1);
                r.onupgradeneeded = () => make(r.result);
                r.onsuccess = () => resolve(r.result);
                r.onerror = () => reject(r.error);
            });
        }
        const files = await open('jkdf2mp-game-files', db => {
            db.createObjectStore('meta', { keyPath: 'game' });
            db.createObjectStore('data');
        });
        let tx = files.transaction(['meta', 'data'], 'readwrite');
        for (const [game, g] of Object.entries(games)) {
            const list = [];
            let bytes = 0;
            for (const [path, data] of g.files) {
                const file = new File([new Uint8Array(data)], path.split('/').pop(), { lastModified: 1000 });
                list.push({ path, size: file.size, time: file.lastModified });
                bytes += file.size;
                tx.objectStore('data').put({ file }, game + '/' + path.toLowerCase());
            }
            tx.objectStore('meta').put({ game, folder: g.folder, files: list.length, bytes, time: Date.now() - 86400000, list });
        }
        await new Promise((resolve, reject) => { tx.oncomplete = resolve; tx.onerror = () => reject(tx.error); });
        files.close();
        const mods = await open('jkdf2mp-mods', db => {
            db.createObjectStore('meta', { keyPath: 'key' });
            db.createObjectStore('data');
        });
        tx = mods.transaction(['meta', 'data'], 'readwrite');
        for (const [m, bytes] of stored) {
            tx.objectStore('meta').put(m);
            tx.objectStore('data').put(new Blob([new Uint8Array(bytes)]), m.key);
        }
        await new Promise((resolve, reject) => { tx.oncomplete = resolve; tx.onerror = () => reject(tx.error); });
        mods.close();
        if (!savedMaps.length) return;
        const store = await open('jkdf2mp-maps', db => {
            db.createObjectStore('meta', { keyPath: 'key' });
            db.createObjectStore('data');
        });
        tx = store.transaction(['meta', 'data'], 'readwrite');
        for (const [m, bytes] of savedMaps) {
            tx.objectStore('meta').put(m);
            tx.objectStore('data').put(new Blob([new Uint8Array(bytes)]), m.key);
        }
        await new Promise((resolve, reject) => { tx.oncomplete = resolve; tx.onerror = () => reject(tx.error); });
        store.close();
    }, { games: { jk1: { folder: GAMES.jk1.folder, files: folderOf('jk1') }, mots: { folder: GAMES.mots.folder, files: folderOf('mots') } },
         stored, savedMaps: maps });
    await page.reload({ waitUntil: 'load' });
    return { context, page, errors };
}

// Starts the game from its saved files, as its Play button does, up to the
// start window.
async function startSaved(page, game) {
    await closePicker(page);
    await page.evaluate(game => {
        const picker = document.getElementById('picker');
        if (!picker.open) picker.showModal();
        startSaved(game);
    }, game);
    await page.waitForFunction(() => !document.getElementById('mod-choice').hidden, null, { timeout: 15000 });
}

// Chooses the game's folder again: its files, as the browser gives them.
async function chooseFolder(page, game) {
    await closePicker(page);
    await page.evaluate(({ game, folder, files }) => {
        const picker = document.getElementById('picker');
        if (!picker.open) picker.showModal();
        const list = files.map(([path, bytes]) => {
            const f = new File([new Uint8Array(bytes)], path.split('/').pop(), { lastModified: 1000 });
            Object.defineProperty(f, 'webkitRelativePath', { value: folder + '/' + path });
            return f;
        });
        window.pickedAgain = onFolderPicked(list, false, null);
    }, { game, folder: GAMES[game].folder, files: folderOf(game) });
    await page.waitForFunction(() => !document.getElementById('mod-choice').hidden, null, { timeout: 15000 });
}

async function closePicker(page) {
    await page.evaluate(() => { const p = document.getElementById('picker'); if (p.open) p.close(); });
    await page.waitForFunction(() => document.getElementById('mod-choice').hidden);
}

// What the start window shows: its title, each row in sight as
// [list, name, play tick], the line at the top, and the line on removed mods.
const view = page => page.evaluate(() => {
    const mc = document.getElementById('mod-choice');
    const seen = e => !!e && !!e.offsetParent;
    const rows = [];
    for (const [list, sel] of [['folder', '.mod-list'], ['library', '.library-list'], ['saved', '.saved-list']]) {
        for (const l of mc.querySelectorAll(sel + ' label')) {
            if (!seen(l)) continue;
            const play = l.querySelector('input:not(.remove-box)');
            rows.push([list, l.querySelector('b').textContent, play.checked]);
        }
    }
    return {
        title: document.getElementById('picker-title').textContent,
        rows,
        tools: seen(mc.querySelector('.mod-tools')) ? mc.querySelector('.mod-total').textContent : null,
        gone: seen(mc.querySelector('.mods-removed')) ? mc.querySelector('.mods-removed').textContent.trim() : null,
        news: seen(mc.querySelector('.mod-news')) ? mc.querySelector('.mod-news').textContent : null,
        start: seen(mc.querySelector('.actions > .play')),
        removing: document.getElementById('picker').classList.contains('removing'),
    };
});
// The bar at the bottom while removing.
const bar = page => page.evaluate(() => {
    const b = document.querySelector('#mod-choice .remove-bar');
    return { sum: b.querySelector('b').textContent, fine: b.querySelector('.remove-sum .fine').textContent,
             go: b.querySelector('.remove-go').textContent, goOff: b.querySelector('.remove-go').disabled,
             back: b.querySelector('.remove-back').textContent };
});
// A row of the start window, by its mod's name.
const rowOf = (page, name) => page.locator('#mod-choice fieldset label')
    .filter({ has: page.locator('b', { hasText: new RegExp('^' + name.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '$') }) });
const tickToRemove = (page, name) => rowOf(page, name).locator('input.remove-box').check();
// Answers the last check, past the moment in which a click doesn't count.
async function confirm(page) {
    await page.waitForTimeout(700);
    await page.locator('#mod-choice .remove-go').click();
    await page.waitForFunction(() => !document.getElementById('picker').classList.contains('removing'));
}
const savedPaths = (page, game) => page.evaluate(game => new Promise(resolve => {
    const r = indexedDB.open('jkdf2mp-game-files', 1);
    r.onsuccess = () => {
        const tx = r.result.transaction(['meta', 'data']);
        const g = tx.objectStore('meta').get(game);
        const keys = tx.objectStore('data').getAllKeys();
        tx.oncomplete = () => {
            r.result.close();
            resolve({ list: g.result.list.map(e => e.path), files: g.result.files, bytes: g.result.bytes,
                      data: keys.result.filter(k => k.startsWith(game + '/')).sort() });
        };
    };
}), game);
const storedKeys = page => page.evaluate(() => new Promise(resolve => {
    const r = indexedDB.open('jkdf2mp-mods', 1);
    r.onsuccess = () => {
        const tx = r.result.transaction(['meta', 'data']);
        const m = tx.objectStore('meta').getAllKeys(), d = tx.objectStore('data').getAllKeys();
        tx.oncomplete = () => { r.result.close(); resolve({ meta: m.result.slice().sort(), data: d.result.slice().sort() }); };
    };
}));
const local = (page, key) => page.evaluate(key => localStorage.getItem(key), key);
const mapKeys = page => page.evaluate(() => new Promise(resolve => {
    const r = indexedDB.open('jkdf2mp-maps', 1);
    r.onsuccess = () => {
        const tx = r.result.transaction(['meta', 'data']);
        const m = tx.objectStore('meta').getAllKeys(), d = tx.objectStore('data').getAllKeys();
        tx.oncomplete = () => { r.result.close(); resolve({ meta: m.result.slice().sort(), data: d.result.slice().sort() }); };
    };
}));

const { context, page, errors } = await newPage();

await test('the start window says how many mods it lists and how big they are, with Remove mods', async () => {
    await startSaved(page, 'jk1');
    const v = await view(page);
    assert.equal(v.title, 'Choose your mods');
    assert.deepEqual(v.rows, [
        ['folder', 'SaberX', true], ['folder', 'Old Mod', true], ['folder', 'a', true], ['folder', 'b', true],
        ['library', 'SBX', false], ['saved', 'None', true], ['saved', 'Host One', false], ['saved', 'Host Two', false],
    ]);
    assert.equal(v.tools, '7 mods here, under 1 MB');
    assert.equal(v.gone, null);
    assert.equal(await page.locator('#mod-choice .remove-mods').textContent(), 'Remove mods...');
    assert.equal(await page.locator('#mod-choice .library-list button').count(), 0, 'no Remove on each row any more');
});

await test('Remove mods picks mods to remove, and Start and the play ticks step aside', async () => {
    await rowOf(page, 'b').locator('input').uncheck();
    await page.locator('#mod-choice .remove-mods').click();
    let v = await view(page);
    assert.equal(v.title, 'Remove mods');
    assert.equal(v.removing, true);
    assert.equal(v.start, false, 'Start steps aside');
    assert.equal(v.tools, null);
    assert.deepEqual(v.rows.map(r => r.slice(0, 2)), [
        ['folder', 'SaberX'], ['folder', 'Old Mod'], ['folder', 'a'], ['folder', 'b'],
        ['library', 'SBX'], ['saved', 'Host One'], ['saved', 'Host Two'],
    ], 'None is no mod to remove');
    assert.equal(await page.locator('#mod-choice .remove-head').isVisible(), true);
    assert.equal(await page.locator('#mod-choice input.remove-box').count(), 7);
    assert.equal(await page.locator('#mod-choice fieldset label input:not(.remove-box)').first().isVisible(), false);
    assert.deepEqual(await bar(page), { sum: 'None ticked yet', fine: '', go: 'Remove', goOff: true, back: 'Cancel' });
    // A click on the row's name ticks its box to remove, not to play.
    await rowOf(page, 'Old Mod').locator('b').click();
    await tickToRemove(page, 'Host Two');
    assert.deepEqual(await bar(page), { sum: '2 mods ticked, under 1 MB', fine: '', go: 'Remove 2 mods', goOff: false, back: 'Cancel' });
    assert.equal(await page.locator('#mod-choice label.to-remove').count(), 2);
    v = await view(page);
    assert.deepEqual(v.rows.filter(r => r[0] === 'folder').map(r => r[2]), [true, true, true, false], 'the play ticks are as they were');
});

await test('Cancel and Esc step back without removing anything', async () => {
    await page.locator('#mod-choice .remove-go').click();
    assert.match((await bar(page)).sum, /^Remove 2 mods/);
    await page.keyboard.press('Escape');
    assert.equal((await bar(page)).sum, '2 mods ticked, under 1 MB', 'Esc on the last check goes back to picking');
    assert.equal(await page.locator('#mod-choice input.remove-box:disabled').count(), 0);
    await page.keyboard.press('Escape');
    let v = await view(page);
    assert.equal(v.removing, false, 'Esc while picking ends removing');
    assert.equal(await page.evaluate(() => document.getElementById('picker').open), true, 'and keeps the window');
    assert.equal(v.title, 'Choose your mods');
    assert.equal(v.start, true);
    assert.equal(await page.locator('#mod-choice input.remove-box').count(), 0);
    await page.locator('#mod-choice .remove-mods').click();
    assert.equal(await page.locator('#mod-choice input.remove-box:checked').count(), 0, 'it starts with none ticked');
    await page.locator('#mod-choice .remove-back').click();
    v = await view(page);
    assert.equal(v.removing, false);
    assert.equal(v.tools, '7 mods here, under 1 MB');
    assert.deepEqual((await storedKeys(page)).meta.length, 5);
});

await test("the last check names them and says how each comes back, and a double click doesn't answer it", async () => {
    await page.locator('#mod-choice .remove-mods').click();
    for (const name of ['Old Mod', 'a', 'Host One']) await tickToRemove(page, name);
    await page.locator('#mod-choice .remove-go').dblclick();
    assert.equal((await view(page)).removing, true);
    let b = await bar(page);
    assert.equal(b.sum, 'Remove 3 mods (under 1 MB) from this browser?');
    assert.equal(b.fine, "Old Mod, a and Host One. A host's mods come back if you join a game with them. " +
                         'Your game folder keeps its mods, and they stay out of this list.');
    assert.equal(b.go, 'Yes, remove them');
    assert.equal(b.back, 'Back');
    assert.equal(await page.locator('#mod-choice input.remove-box:not(:disabled)').count(), 0, 'the ticks hold while it asks');
    await page.locator('#mod-choice .remove-back').click();
    assert.equal((await bar(page)).sum, '3 mods ticked, under 1 MB');
    await tickToRemove(page, 'SBX');
    await page.locator('#mod-choice .remove-go').click();
    assert.match((await bar(page)).fine, /^Old Mod, a, SBX and Host One\. The game's Mod Library can save those again\. /);
    await page.locator('#mod-choice .remove-back').click();
    await rowOf(page, 'SBX').locator('input.remove-box').uncheck();
    await page.locator('#mod-choice .remove-go').click();
    await confirm(page);
});

await test("removed, they leave the list, the host's set goes with every copy of it, and the folder's leave the saved files", async () => {
    const v = await view(page);
    assert.deepEqual(v.rows, [
        ['folder', 'SaberX', true], ['folder', 'b', false], ['library', 'SBX', false], ['saved', 'None', true], ['saved', 'Host Two', false],
    ]);
    assert.equal(v.title, 'Choose your mods');
    assert.equal(v.start, true);
    assert.equal(v.news, 'Removed 3 mods (under 1 MB) from this browser.');
    assert.equal(v.tools, '4 mods here, under 1 MB');
    assert.equal(v.gone, null);
    const keys = await storedKeys(page);
    assert.deepEqual(keys.meta, STORED.map(s => s[0].key).filter(k => !/^jk1\/host one/.test(k)).sort(),
                     "both copies of Host One, and not the Mod Library's SBX with the same pack");
    assert.deepEqual(keys.data, keys.meta);
    const saved = await savedPaths(page, 'jk1');
    assert.deepEqual(saved.list.filter(p => !GAMES.jk1.paths.includes(p)), ['mods/SaberX/saberx.gob', 'Pack/b.gob', 'resource/jk_.cd']);
    assert.equal(saved.files, saved.list.length);
    assert.equal(saved.data.length, saved.list.length);
    assert.ok(!saved.data.includes('jk1/old mod/old.gob') && !saved.data.includes('jk1/pack/a.gob'), saved.data.join(', '));
    assert.equal(await local(page, 'jkdf2mp-mods-removed-jk1'), '["old mod/old mod","pack/a"]');
});

await test('a host set picked and then removed leaves None picked, with the folder\'s mods in play again', async () => {
    await rowOf(page, 'Host Two').locator('input').check();
    assert.equal(await page.evaluate(() => document.querySelector('#mod-choice .folder-mods').disabled), true);
    await page.locator('#mod-choice .remove-mods').click();
    assert.equal(await page.evaluate(() => document.querySelector('#mod-choice .folder-mods').disabled), false,
                 'nothing greyed while removing');
    await tickToRemove(page, 'Host Two');
    await page.locator('#mod-choice .remove-go').click();
    assert.equal((await bar(page)).fine, "Host Two. A host's mods come back if you join a game with them.");
    assert.equal((await bar(page)).go, 'Yes, remove it');
    await confirm(page);
    const v = await view(page);
    assert.deepEqual(v.rows.map(r => r[1]), ['SaberX', 'b', 'SBX'], 'with no host sets left, None goes too');
    assert.equal(await page.locator('#mod-choice .saved-mods').isVisible(), false);
    assert.equal(await page.evaluate(() => document.querySelector('#mod-choice .folder-mods').disabled), false);
    assert.equal(v.news, 'Removed 1 mod (under 1 MB) from this browser.');
});

await test('started from the saved files again, the removed mods are gone without a word', async () => {
    await startSaved(page, 'jk1');
    const v = await view(page);
    // With a gone from Pack, b is the one GOB in it, so the folder is the mod.
    assert.deepEqual(v.rows, [['folder', 'SaberX', true], ['folder', 'Pack', true], ['library', 'SBX', false]]);
    assert.equal(v.gone, null);
    assert.equal(v.tools, '3 mods here, under 1 MB');
    await closePicker(page);
});

await test('with the folder chosen again, removed mods still in it stay out, with a line that brings them back', async () => {
    await chooseFolder(page, 'jk1');
    let v = await view(page);
    assert.deepEqual(v.rows.map(r => r[1]), ['SaberX', 'b', 'SBX'], 'Pack holds two again, a and b');
    assert.equal(v.gone, "You removed Old Mod and a from this list. They're still in your folder. Show them again");
    assert.ok(!/Old Mod|\ba\b/.test(v.news || ''), 'not named as new: ' + v.news);
    await page.locator('#mod-choice .mods-removed button').click();
    v = await view(page);
    // Brought back ticked. (b's untick was never kept: nothing has started.)
    assert.deepEqual(v.rows, [['folder', 'SaberX', true], ['folder', 'Old Mod', true], ['folder', 'a', true], ['folder', 'b', true],
                              ['library', 'SBX', false]]);
    assert.equal(v.gone, null);
    assert.equal(await local(page, 'jkdf2mp-mods-removed-jk1'), '[]');
    // Removed again, still in the folder: the line is back at once.
    await page.locator('#mod-choice .remove-mods').click();
    await tickToRemove(page, 'Old Mod');
    await page.locator('#mod-choice .remove-go').click();
    await confirm(page);
    v = await view(page);
    assert.equal(v.gone, null, 'nothing to bring back in this window: it was just removed');
    assert.equal(await local(page, 'jkdf2mp-mods-removed-jk1'), '["old mod/old mod"]');
    await closePicker(page);
    await chooseFolder(page, 'jk1');
    v = await view(page);
    assert.equal(v.gone, "You removed Old Mod from this list. It's still in your folder. Show it again");
    await closePicker(page);
});

await test('a removed mod still in the saved files is taken out of them again, without a word', async () => {
    await page.evaluate(() => localStorage.setItem('jkdf2mp-mods-removed-jk1', '["mods/saberx/saberx"]'));
    await startSaved(page, 'jk1');
    const v = await view(page);
    assert.deepEqual(v.rows.map(r => r[1]), ['Pack', 'SBX']);
    assert.equal(v.gone, null);
    await page.waitForFunction(() => new Promise(resolve => {
        const r = indexedDB.open('jkdf2mp-game-files', 1);
        r.onsuccess = () => {
            const g = r.result.transaction('meta').objectStore('meta').get('jk1');
            g.onsuccess = () => { r.result.close(); resolve(!g.result.list.some(e => /saberx/i.test(e.path))); };
        };
    }));
    await closePicker(page);
});

await test('Mysteries of the Sith keeps its own: removing there leaves Jedi Knight as it was', async () => {
    const jkBefore = await local(page, 'jkdf2mp-mods-removed-jk1');
    await startSaved(page, 'mots');
    let v = await view(page);
    assert.deepEqual(v.rows.map(r => r[1]), ['MotsMod', 'None', 'MotS Host']);
    await page.locator('#mod-choice .remove-mods').click();
    await tickToRemove(page, 'MotsMod');
    await tickToRemove(page, 'MotS Host');
    await page.locator('#mod-choice .remove-go').click();
    await confirm(page);
    v = await view(page);
    assert.equal(v.title, 'Ready to play Mysteries of the Sith');
    assert.equal(await page.locator('#mod-choice .mods').isVisible(), false);
    assert.equal(await local(page, 'jkdf2mp-mods-removed-mots'), '["motsmod/motsmod"]');
    assert.equal(await local(page, 'jkdf2mp-mods-removed-jk1'), jkBefore);
    assert.ok(!(await savedPaths(page, 'mots')).list.some(p => /motsmod/i.test(p)));
    assert.ok(!(await storedKeys(page)).meta.some(k => k.startsWith('mots/')));
    assert.ok((await storedKeys(page)).meta.some(k => k.startsWith('jk1/')));
    await closePicker(page);
});

await test('Your Files says where mods come out', async () => {
    assert.match(await page.locator('#files').textContent(), /Mods you don't\s+want any more come out with Remove mods/);
});

await test('no page errors', async () => {
    assert.deepEqual(errors, []);
});
await context.close();

await test("started with the folder chosen again, a removed mod still in it isn't read or saved again", async () => {
    const { context, page } = await newPage();
    try {
        await page.evaluate(() => {
            localStorage.setItem('jkdf2mp-mods-removed-jk1', '["old mod/old mod"]');
            // What would be saved for next time, without saving it.
            gameFiles.save = (game, files) => {
                window.savedNow = files.map(f => f.webkitRelativePath.split('/').slice(1).join('/'));
                return Promise.resolve(0);
            };
        });
        await chooseFolder(page, 'jk1');
        // The engine isn't here, so the game itself doesn't come up.
        await page.locator('#mod-choice .actions > .play').click();
        await page.waitForFunction(() => window.savedNow, null, { timeout: 15000 });
        const saving = await page.evaluate(() => window.savedNow);
        assert.ok(!saving.includes('Old Mod/old.gob'), saving.join(', '));
        assert.ok(saving.includes('Pack/a.gob') && saving.includes('mods/SaberX/saberx.gob'), saving.join(', '));
        const folders = await page.evaluate(() => Module.jkModFolders.map(f => f.name));
        // (The ticked ones together are a set of their own.)
        assert.deepEqual(folders, ['SaberX', 'a', 'b', 'SaberX + a + b'], 'nor offered for a host playing it');
    } finally {
        await context.close();
    }
});

// ---- A Mod Library mod's maps. The game's Mod Library saves a mod's
// episodes as maps, with its id, and its My mods lists a mod that's only
// episodes by them: Remove mods takes them out with the mod, and lists the
// mods saved only as maps while removing, by the library's list.
const MB = 1048576;
const mapMeta = (name, s, size, extra = {}) =>
    ({ key: 'jk1/' + name.toLowerCase() + '/' + s, game: 'jk1', name, ext: 'gob', sha256: s, size, used: 5, ...extra });
const WITH_MAPS = STORED.concat([[meta('jk1', 'Pack With Map', sha('f'), 15, { lib: 709, title: 'Pack With Map' }), packOf('pwm')]]);
const MAPS = [
    [mapMeta('pwmmap', sha('1'), 3 * MB, { lib: 709 }), [1, 2, 3]],    // Pack With Map's episode
    [mapMeta('mppack', sha('2'), 2 * MB, { lib: 706 }), [4, 5]],       // MP Pack: only an episode
    [mapMeta('mppack2', sha('3'), 1 * MB, { lib: 706 }), [6]],         // and another of its
    [mapMeta('bigrace', sha('4'), 5 * MB, { lib: 555 }), [7]],         // the Level Library's level
    [mapMeta('hostmap', sha('5'), 4 * MB), [8]],                       // a host's map
    [{ ...mapMeta('motsmap', sha('6'), 1 * MB, { lib: 801 }), key: 'mots/motsmap/' + sha('6'), game: 'mots', ext: 'goo' }, [9]],
];
INDEX.mods.jk1 = [{ id: 706, t: 'MP Pack', a: 'Tester 706', n: 0, ep: 1 }, { id: 709, t: 'Pack With Map', a: 'Tester 709', n: 1, ep: 1 },
                  { id: 634, t: 'SBX', a: 'SBX Team', n: 3 }];
INDEX.mods.mots = [{ id: 801, t: 'MotS Map Mod', n: 0, ep: 1 }];

await test("a Mod Library mod's maps go with it, and one saved only as maps is listed while removing", async () => {
    const { context, page, errors } = await newPage(undefined, WITH_MAPS, MAPS);
    try {
        INDEX.down = false;
        await startSaved(page, 'jk1');
        await page.waitForFunction(() => /^9 mods here/.test(document.querySelector('#mod-choice .mod-total').textContent));
        let v = await view(page);
        assert.equal(v.tools, '9 mods here, 6 MB', 'counted, its maps and all');
        assert.deepEqual(v.rows.filter(r => r[0] === 'library').map(r => r[1]), ['Pack With Map', 'SBX'],
                         'not among the mods to play with');
        assert.match(await rowOf(page, 'Pack With Map').textContent(), /Saved from the Mod Library, 3 MB with its maps$/);
        await page.locator('#mod-choice .remove-mods').click();
        v = await view(page);
        assert.deepEqual(v.rows.filter(r => r[0] === 'library').map(r => r[1]), ['Pack With Map', 'SBX', 'MP Pack']);
        assert.match(await rowOf(page, 'MP Pack').textContent(),
                     /^MP PackBy Tester 706, saved from the Mod Library: maps for the Host screen, 3 MB$/);
        await tickToRemove(page, 'MP Pack');
        await tickToRemove(page, 'Pack With Map');
        assert.equal((await bar(page)).sum, '2 mods ticked, 6 MB');
        await page.locator('#mod-choice .remove-go').click();
        assert.match((await bar(page)).fine, /^Pack With Map and MP Pack\. The game's Mod Library can save those again\.$/);
        await confirm(page);
        v = await view(page);
        assert.equal(v.news, 'Removed 2 mods (6 MB) from this browser.');
        assert.equal(v.tools, '7 mods here, under 1 MB');
        assert.deepEqual((await mapKeys(page)).meta, ['jk1/bigrace/' + sha('4'), 'jk1/hostmap/' + sha('5'), 'mots/motsmap/' + sha('6')],
                         "the Level Library's level, a host's map and the other game's stay");
        assert.deepEqual((await mapKeys(page)).data, (await mapKeys(page)).meta);
        assert.ok(!(await storedKeys(page)).meta.some(k => k.startsWith('jk1/pack with map/')), 'its pack too');
        // Not in the list again, and nothing more to list while removing.
        await startSaved(page, 'jk1');
        await page.locator('#mod-choice .remove-mods').click();
        assert.ok(!(await view(page)).rows.some(r => r[1] === 'MP Pack' || r[1] === 'Pack With Map'));
        await page.keyboard.press('Escape');
        // Mysteries of the Sith's, by its own list.
        await startSaved(page, 'mots');
        await page.waitForFunction(() => /^3 mods here/.test(document.querySelector('#mod-choice .mod-total').textContent));
        await page.locator('#mod-choice .remove-mods').click();
        assert.ok((await view(page)).rows.some(r => r[0] === 'library' && r[1] === 'MotS Map Mod'));
        await tickToRemove(page, 'MotS Map Mod');
        await page.locator('#mod-choice .remove-go').click();
        await confirm(page);
        assert.deepEqual((await mapKeys(page)).meta, ['jk1/bigrace/' + sha('4'), 'jk1/hostmap/' + sha('5')]);
        assert.deepEqual(errors, []);
    } finally {
        await context.close();
    }
});

await test("without the library's list, a mod's maps still go with it, and those saved only as maps aren't listed", async () => {
    const { context, page, errors } = await newPage(undefined, WITH_MAPS, MAPS);
    try {
        INDEX.down = true;
        const asked = INDEX.asked;
        await startSaved(page, 'jk1');
        await page.waitForTimeout(500);
        assert.ok(INDEX.asked > asked, 'asked');
        assert.equal((await view(page)).tools, '8 mods here, 3 MB');
        await page.locator('#mod-choice .remove-mods').click();
        assert.ok(!(await view(page)).rows.some(r => r[1] === 'MP Pack'));
        await tickToRemove(page, 'Pack With Map');
        await page.locator('#mod-choice .remove-go').click();
        await confirm(page);
        assert.deepEqual((await mapKeys(page)).meta.filter(k => k.startsWith('jk1/')),
                         ['jk1/bigrace/' + sha('4'), 'jk1/hostmap/' + sha('5'), 'jk1/mppack/' + sha('2'), 'jk1/mppack2/' + sha('3')]);
        // Mods saved only as maps, and none of them: the list isn't asked for.
        INDEX.down = false;
        const before = INDEX.asked;
        await startSaved(page, 'mots');
        await page.waitForTimeout(300);
        assert.equal(INDEX.asked, before + 1, "asked for Mysteries of the Sith's");
        assert.deepEqual(errors, []);
    } finally {
        INDEX.down = false;
        await context.close();
    }
});

await test("with no maps saved by the library, the library's list isn't asked for", async () => {
    const { context, page } = await newPage();
    try {
        const before = INDEX.asked;
        await startSaved(page, 'jk1');
        await page.waitForTimeout(300);
        assert.equal(INDEX.asked, before);
    } finally {
        await context.close();
    }
});

// ---- Phones: the bar with Remove and Cancel, and the last check, are in
// sight at the bottom of the window while the mods scroll above them.
for (const [name, device] of [['an iPhone', devices['iPhone 13']], ['an upright Android phone', devices['Pixel 7']],
                              ['a phone held sideways', devices['iPhone 13 landscape']]]) {
    await test(name + ': Remove mods, its bar and the last check fit the screen', async () => {
        const { context, page, errors } = await newPage(device);
        try {
            await startSaved(page, 'jk1');
            await page.locator('#mod-choice .remove-mods').tap();
            const inSight = sel => page.evaluate(sel => {
                const r = document.querySelector(sel).getBoundingClientRect();
                return r.top >= 0 && r.bottom <= innerHeight + 1 && r.left >= 0 && r.right <= innerWidth + 1 && r.height > 0;
            }, sel);
            assert.equal(await inSight('#mod-choice .remove-go'), true, 'Remove in sight');
            assert.equal(await inSight('#mod-choice .remove-back'), true, 'Cancel in sight');
            assert.equal(await inSight('#picker-title'), true);
            // The last row, scrolled to and tapped.
            const last = rowOf(page, 'Host Two');
            await last.scrollIntoViewIfNeeded();
            await last.locator('b').tap();
            assert.equal(await last.locator('input.remove-box').isChecked(), true);
            const lastBox = await last.boundingBox(), go = await page.locator('#mod-choice .remove-go').boundingBox();
            assert.ok(lastBox.y + lastBox.height <= go.y, 'the bar covers no row once scrolled to');
            await page.locator('#mod-choice .remove-go').tap();
            assert.equal(await inSight('#mod-choice .remove-sum b'), true, 'the question in sight');
            assert.equal(await inSight('#mod-choice .remove-go'), true);
            await page.waitForTimeout(700);
            await page.locator('#mod-choice .remove-go').tap();
            await page.waitForFunction(() => !document.getElementById('picker').classList.contains('removing'));
            assert.equal((await view(page)).news, 'Removed 1 mod (under 1 MB) from this browser.');
            assert.equal(await inSight('#mod-choice .actions > .play'), true, 'Start in sight again');
            const wide = await page.evaluate(() => document.querySelector('#picker .body').scrollWidth >
                                                   document.querySelector('#picker .body').clientWidth);
            assert.equal(wide, false, 'nothing wider than the window');
            assert.deepEqual(errors, []);
        } finally {
            await context.close();
        }
    });
}

await browser.close();
server.close();
console.log(failed ? failed + ' of ' + (passed + failed) + ' failed' : 'all ' + passed + ' passed');
process.exit(failed ? 1 : 0);
