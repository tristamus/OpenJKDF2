// Tests for the room chat in packaging/wasm/index.html (Room chat): the page
// is in a room's chat while its window is open and Chat is on (chat in
// <room> <browser id> [<name>]), only where the lobby says it takes chat; it
// shows the lobby's lines, "name> text", (Enter)> and (Exit)>, what came
// before it did with the time; Enter sends, Shift+Enter makes a second line
// and no more; Ignore is the browser's own; Report; the name box when the
// page has no name; a moderator's link and tools. The lobby's side is
// jkdf2mp-bb-server's test/chat.mjs. Needs Playwright with Chromium, as
// move-test.mjs does:
// node packaging/wasm/test/chat-test.mjs
//
// The page is index.html as it is, served on its own (the game doesn't
// start), and its lobby a stand-in on the page's WebSocket
// (page.routeWebSocket) that answers as the lobby would and keeps what the
// page said.

import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { createServer } from 'node:http';
import { createRequire } from 'node:module';
import assert from 'node:assert/strict';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');

const PORT = 8978, ORIGIN = 'http://127.0.0.1:' + PORT;
const html = readFileSync(new URL('../index.html', import.meta.url), 'utf8');
const server = createServer((req, res) => {
    const body = new URL(req.url, ORIGIN).pathname === '/' ? html : null;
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

const b64 = t => Buffer.from(t, 'utf8').toString('base64');
const unb64 = t => Buffer.from(t, 'base64').toString('utf8');
const KEY = '0123456789abcdef0123456789abcdef';
const H = 3600 * 1000;

// The lobby stand-in: the lobby line, then what a page's chat lines get.
// said: every line the page sent, in order.
// notice: the announcement ({on, text, every, v, at}); owner: whether a
// moderator's key is the site owner's.
// logDelay: ms the log takes (the lobby hashing an address); modWait: seconds
// the first key waits (too many wrong ones from the address), as chat no modwait.
// A key from a page out of the chat hears "no mod", as the lobby said before
// 2026-12-09, so the page has to not send it then.
function lobby({ chat = true, notice = null, owner = true, logDelay = 0, modWait = 0 } = {}) {
    const lb = { said: [], ws: null, room: '', name: '', mod: false, nextId: 1000, notice, owner, modWait };
    lb.mods = () => ({ mutes: [{ id: 7, name: 'Spam_Bot_9', until: Date.now() + 2 * H, by: 'mod' }],
                       reports: [{ id: 8, at: Date.now() - 60000, room: 'nar-shaddaa', line: 12, name: 'DarkJedi_7',
                                   text: 'hosting CTF', by: 'Qu_Rahn' }],
                       notice: lb.notice || { on: false, text: '', every: false, v: 0, at: 0 } });
    lb.send = (op, v) => lb.ws.send('chat ' + op + (v === undefined ? '' : typeof v === 'string' ? ' ' + v : ' ' + b64(JSON.stringify(v))));
    lb.you = () => ({ name: lb.name, muted: 0, mod: lb.mod ? 1 : 0, ...(lb.mod && lb.owner ? { owner: 1 } : {}) });
    lb.chats = () => lb.said.filter(l => l.startsWith('chat '));
    lb.route = ws => {
        lb.ws = ws;
        ws.send('lobby links pw match spect feed look' + (chat ? ' chat' : ''));
        ws.onMessage(line => {
            line = String(line);
            lb.said.push(line);
            const a = line.split(' ');
            if (a[0] !== 'chat') return;
            if (a[1] === 'in') {
                const was = lb.room;
                lb.room = a[2];
                lb.name = a[4] ? unb64(a[4]) : '';
                if ((lb.taken && lb.name === lb.taken) || /\.com$|^Crowd/.test(lb.name)) {
                    const why = /\.com$/.test(lb.name) ? 'badname' : /^Crowd/.test(lb.name) ? 'crowd' : 'taken';
                    lb.name = '';
                    lb.send('log', { room: lb.room, lines: [], slow: false, paused: false, who: { names: [], n: 1 }, you: lb.you() });
                    lb.send('no ' + why);
                    return;
                }
                if (was !== lb.room) {
                    const room = lb.room;
                    const sendLog = () => {
                        const now = Date.now(), d = new Date();
                        // Yesterday whatever the time now (26 hours ago isn't, just after midnight).
                        const yesterday = new Date(d.getFullYear(), d.getMonth(), d.getDate() - 1, 12).getTime();
                        lb.send('log', { room, slow: false, paused: false, who: { names: ['DarkJedi_7'], n: 2 }, you: lb.you(),
                                         ...(lb.notice && lb.notice.on ? { notice: { v: lb.notice.v, text: lb.notice.text, every: lb.notice.every ? 1 : 0 } } : {}),
                                         lines: [{ id: 11, at: yesterday, name: 'Corran_H', text: 'GG last night' },
                                                 { id: 12, at: now - H, name: 'DarkJedi_7', text: 'hosting CTF\nanyone?' },
                                                 { id: 13, at: now - H / 2, kind: 'note', text: 'Slow mode is off.' }] });
                    };
                    if (logDelay) setTimeout(sendLog, logDelay);
                    else sendLog();
                } else lb.send('you', lb.you());
            } else if (a[1] === 'out') {
                lb.room = '';
            } else if (a[1] === 'style') {
                lb.st = /^(s|l|r|sr|lr)$/.test(a[2]) ? a[2] : '';
            } else if (a[1] === 'say') {
                const text = unb64(a[2]);
                if (/example\.com/.test(text)) return lb.send('no link');
                lb.send('ok');
                lb.send('line', { id: lb.nextId++, at: Date.now(), name: lb.name, text, ...(lb.mod ? { mod: 1 } : {}), ...(lb.st ? { st: lb.st } : {}) });
            } else if (a[1] === 'report') {
                lb.send('reported ' + a[2]);
            } else if (a[1] === 'mod') {
                if (!lb.room || unb64(a[2]) !== KEY) return lb.send('no mod');
                if (lb.modWait) {
                    const n = lb.modWait;
                    lb.modWait = 0;
                    return lb.send('no modwait ' + n);
                }
                lb.mod = true;
                lb.send('you', lb.you());
                lb.send('mods', lb.mods());
            } else if (a[1] === 'notice') {
                if (!lb.mod || !lb.owner) return lb.send('no notice');
                const v = JSON.parse(unb64(a[2]));
                const was = lb.notice || { text: '', v: 0 };
                lb.notice = { on: !!v.on, text: v.text, every: !!v.every,
                              v: v.text !== was.text && !(v.fix && was.v) ? was.v + 1 : was.v, at: Date.now() };
                lb.send('mods', lb.mods());
            }
        });
    };
    return lb;
}

const browser = await chromium.launch();

// A page with the stand-in lobby, its player named Rogue_Nine unless
// noName; store: more localStorage.
async function open({ chat = true, noName = false, hash = '', store = {}, device = null, notice = null, owner = true, logDelay = 0, modWait = 0 } = {}) {
    const ctx = await browser.newContext(device ? { ...device } : { viewport: { width: 1100, height: 800 } });
    const page = await ctx.newPage();
    page.errors = [];
    page.on('pageerror', e => page.errors.push(String(e)));
    const lb = lobby({ chat, notice, owner, logDelay, modWait });
    await page.routeWebSocket(/\/relay$/, lb.route);
    await page.addInitScript(([noName, store]) => {
        if (sessionStorage.getItem('chat-test-set')) return;
        sessionStorage.setItem('chat-test-set', '1');
        if (noName) localStorage.setItem('jkdf2mp-match-name', 'off');
        else localStorage.setItem('jkdf2mp-player-name', JSON.stringify({ jk1: btoa('Rogue_Nine'), mots: btoa('Rogue_Nine') }));
        for (const k in store) localStorage.setItem(k, store[k]);
    }, [noName, store]);
    await page.goto(ORIGIN + '/' + hash);
    await page.waitForFunction(() => document.documentElement.classList.contains('zone-open'));
    page.lb = lb;
    page.ctx = ctx;
    return page;
}
async function openRoom(page, key = 'nar-shaddaa') {
    await page.evaluate(k => document.querySelector('[data-opens-room="' + k + '"]').click(), key);
}
const logText = page => page.$$eval('#chat-log p', ps => ps.map(p => p.textContent));
async function eventually(fn, what, ms = 2000) {
    const end = Date.now() + ms;
    for (;;) {
        if (await fn()) return;
        if (Date.now() > end) assert.fail(what);
        await new Promise(r => setTimeout(r, 25));
    }
}

await test('no chat where the lobby doesn\'t take it: no Chat button, no panel, nothing said', async () => {
    const page = await open({ chat: false });
    await openRoom(page);
    await page.waitForTimeout(300);
    assert.equal(await page.isVisible('#room-chat'), false);
    assert.equal(await page.isVisible('#room [data-chat]'), false);
    assert.deepEqual(page.lb.chats(), []);
    await page.ctx.close();
});

await test('in a room\'s chat while its window is open: what came before, then the room\'s talk', async () => {
    const page = await open();
    await openRoom(page);
    await eventually(() => page.lb.chats().length > 0, 'chat in');
    const [first] = page.lb.chats();
    assert.match(first, /^chat in nar-shaddaa [0-9a-f]{32} /);
    assert.equal(unb64(first.split(' ')[4]), 'Rogue_Nine');
    await page.waitForSelector('#chat-log p.old');
    const log = await logText(page);
    assert.equal(log[0], 'Before you came in (chat is kept 48 hours)');
    assert.match(log[1], /^Yesterday \d{1,2}:\d\d [AP]MCorran_H> GG last night$/);
    assert.match(log[2], /DarkJedi_7> hosting CTF\nanyone\?$/);
    assert.match(log[3], /^(Yesterday )?\d{1,2}:\d\d [AP]M\* Slow mode is off\.$/);
    assert.match(log[4], /^You came in at /);
    assert.equal(await page.isVisible('#room [data-chat][aria-pressed=true]'), true);
    // The same browser id next time.
    const bid = first.split(' ')[3];
    await page.click('#room .close');
    await eventually(() => page.lb.chats().at(-1) === 'chat out', 'chat out when the window closes');
    await openRoom(page, 'sith-asteroid');
    await eventually(() => /^chat in sith-asteroid /.test(page.lb.chats().at(-1)), 'chat in the Sith room');
    assert.equal(page.lb.chats().at(-1).split(' ')[3], bid);
    assert.deepEqual(page.errors, []);
    await page.ctx.close();
});

await test('Enter sends, the box clears once the lobby takes it; a turned-down line stays, with why', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    await page.fill('#chat-text', 'hello room');
    await page.press('#chat-text', 'Enter');
    await eventually(async () => (await page.inputValue('#chat-text')) === '', 'box cleared');
    assert.equal(page.lb.chats().filter(l => l.startsWith('chat say ')).map(l => unb64(l.split(' ')[2]))[0], 'hello room');
    await page.waitForSelector('#chat-log p.me');
    assert.match(await page.textContent('#chat-log p.me'), /^\d{1,2}:\d\d [AP]MRogue_Nine> hello room$/, 'with its time');
    await page.fill('#chat-text', 'see example.com');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.note');
    assert.match(await page.textContent('#chat-log p.note'), /Links can't be posted in room chat, in any form\. \(only you see this\)/);
    assert.equal(await page.inputValue('#chat-text'), 'see example.com');
    await page.ctx.close();
});

await test('Shift+Enter makes a second line, and only one; pasted lines past that are joined', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    await page.click('#chat-text');
    await page.keyboard.type('one');
    await page.keyboard.press('Shift+Enter');
    await page.keyboard.type('two');
    await page.keyboard.press('Shift+Enter');
    await page.keyboard.type(' three');
    assert.equal(await page.inputValue('#chat-text'), 'one\ntwo three');
    await page.fill('#chat-text', '');
    await page.evaluate(() => {
        const t = document.getElementById('chat-text');
        t.value = 'a\nb\nc\n\nd';
        t.dispatchEvent(new Event('input'));
    });
    assert.equal(await page.inputValue('#chat-text'), 'a\nb c d');
    assert.equal(await page.textContent('#chat-count'), '7/400');
    await page.ctx.close();
});

await test('the count sits in the box\'s bottom right corner, the text wraps before it (a scroll bar too); Send is as tall as the box (both styles, phone too)', async () => {
    const LONG = 'Anyone up for a CTF on Nar Shaddaa in ten minutes? Bring your best saber and a friend or two. '.repeat(5).slice(0, 400);
    const measure = page => page.evaluate(() => {
        const ta = document.getElementById('chat-text'), c = document.getElementById('chat-count');
        const r = ta.getBoundingClientRect(), s = document.querySelector('#chat-say > .zone-button').getBoundingClientRect(), k = c.getBoundingClientRect();
        const z = parseFloat(document.getElementById('room').style.zoom) || 1;
        const textRight = r.left + (ta.clientLeft + ta.clientWidth - parseFloat(getComputedStyle(ta).paddingRight)) * z;
        const bar = (ta.offsetWidth - ta.clientWidth - 4) * z;
        return { r, s, k, textRight, bar };
    });
    const check = (m, what) => {
        assert.ok(Math.abs(m.s.top - m.r.top) < 0.5 && Math.abs(m.s.bottom - m.r.bottom) < 0.5, what + ': Send as tall as the box ' + JSON.stringify([m.s, m.r]));
        assert.ok(m.k.left > (m.r.left + m.r.right) / 2 && m.k.right <= m.r.right - 2 - m.bar + 0.5 && m.k.bottom <= m.r.bottom - 2 + 0.5 &&
                  m.k.bottom > m.r.bottom - 12, what + ': the count in the bottom right corner, left of a scroll bar ' + JSON.stringify([m.k, m.r, m.bar]));
        assert.ok(m.textRight <= m.k.left + 0.5, what + ': text wraps before the count ' + JSON.stringify([m.textRight, m.k.left]));
    };
    for (const style of ['2000', '2001']) {
        const page = await open({ store: { 'jkdf2mp-page-style': style } });
        await openRoom(page);
        await page.waitForSelector('#chat-say:not([hidden])');
        assert.equal(await page.evaluate(() => document.documentElement.classList.contains('style-2001')), style === '2001');
        check(await measure(page), style + ' empty');
        // Room taken at the right as by a scroll bar on Windows (headless Chromium's bars take none).
        await page.addStyleTag({ content: '#chat-text { scrollbar-gutter: stable; }' });
        await page.fill('#chat-text', LONG);
        assert.equal(await page.textContent('#chat-count'), '400/400');
        const m = await measure(page);
        assert.ok(m.bar >= 14, 'the scroll bar shows: ' + m.bar);
        check(m, style + ' at the limit');
        await page.ctx.close();
        const phone = await open({ store: { 'jkdf2mp-page-style': style }, device: devices['iPhone 13'] });
        await openRoom(phone);
        await phone.waitForSelector('#chat-say:not([hidden])');
        check(await measure(phone), style + ' phone');
        await phone.fill('#chat-text', LONG.slice(0, 200));
        const grown = await measure(phone);
        assert.ok(grown.r.height > 60, 'the box grew: ' + grown.r.height);
        check(grown, style + ' phone, grown');
        await phone.ctx.close();
    }
});

await test('Chat in the toolbar: its menu turns the chat off (out of the chat, kept for next time) and on again', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('#room [data-chat]', 'aria-expanded'), 'true');
    assert.equal(await page.getAttribute('.chat-menu [data-view="chat"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="chat"]');
    await eventually(() => page.lb.chats().at(-1) === 'chat out', 'chat out');
    assert.equal(await page.isVisible('#room-chat'), false);
    assert.equal(await page.isVisible('.chat-menu'), false, 'the menu closes');
    assert.equal(await page.getAttribute('#room [data-chat]', 'aria-pressed'), 'false');
    await page.reload();
    await page.waitForFunction(() => document.documentElement.classList.contains('zone-open'));
    const before = page.lb.chats().length;
    await openRoom(page);
    await page.waitForTimeout(300);
    assert.equal(page.lb.chats().length, before, 'stays off');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="chat"]', 'aria-checked'), 'false');
    await page.click('.chat-menu [data-view="chat"]');
    await eventually(() => /^chat in nar-shaddaa /.test(page.lb.chats().at(-1)), 'chat in again');
    await page.waitForSelector('#room-chat:not([hidden])');
    // The button again, or Esc, closes the menu without closing the room.
    await page.click('#room [data-chat] .drop');
    await page.waitForSelector('.chat-menu');
    await page.click('#room [data-chat] .drop');
    assert.equal(await page.isVisible('.chat-menu'), false);
    await page.click('#room [data-chat]');
    await page.keyboard.press('Escape');
    assert.equal(await page.isVisible('.chat-menu'), false);
    assert.equal(await page.evaluate(() => document.getElementById('room').open), true);
    await page.ctx.close();
});

