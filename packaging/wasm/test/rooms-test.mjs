// Tests for the room list in packaging/wasm/index.html: every room opens a
// room window, Jedi Knight's rooms Nar Shaddaa's and the Sith rooms Sith:
// Asteroid's, since the lobby keeps one room for each game, and the Free Demo
// Room its own, for the free demo's games. And for how many
// tables a room window shows: at least nine, more as games fill them. In Node:
// node packaging/wasm/test/rooms-test.mjs
//
// The room list and the code that wires it up are taken from index.html as
// they are; the document and the room window are made up by the test.

import { readFileSync, existsSync } from 'node:fs';
import { createHash } from 'node:crypto';
import assert from 'node:assert/strict';

const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
function cut(from, to) {
    const a = html.indexOf(from), b = html.indexOf(to, a);
    assert.ok(a > 0 && b > a, 'index.html has ' + from);
    return html.substring(a, b);
}
const ROOMS = new Function(cut('      var ROOMS = {', "      var room = document.getElementById('room');") +
    'return ROOMS;')();
const wiring = cut("      document.querySelectorAll('[data-room], [data-opens-room]')",
                   "      if (typeof ResizeObserver === 'function') {");

// Each room in the list, under its group's heading: its name (the link-
// button in its row), its data- attributes, and the Enter room button beside
// it, which must open the same room. The live counts sit in the headings
// ([data-a2-count]), one per game, filled in by the A2 script.
function roomList() {
    return cut('id="rooms"', '<!-- Watch:');
}
function roomButtons() {
    const list = roomList();
    const out = [];
    let heading = '';
    const attrs = s => {
        const dataset = {};
        for (const a of s.matchAll(/data-([a-z0-9-]+)(?:="([^"]*)")?/g))
            dataset[a[1].replace(/-([a-z0-9])/g, (_, c) => c.toUpperCase())] = a[2] ?? '';
        return dataset;
    };
    for (const m of list.matchAll(/<section class="a2-win"[^>]*>\s*<h2>([^<]*)<|<li>([\s\S]*?)<\/li>/g)) {
        if (m[1] !== undefined) { heading = m[1].trim(); continue; }
        const buttons = [...m[2].matchAll(/<button([^>]*)>([\s\S]*?)<\/button>/g)];
        const name = buttons.find(b => /class="link-button"/.test(b[1]));
        const enter = buttons.find(b => /class="a2-btn small"/.test(b[1]));
        assert.ok(name && enter, 'each room row has its name and an Enter room button');
        out.push({ heading, dataset: attrs(name[1]), enter: attrs(enter[1]),
                   haspopup: /aria-haspopup="dialog"/.test(name[1]) && /aria-haspopup="dialog"/.test(enter[1]),
                   name: name[2].trim() });
    }
    return out;
}

// The page's click wiring run on made-up buttons: the room each one opens.
function clicked(buttons) {
    const opened = [];
    const els = buttons.map(b => ({
        dataset: b.dataset, listeners: {},
        addEventListener(type, fn) { this.listeners[type] = fn; },
        matches(sel) {
            return sel.split(',').some(s => {
                const key = s.trim().replace(/^\[data-|\]$/g, '').replace(/-([a-z])/g, (_, c) => c.toUpperCase());
                return key in this.dataset;
            });
        }
    }));
    const document = { querySelectorAll: sel => els.filter(e => e.matches(sel)) };
    // (The pictures' idle fetch waits for a load event that never comes.)
    const window = { addEventListener() {} };
    new Function('document', 'openRoom', 'room', 'roomGames', 'window', wiring)(document, key => opened.push(key), {}, {}, window);
    return els.map((e, i) => {
        opened.length = 0;
        if (e.listeners.click) e.listeners.click();
        return { name: buttons[i].name, opened: opened.slice() };
    });
}

const tests = [];
function test(name, fn) { tests.push({ name, fn }); }

const GAME_OF_HEADING = { 'Standard Rooms': 'jk1', 'Capture the Flag Rooms': 'jk1', 'Mysteries of the Sith Rooms': 'mots',
                          'Free Demo Room': 'jk1' };
const ROOM_OF_HEADING = { 'Standard Rooms': 'nar-shaddaa', 'Capture the Flag Rooms': 'nar-shaddaa',
                          'Mysteries of the Sith Rooms': 'sith-asteroid', 'Free Demo Room': 'bespin-demo' };

function rooms() {
    return roomButtons();
}

test('the list has the rooms it always had, and the Free Demo Room', () => {
    assert.deepEqual(roomButtons().map(b => b.name), [
        'Nar Shaddaa', 'The Cantina', 'Sulon', 'Bespin', 'Canyon Oasis', 'Dark Palace',
        'CTF Room 1', 'CTF Room 2', 'Sith: Asteroid', 'Sith: Altyr 5', 'Bespin Mining Station']);
    assert.equal(roomButtons().at(-1).heading, 'Free Demo Room');
    // The free demo starts from Play's hero line, not from a window.
    const demo = /<button([^>]*data-play-demo[^>]*)>/.exec(cut('data-panel="play"', 'id="rooms"'));
    assert.ok(demo, 'Play has a Play the free demo button');
    assert.ok(!/data-room|data-opens-room/.test(demo[1]), 'the demo button starts the demo, not a window');
    assert.ok(ROOMS['bespin-demo'].demo && !ROOMS['nar-shaddaa'].demo && !ROOMS['sith-asteroid'].demo,
              "only the Free Demo Room's games are the demo's");
});

test("every room opens its game's room window", () => {
    const buttons = rooms();
    const opens = clicked(buttons);
    buttons.forEach((b, i) => {
        const game = GAME_OF_HEADING[b.heading], key = ROOM_OF_HEADING[b.heading];
        assert.ok(game, b.name + ' is under a known heading');
        assert.deepEqual(opens[i].opened, [key], b.name + ' opens ' + key);
        assert.equal(b.enter.opensRoom, b.dataset.opensRoom, b.name + "'s Enter room opens the same room");
        assert.equal(ROOMS[key].game, game, key + ' is ' + game + "'s room");
        assert.ok(b.haspopup, b.name + ' says it opens a window');
        assert.ok(!('play' in b.dataset), b.name + ' does not skip the window for the folder prompt');
    });
});

test('each game shows its live count once per group heading, and every room is one the page has', () => {
    const counts = [...roomList().matchAll(/data-a2-count="([a-z0-9]+)"/g)].map(m => m[1]);
    // Two spans per heading: the desktop one and the phone one.
    assert.deepEqual(counts, ['jk1', 'jk1', 'mots', 'mots', 'demo', 'demo']);
    assert.ok(!/data-room=/.test(roomList()), 'no old [data-room] buttons are left in the list');
    roomButtons().forEach(b => assert.ok(b.dataset.opensRoom in ROOMS, b.name + ' opens a room the page has'));
});

// Game Rooms as three cards (Antonio, 2026-12-13): Nar Shaddaa, Sith: Altyr 5
// and the Free Demo Room, the three windows the lobby keeps. The other rooms
// stay in the page, parked behind #rooms' data-rooms="three".
function roomCards() {
    return [...roomList().matchAll(/<section class="a2-win a2-room-card"[^>]*>([\s\S]*?)<\/section>/g)].map(m => {
        const enter = /<button([^>]*)>Enter room<\/button>/.exec(m[1]);
        return { name: /<h2><span[^>]*>([^<]*)<\/span>/.exec(m[1])[1], enter: enter && enter[1],
                 live: /data-a2-room-live="([a-z0-9]+)"/.exec(m[1])?.[1], on: /data-a2-room-on="([a-z0-9]+)"/.exec(m[1])?.[1],
                 pic: /<img src="([^"]+)"/.exec(m[1])?.[1] };
    });
}

