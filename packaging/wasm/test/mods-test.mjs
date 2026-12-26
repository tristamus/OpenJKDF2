// Tests for packaging/wasm/mods.js, sharing the host's mod with joiners, in
// Node (22 or newer, for WebCrypto): node packaging/wasm/test/mods-test.mjs
//
// As in maps-test.mjs, every file is made up by the test. Each "tab" loads
// maps.js and then mods.js, as openjkdf2.js does, with its own in-memory file
// system and IndexedDB.

import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import assert from 'node:assert/strict';
import { randomBytes } from 'node:crypto';
import { makeGob, sha, contains, makeFS, makeIDB } from './helpers.mjs';

const here = dirname(fileURLToPath(import.meta.url));
const mapsSource = readFileSync(join(here, '..', 'maps.js'), 'utf8');
const modsSource = readFileSync(join(here, '..', 'mods.js'), 'utf8');

const STATE_BUSY = 0, STATE_READY = 1, STATE_FAILED = 2, STATE_RESTART = 3;

// A tab as the page starts it: picked files written, then the engine's
// preRun steps, which mods.js uses to work out the running mod.
async function makeTab({ files, args = [], folders = [], idb = makeIDB(), cwd = '/jk1', watchPack }) {
    const tab = {
        FS: makeFS(files, cwd),
        arguments: args,
        jkModFolders: folders,
        preRun: [],
        idb,
        deps: new Set(),
        addRunDependency(d) { this.deps.add(d); },
        removeRunDependency(d) { this.deps.delete(d); },
    };
    // The page's say, watching a match, on whether it runs the pack.
    if (watchPack !== undefined)
        tab.jkWatchPack = watchPack;
    new Function('Module', 'indexedDB', mapsSource)(tab, idb);
    new Function('Module', 'indexedDB', modsSource)(tab, idb);
    for (const step of tab.preRun)
        step();
    const until = Date.now() + 10000;
    while (tab.deps.size) {
        if (Date.now() > until)
            throw new Error('preRun never finished: ' + [...tab.deps]);
        await new Promise(r => setTimeout(r, 5));
    }
    return tab;
}

// Two tabs and the link between them, as in maps-test.mjs.
function connect(host, join, { direct = true, drop = () => false } = {}) {
    const log = [];
    const link = { direct, drop, log };
    const deliver = (to, from, bytes, via) => {
        const copy = bytes.slice(0);
        log.push({ to: to === host ? 'host' : 'join', via, bytes: new Uint8Array(copy) });
        if (via === 'relay')
            assert.ok(copy.byteLength <= 64 * 1024, 'relay frame over the lobby cap: ' + copy.byteLength);
        if (link.drop(log[log.length - 1]))
            return;
        setImmediate(() => to.jkMaps.onFrame(from, copy, via));
    };
    host.jkNet = {
        mapDirect: id => id === 2 && link.direct,
        mapSend(id, bytes, via) {
            const used = via !== 'relay' && link.direct ? 'direct' : 'relay';
            deliver(join, 1, bytes, used);
            return used;
        },
    };
    join.jkNet = {
        mapDirect: id => id === 1 && link.direct,
        mapSend(id, bytes, via) {
            const used = via !== 'relay' && link.direct ? 'direct' : 'relay';
            deliver(host, 2, bytes, used);
            return used;
        },
    };
    return link;
}

async function waitMod(tab, ms = 20000) {
    const until = Date.now() + ms;
    while (tab.jkMods.state() === STATE_BUSY) {
        if (Date.now() > until)
            throw new Error('still busy');
        await new Promise(r => setTimeout(r, 5));
    }
    return tab.jkMods.state();
}

const settle = (ms = 50) => new Promise(r => setTimeout(r, ms));

// The host's lobby tail, as the engine sends it and the joiner reads it.
const tailOf = tab => tab.jkMods.tail();

// Files under a folder, relative, from a tab's file system.
function filesUnder(tab, dir) {
    const out = {};
    for (const [p, b] of tab.FS.files) {
        if (p.startsWith(dir + '/'))
            out[p.slice(dir.length + 1)] = Buffer.from(b);
    }
    return out;
}

function framesTo(log, who, type) {
    return log.filter(f => f.to === who && f.bytes[12] === type);
}

// ---- Fixtures: a retail install, and a mod that carries copies of some
// retail files three ways (a loose copy, inside a GOB of its own, and a whole
// retail GOB).

const retailA = randomBytes(3000), retailB = randomBytes(5000), retailC = randomBytes(700);
const retailRes = makeGob([
    { name: 'mat\\a.mat', bytes: retailA },
    { name: 'sound\\b.wav', bytes: retailB },
    { name: 'cog\\c.cog', bytes: retailC },
]);
const retailEp = makeGob([{ name: 'jkl\\01narshadda.jkl', bytes: randomBytes(4000) }]);
const retailInstall = {
    '/jk1/resource/Res2.gob': retailRes,
    '/jk1/resource/Res1hi.gob': makeGob([{ name: 'x\\y', bytes: randomBytes(10) }]),
    '/jk1/episode/JK1MP.gob': retailEp,
};

const sabers = randomBytes(150000), forceCog = randomBytes(2000);
const modGob = makeGob([
    { name: 'cog\\force_saber.cog', bytes: forceCog },
    { name: 'mat\\a.mat', bytes: retailA },
]);
const sbxFiles = {
    'sbx.gob': modGob,
    'cog/sabers.cog': sabers,
    '3do/b.wav': retailB,              // a loose copy of a retail file
    'misc/JK1MP.gob': retailEp,        // a whole retail GOB
    'readme.txt': Buffer.from('not part of the mod'),
    '.DS_Store': randomBytes(30),
};
const sbxWanted = ['3do/b.wav', 'cog/sabers.cog', 'misc/JK1MP.gob', 'sbx.gob'];

function install(dir, files, root = '/jk1') {
    const out = {};
    for (const [rel, bytes] of Object.entries(files))
        out[root + '/' + dir + '/' + rel] = bytes;
    return out;
}

function sbxHost(extra = {}) {
    return makeTab({
        files: { ...retailInstall, ...install('jkmods/0-SBX', sbxFiles), ...extra },
        args: ['-path', 'jkmods/0-SBX'],
        folders: [{ name: 'SBX', path: 'jkmods/0-SBX' }],
    });
}

const tests = [];
const test = (name, fn) => tests.push({ name, fn });

// ---- The pack.

