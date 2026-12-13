// Tests for the browser build's network code: the JavaScript in
// src/Platform/Networking/WSRelay/stdComm_WSRelay.c (its EM_JS functions),
// run here with made-up WebSockets, WebRTC and lobby, for a host and its
// joiners in one room. In Node: node packaging/wasm/test/transport-test.mjs
//
// The made-up WebRTC links two games once their offer and answer have
// crossed, unless the test says those two can't link, and opens each
// negotiated channel once both ends have made it. Messages take the time the
// test gives that pair of games, and an unordered channel that never resends
// can lose them. The lobby passes signals and relays packets as
// jkdf2mp-bb-server's does.

import { readFileSync } from 'node:fs';
import assert from 'node:assert/strict';

const read = path => readFileSync(new URL('../../../' + path, import.meta.url), 'utf8');
const relayC = read('src/Platform/Networking/WSRelay/stdComm_WSRelay.c');
const netstatsJs = read('packaging/wasm/netstats.js');
// The netcode this build speaks, which the engine hands wsrelay_js_connect.
const NETCODE = Number(/#define STDCOMM_WSRELAY_NETCODE \((\d+)\)/.exec(read('src/Platform/Networking/WSRelay/stdComm_WSRelay.h'))[1]);

// The EM_JS functions: name -> { params, body }. Each starts on a line of its
// own and ends with a line that is just "});".
function emJsFunctions(source) {
    const fns = {};
    const re = /^EM_JS\(\s*[^,]+,\s*(\w+)\s*,\s*\(([^)]*)\)\s*,\s*\{\s*$/gm;
    let m;
    while ((m = re.exec(source))) {
        const end = source.indexOf('\n});', re.lastIndex);
        const params = m[2].split(',').map(p => p.trim()).filter(Boolean).map(p => /(\w+)\s*$/.exec(p)[1]);
        fns[m[1]] = { params, body: source.slice(re.lastIndex, end) };
    }
    return fns;
}
const EM_JS = emJsFunctions(relayC);

const flush = () => new Promise(resolve => setImmediate(resolve));

// One clock for every game. Timers run in order as it moves on, and promises
// settle after each one.
function makeWorld() {
    let now = 1000, order = 0, nextId = 0;
    const timers = new Map();
    const world = {
        now: () => now,
        later(fn, ms) {
            const id = ++nextId;
            timers.set(id, { id, at: now + Math.max(0, ms || 0), fn, order: order++ });
            return id;
        },
        every(fn, ms) {
            const id = ++nextId;
            timers.set(id, { id, at: now + ms, fn, order: order++, every: ms });
            return id;
        },
        cancel(id) {
            timers.delete(id);
        },
        async run(ms) {
            const end = now + ms;
            await flush();
            for (;;) {
                let next = null;
                for (const t of timers.values())
                    if (!next || t.at < next.at || (t.at === next.at && t.order < next.order)) next = t;
                if (!next || next.at > end) break;
                now = Math.max(now, next.at);
                if (next.every) {
                    next.at += next.every;
                    next.order = order++;
                } else {
                    timers.delete(next.id);
                }
                next.fn();
                await flush();
            }
            now = end;
            await flush();
        },
        // How long a message takes one way between two games, and whether
        // two games can link directly.
        oneWay: () => 10,
        canLink: () => true,
        lose: () => false,
        games: [],
    };
    world.lobby = makeLobby(world);
    return world;
}

// ---- The lobby: signals and relayed packets, as lobby.js passes them.

function makeLobby(world) {
    const conns = new Map();   // ws -> { room, id }
    const rooms = new Map();   // room -> { host, peers: Map(id -> ws) }
    const lobby = {
        links: true,           // says "lobby links" and passes signals between joiners
        turn: false,           // says "turn" and answers turn with TURN credentials
        turnMs: 100,           // how long getting them takes
        turnTtl: 86400,        // how many seconds they last, 0 for none (only STUN)
        pw: false,             // says "pw": it checks room passwords, so its list carries none
        feed: false,           // says "feed": it takes a feed of a watched room's match
        listed: '3 1 ' + '00'.repeat(240), // what it answers list with: <room> <players> <entry>
        delay: 20,             // how long the lobby takes to pass something on
        said: [],              // the control lines games sent it, but signal and ping
        signals: [],
        asked: [],             // who asked for TURN credentials: [id, when]
        relayed: 0,
        pong: true,            // answers ping, as lobby.js does without waking up (relay.py doesn't)
        tooBig: 0,             // messages over its 64 KiB, for which lobby.js closes the socket
        accept(ws) {
            conns.set(ws, { room: 0, id: 0 });
        },
        opened(ws) {
            lobby.send(ws, 'ice ' + btoa(JSON.stringify(STUN)));
            const can = (lobby.links ? ['links'] : []).concat(lobby.turn ? ['turn'] : [], lobby.pw ? ['pw'] : [],
                                                                lobby.feed ? ['feed'] : []);
            if (can.length) lobby.send(ws, 'lobby ' + can.join(' '));
        },
        send(ws, data) {
            world.later(() => ws.deliver(data), lobby.delay);
        },
        seat(ws, room, id) {
            conns.set(ws, { room, id });
            if (!rooms.has(room)) rooms.set(room, { host: null, peers: new Map() });
            const r = rooms.get(room);
            if (id === 1) r.host = ws;
            else r.peers.set(id, ws);
            lobby.send(ws, `seat ${room} ${id} ${'0'.repeat(32)}`);
            if (id > 1 && r.host) lobby.send(r.host, `peer-joined ${id}`);
        },
        receive(ws, data) {
            const c = conns.get(ws), r = rooms.get(c.room);
            if ((typeof data === 'string' ? data.length : data.byteLength) > 64 * 1024) {
                lobby.tooBig++;
                return;
            }
            if (data === 'ping') {
                if (lobby.pong) lobby.send(ws, 'pong');
                return;
            }
            if (typeof data === 'string') {
                const [op, to, blob] = data.split(' ');
                if (op !== 'signal' && op !== 'ping') lobby.said.push(data);
                if (op === 'list') lobby.send(ws, 'list ' + lobby.listed);
                // A socket that dropped takes its seat back.
                if (op === 'rejoin' || op === 'rehost') {
                    const parts = data.split(' ');
                    const room = Number(parts[1]), id = op === 'rehost' ? 1 : Number(parts[2]);
                    const rr = rooms.get(room);
                    conns.set(ws, { room, id });
                    if (id === 1) rr.host = ws;
                    else rr.peers.set(id, ws);
                    lobby.send(ws, op === 'rehost' ? `rehosted ${room}` : `rejoined ${room} ${id}`);
                    return;
                }
                if (op === 'turn' && lobby.turn && r) {
                    lobby.asked.push([c.id, world.now()]);
                    const n = lobby.asked.length;
                    world.later(() => ws.deliver('ice ' + btoa(JSON.stringify(lobby.turnTtl ? STUN.concat([turnServer(n)]) : STUN)) +
                                                 (lobby.turnTtl ? ' ' + lobby.turnTtl : '')), lobby.turnMs);
                }
                if (op !== 'signal' || !r) return;
                const id = Number(to);
                const target = lobby.links ? (id === 1 ? r.host : r.peers.get(id))
                                           : r.host === ws ? r.peers.get(id) : id === 1 ? r.host : null;
                let obj = null;
                try { obj = JSON.parse(atob(blob)); } catch (e) {}
                lobby.signals.push({ from: c.id, to: id, passed: !!target && target !== ws, at: world.now(), obj });
                if (target && target !== ws) lobby.send(target, `signal ${c.id} ${blob}`);
                return;
            }
            if (!r || data.byteLength < 8) return;
            const view = new DataView(data);
            const idTo = view.getUint32(4, true);
            const target = (r.host === ws || (idTo !== 0 && idTo !== 1)) ? r.peers.get(idTo) : r.host;
            if (r.host !== ws) view.setUint32(0, c.id, true);
            if (target && target !== ws) {
                lobby.relayed++;
                lobby.send(target, data);
            }
        },
    };
    return lobby;
}

const STUN = [{ urls: ['stun:stun.example.org:3478'] }];
// The nth credentials the lobby hands out.
const turnServer = n => ({ urls: ['turn:turn.example.org:3478?transport=udp'], username: 'user' + n, credential: 'pass' + n });

function makeWebSocket(world) {
    return class WebSocket {
        constructor(url) {
            this.url = url;
            this.readyState = 0;
            this.binaryType = 'blob';
            // A room's feed (jkdf2mp-bb-server's src/feed.js): it keeps what
            // it's sent, in world.feeds.
            if (url.indexOf('/feed/') >= 0) {
                this.feed = true;
                this.sent = [];
                (world.feeds = world.feeds || []).push(this);
                world.later(() => {
                    if (this.readyState !== 0) return;
                    // A feed out of reach (world.feedDown): it never opens.
                    if (world.feedDown) {
                        this.end(1006);
                        return;
                    }
                    this.readyState = 1;
                    if (this.onopen) this.onopen();
                }, 1);
                return;
            }
            world.lobby.accept(this);
            world.later(() => {
                this.readyState = 1;
                if (this.onopen) this.onopen();
                world.lobby.opened(this);
            }, 1);
        }
        send(data) {
            if (this.readyState !== 1) throw new Error('InvalidStateError');
            if (this.feed) {
                this.sent.push(typeof data === 'string' ? data : copy(data));
                return;
            }
            world.lobby.receive(this, typeof data === 'string' ? data : copy(data));
        }
        close(code) {
            this.readyState = 3;
            this.closedWith = code || 1005;
        }
        // The feed closes it, with this code.
        end(code) {
            if (this.readyState === 3) return;
            this.readyState = 3;
            if (this.onclose) this.onclose({ code, reason: '' });
        }
        // The lobby goes away.
        drop() {
            if (this.readyState === 3) return;
            this.readyState = 3;
            if (this.onclose) this.onclose({ code: 1006, reason: '' });
        }
        deliver(data) {
            if (this.readyState === 1 && this.onmessage) this.onmessage({ data });
        }
    };
}

function copy(data) {
    if (data instanceof ArrayBuffer) return data.slice(0);
    return data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
}

// ---- WebRTC.

function makeRtc(world, game) {
    class DataChannel {
        constructor(pc, label, opts) {
            Object.assign(this, {
                pc, label, id: opts.id, ordered: opts.ordered !== false, resends: opts.maxRetransmits !== 0,
                readyState: 'connecting', bufferedAmount: 0, binaryType: 'blob', sent: 0,
                onopen: null, onclose: null, onmessage: null,
            });
        }
        send(data) {
            if (this.readyState !== 'open') throw new Error('InvalidStateError');
            this.sent++;
            const bytes = copy(data), from = this.pc.game, remote = this.pc.remote;
            const to = remote.game;
            if (!this.resends && world.lose(from.id, to.id, this.label)) return;
            world.later(() => {
                const other = remote.channels[this.id];
                if (other && other.readyState === 'open' && other.onmessage) other.onmessage({ data: bytes });
            }, world.oneWay(from.id, to.id, this.label));
        }
        close() {
            this.end();
        }
        start() {
            if (this.readyState !== 'connecting') return;
            this.readyState = 'open';
            if (this.onopen) this.onopen();
        }
        end() {
            if (this.readyState === 'closed') return;
            this.readyState = 'closed';
            if (this.onclose) this.onclose();
        }
    }

    let made = 0;
    return class RTCPeerConnection {
        constructor(config) {
            // As Chrome does: a TURN server needs its username and credential.
            for (const s of config.iceServers || [])
                for (const u of [].concat(s.urls))
                    if (/^turns?:/.test(u) && !(s.username && s.credential))
                        throw new Error('InvalidAccessError');
            this.config = config;
            this.game = game;
            this.name = 'g' + game.id + '-' + (++made);
            this.channels = {};
            this.connectionState = 'new';
            this.remote = null;
            this.localDescription = null;
            this.remoteDescription = null;
            this.onconnectionstatechange = null;
            this.onicecandidate = null;
            world.pcs = world.pcs || new Map();
            world.pcs.set(this.name, this);
            game.pcs.push(this);
        }
        createDataChannel(label, opts) {
            const ch = new DataChannel(this, label, opts);
            this.channels[opts.id] = ch;
            if (this.connectionState === 'connected' && this.remote.channels[opts.id]) {
                ch.start();
                this.remote.channels[opts.id].start();
            }
            return ch;
        }
        createOffer() {
            return Promise.resolve({ type: 'offer', sdp: this.name });
        }
        createAnswer() {
            return Promise.resolve({ type: 'answer', sdp: this.name });
        }
        setLocalDescription(d) {
            this.localDescription = { type: d.type, sdp: d.sdp, toJSON: () => ({ type: d.type, sdp: d.sdp }) };
            this.tryConnect();
            return Promise.resolve();
        }
        setRemoteDescription(d) {
            this.remoteDescription = d;
            this.tryConnect();
            return Promise.resolve();
        }
        addIceCandidate() {
            return Promise.resolve();
        }
        getStats() {
            return Promise.resolve(new Map());
        }
        tryConnect() {
            const other = this.remoteDescription && world.pcs.get(this.remoteDescription.sdp);
            if (!other || !this.localDescription || !other.remoteDescription || other.remoteDescription.sdp !== this.name ||
                !other.localDescription || this.remote)
                return;
            this.setState('connecting');
            other.setState('connecting');
            world.later(() => {
                if (this.connectionState !== 'connecting' || other.connectionState !== 'connecting') return;
                if (!world.canLink(this.game.id, other.game.id)) {
                    this.setState('failed');
                    other.setState('failed');
                    return;
                }
                this.remote = other;
                other.remote = this;
                this.setState('connected');
                other.setState('connected');
                for (const id in this.channels) {
                    if (other.channels[id]) {
                        this.channels[id].start();
                        other.channels[id].start();
                    }
                }
            }, 2 * world.oneWay(this.game.id, other.game.id));
        }
        setState(state) {
            if (this.connectionState === state || this.connectionState === 'closed') return;
            this.connectionState = state;
            if (this.onconnectionstatechange) this.onconnectionstatechange();
        }
        close() {
            if (this.connectionState === 'closed') return;
            this.connectionState = 'closed';
            for (const ch of Object.values(this.channels)) ch.readyState = 'closed';
            const other = this.remote;
            if (other) world.later(() => other.drop(), world.oneWay(this.game.id, other.game.id));
        }
        // The other end went away, or the path between them did.
        drop() {
            if (this.connectionState === 'closed') return;
            for (const ch of Object.values(this.channels)) ch.end();
            this.setState('disconnected');
        }
    };
}

// ---- Games.

// A game with this file's JavaScript and netstats.js, as openjkdf2.js has
// them, whose player is id in room 1. old: a window with ?netold. relayUrl:
// the lobby's address, as the page gives it.
function makeGame(world, { id, old = false, netsim, relayUrl = 'ws://lobby/relay' } = {}) {
    const game = { id, pcs: [], log: [], queue: null, beacons: [] };
    const Module = { jkRelayUrl: relayUrl };
    if (old) Module.jkNetOld = true;
    if (netsim) Module.jkNetSim = netsim;
    new Function('Module', 'setInterval', netstatsJs)(Module, () => 0);
    const clock = Module.jkNetStats.lib.clock;
    clock.now = () => world.now();
    clock.later = (fn, ms) => world.later(fn, ms);
    clock.random = seeded(id * 7919);
    const mem = new ArrayBuffer(1 << 16);
    const heap = new Uint8Array(mem);
    const env = {
        Module,
        HEAPU8: heap, HEAPU16: new Uint16Array(mem), HEAP32: new Int32Array(mem),
        UTF8ToString: p => {
            let end = p;
            while (p && heap[end]) end++;
            return new TextDecoder().decode(heap.slice(p, end));
        },
        stringToUTF8: (str, p, max) => {
            const b = new TextEncoder().encode(String(str));
            const n = Math.max(0, Math.min(b.length, (max | 0) - 1));
            heap.set(b.subarray(0, n), p);
            heap[p + n] = 0;
            return n;
        },
        lengthBytesUTF8: () => 0,
        performance: { now: () => world.now() },
        setTimeout: (fn, ms) => world.later(fn, ms), clearTimeout: t => world.cancel(t),
        setInterval: (fn, ms) => world.every(fn, ms), clearInterval: t => world.cancel(t),
        WebSocket: makeWebSocket(world), RTCPeerConnection: makeRtc(world, game),
        console: { log: t => game.log.push(t), warn: t => game.log.push(t), error: t => game.log.push(t) },
        window: undefined, location: undefined,
        // The match summary goes with sendBeacon.
        navigator: { sendBeacon: (url, body) => game.beacons.push({ url, body: JSON.parse(body) }) > 0 }, fetch: undefined,
        // A message the page posts to itself, taken when game.post says
        // (slowFrames), or at once.
        MessageChannel: class {
            constructor() {
                const port1 = { onmessage: null };
                this.port1 = port1;
                this.port2 = { postMessage: data => (game.post || (fn => world.later(fn, 0)))(() => port1.onmessage && port1.onmessage({ data })) };
            }
        },
    };
    game.js = {};
    for (const [name, fn] of Object.entries(EM_JS)) {
        const f = new Function(...Object.keys(env), ...fn.params, fn.body);
        game.js[name] = (...args) => f(...Object.values(env), ...args);
    }
    game.Module = Module;
    game.mem = env.HEAPU8;
    game.js.wsrelay_js_connect(NETCODE);
    game.net = Module.jkNet;
    world.games.push(game);
    return game;
}

function seeded(seed) {
    let x = seed >>> 0;
    return () => {
        x = (x * 1664525 + 1013904223) >>> 0;
        return x / 4294967296;
    };
}

// The engine sends a packet (DirectPlay_Send): idTo, the bytes after the
// 8-byte header, and whether it's this player's own position update.
function send(game, idTo, body, ownPos = false) {
    const bytes = new Uint8Array(8 + body.length);
    const view = new DataView(bytes.buffer);
    view.setUint32(0, game.isHost ? 1 : game.id, true);
    view.setUint32(4, idTo, true);
    bytes.set(body, 8);
    game.mem.set(bytes, 1024);
    return game.js.wsrelay_js_send_packet(1024, bytes.length, idTo, ownPos ? 1 : 0);
}

// What the engine gets (DirectPlay_Receive): game packets, oldest first.
function received(game) {
    const out = game.net.queue.filter(d => typeof d !== 'string');
    game.net.queue = game.net.queue.filter(d => typeof d === 'string');
    return out.map(d => {
        const view = new DataView(d);
        return { from: view.getUint32(0, true), to: view.getUint32(4, true), msg: view.getUint16(8, true),
                 resend: view.getUint16(10, true), n: d.byteLength >= 16 ? view.getUint32(12, true) : null, bytes: d };
    });
}

// A player's position update, DSS_THINGPOS with 64 bytes: its thing's guid,
// then n where the position goes, to tell them apart.
function position(n) {
    const body = new Uint8Array(4 + 64);
    const view = new DataView(body.buffer);
    view.setUint16(0, 1, true);
    view.setUint32(4, n, true);
    return body;
}

// Any other message, with a resend id, numbered n.
function message(n) {
    const body = new Uint8Array(4 + 12);
    const view = new DataView(body.buffer);
    view.setUint16(0, 30, true);
    view.setUint16(2, (n % 60000) + 1, true);
    view.setUint32(4, n, true);
    return body;
}

// A host and joiners in room 1, in a match. ids: the joiners'. Each joiner
// offers the host a link as it starts (wsrelay_js_rtc_begin).
// The game's page runs frames F ms long from now on, back to back (1 ms
// apart), as a slow computer's does: the engine notes each as it starts
// (wsrelay_js_frame) and then look() runs, as the map pump does. What comes
// on the lobby's socket during one is taken after the frame after it, as
// Chrome does with frames of 33 ms and more, and a message the page posts to
// itself right after its own frame. Returns what stops it.
function slowFrames(world, game, F, look = () => {}) {
    const period = F + 1, T0 = world.now();
    const inFrame = t => (t - T0) % period < F;
    const frameEnd = t => T0 + Math.floor((t - T0) / period) * period + F;
    const ws = game.net.ws, deliver = ws.deliver;
    ws.deliver = function(data) {
        const now = world.now();
        if (!inFrame(now)) return deliver.call(ws, data);
        world.later(() => deliver.call(ws, data), frameEnd(now) + period - now);
    };
    game.post = fn => world.later(fn, inFrame(world.now()) ? frameEnd(world.now()) - world.now() : 0);
    const frame = () => {
        game.js.wsrelay_js_frame();
        look();
    };
    frame();
    const id = world.every(frame, period);
    return () => {
        world.cancel(id);
        ws.deliver = deliver;
        game.post = null;
    };
}

async function room(world, joiners, { hostOld = false } = {}) {
    const host = makeGame(world, { id: 1, old: hostOld });
    host.isHost = true;
    await world.run(5);
    world.lobby.seat(host.net.ws, 1, 1);
    host.js.wsrelay_js_rtc_begin(1);
    const out = [host];
    for (const j of joiners) {
        const game = makeGame(world, typeof j === 'number' ? { id: j } : j);
        await world.run(5);
        world.lobby.seat(game.net.ws, 1, game.id);
        await world.run(50);
        game.js.wsrelay_js_rtc_begin(0);
        out.push(game);
    }
    await world.run(500);
    return out;
}

const tests = [];
const test = (name, fn) => tests.push({ name, fn });

test('the player\'s own position updates take the fast lane, and everything else the reliable channel', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    assert.ok(host.net.peers[2].open && join.net.peers[1].open, 'linked');
    assert.equal(join.net.peers[1].pos.readyState, 'open');
    assert.equal(host.net.peers[2].pos.readyState, 'open');
    send(join, 1, position(7), true);
    send(join, 1, message(8));
    send(join, 1, position(9));      // a position of something else, from a cog
    await world.run(100);
    const got = received(host);
    assert.deepEqual(got.map(p => p.n), [7, 8, 9]);
    assert.ok(got.every(p => p.from === 2 && p.to === 1));
    assert.equal(got[0].bytes.byteLength, 8 + 4 + 64, 'the engine gets the packet without the lane\'s number');
    assert.equal(join.net.stats.fastSent, 1);
    assert.equal(host.net.stats.fastRecv, 1);
    assert.equal(join.net.peers[1].dc.sent, 2);
    // And the other way.
    send(host, 2, position(10), true);
    await world.run(100);
    assert.deepEqual(received(join).map(p => p.n), [10]);
    assert.equal(host.net.stats.fastSent, 1);
});

test('a window with ?netold opens no fast lane, so its links carry positions as before', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [{ id: 2, old: true }]);
    assert.ok(host.net.peers[2].open);
    assert.equal(join.net.peers[1].pos, undefined);
    assert.equal(host.net.peers[2].pos, undefined, 'the host only opens it when the joiner says it has it');
    send(join, 1, position(1), true);
    send(host, 2, position(2), true);
    await world.run(100);
    assert.deepEqual(received(host).map(p => p.n), [1]);
    assert.deepEqual(received(join).map(p => p.n), [2]);
    assert.equal(join.net.stats.fastSent + host.net.stats.fastSent, 0);
});

