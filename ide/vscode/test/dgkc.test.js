'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const dgkc = require('../src/dgkc');
const help = require('../src/help');

const root = path.resolve(__dirname, '..', '..', '..');

test('dgkc messages are read', () => {
    const out = [
        'C:\\games\\main.dba(12,5): error: unknown command FOO',
        '/home/me/inc/x.dba(3,1): warning: CALL DLL is not in DarkGameKit',
        'dgkc: 1 error',
    ].join('\r\n');
    assert.deepStrictEqual(dgkc.parseMessages(out), [
        { file: 'C:\\games\\main.dba', line: 12, column: 5, severity: 'error', message: 'unknown command FOO' },
        { file: '/home/me/inc/x.dba', line: 3, column: 1, severity: 'warning', message: 'CALL DLL is not in DarkGameKit' },
    ]);
});

test('the checkout is found above a folder', () => {
    assert.strictEqual(dgkc.checkoutAbove(path.join(root, 'ide', 'vscode', 'src')), root);
    assert.strictEqual(dgkc.findCheckout('', [__dirname]), root);
});

test('arguments for check, build and run', () => {
    const o = { checkout: 'C:/dgk', buildDirectory: 'C:/b', debug: true };
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'check', o), ['a.dba', '--check', '--dgk', 'C:/dgk']);
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'run', o), ['a.dba', '--run', '--debug', '--dgk', 'C:/dgk', '--build-dir', 'C:/b']);
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'build', {}), ['a.dba', '--build']);
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'build', { debugger: true }), ['a.dba', '--build', '--debugger']);
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'check', { debugger: true }), ['a.dba', '--check']);
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'check', { unsaved: [{ file: 'b.dba', content: 't/1.dba' }] }),
        ['a.dba', '--check', '--unsaved', 'b.dba', 't/1.dba']);
    // an export is always the release build, without the debugger's hooks
    assert.deepStrictEqual(dgkc.argumentsFor('a.dba', 'export', { ...o, debugger: true, exportDirectory: 'C:/out' }),
        ['a.dba', '--export', 'C:/out', '--dgk', 'C:/dgk', '--build-dir', 'C:/b']);
});

test('a file builds as part of its project', () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'dgkc-ide-'));
    try {
        for (const f of ['game.dba', 'util.dba', 'alone.dba', 'own.dba'])
            fs.writeFileSync(path.join(dir, f), 'print 1\n');
        fs.writeFileSync(path.join(dir, 'game.dbpro'), '; project\r\nmain=game.dba\r\ninclude1=util.dba\r\napp title=Game\r\n');
        fs.writeFileSync(path.join(dir, 'own.dba.dbpro'), 'main=own.dba\n');
        const project = dgkc.readProject(path.join(dir, 'game.dbpro'));
        assert.ok(dgkc.samePath(project.main, path.join(dir, 'game.dba')));
        assert.strictEqual(project.includes.length, 1);
        assert.strictEqual(project.settings['app title'], 'Game');
        assert.strictEqual(dgkc.targetFor(path.join(dir, 'util.dba')), path.join(dir, 'game.dbpro'));
        assert.strictEqual(dgkc.targetFor(path.join(dir, 'game.dba')), path.join(dir, 'game.dbpro'));
        assert.strictEqual(dgkc.targetFor(path.join(dir, 'alone.dba')), path.join(dir, 'alone.dba'));
        // name.dba.dbpro belongs to name.dba: dgkc reads it itself
        assert.strictEqual(dgkc.targetFor(path.join(dir, 'own.dba')), path.join(dir, 'own.dba'));
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
});

test('help pages are rewritten for the webview', () => {
    const page = path.join(root, 'docs', 'DBPro', 'commands', 'text', 'TEXT.htm');
    const html = fs.readFileSync(page, 'latin1');
    const out = help.rewritePage(html, page, p => 'res:' + p.replace(/\\/g, '/'), 'csp');
    assert.match(out, /background="res:[^"]*\/docs\/DBPro\/gfx\/dbpro_bg\.jpg"/);
    assert.match(out, /href="#" data-target="..\\..\\main.htm"/);
    assert.match(out, /Content-Security-Policy/);
    const link = help.resolveLink('..\\..\\main.htm', page);
    assert.strictEqual(link.kind, 'page');
    assert.strictEqual(link.target, path.join(root, 'docs', 'DBPro', 'main.htm'));
    assert.strictEqual(help.resolveLink('http://example.com', page).kind, 'web');
    assert.strictEqual(help.resolveLink('#top', page).kind, 'none');
});