test('Game Rooms shows three rooms, one card for each room window, and parks the rest', () => {
    assert.ok(/<section class="a2-col a2-rooms" id="rooms"[^>]*data-rooms="three"/.test(html), 'the switch says three');
    assert.ok(html.includes('#rooms[data-rooms="three"] .a2-rooms-all, #rooms:not([data-rooms="three"]) .a2-rooms-three { display: none; }'),
              'the switch shows one set and hides the other');
    const cards = roomCards();
    assert.deepEqual(cards.map(c => c.name), ['Nar Shaddaa', 'Sith: Altyr 5', 'Bespin Mining Station']);
    const keys = ['nar-shaddaa', 'sith-asteroid', 'bespin-demo'], games = ['jk1', 'mots', 'demo'];
    cards.forEach((c, i) => {
        assert.ok(c.enter && c.enter.includes('data-opens-room="' + keys[i] + '"'), c.name + "'s Enter room opens " + keys[i]);
        assert.ok(c.enter.includes('aria-haspopup="dialog"'), c.name + ' says it opens a window');
        assert.equal(ROOMS[keys[i]].name, c.name, 'its window is named as its card');
        assert.equal(c.live, games[i], c.name + ' counts ' + games[i]);
        assert.equal(c.on, games[i], c.name + "'s picture counts " + games[i] + "'s games");
        assert.equal(c.pic, pictures[keys[i]], c.name + ' shows the picture from inside its window');
    });
    // The parked list is the whole list as it was, inside .a2-rooms-all.
    assert.ok(/<section class="a2-win a2-rooms-win a2-rooms-all"/.test(roomList()), 'the old list is parked, not gone');
    assert.equal(roomButtons().length, 11);
});