await test('the chat background, from Chat\'s menu: white as the Zone\'s with black text to start with, Black kept for next time; names plain, lines bold', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    const bg = () => page.evaluate(() => getComputedStyle(document.getElementById('chat-log')).backgroundColor);
    const weights = await page.evaluate(() => {
        const p = document.querySelector('#chat-log p.old');
        return [getComputedStyle(p).fontWeight, getComputedStyle(p.querySelector('.who')).fontWeight];
    });
    assert.deepEqual(weights, ['700', '400'], 'what was said bold, the name plain');
    assert.equal(await bg(), 'rgb(255, 255, 255)', 'white to start with');
    assert.equal(await page.evaluate(() => getComputedStyle(document.getElementById('chat-log')).color), 'rgb(0, 0, 0)');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('#chat-log p.old')).color), 'rgb(85, 85, 85)', 'earlier lines grey');
    await page.fill('#chat-text', 'hello room');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.me');
    const said = await page.evaluate(() => {
        const p = document.querySelector('#chat-log p.me');
        return [getComputedStyle(p).color, getComputedStyle(p.querySelector('.who')).color];
    });
    assert.deepEqual(said, ['rgb(0, 0, 0)', 'rgb(85, 85, 85)'], 'what was said black, the name grey');
    const names = await page.evaluate(() => [...document.querySelectorAll('#chat-log p.old .who')].map(w => getComputedStyle(w).color));
    assert.ok(names.length && names.every(c => c === 'rgb(85, 85, 85)'), 'names grey: ' + names);
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="white"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="black"]');
    assert.equal(await bg(), 'rgb(0, 0, 0)');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-white')), 'black');
    await page.reload();
    await page.waitForFunction(() => document.documentElement.classList.contains('zone-open'));
    await openRoom(page);
    await page.waitForSelector('#room-chat:not([hidden])');
    assert.equal(await bg(), 'rgb(0, 0, 0)', 'kept');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="black"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="white"]');
    assert.equal(await bg(), 'rgb(255, 255, 255)', 'white again');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-white')), null);
    await page.ctx.close();
    // Someone who picked White before it was the default keeps it.
    const before = await open({ store: { 'jkdf2mp-chat-white': 'on' } });
    await openRoom(before);
    await before.waitForSelector('#chat-log p.old');
    assert.equal(await before.evaluate(() => getComputedStyle(document.getElementById('chat-log')).backgroundColor), 'rgb(255, 255, 255)');
    await before.ctx.close();
});