test('the same mod files make the same pack, whatever else is in the folder', async () => {
    const a = await makeTab({ files: { ...install('m', sbxFiles) } });
    const shuffled = Object.fromEntries(Object.entries(sbxFiles).reverse());
    const b = await makeTab({ files: { ...install('other', shuffled), '/jk1/other/Thumbs.db': randomBytes(9) } });
    const pa = a.jkMods.lib.pack('/jk1/m'), pb = b.jkMods.lib.pack('/jk1/other');
    assert.deepEqual(pa.entries.map(e => e.name), sbxWanted);
    assert.equal(sha(pa.bytes), sha(pb.bytes));
    // It's a GOB the map tools read.
    const dir = a.jkMaps.lib.parseGob((o, l) => pa.bytes.subarray(o, o + l), pa.bytes.length);
    assert.deepEqual(dir.entries.map(e => e.name), sbxWanted);

    // And it unpacks to the same files.
    a.jkMods.lib.unpack(pa.bytes, '/jk1/out');
    const back = filesUnder(a, '/jk1/out');
    assert.deepEqual(Object.keys(back).sort(), sbxWanted);
    for (const rel of sbxWanted)
        assert.deepEqual(back[rel], Buffer.from(sbxFiles[rel]));

    const changed = await makeTab({ files: install('m', { ...sbxFiles, 'cog/sabers.cog': randomBytes(10) }) });
    assert.notEqual(sha(changed.jkMods.lib.pack('/jk1/m').bytes), sha(pa.bytes));
});

test('a pack from another player only unpacks safe names, and only into its folder', async () => {
    const tab = await makeTab({ files: {} });
    const { unpack } = tab.jkMods.lib;
    const bad = [
        [{ name: '../escape', bytes: randomBytes(5) }],
        [{ name: 'a/../../escape', bytes: randomBytes(5) }],
        [{ name: '/abs', bytes: randomBytes(5) }],
        [{ name: 'a\\b', bytes: randomBytes(5) }],
        [{ name: 'c:x', bytes: randomBytes(5) }],
        [{ name: 'x', bytes: randomBytes(5) }, { name: 'X', bytes: randomBytes(5) }],
        [{ name: 'cog', bytes: randomBytes(5) }, { name: 'cog/x.cog', bytes: randomBytes(5) }],
        [{ name: 'a/b/c/d/e/f/g/h/i/j/k', bytes: randomBytes(5) }],
        [{ name: 'trailing.', bytes: randomBytes(5) }],
        [{ name: 'naïve', bytes: randomBytes(5) }],
    ];
    for (const files of bad) {
        assert.throws(() => unpack(makeGob(files), '/jk1/netmods/x'), e => e.reason === 'bad-files', files[0].name);
    }
    assert.throws(() => unpack(randomBytes(400), '/jk1/netmods/x'), e => e.reason === 'corrupt');
    assert.equal([...tab.FS.files.keys()].length, 0);
    unpack(makeGob([{ name: 'cog/ok.cog', bytes: randomBytes(5) }, { name: 'My Sabers/x.mat', bytes: randomBytes(5) }]),
           '/jk1/netmods/x');
    assert.deepEqual([...tab.FS.files.keys()].sort(), ['/jk1/netmods/x/My Sabers/x.mat', '/jk1/netmods/x/cog/ok.cog']);
});

test('the lobby tail carries the mod\'s name and fingerprint, and nothing else reads as one', async () => {
    const tab = await makeTab({ files: {} });
    const { encodeTail, parseTail } = tab.jkMods.lib;
    const fp = sha(Buffer.from('x'));
    const t = encodeTail(fp, 'Saber Battle X');
    assert.deepEqual(parseTail(t), { fp, name: 'Saber Battle X', pack: null });
    assert.equal(parseTail(''), null);
    assert.ok(parseTail('00').bad);
    assert.ok(parseTail(t.slice(0, -2)).bad);
    assert.ok(parseTail(t + '00').bad);
    assert.ok(parseTail('zz' + t.slice(2)).bad);
    assert.equal(parseTail(encodeTail(fp, 'x'.repeat(200))).name.length, 63);
    assert.equal(parseTail(encodeTail(fp, 'café')).name, 'caf?');
    // 240-byte entry and the longest tail fit in the lobby's 2048 hex digits
    // and the engine's 1024-byte line.
    assert.ok(480 + encodeTail(fp, 'x'.repeat(63)).length + 'welcome 64 '.length < 1024);
});

test('the lobby tail also says whether the host runs the Remastered pack, and an older one isn\'t guessed at', async () => {
    const tab = await makeTab({ files: {} });
    const { encodeTail, parseTail } = tab.jkMods.lib;
    const fp = sha(Buffer.from('x')), pack = sha(Buffer.from('y')).slice(0, 32);
    const packOnly = encodeTail(null, null, pack);
    assert.deepEqual(parseTail(packOnly), { fp: null, name: null, pack });
    assert.deepEqual(parseTail(encodeTail(fp, 'SBX', pack)), { fp, name: 'SBX', pack });
    // The tail pages wrote before the pack was in it: version 1, no flags.
    assert.ok(parseTail('4a4b4d4401' + '03' + fp + Buffer.from('SBX').toString('hex')).bad);
    const withFlags = f => packOnly.slice(0, 10) + f + packOnly.slice(12);
    assert.ok(parseTail(withFlags('00')).bad);
    assert.ok(parseTail(withFlags('04')).bad);
    assert.ok(parseTail(withFlags('01')).bad);
    // A name only goes with a mod.
    assert.ok(parseTail(packOnly.slice(0, 12) + '03' + packOnly.slice(14) + '414243').bad);
    // The longest fits the engine's WSRELAY_MAX_TAIL_HEX (stdComm_WSRelay.c).
    assert.ok(encodeTail(fp, 'x'.repeat(63), pack).length <= 256);
});

// ---- Host and joiner.

test('the running mod is worked out before the engine starts, and named in the lobby tail', async () => {
    const host = await sbxHost();
    const cur = host.jkMods.current();
    assert.equal(cur.name, 'SBX');
    assert.equal(cur.path, 'jkmods/0-SBX');
    assert.equal(cur.fp, sha(host.jkMods.lib.pack('/jk1/jkmods/0-SBX').bytes));
    assert.deepEqual(host.jkMods.lib.parseTail(tailOf(host)), { fp: cur.fp, name: 'SBX', pack: null });

    const vanilla = await makeTab({ files: { ...retailInstall } });
    assert.equal(vanilla.jkMods.current(), null);
    assert.equal(tailOf(vanilla), '');
});