test('the whole card opens its room, and the live counts fill each card', () => {
    assert.ok(html.includes("var row = ev.target.closest('.a2-roomlist li, .a2-room-card');"), "a card's click opens its room");
    assert.ok(/#zone \.a2-room-card:hover, #zone \.a2-room-card:focus-within \{ border-color: var\(--a-acc\);\s*box-shadow: 0 0 0 2px var\(--a-acc\)/.test(html),
              'pointing at a card rings it in gold all the way round');
    const live = cut("        document.querySelectorAll('[data-a2-room-live]')", '        // Join and Host.');
    const run = (s, playing, n, demo, demoN) => {
        const els = ['jk1', 'mots', 'demo'].map(k => ({ dataset: { a2RoomLive: k }, textContent: '',
                                                        previousElementSibling: { on: null, classList: { toggle(c, v) { this.p.on = !v; }, p: null } } }));
        els.forEach(e => { e.previousElementSibling.classList.p = e.previousElementSibling; });
        const ons = ['jk1', 'mots', 'demo'].map(k => ({ dataset: { a2RoomOn: k }, hidden: true, textContent: '' }));
        const document = { querySelectorAll: sel => sel === '[data-a2-room-live]' ? els : ons };
        const plural = (x, one, many) => x + ' ' + (x === 1 ? one : many);
        new Function('document', 's', 'playing', 'n', 'demo', 'demoN', 'online', 'plural', live)(
            document, s, playing, n, demo, demoN, 'Connecting…', plural);
        return { text: els.map(e => e.textContent), lit: els.map(e => e.previousElementSibling.on),
                 on: ons.map(e => e.hidden ? '' : e.textContent) };
    };
    assert.deepEqual(run({}, { jk1: 5, mots: 0 }, { jk1: 2, mots: 0 }, 2, 1), {
        text: ['5 playing · 2 games', 'Nobody in a game right now', '2 playing · 1 game'],
        lit: [true, false, true], on: ['2 games on', '', '1 game on'] });
    assert.deepEqual(run(null, { jk1: 0, mots: 0 }, { jk1: 0, mots: 0 }, 0, 0).text, ['Connecting…', 'Connecting…', 'Connecting…']);
});

// The room window's tables: the games' and the open ones fillTables adds,
// with the page's tableSlots and ROOM_MIN_TABLES, on a made-up grid. It has
// cols columns, in a room body laid out as the page's CSS would (stacked: a
// column, who's on under the tables, as on a phone).
const minTables = Number(/var ROOM_MIN_TABLES = (\d+);/.exec(html)?.[1]);
const fill = cut('      function tableSlots(', '      function gameList(');
function makeRoom(n) {
    const children = Array.from({ length: n }, () => ({ className: 'table' }));
    const ul = {
        children,
        querySelectorAll: sel => {
            assert.equal(sel, '.table.empty');
            return children.filter(c => c.className === 'table empty').map(c => ({
                remove() { children.splice(children.indexOf(c), 1); }
            }));
        },
        append(c) { children.push(c); }
    };
    const body = {};
    const room = { cols: 3, stacked: false, children, lobbyLive: { cols: 0, stacked: false } };
    const getComputedStyle = e => e === ul ? { gridTemplateColumns: Array(room.cols).fill('208px').join(' ') } :
                                 e === body ? { flexDirection: room.stacked ? 'column' : 'row' } : assert.fail('styles of what?');
    room.fillTables = new Function('ROOM_MIN_TABLES', 'roomGames', 'getComputedStyle', 'emptyTable', 'lobbyLive',
                                   fill + 'return fillTables;')(
        minTables, { querySelector: sel => sel === '.tables' ? ul : null, parentNode: body }, getComputedStyle,
        i => ({ className: 'table empty', i }), room.lobbyLive);
    room.count = () => {
        const open = children.filter(c => c.className === 'table empty');
        open.forEach((c, k) => assert.equal(c.i, children.length - open.length + k,
                                            'open tables are numbered on from the games'));
        return { tables: children.length, open: open.length };
    };
    return room;
}
function fillRoom(n, cols, stacked = false) {
    const room = makeRoom(n);
    room.cols = cols;
    room.stacked = stacked;
    room.fillTables(true);
    return room.count();
}

