'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { DebugSession, sourceBreakpoints } = require('../src/debugAdapter');

/** A debug session with a fake program (test/fixtures/fake-program.js) instead of a built one. */
function start(program) {
    const messages = [];
    const waiters = [];
    const session = new DebugSession(m => {
        messages.push(m);
        for (const w of waiters.splice(0))
            w();
    }, {
        check: async () => true,
        build: async () => ({ command: process.execPath, args: [path.join(__dirname, 'fixtures', 'fake-program.js'), program] }),
    });
    let seq = 1;
    const next = (pred, what) => new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error(`timed out waiting for ${what}`)), 10000);
        const look = () => {
            const i = messages.findIndex(pred);
            if (i >= 0) {
                clearTimeout(timer);
                resolve(messages.splice(i, 1)[0]);
            } else
                waiters.push(look);
        };
        look();
    });
    const request = async (command, args) => {
        const s = seq++;
        session.handle({ seq: s, type: 'request', command, arguments: args || {} });
        const r = await next(m => m.type === 'response' && m.request_seq === s, command);
        assert.ok(r.success, `${command}: ${r.message}`);
        return r.body;
    };
    return { session, messages, next, request };
}

function tempProgram(text) {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'dgk-debug-'));
    const file = path.join(dir, 'game.dba');
    fs.writeFileSync(file, text);
    return { dir, file };
}

test('breakpoints, stack, variables, evaluate and the end of the program', async () => {
    const { dir, file } = tempProgram('a = 1\r\nb = twice(a)\r\nprint b\r\n');
    const { next, request, messages } = start(file);
    try {
        await request('initialize');
        await next(m => m.event === 'initialized', 'initialized');
        await request('launch', { program: file });
        const bp = await request('setBreakpoints', { source: { path: file }, breakpoints: [{ line: 2 }] });
        assert.deepStrictEqual(bp.breakpoints, [{ verified: true, line: 2 }]);
        await request('configurationDone');
        const stop = await next(m => m.event === 'stopped', 'stopped');
        assert.strictEqual(stop.body.reason, 'breakpoint');
        const stack = await request('stackTrace', { threadId: 1 });
        assert.deepStrictEqual(stack.stackFrames.map(f => [f.name, f.line, f.source.path]), [['twice', 2, file], ['main program', 1, file]]);
        const scopes = await request('scopes', { frameId: 0 });
        assert.deepStrictEqual(scopes.scopes.map(s => s.name), ['Locals', 'Globals']);
        const vars = await request('variables', { variablesReference: scopes.scopes[0].variablesReference });
        assert.deepStrictEqual(vars.variables.map(v => [v.name, v.value, v.variablesReference]), [['a', '1', 0], ['p', '(point)', 3]]);
        const fields = await request('variables', { variablesReference: 3 });
        assert.deepStrictEqual(fields.variables.map(v => `${v.name}=${v.value}`), ['x=1.5']);
        assert.strictEqual((await request('evaluate', { expression: 'a', frameId: 0 })).result, '1');
        await request('continue', { threadId: 1 });
        const exited = await next(m => m.event === 'exited', 'exited');
        assert.strictEqual(exited.body.exitCode, 3);
        await next(m => m.event === 'terminated', 'terminated');
        const out = messages.filter(m => m.event === 'output' && m.body.category === 'stdout').map(m => m.body.output).join('');
        assert.match(out, /program output before/);
        assert.match(out, /done/);
    } finally {
        fs.rmSync(dir, { recursive: true, force: true });
    }
});

test('stop on entry and ! lines in the source', async () => {
    const { dir, file } = tempProgram('a = 1\r\n!b = 2\r\nprint b\r\n');
    assert.deepStrictEqual(sourceBreakpoints(file), [2]);
    const { session, next, request } = start(file);
    try {
        await request('initialize');
        await request('launch', { program: file, stopOnEntry: true });
        await request('configurationDone');
        const entry = await next(m => m.event === 'stopped', 'entry');
        assert.strictEqual(entry.body.reason, 'entry');
        await request('continue', { threadId: 1 });
        // the ! line is a breakpoint although VS Code set none
        const bang = await next(m => m.event === 'stopped', 'the ! breakpoint');
        assert.strictEqual(bang.body.reason, 'breakpoint');
        await request('terminate');
        await next(m => m.event === 'terminated', 'terminated');
    } finally {
        session.dispose();
        fs.rmSync(dir, { recursive: true, force: true });
    }
});