test('a joiner without the mod gets it from the host, without any original game files', async () => {
    const host = await sbxHost();
    const join = await makeTab({ files: { ...retailInstall } });
    const link = connect(host, join);
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    const fp = host.jkMods.current().fp;
    const path = 'netmods/' + fp.slice(0, 16);
    assert.equal(join.jkMods.restart(), path);
    assert.equal(join.jkMods.current().fp, fp);
    assert.equal(join.jkMods.current().name, 'SBX');

    const got = filesUnder(join, '/jk1/' + path);
    assert.deepEqual(Object.keys(got).sort(), sbxWanted);
    for (const rel of sbxWanted)
        assert.deepEqual(got[rel], Buffer.from(sbxFiles[rel]), rel);

    for (const f of link.log.filter(f => f.to === 'join')) {
        assert.equal(f.bytes[14], 1, 'a mod frame');
        assert.ok(!contains(f.bytes, retailA) && !contains(f.bytes, retailB) && !contains(f.bytes, retailEp),
                  'original game file bytes were sent');
    }
    const sent = framesTo(link.log, 'join', 4).reduce((n, f) => n + f.bytes.length - 28, 0);
    const pack = host.jkMods.lib.pack('/jk1/jkmods/0-SBX').bytes;
    assert.ok(sent < pack.length - retailA.length - retailB.length - retailEp.length + 4 + 4 * 40, 'sent ' + sent);
    console.log(`    ${pack.length} byte mod: ${sent} bytes sent, the rest filled in from the joiner's own game`);

    // Now joining runs the host's mod: nothing more to do.
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_READY);
});

test('through the lobby, mod frames stay under its cap', async () => {
    const host = await sbxHost({ '/jk1/jkmods/0-SBX/big.dat': randomBytes(400000) });
    const join = await makeTab({ files: { ...retailInstall } });
    const link = connect(host, join, { direct: false });
    join.jkNet.rtcEnabled = () => false;
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.ok(link.log.every(f => f.via === 'relay'));
    assert.deepEqual(filesUnder(join, '/jk1/' + join.jkMods.restart())['big.dat'],
                     Buffer.from(host.FS.files.get('/jk1/jkmods/0-SBX/big.dat')));
});

test('a joiner with the same mod in a folder of its own uses that, and nothing is sent', async () => {
    const host = await sbxHost();
    const join = await makeTab({
        files: { ...retailInstall, ...install('jkmods/1-sbx', sbxFiles), ...install('jkmods/0-Other', { 'x.cog': randomBytes(50) }) },
        folders: [{ name: 'Other', path: 'jkmods/0-Other' }, { name: 'sbx', path: 'jkmods/1-sbx' }],
    });
    const link = connect(host, join);
    host.jkMods.host();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), 'jkmods/1-sbx');
    assert.equal(link.log.length, 0);
});

test('under another folder name, the host\'s size picks it out, and only that is asked', async () => {
    const host = await sbxHost();
    const other = { 'x.cog': randomBytes(50) };
    const join = await makeTab({
        files: { ...retailInstall, ...install('jkmods/0-Other', other), ...install('jkmods/1-Saber_Battle_X', sbxFiles) },
        folders: [{ name: 'Other', path: 'jkmods/0-Other' }, { name: 'Saber Battle X', path: 'jkmods/1-Saber_Battle_X' }],
    });
    const link = connect(host, join);
    host.jkMods.host();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), 'jkmods/1-Saber_Battle_X');
    assert.deepEqual(link.log.map(f => f.bytes[12]), [1, 2]); // INFO_REQ, INFO
});

test('players already on the same mod, or both on none, just join', async () => {
    const host = await sbxHost();
    const join = await sbxHost();
    const link = connect(host, join);
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_READY);

    const v1 = await makeTab({ files: { ...retailInstall } });
    const v2 = await makeTab({ files: { ...retailInstall } });
    connect(v1, v2);
    v2.jkMods.fetch(tailOf(v1));
    assert.equal(await waitMod(v2), STATE_READY);
    assert.equal(link.log.length, 0);
});

test('a joiner on a mod restarts without it for a host on none', async () => {
    const host = await makeTab({ files: { ...retailInstall } });
    const join = await sbxHost();
    connect(host, join);
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), '');
    assert.equal(join.jkMods.current(), null);
    assert.equal(tailOf(join), '');
});

test('a mod saved from an earlier game is used again without asking the host', async () => {
    const idb = makeIDB();
    const host = await sbxHost();
    const first = await makeTab({ files: { ...retailInstall }, idb });
    connect(host, first);
    host.jkMods.host();
    await settle();
    first.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(first), STATE_RESTART);
    const path = first.jkMods.restart();
    await settle(100); // saving happens after the restart is ready
    // As a Blob, which Chromium keeps at any size, where it refuses a record
    // holding over 127 MiB itself.
    const saved = [...idb.dbs.get('jkdf2mp-mods').stores.get('data').data.values()];
    assert.equal(saved.length, 1);
    assert.ok(saved[0] instanceof Blob);

    // Next visit: a new tab in the same browser.
    const again = await makeTab({ files: { ...retailInstall }, idb });
    const link = connect(host, again);
    again.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(again), STATE_RESTART);
    assert.equal(again.jkMods.restart(), path);
    assert.equal(link.log.length, 0);
    assert.deepEqual(filesUnder(again, '/jk1/' + path)['cog/sabers.cog'], Buffer.from(sabers));

    // Or picked in the folder prompt: started with -path netmods/<id>.
    const picked = await makeTab({ files: { ...retailInstall }, idb, args: ['-path', path] });
    assert.equal(picked.jkMods.current().fp, host.jkMods.current().fp);
    assert.equal(picked.jkMods.current().name, 'SBX');
    assert.deepEqual(filesUnder(picked, '/jk1/' + path)['cog/sabers.cog'], Buffer.from(sabers));
});

test('a mod saved as bytes, before mods were saved as Blobs, is still used', async () => {
    const idb = makeIDB();
    const host = await sbxHost();
    const first = await makeTab({ files: { ...retailInstall }, idb });
    connect(host, first);
    host.jkMods.host();
    await settle();
    first.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(first), STATE_RESTART);
    const path = first.jkMods.restart();
    await settle(100);
    const data = idb.dbs.get('jkdf2mp-mods').stores.get('data').data;
    for (const [k, v] of data)
        data.set(k, new Uint8Array(await v.arrayBuffer()));

    const again = await makeTab({ files: { ...retailInstall }, idb });
    const link = connect(host, again);
    again.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(again), STATE_RESTART);
    assert.equal(again.jkMods.restart(), path);
    assert.equal(link.log.length, 0);
    assert.deepEqual(filesUnder(again, '/jk1/' + path)['cog/sabers.cog'], Buffer.from(sabers));
});

test('a joiner missing the original files the mod needs is told so, and nothing is set up', async () => {
    const host = await sbxHost();
    const join = await makeTab({ files: { '/jk1/episode/JK1MP.gob': retailEp } });
    connect(host, join);
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_FAILED);
    assert.ok(![...join.FS.files.keys()].some(p => p.includes('netmods')));
});

