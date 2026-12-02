// Shared by the tests in this folder: made-up GOBs and zips, an in-memory
// stand-in for Emscripten's FS and one for IndexedDB.

import { createHash } from 'node:crypto';
import { deflateRawSync, crc32 } from 'node:zlib';

// ---- Made-up GOBs, laid out like the real ones: header, file table, data.

export function makeGob(files, { overlap } = {}) {
    const table = 12 + 4;
    let dataAt = table + files.length * 136;
    const placed = files.map(f => {
        const at = overlap && f.sameAs !== undefined ? null : dataAt;
        if (at !== null)
            dataAt += f.bytes.length;
        return { ...f, at };
    });
    const out = new Uint8Array(dataAt);
    const v = new DataView(out.buffer);
    out.set([0x47, 0x4F, 0x42, 0x20]);
    v.setUint32(4, 20, true);
    v.setUint32(8, 12, true);
    v.setUint32(12, files.length, true);
    placed.forEach((f, i) => {
        if (f.at === null)
            f.at = placed[f.sameAs].at + f.offsetIn;
        const e = table + i * 136;
        v.setUint32(e, f.at, true);
        v.setUint32(e + 4, f.bytes.length, true);
        for (let j = 0; j < f.name.length; j++)
            out[e + 8 + j] = f.name.charCodeAt(j);
        if (!(overlap && f.sameAs !== undefined))
            out.set(f.bytes, f.at);
    });
    return out;
}

// ---- Made-up zips: [{ name, bytes, store }], deflated unless store is set,
// or with method and data, bytes packed some other way (and flags for them).
// zip64 writes it as a ZIP64 zip, with every size and place in the ZIP64
// fields, as zips over 4 GB have them.

export function makeZip(entries, { zip64 } = {}) {
    const locals = [], centrals = [];
    let at = 0;
    const big = zip64 ? 0xffffffff : null;
    for (const e of entries) {
        const name = Buffer.from(e.name, 'utf8');
        const method = e.method !== undefined ? e.method : e.store ? 0 : 8;
        const data = e.data ? Buffer.from(e.data) : e.store ? Buffer.from(e.bytes) : deflateRawSync(e.bytes);
        const crc = crc32(e.bytes), flags = 0x800 | (e.flags || 0);
        const extra = Buffer.alloc(zip64 ? 28 : 0);
        if (zip64) {
            extra.writeUInt16LE(1, 0);
            extra.writeUInt16LE(24, 2);
            extra.writeBigUInt64LE(BigInt(e.bytes.length), 4);
            extra.writeBigUInt64LE(BigInt(data.length), 12);
            extra.writeBigUInt64LE(BigInt(at), 20);
        }
        const local = Buffer.alloc(30);
        local.writeUInt32LE(0x04034b50, 0);
        local.writeUInt16LE(zip64 ? 45 : 20, 4);
        local.writeUInt16LE(flags, 6);
        local.writeUInt16LE(method, 8);
        local.writeUInt32LE(crc, 14);
        local.writeUInt32LE(big ?? data.length, 18);
        local.writeUInt32LE(big ?? e.bytes.length, 22);
        local.writeUInt16LE(name.length, 26);
        local.writeUInt16LE(zip64 ? 20 : 0, 28);
        // The local header's ZIP64 field has the sizes only.
        const localExtra = Buffer.from(extra.subarray(0, zip64 ? 20 : 0));
        if (zip64)
            localExtra.writeUInt16LE(16, 2);
        locals.push(local, name, localExtra, data);
        const central = Buffer.alloc(46);
        central.writeUInt32LE(0x02014b50, 0);
        central.writeUInt16LE(zip64 ? 45 : 20, 4);
        central.writeUInt16LE(zip64 ? 45 : 20, 6);
        central.writeUInt16LE(flags, 8);
        central.writeUInt16LE(method, 10);
        central.writeUInt32LE(crc, 16);
        central.writeUInt32LE(big ?? data.length, 20);
        central.writeUInt32LE(big ?? e.bytes.length, 24);
        central.writeUInt16LE(name.length, 28);
        central.writeUInt16LE(extra.length, 30);
        central.writeUInt32LE(big ?? at, 42);
        centrals.push(central, name, extra);
        at += 30 + name.length + (zip64 ? 20 : 0) + data.length;
    }
    const cd = Buffer.concat(centrals);
    const tail = [];
    if (zip64) {
        const rec = Buffer.alloc(56), loc = Buffer.alloc(20);
        rec.writeUInt32LE(0x06064b50, 0);
        rec.writeBigUInt64LE(44n, 4);
        rec.writeUInt16LE(45, 12);
        rec.writeUInt16LE(45, 14);
        rec.writeBigUInt64LE(BigInt(entries.length), 24);
        rec.writeBigUInt64LE(BigInt(entries.length), 32);
        rec.writeBigUInt64LE(BigInt(cd.length), 40);
        rec.writeBigUInt64LE(BigInt(at), 48);
        loc.writeUInt32LE(0x07064b50, 0);
        loc.writeBigUInt64LE(BigInt(at + cd.length), 8);
        loc.writeUInt32LE(1, 16);
        tail.push(rec, loc);
    }
    const end = Buffer.alloc(22);
    end.writeUInt32LE(0x06054b50, 0);
    end.writeUInt16LE(zip64 ? 0xffff : entries.length, 8);
    end.writeUInt16LE(zip64 ? 0xffff : entries.length, 10);
    end.writeUInt32LE(zip64 ? 0xffffffff : cd.length, 12);
    end.writeUInt32LE(zip64 ? 0xffffffff : at, 16);
    return Buffer.concat([...locals, cd, ...tail, end]);
}

