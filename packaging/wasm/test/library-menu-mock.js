// A stand-in for packaging/wasm/library.js, for library-menu-test.c: the
// Module.jkLibrary the Level Library menu (src/Gui/jkGUILibrary.c) talks to,
// with made-up levels, and a record of what the menu asked it to do.

(function() {
    var LONG = 'A Very Long Level Title That Goes On And On Past The Column';
    var M = {
        calls: [], game: '', open: false, available: true, beginOk: true,
        rows: ['Alpha Arena\t1999 12 KB', '* ' + LONG + '\t2003 3.4 MB\tCTF', 'Gamma\t2001 80 KB\tSP'],
        titles: ['Alpha Arena', LONG, 'Gamma'],
        sel: 0, changed: 0, busy: false, done: false, result: '', shots: 2, msg: '',
        q: null, mask: -1, sort: 0, lastShot: null, nextShots: 0, pages: 0, doneIn: -1,
        sorts: ['Name', 'Newest first', 'Oldest first', 'Most downloaded', 'Top rated', 'Smallest first'],
        overview: [
            'Author:\tTester',
            'Released:\tMay 2, 1999 (from its readme; Massassi says added Jun 2, 2000, the day it imported most older levels)',
            'Type:\tMultiplayer',
            '',
            'A description long enough that it has to be broken into several lines to fit in the panel, ' +
                'with a word too long for one line: ' + 'x'.repeat(80) + ' and the end.',
            '',
            'Last line.'
        ].join('\n'),
        readme: '--- readme.txt ---\n\nTitle: Alpha Arena\n\nA readme line.',
        files: '12 KB\talpha.gob  (episode: Alpha Arena)\n1 KB\treadme.txt',
        // The 3D view: 0 none, 1 coming, 2 there, 3 failed; what the page
        // was last told about its frames, and Walk or Orbit.
        pv: 0, lastPreview: null, lastView: null, views: 0, walk: false, status: '',
        // Remove (on when a test sets removable): for a row with the saved
        // mark, which it takes off a few frames after remove().
        removable: false, removeIn: -1, removed: 0, note: ''
    };

    function touch(bits) { M.changed |= bits; }
    function pv() { return M.sel >= 0 ? M.pv : 0; }
    function canRemove() { return M.removable && !M.busy && M.sel >= 0 && /^\* /.test(M.rows[M.sel] || ''); }

    Module.jkLibrary = {
        available: function() { return M.available; },
        begin: function(game) {
            M.calls.push('begin ' + game);
            if (!M.beginOk)
                return false;
            M.game = game;
            M.open = true;
            M.done = false;
            M.result = '';
            M.changed = 127;
            return true;
        },
        end: function() { M.calls.push('end'); M.open = false; },
        text: function(what, arg) {
            switch (what) {
            case 0: return M.status || M.rows.length + ' levels from Massassi.net';
            case 1: return M.rows[arg] || '';
            case 2: return M.sorts[M.sort];
            case 3: return M.sel >= 0 ? M.titles[M.sel] : '';
            case 4: return M.sel >= 0 ? M.overview : '';
            case 5: return M.readme;
            case 6: return M.files;
            case 7: return M.busy ? M.msg : M.note || 'One download at a time.';
            case 8: return ['No 3D view for this level yet', 'Loading the 3D view...', '', 'The 3D view failed.'][pv()];
            case 9: return M.sel >= 0 ? M.titles[M.sel] : '';
            case 10: return M.walk ? 'Walk: W A S D, drag to look.' : 'Orbit: drag to turn, wheel to zoom.';
            case 11: return M.walk ? 'Starting place 1 of 3' : '3D view from the test.';
            case 12: return pv() === 2 ? (M.walk ? 'Orbit' : 'Walk') : '';
            case 13: return pv() === 2 ? (M.walk ? 'Next Start' : 'Next Map') : pv() ? 'Next Map' : '';
            case 17: return M.sel >= 0 ? 'Remove Level' : '';
            case 18: return M.sel >= 0 ? 'Take ' + M.titles[M.sel] + ' (3.4 MB) out of this browser?' : '';
            }
            return '';
        },
        number: function(what) {
            switch (what) {
            case 0: { var c = M.changed; M.changed = 0; return c; }
            case 1: return M.rows.length;
            case 2: return M.sel;
            case 3: return !M.busy && M.sel >= 0 && M.sel !== 2 ? 1 : 0;
            case 4: return M.busy ? 1 : 0;
            case 5:
                if (M.removeIn > 0 && --M.removeIn === 0) {
                    M.busy = false;
                    M.rows[M.sel] = M.rows[M.sel].replace(/^\* /, '');
                    M.removed++;
                    M.note = M.titles[M.sel] + ' is out of this browser: 3.4 MB freed.';
                    touch(1 | 2 | 4 | 8 | 16);
                }
                if (M.doneIn > 0 && --M.doneIn === 0) {
                    M.busy = false;
                    M.done = true;
                    M.result = 'alpha';
                }
                return M.done ? 1 : 0;
            case 6: return M.sel >= 0 ? M.shots : 0;
            case 7: return pv();
            // A level from jkdf2.net: no page to open.
            case 8: return M.sel >= 0 && M.noPage ? 1 : 0;
            case 9: return canRemove() ? 1 : 0;
            case 10: return M.removed;
            }
            return 0;
        },
        query: function(q, mask, sort) {
            M.calls.push('query ' + JSON.stringify(q) + ' ' + mask + ' ' + sort);
            M.q = q;
            M.mask = mask;
            M.sort = sort;
            touch(2);
        },
        select: function(i) {
            M.calls.push('select ' + i);
            if (M.busy || i === M.sel || i < 0 || i >= M.rows.length)
                return;
            M.sel = i;
            touch(4 | 8 | 16);
        },
        use: function() {
            M.calls.push('use');
            if (M.busy || M.sel < 0)
                return false;
            M.busy = true;
            M.msg = 'Getting ' + M.titles[M.sel] + ' (50%)';
            M.doneIn = M.useFinishes ? 3 : -1;
            touch(8 | 16);
            return true;
        },
        cancel: function() {
            M.calls.push('cancel');
            if (!M.busy)
                return false;
            // Removing isn't stopped halfway, as library.js's.
            if (M.removeIn > 0)
                return true;
            M.busy = false;
            M.doneIn = -1;
            touch(8 | 16);
            return true;
        },
        remove: function() {
            M.calls.push('remove');
            if (!canRemove())
                return false;
            M.busy = true;
            M.msg = 'Removing ' + M.titles[M.sel];
            M.removeIn = 3;
            touch(8 | 16);
            return true;
        },
        page: function() { M.pages++; },
        shot: function(on, x, y, w, h) { M.lastShot = [on, x, y, w, h]; },
        nextShot: function() { M.nextShots++; },
        preview: function(on, x, y, w, h) { M.lastPreview = [on, x, y, w, h]; },
        view: function(on, x, y, w, h) {
            if (on && !(M.lastView && M.lastView[0]))
                M.views++;
            M.lastView = [on, x, y, w, h];
        },
        viewCommand: function(cmd) {
            M.calls.push('viewCommand ' + cmd);
            if (cmd === 1)
                M.walk = !M.walk;
            touch(64);
        },
        take: function() { var r = M.result; M.result = ''; return r; },
        _M: M
    };
})();