test('an update older than one already taken from that player is dropped', async () => {
    const world = makeWorld();
    const [host] = await room(world, [2]);
    const fast = (seq, n) => {
        const body = position(n);
        const buf = new ArrayBuffer(4 + 8 + body.length);
        const view = new DataView(buf);
        view.setUint32(0, seq, true);
        view.setUint32(4, 2, true);
        view.setUint32(8, 1, true);
        new Uint8Array(buf).set(body, 12);
        host.net.onFastPacket(2, buf);
    };
    fast(4294967290, 1);
    fast(4294967292, 2);
    fast(4294967291, 3);     // late
    fast(4294967292, 4);     // again
    fast(3, 5);              // past the wrap
    await world.run(10);
    assert.deepEqual(received(host).map(p => p.n), [1, 2, 5]);
    assert.equal(host.net.stats.fastOld, 2);
    // A number far behind: the joiner started over.
    fast(100000, 6);
    // One just behind, after a second of nothing: started over too.
    await world.run(1500);
    fast(99990, 7);
    fast(99991, 8);
    fast(99990, 9);
    await world.run(10);
    assert.deepEqual(received(host).map(p => p.n), [6, 7, 8]);
});

test('the host passes a joiner\'s updates on over its fast lane, or without the number over the reliable channel', async () => {
    const world = makeWorld();
    world.lobby.links = false;
    const [host, two, three, four] = await room(world, [2, { id: 3, old: true }, 4]);
    for (const n of [1, 2, 3]) {
        send(two, 3, position(n), true);
        send(two, 4, position(n), true);
    }
    send(two, 3, message(4));
    await world.run(200);
    assert.deepEqual(received(three).map(p => [p.from, p.n]), [[2, 1], [2, 2], [2, 3], [2, 4]]);
    assert.deepEqual(received(four).map(p => [p.from, p.n]), [[2, 1], [2, 2], [2, 3]]);
    assert.equal(four.net.stats.fastRecv, 3);
    assert.equal(three.net.stats.fastRecv, 0);
    assert.equal(host.net.stats.fastSent, 3);
    // With the joiner's own numbers: the host passed them on as they came.
    const seq = Object.keys(four.net.seqFrom);
    assert.deepEqual(seq, ['2 4']);
    assert.equal(four.net.seqFrom['2 4'].seq, two.net.seqTo[4]);
});

// What the engine reads for the next game packet (wsrelay_js_recv), past
// the lobby's text: its length, whether it came on the fast lane, and its
// number.
function recv(game) {
    const view = new DataView(game.mem.buffer);
    for (;;) {
        const len = game.js.wsrelay_js_recv(2048, 4096, 8000, 8008);
        if (len >= 0 && view.getInt32(8000, true)) continue;
        return { len, fast: view.getInt32(8008, true), seq: view.getUint32(8012, true),
                 n: len >= 16 ? view.getUint32(2048 + 12, true) : null };
    }
}

test('a fast lane update reaches the engine with its number, and its sender knows when it sent that one', async () => {
    const world = makeWorld();
    world.lobby.links = false;
    const [host, two, three] = await room(world, [2, 3]);
    send(two, 1, position(1), true);
    const sentAt = world.now();
    send(two, 1, message(2));
    await world.run(100);
    const a = recv(host), b = recv(host);
    assert.deepEqual([a.n, a.fast, a.seq], [1, 1, two.net.seqTo[1]]);
    assert.deepEqual([b.n, b.fast], [2, 0], 'a reliable message has no number');
    assert.equal(recv(host).len, -1);
    // A claim names the update; the sender looks up when it went.
    assert.equal(two.js.wsrelay_js_seq_sent_at(1, a.seq), sentAt);
    assert.equal(two.js.wsrelay_js_seq_sent_at(1, a.seq + 1), -1);
    assert.equal(two.js.wsrelay_js_seq_sent_at(3, a.seq), -1, 'numbers are each receiver\'s own');
    assert.equal(two.js.wsrelay_js_now(), world.now());
    // Through the host to another joiner, with the number the sender gave it
    // for that joiner.
    await world.run(1000);
    send(two, 3, position(3), true);
    const sentAt3 = world.now();
    await world.run(200);
    const c = recv(three);
    assert.deepEqual([c.n, c.fast, c.seq], [3, 1, two.net.seqTo[3]]);
    assert.equal(two.js.wsrelay_js_seq_sent_at(3, c.seq), sentAt3);
    // It remembers the last 256 it sent each player.
    for (let i = 0; i < 256; i++) send(two, 3, position(10 + i), true);
    assert.equal(two.js.wsrelay_js_seq_sent_at(3, c.seq), -1);
    assert.ok(two.js.wsrelay_js_seq_sent_at(3, c.seq + 1) > 0);
});

test('a backlog of 20,000 messages reaches the engine in order, quickly, and the queue ends empty', async () => {
    const world = makeWorld();
    const game = makeGame(world, { id: 2 });
    await world.run(5);
    const view = new DataView(game.mem.buffer);
    const N = 20000;
    const put = (from, to) => {
        for (let i = from; i < to; i++) {
            const d = new ArrayBuffer(16);
            new DataView(d).setUint32(12, i, true);
            game.net.queue.push(d);
        }
    };
    put(0, N);
    const got = [];
    let half = null;
    const started = performance.now();
    for (;;) {
        const len = game.js.wsrelay_js_recv(2048, 4096, 8000, 8008);
        if (len < 0) break;
        if (view.getInt32(8000, true)) continue;  // the lobby's text
        got.push(view.getUint32(2048 + 12, true));
        if (got.length === N / 2) {
            half = game.net.queue.length;
            put(N, N + 10);  // more come in while it drains: they go behind the backlog
        }
    }
    const ms = performance.now() - started;
    assert.equal(got.length, N + 10);
    assert.ok(got.every((n, i) => n === i), 'in order');
    assert.ok(half <= N / 2, `the taken half is let go: ${half} left in the array`);
    assert.equal(game.net.queue.length, 0, 'empty at the end');
    // With shift() this took 200-550 ms in Node 22 on a 2.1 GHz cloud CPU.
    assert.ok(ms < 150, `took ${ms.toFixed(0)} ms`);
});

test('through the relay, a player\'s updates go to each player at most every 200 ms, with their time or without', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host, join] = await room(world, [2]);
    // One thing per size: 52 and 64 bytes as before, 60 and 72 with the
    // time Hit what you see adds (stdComm_WSRelayMotion.c).
    const sizes = [52, 64, 60, 72];
    for (let i = 0; i < 50; i++) {
        sizes.forEach((size, guid) => {
            const body = new Uint8Array(4 + size);
            const view = new DataView(body.buffer);
            view.setUint16(0, 1, true);
            view.setUint32(4, guid, true);
            send(join, 1, body, true);
        });
        await world.run(20);
    }
    await world.run(500);
    const got = received(host).filter(m => m.msg === 1);
    sizes.forEach((size, guid) => {
        const n = got.filter(m => m.n === guid && m.bytes.byteLength === 8 + 4 + size).length;
        assert.ok(n >= 5 && n <= 6, size + ' bytes: ' + n + ' of 50 in 1 s');
    });
    assert.equal(join.net.stats.wsSent + join.net.stats.wsSkipped, 200);
});

test('behind a backlog, an update is dropped rather than sent late', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    join.net.peers[1].pos.bufferedAmount = 5000;
    send(join, 1, position(1), true);
    join.net.peers[1].pos.bufferedAmount = 0;
    send(join, 1, position(2), true);
    await world.run(100);
    assert.deepEqual(received(host).map(p => p.n), [2]);
    assert.equal(join.net.stats.fastBacklog, 1);
});

test('?netsim on the fast lane loses updates and lets them pass each other, and only newer ones get through', async () => {
    const world = makeWorld();
    const [host] = await room(world, [{ id: 2, netsim: 'rtt:100,jitter:60,loss:10' }]);
    const join = world.games[1];
    for (let i = 1; i <= 300; i++) world.later(() => send(join, 1, position(i), true), i * 10);
    await world.run(4000);
    const got = received(host).map(p => p.n);
    assert.ok(got.length > 150 && got.length < 290, 'got ' + got.length);
    for (let i = 1; i < got.length; i++) assert.ok(got[i] > got[i - 1], 'in order: ' + got.slice(i - 1, i + 1));
    assert.ok(host.net.stats.fastOld > 5, 'some came after newer ones: ' + host.net.stats.fastOld);
    // Each counted where it came from, on the fast lane.
    const p = host.Module.jkNetStats.lib.players()[2];
    assert.equal(p.positions.length, got.length);
    assert.ok(p.fast.every(Boolean));
    assert.match(host.Module.jkNetStats.text().join('\n'), /positions: [\d.]+\/s \(100% on the fast lane\)/);
});

test('two joiners link up, and what one sends the other stays in order across the switch', async () => {
    const world = makeWorld();
    // Through the host is slow, the joiners' own link is quick.
    world.oneWay = (a, b) => (a === 1 || b === 1 ? 60 : 5);
    const [host, two, three] = await room(world, [2, 3]);
    let n = 0;
    const timer = world.every(() => {
        n++;
        send(two, 3, message(n));
        send(three, 2, message(n));
        send(two, 3, position(100000 + n), true);
    }, 10);
    await world.run(3000);
    world.cancel(timer);
    await world.run(500);
    assert.ok(two.net.peers[3] && two.net.peers[3].open && three.net.peers[2].open, 'linked');
    assert.equal(two.net.route(3), 3);
    assert.equal(three.net.route(2), 2);
    for (const [game, from] of [[three, 2], [two, 3]]) {
        const got = received(game).filter(p => p.msg === 30);
        assert.deepEqual(got.map(p => p.n), Array.from({ length: n }, (_, i) => i + 1), 'all, in order, from ' + from);
        assert.ok(got.every(p => p.from === from));
    }
    // The link's own frames never reach an engine.
    for (const game of [host, two, three])
        assert.ok(received(game).every(p => p.msg !== 0x4C4A));
    // Later packets went straight there: the host passed on only those
    // from before the switch.
    const viaHost = host.net.stats.dcRecv;
    send(two, 3, message(n + 1));
    await world.run(100);
    assert.equal(host.net.stats.dcRecv, viaHost);
    assert.deepEqual(received(three).map(p => p.n), [n + 1]);
    // Positions between them took their link's fast lane.
    assert.ok(two.net.peers[3].pos.sent > 50);
    assert.ok(world.lobby.signals.some(s => s.from === 2 && s.to === 3 && s.passed));
});

// Each joiner's position updates to the others, every 20 ms: what makes
// them say hello.
function chatter(world, games) {
    let n = 0;
    return world.every(() => {
        n++;
        for (const a of games)
            for (const b of games)
                if (a !== b) send(a, b.id, position(n), true);
    }, 20);
}

test('they link once they hear from each other; the lower id offers, and offers from a higher id or without a key are ignored', async () => {
    const world = makeWorld();
    const [, two, three] = await room(world, [2, 3]);
    await world.run(2000);
    assert.equal(two.net.peers[3], undefined, 'not before they hear from each other');
    chatter(world, [two, three]);
    await world.run(2000);
    const offers = world.lobby.signals.filter(s => {
        return s.passed && ((s.from === 2 && s.to === 3) || (s.from === 3 && s.to === 2));
    });
    assert.ok(offers.length >= 2, 'offer and answer');
    assert.equal(three.pcs.filter(pc => pc.connectionState !== 'closed').length, 2, 'one to the host, one to 2');
    const offer = (game, from, x) => game.net.onSignal(from, { d: { type: 'offer', sdp: 'x' }, x });
    const pcs = three.pcs.length;
    offer(two, 3, { k: 5 });
    offer(three, 2, {});
    await world.run(10);
    assert.equal(three.pcs.length, pcs);
    assert.ok(two.net.peers[3] && two.net.peers[3].open, 'the link was left alone');
});

test('an old lobby, or a joiner with ?netold, keeps two joiners going through the host', async () => {
    for (const setup of ['old lobby', 'netold']) {
        const world = makeWorld();
        if (setup === 'old lobby') world.lobby.links = false;
        const [, two, three] = await room(world, [2, setup === 'netold' ? { id: 3, old: true } : 3]);
        for (let i = 1; i <= 20; i++) world.later(() => send(two, 3, message(i)), i * 50);
        await world.run(3000);
        assert.equal(two.net.peers[3], undefined, setup);
        assert.equal(three.net.peers[2], undefined, setup);
        assert.equal(two.net.route(3), 1);
        assert.deepEqual(received(three).map(p => p.n), Array.from({ length: 20 }, (_, i) => i + 1), setup);
    }
});

test('joiners that can\'t link keep going through the host, and stop trying after four tries', async () => {
    const world = makeWorld();
    world.canLink = (a, b) => a === 1 || b === 1;
    const [, two, three] = await room(world, [2, 3]);
    const timer = world.every(() => {
        send(two, 3, message(1));
        send(three, 2, message(1));
    }, 1000);
    await world.run(5 * 60 * 1000);
    world.cancel(timer);
    const offers = world.lobby.signals.filter(s => s.from === 2 && s.to === 3).length;
    assert.equal(offers, 4);
    assert.equal(two.net.peers[3], undefined);
    assert.equal(two.net.route(3), 1);
    assert.ok(received(three).length > 250);
});

test('a joiners\' link that drops is closed, they go back through the host in order, and link again', async () => {
    const world = makeWorld();
    world.oneWay = (a, b) => (a === 1 || b === 1 ? 40 : 5);
    const [, two, three] = await room(world, [2, 3]);
    let n = 0;
    const timer = world.every(() => {
        send(two, 3, message(++n));
        send(three, 2, position(n), true);
    }, 10);
    await world.run(2000);
    assert.equal(two.net.route(3), 3);
    // The path between them goes.
    world.canLink = (a, b) => a === 1 || b === 1;
    two.net.peers[3].pc.drop();
    three.net.peers[2].pc.drop();
    await world.run(1000);
    assert.equal(two.net.peers[3], undefined);
    assert.equal(two.net.route(3), 1);
    // And comes back.
    world.canLink = () => true;
    await world.run(10000);
    world.cancel(timer);
    await world.run(500);
    assert.ok(two.net.peers[3] && two.net.peers[3].open, 'linked again');
    assert.equal(two.net.route(3), 3);
    const got = received(three).map(p => p.n);
    // Sent on the link as it went, so lost (their sithComm sends those
    // again); the rest in order.
    for (let i = 1; i < got.length; i++) assert.ok(got[i] > got[i - 1], 'in order at ' + i + ': ' + got.slice(i - 1, i + 1));
    assert.ok(got.length > n - 10, got.length + ' of ' + n);
});