await test('Show times, from Chat\'s menu: a time on every line to start with (earlier ones and new ones), none when off, kept for next time', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    await page.fill('#chat-text', 'hello room');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.me');
    const shown = () => page.evaluate(() => [...document.querySelectorAll('#chat-log p[data-id]')]
        .filter(p => !p.classList.contains('note')).map(p => {
            const t = p.querySelector(':scope > time');
            return !!t && getComputedStyle(t).display !== 'none' && !!p.title;
        }));
    let times = await shown();
    assert.ok(times.length >= 2 && times.every(Boolean), 'every line has its time: ' + times);
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="times"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="times"]');
    assert.equal(await page.isVisible('.chat-menu'), false, 'the menu closes');
    times = await page.evaluate(() => [...document.querySelectorAll('#chat-log p > time')].map(t => getComputedStyle(t).display));
    assert.ok(times.length && times.every(d => d === 'none'), 'no times: ' + times);
    assert.ok(await page.evaluate(() => [...document.querySelectorAll('#chat-log p[data-id]')].every(p => p.classList.contains('note') || p.title)),
              'a line still says when on hover');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-times')), 'off');
    await page.ctx.close();
    // Kept for next time.
    const again = await open({ store: { 'jkdf2mp-chat-times': 'off' } });
    await openRoom(again);
    await again.waitForSelector('#chat-log p.old');
    const hidden = () => again.evaluate(() => [...document.querySelectorAll('#chat-log p > time')].map(t => getComputedStyle(t).display === 'none'));
    assert.ok((await hidden()).every(Boolean), 'kept');
    await again.click('#room [data-chat]');
    assert.equal(await again.getAttribute('.chat-menu [data-view="times"]', 'aria-checked'), 'false');
    await again.click('.chat-menu [data-view="times"]');
    assert.ok((await hidden()).every(h => !h), 'times again');
    assert.equal(await again.evaluate(() => localStorage.getItem('jkdf2mp-chat-times')), null);
    await again.ctx.close();
});

