// Checks the touch controls for watching a match in the game on a phone or
// tablet (index.html, "Touch controls for watching a match"): the game's
// commands they press are the engine's (types_enums.h), the message sent is
// the feed's kind of line, and a room's Watch on a phone goes straight into
// the game only when it has what it needs (phoneWatchStraight).
//
//   node packaging/wasm/test/touch-watch-test.mjs

import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const enums = readFileSync(new URL('../../../src/types_enums.h', import.meta.url), 'utf8');
function cut(from, to) {
    const a = html.indexOf(from);
    assert.ok(a >= 0, 'index.html has ' + from.trim());
    const b = html.indexOf(to, a);
    assert.ok(b > a, 'index.html has ' + to.trim() + ' after ' + from.trim());
    return html.substring(a, b);
}

let passed = 0;
function test(name, fn) {
    fn();
    passed++;
    console.log('ok - ' + name);
}

const ENGINE = {
    forward: 'FORWARD', slide: 'SLIDE', jump: 'JUMP', duck: 'DUCK', fast: 'FAST', fire1: 'FIRE1', fire2: 'FIRE2',
    map: 'MAP', camera: 'CAMERAMODE', tally: 'TALLY', talk: 'TALK',
};
function engineIndex(name) {
    const m = new RegExp('INPUT_FUNC_' + name + '\\s*=\\s*(\\d+)').exec(enums);
    assert.ok(m, 'types_enums.h has INPUT_FUNC_' + name);
    return Number(m[1]);
}

test("the touch controls press the engine's own commands", () => {
    const funcs = new Function(cut('      var TOUCH_FUNCS = ', '\n') + '\nreturn TOUCH_FUNCS;')();
    for (const [k, v] of Object.entries(funcs)) assert.equal(v, engineIndex(ENGINE[k]), k);
    for (const k of ['forward', 'slide', 'jump', 'duck', 'fast', 'fire1', 'fire2', 'map', 'camera', 'tally'])
        assert.ok(k in funcs, k);
});

test("the Controls list's keys are the engine's commands, Scores (Tally) too", () => {
    const funcs = new Function(cut('        var EMBED_KEY_FUNCS = ', ';\n') + ';\nreturn EMBED_KEY_FUNCS;')();
    for (const [k, v] of Object.entries(funcs)) assert.equal(v, engineIndex(ENGINE[k]), k);
    assert.equal(funcs.tally, engineIndex('TALLY'));
    assert.match(html, /\['Scores', keys\('tally', 'Tally'\)\]/);
});

const nameClean = new Function('TOUCH_NAME_MAX', cut('      function touchNameClean(name) {', '      (function() {') +
                              '\nreturn touchNameClean;')(16);

test('the name on a message is cleaned as the feed takes a name', () => {
    assert.equal(nameClean('  Antonio  '), 'Antonio');
    assert.equal(nameClean('Ant\u00f3nio   the   Great Jedi'), 'Antnio the Great');
    assert.equal(nameClean(null), '');
    assert.equal(nameClean(undefined), '');
    assert.equal(nameClean('\u{1F600}'), '');
});