test('a joiners\' link that drops and won\'t come back is tried again after 5, 15 and 45 s, then they stay on the host', async () => {
    const world = makeWorld();
    const [, two, three] = await room(world, [2, 3]);
    const timer = world.every(() => {
        send(two, 3, message(1));
        send(three, 2, message(1));
    }, 1000);
    await world.run(3000);
    assert.equal(two.net.route(3), 3);
    world.canLink = (a, b) => a === 1 || b === 1;
    const dropped = world.now();
    two.net.peers[3].pc.drop();
    three.net.peers[2].pc.drop();
    await world.run(5 * 60 * 1000);
    world.cancel(timer);
    const offers = world.lobby.signals.filter(s => s.from === 2 && s.to === 3 && s.at > dropped).map(s => s.at);
    const waits = offers.map((t, i) => (t - (i ? offers[i - 1] : dropped)) / 1000);
    const want = [5, 15, 45];
    assert.equal(waits.length, want.length, 'waits ' + waits);
    // Each after the last one failed, which takes the made-up WebRTC a moment.
    waits.forEach((w, i) => assert.ok(w >= want[i] && w < want[i] + 0.5, 'wait ' + i + ': ' + w));
    assert.equal(two.net.route(3), 1);
    assert.ok(received(three).length > 250);
});

test('a try at a joiners\' link that falls due while the other is quiet goes once they\'re heard from again', async () => {
    const world = makeWorld();
    world.canLink = (a, b) => a === 1 || b === 1;
    const [, two, three] = await room(world, [2, 3]);
    let threeSends = true;
    const timer = world.every(() => {
        send(two, 3, message(1));
        if (threeSends) send(three, 2, message(1));
    }, 1000);
    const offers = () => world.lobby.signals.filter(s => s.from === 2 && s.to === 3).length;
    // The first two tries fail, and 3 goes quiet (loading a level, say)
    // before the third, 15 s after the second.
    await world.run(12000);
    assert.equal(offers(), 2);
    threeSends = false;
    world.canLink = () => true;
    await world.run(30000);
    assert.equal(offers(), 2);
    assert.equal(two.net.route(3), 1);
    // Once 3 is heard from again, the third goes, and they link.
    threeSends = true;
    await world.run(5000);
    world.cancel(timer);
    await world.run(500);
    assert.equal(offers(), 3);
    assert.ok(two.net.peers[3] && two.net.peers[3].open, 'linked');
    assert.equal(two.net.route(3), 3);
});

test('packets over a joiners\' link wait for the switch, which comes after what went through the host', async () => {
    const world = makeWorld();
    world.oneWay = (a, b) => (a === 1 || b === 1 ? 300 : 5);
    const [, two, three] = await room(world, [2, 3]);
    // Before the link is up: through the host, 600 ms.
    const times = [];
    let n = 0;
    const timer = world.every(() => {
        send(two, 3, message(++n));
        times.push({ n, route: two.net.route(3) });
    }, 20);
    await world.run(6000);
    world.cancel(timer);
    await world.run(1000);
    assert.ok(times.some(t => t.route === 1) && times.some(t => t.route === 3), 'switched while sending');
    assert.deepEqual(received(three).map(p => p.n), Array.from({ length: n }, (_, i) => i + 1));
    assert.ok(three.net.peers[2].gotSwitch);
});

test('netstats.js counts a joiner\'s packets that the host passed on under that joiner', async () => {
    const world = makeWorld();
    world.lobby.links = false;
    const [, two, three] = await room(world, [2, 3]);
    for (let i = 1; i <= 10; i++) world.later(() => send(two, 3, position(i), true), i * 20);
    await world.run(1000);
    const players = three.Module.jkNetStats.lib.players();
    assert.equal(players[2].positions.length, 10);
    assert.ok(!players[1] || players[1].positions.length === 0);
});

// A host, and a joiner that starts its game (wsrelay_js_rtc_begin) once it
// has its seat; then every 10 ms each sends the other a message, numbered.
// Returns the games and a function that stops them and says how many each
// sent.
async function talking(world, joiner = { id: 2 }, { onSignal, ...hostOpts } = {}) {
    const host = makeGame(world, { id: 1, ...hostOpts });
    host.isHost = true;
    if (onSignal) host.net.onSignal = onSignal;
    await world.run(5);
    world.lobby.seat(host.net.ws, 1, 1);
    host.js.wsrelay_js_rtc_begin(1);
    const join = makeGame(world, joiner);
    await world.run(5);
    world.lobby.seat(join.net.ws, 1, join.id);
    await world.run(world.lobby.delay + 5);
    join.js.wsrelay_js_rtc_begin(0);
    let n = 0;
    const timer = world.every(() => {
        n++;
        send(join, 1, message(n));
        send(host, join.id, message(n));
    }, 10);
    return [host, join, () => {
        world.cancel(timer);
        return n;
    }];
}

// The numbered messages the engine got, in order.
const numbers = game => received(game).filter(p => p.msg === 30).map(p => p.n);
const inOrder = (got, what) => {
    for (let i = 1; i < got.length; i++) assert.ok(got[i] > got[i - 1], what + ', in order at ' + i + ': ' + got.slice(i - 1, i + 1));
};

test('what a joiner and its host send each other stays in order across their switch from the relay to their link', async () => {
    for (const netsim of [undefined, 'rtt:200,jitter:50']) {
        const world = makeWorld();
        world.lobby.delay = 150;      // the relay is slow, their link quick
        const [host, join, stop] = await talking(world, { id: 2, netsim });
        await world.run(3000);
        const n = stop();
        await world.run(1500);
        assert.ok(join.net.peers[1].open && host.net.peers[2].open, 'linked');
        assert.ok(join.net.peers[1].sw && host.net.peers[2].sw, 'both switch');
        assert.ok(join.net.stats.wsSent > 5 && join.net.stats.dcSent > 5 && host.net.stats.wsSent > 5 && host.net.stats.dcSent > 5,
                  'some went through the relay, then the rest over the link');
        const all = Array.from({ length: n }, (_, i) => i + 1);
        assert.deepEqual(numbers(host), all, 'from the joiner, netsim ' + netsim);
        assert.deepEqual(numbers(join), all, 'from the host, netsim ' + netsim);
        assert.ok(join.net.peers[1].gotSwitch && host.net.peers[2].gotSwitch);
        // The switches never reach an engine.
        assert.ok(received(host).concat(received(join)).every(p => p.msg !== 0x4C4A));
    }
});

test('with an older host, a joiner\'s link works as before: nothing waits for a switch, and a drop leaves it open', async () => {
    const world = makeWorld();
    const [host, join, stop] = await talking(world, { id: 2 }, { old: true });
    await world.run(2000);
    assert.ok(join.net.peers[1].open);
    assert.ok(!join.net.peers[1].sw && !host.net.peers[2].sw);
    join.net.peers[1].pc.drop();
    await world.run(3000);
    assert.ok(join.net.peers[1], 'kept, as it may come back');
    assert.equal(world.lobby.signals.filter(s => s.from === 2 && s.to === 1).length, 1, 'not offered again');
    const n = stop();
    await world.run(500);
    assert.ok(numbers(host).length > n - 60);
});

test('a link with the host that drops is closed at once and offered again, and what they send stays in order', async () => {
    const world = makeWorld();
    world.lobby.delay = 60;
    const [host, join, stop] = await talking(world);
    await world.run(1500);
    const first = join.net.peers[1];
    assert.ok(first.open);
    // The path between them goes for a while.
    world.canLink = () => false;
    join.net.peers[1].pc.drop();
    host.net.peers[2].pc.drop();
    await world.run(200);
    assert.equal(join.net.peers[1], undefined, 'the joiner closed it');
    assert.equal(host.net.peers[2], undefined, 'the host closed it');
    await world.run(1500);
    world.canLink = () => true;
    await world.run(4000);
    assert.ok(join.net.peers[1] && join.net.peers[1] !== first && join.net.peers[1].open, 'linked again');
    const n = stop();
    await world.run(1000);
    // Some sent on the link as it went are lost (their sithComm sends those
    // again); the rest come in order.
    for (const [game, what] of [[host, 'from the joiner'], [join, 'from the host']]) {
        const got = numbers(game);
        inOrder(got, what);
        assert.ok(got.length > n - 10, what + ': ' + got.length + ' of ' + n);
    }
    assert.equal(join.net.hostTries, 0, 'starts over once it\'s up');
});

test('a joiner that can\'t link with its host offers again after 1, 3, 9 and 27 s, then every minute, and plays through the relay', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host, join, stop] = await talking(world);
    await world.run(5 * 60 * 1000);
    const n = stop();
    await world.run(500);
    const offers = world.lobby.signals.filter(s => s.from === 2 && s.to === 1).map(s => s.at);
    const gaps = offers.slice(1).map((t, i) => (t - offers[i]) / 1000);
    const want = [1, 3, 9, 27, 60, 60, 60, 60];
    assert.equal(gaps.length, want.length, 'gaps ' + gaps);
    gaps.forEach((g, i) => assert.ok(Math.abs(g - want[i]) < 0.5, 'gap ' + i + ': ' + g));
    assert.ok(host.pcs.every(pc => pc.connectionState === 'closed' || pc === host.net.peers[2]?.pc), 'the host closed the failed ones');
    assert.deepEqual(numbers(host), Array.from({ length: n }, (_, i) => i + 1));
});

test('a link with the host that isn\'t up 15 s after its offer is offered again', async () => {
    const world = makeWorld();
    // The host never answers.
    const [host, join, stop] = await talking(world, { id: 2 }, { onSignal: () => {} });
    await world.run(15000 + 2000);
    stop();
    const offers = world.lobby.signals.filter(s => s.from === 2 && s.to === 1).map(s => s.at);
    assert.equal(offers.length, 2);
    assert.ok(Math.abs(offers[1] - offers[0] - 16000) < 50, 'after 15 s, then 1 s: ' + (offers[1] - offers[0]));
    assert.equal(host.pcs.length, 0);
});

test('TURN: a joiner asks for credentials once it has its seat, and its first offer waits for them, 2 s at most', async () => {
    for (const turnMs of [300, 5000]) {
        const world = makeWorld();
        world.lobby.turn = true;
        world.lobby.turnMs = turnMs;
        const [host, join, stop] = await talking(world);
        await world.run(8000);
        stop();
        const offer = world.lobby.signals.find(s => s.from === 2 && s.to === 1);
        const ask = world.lobby.asked.find(a => a[0] === 2);
        assert.ok(ask, 'asked');
        const pc = join.pcs[0];
        if (turnMs === 300) {
            assert.ok(Math.abs(offer.at - (ask[1] + 300)) <= 25, 'offered once it had them: ' + (offer.at - ask[1]));
            assert.equal(pc.config.iceServers.length, 2);
            assert.match(pc.config.iceServers[1].urls[0], /^turn:/);
            // The host asked when the joiner joined, and had them for its answer.
            assert.ok(world.lobby.asked.some(a => a[0] === 1));
            assert.match(JSON.stringify(host.pcs[0].config.iceServers), /turn:/);
        } else {
            assert.ok(offer.at - ask[1] >= 1900 && offer.at - ask[1] < 2100, 'offered after 2 s without them: ' + (offer.at - ask[1]));
            assert.deepEqual(pc.config.iceServers, STUN);
            // They came later, for the next link.
            assert.match(JSON.stringify(join.net.iceServers()), /turn:/);
        }
        assert.ok(join.net.peers[1].open, 'linked');
        assert.equal(world.lobby.asked.filter(a => a[0] === 2).length, 1, 'asked once');
        // A lobby without TURN: nobody asks or waits.
    }
    const world = makeWorld();
    const [, join] = await talking(world);
    await world.run(100);
    assert.equal(world.lobby.asked.length, 0);
    assert.ok(join.net.peers[1], 'offered at once');
    // Nor does a window with ?netold, which links as before.
    const old = makeWorld();
    old.lobby.turn = true;
    const [host2, join2] = await talking(old, { id: 2, old: true }, { old: true });
    await old.run(100);
    assert.equal(old.lobby.asked.length, 0);
    assert.ok(join2.net.peers[1], 'offered at once');
    assert.deepEqual(host2.net.iceServers(), STUN);
});

test('TURN: credentials are asked for again once half their time is up; a lobby that has none isn\'t asked again for a minute', async () => {
    const world = makeWorld();
    world.lobby.turn = true;
    world.lobby.turnTtl = 100;
    const [, join, stop] = await talking(world);
    await world.run(1000);
    stop();
    const asks = () => world.lobby.asked.filter(a => a[0] === 2).length;
    assert.equal(asks(), 1);
    const first = JSON.stringify(join.net.iceServers());
    assert.equal(join.net.askIce(), false, 'fresh');
    await world.run(50 * 1000);
    assert.equal(join.net.askIce(), true, 'half their time is up');
    await world.run(1000);
    assert.equal(asks(), 2);
    const second = JSON.stringify(join.net.iceServers());
    assert.ok(/turn:/.test(second) && second !== first, 'the new ones');
    // None this time: only STUN, without a time.
    world.lobby.turnTtl = 0;
    await world.run(50 * 1000);
    join.net.askIce();
    await world.run(1000);
    assert.equal(asks(), 3);
    assert.equal(JSON.stringify(join.net.iceServers()), second, 'still the ones that work, until they run out');
    await world.run(30 * 1000);
    assert.equal(join.net.askIce(), false, 'not again within a minute');
    await world.run(20 * 1000);
    assert.deepEqual(join.net.iceServers(), STUN, 'they ran out');
    await world.run(10 * 1000);
    assert.equal(join.net.askIce(), true);
});

test('TURN: the list every game gets when its socket opens never replaces credentials that still work', async () => {
    const world = makeWorld();
    world.lobby.turn = true;
    const [, join, stop] = await talking(world);
    await world.run(1000);
    const ice = JSON.stringify(join.net.iceServers());
    assert.match(ice, /turn:/);
    join.net.ws.drop();
    await world.run(3000);
    assert.equal(join.net.state, 1, 'back');
    assert.equal(JSON.stringify(join.net.iceServers()), ice);
    stop();
});

test('TURN servers the browser won\'t take are left out, and the link is made without them', async () => {
    const world = makeWorld();
    world.lobby.turn = true;
    const [host, join, stop] = await talking(world);
    await world.run(1000);
    // A list with no credential, and a new link.
    join.net.turn = [{ urls: ['turn:turn.example.org:3478'] }];
    join.net.turnEnds = world.now() + 1000000;
    join.net.closePeer(1);
    join.net.hostOffer();
    await world.run(1000);
    stop();
    assert.ok(join.net.peers[1] && join.net.peers[1].open, 'linked');
    assert.deepEqual(join.net.peers[1].pc.config.iceServers, STUN);
    assert.ok(join.net.log.some(t => /refused the TURN servers/.test(t)));
    assert.ok(host.net.peers[2].open);
});

test('a link\'s switch goes over the link when the relay is down, and nothing waits for a switch that can\'t come', async () => {
    const world = makeWorld();
    const [host, join, stop] = await talking(world);
    // The joiner loses the relay as their link comes up.
    let dropped = false;
    const watch = world.every(() => {
        const p = join.net.peers[1];
        if (!dropped && p && p.pc.remoteDescription) {
            dropped = true;
            join.net.ws.drop();
        }
    }, 1);
    await world.run(200);
    world.cancel(watch);
    assert.ok(dropped && join.net.peers[1].open && host.net.peers[2].open);
    // Nothing waited out its 3 s.
    assert.ok(host.net.peers[2].gotSwitch, 'the host got the joiner\'s switch over the link');
    assert.ok(join.net.peers[1].gotSwitch, 'the joiner took the host\'s packets');
    numbers(host);
    numbers(join);
    await world.run(100);
    assert.ok(numbers(host).length > 5 && numbers(join).length > 5, 'still coming, both ways');
    stop();
    assert.ok(!host.log.concat(join.log).some(t => /after 3 s/.test(t)));
    assert.ok(!host.net.log.concat(join.net.log).some(t => /after 3 s/.test(t)));
});

test('a joiner whose relay goes while it waits for its host\'s switch takes what came over the link at once', async () => {
    const world = makeWorld();
    world.lobby.delay = 1000;
    const [host, join, stop] = await talking(world);
    // Until the link is up, then a little.
    for (let i = 0; i < 500 && !(join.net.peers[1] && join.net.peers[1].open); i++) await world.run(10);
    await world.run(100);
    const p = join.net.peers[1];
    assert.ok(p.open && !p.gotSwitch && p.held.length > 3, 'waiting, with ' + (p.held && p.held.length));
    join.net.ws.drop();
    assert.ok(p.gotSwitch && !p.held.length);
    stop();
});

test('a game tells the lobby its build\'s netcode in the address, after what the address has, also when it reconnects', async () => {
    const world = makeWorld();
    const game = makeGame(world, { id: 2 });
    assert.equal(game.net.ws.url, 'ws://lobby/relay?net=' + NETCODE + '&pw=1');
    await world.run(5);
    game.net.ws.drop();
    game.js.wsrelay_js_connect(NETCODE);
    assert.equal(game.net.ws.url, 'ws://lobby/relay?net=' + NETCODE + '&pw=1');
    const other = makeGame(world, { id: 3, relayUrl: 'ws://lobby/relay?x=1' });
    assert.equal(other.net.ws.url, 'ws://lobby/relay?x=1&net=' + NETCODE + '&pw=1');
});

// ---- Room passwords.

// The password box as the engine hands it to wsrelay_js_join: UTF-16 units
// in the module's memory, then a 0.
function typed(game, text) {
    const at = 4096, units = new Uint16Array(game.mem.buffer, at, text.length + 1);
    for (let i = 0; i < text.length; i++) units[i] = text.charCodeAt(i);
    units[text.length] = 0;
    return at;
}

const joins = world => world.lobby.said.filter(line => /^join /.test(line));

// A game on the join screen: its socket is open and the lobby's list is in.
async function listed(world, opts = { id: 2 }) {
    const game = makeGame(world, opts);
    await world.run(100);
    game.net.ws.send('list jk1');
    await world.run(100);
    return game;
}

test('a game asks the lobby to check room passwords (pw=1); one with ?netold doesn\'t', async () => {
    const world = makeWorld();
    assert.match(makeGame(world, { id: 2 }).net.ws.url, /[?&]pw=1$/);
    const old = makeGame(world, { id: 3, old: true });
    assert.equal(old.net.ws.url, 'ws://lobby/relay?net=' + NETCODE);
    await world.run(5);
    old.net.ws.drop();
    old.js.wsrelay_js_connect(NETCODE);
    assert.equal(old.net.ws.url, 'ws://lobby/relay?net=' + NETCODE, 'nor when it reconnects');
});

test('a list from a lobby that says pw is one whose games it checks the passwords of; not without pw, or with ?netold', async () => {
    for (const [pw, old, checks] of [[true, false, 1], [false, false, 0], [true, true, 0]]) {
        const world = makeWorld();
        world.lobby.pw = pw;
        const game = await listed(world, { id: 2, old });
        const what = `lobby ${pw ? 'with' : 'without'} pw${old ? ', ?netold' : ''}`;
        assert.equal(game.net.lobbyCan.includes('pw'), pw, what);
        assert.equal(game.js.wsrelay_js_list_pw(), checks, what);
        // The engine still gets the list, and never the lobby line.
        assert.deepEqual(game.net.queue.filter(d => typeof d === 'string'), ['list ' + world.lobby.listed], what);
    }
});