// The entries of a zip, raw: [{ name, method, flags, crc, size, data }], data
// as it's packed in the zip.
export function zipEntries(buf) {
    const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
    let e = buf.length - 22;
    while (dv.getUint32(e, true) !== 0x06054b50)
        e--;
    const out = [];
    for (let i = 0, p = dv.getUint32(e + 16, true); i < dv.getUint16(e + 10, true); i++) {
        const nlen = dv.getUint16(p + 28, true);
        const at = dv.getUint32(p + 42, true);
        const data = at + 30 + dv.getUint16(at + 26, true) + dv.getUint16(at + 28, true);
        out.push({
            name: new TextDecoder().decode(buf.subarray(p + 46, p + 46 + nlen)),
            flags: dv.getUint16(p + 8, true),
            method: dv.getUint16(p + 10, true),
            crc: dv.getUint32(p + 16, true),
            size: dv.getUint32(p + 24, true),
            data: buf.subarray(data, data + dv.getUint32(p + 20, true)),
        });
        p += 46 + nlen + dv.getUint16(p + 30, true) + dv.getUint16(p + 32, true);
    }
    return out;
}

export function sha(bytes) {
    return createHash('sha256').update(bytes).digest('hex');
}

export function contains(hay, needle) {
    return Buffer.from(hay).indexOf(Buffer.from(needle)) >= 0;
}

// ---- An in-memory stand-in for Emscripten's FS, the calls maps.js makes.

export function makeFS(files, cwd = '/jk1') {
    const map = new Map(Object.entries(files));
    const DIR = 0o40000, FILE = 0o100000;
    const dirs = () => {
        const d = new Set(['/']);
        for (const p of map.keys()) {
            const parts = p.split('/');
            for (let i = 2; i < parts.length; i++)
                d.add(parts.slice(0, i).join('/'));
        }
        return d;
    };
    const extraDirs = new Set();
    return {
        files: map,
        cwd: () => cwd,
        readdir(path) {
            path = path.replace(/\/+$/, '') || '/';
            if (!dirs().has(path) && !extraDirs.has(path))
                throw new Error('ENOENT ' + path);
            const names = new Set(['.', '..']);
            for (const p of [...map.keys(), ...dirs(), ...extraDirs]) {
                if (p.startsWith(path + '/') && p !== path) {
                    const rest = p.slice(path.length + 1);
                    if (rest)
                        names.add(rest.split('/')[0]);
                }
            }
            return [...names];
        },
        stat(path) {
            if (map.has(path))
                return { mode: FILE, size: map.get(path).length };
            if (dirs().has(path) || extraDirs.has(path))
                return { mode: DIR, size: 4096 };
            throw new Error('ENOENT ' + path);
        },
        isFile: mode => (mode & FILE) === FILE && !(mode & DIR & ~FILE),
        isDir: mode => mode === DIR,
        readFile(path) {
            if (!map.has(path))
                throw new Error('ENOENT ' + path);
            return new Uint8Array(map.get(path));
        },
        writeFile(path, bytes) { map.set(path, new Uint8Array(bytes)); },
        unlink(path) {
            if (!map.delete(path))
                throw new Error('ENOENT ' + path);
        },
        mkdirTree(path) { extraDirs.add(path); },
        rename(from, to) {
            if (!map.has(from))
                throw new Error('ENOENT ' + from);
            map.set(to, map.get(from));
            map.delete(from);
        },
        open(path) {
            if (!map.has(path))
                throw new Error('ENOENT ' + path);
            return { path };
        },
        read(stream, buf, offset, length, position) {
            const data = map.get(stream.path);
            const part = data.subarray(position, position + length);
            buf.set(part, offset);
            return part.length;
        },
        close() {},
    };
}