test('a room shows nine tables on a computer, however few games there are', () => {
    assert.equal(minTables, 9);
    for (let n = 0; n <= 8; n++)
        assert.deepEqual(fillRoom(n, 3), { tables: 9, open: 9 - n }, n + ' games in 3 columns');
});

test('the ninth game opens another row of three, and so on', () => {
    assert.deepEqual(fillRoom(9, 3), { tables: 12, open: 3 });
    assert.deepEqual(fillRoom(11, 3), { tables: 12, open: 1 });
    assert.deepEqual(fillRoom(12, 3), { tables: 15, open: 3 });
    assert.deepEqual(fillRoom(14, 3), { tables: 15, open: 1 });
    assert.deepEqual(fillRoom(15, 3), { tables: 18, open: 3 });
});

test('narrower windows beside who\'s on fill their last row, at least nine tables', () => {
    assert.deepEqual(fillRoom(0, 2), { tables: 10, open: 10 });
    assert.deepEqual(fillRoom(9, 2), { tables: 10, open: 1 });
    assert.deepEqual(fillRoom(10, 2), { tables: 12, open: 2 });
    assert.deepEqual(fillRoom(0, 1), { tables: 9, open: 9 });
    assert.deepEqual(fillRoom(9, 1), { tables: 10, open: 1 });
});

test("a phone, who's on under the tables, keeps one open table after the games as before", () => {
    // The rule before nine tables: fill out the last row, always one open.
    const before = (n, cols) => Math.max(cols, Math.ceil((n + 1) / cols) * cols);
    for (const cols of [1, 2, 3])
        for (let n = 0; n <= 12; n++)
            assert.deepEqual(fillRoom(n, cols, true), { tables: before(n, cols), open: before(n, cols) - n },
                             n + ' games in ' + cols + ' columns');
});

test('a redraw replaces the open tables, and a resize redraws them for the new layout', () => {
    const room = makeRoom(1);
    room.fillTables(true);
    room.fillTables(true);
    assert.deepEqual(room.count(), { tables: 9, open: 8 }, 'still nine after a second fill');
    room.fillTables();
    assert.deepEqual(room.count(), { tables: 9, open: 8 }, 'nothing changed, nothing redrawn');
    room.cols = 2;
    room.fillTables();
    assert.deepEqual(room.count(), { tables: 10, open: 9 }, 'two columns');
    room.stacked = true;
    room.fillTables();
    assert.deepEqual(room.count(), { tables: 2, open: 1 }, 'the phone layout, still two columns');
    room.cols = 1;
    room.fillTables();
    assert.deepEqual(room.count(), { tables: 2, open: 1 }, 'one column on a phone');
    room.stacked = false;
    room.cols = 3;
    room.fillTables();
    assert.deepEqual(room.count(), { tables: 9, open: 8 }, 'back to a computer');
});

// The page's resize wiring, on a made-up observer and frames.
test('a resize redraws the tables on the next frame, not while the observer reports it', () => {
    const wire = cut("      if (typeof ResizeObserver === 'function') {",
                     '      // The page watches the lobby while');
    let observer = null, observed = null, frames = [], fills = 0;
    function ResizeObserver(fn) { observer = fn; this.observe = e => { observed = e; }; }
    const requestAnimationFrame = fn => frames.push(fn);
    const room = { open: true }, roomGames = {};
    new Function('ResizeObserver', 'requestAnimationFrame', 'room', 'roomGames', 'fillTables', wire)(
        ResizeObserver, requestAnimationFrame, room, roomGames, () => fills++);
    assert.equal(observed, roomGames, 'it watches the tables\' box');
    observer([]);
    observer([]);
    assert.equal(fills, 0, 'nothing redrawn while it reports');
    assert.equal(frames.length, 1, 'one frame asked for, however many reports');
    frames.shift()();
    assert.equal(fills, 1, 'redrawn on the frame');
    observer([]);
    room.open = false;
    frames.shift()();
    assert.equal(fills, 1, 'not redrawn once the window has closed');
    observer([]);
    assert.equal(frames.length, 0, 'a closed window asks for no frame');
});