test('a message is cleaned as the feed takes it, and at most 4 wait', () => {
    const code = cut('      function touchNameSave() {', '      function touchSayCount() {') +
                 cut('      function touchSaySend() {', '      touchWatch.form.addEventListener(');
    const runFull = (text, queue, name, nameShown = true) => {
        const Module = { jkTouchSay: queue, jkWatchName: 'old' };
        const store = {};
        const localStorage = { setItem: (k, v) => { store[k] = v; }, removeItem: (k) => { delete store[k]; } };
        let ended = 0, counted = 0, focused = 0;
        const touchWatch = { input: { value: text, focus: () => focused++ }, nameInput: { value: name || '', hidden: !nameShown } };
        // Typing in the name box: Send leaves the keys with the message box.
        const document = { activeElement: touchWatch.nameInput };
        new Function('Module', 'touchWatch', 'touchTypingEnd', 'touchSayCount', 'TOUCH_SAY_MAX', 'touchNameClean', 'TOUCH_NAME_KEY',
                     'localStorage', 'touchLog', 'document', code.replace(/\n      \/\/ A tap on Send[\s\S]*$/, '') + '\ntouchSaySend();')(
            Module, touchWatch, () => ended++, () => counted++, 96, nameClean, 'jkdf2mp-watch-name', localStorage,
            { typing: true }, document);
        // Sent and the box empty, the keyboard still up for the next line (Antonio, 2026-11-29).
        assert.equal(ended, 0);
        assert.equal(focused, 1);
        assert.equal(counted, 1);
        assert.equal(touchWatch.input.value, '');
        return { Module, store };
    };
    const run = (text, queue) => runFull(text, queue).Module.jkTouchSay;
    // The name typed goes on what this game says (wsrelay_js_view_say), and is kept.
    let r = runFull('hi', undefined, ' Antonio ');
    assert.equal(r.Module.jkWatchName, 'Antonio');
    assert.equal(r.store['jkdf2mp-watch-name'], 'Antonio');
    r = runFull('hi', undefined, '');
    assert.equal('jkWatchName' in r.Module, false, 'no name: the player of the game files, or Someone');
    assert.equal('jkdf2mp-watch-name' in r.store, false);
    r = runFull('hi', undefined, '', false);
    assert.equal(r.Module.jkWatchName, 'old', 'its name shown, not a box: kept as it was');
    assert.deepEqual(run('  hello   there  '), ['hello there']);
    assert.deepEqual(run('café 😀!'), ['caf? ?!']);
    assert.equal(run('x'.repeat(200))[0].length, 96);
    assert.deepEqual(run('   '), undefined);
    assert.deepEqual(run('five', ['1', '2', '3', '4']), ['1', '2', '3', '4']);
});