test('what a list said about passwords stays until the next list: a socket that comes back without its lobby line yet changes nothing', async () => {
    const world = makeWorld();
    world.lobby.pw = true;
    const game = await listed(world);
    assert.equal(game.js.wsrelay_js_list_pw(), 1);
    // The lobby is replaced by one that doesn't check passwords, and is slow
    // to say so on the socket that comes back.
    world.lobby.pw = false;
    world.lobby.delay = 1000;
    game.net.ws.drop();
    game.js.wsrelay_js_connect(NETCODE);
    await world.run(10);
    assert.equal(game.net.state, 1, 'back');
    assert.deepEqual(game.net.lobbyCan, []);
    assert.equal(game.js.wsrelay_js_list_pw(), 1, 'the list on the screen came from a lobby that checks them');
    game.net.ws.send('list jk1');
    await world.run(500);
    assert.equal(game.js.wsrelay_js_list_pw(), 1, 'still, before the new list is in');
    await world.run(1000);
    assert.deepEqual(game.net.lobbyCan, ['links']);
    assert.equal(game.js.wsrelay_js_list_pw(), 0, 'the new list came from one that doesn\'t');
});

test('join carries the password typed as the hex of its UTF-16LE units, 31 at most, and nothing when it\'s empty', async () => {
    const world = makeWorld();
    world.lobby.pw = true;
    const game = await listed(world);
    for (const text of ['sekrit9', 'pässwörd', 'café€密', 'x'.repeat(40), ''])
        assert.equal(game.js.wsrelay_js_join(7, typed(game, text)), 1);
    // A lobby that doesn't check them gets none (the engine passes 0).
    assert.equal(game.js.wsrelay_js_join(7, 0), 1);
    assert.deepEqual(joins(world), [
        'join 7 73006500' + '6b007200' + '69007400' + '3900',
        'join 7 7000' + 'e400' + '73007300' + '7700' + 'f600' + '72006400',
        'join 7 630061006600' + 'e900' + 'ac20' + 'c65b',
        'join 7 ' + '7800'.repeat(31),
        'join 7',
        'join 7',
    ]);
    // As Node writes UTF-16LE.
    assert.equal(joins(world)[2], 'join 7 ' + Buffer.from('café€密', 'utf16le').toString('hex'));
});

test('join ends the seat this game had, and sends nothing while the socket is down', async () => {
    const world = makeWorld();
    world.lobby.pw = true;
    const game = await listed(world);
    game.net.seat = { room: 1, id: 2, key: '' };
    game.js.wsrelay_js_join(3, typed(game, 'sekrit9'));
    assert.equal(game.net.seat, null);
    game.net.ws.drop();
    assert.equal(game.js.wsrelay_js_join(3, typed(game, 'sekrit9')), 0);
    assert.equal(joins(world).length, 1);
});

test('the password typed shows up nowhere the page logs or saves', async () => {
    const world = makeWorld();
    world.lobby.pw = true;
    const game = await listed(world);
    game.js.wsrelay_js_join(3, typed(game, 'sekrit9'));
    await world.run(100);
    assert.equal(joins(world)[0], 'join 3 ' + Buffer.from('sekrit9', 'utf16le').toString('hex'));
    const logged = game.log.concat(game.net.log).join('\n');
    assert.ok(!/sekrit9|7300650/.test(logged), logged);
});

// The engine's side, which runs in C, read from its source: what it logs of
// a join with ?netlog (Main_bVerboseNetworking), and what the lobby's answers
// to a password become on the join screen.
test('the engine logs a join without the password, and shows the lobby\'s password answers', async () => {
    const body = (source, name) => {
        const m = new RegExp('\\n(?:static )?\\w+ ' + name + '\\([^)]*\\)\\n\\{\\n([\\s\\S]*?)\\n\\}\\n').exec(source);
        assert.ok(m, name);
        return m[1];
    };
    const sendJoin = body(relayC, 'wsrelay_SendJoin');
    assert.match(sendJoin, /wsrelay_verbosePrintf\("Relay << join %d%s\\n", room, pwPassword \? " <hidden>" : ""\);/);
    assert.doesNotMatch(sendJoin, /wsrelay_SendText/, 'which logs the whole line');
    const open = body(relayC, 'stdComm_Open');
    assert.match(open, /int bSendPw = wsrelay_aShownPw\[idx\] && \(jkGuiMultiplayer_aEntries\[idx\]\.sessionFlags & SESSIONFLAG_PASSWORD\);\n\s+wsrelay_SendJoin\(wsrelay_aShownRooms\[idx\], bSendPw \? pwPassword : NULL\);/);
    // error password: wrong (5), error password wait: too many wrong lately (6).
    assert.match(body(relayC, 'wsrelay_HandleText'),
                 /else if \(pCode && !strcmp\(pCode, "password"\)\)\n\s+wsrelay_joinError = \(pDetail && !strcmp\(pDetail, "wait"\)\) \? 6 : 5;/);
    assert.match(open, /if \(err == 5\)\n\s+return 0x88770154; \/\/ GUINET_WRONGPASSWORD\n\s+if \(err == 6\)\n\s+return STDCOMM_WSRELAY_PASSWORD_WAIT;/);
    const gui = read('src/Gui/jkGUIMultiplayer.c');
    assert.match(gui, /else if \( v10 == 0x88770154 \)\n\s+\{\n\s+v27 = jkStrings_GetUniStringWithFallback\("GUINET_WRONGPASSWORD"\);/);
    assert.match(gui, /else if \( v10 == STDCOMM_WSRELAY_PASSWORD_WAIT \)\n\s+\{\n\s+v27 = u"Too many wrong passwords for this game\. Wait a minute, then try again\.";/);
    // The join screen leaves the check to a lobby that checks, as to Imperial.
    assert.match(gui, /if \(stdComm_Imperial_bActive \|\| stdComm_WSRelay_LobbyChecksPassword\(v7\)\)\n\s+check = 0;/);
});

test('a game leaving a match posts its summary to /summary on the lobby\'s address, while its links are up, once', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    for (const g of [host, join]) {
        g.js.wsrelay_js_net_live(1, g.id, g.isHost ? 1 : 0);
        g.Module.jkNetStats.name(1, 'Jerec');
        g.Module.jkNetStats.name(2, 'Kyle');
    }
    // 40 s of a match: positions both ways, and netstats.js's ticks.
    for (let i = 0; i < 160; i++) {
        send(join, 1, position(i), true);
        send(host, 2, position(i), true);
        await world.run(250);
        for (const g of [host, join]) g.Module.jkNetStats.lib.tick();
    }
    assert.equal(join.beacons.length, 0);
    join.js.wsrelay_js_rtc_end();
    assert.equal(join.beacons.length, 1);
    assert.equal(join.beacons[0].url, 'http://lobby/summary');
    const s = join.beacons[0].body;
    assert.deepEqual([s.v, s.host, s.players, s.others.length, s.others[0].link], [1, false, 2, 1, 'direct']);
    assert.ok(s.secs >= 39 && s.secs <= 41, 'in the match ' + s.secs + ' s');
    assert.ok(!/Jerec|Kyle/.test(JSON.stringify(s)));
    assert.ok(join.net.log.some(line => /match summary sent \(\d+ bytes\)$/.test(line)), join.net.log.join('\n'));
    join.js.wsrelay_js_rtc_end();
    assert.equal(join.beacons.length, 1, 'once');
    // The host's goes when it leaves too.
    host.js.wsrelay_js_rtc_end();
    assert.deepEqual(host.beacons.map(b => [b.url, b.body.host]), [['http://lobby/summary', true]]);
});

test('the summary goes to /summary on the lobby\'s address, or where the page says', async () => {
    const world = makeWorld();
    for (const [relayUrl, want] of [['ws://lobby/relay', 'http://lobby/summary'],
                                    ['wss://jediknight.zone/relay', 'https://jediknight.zone/summary'],
                                    ['ws://127.0.0.1:8787/relay?x=1#y', 'http://127.0.0.1:8787/summary'],
                                    ['wss://example.org/lobby/relay', 'https://example.org/lobby/summary']])
        assert.equal(makeGame(world, { id: 3, relayUrl }).net.summaryUrl(), want, relayUrl);
    const game = makeGame(world, { id: 4 });
    game.Module.jkSummaryUrl = 'http://127.0.0.1:9000/x/summary?y=1';
    assert.equal(game.net.summaryUrl(), 'http://127.0.0.1:9000/x/summary');
    // Nothing to send: no match.
    assert.equal(game.net.sendSummary(), false);
    assert.equal(game.beacons.length, 0);
});

test('the landing page offers Join for the games of the netcode its game speaks', async () => {
    const page = /\n      var NETCODE = (\d+);\n/.exec(read('packaging/wasm/index.html'));
    assert.ok(page, 'index.html has NETCODE');
    assert.equal(Number(page[1]), NETCODE);
});

test('the lobby\'s list of what it can do stays out of the engine\'s queue', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    assert.deepEqual(join.net.lobbyCan, ['links']);
    assert.ok(!host.net.queue.includes('lobby links') && !join.net.queue.includes('lobby links'));
});

// ---- Transfer links (net.mapBulk).

// maps.js as far as the network code sees it: the host sends each frame back
// the way it came, and both ends note the way each came in.
function echoMaps(host, ...joiners) {
    host.maps = [];
    host.Module.jkMaps = {
        isFrame: () => false,
        onFrame(from, data, via) {
            host.maps.push({ from, via });
            host.net.mapSend(from, data, via);
        },
    };
    for (const j of joiners) {
        j.maps = [];
        j.Module.jkMaps = { isFrame: () => false, onFrame: (from, data, via) => j.maps.push({ from, via }) };
    }
}

const bulkSignals = world => world.lobby.signals.filter(s => s.obj && s.obj.b !== undefined);
const openPcs = game => game.pcs.filter(pc => pc.connectionState !== 'closed');

test('a joiner downloading opens three transfer links to its host, and each frame comes back the way it went', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    echoMaps(host, join);
    assert.ok(join.net.peers[1].bulkOk, 'the host said it takes them');
    assert.deepEqual(join.net.mapLanes(1), ['direct'], 'none before a download');
    join.net.mapBulk(1, true);
    await world.run(500);
    assert.deepEqual(join.net.mapLanes(1), ['direct', 'direct1', 'direct2', 'direct3']);
    assert.equal(host.net.bulkCount(2), 3);
    assert.equal(openPcs(join).length, 4, 'the main link and three more');
    for (const via of ['direct', 'direct1', 'direct2', 'direct3'])
        assert.equal(join.net.mapSend(1, new ArrayBuffer(32), via), via);
    await world.run(200);
    assert.deepEqual(host.maps.map(m => m.from + ' ' + m.via), ['2 direct', '2 direct1', '2 direct2', '2 direct3']);
    assert.deepEqual(join.maps.map(m => m.from + ' ' + m.via), ['1 direct', '1 direct1', '1 direct2', '1 direct3']);
    // Game packets never go over them.
    send(join, 1, message(5));
    await world.run(100);
    assert.deepEqual(received(host).map(p => p.n), [5]);
    assert.ok(Object.values(join.net.bulk[1]).every(l => !l.pc.channels[0]), 'a transfer link has only a map channel');
});

test('transfer links close 20 s after the last download, not while another runs', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    echoMaps(host, join);
    join.net.mapBulk(1, true);
    join.net.mapBulk(1, true);
    await world.run(500);
    join.net.mapBulk(1, false);
    await world.run(30000);
    assert.equal(join.net.mapLanes(1).length, 4, 'one download still runs');
    join.net.mapBulk(1, false);
    await world.run(19000);
    assert.equal(join.net.mapLanes(1).length, 4, 'kept for a while, for the next one');
    await world.run(1500);
    assert.deepEqual(join.net.mapLanes(1), ['direct']);
    assert.equal(join.net.bulkCount(), 0);
    assert.equal(host.net.bulkCount(), 0, 'the host let them go when they closed');
    assert.equal(openPcs(join).length, 1);
    assert.equal(openPcs(host).length, 1);
    assert.ok(join.net.peers[1].open && host.net.peers[2].open, 'the main link stays up');
    // A download after that opens them again.
    join.net.mapBulk(1, true);
    await world.run(500);
    assert.equal(join.net.mapLanes(1).length, 4);
});

test('a host from before transfer links, or a window with ?netold, gets no offer for one', async () => {
    for (const opts of [{ hostOld: true }, {}]) {
        const world = makeWorld();
        const [host, join] = await room(world, [opts.hostOld ? 2 : { id: 2, old: true }], opts);
        // A host from before them says nothing of them in its answer, as
        // one with ?netold doesn't.
        assert.ok(!join.net.peers[1].bulkOk);
        join.net.mapBulk(1, true);
        await world.run(2000);
        assert.deepEqual(join.net.mapLanes(1), ['direct']);
        assert.equal(bulkSignals(world).length, 0);
        assert.equal(openPcs(host).length, 1);
    }
});

test('transfer links wait for the main link, and go when it does', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host, join] = await room(world, [2]);
    join.net.mapBulk(1, true);
    await world.run(500);
    assert.deepEqual(join.net.mapLanes(1), [], 'the relay, then');
    assert.equal(bulkSignals(world).length, 0);
    world.canLink = () => true;
    await world.run(3000);
    assert.ok(join.net.mapDirect(1), 'the main link came up');
    join.net.mapLanes(1);
    await world.run(500);
    assert.equal(join.net.mapLanes(1).length, 4);
    world.canLink = () => false;
    join.net.peers[1].pc.drop();
    host.net.peers[2].pc.drop();
    await world.run(200);
    assert.equal(join.net.bulkCount(), 0, 'closed with the main link');
    assert.equal(host.net.bulkCount(), 0);
});

test('the host takes 12 transfer links at most at once, and a joiner it turned down tries again later', async () => {
    const world = makeWorld();
    const games = await room(world, [2, 3, 4, 5, 6]);
    const host = games[0], joiners = games.slice(1);
    echoMaps(host, ...joiners);
    for (const j of joiners) {
        j.net.mapBulk(1, true);
        await world.run(200);
    }
    await world.run(500);
    assert.equal(host.net.bulkCount(), 12);
    assert.deepEqual(joiners.map(j => j.net.mapLanes(1).length), [4, 4, 4, 4, 1]);
    // One finishes, and its links close 20 s on; the last one's offers that
    // went unanswered are made again as its download goes on (maps.js asks
    // for the lanes every 250 ms).
    joiners[0].net.mapBulk(1, false);
    const asking = world.every(() => joiners[4].net.mapLanes(1), 250);
    await world.run(50000);
    world.cancel(asking);
    assert.equal(joiners[0].net.mapLanes(1).length, 1);
    assert.equal(joiners[4].net.mapLanes(1).length, 4);
    assert.equal(host.net.bulkCount(), 12);
});

// ---- Map and mod uploads (maps.js paces them; these are the ways it asks
// about).

test('a map frame over the lobby\'s 64 KiB never goes to it, whichever way it was meant for', async () => {
    const world = makeWorld();
    const [host, join] = await room(world, [2]);
    echoMaps(host, join);
    const frame = n => {
        const b = new ArrayBuffer(n);
        new DataView(b).setUint32(4, 2, true);
        return b;
    };
    // A block's part cut for the map channel (64 KiB and its headers), and
    // the channel closes before it goes.
    const relayed = world.lobby.relayed;
    assert.equal(host.net.mapSend(2, frame(16 + 24 + 65536), 'direct'), 'direct');
    host.net.peers[2].mc.end();
    assert.equal(host.net.mapSend(2, frame(16 + 24 + 65536), 'direct'), null);
    assert.equal(host.net.mapSend(2, frame(16 + 24 + 65536), 'relay'), null);
    assert.equal(host.net.mapSend(2, frame(16 + 24 + 16384), 'direct'), 'relay');
    assert.equal(host.net.mapSend(2, frame(65536), 'relay'), 'relay');
    await world.run(100);
    assert.equal(world.lobby.tooBig, 0);
    assert.equal(world.lobby.relayed, relayed + 2);
    assert.equal(join.maps.length, 1);
});