// ---- Room pictures: files beside the page, named by their content, asked
// for with the page when the address names a room, and when a player points
// at a room.

const pictures = new Function(cut('      var ROOM_PICTURES = {', '      (function() {') + 'return ROOM_PICTURES;')();
const nPictures = Object.keys(pictures).length;

test('each room picture is a file named by its content, the same in the styles', () => {
    assert.deepEqual(Object.keys(pictures).sort(), Object.keys(ROOMS).sort());
    assert.ok(!/data:image\/(webp|jpeg|png)/.test(html), 'no picture left in the page');
    for (const [key, name] of Object.entries(pictures)) {
        const css = new RegExp('\\.room-games\\[data-room-key="' + key + '"\\] \\{[^}]*--backdrop: url\\("([^"]+)"\\)').exec(html);
        assert.ok(css, key + ' has a picture in the styles');
        assert.equal(css[1], name, key + ': the styles and ROOM_PICTURES name the same file');
        const m = /^rooms\/[a-z-]+\.([0-9a-f]{8})\.(webp|jpg)$/.exec(name);
        assert.ok(m, name + ' is rooms/<room>.<hash>.<type>');
        const file = new URL('../' + name, import.meta.url);
        assert.ok(existsSync(file), name + ' is there');
        assert.equal(createHash('sha256').update(readFileSync(file)).digest('hex').slice(0, 8), m[1], name + "'s name matches its content");
    }
});

test("a link to a room window asks for that room's picture with the page, and nothing else does", () => {
    const head = cut('      var ROOM_PICTURES = {', '    </script>\n    <style>\n      body {');
    for (const [hash, want] of [['#nar-shaddaa', [pictures['nar-shaddaa']]], ['#sith-asteroid', [pictures['sith-asteroid']]],
                                ['#bespin-demo', [pictures['bespin-demo']]],
                                ['', []], ['#rooms', []], ['#bundled', []], ['#__proto__', []], ['#toString', []]]) {
        const links = [];
        const document = { createElement: () => ({}), head: { appendChild: l => links.push(l) } };
        new Function('document', 'location', head)(document, { hash });
        assert.deepEqual(links.map(l => l.href), want, hash || '(none)');
        links.forEach(l => { assert.equal(l.rel, 'preload'); assert.equal(l.as, 'image'); });
    }
});

// The room buttons' wiring and the pictures' idle fetch, as the page has
// them, in a made-up page that is still loading (or has loaded), with or
// without Save-Data and requestIdleCallback. Nothing runs by itself: the
// test fires the load event, the idle callback and the timers, says which
// pictures have come (arrived), opens a room's window (open: a click on its
// room, which marks the window with its key as openRoom does) and starts a
// game (stop: what openPicker calls).
function roomPictureWiring({ readyState = 'loading', saveData, idle = true, watchWindow = false } = {}) {
    const code = cut('      var roomPicturesAsked = {};', "      if (typeof ResizeObserver === 'function') {");
    const asked = [], images = [], dropped = [];
    // An image is complete once it has come or failed (or has no src), and
    // taking its src away stops its download.
    class Image {
        constructor() { this.complete = true; images.push(this); }
        set src(v) { this.url = v; this.complete = false; asked.push({ src: v, priority: this.fetchPriority }); }
        removeAttribute(name) {
            assert.equal(name, 'src');
            if (!this.complete) dropped.push(this.url);
            this.complete = true;
        }
    }
    const arrived = src => images.filter(i => i.url === src).forEach(i => { i.complete = true; });
    const els = rooms().map(b => ({ dataset: b.dataset, listeners: {}, addEventListener(type, fn) { this.listeners[type] = fn; } }));
    const document = { querySelectorAll: () => els, readyState };
    const loads = [], idles = [], timers = [];
    const window = { addEventListener(type, fn) { if (type === 'load') loads.push(fn); } };
    const navigator = saveData === undefined ? {} : { connection: { saveData } };
    const requestIdleCallback = idle ? fn => idles.push(fn) : undefined;
    const setTimeout = (fn, ms) => timers.push({ fn, ms });
    const roomGames = { dataset: {} };
    // As openRoom marks the window with its key and notes the room's window opened.
    const hold = {};
    const openRoom = key => hold.open(key);
    const stop = new Function('document', 'openRoom', 'Image', 'ROOM_PICTURES', 'window', 'navigator', 'requestIdleCallback',
                              'setTimeout', 'roomGames', 'hold', 'watchWindow', code +
                              '\nhold.open = function(key) { roomGames.dataset.roomKey = key; roomWindowsOpened[key] = true; };' +
                              '\nreturn stopRoomPictures;')(
        document, openRoom, Image, pictures, window, navigator, requestIdleCallback, setTimeout, roomGames, hold, watchWindow);
    const run = list => list.splice(0).forEach(f => (f.fn || f)());
    const button = key => els.find(e => (e.dataset.room || e.dataset.opensRoom) === key);
    return { els, asked, loads, idles, timers, dropped, arrived, stop, srcs: () => asked.map(a => a.src),
             load: () => run(loads), idle: () => run(idles), timer: () => run(timers),
             point: key => button(key).listeners.pointerenter(), open: key => button(key).listeners.click() };
}