test("Messages keeps what the game showed while watching, and counts the chat that came in while closed", () => {
    const code = cut('      var TOUCH_LOG_MAX = ', '      function touchLogLine(entry) {');
    const el = () => ({ querySelector: () => el() });
    const make = (o = {}) => {
        const touchWatch = { root: el(), form: el(), saying: false };
        const Module = { jkViewProfileName: o.profile || '' };
        const state = { pickerWant: { watch: o.watch === undefined ? 12 : o.watch }, badges: 0, shown: 0 };
        const localStorage = { getItem: () => o.name || null };
        const api = new Function('Module', 'touchWatch', 'watchEmbed', 'state', 'touchNameClean', 'TOUCH_NAME_KEY', 'localStorage',
                                 'touchLogBadge', 'touchLogShow',
                                 'var pickerWant = state.pickerWant;\n' + code +
                                 '\nreturn { touchLog: touchLog, set: function(w) { pickerWant = w; } };')(
            Module, touchWatch, !!o.embed, state, nameClean, 'jkdf2mp-watch-name', localStorage,
            () => state.badges++, () => state.shown++);
        return { Module, api, state };
    };
    let { Module, api } = make({ name: 'Rogue_Nine' });
    Module.jkLogLine(0, 'Following Kyle_K', '', '');
    Module.jkLogLine(1, "MaraJade says 'anyone up for CTF?'", 'MaraJade', 'anyone up for CTF?');
    Module.jkLogLine(2, "Jerec (watching): who's winning?", '', "Jerec (watching): who's winning?");
    Module.jkLogLine(2, 'Vote passed', '', 'Vote passed');
    Module.jkLogLine(3, "You say, 'nice throw'", '', 'nice throw');
    Module.jkLogLine(0, 'Drumsin was killed by Kyle_K', '', '');
    Module.jkLogLine(0, '   ', '', '');
    Module.jkLogLine(1, 'x', 'Kyle\u0001_K', 'tab\there');
    const log = api.touchLog;
    assert.match(log.lines[0].mark, /^You started watching at \d{1,2}:\d\d (AM|PM)$/);
    const seen = log.lines.slice(1).map((e) => [e.who === undefined ? null : e.who, e.text, !!e.chat, !!e.me]);
    assert.deepEqual(seen, [
        [null, 'Following Kyle_K', false, false],
        ['MaraJade', 'anyone up for CTF?', true, false],
        ['Jerec (watching)', "who's winning?", true, false],
        ['', 'Vote passed', true, false],
        ['Rogue_Nine (watching)', 'nice throw', true, true],
        [null, 'Drumsin was killed by Kyle_K', false, false],
        ['Kyle _K', 'tab here', true, false],
    ]);
    assert.match(log.lines[1].at, /^\d{1,2}:\d\d$/);
    // The chat of others, not the game's own lines or this phone's own message.
    assert.equal(log.unread, 4);
    assert.equal(log.firstUnread, 2);
    // Another match watched: a new log.
    api.set({ watch: 13 });
    Module.jkLogLine(0, 'Following Drumsin', '', '');
    assert.equal(log.lines.length, 2);
    assert.equal(log.unread, 0);
    assert.equal(log.firstUnread, -1);
    // The last 300 lines, the first new one still the first new one.
    Module.jkLogLine(1, '', 'A', 'first new');
    for (let i = 0; i < 400; i++) Module.jkLogLine(0, 'line ' + i, '', '');
    assert.equal(log.lines.length, 300);
    assert.equal(log.lines[299].text, 'line 399');
    assert.equal(log.firstUnread, 0);
    // Not watching, or the viewing page's box: nothing kept.
    ({ Module, api } = make({ watch: null }));
    Module.jkLogLine(1, '', 'A', 'hi');
    assert.equal(api.touchLog.lines.length, 0);
    ({ Module, api } = make({ embed: true }));
    Module.jkLogLine(1, '', 'A', 'hi');
    assert.equal(api.touchLog.lines.length, 0);
    // No name typed: the player's own, else Someone.
    ({ Module, api } = make({ profile: 'Kyle' }));
    Module.jkLogLine(3, '', '', 'hi');
    assert.equal(api.touchLog.lines[1].who, 'Kyle (watching)');
    ({ Module, api } = make({}));
    Module.jkLogLine(3, '', '', 'hi');
    assert.equal(api.touchLog.lines[1].who, 'Someone (watching)');
});

test("a room's Watch on a phone: straight into the game with saved files or the demo", () => {
    const code = cut('      function phoneWatchStraight(id) {', '      // The room window');
    const ROOMS = { demo: { game: 'jk1', demo: true }, jk: { game: 'jk1' }, mots: { game: 'mots' } };
    const run = (o) => {
        const calls = { played: 0, full: 0 };
        const w = o.gone ? null : { key: o.key, g: { id: 7 } };
        const api = new Function('watchWindow', 'watchEmbed', 'phoneNote', 'leaveGuard', 'watchedGame', 'watchInGame', 'ROOMS',
                                 'gameFiles', 'savedKnown', 'touchWatchFullscreen', 'playWatched', 'window',
                                 code + '\nreturn phoneWatchStraight;')(
            !!o.window, !!o.embed, () => (o.phone === false ? null : 'On a phone'), !!o.playing, () => w,
            () => (w ? { why: o.why || '' } : null), ROOMS, o.noStore ? null : {}, o.saved || {},
            () => calls.full++, (id) => { assert.equal(id, 7); calls.played++; }, { jkLobbyMock: !!o.mock });
        const went = api(7);
        assert.equal(calls.played, went ? 1 : 0);
        assert.equal(calls.full, went ? 1 : 0);
        return went;
    };
    assert.equal(run({ key: 'demo' }), true);
    assert.equal(run({ key: 'jk', saved: { jk1: true } }), true);
    assert.equal(run({ key: 'jk' }), false, 'no files saved: the preview, as before');
    assert.equal(run({ key: 'jk', saved: { jk1: false } }), false);
    assert.equal(run({ key: 'mots', saved: { jk1: true } }), false, "the other game's files");
    assert.equal(run({ key: 'jk', saved: { jk1: true }, noStore: true }), false);
    assert.equal(run({ key: 'demo', phone: false }), false, 'a computer: the preview');
    assert.equal(run({ key: 'demo', why: 'An older version' }), false);
    assert.equal(run({ gone: true }), false);
    assert.equal(run({ key: 'demo', window: true }), false);
    assert.equal(run({ key: 'demo', embed: true }), false);
    assert.equal(run({ key: 'demo', mock: true }), false);
    assert.equal(run({ key: 'demo', playing: true }), false);
});