await test('your text style, from Chat\'s menu: Small or Large and Regular go to the lobby before chat in, lines show their sayer\'s style; Show others\' text styles off', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    assert.ok(!page.lb.chats().some(l => /^chat style/.test(l)), 'nothing to say for the Zone\'s style');
    // Others' lines in their style; one the page doesn't know, in the Zone's.
    page.lb.send('line', { id: 501, at: Date.now(), name: 'Big_Talker', text: 'large here', st: 'l' });
    page.lb.send('line', { id: 502, at: Date.now(), name: 'Quiet_One', text: 'small and regular', st: 'sr' });
    page.lb.send('line', { id: 503, at: Date.now(), name: 'Hacker', text: 'huge?', st: 'xxl' });
    page.lb.send('line', { id: 504, at: Date.now(), name: 'Hacker', text: 'css?', st: 'l;font-size:90px' });
    await page.waitForSelector('#chat-log p[data-id="504"]');
    const look = id => page.evaluate(id => {
        const p = document.querySelector('#chat-log p[data-id="' + id + '"]'), cs = getComputedStyle(p);
        return [p.className.split(' ').filter(c => /^st-/.test(c)).join(' '), cs.fontSize, cs.lineHeight, cs.fontWeight, cs.fontFamily.split(',')[0].replace(/["']/g, '')];
    }, id);
    assert.deepEqual(await look(501), ['st-l', '15px', '18px', '700', 'Zone Chat Pixel 15']);
    assert.deepEqual(await look(502), ['st-s st-r', '11px', '14px', '400', 'Zone Chat Pixel 11']);
    assert.deepEqual(await look(503), ['', '13px', '16px', '700', 'Zone Chat Pixel']);
    assert.deepEqual(await look(504), ['', '13px', '16px', '700', 'Zone Chat Pixel']);
    // Each size's pixel fonts are files beside the room pictures, named by their content.
    const faces = [...html.matchAll(/font-family: 'Zone Chat Pixel (\d+)'; font-weight: (\d+); src: url\(rooms\/([^)]+)\)/g)];
    assert.deepEqual(faces.map(f => f[1] + '-' + f[2]), ['11-400', '11-700', '15-400', '15-700']);
    for (const [, , , file] of faces) {
        const data = readFileSync(new URL('../rooms/' + file, import.meta.url));
        assert.equal(createHash('sha256').update(data).digest('hex').slice(0, 8), file.split('.').at(-2), file);
    }
    // Your own: Large, then Regular too.
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="size-m"]', 'aria-checked'), 'true');
    assert.equal(await page.getAttribute('.chat-menu [data-view="weight-b"]', 'aria-checked'), 'true');
    assert.equal(await page.getAttribute('.chat-menu [data-view="others"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="size-l"]');
    assert.equal(page.lb.chats().at(-1), 'chat style l');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-style')), 'l');
    assert.match(await page.textContent('#chat-log p.note:last-of-type'), /everyone sees your lines Large and Bold/);
    await page.fill('#chat-text', 'my big line');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.me');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('#chat-log p.me')).fontSize), '15px');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="size-l"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="weight-r"]');
    assert.equal(page.lb.chats().at(-1), 'chat style lr');
    // Others' styles off: theirs in the Zone's, yours still yours.
    await page.click('#room [data-chat]');
    await page.click('.chat-menu [data-view="others"]');
    assert.deepEqual(await look(501), ['', '13px', '16px', '700', 'Zone Chat Pixel']);
    assert.deepEqual(await look(502), ['', '13px', '16px', '700', 'Zone Chat Pixel']);
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('#chat-log p.me')).fontSize), '15px', 'yours as everyone sees it');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-others')), 'off');
    // Smooth text: the same sizes in Arial.
    await page.click('#room [data-chat]');
    await page.click('.chat-menu [data-view="smooth"]');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('#chat-log p.me')).fontFamily.split(',')[0]), 'Arial');
    assert.deepEqual(page.errors, []);
    await page.ctx.close();
    // Kept for next time.
    const again = await open({ store: { 'jkdf2mp-chat-style': 'sr', 'jkdf2mp-chat-others': 'off' } });
    await openRoom(again);
    await again.waitForSelector('#chat-log p.old');
    assert.equal(again.lb.chats()[0], 'chat style sr', 'before chat in');
    assert.match(again.lb.chats()[1], /^chat in nar-shaddaa /);
    await again.click('#room [data-chat]');
    assert.equal(await again.getAttribute('.chat-menu [data-view="size-s"]', 'aria-checked'), 'true');
    assert.equal(await again.getAttribute('.chat-menu [data-view="weight-r"]', 'aria-checked'), 'true');
    assert.equal(await again.getAttribute('.chat-menu [data-view="others"]', 'aria-checked'), 'false');
    await again.click('.chat-menu [data-view="size-m"]');
    await again.click('#room [data-chat]');
    await again.click('.chat-menu [data-view="weight-b"]');
    assert.equal(again.lb.chats().at(-1), 'chat style -');
    assert.equal(await again.evaluate(() => localStorage.getItem('jkdf2mp-chat-style')), null);
    await again.ctx.close();
});