test('a MotS mod isn\'t loaded into Jedi Knight', async () => {
    const host = await makeTab({
        files: install('jkmods/0-M', { 'm.goo': modGob }, '/mots'), cwd: '/mots',
        args: ['-motsCompat', '-path', 'jkmods/0-M'], folders: [{ name: 'M', path: 'jkmods/0-M' }],
    });
    const join = await makeTab({ files: { ...retailInstall } });
    const link = connect(host, join);
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_FAILED);
    assert.equal(framesTo(link.log, 'host', 3).length, 0);
});

test('a host whose mod files changed after it started says so', async () => {
    const host = await sbxHost();
    host.FS.files.set('/jk1/jkmods/0-SBX/cog/sabers.cog', randomBytes(20));
    const join = await makeTab({ files: { ...retailInstall } });
    connect(host, join);
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_FAILED);
});

test('a lobby tail this page can\'t read stops the join instead of guessing', async () => {
    const join = await makeTab({ files: { ...retailInstall } });
    join.jkMods.fetch('4a4b4d4402');
    assert.equal(await waitMod(join), STATE_FAILED);
});

test('a map and a mod from the same host don\'t mix', async () => {
    const customMap = makeGob([{ name: 'episode.jk', bytes: randomBytes(900) }, { name: 'jkl\\x.jkl', bytes: randomBytes(70000) }]);
    const host = await sbxHost({ '/jk1/episode/ctf_x.gob': customMap });
    const join = await makeTab({ files: { ...retailInstall } });
    connect(host, join);
    host.jkMaps.host('ctf_x', 'gob');
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    join.jkMaps.fetch('ctf_x', 'gob');
    assert.equal(await waitMod(join), STATE_RESTART);
    while (join.jkMaps.state() === STATE_BUSY)
        await settle(5);
    assert.equal(join.jkMaps.state(), STATE_READY);
    assert.deepEqual(Buffer.from(join.FS.files.get('/jk1/episode/ctf_x.gob')), Buffer.from(customMap));
    assert.deepEqual(filesUnder(join, '/jk1/' + join.jkMods.restart())['cog/sabers.cog'], Buffer.from(sabers));
});

test('the join screen says what the selected game\'s mod means for this player', async () => {
    const host = await sbxHost();
    const vanilla = await makeTab({ files: { ...retailInstall } });
    const t = tailOf(host);
    assert.equal(vanilla.jkMods.describe(t), 'Mod: SBX (the game restarts to load it)');
    assert.equal(host.jkMods.describe(t), 'Mod: SBX');
    assert.equal(host.jkMods.describe(''), 'No mod (the game restarts without SBX)');
    assert.equal(vanilla.jkMods.describe(''), '');
    assert.equal(vanilla.jkMods.describe('00'), 'Mod: unknown');
});

test('several mods ticked together are one mod to a joiner, named by the first', async () => {
    const name = 'Saber Battle X - JK + Alpha + Gamma';
    const host = await makeTab({
        files: { ...retailInstall, ...install('jkmods/set', { ...sbxFiles, 'cog/alpha.cog': Buffer.from('alpha') }) },
        args: ['-path', 'jkmods/set'],
        folders: [{ name: name, path: 'jkmods/set' }],
    });
    const vanilla = await makeTab({ files: { ...retailInstall } });
    const t = tailOf(host);
    assert.equal(vanilla.jkMods.describe(t), 'Mods: Saber Battle... + 2 more (the game restarts to load them)');
    assert.equal(host.jkMods.describe(t), 'Mods: Saber Battle... + 2 more');
    assert.equal(vanilla.jkMods.describe(tailOf(await makeTab({
        files: { ...retailInstall, ...install('jkmods/set', sbxFiles) },
        args: ['-path', 'jkmods/set'],
        folders: [{ name: 'A + B', path: 'jkmods/set' }],
    }))), 'Mods: A + B (the game restarts to load them)');
    connect(host, vanilla);
    host.jkMods.host();
    await settle();
    vanilla.jkMods.fetch(t);
    assert.equal(await waitMod(vanilla), STATE_RESTART);
    assert.deepEqual(filesUnder(vanilla, '/jk1/' + vanilla.jkMods.restart())['cog/alpha.cog'], Buffer.from('alpha'));
});

// ---- Graphics packs (index.html's OPTIONAL_PACKS): each player's own, in
// mods/, which the engine loads whatever mod the game runs.

const hdPack = makeGob([{ name: '3do\\ky.3do', bytes: randomBytes(9000) }, { name: 'mat\\kyhd.mat', bytes: randomBytes(4000) }]);
const HD_AT = '/jk1/mods/001-JK HD Models.gob';

// A tab whose player ticked JK HD Models, as the page starts it.
function withHd(tab) {
    tab.jkGraphicsPacks = ['JK HD Models'];
    return tab;
}

// What core.ui.notice was asked to show.
function notices(tab) {
    const out = [];
    tab.jkMaps.core.ui.notice = (heading, name, text) => out.push({ heading, name, text });
    return out;
}

test('a host\'s graphics pack is left out of its mod: the same tail as without it', async () => {
    const plain = await sbxHost();
    const hd = withHd(await sbxHost({ [HD_AT]: hdPack }));
    assert.equal(tailOf(hd), tailOf(plain));
    assert.equal(tailOf(withHd(await makeTab({ files: { ...retailInstall, [HD_AT]: hdPack } }))), '');
});

test('players with and without a graphics pack join each other\'s games without mods straight away', async () => {
    const hdHost = withHd(await makeTab({ files: { ...retailInstall, [HD_AT]: hdPack } }));
    const plain = await makeTab({ files: { ...retailInstall } });
    let link = connect(hdHost, plain);
    assert.equal(plain.jkMods.describe(tailOf(hdHost)), '');
    plain.jkMods.fetch(tailOf(hdHost));
    assert.equal(await waitMod(plain), STATE_READY);
    assert.equal(link.log.length, 0);

    const hdJoin = withHd(await makeTab({ files: { ...retailInstall, [HD_AT]: hdPack } }));
    link = connect(plain, hdJoin);
    assert.equal(hdJoin.jkMods.describe(tailOf(plain)), 'Your graphics pack stays on');
    hdJoin.jkMods.fetch(tailOf(plain));
    assert.equal(await waitMod(hdJoin), STATE_READY);
    assert.equal(link.log.length, 0);
    assert.ok(hdJoin.FS.files.has(HD_AT));
});

