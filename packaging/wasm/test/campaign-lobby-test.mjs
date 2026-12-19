// Offline tests of the actual room page with a minimal DOM and a mixed lobby.
// node packaging/wasm/test/campaign-lobby-test.mjs
import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
function cut(from, to) {
    const a = html.indexOf(from), b = html.indexOf(to, a);
    assert.ok(a > 0 && b > a, 'index.html has ' + from);
    return html.substring(a, b);
}
const code = [
    cut('      var NETCODE = ', '      var room = document.'),
    cut('      function cleanStatus(', '      // The Imperial relay\'s games a room lists'),
    cut('      function roomGameList(', '      // The relay\'s games with the lobby'),
    cut('      function isFull(', '      // The dots around a table'),
    cut('      function gameTable(', '      // Host first,'),
    cut('      function gameList(', '      function renderRoster('),
    cut('      function quickJoinGame(', '      // Join and Host start'),
    cut('      function roomWant(', '      function roomAction('),
    cut('      function watchList(', '      // Watches a game, by its room id'),
    cut('      var joinLive = ', '      // Pointing at a room'),
    cut('      function a2QuickPick(', '      // Join: the open game'),
    cut('      function a2Acts(', '      // ---- When games are played')
].join('\n');
const elements = [], notes = [], opened = [];
const lobbyLive = { room: 'sith-asteroid', seen: {} };
const env = {
    lobbyLive, GAME_NAMES: { jk1: 'JK', mots: 'MotS' }, Module: {}, window: {}, watchLive: { id: 0 },
    history: { replaceState() {} }, location: { hash: '#join-15' }, openRoom: key => opened.push(key),
    roomImperial: () => [], gameNumber: i => 'Game ' + (i + 1), showRoomNote: text => notes.push(text),
    phoneNote: () => false, watchSoundAsVideo() {}, levelTitle() {}, episodeTitle() {},
    gameLive: () => null, seatDots() {}, playerList() {}, plural: n => String(n),
    el(tag, cls, textContent) {
        const e = { tag, cls, textContent, dataset: {}, append() {}, setAttribute() {}, classList: { add() {} } };
        elements.push(e);
        return e;
    }
};
const p = new Function(...Object.keys(env), code +
    '\nreturn { cleanStatus, NETCODE, quickJoinGame, a2QuickPick, gameTable, gameList, canWatch, roomWant, joinFromLink, a2Acts };'
)(...Object.values(env));
const normal = { game: 'mots', net: p.NETCODE, max: 8, players: 1, name: 'Campaign co-op', id: 3 };
lobbyLive.status = p.cleanStatus({ games: [
    { ...normal, id: 15, players: 6, name: 'Base', mode: 0x10008, spect: 1, feed: 1 },
    { ...normal, id: 16, players: 5, live: { mode: 0x10000, at: 1 } },
    { ...normal, id: 17, players: 4, multiModeFlags: 0x10000 },
    { ...normal, id: 18, players: 7, locked: true },
    { ...normal, id: 19, players: 7, net: p.NETCODE + 1 },
    { ...normal, id: 20, players: 8 },
    { ...normal, live: { at: 1, nocount: 'coop' } }
] });
const games = lobbyLive.status.games;
assert.deepEqual(games.map(g => g.campaign), [true, true, true, false, false, false, false]);
assert.equal(p.quickJoinGame().id, 3);
assert.equal(p.a2QuickPick('sith-asteroid').g.id, 3);
assert.equal(p.canWatch(games[0]), false);
assert.match(p.a2Acts({ g: games[0] }, false)[0].textContent, /desktop only/i);
for (const draw of [() => p.gameTable(games[0], 0), () => p.gameList([games[0]])]) {
    elements.length = 0;
    draw();
    assert.ok(elements.some(e => /desktop only/i.test(e.textContent)));
    assert.ok(!elements.some(e => e.dataset.join || e.dataset.watch));
}
p.gameTable(games[6], 6);
assert.ok(elements.some(e => e.dataset.join === 3));
assert.ok(p.roomWant('join', 3));
assert.equal(env.Module.jkJoinStraight, 3);
assert.equal(p.roomWant('join', '15'), null);
assert.equal(env.Module.jkJoinRoom, undefined);
assert.equal(env.Module.jkJoinStraight, undefined);
assert.ok(p.joinFromLink());
assert.deepEqual(opened, ['sith-asteroid']);
assert.equal(notes.length, 2);
assert.ok(notes.every(text => /desktop.*JK Zone/.test(text)));
console.log('Mixed room list, table, Play, Quick Join, stale selections and campaign links passed');