await test('the chat text, from Chat\'s menu: Classic (the Zone\'s pixels, sharp) to start with, Smooth kept for next time', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    const family = () => page.evaluate(() => getComputedStyle(document.getElementById('chat-log')).fontFamily);
    assert.match(await family(), /^"Zone Chat Pixel"/, 'classic to start with');
    assert.equal(await page.evaluate(() => document.fonts.check("bold 13px 'Zone Chat Pixel'") && document.fonts.check("13px 'Zone Chat Pixel'")), true, 'both faces load');
    // One of the font's pixels is one screen pixel here (no zoom, 1x), the first line on a whole pixel.
    const fit = () => page.evaluate(() => {
        const log = document.getElementById('chat-log'), r = log.firstElementChild.getBoundingClientRect(), d = devicePixelRatio;
        return { zoom: log.style.zoom, inner: log.style.getPropertyValue('--chat-zoom'), x: r.left * d % 1, y: r.top * d % 1 };
    });
    const f = await fit();
    assert.equal(f.zoom, '');
    assert.equal(f.inner, '');
    assert.ok(Math.min(f.x, 1 - f.x) < 0.02 && Math.min(f.y, 1 - f.y) < 0.02, 'on whole pixels: ' + JSON.stringify(f));
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="classic"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="smooth"]');
    assert.match(await family(), /^Arial/);
    assert.equal(await page.evaluate(() => document.getElementById('room').classList.contains('classic')), false, 'the room smooth too');
    await page.reload();
    await page.waitForFunction(() => document.documentElement.classList.contains('zone-open'));
    await openRoom(page);
    await page.waitForSelector('#room-chat:not([hidden])');
    assert.match(await family(), /^Arial/, 'kept');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="smooth"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="classic"]');
    assert.match(await family(), /^"Zone Chat Pixel"/, 'classic again');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-text')), null);
    await page.ctx.close();
});

await test('a name\'s menu: Ignore hides its lines on this browser (Undo, and kept), Report tells the lobby', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    // Nothing in force: no line under the box.
    assert.equal(await page.isVisible('#chat-rule'), false);
    await page.click('#chat-log [data-chat-who="12"]');
    const items = await page.$$eval('.chat-menu button', bs => bs.map(b => b.textContent));
    assert.deepEqual(items, ['Ignore DarkJedi_7', 'Report this line', 'Cancel']);
    await page.click('.chat-menu button:text("Report this line")');
    await eventually(() => page.lb.chats().includes('chat report 12'), 'chat report');
    await page.waitForSelector('#chat-log p.note');
    assert.match(await page.textContent('#chat-log p.note'), /Reported\. A moderator will look at it\./);
    await page.click('#chat-log [data-chat-who="12"]');
    await page.click('.chat-menu button:text("Ignore DarkJedi_7")');
    assert.equal(await page.$('#chat-log [data-chat-who="12"]'), null, 'hidden');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-ignore')), '["darkjedi_7"]');
    assert.equal(await page.isVisible('#chat-rule'), true);
    assert.match(await page.textContent('#chat-rule'), /^Ignoring 1 name on this browser/);
    await page.click('#chat-log [data-chat-undo]');
    await page.waitForSelector('#chat-log [data-chat-who="12"]');
    // Esc closes the menu, not the room window.
    await page.click('#chat-log [data-chat-who="11"]');
    await page.keyboard.press('Escape');
    assert.equal(await page.$('.chat-menu'), null);
    assert.equal(await page.evaluate(() => document.getElementById('room').open), true);
    await page.ctx.close();
});

await test('without a name: the name box, then in by that name; a name someone has, or a web address, is turned down', async () => {
    const page = await open({ noName: true });
    page.lb.taken = 'DarkJedi_7';
    await openRoom(page, 'bespin-demo');
    await eventually(() => page.lb.chats().length > 0, 'chat in');
    assert.match(page.lb.chats()[0], /^chat in bespin-demo [0-9a-f]{32}$/);
    await page.waitForSelector('#chat-name:not([hidden])');
    assert.equal(await page.isVisible('#chat-say'), false);
    await page.fill('#chat-name-text', 'DarkJedi_7');
    await page.click('#chat-name button[type=submit]');
    await page.waitForFunction(() => document.getElementById('chat-name-why').textContent !== '');
    assert.match(await page.textContent('#chat-name-why'), /Someone else in this room is using that name/);
    // A web address for a name (the lobby's linkish): turned down, and the
    // box doesn't keep it.
    await page.fill('#chat-name-text', 'jkcheats.com');
    await page.click('#chat-name button[type=submit]');
    await page.waitForFunction(() => /no web addresses/.test(document.getElementById('chat-name-why').textContent));
    assert.equal(await page.isVisible('#chat-say'), false);
    // Four names from this connection in the room already: read only.
    await page.fill('#chat-name-text', 'Crowd5');
    await page.click('#chat-name button[type=submit]');
    await page.waitForFunction(() => /Four names from your internet connection/.test(document.getElementById('chat-name-why').textContent));
    assert.equal(await page.isVisible('#chat-say'), false);
    await page.fill('#chat-name-text', 'Bespin Fan');
    await page.click('#chat-name button[type=submit]');
    await eventually(() => / /.test(page.lb.chats().at(-1)) && unb64(page.lb.chats().at(-1).split(' ')[4] || '') === 'Bespin Fan', 'in by the name');
    await page.waitForSelector('#chat-say:not([hidden])');
    assert.equal(await page.isVisible('#chat-name'), false);
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-watch-name')), 'Bespin Fan');
    await page.ctx.close();
});

// Characters as the game keeps them (mountSaves: IDBFS, a database for each
// game's player/ and persist/ folders): [name, ms ago]; picked: the
// registry's playerShortName.
function saveCharacters(page, chars, picked) {
    return page.evaluate(([chars, picked]) => {
        function put(dbName, files) {
            return new Promise((resolve, reject) => {
                const req = indexedDB.open(dbName, 21);
                req.onupgradeneeded = () => req.result.createObjectStore('FILE_DATA').createIndex('timestamp', 'timestamp', { unique: false });
                req.onsuccess = () => {
                    const tx = req.result.transaction('FILE_DATA', 'readwrite');
                    for (const [path, v] of files) tx.objectStore('FILE_DATA').put(v, path);
                    tx.oncomplete = () => { req.result.close(); resolve(); };
                    tx.onerror = () => reject(tx.error);
                };
                req.onerror = () => reject(req.error);
            });
        }
        const files = [];
        for (const [name, ago] of chars) {
            const at = new Date(Date.now() - ago);
            files.push(['/jk1/player/' + name, { timestamp: at, mode: 16895 }],
                       ['/jk1/player/' + name + '/' + name + '.plr', { timestamp: at, mode: 33206, contents: new Uint8Array(4) }]);
        }
        const reg = new TextEncoder().encode(JSON.stringify({ playerShortName: picked, fullscreen: 0 }));
        return put('/jk1/player', files).then(() => picked === undefined ? null :
            put('/jk1/persist', [['/jk1/persist', { timestamp: new Date(), mode: 16895 }],
                                 ['/jk1/persist/registry.json', { timestamp: new Date(), mode: 33206, contents: reg }]]));
    }, [chars, picked]);
}
async function nameSaid(page) {
    await page.reload();
    await page.waitForFunction(() => document.documentElement.classList.contains('zone-open'));
    page.lb.said.length = 0;
    await openRoom(page);
    await eventually(() => page.lb.chats().some(l => /^chat in nar-shaddaa [0-9a-f]{32} /.test(l)), 'chat in with a name');
    return unb64(page.lb.chats().find(l => /^chat in nar-shaddaa [0-9a-f]{32} /.test(l)).split(' ')[4]);
}

