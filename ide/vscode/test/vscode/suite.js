// The tests that run inside VS Code (started by run.js). The workspace holds main.dba (which
// includes util.dba), broken.dba and tiny.dba.
'use strict';
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const vscode = require('vscode');

const results = [];

async function check(name, fn) {
    try {
        await fn();
        results.push(`ok   ${name}`);
    } catch (e) {
        results.push(`FAIL ${name}: ${e && e.stack || e}`);
    }
}

function file(name) {
    return vscode.Uri.file(path.join(vscode.workspace.workspaceFolders[0].uri.fsPath, name));
}

async function open(name) {
    const document = await vscode.workspace.openTextDocument(file(name));
    await vscode.window.showTextDocument(document);
    return document;
}

function waitFor(condition, ms, what) {
    return new Promise((resolve, reject) => {
        const start = Date.now();
        const timer = setInterval(() => {
            const value = condition();
            if (value) {
                clearInterval(timer);
                resolve(value);
            } else if (Date.now() - start > ms) {
                clearInterval(timer);
                reject(new Error(`timed out waiting for ${what}`));
            }
        }, 100);
    });
}

function hoverText(hovers) {
    return hovers.flatMap(h => h.contents.map(c => typeof c === 'string' ? c : c.value)).join('\n');
}

async function run() {
    const extension = vscode.extensions.all.find(e => e.packageJSON.name === 'darkbasic');
    const main = await open('main.dba');
    await check('language and activation', async () => {
        assert.strictEqual(main.languageId, 'darkbasic');
        await extension.activate();
        assert.ok(extension.isActive);
    });
    await check('hover on a command shows its help', async () => {
        const hovers = await vscode.commands.executeCommand('vscode.executeHoverProvider', main.uri, new vscode.Position(3, 12));
        const text = hoverText(hovers);
        assert.match(text, /POSITION OBJECT Object Number, X, Y, Z/);
        assert.match(text, /place the specified 3D object/);
    });
    await check('hover on a function from an include', async () => {
        const hovers = await vscode.commands.executeCommand('vscode.executeHoverProvider', main.uri, new vscode.Position(4, 6));
        assert.match(hoverText(hovers), /function twice\(a\) → r/);
    });
    await check('completion of a multi-word command', async () => {
        const edit = new vscode.WorkspaceEdit();
        edit.insert(main.uri, new vscode.Position(7, 0), 'position obj');
        await vscode.workspace.applyEdit(edit);
        const list = await vscode.commands.executeCommand('vscode.executeCompletionItemProvider', main.uri, new vscode.Position(7, 12));
        const item = list.items.find(i => (i.label.label || i.label) === 'position object');
        assert.ok(item, 'position object is offered');
        assert.strictEqual(item.range.inserting ? item.range.inserting.start.character : item.range.start.character, 0);
        assert.ok(list.items.some(i => (i.label.label || i.label) === 'twice'), 'the user function is offered');
        await vscode.commands.executeCommand('undo');
    });
    await check('signature help of a command statement', async () => {
        const help = await vscode.commands.executeCommand('vscode.executeSignatureHelpProvider', main.uri, new vscode.Position(3, 20));
        assert.ok(help && help.signatures.length > 0);
        assert.match(help.signatures[help.activeSignature].label, /^position object Object Number, X, Y, Z/);
        assert.strictEqual(help.activeParameter, 1);
    });
    await check('outline, folding and go to definition', async () => {
        const util = await open('util.dba');
        const symbols = await vscode.commands.executeCommand('vscode.executeDocumentSymbolProvider', util.uri);
        assert.deepStrictEqual(symbols.map(s => s.name), ['twice']);
        const folds = await vscode.commands.executeCommand('vscode.executeFoldingRangeProvider', util.uri);
        assert.ok(folds.some(f => f.start === 0 && f.end === 2));
        await vscode.window.showTextDocument(main);
        const defs = await vscode.commands.executeCommand('vscode.executeDefinitionProvider', main.uri, new vscode.Position(4, 6));
        assert.strictEqual(defs.length, 1);
        assert.strictEqual(path.basename((defs[0].uri || defs[0].targetUri).fsPath), 'util.dba');
    });
    await check('dgkc reports errors as diagnostics', async () => {
        const broken = await open('broken.dba');
        await vscode.commands.executeCommand('darkbasic.check');
        const found = await waitFor(() => vscode.languages.getDiagnostics(broken.uri).length > 0 && vscode.languages.getDiagnostics(broken.uri), 30000, 'diagnostics');
        assert.strictEqual(found[0].severity, vscode.DiagnosticSeverity.Error);
        assert.strictEqual(found[0].range.start.line, 1);
        assert.strictEqual(found[0].source, 'dgkc');
    });
    await check('errors show while typing, before saving', async () => {
        const tiny = await open('tiny.dba');
        const edit = new vscode.WorkspaceEdit();
        edit.insert(tiny.uri, new vscode.Position(1, 0), 'x = (1 +\r\n');
        await vscode.workspace.applyEdit(edit);
        assert.ok(tiny.isDirty);
        const found = await waitFor(() => vscode.languages.getDiagnostics(tiny.uri).length > 0 && vscode.languages.getDiagnostics(tiny.uri), 30000, 'diagnostics of the unsaved text');
        assert.strictEqual(found[0].range.start.line, 1);
        await vscode.commands.executeCommand('undo');
        await waitFor(() => vscode.languages.getDiagnostics(tiny.uri).length === 0, 30000, 'the diagnostics to go');
        await vscode.commands.executeCommand('workbench.action.files.revert');
    });
    await check('help opens a panel', async () => {
        await vscode.window.showTextDocument(main);
        await vscode.commands.executeCommand('darkbasic.help', 'POSITION OBJECT');
        await waitFor(() => vscode.window.tabGroups.all.flatMap(g => g.tabs).some(t => /^Help: POSITION OBJECT/.test(t.label)), 10000, 'the help tab');
    });
    await check('a project opens in the settings form, whose changes edit its text', async () => {
        const uri = file('game/game.dbpro');
        const formIsActive = () => {
            const tab = vscode.window.tabGroups.activeTabGroup.activeTab;
            return tab && tab.input instanceof vscode.TabInputCustom && tab.input.viewType === 'darkbasic.projectSettings';
        };
        await vscode.commands.executeCommand('vscode.open', uri);
        await waitFor(formIsActive, 10000, 'the settings form');
        const document = await vscode.workspace.openTextDocument(uri);
        const { projectEditor } = extension.exports;
        await projectEditor.receive(document, { type: 'set', field: 'graphicsMode', value: 'desktop' }, () => {});
        await projectEditor.receive(document, { type: 'list', field: 'media', values: ['media\\*.txt', 'media\\notes.doc'] }, () => {});
        assert.match(document.getText(), /^graphics mode=desktop\r$/m);
        assert.match(document.getText(), /^media1=media\\\*\.txt\r\nmedia2=media\\notes\.doc\r$/m);
        assert.match(document.getText(), /^app title=Game\r$/m);
        assert.ok(document.isDirty);
        await vscode.commands.executeCommand('workbench.action.files.revert');
        await waitFor(() => !document.isDirty, 10000, 'the revert');
        assert.doesNotMatch(document.getText(), /graphics mode/);
        await vscode.commands.executeCommand('workbench.action.closeActiveEditor');
        // the command opens the form of a program's project
        await open('game/game.dba');
        await vscode.commands.executeCommand('darkbasic.projectSettings');
        await waitFor(formIsActive, 10000, 'the settings form from the program');
        await vscode.commands.executeCommand('workbench.action.closeActiveEditor');
    });
    if (process.env.DARKBASIC_TEST_BUILD) {
        await check('compile builds the program with dgkc', async () => {
            if (process.env.DGKC_BUILD_DIR)
                await vscode.workspace.getConfiguration('darkbasic').update('buildDirectory', process.env.DGKC_BUILD_DIR, vscode.ConfigurationTarget.Global);
            await open('tiny.dba');
            const ended = new Promise(resolve => {
                const sub = vscode.tasks.onDidEndTaskProcess(e => {
                    if (e.execution.task.definition.type === 'darkbasic') {
                        sub.dispose();
                        resolve(e.exitCode);
                    }
                });
            });
            await vscode.commands.executeCommand('darkbasic.build');
            const code = await Promise.race([ended, new Promise(r => setTimeout(() => r('timeout'), 600000))]);
            assert.strictEqual(code, 0);
        });
        await check('export puts the program and its media into a folder', async () => {
            const out = path.join(os.tmpdir(), `darkbasic-export-${process.pid}`);
            fs.rmSync(out, { recursive: true, force: true });
            try {
                await open('game/game.dba');
                const code = await vscode.commands.executeCommand('darkbasic.export', out);
                assert.strictEqual(code, 0);
                assert.ok(fs.existsSync(path.join(out, process.platform === 'win32' ? 'My Game.exe' : 'My Game')), 'the program');
                assert.ok(fs.existsSync(path.join(out, 'media', 'level.txt')), 'the media list\'s file');
                assert.ok(!fs.existsSync(path.join(out, 'media', 'notes.doc')), 'only the media list');
                if (process.platform === 'win32')
                    assert.ok(fs.readdirSync(out).some(f => /^vcruntime140.*\.dll$/i.test(f)), 'the C++ runtime');
            } finally {
                fs.rmSync(out, { recursive: true, force: true });
            }
        });
        await check('the debugger stops at a breakpoint and shows variables', async () => {
            const messages = [];
            const tracker = vscode.debug.registerDebugAdapterTrackerFactory('darkbasic', {
                createDebugAdapterTracker: () => ({ onDidSendMessage: m => messages.push(m) }),
            });
            try {
                // a breakpoint in the included file, on "r = a * 2" of twice()
                vscode.debug.addBreakpoints([new vscode.SourceBreakpoint(new vscode.Location(file('util.dba'), new vscode.Position(1, 0)))]);
                await open('debug.dba');
                const ended = new Promise(resolve => {
                    const sub = vscode.debug.onDidTerminateDebugSession(() => {
                        sub.dispose();
                        resolve(true);
                    });
                });
                await vscode.commands.executeCommand('darkbasic.debug');
                await waitFor(() => messages.some(m => m.type === 'event' && m.event === 'stopped'), 600000, 'the breakpoint');
                const session = vscode.debug.activeDebugSession;
                const stack = await session.customRequest('stackTrace', { threadId: 1 });
                assert.deepStrictEqual(stack.stackFrames.map(f => `${f.name}@${f.source.name}:${f.line}`),
                    ['twice@util.dba:2', 'main program@debug.dba:4']);
                const scopes = await session.customRequest('scopes', { frameId: 0 });
                const locals = await session.customRequest('variables', { variablesReference: scopes.scopes[0].variablesReference });
                assert.deepStrictEqual(locals.variables.map(v => `${v.name}=${v.value}`), ['a=1', 'r=0']);
                const total = await session.customRequest('evaluate', { expression: 'total', frameId: 1, context: 'hover' });
                assert.strictEqual(total.result, '0');
                vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
                await session.customRequest('continue', { threadId: 1 });
                await Promise.race([ended, new Promise((_, reject) => setTimeout(() => reject(new Error('the program did not end')), 60000))]);
                const output = messages.filter(m => m.event === 'output' && m.body.category === 'stdout').map(m => m.body.output).join('');
                assert.match(output, /^12$/m);
                assert.ok(messages.some(m => m.event === 'exited' && m.body.exitCode === 0));
            } finally {
                tracker.dispose();
            }
        });
    }
    console.log(results.join('\n'));
    const failed = results.filter(r => r.startsWith('FAIL')).length;
    console.log(`${results.length - failed} of ${results.length} passed`);
    if (failed > 0)
        throw new Error(`${failed} test(s) failed`);
}

module.exports = { run };