test('in a match the host turns down new transfer links, and takes them before one', async () => {
    const world = makeWorld();
    const [host, a, b] = await room(world, [2, 3]);
    echoMaps(host, a, b);
    await world.run(2000);
    assert.ok(!host.net.mapInMatch(2), 'nobody heard from for 2 s');
    // Player 3 plays; player 2 is downloading.
    const playing = world.every(() => send(b, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    await world.run(200);
    assert.ok(host.net.mapInMatch(2) && !host.net.mapInMatch(3));
    a.net.mapBulk(1, true);
    await world.run(1000);
    assert.equal(host.net.bulkCount(), 0);
    assert.deepEqual(a.net.mapLanes(1), ['direct']);
    world.cancel(playing);
    await world.run(32000);
    a.net.mapLanes(1);
    await world.run(1000);
    assert.equal(host.net.bulkCount(), 3, 'taken once the match is quiet');
});

test('a player whose tab stalls still counts as playing while the host\'s game sends to them', async () => {
    const world = makeWorld();
    const [host, a, b] = await room(world, [2, 3]);
    // Player 3 plays and the host's game sends to them; player 2 downloads.
    let quiet = false;
    const hears = world.every(() => quiet || send(b, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    let sends = world.every(() => send(host, 3, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    await world.run(300);
    assert.ok(host.net.mapInMatch(2));
    // Their tab stalls for 12 s: still in a match all along.
    quiet = true;
    for (let i = 0; i < 24; i++) {
        await world.run(500);
        assert.ok(host.net.mapInMatch(2), 'not in a match ' + (i + 1) * 500 + ' ms into it');
    }
    quiet = false;
    await world.run(300);
    // The host's game drops them and sends them nothing: out of the match
    // 10 s on.
    world.cancel(sends);
    quiet = true;
    await world.run(9500);
    assert.ok(host.net.mapInMatch(2));
    await world.run(600);
    assert.ok(!host.net.mapInMatch(2));
    // Sent to but not heard from for a minute (10.1 s of it gone): not
    // playing.
    sends = world.every(() => send(host, 3, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    await world.run(49000);
    assert.ok(host.net.mapInMatch(2));
    await world.run(1000);
    assert.ok(!host.net.mapInMatch(2));
    // The host's game sending to the one downloading doesn't count for their
    // own download, though they played before; it does for another's.
    world.cancel(sends);
    world.cancel(hears);
    send(a, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4]));
    sends = world.every(() => send(host, 2, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    await world.run(10500);
    assert.ok(!host.net.mapInMatch(2));
    assert.ok(host.net.mapInMatch(3));
    world.cancel(sends);
});

test('links set up as players join don\'t count as a match: two joining at once both get transfer links', async () => {
    const world = makeWorld();
    const [host, a, b] = await room(world, [2, 3]);
    echoMaps(host, a, b);
    // Both just linked up (their link frames went through the lobby), and
    // neither plays yet.
    assert.ok(!host.net.mapInMatch(2) && !host.net.mapInMatch(3));
    a.net.mapBulk(1, true);
    b.net.mapBulk(1, true);
    await world.run(1000);
    assert.equal(host.net.bulkCount(2), 3);
    assert.equal(host.net.bulkCount(3), 3);
    assert.equal(a.net.mapLanes(1).length, 4);
    // A netstats.js frame isn't a game packet either.
    const ns = new Uint8Array(16);
    ns.set([0x4A, 0x4E, 0, 0], 0);
    send(b, 1, ns);
    await world.run(100);
    assert.ok(!host.net.mapInMatch(2));
    send(b, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4]));
    await world.run(100);
    assert.ok(host.net.mapInMatch(2), 'player 3 plays');
});

test('the lobby\'s answer to ping shows a queue building on the way to it', async () => {
    const world = makeWorld();
    const [host] = await room(world, [2]);
    const net = host.net;
    // The first pings went as the socket opened, with nothing ahead of them,
    // each as the last came back: four of them.
    assert.equal(net.lobbyPing.got, 4);
    assert.ok(net.lobbyPing.base < 50);
    assert.equal(net.mapCongested(true), false);
    // The answer takes long: a queue on the way.
    world.lobby.delay = 400;
    await world.run(300);
    net.mapCongested(true);
    await world.run(200);
    assert.equal(net.mapCongested(true), true, 'still waiting for it');
    await world.run(300);
    assert.ok(net.lobbyPing.rtt >= 400);
    assert.equal(net.mapCongested(true), true);
    // Back to quick: the ping already out still comes back late.
    world.lobby.delay = 20;
    await world.run(500);
    assert.equal(net.mapCongested(true), true);
    await world.run(100);
    assert.equal(net.mapCongested(true), false);
    // The answer goes nowhere near the engine.
    assert.ok(!net.queue.some(d => d === 'pong'));
});

test('the shortest round trip to the lobby is taken as a socket opens, before anything waits on it', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host] = await room(world, [2]);
    const net = host.net;
    // The lobby drops; the host comes back to it on a new socket.
    net.ws.drop();
    await world.run(3000);
    assert.equal(net.state, 1);
    assert.equal(net.lobbyPing.got, 4);
    const base = net.lobbyPing.base;
    assert.ok(base < 50, 'base ' + base);
    // Answers that come back behind a queue later don't lower the bar for one.
    world.lobby.delay = 2000;
    net.mapCongested(true);
    await world.run(2500);
    assert.equal(net.lobbyPing.base, base);
    assert.equal(net.mapCongested(true), true);
});

test('the shortest round trip to the lobby is the least of four, so one the page held up doesn\'t set it', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    // The first answer is late (the page was busy, a level loading), the
    // rest aren't.
    world.lobby.delay = 3000;
    const host = makeGame(world, { id: 1 });
    host.isHost = true;
    await world.run(5);
    world.lobby.delay = 20;
    await world.run(4000);
    const lp = host.net.lobbyPing;
    assert.equal(lp.got, 4);
    assert.ok(lp.base < 50, 'shortest ' + lp.base);
    // A host's game starts: four more, still the least.
    world.lobby.seat(host.net.ws, 1, 1);
    host.js.wsrelay_js_rtc_begin(1);
    await world.run(1000);
    assert.equal(lp.got, 8);
    assert.ok(lp.base < 50);
    assert.equal(host.net.mapCongested(true), false);
});

test('answers a slow page held up for its frames aren\'t a queue; one seconds long is, and 150 ms at 60 frames a second', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host] = await room(world, [2]);
    const net = host.net;
    const base = net.lobbyPing.base;
    assert.ok(base < 50);
    // Frames of 400 ms: every answer is read two frames on, about 800 ms
    // after its ping went, for a round trip of 40.
    const said = [];
    let stop = slowFrames(world, host, 400, () => said.push(net.mapCongested(true)));
    await world.run(15000);
    assert.ok(net.lobbyPing.rtt > 700, 'answers read ' + net.lobbyPing.rtt + ' ms after their ping');
    assert.ok(net.lobbyPing.got > 10);
    assert.deepEqual([...new Set(said)], [false], 'said ' + said.filter(c => c).length + ' times there was a queue');
    assert.equal(net.lobbyPing.base, base, 'the shortest stays');
    assert.ok(/at least/.test(net.mapWhy), net.mapWhy);
    // A queue of 1.5 s on the way: said, while the answer waits and once
    // it's in, though up to two frames of it may have been the page's.
    said.length = 0;
    world.lobby.delay = 1500;
    await world.run(8000);
    assert.ok(said.includes(true), 'never said');
    assert.ok(net.lobbyPing.low > 1500 - 2 * 401, 'at least ' + net.lobbyPing.low);
    assert.equal(net.mapCongested(true), true);
    assert.ok(/^lobby round trip \d+ ms, at least (\d+) of it on the way \(shortest \d+\)/.test(net.mapWhy) && +RegExp.$1 > 600, net.mapWhy);
    stop();
    world.lobby.delay = 20;
    await world.run(5000);
    // Frames of 33 ms: no queue, none said.
    said.length = 0;
    stop = slowFrames(world, host, 33, () => said.push(net.mapCongested(true)));
    await world.run(5000);
    assert.ok(net.lobbyPing.rtt > 60, 'read ' + net.lobbyPing.rtt + ' ms after');
    assert.ok(!said.includes(true), 'said a queue at 33 ms frames');
    stop();
    // 60 frames a second: a queue of 150 ms is said within half a second.
    said.length = 0;
    stop = slowFrames(world, host, 16, () => said.push(net.mapCongested(true)));
    await world.run(1000);
    assert.ok(!said.includes(true));
    said.length = 0;
    world.lobby.delay = 20 + 75;
    await world.run(500);
    assert.ok(said.includes(true), 'not said in 500 ms');
    stop();
});

test('a slow page\'s frames as the network code notes them: what a message read then waited for at most', () => {
    const world = makeWorld();
    const game = makeGame(world, { id: 1 });
    let posted = [];
    game.post = fn => posted.push(fn);
    const at = t => { while (world.now() < t) world.run(0); };
    // A frame from s to e: noted at its start, the page's own message taken
    // after it.
    const frame = (s, e) => {
        world.later(() => game.js.wsrelay_js_frame(), s - world.now());
        return world.run(s - world.now()).then(() => world.run(e - s)).then(() => {
            posted.splice(0).forEach(fn => fn());
        });
    };
    return (async () => {
        const t0 = world.now();
        await frame(t0, t0 + 400);
        await frame(t0 + 401, t0 + 801);
        const h = game.Module.jkHeld;
        assert.equal(h.from(t0 + 802), -Infinity, 'two frames tell nothing');
        await frame(t0 + 802, t0 + 1202);
        // Read after the third, before the page took its own message: came
        // no sooner than the first ended.
        assert.equal(h.from(t0 + 1202.5), t0 + 400);
        // In the fourth, as the map pump looks: the same for one not read.
        await frame(t0 + 1203, t0 + 1603);
        assert.equal(h.from(t0 + 1203), t0 + 801);
        // 16 ms frames: what's read after one came during it at the soonest,
        // but no more than 20 ms is taken off.
        let t = t0 + 1604;
        for (let i = 0; i < 4; i++, t += 17)
            await frame(t, t + 16);
        assert.equal(h.from(t - 0.5), t - 0.5);
        // A frame whose start was noted late in it takes 20 ms off at most
        // after the short one before.
        await frame(t + 30, t + 46);
        assert.equal(h.from(t + 47), t - 1 + 20);
        // No frame noted for over a second: nothing taken off.
        assert.equal(h.from(t + 46 + 1001), t + 46 + 1001);
    })();
});

test('a lobby that never answers ping (relay.py) says nothing about a queue, and is not pinged again', async () => {
    const world = makeWorld();
    world.lobby.pong = false;
    world.canLink = () => false;
    const [host] = await room(world, [2]);
    const pings = () => host.net.lobbyPing.sent.length;
    for (let i = 0; i < 20; i++) {
        assert.equal(host.net.mapCongested(true), null);
        await world.run(250);
    }
    assert.equal(pings(), 1);
    // Direct links alone have their own signs.
    assert.equal(host.net.mapCongested(false), null, 'no direct links either');
});

test('one player\'s backed-up link isn\'t a queue at the host; most of those playing showing one is', async () => {
    const world = makeWorld();
    const [host, ...joiners] = await room(world, [2, 3, 4, 5]);
    const net = host.net;
    // Players 3, 4 and 5 play; player 2 downloads.
    const playing = world.every(() => joiners.slice(1).forEach(j => send(j, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4]))), 50);
    await world.run(300);
    const sample = async () => {
        await world.run(250);
        return net.mapCongested(false);
    };
    assert.equal(await sample(), false);
    net.peers[3].dc.bufferedAmount = 10000;
    assert.equal(await sample(), false, 'one of three');
    net.peers[2].dc.bufferedAmount = 10000;
    assert.equal(await sample(), false, 'the one downloading isn\'t playing');
    net.peers[4].pos.bufferedAmount = 10000;
    assert.equal(await sample(), true, 'two of three');
    net.peers[4].pos.bufferedAmount = 0;
    assert.equal(await sample(), false);
    // Position updates dropped behind a backlog count for their player.
    net.peers[4].pos.bufferedAmount = 5000;
    send(host, 4, position(1), true);
    net.peers[4].pos.bufferedAmount = 0;
    assert.equal(await sample(), true);
    assert.equal(await sample(), false, 'counted once');
    world.cancel(playing);
});

test('a map channel or transfer link that doesn\'t empty isn\'t a queue at the host, and maps.js still sends no more to it', async () => {
    const world = makeWorld();
    const [host, a, b] = await room(world, [2, 3]);
    echoMaps(host, a, b);
    const net = host.net;
    a.net.mapBulk(1, true);
    await world.run(1000);
    assert.equal(net.bulkCount(2), 3);
    // Player 3 plays; player 2 downloads, and its tab is slow to take it.
    const playing = world.every(() => send(b, 1, new Uint8Array([5, 0, 0, 0, 1, 2, 3, 4])), 50);
    await world.run(300);
    const sample = async () => {
        await world.run(250);
        return net.mapCongested(false);
    };
    net.peers[2].mc.bufferedAmount = 1 << 20;
    for (const l of Object.values(net.bulk[2]))
        l.mc.bufferedAmount = 1 << 20;
    for (let i = 0; i < 4; i++)
        assert.equal(await sample(), false, 'nobody else waits behind it');
    assert.equal(net.mapBacklog(2, 'direct'), 1 << 20);
    assert.equal(net.mapBacklog(2, 'direct2'), 1 << 20);
    // Player 3's own link backed up still counts.
    net.peers[3].dc.bufferedAmount = 10000;
    assert.equal(await sample(), true);
    world.cancel(playing);
});

test('a player who left, or whose number someone new has, has nothing waiting for them; a link that closes, nothing for it', async () => {
    const world = makeWorld();
    world.canLink = () => false;
    const [host] = await room(world, [2]);
    const forgot = [];
    let pumps = 0;
    host.Module.jkMaps = { isFrame: () => false, onFrame() {}, forget: (...a) => forgot.push(a), pump: () => pumps++ };
    host.net.ws.deliver('peer-left 2');
    host.net.ws.deliver('peer-joined 4');
    await world.run(10);
    assert.deepEqual(forgot, [[2], [4]]);
    world.canLink = () => true;
    const join = makeGame(world, { id: 5 });
    await world.run(5);
    world.lobby.seat(join.net.ws, 1, 5);
    await world.run(50);
    join.js.wsrelay_js_rtc_begin(0);
    await world.run(1000);
    assert.ok(host.net.peers[5] && host.net.peers[5].open);
    forgot.length = 0;
    host.net.closePeer(5);
    assert.deepEqual(forgot, [[5, true]]);
    // The engine's frames and packets coming in send what may go.
    pumps = 0;
    host.js.wsrelay_js_map_pump();
    assert.equal(pumps, 1);
});

// ---- A watched room's feed.

// The engine copies a message sent to everyone (stdComm_WSRelay_FeedCopy):
// its bytes from cogMsgId on.
function feedCopy(game, body) {
    game.mem.set(body, 4096);
    game.js.wsrelay_js_feed_copy(4096, body.length);
}
// The packets in a chunk the feed got: its kind, and each packet's bytes.
function chunkOf(data) {
    const b = new Uint8Array(data), out = [];
    for (let at = 1; at < b.length;) {
        const len = b[at] | (b[at + 1] << 8);
        out.push([...b.subarray(at + 2, at + 2 + len)]);
        at += 2 + len;
    }
    return { kind: b[0], packets: out };
}
const TOKEN = 'ab'.repeat(16);

test('a game in a room asks a lobby that takes feeds for one, including with ?netold; other lobbies are never asked', async () => {
    let world = makeWorld();
    world.lobby.feed = true;
    let [host, joiner] = await room(world, [2]);
    assert.deepEqual(world.lobby.said.filter(l => l === 'feed').length, 2, 'the host and its joiner each ask once seated');
    world = makeWorld();
    [host, joiner] = await room(world, [2]);
    assert.deepEqual(world.lobby.said.filter(l => l === 'feed'), []);
    world = makeWorld();
    world.lobby.feed = true;
    [, joiner] = await room(world, [{ id: 2, old: true }], { hostOld: true });
    assert.deepEqual(world.lobby.said.filter(l => l === 'feed').length, 2, 'a ?netold player still feeds pages watching');
    joiner.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    feedCopy(joiner, [9, 8]);
    await world.run(300);
    assert.deepEqual(chunkOf(world.feeds.at(-1).sent[0]), { kind: 0, packets: [[9, 8]] });
});

test('with a feed, what the game sends everyone goes there in a chunk every 250 ms, and nothing without', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    feedCopy(host, [1, 2, 3]);       // no feed yet: dropped
    host.net.ws.deliver('feed 1 ' + TOKEN);
    assert.ok(host.net.ws.onmessage, 'the line is the JavaScript\'s, not the engine\'s');
    assert.ok(!host.net.queue.some(d => typeof d === 'string' && d.startsWith('feed')));
    await world.run(5);
    const feed = world.feeds.at(-1);
    assert.equal(feed.url.split('?')[0], 'ws://lobby/feed/1', 'beside the lobby');
    assert.equal(feed.url.split('?')[1], 'up=' + TOKEN);
    feedCopy(host, [4, 5]);
    feedCopy(host, [6]);
    await world.run(300);
    assert.equal(feed.sent.length, 1);
    assert.deepEqual(chunkOf(feed.sent[0]), { kind: 0, packets: [[4, 5], [6]] });
    await world.run(1000);
    assert.equal(feed.sent.length, 1, 'nothing to send: nothing sent');
    // A big burst goes in more than one chunk, none over 60,000 bytes.
    const big = new Uint8Array(20000).fill(7);
    for (let i = 0; i < 5; i++) feedCopy(host, big);
    await world.run(300);
    assert.equal(feed.sent.length, 4, 'two, two and one');
    assert.ok(feed.sent.every(c => c.byteLength <= 60001));
    assert.equal(feed.sent.slice(1).reduce((n, c) => n + chunkOf(c).packets.length, 0), 5);
    // The same line again changes nothing.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    assert.equal(world.feeds.length, 1);
});

test('feed off or the feed closing it stops the copies; a dropped feed is tried again', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    let feed = world.feeds.at(-1);
    host.net.ws.deliver('feed off');
    assert.equal(feed.closedWith, 1000);
    feedCopy(host, [1]);
    await world.run(300);
    assert.deepEqual(feed.sent, []);
    assert.equal(host.net.feed, null);
    assert.ok(host.net.log.some(l => /feed: stopped, the lobby stopped it/.test(l)));
    // Bad lines are ignored.
    host.net.ws.deliver('feed 1 nope');
    host.net.ws.deliver('feed x ' + TOKEN);
    assert.equal(host.net.feed, null);
    // A blip: tried again, with the same address; the feed's own close: not.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    feed = world.feeds.at(-1);
    feed.end(1006);
    await world.run(2500);
    const again = world.feeds.at(-1);
    assert.notEqual(again, feed);
    assert.equal(again.url, feed.url);
    again.end(4001);
    await world.run(10000);
    assert.equal(world.feeds.at(-1), again);
    assert.equal(host.net.feed, null);
    // A feed that stays out of reach: tried again after 1, 2, 4, 8, 8 and 8 s,
    // then no more.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const first = world.feeds.length;
    world.feedDown = true;
    const dropped = world.now();
    world.feeds.at(-1).end(1006);
    const made = [];
    for (let i = 0; i < 6; i++) {
        const n = world.feeds.length;
        while (world.feeds.length === n)
            await world.run(10);
        made.push(world.now());
    }
    // Each fails a millisecond after it's made, then waits.
    const waits = made.map((t, i) => Math.round((t - (i ? made[i - 1] : dropped)) / 100) / 10);
    assert.deepEqual(waits, [1, 2, 4, 8, 8, 8]);
    await world.run(30000);
    assert.equal(world.feeds.length, first + 6);
    assert.equal(host.net.feed, null);
    assert.ok(host.net.log.some(l => /feed: stopped, closed \(1006\)/.test(l)));
});

test('a game whose feed stopped asks the lobby for it again, 5 s on and twice as long each time; not after feed off or being replaced', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    const asks = () => world.lobby.said.filter(l => l === 'feed').length;
    await world.run(100);
    const seated = asks();
    assert.equal(seated, 2, 'the host and its joiner, once seated');
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    // The feed dropped this game (its token was gone a moment).
    world.feeds.at(-1).end(4001);
    await world.run(4900);
    assert.equal(asks(), seated, 'not yet');
    await world.run(200);
    assert.equal(asks(), seated + 1, 'asked again 5 s on');
    assert.ok(host.net.log.some(l => /feed: asking for it again in 5 s/.test(l)));
    // The lobby tells it its token: it sends again.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const back = world.feeds.at(-1);
    assert.equal(back.url.split('?')[1], 'up=' + TOKEN);
    feedCopy(host, [7]);
    await world.run(300);
    assert.deepEqual(chunkOf(back.sent.at(-1)).packets, [[7]]);
    // The feed ended itself soon after: 10 s this time.
    back.end(1000);
    await world.run(9900);
    assert.equal(asks(), seated + 1);
    await world.run(200);
    assert.equal(asks(), seated + 2, '10 s on');
    // Out of reach: after its 6 tries (about 31 s), 20 s.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    world.feedDown = true;
    world.feeds.at(-1).end(1006);
    await world.run(31000 + 19900);
    assert.equal(asks(), seated + 2);
    await world.run(1000);
    assert.equal(asks(), seated + 3, 'given up on, then 20 s');
    world.feedDown = false;
    // Up a minute or more, it starts over at 5 s.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(61000);
    world.feeds.at(-1).end(1000);
    await world.run(5100);
    assert.equal(asks(), seated + 4, 'up a minute: 5 s again');
    // Another socket of this game took its place: not asked.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    world.feeds.at(-1).end(4002);
    await world.run(70000);
    assert.equal(asks(), seated + 4, 'replaced');
    // The lobby said off after the feed closed it: not asked.
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    world.feeds.at(-1).end(1000);
    host.net.ws.deliver('feed off');
    await world.run(70000);
    assert.equal(asks(), seated + 4, 'feed off');

});