// ---- An in-memory stand-in for IndexedDB, the calls makeStore (maps.js)
// makes. Several tabs can share one, like tabs of one site in a browser.

export function makeIDB() {
    const dbs = new Map();
    const later = fn => setImmediate(fn);

    function makeTx(db) {
        const tx = { pending: 0, finished: false, oncomplete: null, onerror: null, onabort: null };
        const settle = () => {
            later(() => {
                if (tx.pending || tx.finished)
                    return;
                tx.finished = true;
                if (tx.oncomplete)
                    tx.oncomplete();
            });
        };
        const request = fn => {
            const req = { onsuccess: null, onerror: null };
            tx.pending++;
            later(() => {
                req.result = fn();
                tx.pending--;
                if (req.onsuccess)
                    req.onsuccess();
                settle();
            });
            return req;
        };
        tx.objectStore = name => {
            const s = db.stores.get(name);
            const keyOf = (value, key) => (s.keyPath ? value[s.keyPath] : key);
            const copy = v => (v instanceof Uint8Array ? v.slice() : structuredClone(v));
            return {
                get: k => request(() => (s.data.has(k) ? copy(s.data.get(k)) : undefined)),
                getAll: () => request(() => [...s.data.values()].map(copy)),
                getAllKeys: () => request(() => [...s.data.keys()].sort()),
                put: (v, k) => request(() => { s.data.set(keyOf(v, k), copy(v)); return keyOf(v, k); }),
                delete: k => request(() => { s.data.delete(k); }),
            };
        };
        settle();
        return tx;
    }

    return {
        dbs,
        open(name) {
            const req = { onsuccess: null, onerror: null, onupgradeneeded: null, onblocked: null };
            later(() => {
                let db = dbs.get(name);
                const fresh = !db;
                if (fresh) {
                    db = {
                        stores: new Map(),
                        createObjectStore(n, opts) { this.stores.set(n, { keyPath: opts && opts.keyPath, data: new Map() }); },
                        transaction() { return makeTx(this); },
                        close() {},
                    };
                    dbs.set(name, db);
                }
                req.result = db;
                if (fresh && req.onupgradeneeded)
                    req.onupgradeneeded();
                if (req.onsuccess)
                    req.onsuccess();
            });
            return req;
        },
    };
}

// ---- A made-up clock for code that waits (setTimeout, Date.now and
// performance.now): run(ms) moves it on, running the timers due in order and
// letting promises settle after each, so minutes of a slow transfer take a
// moment. Work the browser does off the page (hashing) still takes real
// time; wait for that with until().

export function makeClock(start = 1700000000000) {
    let now = start, seq = 0;
    const timers = new Map();
    const flush = () => new Promise(resolve => setImmediate(resolve));
    const clock = {
        now: () => now,
        setTimeout(fn, ms) {
            const id = ++seq;
            timers.set(id, { at: now + Math.max(0, +ms || 0), fn, seq: id });
            return id;
        },
        clearTimeout(id) {
            timers.delete(id);
        },
        setInterval(fn, ms) {
            const id = ++seq;
            timers.set(id, { at: now + ms, fn, seq: id, every: Math.max(1, ms) });
            return id;
        },
        clearInterval(id) {
            timers.delete(id);
        },
        async run(ms) {
            const end = now + ms;
            await flush();
            for (;;) {
                let next = null;
                for (const t of timers.values())
                    if (!next || t.at < next.at || (t.at === next.at && t.seq < next.seq)) next = t;
                if (!next || next.at > end)
                    break;
                now = Math.max(now, next.at);
                if (next.every) {
                    next.at += next.every;
                    next.seq = ++seq;
                } else {
                    timers.delete(next.seq);
                }
                next.fn();
                await flush();
            }
            now = end;
            await flush();
        },
        // Runs the clock until test() holds, or ms pass (then false).
        async until(test, ms, step = 100) {
            for (let n = 0, end = now + ms; now < end; n++) {
                if (test())
                    return true;
                await clock.run(step);
                if (n % 50 === 49)
                    await new Promise(resolve => setTimeout(resolve, 1));
            }
            return test();
        },
    };
    clock.Date = { now: clock.now };
    clock.performance = { now: clock.now };
    return clock;
}