await test('the game\'s character picked last in this browser is the name, before any box', async () => {
    const page = await open({ noName: true });
    await saveCharacters(page, [['Antonio', 0], ['OldGuy', 86400000]], 'oldguy');
    assert.equal(await nameSaid(page), 'OldGuy');
    await page.waitForSelector('#chat-say:not([hidden]) textarea:not([disabled])');
    assert.equal(await page.isVisible('#chat-name'), false, 'never asked');
    await page.ctx.close();
});

await test('without the game\'s pick, the character whose file was written last', async () => {
    const page = await open({ noName: true });
    await saveCharacters(page, [['Antonio', 0], ['OldGuy', 86400000]]);
    assert.equal(await nameSaid(page), 'Antonio');
    await page.ctx.close();
});

await test('a page without saved characters doesn\'t make their database', async () => {
    const page = await open({ noName: true });
    await openRoom(page);
    await page.waitForSelector('#chat-name:not([hidden])');
    const dbs = await page.evaluate(async () => (await indexedDB.databases()).map(d => d.name));
    assert.deepEqual(dbs.filter(n => /player/.test(n)), []);
    await page.ctx.close();
});

await test('a moderator\'s link: kept, out of the address, given in the room; Moderate and the menu\'s tools', async () => {
    const page = await open({ hash: '#chatmod=' + KEY });
    assert.equal(await page.evaluate(() => location.hash), '');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-mod')), KEY);
    // It opens Nar Shaddaa's window.
    await eventually(() => page.lb.chats().includes('chat mod ' + b64(KEY)), 'chat mod after the log');
    const i = page.lb.chats().findIndex(l => l.startsWith('chat mod'));
    assert.match(page.lb.chats()[i - 1], /^chat in nar-shaddaa /);
    await page.waitForSelector('#mod-button:not([hidden])');
    assert.equal(await page.textContent('#mod-button'), 'Moderate (1)');
    await page.click('#chat-log [data-chat-who="12"]');
    const items = await page.$$eval('.chat-menu button', bs => bs.map(b => b.textContent));
    assert.deepEqual(items, ['Ignore', 'Report this line', 'Mute for 1 hour', 'Mute for 24 hours', 'Mute for 7 days',
                             'Delete this line', 'Cancel']);
    await page.click('.chat-menu button:text("Mute for 24 hours")');
    await page.click('#chat-log [data-chat-who="12"]');
    await page.click('.chat-menu button:text("Delete this line")');
    assert.deepEqual(page.lb.chats().slice(-2), ['chat mute 86400 12', 'chat del 12']);
    // The panel.
    await page.click('#mod-button');
    await page.check('.mod-panel input[data-mod=slow]');
    await page.click('.mod-panel button:text("Clear this room\'s chat…")');
    await page.click('.mod-panel button:text("Clear it for everyone")');
    await page.click('.mod-panel button:text("Unmute")');
    await page.click('.mod-panel button:text("Mute 24 h")');
    await eventually(() => page.lb.chats().includes('chat dismiss 8'), 'panel lines');
    assert.deepEqual(page.lb.chats().slice(-5), ['chat slow on', 'chat clear', 'chat unmute 7', 'chat mute 86400 r8', 'chat dismiss 8']);
    await page.keyboard.press('Escape');
    assert.equal(await page.$('.mod-panel'), null);
    assert.equal(await page.evaluate(() => document.getElementById('room').open), true);
    // His lines carry MOD.
    await page.fill('#chat-text', 'keep it friendly');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.me .chat-tag');
    assert.match(await page.textContent('#chat-log p.me'), /^\d{1,2}:\d\d [AP]MMODRogue_Nine> keep it friendly$/);
    await page.ctx.close();
});