// Exercise each teardown with a fresh seat, both while uploading and while
// waiting for a retry. A token can already be in flight when the player leaves.
for (const operation of ['leave', 'join', 'end']) {
    test(operation + ' discards feed replies and retries from the previous room', async () => {
        for (const pending of [false, true]) {
            const world = makeWorld();
            world.lobby.feed = true;
            const [host] = await room(world, []);
            host.net.ws.deliver('feed 1 ' + TOKEN);
            await world.run(5);
            const feed = world.feeds.at(-1);
            if (pending) {
                feed.end(1000);
                assert.ok(host.net.feedAskTimer);
            }
            if (operation === 'leave') {
                host.mem.set(new TextEncoder().encode('leave\0'), 2048);
                host.js.wsrelay_js_send_text(2048);
            } else if (operation === 'join') {
                host.js.wsrelay_js_join(2, 0);
            } else {
                host.js.wsrelay_js_rtc_end();
            }
            if (!pending) assert.equal(feed.closedWith, 1000);
            assert.equal(host.net.feed, null);
            assert.equal(host.net.feedAskTimer, 0);
            assert.equal(host.net.feedAskMs, 0);
            const count = world.feeds.length;
            const asks = () => world.lobby.said.filter(line => line === 'feed').length;
            const before = asks();
            host.net.ws.deliver('feed 1 ' + TOKEN);
            await world.run(70000);
            assert.equal(world.feeds.length, count);
            assert.equal(asks(), before);
            host.net.ws.deliver('seat 2 1 ' + '0'.repeat(32));
            host.net.ws.deliver('feed 1 ' + TOKEN);
            assert.equal(host.net.feed, null);
            host.net.ws.deliver('feed 2 ' + TOKEN);
            await world.run(5);
            assert.equal(world.feeds.length, count + 1);
            assert.ok(world.feeds.at(-1).url.includes('/feed/2?'));
        }
    });
}

test('every minute the network log says how much the feed took', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const stop = world.every(() => feedCopy(host, new Uint8Array(68)), 20);   // 50 positions a second
    await world.run(60000);
    world.cancel(stop);
    const line = host.net.log.find(l => /feed: \d+ packets/.test(l));
    assert.ok(line, 'a line');
    const m = /feed: (\d+) packets in (\d+) chunks, ([\d.]+) KiB in (\d+) s/.exec(line);
    assert.ok(Number(m[1]) >= 2990 && Number(m[1]) <= 3000, m[1]);
    assert.ok(Number(m[2]) >= 239 && Number(m[2]) <= 240, m[2]);
});

// A keyframe, as stdComm_WSRelay_FeedFrame makes one: its start (the level),
// each message, its end.
function feedKey(game, packets, { episode = 'JK1MP.GOB', map = 'm2.jkl', t = 123456, mode = 4, sum = 0xdeadbeef, mots = 0 } = {}) {
    const enc = new TextEncoder();
    game.mem.set([...enc.encode(episode), 0], 1024);
    game.mem.set([...enc.encode(map), 0], 1536);
    game.js.wsrelay_js_feed_key_begin(1024, 1536, t, mode, sum | 0, mots);
    for (const body of packets) {
        game.mem.set(body, 8192);
        game.js.wsrelay_js_feed_key_packet(8192, body.length);
    }
    game.js.wsrelay_js_feed_key_end();
}
// A keyframe chunk's first packet: JKF1 and the level, as JSON.
function keyHead(packet) {
    const text = new TextDecoder().decode(new Uint8Array(packet));
    assert.equal(text.slice(0, 4), 'JKF1');
    return JSON.parse(text.slice(4));
}

test('the host makes a keyframe once its feed is open, at a new level, every minute and when the feed asks; a joiner never', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host, joiner] = await room(world, [2]);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(1), 0, 'no feed yet');
    host.net.ws.deliver('feed 1 ' + TOKEN);
    joiner.net.ws.deliver('feed 1 ' + 'cd'.repeat(16));
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 0, 'not before it\'s open');
    await world.run(5);
    assert.equal(joiner.js.wsrelay_js_feed_key_wanted(1), 0, 'a joiner never');
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1, 'once open');
    feedKey(host, [[1]]);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 0);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(1), 1, 'a new level: at once');
    feedKey(host, [[1]]);
    await world.run(30000);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 0);
    // The feed asks (a page is waiting): once, and not again within 5 s.
    const feed = world.feeds.find(f => f.url.endsWith(TOKEN));
    feed.onmessage({ data: 'key' });
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1, 'asked');
    feedKey(host, [[1]]);
    feed.onmessage({ data: 'key' });
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 0, 'asked again too soon');
    await world.run(60000);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1, 'a minute on');
    // While the feed is down, none; and one once it's back.
    feedKey(host, [[1]]);
    feed.end(1006);
    await world.run(300);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 0);
    await world.run(2500);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1, 'back: what was missed takes a keyframe');
});

test('a keyframe goes in order between the packets, as kind 1 then 2, at most 4 chunks a tick, with the level first', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const feed = world.feeds.at(-1);
    feedCopy(host, [9, 9]);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1);
    const big = new Uint8Array(25000).fill(3);
    feedKey(host, [[1, 2], big, big, big, big, big, big, [4]], { episode: 'JK1MP.GOB', map: 'm10.jkl', t: 98765, mots: 0 });
    feedCopy(host, [8]);
    await world.run(250);
    assert.equal(feed.sent.length, 4, 'four a tick');
    await world.run(500);
    const chunks = feed.sent.map(chunkOf);
    assert.deepEqual(chunks.map(c => c.kind), [0, 1, 2, 2, 0], 'packets before, the keyframe, packets after');
    assert.deepEqual(chunks[0].packets, [[9, 9]]);
    assert.deepEqual(chunks[4].packets, [[8]]);
    assert.ok(feed.sent.every(c => c.byteLength <= 60001));
    const key = chunks.slice(1, 4).flatMap(c => c.packets);
    assert.equal(key.length, 10, 'the level, the eight messages and its end');
    assert.deepEqual(keyHead(key[0]), { v: 1, game: 'jk1', episode: 'JK1MP.GOB', map: 'm10.jkl', t: 98765, mode: 4, sum: 0xdeadbeef, tail: '' });
    assert.deepEqual(key[1], [1, 2]);
    assert.deepEqual(key[8], [4]);
    assert.deepEqual(keyHead(key[9]), { v: 1, end: true });
    assert.ok(host.net.log.some(l => /feed: keyframe, 10 packets in 3 chunks, [\d.]+ KiB/.test(l)), host.net.log.join('\n'));
    // MotS says so.
    await world.run(60000);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1);
    feedKey(host, [[1]], { mots: 1 });
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).game, 'mots');
    // The minute's line counts keyframes.
    assert.ok(host.net.log.some(l => /feed: \d+ packets in \d+ chunks, .* KiB\/s\), \d+ keyframes?/.test(l)), host.net.log.join('\n'));
});

test('a keyframe over 4 MiB is not sent, and says so', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const feed = world.feeds.at(-1);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1);
    const big = new Uint8Array(50000).fill(5);
    feedKey(host, Array.from({ length: 90 }, () => big));
    await world.run(10000);
    assert.equal(feed.sent.length, 0);
    assert.ok(host.net.log.some(l => /feed: keyframe not sent, over 4 MiB/.test(l)));
});


// ---- Watching a match in the game: the engine plays a room's feed.

// A record as the feed hands pages them (src/feed.js): u32 length, u32 ms,
// u8 kind, u8 seat, then each packet as u16 length and its bytes.
function feedRecord(ms, kind, seat, packets) {
    const parts = packets.map(p => p instanceof Uint8Array ? p : new Uint8Array(p));
    const size = 10 + parts.reduce((n, p) => n + 2 + p.length, 0);
    const rec = new Uint8Array(size), dv = new DataView(rec.buffer);
    dv.setUint32(0, size - 4, true);
    dv.setUint32(4, ms, true);
    rec[8] = kind;
    rec[9] = seat;
    let at = 10;
    for (const p of parts) {
        rec[at] = p.length & 255;
        rec[at + 1] = p.length >> 8;
        rec.set(p, at + 2);
        at += 2 + p.length;
    }
    return rec;
}
// Records in one message, as the feed sends a batch.
function feedBatch(...recs) {
    const out = new Uint8Array(recs.reduce((n, r) => n + r.length, 0));
    let at = 0;
    for (const r of recs) {
        out.set(r, at);
        at += r.length;
    }
    return out.buffer;
}
// A keyframe's JKF1 packets.
const jkf1 = obj => new TextEncoder().encode('JKF1' + JSON.stringify(obj));
const keyLevel = (episode = 'JK1MP', map = 'm2.jkl', more = {}) => jkf1({ v: 1, game: 'jk1', episode, map, t: 5, mode: 4, sum: 7, tail: '', ...more });
const keyEnd = () => jkf1({ v: 1, end: true });
// A game message with this DSS id, numbered n.
function dss(id, n) {
    const b = new Uint8Array(8), dv = new DataView(b.buffer);
    dv.setUint16(0, id, true);
    dv.setUint32(4, n, true);
    return b;
}
const nOf = bytes => new DataView(bytes.buffer, bytes.byteOffset).getUint32(4, true);

// A page's engine set to watch room 1 (wsrelay_js_view_open), and its feed.
async function viewer(world, room = 1) {
    const game = makeGame(world, { id: 9 });
    await world.run(5);
    const before = (world.feeds || []).length;
    assert.equal(game.js.wsrelay_js_view_open(room), 1);
    await world.run(5);
    return { game, feed: world.feeds[before] };
}
// What the engine asks: the level (wsrelay_js_view_level).
function viewLevel(game) {
    const r = game.js.wsrelay_js_view_level(200, 32, 300, 32, 400);
    const str = p => new TextDecoder().decode(game.mem.slice(p, game.mem.indexOf(0, p)));
    const info = new Int32Array(game.mem.buffer, 400, 2);
    return r > 0 ? { r, episode: str(200), map: str(300), mode: info[0], mots: info[1] } : { r };
}
// The engine synchronizing in a level (wsrelay_js_view_sync).
function viewSync(game, episode = 'JK1MP', map = 'm2.jkl') {
    const enc = new TextEncoder();
    game.mem.set([...enc.encode(episode), 0], 600);
    game.mem.set([...enc.encode(map), 0], 700);
    game.js.wsrelay_js_view_sync(600, 700);
}
// The packets due now (wsrelay_js_view_recv), until none: [seat, n] each,
// 'welcome' or 'ended'.
function viewRecv(game) {
    const out = [];
    for (;;) {
        const len = game.js.wsrelay_js_view_recv(4096, 2048, 100);
        if (len === 0) return out;
        if (len === -1) { out.push('welcome'); continue; }
        if (len === -2) { out.push('ended'); return out; }
        out.push([new Int32Array(game.mem.buffer, 100, 1)[0], nOf(game.mem.slice(4096, 4096 + len))]);
    }
}

test('the game in a viewing page\'s box (Module.jkWatchBox) opens the feed with ?box=1, so the feed leaves it out of the count', async () => {
    const world = makeWorld();
    const game = makeGame(world, { id: 9 });
    await world.run(5);
    game.Module.jkWatchBox = true;
    const before = (world.feeds || []).length;
    assert.equal(game.js.wsrelay_js_view_open(7), 1);
    await world.run(5);
    const feed = world.feeds[before];
    assert.equal(feed.url, 'ws://lobby/feed/7?box=1');
    assert.equal(game.Module.jkView.url, 'ws://lobby/feed/7', 'the mod\'s parts still come from beside it');
});

test('a viewer opens the room\'s feed beside the lobby, and has a level once a keyframe comes, from its JKF1 packet', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world, 7);
    assert.equal(feed.url, 'ws://lobby/feed/7', 'as a page watches it, without a token');
    assert.equal(viewLevel(game).r, 0, 'nothing yet');
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    feed.deliver('feed 30');
    feed.deliver('feed waiting');
    assert.equal(game.Module.jkView.delay, 30);
    assert.ok(said.some(t => /^Waiting for the first picture: watching runs 30 seconds behind the players/.test(t)), said.join('\n'));
    // Packets before any keyframe are no use.
    feed.deliver(feedBatch(feedRecord(100, 0, 1, [dss(1, 1)])));
    assert.equal(viewLevel(game).r, 0);
    feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JK1CTF', 'm5.jkl', { mode: 0x24 }), dss(11, 2), keyEnd()])));
    assert.deepEqual(viewLevel(game), { r: 1, episode: 'JK1CTF', map: 'm5.jkl', mode: 0x24, mots: 0 });
    // A newer one takes its place.
    feed.deliver(feedBatch(feedRecord(60200, 1, 1, [keyLevel('JK1MP', 'm2.jkl', { game: 'mots' }), keyEnd()])));
    assert.deepEqual(viewLevel(game), { r: 1, episode: 'JK1MP', map: 'm2.jkl', mode: 4, mots: 1 });
});

test('a viewer told when its first picture comes (feed first <ms>) counts it down each second, then lets it go once the keyframe is here', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world, 7);
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    {
        feed.deliver('feed 30');
        feed.deliver('feed waiting');
        feed.deliver('feed first 12400');
        assert.equal(said.at(-1), 'First picture in 13 s: watching runs 30 seconds behind the players.');
        await world.run(1000);
        assert.equal(said.at(-1), 'First picture in 12 s: watching runs 30 seconds behind the players.');
        await world.run(12000);
        assert.equal(said.at(-1), 'First picture any moment now.');
        await world.run(2000);
        assert.equal(said.at(-1), 'First picture any moment now.', 'said again, so the page keeps it up');
        assert.equal(game.log.filter(l => /^OpenJKDF2: watching room 7: First picture/.test(l)).length, 2,
                     'in the log: the first and any moment now, once each');
        feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JK1CTF', 'm5.jkl', { mode: 0x24 }), dss(11, 2), keyEnd()])));
        assert.equal(viewLevel(game).r, 1);
        assert.equal(said.at(-1), '', 'the count goes once the keyframe is here');
        const n = said.length;
        await world.run(3000);
        assert.equal(said.length, n, 'and nothing more is said');
        // A late or odd one: not counted.
        feed.deliver('feed first 5000');
        feed.deliver('feed first soon');
        await world.run(2000);
        assert.equal(said.length, n, 'not once the level is here');
    }
    // Ended while counting: the count stops and the end's words stay.
    const w2 = makeWorld();
    const v2 = await viewer(w2, 8);
    const said2 = [];
    v2.game.Module.jkViewNotice = t => said2.push(t);
    v2.feed.deliver('feed 30');
    v2.feed.deliver('feed first 20000');
    await w2.run(1000);
    v2.feed.deliver('feed ended watching off');
    await w2.run(3000);
    assert.equal(said2.at(-1), 'The host turned watching off.');
});

test('a viewer told its host takes no files or messages (an Imperial server\'s feed) stops asking, and says so for a message', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world, 7);
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    assert.equal(game.Module.jkView.noFiles, undefined);
    feed.deliver('feed no-files');
    assert.equal(game.Module.jkView.noFiles, true, 'feed.refused() says so to mods.js and maps.js');
    assert.equal(said.length, 0);
    feed.deliver('feed no-say');
    assert.ok(said.some(t => /doesn't pass spectators' messages to its players yet/.test(t)), said.join('\n'));
    assert.equal(feed.readyState, 1, 'still watching');
    assert.equal(game.Module.jkView.ended, '');
});

test('a viewer can\'t watch a match with another mod than the one it runs, and says why', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JK1MP', 'm2.jkl', { tail: 'abc' }), keyEnd()])));
    assert.equal(viewLevel(game).r, -1);
    assert.ok(said.some(t => /played with a mod/.test(t)), said.join('\n'));
    assert.equal(feed.readyState, 3, 'and closes the feed');
    // The same mod: fine.
    const w2 = makeWorld();
    const v2 = await viewer(w2);
    v2.game.Module.jkMods = { tail: () => 'abc' };
    v2.feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JK1MP', 'm2.jkl', { tail: 'abc' }), keyEnd()])));
    assert.equal(viewLevel(v2.game).r, 1);
});

test('a viewer whose mod or Remastered pack isn\'t the match\'s goes to get it (2), as mods.js reads the tails', async () => {
    // mods.js's parseTail, for these made-up tails. M2 is M's mod under
    // another folder name.
    const TAILS = { P1: { fp: null, name: null, pack: 'aa' }, P2: { fp: null, name: null, pack: 'bb' },
                    M: { fp: 'ff', name: 'M', pack: null }, M2: { fp: 'ff', name: 'Other', pack: null }, X: { bad: true } };
    async function watch(hostTail, ownTail, mods = {}) {
        const world = makeWorld();
        const { game, feed } = await viewer(world);
        game.Module.jkMods = { tail: () => ownTail, lib: { parseTail: t => TAILS[t] || null }, viewFetch: () => {}, ...mods };
        const said = [];
        game.Module.jkViewNotice = t => said.push(t);
        feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JKMP', 'mdm02.jkl', { game: 'mots', tail: hostTail }), keyEnd()])));
        return { r: viewLevel(game).r, said: said.join('\n'), game, feed };
    }
    for (const [host, own] of [['P1', ''], ['P1', 'P2'], ['', 'P1'], ['M', 'P1'], ['', 'M'], ['M', '']]) {
        const v = await watch(host, own);
        assert.equal(v.r, 2, host + ' watched from ' + own);
        assert.equal(v.said, '');
        assert.equal(v.feed.readyState, 1, 'the feed stays open');
    }
    let v = await watch('X', '');
    assert.equal(v.r, -1);
    assert.match(v.said, /can't read/);
    // Without mods.js's viewFetch (an older page), it says it can't.
    v = await watch('M', '', { viewFetch: undefined });
    assert.equal(v.r, -1);
    assert.match(v.said, /played with a mod, and this game can't get onto it/);
    // Restarted for this match's mod already, and still not on it: once only.
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    game.Module.jkMods = { tail: () => '', lib: { parseTail: t => TAILS[t] || null }, viewFetch: () => {} };
    game.Module.jkWatchModFor = 'M';
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JKMP', 'mdm02.jkl', { game: 'mots', tail: 'M' }), keyEnd()])));
    assert.equal(viewLevel(game).r, -1);
    assert.match(said.join('\n'), /couldn't start with the mod this match is played with/);
    // The same pack, or the same mod in a folder of another name: it watches,
    // and forgets the restart.
    v = await watch('P1', 'P1');
    assert.equal(v.r, 1);
    v = await watch('M', 'M2', {});
    assert.equal(v.r, 1);
    v.game.Module.jkWatchModFor = 'M';
    assert.equal(viewLevel(v.game).r, 1);
    assert.equal('jkWatchModFor' in v.game.Module, false);
});

test('a viewer gets the match\'s mod with mods.js, says how far along it is, and restarts to watch the same room', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world, 12);
    const said = [], asked = [];
    let left = 0, error = '';
    game.Module.jkViewNotice = t => said.push(t);
    game.Module.jkViewLeft = () => { left++; return true; };
    game.Module.jkMods = {
        tail: () => '', lib: { parseTail: t => (t ? { fp: 'ff', name: 'Saber Pack', pack: null } : null) },
        viewFetch: (tail, lib, onProgress, src) => {
            asked.push([tail, lib, src]);
            onProgress(1, 4, 'library'); onProgress(2, 4, 'library'); onProgress(3, 4, 'library'); onProgress(4, 4, 'library');
        },
        viewError: () => error
    };
    feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('JK1MP', 'm2.jkl', { tail: 'T', lib: '634' }), keyEnd()])));
    assert.equal(viewLevel(game).r, 2);
    game.js.wsrelay_js_view_fetch_mod();
    assert.deepEqual(asked.map(a => a.slice(0, 2)), [['T', '634']], "the host's tail and the Mod Library's id from the keyframe");
    assert.deepEqual(said.filter(t => /Mod Library/.test(t)), ["Getting this match's mod from the Mod Library: 25 percent",
                                                                "Getting this match's mod from the Mod Library: 100 percent"],
                     'at most once a second, and when it is all in');
    // The feed, for the host's game: its https address, and asking it on
    // the feed's socket.
    const src = asked[0][2];
    assert.equal(src.url, feed.url.replace(/^ws/, 'http'));
    assert.match(src.url, /^https?:[/][/][^/]+[/]feed[/]12$/);
    const before = feed.sent.length;
    src.ask('ab'.repeat(32));
    assert.deepEqual(feed.sent.slice(before), ['mod ' + 'ab'.repeat(32)]);
    said.length = 0;
    game.Module.jkMods.viewFetch = (tail, lib, onProgress) => {
        onProgress(0, 0, 'host'); onProgress(0, 0, 'host'); onProgress(5, 10, 'host');
    };
    game.js.wsrelay_js_view_fetch_mod();
    assert.deepEqual(said, ["Asking the host's game for this match's mod."], 'from the host, the same at most once a second');
    await world.run(1100);
    game.js.wsrelay_js_view_fetch_mod();
    assert.deepEqual(said.slice(1), ["Asking the host's game for this match's mod."]);
    game.js.wsrelay_js_view_mod_error(1000, 100);
    assert.equal(game.mem[1000], 0, 'nothing to say yet');
    error = "The Mod Library's copy isn't it.";
    game.js.wsrelay_js_view_mod_error(1000, 100);
    assert.equal(new TextDecoder().decode(game.mem.slice(1000, game.mem.indexOf(0, 1000))), error);
    // Restarting: the page isn't asked to take the player back, the feed
    // closes, and the same room is watched again after the restart.
    game.js.wsrelay_js_view_restart(12);
    assert.equal(left, 0);
    assert.equal(game.Module.jkWatchRoom, 12);
    assert.equal(game.Module.jkWatchModFor, 'T');
    assert.equal(game.Module.jkView, null);
    assert.equal(feed.readyState, 3);
    // No keyframe, or no mods.js: nothing is asked.
    const w2 = makeWorld();
    const v2 = await viewer(w2);
    v2.game.Module.jkMods = { viewFetch: () => assert.fail('asked') };
    v2.game.js.wsrelay_js_view_fetch_mod();
    v2.game.Module.jkMods = undefined;
    v2.game.js.wsrelay_js_view_mod_error(1000, 100);
    assert.equal(v2.game.mem[1000], 0);
});