// The same for packaging/wasm/modlibrary.js: the Module.jkModLibrary the menu
// talks to as the Mod Library, with made-up mods. Get Mod saves the picked
// one a few frames later; Restart With It then gives back M.path.
(function() {
    var M = {
        calls: [], game: '', open: false, available: true,
        rows: ['SBX-JK v3.1\t2005 39 MB', '  SBX-JK v3.0\t2004 30 MB', 'Kyle Skin\t1999 200 KB\tSkin'],
        titles: ['SBX-JK v3.1', 'SBX-JK v3.0', 'Kyle Skin'],
        saved: [false, false, false], shots: [2, 2, 1],
        sel: 0, changed: 0, busy: false, job: '', done: false, result: '', path: 'netmods/0123456789abcdef', removable: false,
        doneIn: -1, q: null, mask: -1, sort: 0, lastShot: null, lastPreview: null, nextShots: 0, pages: 0,
        sorts: ['Most downloaded', 'Name', 'Newest first', 'Oldest first', 'Top rated', 'Smallest first'],
        overview: 'Author:\tThe SBX Team\nKind:\tGameplay\n\nWhen you host with it, players who join get it from you.',
        changes: 'What Get Mod adds to the game, by file name.\n\n' +
                 "Replaces:\t318 of the game's own files: 14 scripts, 6 models\n" +
                 '  cog: force_blinding.cog, force_destruction.cog\n' +
                 'Adds:\t1,526 new files: 1,411 models'
    };

    function touch(bits) { M.changed |= bits; }

    Module.jkModLibrary = {
        available: function() { return M.available; },
        begin: function(game) {
            M.calls.push('begin ' + game);
            M.game = game;
            M.open = true;
            M.done = false;
            M.result = '';
            M.changed = 127;
            return true;
        },
        end: function() { M.calls.push('end'); M.open = false; },
        text: function(what, arg) {
            switch (what) {
            case 0: return M.rows.length + ' mods from Massassi.net';
            case 1: return M.rows[arg] || '';
            case 2: return M.sorts[M.sort];
            case 3: return M.sel >= 0 ? M.titles[M.sel] : '';
            case 4: return M.sel >= 0 ? M.overview : '';
            case 5: return 'A readme.';
            case 6: return '39 MB\tsbx.gob';
            case 7: return M.busy ? 'Getting ' + M.titles[M.sel] : 'Mods you get are saved in this browser.';
            case 14: return M.sel >= 0 ? M.changes : '';
            case 15: return M.sel >= 0 && M.saved[M.sel] ? 'Restart With It' : 'Get Mod';
            case 16: return M.sel >= 0 && M.saved[M.sel] ? 'Starts the game again with only this mod.' : 'Gets the mod.';
            case 17: return M.sel >= 0 ? 'Remove Mod' : '';
            case 18: return M.sel >= 0 ? 'Take ' + M.titles[M.sel] + ' (39 MB) out of this browser and Choose your mods?' : '';
            }
            return '';
        },
        number: function(what) {
            switch (what) {
            case 0: { var c = M.changed; M.changed = 0; return c; }
            case 1: return M.rows.length;
            case 2: return M.sel;
            case 3: return !M.busy && M.sel >= 0 ? 1 : 0;
            case 4: return M.busy ? 1 : 0;
            case 5:
                if (M.doneIn > 0 && --M.doneIn === 0) {
                    M.busy = false;
                    if (M.job === 'get') {
                        M.saved[M.sel] = true;
                        touch(2 | 4 | 8 | 16);
                    } else {
                        M.done = true;
                        M.result = M.path;
                    }
                }
                return M.done ? 1 : 0;
            case 6: return M.sel >= 0 ? M.shots[M.sel] : 0;
            case 7: return 0;
            case 9: return M.removable && !M.busy && M.sel >= 0 && M.saved[M.sel] ? 1 : 0;
            }
            return 0;
        },
        query: function(q, mask, sort) {
            M.calls.push('query ' + JSON.stringify(q) + ' ' + mask + ' ' + sort);
            M.q = q;
            M.mask = mask;
            M.sort = sort;
            touch(2);
        },
        select: function(i) {
            M.calls.push('select ' + i);
            if (M.busy || i === M.sel || i < 0 || i >= M.rows.length)
                return;
            M.sel = i;
            touch(4 | 8 | 16);
        },
        use: function() {
            M.calls.push('use');
            if (M.busy || M.sel < 0)
                return false;
            M.busy = true;
            M.job = M.saved[M.sel] ? 'restart' : 'get';
            M.doneIn = 3;
            touch(8 | 16);
            return true;
        },
        cancel: function() {
            M.calls.push('cancel');
            if (!M.busy)
                return false;
            M.busy = false;
            M.doneIn = -1;
            touch(8 | 16);
            return true;
        },
        // Taken out at once.
        remove: function() {
            M.calls.push('remove');
            if (!M.removable || M.busy || M.sel < 0 || !M.saved[M.sel])
                return false;
            M.saved[M.sel] = false;
            touch(2 | 4 | 8 | 16);
            return true;
        },
        page: function() { M.pages++; },
        shot: function(on, x, y, w, h) { M.lastShot = [on, x, y, w, h]; },
        nextShot: function() { M.nextShots++; },
        preview: function(on, x, y, w, h) { M.lastPreview = [on, x, y, w, h]; },
        view: function() { M.calls.push('view'); },
        viewCommand: function(cmd) { M.calls.push('viewCommand ' + cmd); },
        take: function() { var r = M.result; M.result = ''; return r; },
        _M: M
    };
})();