test("pointing at a room, tabbing to it or touching it asks for its picture once", () => {
    const w = roomPictureWiring(), els = w.els;
    const jk = els.filter(e => (e.dataset.room || e.dataset.opensRoom) === 'nar-shaddaa');
    const mots = els.filter(e => (e.dataset.room || e.dataset.opensRoom) === 'sith-asteroid');
    jk[0].listeners.pointerenter();
    jk[1].listeners.focus();
    jk[2].listeners.touchstart();
    assert.deepEqual(w.srcs(), [pictures['nar-shaddaa']], 'once for Nar Shaddaa, from any of its rooms');
    mots[1].listeners.pointerenter();
    assert.deepEqual(w.srcs(), [pictures['nar-shaddaa'], pictures['sith-asteroid']]);
    assert.deepEqual(w.asked.map(a => a.priority), [undefined, undefined], 'at the usual priority');
    els.forEach(e => assert.equal(typeof e.listeners.click, 'function', 'each still opens its window'));
    w.load();
    w.idle();
    assert.deepEqual(w.srcs().slice(2), [pictures['bespin-demo']], 'the idle fetch asks only for the one not asked for yet');
});

test('once the page has loaded and the browser is idle, every picture is asked for at low priority', () => {
    let w = roomPictureWiring();
    assert.equal(w.loads.length, 1, 'waits for the load event');
    assert.equal(w.idles.length + w.timers.length + w.asked.length, 0, 'nothing before it');
    w.load();
    assert.equal(w.idles.length, 1, 'then for the browser to be idle');
    assert.equal(w.asked.length, 0);
    w.idle();
    assert.deepEqual(w.asked, Object.values(pictures).map(src => ({ src, priority: 'low' })));
    w.els.forEach(e => { e.listeners.pointerenter(); e.listeners.focus(); });
    assert.equal(w.asked.length, nPictures, 'and never again');

    // One pointed at before the browser was idle isn't asked for twice.
    w = roomPictureWiring();
    w.els.find(e => (e.dataset.room || e.dataset.opensRoom) === 'sith-asteroid').listeners.pointerenter();
    w.load();
    w.idle();
    assert.deepEqual(w.srcs(), [pictures['sith-asteroid'], pictures['nar-shaddaa'], pictures['bespin-demo']]);

    // The viewing page in a window of its own (Pop out) shows no room.
    w = roomPictureWiring({ watchWindow: true });
    w.load();
    assert.equal(w.idles.length + w.timers.length + w.asked.length, 0, 'a window of its own fetches none');

    // A page that has already loaded asks for the idle time at once.
    w = roomPictureWiring({ readyState: 'complete' });
    assert.equal(w.loads.length, 0);
    w.idle();
    assert.equal(w.asked.length, nPictures);

    // No requestIdleCallback (Safari): a second after the load event.
    w = roomPictureWiring({ idle: false });
    w.load();
    assert.equal(w.timers.length, 1);
    assert.equal(w.timers[0].ms, 1000);
    w.timer();
    assert.equal(w.asked.length, nPictures);

    // Save-Data off is the same as no Save-Data.
    w = roomPictureWiring({ saveData: false });
    w.load();
    w.idle();
    assert.equal(w.asked.length, nPictures);
});