test('a game watching asks for the host\'s mod: the host\'s game has mods.js put it on the feed, at its https address', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host, other] = await room(world, [2, 3]);
    const ups = [];
    for (const g of [host, other])
        g.Module.jkMods = { tail: () => '', feedUp: (url, fp, alive) => { ups.push([g === host, url, fp, alive]); return true; } };
    host.net.ws.deliver('feed 1 ' + TOKEN);
    other.net.ws.deliver('feed 1 ' + 'cd'.repeat(16));
    await world.run(5);
    const [hf, of] = world.feeds.slice(-2);
    const fp = 'cd'.repeat(32);
    hf.deliver('mod ' + fp);
    of.deliver('mod ' + fp);
    hf.deliver('mod nope');
    hf.deliver('key');
    assert.equal(ups.length, 1, "only the host's game, only for a fingerprint");
    assert.equal(ups[0][0], true);
    assert.equal(ups[0][1], hf.url.replace(/^ws/, 'http'));
    assert.match(ups[0][1], /^https?:[/][/][^/]+[/]feed[/]1[?]up=[0-9a-f]{32}$/);
    assert.equal(ups[0][2], fp);
    assert.equal(ups[0][3](), true, 'while that is its feed');
    host.net.ws.deliver('feed off');
    assert.equal(ups[0][3](), false);
});

test('a spectator\'s message: the game watching sends it on its feed socket, the host\'s game takes what the feed made of it', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host, other] = await room(world, [2, 3]);
    host.net.ws.deliver('feed 1 ' + TOKEN);
    other.net.ws.deliver('feed 1 ' + 'cd'.repeat(16));
    await world.run(5);
    const [hf, of] = world.feeds.slice(-2);
    const take = g => {
        const lines = [];
        while (g.js.wsrelay_js_feed_take_say(1000, 128))
            lines.push(new TextDecoder().decode(g.mem.slice(1000, g.mem.indexOf(0, 1000))));
        return lines;
    };
    hf.deliver('say Rogue (watching): hello there');
    of.deliver('say Rogue (watching): not the host');
    hf.deliver('say ');
    hf.deliver('say bad\u00e9line');
    assert.deepEqual(take(host), ['Rogue (watching): hello there'], "the host's game, a line the chat can show");
    assert.deepEqual(take(other), []);
    for (let i = 0; i < 12; i++)
        hf.deliver('say n' + i);
    assert.equal(take(host).length, 8, 'at most 8 waiting');
    host.net.ws.deliver('feed off');
    assert.deepEqual(take(host), []);

    // The game watching: its name (as the engine has it, UTF-16) and the text.
    const v = await viewer(makeWorld());
    const name = 'Kyle  Katarn\u00e9 of the New Republic';
    new Uint16Array(v.game.mem.buffer, 2000, 64).set([...name].map(c => c.charCodeAt(0)).concat(0));
    v.game.mem.set([...new TextEncoder().encode('gg wp'), 0], 3000);
    const before = v.feed.sent.length;
    assert.equal(v.game.js.wsrelay_js_view_say(2000, 3000), 1);
    assert.deepEqual(v.feed.sent.slice(before), ['say Kyle Katarn? of\tgg wp']);
    new Uint16Array(v.game.mem.buffer, 2000, 4).set([32, 0]);
    assert.equal(v.game.js.wsrelay_js_view_say(2000, 3000), 1);
    assert.equal(v.feed.sent.at(-1), 'say Someone\tgg wp', 'no name');
    v.game.Module.jkView.end('over', '');
    assert.equal(v.game.js.wsrelay_js_view_say(2000, 3000), 0, 'once the feed is closed');
});

test('who watches: a viewer tells its feed its name, and its scoreboard and a player\'s show who watches', async () => {
    // What wsrelay_js_watchers wrote for the scoreboard: its entries, and how many watch.
    const watchers = (g, viewer) => {
        const n = g.js.wsrelay_js_watchers(viewer ? 1 : 0, 5000, 200);
        const u = new Uint16Array(g.mem.buffer, 5000, 200), end = u.indexOf(0);
        const text = String.fromCharCode(...u.slice(0, end));
        return [n, text ? text.split('\t') : []];
    };
    const v = await viewer(makeWorld());
    assert.deepEqual(v.feed.sent.filter(x => typeof x === 'string' && x.startsWith('name')), ['name '], 'no name yet: none');
    const said = [];
    v.game.Module.jkWatchersChanged = (n, names) => said.push([n, names]);
    // Its player's name, once the engine has it (wsrelay_js_view_profile_name), then one typed.
    new Uint16Array(v.game.mem.buffer, 2000, 8).set([...'Rogue'].map(c => c.charCodeAt(0)).concat(0));
    v.game.js.wsrelay_js_view_profile_name(2000);
    assert.equal(v.feed.sent.at(-1), 'name Rogue');
    v.game.js.wsrelay_js_view_profile_name(2000);
    assert.equal(v.feed.sent.filter(x => x === 'name Rogue').length, 1, 'once');
    v.game.Module.jkWatchName = '  Kyleé  K ';
    v.game.Module.jkView.sendName();
    assert.equal(v.feed.sent.at(-1), 'name Kyle K');
    // The feed says who watches: the page hears it, the scoreboard has it, its own first as "You".
    v.feed.deliver('feed watching 4 Jan\tKyle K\tMara');
    assert.deepEqual(said.at(-1), [4, ['Jan', 'Kyle K', 'Mara']]);
    assert.deepEqual(watchers(v.game, true), [4, ['You', 'Jan', 'Mara', 'and 1 more']]);
    v.feed.deliver('feed watching 2 Jan');
    assert.deepEqual(watchers(v.game, true), [2, ['You', 'Jan']], 'it has no name there yet: one of those without');
    v.feed.deliver('feed watching 12 ' + Array.from({ length: 12 }, (_, i) => 'P' + i).join('\t'));
    assert.deepEqual(watchers(v.game, true), [12, ['P0', 'P1', 'P2', 'P3', 'P4', 'P5', 'P6', 'and 5 more']], 'at most 8');
    v.feed.deliver('feed watching 0');
    assert.deepEqual(watchers(v.game, true), [0, []]);
    v.feed.deliver('feed watching nope');
    assert.deepEqual(said.at(-1), [0, []], 'not a count: nothing');
    v.feed.deliver('feed watching 1 Kyle K');
    v.game.Module.jkView.close();
    assert.deepEqual(said.at(-1), [0, []], 'gone once it stops watching');

    // A player's game: the lobby's line, never the engine's to read; gone when it leaves.
    const world = makeWorld();
    const [host] = await room(world, [2]);
    host.net.ws.deliver('watching 3 Kyle K\tRogue');
    assert.deepEqual(host.net.watching, { n: 3, names: ['Kyle K', 'Rogue'] });
    assert.deepEqual(watchers(host, false), [3, ['Kyle K', 'Rogue', 'and 1 more']]);
    assert.deepEqual(watchers(host, true), [0, []], 'not watching itself');
    host.net.ws.deliver('watching 0');
    assert.deepEqual(watchers(host, false), [0, []]);
    host.net.ws.deliver('watching 2 Rogue');
    host.mem.set([...new TextEncoder().encode('leave'), 0], 3000);
    host.js.wsrelay_js_send_text(3000);
    assert.equal(host.net.watching, null);
});

test('the host\'s keyframe names the Mod Library\'s id for its mod, when it has one', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    let id = '634';
    host.Module.jkMods = { tail: () => 'm-1234', libId: () => id };
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const feed = world.feeds.at(-1);
    feedKey(host, [[1]]);
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).lib, '634');
    id = '';
    feedKey(host, [[1]]);
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).lib, undefined, 'none for a mod the library didn\'t save');
});

test('synchronizing, a viewer gets the keyframe and all after it at once, then the welcome, then the rest at its pace', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver('feed 30');
    feed.deliver(feedBatch(
        feedRecord(1000, 0, 2, [dss(1, 99)]),                                  // before the keyframe: left out
        feedRecord(1000, 1, 1, [keyLevel(), dss(12, 1), dss(11, 2)]),
        feedRecord(1100, 0, 2, [dss(1, 3)]),                                   // a player, between the keyframe's chunks
        feedRecord(1100, 2, 1, [dss(11, 4), keyEnd()]),
        feedRecord(1250, 0, 1, [dss(1, 5), dss(10, 6)]),
        feedRecord(1250, 0, 2, [dss(1, 7)])));
    assert.equal(viewLevel(game).r, 1);
    assert.deepEqual(viewRecv(game), [], 'nothing before the engine is in the level');
    // More while the level loads.
    await world.run(250);
    feed.deliver(feedBatch(feedRecord(1500, 0, 2, [dss(1, 8)])));
    viewSync(game, 'jk1mp.gob', 'M2.JKL');
    assert.deepEqual(viewRecv(game), [[1, 1], [1, 2], [2, 3], [1, 4], [1, 5], [1, 6], [2, 7], [2, 8], 'welcome'],
                     'in order, the seat each came from, the keyframe\'s JKF1 packets left out');
    // Then each record plays 500 ms after the newest when it caught up, its
    // packets spread over the 250 ms before.
    feed.deliver(feedBatch(feedRecord(1750, 0, 1, [dss(1, 10), dss(1, 11)]), feedRecord(1750, 2, 1, [dss(11, 12)])));
    assert.deepEqual(viewRecv(game), []);
    await world.run(624);
    assert.deepEqual(viewRecv(game), []);
    await world.run(1);
    assert.deepEqual(viewRecv(game), [[1, 10]], '1750 - 1500 + 500 - 250 + 125');
    await world.run(124);
    assert.deepEqual(viewRecv(game), []);
    await world.run(1);
    assert.deepEqual(viewRecv(game), [[1, 11]], 'a keyframe in the level is for starting, and skipped');
});

// A record of kind 3, as an Imperial relay's dedicated server's feed has
// them (imperial-feed.js in jkdf2mp-bb-server): each packet with who sent
// it, a u32 player id, before its length.
function feedWideRecord(ms, seat, sent) {
    const size = 10 + sent.reduce((n, [, p]) => n + 6 + p.length, 0);
    const rec = new Uint8Array(size), dv = new DataView(rec.buffer);
    dv.setUint32(0, size - 4, true);
    dv.setUint32(4, ms, true);
    rec[8] = 3;
    rec[9] = seat;
    let at = 10;
    for (const [who, p] of sent) {
        dv.setUint32(at, who, true);
        dv.setUint16(at + 4, p.length, true);
        rec.set(p, at + 6);
        at += 6 + p.length;
    }
    return rec;
}

test('an Imperial relay server\'s feed: its players\' packets as from who sent each (kind 3), its own as from the host id its keyframe names', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver('feed 30');
    const HOST = 0x10002, P1 = 0x10005, P2 = 0x80000001;
    feed.deliver(feedBatch(
        feedWideRecord(900, 1, [[P1, dss(1, 99)]]),                                   // before the keyframe: left out
        feedRecord(1000, 1, 1, [keyLevel('JK1CTF', 'c3.jkl', { host: HOST }), dss(12, 1)]),
        feedRecord(1000, 2, 1, [dss(11, 2), keyEnd()]),
        feedWideRecord(1250, 1, [[P1, dss(1, 3)], [P2, dss(1, 4)], [HOST, dss(10, 5)]]),
        feedRecord(1250, 0, 1, [dss(10, 6)])));                                         // its own, without ids
    assert.equal(viewLevel(game).r, 1);
    viewSync(game, 'JK1CTF', 'c3.jkl');
    assert.deepEqual(viewRecv(game), [[HOST, 1], [HOST, 2], [P1, 3], [P2 | 0, 4], [HOST, 5], [HOST, 6], 'welcome'],
                     'the keyframe and its own packets from the host id, the rest from who sent each, in order');
    // Then live, in order, at its pace.
    feed.deliver(feedBatch(feedWideRecord(1500, 1, [[P2, dss(1, 7)], [P1, dss(1, 8)]])));
    const played = [];
    for (let t = 0; t <= 1000; t += 25) {
        played.push(...viewRecv(game));
        await world.run(25);
    }
    assert.deepEqual(played, [[P2 | 0, 7], [P1, 8]]);
    // A cut-short packet ends the record there.
    const bad = feedWideRecord(1750, 1, [[P1, dss(1, 9)], [P2, dss(1, 10)]]);
    feed.deliver(feedBatch(bad.slice(0, bad.length - 3)));
});

test('a lobby room\'s feed (no host id in its keyframe) plays seat 1 as player 1', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), dss(12, 1), keyEnd()]), feedRecord(1100, 0, 1, [dss(1, 2)])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), [[1, 1], [1, 2], 'welcome']);
    assert.equal(game.Module.jkView.hostId, undefined);
});

test('with two players, a viewer plays their records side by side, each player\'s own in order, not one after the other', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // Due 500 ms after the newest when it caught up: 1250 at +750, its four
    // packets over the 250 ms before (+562.5 to +750); the other player's
    // 1350 at +850 (+662.5 to +850), and their 1400 (+775, +900) after it.
    feed.deliver(feedBatch(feedRecord(1250, 0, 1, [dss(1, 1), dss(1, 2), dss(1, 3), dss(1, 4)]),
                           feedRecord(1350, 0, 2, [dss(1, 11), dss(1, 12), dss(1, 13), dss(1, 14)]),
                           feedRecord(1400, 0, 2, [dss(1, 15), dss(1, 16)])));
    const played = [];
    for (let t = 0; t <= 1000; t += 25) {
        for (const p of viewRecv(game)) played.push([t, p[0], p[1]]);
        await world.run(25);
    }
    assert.deepEqual(played, [[575, 1, 1], [625, 1, 2], [675, 2, 11], [700, 1, 3], [725, 2, 12], [750, 1, 4],
                              [800, 2, 13], [850, 2, 14], [850, 2, 15], [900, 2, 16]]);
});

// A player's own position update as its game copies it to the feed
// (stdComm_WSRelay_FeedCopy): DSS_THINGPOS without a resend id, standing on
// something (52 bytes) or not (64), then its time t (ms on its game's
// motion clock), its jumps and the mark (STDCOMM_WSRELAY_FEED_TIMED). n in
// the guid's place, for nOf.
function timedPos(n, t, free = false, mark = 0x4654) {
    const b = new Uint8Array(4 + (free ? 64 : 52) + 8), dv = new DataView(b.buffer);
    dv.setUint16(0, 1, true);
    dv.setUint32(4, n, true);
    dv.setUint32(b.length - 8, t >>> 0, true);
    dv.setUint16(b.length - 2, mark, true);
    return b;
}

test('a player\'s records with timed position updates play each packet when their game sent it, not spread by count', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // Their game sent updates at 5000, 5020 and 5240 of its clock, a sound
    // right after the second, and the record reached the feed at 1250: 1250
    // plays at +750 (500 ms after the newest when it caught up), so 5240 is
    // due at +750, 5000 at +510, 5020 and the sound at +530. Spread by count
    // over the 250 ms before, they'd come at +562.5, +625, +687.5 and +750.
    feed.deliver(feedBatch(feedRecord(1250, 0, 1, [timedPos(1, 5000), timedPos(2, 5020), dss(10, 3), timedPos(4, 5240)])));
    const played = [];
    for (let t = 0; t <= 1000; t += 10) {
        for (const p of viewRecv(game)) played.push([t, p[1]]);
        await world.run(10);
    }
    assert.deepEqual(played, [[510, 1], [530, 2], [530, 3], [750, 4]]);
});

test('a player\'s record that reached the feed late still plays when they sent it, with no stop before it', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // A record every 250 ms of their clock, one update each 50 ms; the third
    // got to the feed 200 ms late. Played by the feed's times it would stop
    // for 200 ms, then come in a rush.
    const recs = [];
    for (let k = 0; k < 6; k++) {
        const ups = [];
        for (let j = 0; j < 5; j++) ups.push(timedPos(k * 5 + j + 1, 10000 + k * 250 + j * 50 + 50));
        recs.push(feedRecord(1250 + k * 250 + (k === 2 ? 200 : 0), 0, 1, ups));
    }
    feed.deliver(feedBatch(...recs));
    const at = [];
    for (let t = 0; t <= 3000; t += 5) {
        for (const p of viewRecv(game)) at.push([t, p[1]]);
        await world.run(5);
    }
    assert.deepEqual(at.map(p => p[1]), Array.from({ length: 30 }, (_, i) => i + 1), 'all, in order');
    const gaps = at.slice(1).map((p, i) => p[0] - at[i][0]);
    assert.ok(gaps.every(g => g === 50), 'every 50 ms, as sent: ' + gaps.join(' '));
});