test('a joiner with a graphics pack gets only the host\'s mod, and keeps the pack through the restart', async () => {
    const host = withHd(await sbxHost({ [HD_AT]: hdPack }));
    const join = withHd(await makeTab({ files: { ...retailInstall, [HD_AT]: hdPack } }));
    const shown = notices(join);
    connect(host, join);
    host.jkMods.host();
    await settle();
    assert.equal(join.jkMods.describe(tailOf(host)), 'Mod: SBX (the game restarts to load it)');
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    const path = join.jkMods.restart();
    assert.deepEqual(Object.keys(filesUnder(join, '/jk1/' + path)).sort(), sbxWanted);
    assert.deepEqual(join.FS.files.get(HD_AT), new Uint8Array(hdPack));
    const last = shown[shown.length - 1];
    assert.equal(last.heading, "Restarting with the host's mod");
    assert.match(last.text, /Your graphics pack, JK HD Models, stays on\./);

    // And back to a host without a mod: the mod goes, the packs stay.
    const plainHost = await makeTab({ files: { ...retailInstall } });
    connect(plainHost, join);
    join.jkMods.fetch(tailOf(plainHost));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), '');
    assert.match(shown[shown.length - 1].text, /without yours\. Your graphics pack, JK HD Models, stays on\./);
    assert.ok(join.FS.files.has(HD_AT));
    join.jkGraphicsPacks = ['JK HD Models', 'JKE'];
    assert.equal(join.jkMods.describe(''), 'Your graphics packs stay on');
});

test('a local sound pack stays out of the host fingerprint and survives changing mods', async () => {
    const path = '/jk1/mods/001-JKHDsnd.gob';
    const pack = makeGob([{ name: 'sound\\test.wav', bytes: randomBytes(100) }]);
    const tab = await makeTab({ files: { ...retailInstall, [path]: pack } });
    // The picker has already checked the archive and staged it in mods/.
    tab.jkGraphicsPacks = ['JKHDsnd'];
    tab.jkHasSoundPack = true;
    assert.equal(tailOf(tab), '');
    assert.equal(tab.jkMods.describe(''), 'Your local pack stays on');
    const plain = await makeTab({ files: { ...retailInstall } });
    const link = connect(plain, tab);
    tab.jkMods.fetch(tailOf(plain));
    assert.equal(await waitMod(tab), STATE_READY);
    assert.equal(link.log.length, 0);
    const host = await sbxHost();
    connect(host, tab);
    host.jkMods.host();
    await settle();
    const shown = notices(tab);
    tab.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(tab), STATE_RESTART);
    const next = tab.jkMods.restart();
    assert.deepEqual(Object.keys(filesUnder(tab, '/jk1/' + next)).sort(), sbxWanted);
    assert.match(shown.at(-1).text, /Your local pack, JKHDsnd, stays on/);
    assert.deepEqual(tab.FS.files.get(path), new Uint8Array(pack));
});

// ---- The MotS Remastered pack, which the engine loads from mods/ for
// whoever has it.

const motsRetail = {
    '/mots/resource/Jkmres.goo': makeGob([{ name: 'cog\\kyle_m.cog', bytes: randomBytes(900) }]),
    '/mots/episode/JKM_MP.goo': makeGob([{ name: 'jkl\\m1.jkl', bytes: randomBytes(500) }]),
};
const remaster = makeGob([
    { name: 'cog\\kyle_m.cog', bytes: randomBytes(1200) },
    { name: 'mat\\bry_e11.mat', bytes: randomBytes(3000) },
]);
const remasterOther = makeGob([
    { name: 'cog\\kyle_m.cog', bytes: randomBytes(1200) },
    { name: 'mat\\bry_e11.mat', bytes: randomBytes(3000) },
]);
const PACK_AT = '/mots/mods/JKMRemasteredAssets.goo';
const PACK_OFF = '/mots/jkpack-off/JKMRemasteredAssets.goo';
const packFp = bytes => sha(bytes).slice(0, 32);

function motsTab({ pack = null, at = PACK_AT, extra = {}, args = [], folders = [], watchPack } = {}) {
    const files = { ...motsRetail, ...extra };
    if (pack)
        files[at] = pack;
    return makeTab({ files, cwd: '/mots', args: ['-motsCompat', ...args], folders, watchPack });
}

// The reason a job gave up, from the line maps.js logs for it.
async function failure(tab, tail) {
    const lines = [];
    const log = console.log;
    console.log = (...a) => { lines.push(a.join(' ')); };
    try {
        tab.jkMods.fetch(tail);
        assert.equal(await waitMod(tab), STATE_FAILED);
    } finally {
        console.log = log;
    }
    const m = lines.map(l => / not installed: (\S+)$/.exec(l)).find(Boolean);
    return m && m[1];
}

test('a MotS player\'s Remastered pack is fingerprinted before the engine starts, and named in the lobby tail', async () => {
    const host = await motsTab({ pack: remaster });
    assert.deepEqual(host.jkMods.lib.parseTail(tailOf(host)), { fp: null, name: null, pack: packFp(remaster) });
    assert.equal(tailOf(await motsTab()), '');
    // In resource/, where the engine loads every GOB from too, and spelled any way.
    const inRes = await motsTab({ pack: remaster, at: '/mots/resource/jkmremasteredassets.GOO' });
    assert.equal(inRes.jkMods.lib.parseTail(tailOf(inRes)).pack, packFp(remaster));
    // Jedi Knight has no such pack.
    assert.equal(tailOf(await makeTab({ files: { ...retailInstall, '/jk1/mods/JKMRemasteredAssets.goo': remaster } })), '');
});

test('a game watching a match played without the Remastered pack starts without its own; one with it, with it', async () => {
    const off = await motsTab({ pack: remaster, watchPack: false });
    assert.equal(tailOf(off), '', 'so its lobby tail is the match\'s');
    assert.equal(off.FS.files.get(PACK_AT), undefined, 'out of where the engine loads it from');
    assert.deepEqual(off.FS.files.get(PACK_OFF), new Uint8Array(remaster));
    assert.equal(off.jkWatchPack, undefined, 'taken once');
    const on = await motsTab({ pack: remaster, watchPack: true });
    assert.equal(on.jkMods.lib.parseTail(tailOf(on)).pack, packFp(remaster));
    assert.deepEqual(on.FS.files.get(PACK_AT), new Uint8Array(remaster));
    // Nothing to leave out.
    assert.equal(tailOf(await motsTab({ watchPack: false })), '');
});

test('a joiner without the host\'s Remastered pack is told to add it, and nothing is sent', async () => {
    const host = await motsTab({ pack: remaster });
    const join = await motsTab();
    const link = connect(host, join);
    host.jkMods.host();
    await settle();
    assert.equal(join.jkMods.describe(tailOf(host)), 'Needs the MotS Remastered pack');
    assert.equal(await failure(join, tailOf(host)), 'pack-missing');
    assert.equal(link.log.length, 0);
});