await test('a moderator key the lobby turns down is forgotten', async () => {
    const page = await open({ store: { 'jkdf2mp-chat-mod': 'wrongwrongwrong1234' } });
    await openRoom(page);
    await eventually(() => page.lb.chats().some(l => l.startsWith('chat mod ')), 'chat mod');
    await eventually(async () => (await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-mod'))) === null, 'forgotten');
    assert.equal(await page.isVisible('#mod-button'), false);
    await page.ctx.close();
});

await test('a window opened and closed at once (a Join game link) keeps the moderator key', async () => {
    const page = await open({ store: { 'jkdf2mp-chat-mod': KEY }, logDelay: 150 });
    await page.waitForFunction(() => typeof openRoom === 'function' && document.getElementById('room'));
    await page.waitForTimeout(300);
    // What joinLinkReady does: the room's window, then roomAction closes it for the game.
    await page.evaluate(() => { openRoom('nar-shaddaa'); document.getElementById('room').close(); });
    await eventually(() => page.lb.chats().includes('chat out'), 'chat out');
    await page.waitForTimeout(600);
    const said = page.lb.chats();
    assert.deepEqual(said.filter(l => l.startsWith('chat mod')), [], 'no key for a room it left: ' + said.join(' | '));
    assert.equal(said.at(-1), 'chat out', 'and out again after the late log');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-mod')), KEY);
    // Back in the room later: the key goes, and Moderate shows.
    await openRoom(page);
    await page.waitForSelector('#mod-button:not([hidden])');
    assert.deepEqual(page.errors, []);
    await page.ctx.close();
});

await test('a moderator key told to wait (too many wrong ones from the address) is kept and tried again', async () => {
    const page = await open({ store: { 'jkdf2mp-chat-mod': KEY }, modWait: 1 });
    await openRoom(page);
    await eventually(async () => (await logText(page)).some(t => /Too many wrong moderator keys/.test(t)), 'the note');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-mod')), KEY);
    assert.equal(await page.isVisible('#mod-button'), false);
    await page.waitForSelector('#mod-button:not([hidden])', { timeout: 10000 });
    assert.equal(page.lb.chats().filter(l => l.startsWith('chat mod')).length, 2);
    assert.deepEqual(page.errors, []);
    await page.ctx.close();
});

await test('muted: the box says until when, and takes nothing', async () => {
    const page = await open();
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    page.lb.send('you', { name: 'Rogue_Nine', muted: Date.now() + H, mod: 0 });
    await page.waitForFunction(() => document.getElementById('chat-text').disabled);
    assert.match(await page.getAttribute('#chat-text', 'placeholder'), /^You're muted in room chat until \d{1,2}:\d\d [AP]M\.$/);
    await page.ctx.close();
});

await test('on a big screen the room window grows as a whole (Smooth text); Moderate and a name\'s menu open by what opened them', async () => {
    const page = await open({ hash: '#chatmod=' + KEY, device: { viewport: { width: 2560, height: 1310 } }, store: { 'jkdf2mp-chat-text': 'smooth' } });
    await page.waitForSelector('#mod-button:not([hidden])');
    const win = await page.evaluate(() => {
        const r = document.getElementById('room'), b = r.getBoundingClientRect();
        return { zoom: r.style.zoom, w: Math.round(b.width), h: Math.round(b.height) };
    });
    assert.equal(win.zoom, '1.42');
    assert.ok(win.h <= 1310 - 32 && win.h > 1200 && win.w > 1800, JSON.stringify(win));
    await page.click('#mod-button');
    const panel = await page.evaluate(() => {
        const b = document.getElementById('mod-button').getBoundingClientRect();
        const p = document.querySelector('.mod-panel').getBoundingClientRect();
        return { dx: p.left - b.left, dy: p.top - b.bottom };
    });
    assert.ok(Math.abs(panel.dx) < 6 && panel.dy >= 0 && panel.dy < 8, 'under its button: ' + JSON.stringify(panel));
    await page.keyboard.press('Escape');
    await page.click('#chat-log [data-chat-who="12"]');
    const menu = await page.evaluate(() => {
        const b = document.querySelector('#chat-log [data-chat-who="12"]').getBoundingClientRect();
        const m = document.querySelector('.chat-menu').getBoundingClientRect();
        return { dx: m.left - b.right, dy: m.top - b.top };
    });
    assert.ok(menu.dx > 0 && menu.dx < 20 && Math.abs(menu.dy) < 10, 'beside the name: ' + JSON.stringify(menu));
    // Esc on a second menu closes the menu, not the room window (Chrome
    // lets the window's own close be stopped only once between clicks).
    await page.keyboard.press('Escape');
    assert.deepEqual(await page.evaluate(() => [document.getElementById('room').open, !!document.querySelector('.chat-menu')]),
                     [true, false]);
    // A smaller browser window: back to its own size.
    await page.setViewportSize({ width: 1366, height: 657 });
    await page.waitForFunction(() => document.getElementById('room').style.zoom === '');
    assert.equal(await page.evaluate(() => Math.round(document.getElementById('room').getBoundingClientRect().width)), 1284);
    await page.ctx.close();
});

await test('Classic text (the default): the whole room window in pixel fonts, each the one made for its size; it grows in whole screen pixels', async () => {
    // A 1x screen: no growing (1.42 would make the pixels uneven); Smooth grows it again.
    const page = await open({ device: { viewport: { width: 2560, height: 1310 } } });
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    const fams = () => page.evaluate(() => {
        const room = document.getElementById('room'), out = {};
        const w = document.createTreeWalker(room, NodeFilter.SHOW_TEXT);
        for (let n; (n = w.nextNode());) {
            const el = n.parentElement;
            if (!n.textContent.trim() || !el.getClientRects().length) continue;
            const cs = getComputedStyle(el);
            const fam = cs.fontFamily.split(',')[0].replace(/["']/g, '').trim(), size = parseFloat(cs.fontSize);
            const m = fam.match(/^Zone Room Pixel (?:Tahoma )?(\d+)$/);
            const ok = m ? +m[1] === size : fam === 'Zone Chat Pixel' ? size === 13 : /^Zone Chat Pixel (\d+)$/.test(fam) ? +fam.split(' ').pop() === size : el.matches('.drop');
            if (!ok) out[fam + ' ' + size] = n.textContent.trim().slice(0, 20);
        }
        return { zoom: room.style.zoom, classic: room.classList.contains('classic'), off: out };
    });
    let f = await fams();
    assert.equal(f.classic, true);
    assert.equal(f.zoom, '', 'not grown on a 1x screen');
    assert.deepEqual(f.off, {}, 'every text in its own size\'s pixel font');
    await page.click('#room [data-chat]');
    assert.equal(await page.getAttribute('.chat-menu [data-view="classic"]', 'aria-checked'), 'true');
    await page.click('.chat-menu [data-view="smooth"]');
    f = await fams();
    assert.equal(f.classic, false);
    assert.equal(f.zoom, '1.42', 'Smooth grows it');
    assert.equal(await page.evaluate(() => getComputedStyle(document.querySelector('#room h1')).fontFamily.split(',')[0]), 'Verdana');
    await page.ctx.close();
    // A 2x screen grows it to 150%.
    const page2 = await open({ device: { viewport: { width: 2000, height: 1420 }, deviceScaleFactor: 2 } });
    await openRoom(page2);
    await page2.waitForSelector('#chat-log p.old');
    assert.equal(await page2.evaluate(() => document.getElementById('room').style.zoom), '1.5');
    await page2.ctx.close();
});

await test('on a phone the chat fits under the room, with the box in sight', async () => {
    const page = await open({ device: devices['Pixel 7'] });
    await openRoom(page);
    await page.waitForSelector('#chat-log p.old');
    const box = await page.locator('#chat-text').boundingBox();
    const vp = page.viewportSize();
    assert.ok(box.y + box.height <= vp.height, 'the box is in the window: ' + JSON.stringify(box));
    assert.equal(await page.getAttribute('#chat-text', 'placeholder'), 'Talk to the room');
    await page.ctx.close();
});

const NOTICE = 'Welcome! Read the [Steam guide](https://steamcommunity.com/sharedfiles/filedetails/?id=3843366345).\n' +
               'Discord: https://discord.gg/gdjhdcHgyX. Not links: javascript:alert(1) [x](javascript:alert(1)) <b>bold</b>';
async function reopen(page) {
    await page.click('#room .close');
    await eventually(() => page.lb.room === '', 'out of the chat');
    await openRoom(page);
    await eventually(() => page.lb.room === 'nar-shaddaa', 'in again');
    await page.waitForSelector('#chat-log p[data-came]');
    await page.waitForTimeout(150);
}

await test('the announcement: under "You came in", links only for http and https, the first time on this browser or every time', async () => {
    const page = await open({ notice: { on: true, v: 5, text: NOTICE, every: false, at: Date.now() } });
    await openRoom(page);
    await page.waitForSelector('#chat-log p.notice');
    assert.equal(await page.evaluate(() => document.querySelector('#chat-log p[data-came]').nextElementSibling.className), 'notice');
    assert.equal(await page.textContent('#chat-log p.notice'),
                 'ANNOUNCEMENTWelcome! Read the Steam guide.\nDiscord: discord.gg/gdjhdcHgyX. Not links: javascript:alert(1) ' +
                 '[x](javascript:alert(1)) <b>bold</b> (only you see this)');
    const links = await page.$$eval('#chat-log p.notice a', as => as.map(a => [a.textContent, a.href, a.target, a.rel]));
    assert.deepEqual(links, [['Steam guide', 'https://steamcommunity.com/sharedfiles/filedetails/?id=3843366345', '_blank', 'noopener noreferrer nofollow'],
                             ['discord.gg/gdjhdcHgyX', 'https://discord.gg/gdjhdcHgyX', '_blank', 'noopener noreferrer nofollow']]);
    assert.equal(await page.$('#chat-log p.notice b'), null, 'never HTML');
    assert.equal(await page.evaluate(() => localStorage.getItem('jkdf2mp-chat-notice')), '5');
    // Lines said later go under it; it isn't anyone's line (no name's menu).
    await page.fill('#chat-text', 'thanks');
    await page.press('#chat-text', 'Enter');
    await page.waitForSelector('#chat-log p.me');
    assert.equal(await page.$('#chat-log p.notice [data-chat-who]'), null);
    // The first time only: not when the window opens again.
    await reopen(page);
    assert.equal(await page.$('#chat-log p.notice'), null, 'shown once on this browser');
    // Every time: each time the window opens.
    page.lb.notice.every = true;
    await reopen(page);
    await page.waitForSelector('#chat-log p.notice');
    // New words (a new version) show once more, the first time only.
    page.lb.notice = { on: true, v: 6, text: 'Game night Friday!', every: false, at: Date.now() };
    await reopen(page);
    assert.match(await page.textContent('#chat-log p.notice'), /^ANNOUNCEMENTGame night Friday!/);
    await reopen(page);
    assert.equal(await page.$('#chat-log p.notice'), null);
    // Off: none.
    page.lb.notice.every = true;
    page.lb.notice.on = false;
    await reopen(page);
    assert.equal(await page.$('#chat-log p.notice'), null);
    assert.deepEqual(page.errors, []);
    await page.ctx.close();
});

await test('Moderate: the owner writes the announcement, Show me previews it, Save sends it; another moderator sees it as it is', async () => {
    const page = await open({ hash: '#chatmod=' + KEY });
    await page.waitForSelector('#mod-button:not([hidden])');
    await page.click('#mod-button');
    const legends = await page.$$eval('.mod-panel legend', ls => ls.map(l => l.textContent));
    assert.deepEqual(legends.slice(0, 2), ['This room', 'Announcement (all three rooms)']);
    assert.equal(await page.inputValue('.mod-panel textarea'), '');
    assert.equal(await page.textContent('.mod-panel .ann-box .count'), '0/500');
    assert.equal(await page.isDisabled('.mod-panel button:text("Save")'), true);
    assert.equal(await page.isDisabled('.mod-panel button:text("Show me")'), true);
    await page.check('.mod-panel input[data-notice=on]');
    await page.fill('.mod-panel textarea', 'Hi there, see https://example.org/x');
    assert.equal(await page.textContent('.mod-panel .ann .saved'), 'Not saved yet');
    assert.equal(await page.textContent('.mod-panel .ann-box .count'), '35/500');
    await page.click('.mod-panel button:text("Show me")');
    await page.waitForSelector('#chat-log p.notice');
    assert.match(await page.textContent('#chat-log p.notice'), /^ANNOUNCEMENTHi there, see example\.org\/x \(preview, only you see this\)$/);
    await page.check('.mod-panel input[value=every]');
    assert.equal(await page.inputValue('.mod-panel textarea'), 'Hi there, see https://example.org/x', 'the words stay');
    await page.click('.mod-panel button:text("Save")');
    await eventually(() => page.lb.chats().some(l => l.startsWith('chat notice ')), 'chat notice');
    const sent = JSON.parse(unb64(page.lb.chats().find(l => l.startsWith('chat notice ')).split(' ')[2]));
    assert.deepEqual(sent, { on: true, text: 'Hi there, see https://example.org/x', every: true, fix: false });
    await eventually(async () => /^Saved /.test(await page.textContent('.mod-panel .ann .saved')), 'saved');
    assert.equal(await page.isDisabled('.mod-panel button:text("Save")'), true);
    // A new report (the panel drawn again) keeps what's being typed and where.
    await page.fill('.mod-panel textarea', 'abc');
    await page.focus('.mod-panel textarea');
    await page.evaluate(() => { const t = document.querySelector('.mod-panel textarea'); t.setSelectionRange(1, 1); });
    page.lb.send('mods', page.lb.mods());
    await page.waitForTimeout(150);
    assert.equal(await page.inputValue('.mod-panel textarea'), 'abc');
    assert.deepEqual(await page.evaluate(() => { const t = document.activeElement; return [t.tagName, t.selectionStart]; }), ['TEXTAREA', 1]);
    // Past six lines: can't be saved.
    await page.fill('.mod-panel textarea', '1\n2\n3\n4\n5\n6\n7');
    assert.equal(await page.textContent('.mod-panel .ann-box .count'), '7/6 lines');
    assert.equal(await page.isDisabled('.mod-panel button:text("Save")'), true);
    await page.ctx.close();
    // Another moderator's key: read only.
    const page2 = await open({ hash: '#chatmod=' + KEY, owner: false, notice: { on: true, v: 2, text: 'Be nice', every: true, at: Date.now() } });
    await page2.waitForSelector('#mod-button:not([hidden])');
    await page2.click('#mod-button');
    assert.equal(await page2.inputValue('.mod-panel textarea'), 'Be nice');
    assert.equal(await page2.isDisabled('.mod-panel textarea'), true);
    assert.equal(await page2.$('.mod-panel button:text("Save")'), null);
    assert.match(await page2.textContent('.mod-panel .ann .fine'), /^Only the site owner's moderator link can change it/);
    assert.deepEqual(page2.errors, []);
    await page2.ctx.close();
});

await browser.close();
server.close();
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