test('a position update without the mark (another thing\'s, of the same length) gives no time: its record is spread by count', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    feed.deliver(feedBatch(feedRecord(1250, 0, 1, [timedPos(1, 5000, false, 0), timedPos(2, 5100, true, 0x1234), dss(10, 3), dss(1, 4)])));
    const played = [];
    for (let t = 0; t <= 1000; t += 10) {
        for (const p of viewRecv(game)) played.push([t, p[1]]);
        await world.run(10);
    }
    assert.deepEqual(played, [[570, 1], [630, 2], [690, 3], [750, 4]]);
});

test('a player\'s clock set again (a stall) starts their times over; an older game\'s records beside them play as before', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // Seat 1 timed; its clock jumps 60 s on in the second record. Seat 2 an
    // older game.
    feed.deliver(feedBatch(feedRecord(1250, 0, 1, [timedPos(1, 5000), timedPos(2, 5250)]),
                           feedRecord(1260, 0, 2, [dss(1, 11), dss(1, 12)]),
                           feedRecord(1500, 0, 1, [timedPos(3, 65050), timedPos(4, 65250)])));
    const played = [];
    for (let t = 0; t <= 1500; t += 10) {
        for (const p of viewRecv(game)) played.push([t, p[0], p[1]]);
        await world.run(10);
    }
    assert.deepEqual(played, [[500, 1, 1], [640, 2, 11], [750, 1, 2], [760, 2, 12], [800, 1, 3], [1000, 1, 4]]);
    assert.ok(game.Module.jkView.clocks[1].t === 65250);
});

test('a viewer waits for the whole keyframe, and for the keyframe of the level it\'s in', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel('JK1MP', 'm2.jkl'), dss(12, 1)])));
    viewSync(game, 'JK1MP', 'm3.jkl');
    assert.deepEqual(viewRecv(game), [], 'another level\'s');
    feed.deliver(feedBatch(feedRecord(2000, 0, 2, [dss(1, 2)])));
    assert.deepEqual(viewRecv(game), [], 'nor what came after it');
    feed.deliver(feedBatch(feedRecord(3000, 1, 1, [keyLevel('JK1MP', 'm3.jkl'), dss(12, 3)])));
    assert.deepEqual(viewRecv(game), [[1, 3]], 'that level\'s, but not whole yet');
    feed.deliver(feedBatch(feedRecord(3000, 0, 2, [dss(1, 4)])));
    assert.deepEqual(viewRecv(game), [[2, 4]], 'still not');
    feed.deliver(feedBatch(feedRecord(3100, 2, 1, [dss(11, 5)]), feedRecord(3250, 0, 1, [dss(1, 6)])));
    assert.deepEqual(viewRecv(game), [[1, 5], [1, 6], 'welcome'], 'the host\'s game going on after it says it\'s whole too');
});

test('a viewer more than 2 s behind waits for the feed again; what it played before, the feed opened again, is left out', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // Due at +500 (one packet: at its time); comes at +3000.
    await world.run(3000);
    feed.deliver(feedBatch(feedRecord(1000, 0, 2, [dss(1, 1)])));
    assert.deepEqual(viewRecv(game), [], 'late: 500 ms behind it again');
    await world.run(500);
    assert.deepEqual(viewRecv(game), [[2, 1]]);
    assert.equal(game.Module.jkView.late, 1);
    // The feed drops; opened again, it starts at a keyframe before what played.
    feed.end(1006);
    await world.run(1000);
    const again = world.feeds.at(-1);
    assert.notEqual(again, feed, 'opened again');
    assert.equal(again.url, feed.url);
    await world.run(5);
    again.deliver(feedBatch(feedRecord(900, 1, 1, [keyLevel(), keyEnd()]), feedRecord(950, 0, 2, [dss(1, 2)]),
                            feedRecord(1250, 0, 2, [dss(1, 3)])));
    await world.run(1000);
    assert.deepEqual(viewRecv(game), [[2, 3]]);
});

test('after the feed held up, a viewer plays 10% faster until it\'s near the feed again, rather than staying behind', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    const view = game.Module.jkView;
    const played = [];
    let ms = 1000, n = 0;
    // Every 250 ms the host's game sends a record; the engine asks every 50 ms.
    const step = async (deliver = true, held = null) => {
        ms += 250;
        const rec = feedRecord(ms, 0, 2, [dss(1, ++n)]);
        if (held) held.push(rec);
        else if (deliver) feed.deliver(feedBatch(rec));
        for (let f = 0; f < 5; f++) {
            for (const p of viewRecv(game)) played.push(p[1]);
            await world.run(50);
        }
    };
    for (let i = 0; i < 40; i++) await step();
    assert.equal(view.late, 0);
    assert.equal(view.caught, 0, 'on time: nothing to catch up');
    const offset = view.offset;
    // Nothing for 3.5 s, then all of it at once.
    const held = [];
    for (let i = 0; i < 14; i++) await step(true, held);
    feed.deliver(feedBatch(...held));
    for (const p of viewRecv(game)) played.push(p[1]);
    assert.equal(view.late, 1, 'it waited for the feed');
    assert.equal(Math.round(view.offset - offset), 3250, '3.25 s further behind');
    for (let i = 0; i < 40; i++) await step();
    assert.ok(Math.abs(view.caught - 1000) < 30, 'over the next 10 s, 1 s of it back: ' + view.caught);
    for (let i = 0; i < 200; i++) await step();
    const left = view.offset - offset;
    assert.ok(left > 600 && left < 1050, 'back to about 1.5 s past the newest, less than 1 s more behind than before: ' + left);
    assert.equal(view.late, 1, 'it never got late from it');
    assert.deepEqual(played, Array.from({ length: played.length }, (_, i) => i + 1), 'each record once, in order');
    assert.ok(played.length > n - 8, 'all of them but the last second\'s: ' + played.length + ' of ' + n);
});

test('a viewer far behind (its frames stopped while its feed came) goes on from the newest keyframe it holds, then at twice the pace', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    const view = game.Module.jkView;
    const played = [];
    let ms = 1000, n = 0;
    // Every 250 ms the host's game sends a record; the engine asks every 50 ms, while its frames run.
    const step = async (frames = true) => {
        ms += 250;
        feed.deliver(feedBatch(feedRecord(ms, 0, 2, [dss(1, ++n)])));
        for (let f = 0; f < 5; f++) {
            if (frames) for (const p of viewRecv(game)) played.push(p[1]);
            await world.run(50);
        }
    };
    for (let i = 0; i < 40; i++) await step();
    assert.equal(view.late, 0);
    const offset = view.offset;
    // 45 s without frames (a phone switched to another app); a keyframe 30 s in.
    for (let i = 0; i < 180; i++) {
        if (i === 120) feed.deliver(feedBatch(feedRecord(ms, 1, 1, [keyLevel(), dss(12, 1000), keyEnd()])));
        await step(false);
    }
    assert.equal(n, 220);
    const from = played.length;
    for (let i = 0; i < 4; i++) await step();
    assert.equal(view.skips, 1);
    assert.ok(said.includes('Catching up with the match.'), said.join('\n'));
    assert.deepEqual(played.slice(from, from + 3), [1000, 161, 162], 'the keyframe, then what came after it');
    // 15 s behind its feed then: twice the pace while more than 3 s behind.
    for (let i = 0; i < 56; i++) await step();
    const behind = view.offset - offset;
    assert.ok(behind > 1000 && behind < 4500, 'within 1-4.5 s of where it was before, 15 s on: ' + behind);
    for (let i = 0; i < 200; i++) await step();
    assert.equal(view.late, 1, 'late once, coming back');
    const tail = played.slice(from + 1);
    assert.deepEqual(tail, Array.from({ length: tail.length }, (_, i) => 161 + i), 'each record after the keyframe once, in order');
    assert.ok(played.slice(0, from).every((p, i) => p === i + 1) && from >= 36, 'before: each once, in order: ' + from);
});

test('after its feed drops, a viewer sets right what it missed from the next keyframe; otherwise it leaves keyframes out', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    // A keyframe while all is well: left out.
    feed.deliver(feedBatch(feedRecord(1250, 0, 2, [dss(1, 1)]), feedRecord(1500, 1, 1, [keyLevel(), dss(12, 2), keyEnd()]),
                           feedRecord(1750, 0, 2, [dss(1, 3)])));
    await world.run(1500);
    assert.deepEqual(viewRecv(game), [[2, 1], [2, 3]]);
    // The feed restarts: nothing for 30 s, then its first keyframe (in two
    // parts) and on.
    feed.end(1006);
    await world.run(1000);
    const again = world.feeds.at(-1);
    assert.notEqual(again, feed);
    await world.run(29000);
    again.deliver(feedBatch(feedRecord(31000, 1, 1, [keyLevel(), dss(12, 4)]), feedRecord(31000, 2, 1, [dss(13, 5), keyEnd()]),
                            feedRecord(31250, 0, 2, [dss(1, 6)])));
    await world.run(1000);
    assert.deepEqual(viewRecv(game), [[1, 4], [1, 5], [2, 6]]);
    // And the keyframe after that is left out again.
    again.deliver(feedBatch(feedRecord(31500, 1, 1, [keyLevel(), dss(12, 7), keyEnd()]), feedRecord(31750, 0, 2, [dss(1, 8)])));
    await world.run(5);
    assert.deepEqual(viewRecv(game), [[2, 8]]);
});

test('after its feed drops, with two players, the keyframe setting things right plays whole, the other player\'s record in between', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    feed.end(1006);
    await world.run(1000);
    const again = world.feeds.at(-1);
    assert.notEqual(again, feed);
    await world.run(29000);
    again.deliver(feedBatch(feedRecord(31000, 1, 1, [keyLevel(), dss(12, 1)]), feedRecord(31100, 0, 2, [dss(1, 2)]),
                            feedRecord(31250, 2, 1, [dss(13, 3), keyEnd()]), feedRecord(31300, 0, 1, [dss(1, 4)]),
                            feedRecord(31500, 2, 1, [dss(13, 5)])));
    await world.run(2000);
    assert.deepEqual(viewRecv(game), [[1, 1], [2, 2], [1, 3], [1, 4]], 'to its end; a keyframe part after it is left out');
});

test('a viewer\'s feed that ends, or drops more than 3 times, ends watching once what it has played', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world);
    const said = [];
    game.Module.jkViewNotice = t => said.push(t);
    feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), keyEnd()])));
    viewSync(game);
    assert.deepEqual(viewRecv(game), ['welcome']);
    feed.deliver(feedBatch(feedRecord(1250, 0, 1, [dss(1, 1)])));
    feed.deliver('feed ended room ended');
    assert.ok(said.includes('The match is over.'), said.join('\n'));
    assert.deepEqual(viewRecv(game), [], 'what it has first');
    await world.run(800);
    assert.deepEqual(viewRecv(game), [[1, 1], 'ended']);
    // Synchronizing, it ends at once.
    const w2 = makeWorld();
    const v2 = await viewer(w2);
    v2.feed.deliver(feedBatch(feedRecord(1000, 1, 1, [keyLevel(), dss(12, 1)])));
    viewSync(v2.game);
    assert.deepEqual(viewRecv(v2.game), [[1, 1]]);
    // It drops, and three times it can't be opened again (1, 2 and 3 s on).
    let f = v2.feed;
    f.end(1006);
    for (let i = 1; i <= 3; i++) {
        await w2.run(1000 * i);
        assert.notEqual(w2.feeds.at(-1), f, 'opened again');
        f = w2.feeds.at(-1);
        assert.equal(f.readyState, 0);
        f.end(1006);
    }
    await w2.run(10000);
    assert.equal(w2.feeds.at(-1), f, 'not a fourth time');
    assert.deepEqual(viewRecv(v2.game), ['ended']);
    // And the engine closing it closes the feed.
    const w3 = makeWorld();
    const v3 = await viewer(w3);
    assert.equal(v3.game.js.wsrelay_js_view_close(1), 0, 'no page to go back to');
    assert.equal(v3.feed.readyState, 3);
    assert.equal(v3.game.Module.jkView, null);
    // A page takes the player back to watching that room.
    const w4 = makeWorld();
    const v4 = await viewer(w4, 7);
    const left = [];
    v4.game.Module.jkViewLeft = room => { left.push(room); return true; };
    assert.equal(v4.game.js.wsrelay_js_view_close(7), 1);
    assert.deepEqual(left, [7]);
    assert.equal(v4.feed.readyState, 3);
});

test('a viewer with nothing to start from gives up after 90 s', async () => {
    const world = makeWorld();
    const { game } = await viewer(world);
    await world.run(89000);
    assert.equal(viewLevel(game).r, 0);
    await world.run(2000);
    assert.equal(viewLevel(game).r, -1);
});

test('the host\'s keyframe says the mod it runs', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    host.Module.jkMods = { tail: () => 'm-1234' };
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const feed = world.feeds.at(-1);
    assert.equal(host.js.wsrelay_js_feed_key_wanted(0), 1);
    feedKey(host, [[1]]);
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).tail, 'm-1234');
});

test('the host\'s keyframe says which version of its level it runs, and a viewer gets that one', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    const SHA = 'ab'.repeat(32);
    const asked = [];
    host.Module.jkMaps = { hostedSha: (name, ext) => (asked.push([name, ext]), name === 'mymap' ? SHA : '') };
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const feed = world.feeds.at(-1);
    feedKey(host, [[1]], { episode: 'mymap' });
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).sha, SHA);
    feedKey(host, [[1]], { episode: 'JK1MP', mots: 1 });
    await world.run(250);
    assert.equal(keyHead(chunkOf(feed.sent.at(-1)).packets[0]).sha, undefined, 'none to give');
    assert.deepEqual(asked, [['mymap', 'gob'], ['JK1MP', 'goo']]);

    // The viewer: nothing to get without a sha, or without maps.js.
    const w2 = makeWorld();
    const { game, feed: vfeed } = await viewer(w2);
    const said = [], fetched = [];
    game.Module.jkViewNotice = t => said.push(t);
    vfeed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('mymap', 'ctf.jkl'), keyEnd()])));
    assert.equal(viewLevel(game).r, 1);
    game.mem.set([...new TextEncoder().encode('gob'), 0], 900);
    assert.equal(game.js.wsrelay_js_view_fetch_level(900), 0, 'no sha');
    vfeed.deliver(feedBatch(feedRecord(300, 1, 1, [keyLevel('mymap', 'ctf.jkl', { sha: SHA }), keyEnd()])));
    assert.equal(viewLevel(game).r, 1);
    assert.equal(game.js.wsrelay_js_view_fetch_level(900), 0, 'no maps.js');
    game.Module.jkMaps = { viewFetch: (name, ext, sha, onProgress) => { fetched.push([name, ext, sha]); onProgress(1, 4); onProgress(2, 4); } };
    assert.equal(game.js.wsrelay_js_view_fetch_level(900), 1);
    assert.deepEqual(fetched, [['mymap', 'gob', SHA]]);
    assert.deepEqual(said.filter(t => /Level Library/.test(t)), ["Getting this match's level from the Level Library: 25 percent"],
                     'at most once a second');
    assert.equal(game.js.wsrelay_js_view_alive(), 1);
    vfeed.deliver('feed ended room ended');
    assert.equal(game.js.wsrelay_js_view_alive(), 0);
});

test('a viewer the Level Library can\'t give the level asks the host\'s game for it on the feed\'s socket, and says why when it can\'t', async () => {
    const world = makeWorld();
    const { game, feed } = await viewer(world, 12);
    const said = [], asked = [], SHA = 'ab'.repeat(32);
    let error = '';
    game.Module.jkViewNotice = t => said.push(t);
    game.Module.jkMaps = {
        viewFetch: (name, ext, sha, onProgress, src) => {
            asked.push([name, ext, sha, src]);
            onProgress(0, 0, 'host');
            onProgress(0, 0, 'host');
            onProgress(1, 4, 'host');
            onProgress(4, 4, 'host');
        },
        viewError: () => error
    };
    feed.deliver(feedBatch(feedRecord(200, 1, 1, [keyLevel('mymap', 'ctf.jkl', { sha: SHA }), keyEnd()])));
    assert.equal(viewLevel(game).r, 1);
    game.mem.set([...new TextEncoder().encode('gob'), 0], 900);
    assert.equal(game.js.wsrelay_js_view_fetch_level(900), 1);
    assert.deepEqual(asked.map(a => a.slice(0, 3)), [['mymap', 'gob', SHA]]);
    assert.deepEqual(said, ["Asking the host's game for this match's level.", "Getting this match's level from its host: 100 percent"],
                     'once each, at most once a second, and when it is all in');
    // The feed, for the host's game: its https address, and asking it on
    // the feed's socket as for a mod.
    const src = asked[0][3];
    assert.equal(src.url, feed.url.replace(/^ws/, 'http'));
    assert.match(src.url, /^https?:[/][/][^/]+[/]feed[/]12$/);
    const before = feed.sent.length;
    src.ask(SHA);
    assert.deepEqual(feed.sent.slice(before), ['mod ' + SHA]);
    // Why it couldn't, for the engine to say.
    const cstr = p => new TextDecoder().decode(game.mem.slice(p, game.mem.indexOf(0, p)));
    game.js.wsrelay_js_view_level_error(1000, 400);
    assert.equal(cstr(1000), '');
    error = "The host's game stopped sending this match's level (mymap). Try again in a minute.";
    game.js.wsrelay_js_view_level_error(1000, 400);
    assert.equal(cstr(1000), error);
    delete game.Module.jkMaps.viewError;
    game.js.wsrelay_js_view_level_error(1000, 400);
    assert.equal(cstr(1000), '', 'an older maps.js');
});

test('a game watching asks for the host\'s level: the host\'s game has maps.js put it on the feed, else mods.js if it is the mod', async () => {
    const world = makeWorld();
    world.lobby.feed = true;
    const [host] = await room(world, [2]);
    const maps = [], mods = [];
    const LEVEL = 'ab'.repeat(32), MOD = 'cd'.repeat(32);
    host.Module.jkMaps = { feedUp: (url, fp, alive) => { maps.push([url, fp, alive]); return fp === LEVEL; } };
    host.Module.jkMods = { tail: () => '', feedUp: (url, fp, alive) => { mods.push([url, fp, alive]); return true; } };
    host.net.ws.deliver('feed 1 ' + TOKEN);
    await world.run(5);
    const hf = world.feeds.at(-1);
    hf.deliver('mod ' + LEVEL);
    assert.equal(maps.length, 1);
    assert.equal(mods.length, 0, "the level's: not mods.js");
    assert.equal(maps[0][0], hf.url.replace(/^ws/, 'http'));
    assert.equal(maps[0][1], LEVEL);
    assert.equal(maps[0][2](), true);
    hf.deliver('mod ' + MOD);
    assert.deepEqual(maps.map(m => m[1]), [LEVEL, MOD]);
    assert.deepEqual(mods.map(m => m[1]), [MOD], 'not the level: mods.js');
    assert.equal(mods[0][0], hf.url.replace(/^ws/, 'http'));
    // An older maps.js, without feedUp: mods.js, as before.
    delete host.Module.jkMaps.feedUp;
    hf.deliver('mod ' + LEVEL);
    assert.deepEqual(mods.map(m => m[1]), [MOD, LEVEL]);
    host.net.ws.deliver('feed off');
    assert.equal(maps[0][2](), false);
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