test("the room window's Watch asks it first, only for a match not already shown", () => {
    assert.match(html, /if \(t\.dataset\.watch\) \{\n\s*if \(Number\(t\.dataset\.watch\) !== watchLive\.id && phoneWatchStraight\(Number\(t\.dataset\.watch\)\)\) return;/);
});

test('the message box keeps its keys from the game, which listens later', () => {
    const code = cut("      ['keydown', 'keyup', 'keypress'].forEach(function(type) {\n        window.addEventListener(type, function(ev) {\n          var t = touchWatch;",
                     "      window.addEventListener('pointermove'");
    assert.match(code, /if \(ev\.target === t\.input \|\| ev\.target === t\.nameInput\) \{\s*ev\.stopImmediatePropagation\(\);/);
    assert.match(code, /\}, true\);/);
});

test('the screen stays on while a match is watched, and only then', () => {
    const code = cut('      // ---- The screen stays on while a match is watched', '      // ---- The network log');
    const run = (o) => {
        const asked = [];
        let interval = null, onVis = null;
        const lock = { released: 0, release() { this.released++; return Promise.resolve(); }, addEventListener() {} };
        const nav = { wakeLock: { request(kind) { asked.push(kind); return { then(ok) { ok(lock); } }; } } };
        const doc = { hidden: !!o.hidden, addEventListener(type, fn) { if (type === 'visibilitychange') onVis = fn; } };
        new Function('watchEmbed', 'navigator', 'document', 'pickerWant', 'gameLost', 'watchLive', 'watchDlg', 'room',
                     'setInterval', 'performance', code)(
            !!o.embed, nav, doc, o.pickerWant || null, !!o.lost, { id: o.id || 0 }, { open: !!o.dlg }, { open: !!o.room },
            (fn) => { interval = fn; }, { now: () => 1e6 });
        if (interval) interval();
        return { asked: asked.length, lock, interval, onVis, doc, set(k, v) { o[k] = v; } };
    };
    assert.equal(run({ pickerWant: { watch: 5 } }).asked, 1, 'the game watching');
    assert.equal(run({ id: 5, dlg: true }).asked, 1, 'the viewing page on a match');
    assert.equal(run({ id: 5, room: true }).asked, 1, "the room's preview");
    assert.equal(run({ id: 0, dlg: true }).asked, 0, 'the viewing page on no match');
    assert.equal(run({ id: 5 }).asked, 0, 'neither open');
    assert.equal(run({ pickerWant: { watch: 5 }, lost: true }).asked, 0, 'the game stopped');
    assert.equal(run({ pickerWant: { game: 'jk1' } }).asked, 0, 'playing, not watching');
    assert.equal(run({ pickerWant: { watch: 5 }, hidden: true }).asked, 0, 'a hidden page');
    assert.equal(run({ pickerWant: { watch: 5 }, embed: true }).interval, null, "the box's page leaves it to the lobby page");
});