test('a joiner with another version of the Remastered pack is told so', async () => {
    const host = await motsTab({ pack: remaster });
    const join = await motsTab({ pack: remasterOther });
    connect(host, join);
    assert.equal(join.jkMods.describe(tailOf(host)), "Needs the host's version of the Remastered pack");
    assert.equal(await failure(join, tailOf(host)), 'pack-other');
    assert.ok(join.FS.files.has(PACK_AT));
});

test('players with the same Remastered pack just join', async () => {
    const host = await motsTab({ pack: remaster });
    const join = await motsTab({ pack: remaster });
    const link = connect(host, join);
    assert.equal(join.jkMods.describe(tailOf(host)), 'Remastered pack');
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_READY);
    assert.equal(link.log.length, 0);
});

test('a joiner restarts without the Remastered pack for a host without it, and with it again for one with it', async () => {
    const plainHost = await motsTab();
    const packHost = await motsTab({ pack: remaster });
    const join = await motsTab({ pack: remaster });
    connect(plainHost, join);
    assert.equal(join.jkMods.describe(''), 'No Remastered pack (the game restarts without it)');
    join.jkMods.fetch(tailOf(plainHost));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), '');
    assert.ok(!join.FS.files.has(PACK_AT), 'still where the engine loads it');
    assert.deepEqual(join.FS.files.get(PACK_OFF), new Uint8Array(remaster));
    assert.equal(tailOf(join), '');
    assert.equal(join.jkMods.describe(''), '');
    join.jkMods.fetch(tailOf(plainHost));
    assert.equal(await waitMod(join), STATE_READY);

    connect(packHost, join);
    assert.equal(join.jkMods.describe(tailOf(packHost)), 'Remastered pack (the game restarts to load it)');
    join.jkMods.fetch(tailOf(packHost));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), '');
    assert.deepEqual(join.FS.files.get(PACK_AT), new Uint8Array(remaster));
    assert.ok(!join.FS.files.has(PACK_OFF));
    assert.equal(tailOf(join), tailOf(packHost));
});

test('the Remastered pack goes with the host\'s mod, both ways', async () => {
    const modFiles = { 'm.goo': modGob, 'cog/x.cog': randomBytes(4000) };
    const modHost = await motsTab({
        extra: install('jkmods/0-M', modFiles, '/mots'),
        args: ['-path', 'jkmods/0-M'], folders: [{ name: 'M', path: 'jkmods/0-M' }],
    });
    const join = await motsTab({ pack: remaster });
    connect(modHost, join);
    modHost.jkMods.host();
    await settle();
    assert.equal(join.jkMods.describe(tailOf(modHost)), 'Mod: M, no Remastered pack (the game restarts)');
    join.jkMods.fetch(tailOf(modHost));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), 'netmods/' + modHost.jkMods.current().fp.slice(0, 16));
    assert.ok(join.FS.files.has(PACK_OFF));
    assert.equal(tailOf(join), tailOf(modHost));

    // Back to a host with the pack and no mod: off the mod, on the pack.
    const packHost = await motsTab({ pack: remaster });
    connect(packHost, join);
    assert.equal(join.jkMods.describe(tailOf(packHost)), 'No mod, Remastered pack (the game restarts)');
    join.jkMods.fetch(tailOf(packHost));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.restart(), '');
    assert.ok(join.FS.files.has(PACK_AT));
    assert.equal(tailOf(join), tailOf(packHost));
});

test('the console\'s gameinfo names what the game runs as the lobby names a match\'s mod', async () => {
    assert.equal((await makeTab({ files: { ...retailInstall } })).jkMods.runningName(), '');
    assert.equal((await sbxHost()).jkMods.runningName(), 'SBX');
    assert.equal((await motsTab({ pack: remaster })).jkMods.runningName(), 'Remastered pack');
    assert.equal((await motsTab()).jkMods.runningName(), '');
    const both = await motsTab({
        pack: remaster, extra: install('jkmods/0-M', { 'm.goo': modGob }, '/mots'),
        args: ['-path', 'jkmods/0-M'], folders: [{ name: 'M', path: 'jkmods/0-M' }],
    });
    assert.equal(both.jkMods.runningName(), 'M, Remastered pack');

    // A joiner runs the host's after the restart, and nothing before it.
    const host = await sbxHost();
    const join = await makeTab({ files: { ...retailInstall } });
    connect(host, join);
    host.jkMods.host();
    await settle();
    join.jkMods.fetch(tailOf(host));
    assert.equal(await waitMod(join), STATE_RESTART);
    assert.equal(join.jkMods.runningName(), '');
    join.jkMods.restart();
    assert.equal(join.jkMods.runningName(), 'SBX');
});

// ---- Watching a match (viewFetch): the host's mod without asking the host.

const sbxPack = () => makeTab({ files: { ...install('m', sbxFiles) } }).then(t => t.jkMods.lib.pack('/jk1/m').bytes);

test('a game watching a match played with a mod it has under another name restarts into it, asking nobody', async () => {
    const host = await sbxHost();
    const watcher = await makeTab({
        files: { ...retailInstall, ...install('jkmods/0-Sabers', sbxFiles) },
        folders: [{ name: 'Sabers', path: 'jkmods/0-Sabers' }],
    });
    watcher.jkMods.viewFetch(tailOf(host), '', () => {});
    assert.equal(await waitMod(watcher), STATE_RESTART);
    assert.equal(watcher.jkMods.restart(), 'jkmods/0-Sabers');
    assert.equal(watcher.jkMods.current().fp, host.jkMods.current().fp);
    assert.equal(watcher.jkNet, undefined, 'nothing to send through');
    // Already on it: nothing to do.
    watcher.jkMods.viewFetch(tailOf(host), '', () => {});
    assert.equal(await waitMod(watcher), STATE_READY);
    // A match played without a mod: it restarts without its own.
    watcher.jkMods.viewFetch('', '', () => {});
    assert.equal(await waitMod(watcher), STATE_RESTART);
    assert.equal(watcher.jkMods.restart(), '');
    assert.equal(watcher.jkMods.current(), null);
});