test('with Save-Data on, only a room pointed at asks for its picture', () => {
    const w = roomPictureWiring({ saveData: true });
    w.load();
    assert.equal(w.idles.length + w.timers.length, 0, 'no idle fetch');
    assert.equal(w.asked.length, 0);
    w.els.find(e => (e.dataset.room || e.dataset.opensRoom) === 'nar-shaddaa').listeners.pointerenter();
    assert.deepEqual(w.srcs(), [pictures['nar-shaddaa']]);
});

test("once a game is starting, the idle fetch doesn't start, and pictures on their way are let go", () => {
    // The folder prompt opens before the page has loaded: nothing after.
    let w = roomPictureWiring();
    w.stop();
    w.load();
    w.idle();
    assert.deepEqual(w.asked, []);
    // After the load event, before the browser is idle (also with no
    // requestIdleCallback): nothing.
    w = roomPictureWiring();
    w.load();
    w.stop();
    w.idle();
    assert.deepEqual(w.asked, []);
    w = roomPictureWiring({ idle: false });
    w.load();
    w.stop();
    w.timer();
    assert.deepEqual(w.asked, []);

    // While the idle fetch is on its way: what hasn't come yet is let go,
    // what has is kept.
    w = roomPictureWiring();
    w.load();
    w.idle();
    assert.equal(w.asked.length, nPictures);
    w.arrived(pictures['nar-shaddaa']);
    w.stop();
    assert.deepEqual(w.dropped, [pictures['sith-asteroid'], pictures['bespin-demo']]);
    // Pointed at again (the prompt closed without a game): the one let go
    // is asked for again, at the usual priority; the one that came isn't.
    w.point('sith-asteroid');
    w.point('nar-shaddaa');
    assert.deepEqual(w.asked.slice(nPictures), [{ src: pictures['sith-asteroid'], priority: undefined }]);
    // A second prompt lets go of what's on its way again, and only that.
    w.stop();
    w.stop();
    assert.deepEqual(w.dropped, [pictures['sith-asteroid'], pictures['bespin-demo'], pictures['sith-asteroid']]);

    // A picture asked for by pointing at its room is let go the same way.
    w = roomPictureWiring({ readyState: 'complete' });
    w.point('nar-shaddaa');
    w.stop();
    w.idle();
    assert.deepEqual(w.dropped, [pictures['nar-shaddaa']]);
    assert.equal(w.asked.length, 1, 'and the idle fetch then asks for nothing');
});

test("Host or Join in a room's window lets that room's picture come: the window's backdrop shares its download", () => {
    assert.ok(cut('      function openRoom(', '      var roomNoteTimer')
        .includes('\n        roomWindowsOpened[key] = true;'), "openRoom notes the room's window opened");
    // Both pictures on their way, Nar Shaddaa's window opened, then its Host.
    let w = roomPictureWiring();
    w.load();
    w.idle();
    w.open('nar-shaddaa');
    w.stop();
    assert.deepEqual(w.dropped, [pictures['sith-asteroid'], pictures['bespin-demo']], "only the other rooms' pictures are let go");
    // Its room doesn't ask for it again (it's still coming); the other does.
    w.point('nar-shaddaa');
    w.point('sith-asteroid');
    assert.deepEqual(w.srcs().slice(nPictures), [pictures['sith-asteroid']]);

    // Every window opened counts: Nar Shaddaa's, then Sith: Asteroid's.
    w = roomPictureWiring();
    w.load();
    w.idle();
    w.open('nar-shaddaa');
    w.open('sith-asteroid');
    w.open('bespin-demo');
    w.stop();
    assert.deepEqual(w.dropped, []);

    // A picture asked for by pointing at its room, then its window opened.
    w = roomPictureWiring({ readyState: 'complete' });
    w.point('sith-asteroid');
    w.open('sith-asteroid');
    w.stop();
    w.idle();
    assert.deepEqual([w.dropped, w.srcs()], [[], [pictures['sith-asteroid']]]);
});

test('the folder prompt stops the pictures each time it opens', () => {
    // At the top level of openPicker, not under a condition; the rooms'
    // script, which defines it, comes after the prompt's.
    assert.ok(cut('      function openPicker(', '      function closePicker(')
        .includes("\n        if (typeof stopRoomPictures === 'function') stopRoomPictures();\n"), 'openPicker calls it');
    assert.ok(html.indexOf('      function stopRoomPictures() {') > html.indexOf('      function openPicker('));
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