test('Back on a phone leaves watching for the viewing page, once the controls show', () => {
    assert.match(html, /if \(!shown\) touchWatchLetGo\(\);\n\s*else touchWatchBackArm\(\);/);
    const code = cut('      function touchWatchBackArm() {', '      function touchWatchLeave() {');
    assert.match(code, /history\.pushState\(/);
    assert.match(code, /window\.addEventListener\('popstate'/);
    // With the message box or Graphics open, Back only closes it.
    assert.match(code, /if \(t\.saying \|\| t\.gfx\) \{\s*if \(t\.saying\) touchSayClose\(\);\s*if \(t\.gfx\) touchGfxClose\(\);\s*return touchWatchBackArm\(\);\s*\}\s*touchWatchLeave\(\);/);
});

test("a phone that watches isn't told it needs a keyboard and mouse", () => {
    assert.match(html, /var phone = want && want\.watch \? null : phoneNote\(\);/);
    assert.match(html, /var phone = phoneNote\(\) && pickerWant && pickerWant\.watch \?\n\s*'On a phone or tablet, you need the game files on it to watch in the game\.' : phoneNote\(\);/);
});

test("an iPhone's silent switch doesn't mute watching: its sound plays as a video's, and playing goes back", () => {
    const code = cut('      function watchSoundAsVideo(on) {', '      function playWatched(id) {');
    const set = (phone, nav) => new Function('phoneNote', 'navigator', code + '\nreturn watchSoundAsVideo;')(() => phone, nav);
    const ios = { audioSession: { type: 'auto' } };
    set('a phone', ios)(true);
    assert.equal(ios.audioSession.type, 'playback');
    set('a phone', ios)(false);
    assert.equal(ios.audioSession.type, 'auto');
    const mac = { audioSession: { type: 'auto' } };
    set(null, mac)(true);
    assert.equal(mac.audioSession.type, 'auto', 'not on a computer');
    set('a phone', {})(true);  // Android: no audioSession, nothing to do
    const odd = { get audioSession() { throw new Error('no'); } };
    set('a phone', odd)(true);  // and nothing thrown
    assert.match(html, /Module\.jkWatchRoom = w\.g\.id;\n\s*watchSoundAsVideo\(true\);/, 'asked in the tap that starts watching');
    // roomWant gets every Join and Host ready (roomAction, the A2 page's Host).
    assert.match(html, /delete Module\.jkWatchPack;\n\s*watchSoundAsVideo\(false\);\n\s*return want;/, 'playing: as before');
});

test("a finger held on Up or Down is no long press: no buzz, but Messages and its window still get their touches", () => {
    const code = cut("      touchWatch.root.addEventListener('touchstart', function(ev) {", '      // Nothing of a touch on them reaches the game');
    let listener, opts;
    const touchWatch = { root: { addEventListener: (type, fn, o) => { assert.equal(type, 'touchstart'); listener = fn; opts = o; } } };
    new Function('touchWatch', code)(touchWatch);
    assert.equal(opts.passive, false, 'may turn it down');
    const on = (selectors, cancelable = true) => {
        let prevented = false;
        const target = { closest: (sel) => (sel.split(', ').some((s) => selectors.includes(s)) ? {} : null) };
        listener({ cancelable, target, preventDefault: () => { prevented = true; } });
        return prevented;
    };
    assert.equal(on([]), true, 'Up, Down, the stick and the look drag');
    assert.equal(on(['[data-tw=msg]']), false, 'Messages opens on its click');
    assert.equal(on(['.tw-log']), false, 'Messages: its lines scroll, its box takes the keyboard');
    assert.equal(on(['.tw-turn']), false, 'the turn card goes by clicks');
    assert.equal(on(['[data-tw=gfx]']), false, 'Graphics opens its panel on its click');
    assert.equal(on(['.tw-gfx']), false, "the panel's steps go by clicks");
    assert.equal(on([], false), false, 'one already scrolling');
    // The controls go by pointer events, which turning the touch down leaves.
    assert.match(html, /b\.addEventListener\('pointerup', up\);/);
});

test("how many watch shows beside Leave, its names for a screen reader, and a tap shows the scores that name them", () => {
    const code = cut('      function touchWatchWho(n, names) {', '      if (!watchEmbed) {');
    const attrs = {}, n = { textContent: '' };
    const b = { hidden: true, querySelector: (sel) => (assert.equal(sel, '.tw-eye-n'), n), setAttribute: (k, v) => { attrs[k] = v; } };
    const touchWatch = { root: { querySelector: (sel) => (assert.equal(sel, '.tw-eye'), b) } };
    const who = new Function('touchWatch', code + '\nreturn touchWatchWho;')(touchWatch);
    who(3, ['Rogue', 'Kyle']);
    assert.equal(b.hidden, false);
    assert.equal(n.textContent, '3 watching');
    assert.equal(attrs['aria-label'], '3 watching: Rogue, Kyle. Show the scores');
    who(0, []);
    assert.equal(b.hidden, true, 'nobody: not shown');
    who(1, null);
    assert.equal(attrs['aria-label'], '1 watching. Show the scores');
    assert.match(html, /Module\.jkWatchersChanged = touchWatchWho;/);
    assert.match(html, /class="tw-b tw-eye" data-tw="who"[^>]* hidden>/);
    assert.match(html, /else if \(name === 'scores' \|\| name === 'who'\) touchTap\('tally'\);/);
    // A name typed in the message box is told at once, a message or not.
    assert.match(cut('      function touchNameSave() {', '      function touchSayCount() {'), /Module\.jkView\.sendName\(\);/);
    assert.match(cut('      function touchSaySend() {', '      touchWatch.form.addEventListener'), /touchNameSave\(\);/);
    assert.match(html, /if \(input === touchWatch\.nameInput\) \{\n\s*touchNameSave\(\);/, 'and on leaving the name box');
});

test("the message boxes are one-line text areas: Chrome on Android puts no passwords bar over the keyboard", () => {
    // A text box gets the passwords / cards / addresses bar, autocomplete="off" or not; a text area never does.
    assert.match(html, /<textarea class="tw-say-name" rows="1" wrap="off" maxlength="16" enterkeyhint="next"/);
    assert.match(html, /<textarea class="tw-say-text" rows="1" wrap="off" maxlength="96" enterkeyhint="send"/);
    assert.doesNotMatch(html, /<input[^>]*class="tw-say-(text|name)"/);
    // Enter, the keyboard's Send, or a line break typed: the message goes; on the name with no message yet, on to it.
    const code = cut('      function touchSayEnter(box) {', '      touchWatch.form.addEventListener(');
    const enter = (on, text) => {
        let sent = 0, focused = 0;
        const touchWatch = { input: { value: text, focus: () => focused++ }, nameInput: {} };
        new Function('touchWatch', 'touchSaySend', code + '\ntouchSayEnter(touchWatch.' + on + ');')(touchWatch, () => sent++);
        return { sent, focused };
    };
    assert.deepEqual(enter('input', 'hi'), { sent: 1, focused: 0 });
    assert.deepEqual(enter('input', ''), { sent: 1, focused: 0 }, 'an empty message is nothing sent (touchSaySend)');
    assert.deepEqual(enter('nameInput', ' '), { sent: 0, focused: 1 });
    assert.deepEqual(enter('nameInput', 'hi'), { sent: 1, focused: 0 });
    const keys = cut("      ['keydown', 'keyup', 'keypress'].forEach(function(type) {", "      window.addEventListener('pointermove'");
    assert.match(keys, /if \(ev\.key === 'Enter'\) \{\s*ev\.preventDefault\(\);\s*touchSayEnter\(ev\.target\);/);
    assert.match(html, /if \(ev\.inputType !== 'insertLineBreak' && ev\.inputType !== 'insertParagraph'\) return;\s*ev\.preventDefault\(\);\s*touchSayEnter\(box\);/);
    assert.match(html, /box\.value = box\.value\.replace\(\/\\n\/g, ' '\);/, 'a pasted line break is a space');
});

console.log('all ' + passed + ' passed');