test('a game watching gets the host\'s mod from the Mod Library when the keyframe names it, and only the host\'s version', async () => {
    const host = await sbxHost();
    const fp = host.jkMods.current().fp;
    const bytes = await sbxPack();
    assert.equal(sha(bytes), fp);
    const asked = [], progress = [];
    const watcher = await makeTab({ files: { ...retailInstall } });
    watcher.jkModLibrary = {
        viewGet: async (game, id, onProgress, signal) => {
            asked.push([game, id, signal instanceof AbortSignal]);
            onProgress(5, 10);
            return { fp, bytes };
        },
    };
    watcher.jkMods.viewFetch(tailOf(host), '634', (d, t) => progress.push([d, t]));
    assert.equal(await waitMod(watcher), STATE_RESTART);
    assert.deepEqual(asked, [['jk1', '634', true]]);
    assert.deepEqual(progress, [[5, 10]]);
    const path = watcher.jkMods.restart();
    assert.equal(path, 'netmods/' + fp.slice(0, 16));
    assert.deepEqual(filesUnder(watcher, '/jk1/' + path)['cog/sabers.cog'], Buffer.from(sabers));

    // The library's copy is another version, it can't be got, or it's gone.
    async function why(viewGet) {
        const w = await makeTab({ files: { ...retailInstall } });
        w.jkModLibrary = { viewGet };
        const log = console.log;
        console.log = () => {};
        try {
            w.jkMods.viewFetch(tailOf(host), '634', () => {});
            assert.equal(await waitMod(w), STATE_FAILED);
        } finally {
            console.log = log;
        }
        return w.jkMods.viewError();
    }
    assert.match(await why(async () => ({ fp: 'ab'.repeat(32), bytes })), /Mod Library's copy of SBX isn't the version this match is played with/);
    assert.match(await why(async () => { throw new Error('offline'); }), /Mod Library couldn't be reached to get SBX/);
    assert.match(await why(async () => null), /played with SBX, which your game doesn't have and the Mod Library doesn't either/);
});

test('a game watching a match played with a mod it can\'t get says how to get it, and nothing changes', async () => {
    const host = await sbxHost();
    const watcher = await makeTab({ files: { ...retailInstall } });
    const log = console.log;
    console.log = () => {};
    try {
        watcher.jkMods.viewFetch(tailOf(host), '', () => {});
        assert.equal(await waitMod(watcher), STATE_FAILED);
    } finally {
        console.log = log;
    }
    assert.match(watcher.jkMods.viewError(), /put the same mod in your game folder, or join a match played with it once/);
    assert.equal(watcher.jkMods.restart(), '', 'no restart was set up');
    assert.equal(watcher.jkMods.current(), null);
    // A tail it can't read.
    const odd = await makeTab({ files: { ...retailInstall } });
    console.log = () => {};
    try {
        odd.jkMods.viewFetch('4a4b4d44ff', '', () => {});
        assert.equal(await waitMod(odd), STATE_FAILED);
    } finally {
        console.log = log;
    }
    assert.match(odd.jkMods.viewError(), /can't read/);
});

test('a game watching restarts with or without the Remastered pack as the match is played, with the mod', async () => {
    const packHost = await motsTab({ pack: remaster });
    const off = await motsTab({ pack: remaster, watchPack: false });
    off.jkMods.viewFetch(tailOf(packHost), '', () => {});
    assert.equal(await waitMod(off), STATE_RESTART);
    assert.equal(off.jkMods.restart(), '');
    assert.ok(off.FS.files.has(PACK_AT));
    assert.equal(tailOf(off), tailOf(packHost));
    const none = await motsTab();
    const log = console.log;
    console.log = () => {};
    try {
        none.jkMods.viewFetch(tailOf(packHost), '', () => {});
        assert.equal(await waitMod(none), STATE_FAILED);
    } finally {
        console.log = log;
    }
    assert.match(none.jkMods.viewError(), /Remastered pack, which your game folder doesn't have/);
});

// The match's feed (jkdf2mp-bb-server's src/feed.js) as the host's game
// and a game watching reach it over https: parts kept by key, put with the
// host's token, and a game watching asking the host's game for its mod.
function makeFeed(host, { refuse = 0 } = {}) {
    const feed = { parts: new Map(), asks: [], puts: [], gets: 0, url: 'https://lobby.test/feed/7', token: 'ab'.repeat(16) };
    feed.fetch = async (url, opts = {}) => {
        const m = /^https:[/][/]lobby[.]test[/]feed[/]7[/]mod[/]([0-9a-f]{64})[/](info|[0-9]+)([?]up=([0-9a-f]+))?$/.exec(url);
        if (!m)
            return { ok: false, status: 404 };
        const key = m[1] + '/' + m[2];
        if ((opts.method || 'GET') === 'PUT') {
            feed.puts.push(m[2]);
            if (refuse)
                return { ok: false, status: refuse };
            if (m[4] !== feed.token)
                return { ok: false, status: 403 };
            feed.parts.set(key, new Uint8Array(opts.body));
            return { ok: true, status: 200 };
        }
        feed.gets++;
        const b = feed.parts.get(key);
        return b ? { ok: true, status: 200, arrayBuffer: async () => b.slice().buffer } : { ok: false, status: 404 };
    };
    feed.src = {
        url: feed.url,
        ask: fp => {
            feed.asks.push(fp);
            if (host)
                feed.up = host.jkMods.feedUp(feed.url + '?up=' + feed.token, fp, () => !feed.gone);
        }
    };
    return feed;
}

async function withFetch(fetch, fn) {
    const real = globalThis.fetch, log = console.log;
    globalThis.fetch = fetch;
    console.log = (...a) => { if (process.env.VERBOSE) log(...a); };
    try {
        return await fn();
    } finally {
        globalThis.fetch = real;
        console.log = log;
    }
}

test('a game watching gets a mod only the host has from the host\'s game, by way of the feed, without original game files', async () => {
    const host = await sbxHost();
    host.jkMods.host();
    await settle();
    const fp = host.jkMods.current().fp;
    const feed = makeFeed(host);
    const watcher = await makeTab({ files: { ...retailInstall } });
    const progress = [];
    await withFetch(feed.fetch, async () => {
        watcher.jkMods.viewFetch(tailOf(host), '', (d, t, from) => progress.push([d, t, from]), feed.src);
        assert.equal(await waitMod(watcher, 30000), STATE_RESTART);
    });
    assert.deepEqual(feed.asks, [fp], 'asked once');
    assert.equal(feed.up, true);
    const path = watcher.jkMods.restart();
    assert.equal(path, 'netmods/' + fp.slice(0, 16));
    const got = filesUnder(watcher, '/jk1/' + path);
    assert.deepEqual(Object.keys(got).sort(), sbxWanted);
    for (const rel of sbxWanted)
        assert.deepEqual(got[rel], Buffer.from(sbxFiles[rel]), rel);
    // What went up: the info, then its blocks, none with original game files.
    const info = JSON.parse(new TextDecoder().decode(feed.parts.get(fp + '/info')));
    assert.equal(info.status, 'ok');
    assert.equal(info.sha256, fp);
    assert.equal(info.parts, Math.ceil(info.streamSize / (1024 * 1024)));
    assert.deepEqual(feed.puts, ['info', ...Array.from({ length: info.parts }, (_, i) => String(i))]);
    for (const [key, b] of feed.parts)
        assert.ok(!contains(b, retailA) && !contains(b, retailB) && !contains(b, retailEp), 'original game file bytes in ' + key);
    assert.deepEqual(progress[0], [0, 0, 'host'], 'asking the host first');
    assert.deepEqual(progress.at(-1), [info.streamSize, info.streamSize, 'host']);
    // Saved here for next time, like a mod from a joined game.
    const again = await makeTab({ files: { ...retailInstall }, idb: watcher.idb });
    await withFetch(async () => assert.fail('fetched'), async () => {
        again.jkMods.viewFetch(tailOf(host), '', () => {}, feed.src);
        assert.equal(await waitMod(again), STATE_RESTART);
    });
    // Another game watching finds it on the feed, and asks nobody.
    const other = await makeTab({ files: { ...retailInstall } });
    await withFetch(feed.fetch, async () => {
        other.jkMods.viewFetch(tailOf(host), '', () => {}, feed.src);
        assert.equal(await waitMod(other, 30000), STATE_RESTART);
    });
    assert.deepEqual(feed.asks, [fp]);
    // The host's game sends it once for that feed, and not another mod.
    assert.equal(host.jkMods.feedUp(feed.url + '?up=' + feed.token, fp, () => true), false);
    assert.equal(host.jkMods.feedUp(feed.url + '?up=' + feed.token, 'cd'.repeat(32), () => true), false);
});

test('a game watching falls back on the host\'s game when the Mod Library can\'t give it the mod', async () => {
    const host = await sbxHost();
    host.jkMods.host();
    await settle();
    const feed = makeFeed(host);
    const watcher = await makeTab({ files: { ...retailInstall } });
    watcher.jkModLibrary = { viewGet: async () => { throw new Error('offline'); } };
    const from = new Set();
    await withFetch(feed.fetch, async () => {
        watcher.jkMods.viewFetch(tailOf(host), '634', (d, t, f) => from.add(f), feed.src);
        assert.equal(await waitMod(watcher, 30000), STATE_RESTART);
    });
    assert.deepEqual([...from], ['host']);
    assert.equal(watcher.jkMods.restart(), 'netmods/' + host.jkMods.current().fp.slice(0, 16));
});

test('a host\'s game that can\'t send its mod says why, and a feed that won\'t take it stops it', async () => {
    // Its mod files changed after it started: the feed is told, and the game
    // watching says so.
    const host = await sbxHost();
    const fp = host.jkMods.current().fp;
    host.FS.files.set('/jk1/jkmods/0-SBX/cog/sabers.cog', randomBytes(100));
    host.jkMods.host();
    await settle(200);
    const feed = makeFeed(host);
    const watcher = await makeTab({ files: { ...retailInstall } });
    await withFetch(feed.fetch, async () => {
        watcher.jkMods.viewFetch(tailOf(host), '', () => {}, feed.src);
        assert.equal(await waitMod(watcher, 30000), STATE_FAILED);
    });
    assert.deepEqual(JSON.parse(new TextDecoder().decode(feed.parts.get(fp + '/info'))).status, 'changed');
    assert.match(watcher.jkMods.viewError(), /The host's mod files changed after their game started/);
    assert.equal(watcher.jkMods.restart(), '');
    // A feed that refuses (it ended, or isn't this game's): one try, then no more.
    const host2 = await sbxHost();
    host2.jkMods.host();
    await settle();
    const refusing = makeFeed(host2, { refuse: 403 });
    await withFetch(refusing.fetch, async () => {
        assert.equal(host2.jkMods.feedUp(refusing.url + '?up=' + refusing.token, fp, () => true), true);
        await settle(300);
    });
    assert.deepEqual(refusing.puts, ['info']);
    // No mod, or no token in the address: nothing.
    const plain = await makeTab({ files: { ...retailInstall } });
    assert.equal(plain.jkMods.feedUp(feed.url + '?up=' + feed.token, fp, () => true), false);
    assert.equal(host2.jkMods.feedUp(feed.url, fp, () => true), false);
});

test('a game watching a server that doesn\'t send mods (feed no-files) stops asking at once and says why', async () => {
    const host = await sbxHost();
    host.jkMods.host();
    await settle();
    const feed = makeFeed(null);
    // The feed answers the first ask with "feed no-files" (an Imperial relay
    // server's, jkdf2mp-bb-server's src/feed.js hostTakes).
    let refused = false;
    feed.src.ask = fp => { feed.asks.push(fp); refused = true; };
    feed.src.refused = () => refused;
    const watcher = await makeTab({ files: { ...retailInstall } });
    const began = Date.now();
    await withFetch(feed.fetch, async () => {
        watcher.jkMods.viewFetch(tailOf(host), '', () => {}, feed.src);
        assert.equal(await waitMod(watcher, 10000), STATE_FAILED);
    });
    assert.ok(Date.now() - began < 8000, 'not the 90 s a silent host gets');
    assert.equal(feed.asks.length, 1, 'asked once');
    assert.match(watcher.jkMods.viewError(), /This server doesn't send its mods to spectators yet/);
});

test('a host whose mod the Mod Library saved names the library\'s id for it (libId)', async () => {
    const idb = makeIDB();
    const bytes = await sbxPack();
    const fp = sha(bytes);
    const saver = await makeTab({ files: { ...retailInstall }, idb });
    await saver.jkMods.library.save('jk1', 'SBX', 'gob', fp, bytes, { lib: 634, title: 'SBX' });
    const host = await makeTab({ files: { ...retailInstall }, idb, args: ['-path', 'netmods/' + fp.slice(0, 16)] });
    await settle();
    assert.equal(host.jkMods.current().fp, fp);
    assert.equal(host.jkMods.libId(), '634');
    // Its own folder with the same files: the same mod, so the same id.
    const own = await makeTab({ files: { ...retailInstall, ...install('jkmods/0-SBX', sbxFiles) }, idb,
                                args: ['-path', 'jkmods/0-SBX'], folders: [{ name: 'SBX', path: 'jkmods/0-SBX' }] });
    await settle();
    assert.equal(own.jkMods.libId(), '634');
    // None the library saved, or no mod.
    assert.equal((await sbxHost()).jkMods.libId(), '');
    assert.equal((await makeTab({ files: { ...retailInstall } })).jkMods.libId(), '');
});

let failed = 0;
for (const t of tests) {
    try {
        await t.fn();
        console.log('ok   ' + t.name);
    } catch (e) {
        failed++;
        console.log('FAIL ' + t.name + '\n' + (e.stack || e));
    }
}
console.log(failed ? `${failed} of ${tests.length} failed` : `all ${tests.length} passed`);
process.exit(failed ? 1 : 0);
