// DarkBASIC Professional for VS Code: DarkGameKit's IDE. The editor features come from
// language.js, compiling and running from dgkc (dgkc.js), the help from docs/DBPro (help.js).
'use strict';
const vscode = require('vscode');
const fs = require('fs');
const os = require('os');
const crypto = require('crypto');
const path = require('path');
const language = require('./language');
const dgkc = require('./dgkc');
const { HelpPanel } = require('./help');
const { DebugSession } = require('./debugAdapter');
const project = require('./project');
const { ProjectEditorProvider, VIEW_TYPE: PROJECT_VIEW } = require('./projectEditor');

const LANGUAGE = 'darkbasic';
const selector = [{ language: LANGUAGE }];

let index;
let output;
let diagnostics;
let help;
let status;
let warnedMissingDgkc = false;
const reported = new Map(); // build target -> files that got diagnostics from it
const checking = new Map(); // build target -> pending check timer
let runExecution = null;

// ------------------------------------------------------------------------------------------
// settings and tools
// ------------------------------------------------------------------------------------------
function settings() {
    const c = vscode.workspace.getConfiguration('darkbasic');
    return {
        dgkc: c.get('dgkc') || '',
        checkout: c.get('darkGameKit') || '',
        buildDirectory: c.get('buildDirectory') || '',
        debug: !!c.get('debugBuild'),
        checkOnSave: c.get('checkOnSave') !== false,
        checkWhileTyping: c.get('checkWhileTyping') !== false,
    };
}

function checkout() {
    const s = settings();
    const folders = (vscode.workspace.workspaceFolders || []).map(f => f.uri.fsPath);
    if (s.dgkc && path.isAbsolute(s.dgkc))
        folders.push(path.dirname(s.dgkc));
    folders.push(__dirname);
    const installed = installedCheckout();
    if (installed)
        folders.push(installed);
    return dgkc.findCheckout(s.checkout, folders);
}

/** The checkout that install.ps1 recorded in an installed copy of the extension. */
function installedCheckout() {
    try {
        return fs.readFileSync(path.join(__dirname, '..', 'dgk-checkout.txt'), 'utf8').trim();
    } catch {
        return '';
    }
}

function tool() {
    const s = settings();
    const root = checkout();
    return { dgkc: dgkc.findDgkc(s.dgkc, root), options: { checkout: root, buildDirectory: s.buildDirectory, debug: s.debug } };
}

function isBasicFile(document) {
    return document && (document.languageId === LANGUAGE || /\.dbpro$/i.test(document.fileName)) && document.uri.scheme === 'file';
}

// ------------------------------------------------------------------------------------------
// checking: dgkc --check, its messages as diagnostics
// ------------------------------------------------------------------------------------------
function rangeAt(document, line, column) {
    const l = Math.min(Math.max(line - 1, 0), document.lineCount - 1);
    const text = document.lineAt(l).text;
    const c = Math.min(Math.max(column - 1, 0), text.length);
    const word = /^#?[A-Za-z_]\w*[$#]?|^"[^"]*"?|^\S/.exec(text.slice(c));
    return new vscode.Range(l, c, l, c + (word ? word[0].length : 0));
}

/**
 * The unsaved text of the open DarkBASIC files, written to temporary files for dgkc --unsaved:
 * [{ file, content }].
 */
function unsavedFiles() {
    const dir = path.join(os.tmpdir(), `dgkc-unsaved-${process.pid}`);
    const result = [];
    for (const document of vscode.workspace.textDocuments) {
        if (!document.isDirty || document.languageId !== LANGUAGE || document.uri.scheme !== 'file')
            continue;
        fs.mkdirSync(dir, { recursive: true });
        const name = crypto.createHash('sha1').update(document.fileName.toLowerCase()).digest('hex').slice(0, 16);
        const content = path.join(dir, `${name}.dba`);
        // dgkc reads programs as Windows-1252 / Latin-1 bytes
        fs.writeFileSync(content, Buffer.from(document.getText(), 'latin1'));
        result.push({ file: document.fileName, content });
    }
    return result;
}

const checkGeneration = new Map(); // build target -> number of the newest check

async function runCheck(target, withUnsaved = false) {
    const { dgkc: d, options } = tool();
    const generation = (checkGeneration.get(target) || 0) + 1;
    checkGeneration.set(target, generation);
    status.text = '$(sync~spin) DarkBASIC';
    status.show();
    const result = await dgkc.check(d, target, Object.assign({}, options, { unsaved: withUnsaved ? unsavedFiles() : [] }));
    status.hide();
    if (checkGeneration.get(target) !== generation)
        return result; // a newer check runs: its messages count
    if (result.spawnError) {
        if (!warnedMissingDgkc) {
            warnedMissingDgkc = true;
            vscode.window.showWarningMessage(
                'dgkc, the DarkBASIC compiler, was not found. Build it (dotnet build compiler/DarkBasicCompiler in the DarkGameKit checkout) or set darkbasic.dgkc.',
                'Open Settings').then(choice => {
                if (choice)
                    vscode.commands.executeCommand('workbench.action.openSettings', 'darkbasic');
            });
        }
        return null;
    }
    // replace what the last check of this target reported
    for (const file of reported.get(target) || [])
        diagnostics.delete(vscode.Uri.file(file));
    const byFile = new Map();
    for (const m of result.messages) {
        const file = path.resolve(path.dirname(target), m.file);
        if (!byFile.has(file))
            byFile.set(file, []);
        byFile.get(file).push(m);
    }
    for (const [file, messages] of byFile) {
        const uri = vscode.Uri.file(file);
        let document = vscode.workspace.textDocuments.find(d => dgkc.samePath(d.fileName, file));
        if (!document) {
            try {
                document = await vscode.workspace.openTextDocument(uri);
            } catch {
                document = null;
            }
        }
        diagnostics.set(uri, messages.map(m => {
            const range = document ? rangeAt(document, m.line, m.column) : new vscode.Range(m.line - 1, m.column - 1, m.line - 1, m.column - 1);
            const d = new vscode.Diagnostic(range, m.message,
                m.severity === 'error' ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning);
            d.source = 'dgkc';
            return d;
        }));
    }
    reported.set(target, [...byFile.keys()]);
    const unplaced = result.output.split(/\r?\n/).filter(l => l.trim() !== '' && !dgkc.parseMessages(l).length);
    if (result.code !== 0 && unplaced.length > 0)
        output.appendLine(unplaced.join('\n'));
    return result;
}

function scheduleCheck(document, typing = false) {
    const s = settings();
    if (!isBasicFile(document) || !(typing ? s.checkWhileTyping : s.checkOnSave))
        return;
    const target = dgkc.targetFor(document.fileName);
    clearTimeout(checking.get(target));
    checking.set(target, setTimeout(() => {
        checking.delete(target);
        runCheck(target, true);
    }, typing ? 600 : 300));
}

// ------------------------------------------------------------------------------------------
// build and run
// ------------------------------------------------------------------------------------------
function activeTarget() {
    const editor = vscode.window.activeTextEditor;
    if (editor && isBasicFile(editor.document))
        return { target: dgkc.targetFor(editor.document.fileName), document: editor.document };
    // the project settings form
    const tab = vscode.window.tabGroups.activeTabGroup.activeTab;
    if (tab && tab.input instanceof vscode.TabInputCustom && tab.input.viewType === PROJECT_VIEW)
        return { target: tab.input.uri.fsPath, document: { uri: tab.input.uri, fileName: tab.input.uri.fsPath } };
    vscode.window.showInformationMessage('Open a DarkBASIC program (.dba or .dbpro) first.');
    return null;
}

/** Saves the open files (like DBPro's IDE) and checks the program: true if it has no errors. */
async function saveAndCheck(target, what) {
    await vscode.workspace.saveAll(false);
    const result = await runCheck(target);
    if (!result)
        return false;
    if (result.messages.some(m => m.severity === 'error') || (result.code !== 0 && result.messages.length === 0)) {
        if (result.messages.length === 0)
            output.show(true);
        else
            vscode.commands.executeCommand('workbench.actions.view.problems');
        vscode.window.showErrorMessage(`${path.basename(target)} has errors; it was not ${what}.`);
        return false;
    }
    return true;
}

/** Runs the active program in the debugger (or, with noDebug, without it). */
function startProgram(noDebug) {
    const active = activeTarget();
    if (!active)
        return;
    const folder = vscode.workspace.getWorkspaceFolder(active.document.uri);
    return vscode.debug.startDebugging(folder, {
        type: 'darkbasic', request: 'launch', name: `DarkBASIC: ${path.basename(active.target)}`,
        program: active.document.fileName,
    }, { noDebug });
}

async function buildOrRun(mode) {
    const active = activeTarget();
    if (!active)
        return;
    if (!(await saveAndCheck(active.target, mode === 'run' ? 'run' : 'built')))
        return;
    await startTask(active, mode, {});
}

/** Runs dgkc as a task in the terminal panel; resolves to the task's execution. */
async function startTask(active, mode, extra) {
    if (runExecution) {
        runExecution.terminate();
        runExecution = null;
    }
    const { dgkc: d, options } = tool();
    const args = [...d.args, ...dgkc.argumentsFor(active.target, mode, { ...options, ...extra })];
    const folder = vscode.workspace.getWorkspaceFolder(active.document.uri);
    const names = { build: 'Build', run: 'Run', export: 'Export' };
    const task = new vscode.Task(
        { type: 'darkbasic', mode, file: active.target, ...extra },
        folder || vscode.TaskScope.Workspace,
        `${names[mode]} ${path.basename(active.target)}`,
        'DarkBASIC',
        new vscode.ProcessExecution(d.command, args, { cwd: path.dirname(active.target) }),
        []);
    task.presentationOptions = { reveal: vscode.TaskRevealKind.Always, clear: true, panel: vscode.TaskPanelKind.Shared };
    task.group = vscode.TaskGroup.Build;
    runExecution = await vscode.tasks.executeTask(task);
    return runExecution;
}

/**
 * Opens the project settings form: of the .dbpro being edited, or of the program's project; a
 * program without one gets a new project file (name.dbpro) first.
 */
async function projectSettings() {
    const active = activeTarget();
    if (!active)
        return;
    let file = active.target;
    if (!/\.dbpro$/i.test(file)) {
        const program = active.document.fileName;
        // the DBPro editor's project next to a program: name.dba.dbpro
        file = fs.existsSync(program + '.dbpro') ? program + '.dbpro' : program.replace(/\.dba$/i, '') + '.dbpro';
        if (fs.existsSync(file) && !dgkc.samePath(file, program + '.dbpro') && dgkc.targetFor(program) !== file)
            return vscode.window.showErrorMessage(`${path.basename(file)} exists but is not the project of ${path.basename(program)}.`);
        if (!fs.existsSync(file)) {
            const create = await vscode.window.showInformationMessage(
                `${path.basename(program)} has no project file. Create ${path.basename(file)}?`, { modal: true }, 'Create');
            if (create !== 'Create')
                return;
            const title = path.basename(program).replace(/\.dba$/i, '');
            fs.writeFileSync(file, project.newProject(path.basename(program), title), 'latin1');
        }
    }
    return vscode.commands.executeCommand('vscode.openWith', vscode.Uri.file(file), PROJECT_VIEW);
}

/**
 * DBPro's "Build Final": builds the release and puts it into a folder with its media and
 * runtime libraries. folder: where to (the tests pass it); otherwise the user picks one.
 */
async function exportProgram(context, folder) {
    const active = activeTarget();
    if (!active)
        return;
    const key = `export:${active.target}`;
    if (typeof folder !== 'string') {
        const last = context.workspaceState.get(key);
        const picked = await vscode.window.showOpenDialog({
            canSelectFiles: false, canSelectFolders: true, canSelectMany: false,
            openLabel: 'Export Here', title: `Export ${path.basename(active.target)} to a folder`,
            defaultUri: vscode.Uri.file(last || path.dirname(active.target)),
        });
        if (!picked || picked.length === 0)
            return;
        folder = picked[0].fsPath;
    }
    await context.workspaceState.update(key, folder);
    if (!(await saveAndCheck(active.target, 'exported')))
        return;
    const ended = new Promise(resolve => {
        const sub = vscode.tasks.onDidEndTaskProcess(e => {
            const d = e.execution.task.definition;
            if (d.type === 'darkbasic' && d.mode === 'export' && d.file === active.target) {
                sub.dispose();
                resolve(e.exitCode);
            }
        });
    });
    await startTask(active, 'export', { exportDirectory: folder });
    const code = await ended;
    const name = path.basename(active.target);
    if (code === 0)
        vscode.window.showInformationMessage(`${name} was exported to ${folder}.`, 'Open Folder').then(choice => {
            if (choice)
                vscode.env.openExternal(vscode.Uri.file(folder));
        });
    else if (code !== undefined)
        vscode.window.showErrorMessage(`The export of ${name} failed; see the terminal.`);
    return code;
}

// ------------------------------------------------------------------------------------------
// symbols of a program: the document and the files it includes
// ------------------------------------------------------------------------------------------
function textOf(file) {
    const open = vscode.workspace.textDocuments.find(d => dgkc.samePath(d.fileName, file));
    if (open)
        return open.getText();
    try {
        return fs.readFileSync(file, 'latin1');
    } catch {
        return null;
    }
}

/** The scans of a file, the files it includes and the other files of its project. */
function programScans(document) {
    const files = [document.fileName];
    const target = dgkc.targetFor(document.fileName);
    if (/\.dbpro$/i.test(target)) {
        const project = dgkc.readProject(target);
        for (const f of [project.main, ...project.includes])
            if (f && !files.some(x => dgkc.samePath(x, f)))
                files.push(f);
    }
    const scans = [];
    for (let i = 0; i < files.length && i < 64; i++) {
        const text = i === 0 ? document.getText() : textOf(files[i]);
        if (text === null)
            continue;
        const s = language.scan(text);
        scans.push({ file: files[i], scan: s });
        for (const inc of s.includes) {
            const f = path.resolve(path.dirname(files[i]), inc.file);
            if (!files.some(x => dgkc.samePath(x, f)))
                files.push(f);
        }
    }
    return scans;
}

function* declarations(scans) {
    for (const { file, scan } of scans) {
        for (const f of scan.functions)
            yield { file, kind: 'function', name: f.name, item: f };
        for (const t of scan.types)
            yield { file, kind: 'type', name: t.name, item: t };
        for (const l of scan.labels)
            yield { file, kind: 'label', name: l.name, item: l };
        for (const c of scan.constants)
            yield { file, kind: 'constant', name: c.name, item: c };
        for (const a of scan.arrays)
            yield { file, kind: 'array', name: a.name, item: a };
        for (const g of scan.globals)
            yield { file, kind: 'global', name: g.name, item: g };
    }
}

function functionSignature(f) {
    return `function ${f.name}(${f.params.join(', ')})${f.returns ? ` → ${f.returns}` : ''}`;
}

// ------------------------------------------------------------------------------------------
// providers
// ------------------------------------------------------------------------------------------
function maskedLine(document, line) {
    // mask with the lines above, so REMSTART blocks count
    const from = Math.max(0, line - 200);
    const text = document.getText(new vscode.Range(from, 0, line, document.lineAt(line).text.length));
    const masked = language.maskLines(text).code;
    return masked[masked.length - 1] || '';
}

function commandMarkdown(command) {
    const md = new vscode.MarkdownString();
    md.appendCodeblock(language.syntaxLines(command).join('\n'), LANGUAGE);
    if (command.summary)
        md.appendMarkdown(`${command.summary}\n\n`);
    if (command.params && command.params.length > 0)
        md.appendMarkdown(command.params.map(p => `- **${p.name}** *${p.type}*${p.doc ? ` — ${p.doc}` : ''}`).join('\n') + '\n\n');
    if (command.help) {
        const args = encodeURIComponent(JSON.stringify([command.name]));
        md.appendMarkdown(`[Help](command:darkbasic.help?${args}) · ${command.category}`);
        md.isTrusted = { enabledCommands: ['darkbasic.help'] };
    } else
        md.appendMarkdown(command.category);
    return md;
}

const hoverProvider = {
    provideHover(document, position) {
        const code = maskedLine(document, position.line);
        const hit = language.commandAt(code, position.character, index);
        if (hit && !language.keywords.has(hit.command.name))
            return new vscode.Hover(commandMarkdown(hit.command), new vscode.Range(position.line, hit.start, position.line, hit.end));
        const word = language.wordAt(code, position.character);
        if (!word)
            return null;
        for (const d of declarations(programScans(document))) {
            if (d.name.toUpperCase() !== word.name)
                continue;
            const md = new vscode.MarkdownString();
            if (d.kind === 'function')
                md.appendCodeblock(functionSignature(d.item), LANGUAGE);
            else if (d.kind === 'constant')
                md.appendCodeblock(`#constant ${d.name} ${d.item.value}`, LANGUAGE);
            else if (d.kind === 'type')
                md.appendCodeblock([`type ${d.name}`, ...d.item.fields.map(f => `  ${f.name}${f.type ? ' as ' + f.type : ''}`), 'endtype'].join('\n'), LANGUAGE);
            else if (d.kind === 'array')
                md.appendCodeblock(`${d.item.scope === 'local' ? 'local ' : ''}dim ${d.name}(${d.item.sizes})${d.item.type ? ' as ' + d.item.type : ''}`, LANGUAGE);
            else if (d.kind === 'global')
                md.appendCodeblock(`global ${d.name}${d.item.type ? ' as ' + d.item.type : ''}`, LANGUAGE);
            else
                md.appendMarkdown(`label **${d.name}**`);
            if (!dgkc.samePath(d.file, document.fileName))
                md.appendMarkdown(`\n\n${path.basename(d.file)}`);
            return new vscode.Hover(md, new vscode.Range(position.line, word.start, position.line, word.end));
        }
        return null;
    },
};

const completionProvider = {
    provideCompletionItems(document, position) {
        const code = maskedLine(document, position.line);
        const before = code.slice(0, position.character);
        if (/"[^"]*$/.test(before.replace(/"[^"]*"/g, '')))
            return [];
        const prefix = language.completionPrefix(before, index);
        const range = new vscode.Range(position.line, prefix.start, position.line, position.character);
        const items = [];
        for (const c of index.commands) {
            if (c.name.startsWith('#'))
                continue;
            const label = language.displayName(c.name);
            const item = new vscode.CompletionItem(label,
                c.keyword ? vscode.CompletionItemKind.Keyword : c.rows.some(r => r.returns) ? vscode.CompletionItemKind.Function : vscode.CompletionItemKind.Method);
            item.range = range;
            item.filterText = label;
            item.detail = language.syntaxLines(c)[0];
            if (c.summary)
                item.documentation = new vscode.MarkdownString(c.summary);
            const value = c.rows.find(r => r.returns);
            const statement = c.rows.find(r => !r.returns);
            if (value && !statement) {
                item.insertText = new vscode.SnippetString(`${label}(${value.params.length > 0 ? '$1' : ''})$0`);
                if (value.params.length > 0)
                    item.command = { command: 'editor.action.triggerParameterHints', title: '' };
            } else if (!c.keyword && statement && statement.params.length > 0) {
                item.insertText = `${label} `;
                item.command = { command: 'editor.action.triggerParameterHints', title: '' };
            }
            items.push(item);
        }
        for (const k of ['IF', 'THEN', 'ELSE', 'ENDIF', 'FOR', 'TO', 'STEP', 'NEXT', 'WHILE', 'ENDWHILE', 'REPEAT', 'UNTIL',
            'DO', 'LOOP', 'EXIT', 'SELECT', 'CASE', 'CASE DEFAULT', 'ENDCASE', 'ENDSELECT', 'GOTO', 'GOSUB', 'RETURN', 'END',
            'FUNCTION', 'ENDFUNCTION', 'EXITFUNCTION', 'DIM', 'UNDIM', 'GLOBAL', 'LOCAL', 'TYPE', 'ENDTYPE', 'AS',
            'INTEGER', 'FLOAT', 'STRING', 'DWORD', 'BOOLEAN', 'BYTE', 'WORD', 'DOUBLE INTEGER', 'DOUBLE FLOAT',
            'AND', 'OR', 'NOT', 'XOR', 'MOD', 'RESTORE', '#INCLUDE', '#CONSTANT']) {
            if (index.get(k) && index.get(k).keyword)
                continue; // already listed from the command table
            const item = new vscode.CompletionItem(k.toLowerCase(), vscode.CompletionItemKind.Keyword);
            item.range = range;
            items.push(item);
        }
        const kinds = {
            function: vscode.CompletionItemKind.Function, type: vscode.CompletionItemKind.Struct,
            label: vscode.CompletionItemKind.Reference, constant: vscode.CompletionItemKind.Constant,
            array: vscode.CompletionItemKind.Variable, global: vscode.CompletionItemKind.Variable,
        };
        const seen = new Set();
        for (const d of declarations(programScans(document))) {
            const key = `${d.kind}:${d.name.toUpperCase()}`;
            if (seen.has(key))
                continue;
            seen.add(key);
            const item = new vscode.CompletionItem(d.name, kinds[d.kind]);
            item.range = range;
            item.sortText = `0${d.name}`;
            if (d.kind === 'function') {
                item.detail = functionSignature(d.item);
                item.insertText = new vscode.SnippetString(`${d.name}(${d.item.params.length > 0 ? '$1' : ''})$0`);
                if (d.item.params.length > 0)
                    item.command = { command: 'editor.action.triggerParameterHints', title: '' };
            } else
                item.detail = d.kind;
            items.push(item);
        }
        return items;
    },
};

const signatureProvider = {
    provideSignatureHelp(document, position) {
        const code = maskedLine(document, position.line).slice(0, position.character);
        const call = language.callContext(code, index);
        if (!call)
            return null;
        const help = new vscode.SignatureHelp();
        if (call.command) {
            const c = call.command;
            const docs = new Map((c.params || []).map(p => [p.name.toUpperCase(), p]));
            for (const row of c.rows) {
                const name = language.displayName(c.name);
                const head = row.returns ? `${name}(` : `${name} `;
                const label = head + row.params.join(', ') + (row.returns ? ')' : '');
                const sig = new vscode.SignatureInformation(label, c.summary);
                let at = head.length;
                sig.parameters = row.params.map(p => {
                    const range = [at, at + p.length];
                    at += p.length + 2;
                    const doc = docs.get(p.toUpperCase());
                    return new vscode.ParameterInformation(range, doc ? `${doc.type}${doc.doc ? ' — ' + doc.doc : ''}` : undefined);
                });
                help.signatures.push(sig);
            }
            // the first form with enough parameters (the forms are listed shortest first)
            const order = help.signatures.map((s, i) => i).sort((a, b) => c.rows[a].params.length - c.rows[b].params.length);
            const fit = order.find(i => c.rows[i].params.length > call.parameter);
            help.activeSignature = fit !== undefined ? fit : order[order.length - 1] || 0;
        } else {
            const d = [...declarations(programScans(document))].find(x => x.kind === 'function' && x.name.toUpperCase() === call.name.toUpperCase());
            if (!d)
                return null;
            const head = `${d.item.name}(`;
            const sig = new vscode.SignatureInformation(`${head}${d.item.params.join(', ')})`);
            let at = head.length;
            sig.parameters = d.item.params.map(p => {
                const range = [at, at + p.length];
                at += p.length + 2;
                return new vscode.ParameterInformation(range);
            });
            help.signatures.push(sig);
            help.activeSignature = 0;
        }
        help.activeParameter = call.parameter;
        return help.signatures.length > 0 ? help : null;
    },
};

function lineRange(document, line, character, name) {
    const text = document.lineAt(Math.min(line, document.lineCount - 1)).text;
    const start = Math.min(character, text.length);
    return new vscode.Range(line, start, line, Math.min(start + name.length, text.length));
}

const symbolProvider = {
    provideDocumentSymbols(document) {
        const s = language.scan(document.getText());
        const symbols = [];
        const add = (name, detail, kind, line, endLine, character) => {
            const full = new vscode.Range(line, 0, endLine, document.lineAt(Math.min(endLine, document.lineCount - 1)).text.length);
            const sym = new vscode.DocumentSymbol(name, detail, kind, full, lineRange(document, line, character, name));
            symbols.push(sym);
            return sym;
        };
        for (const f of s.functions)
            add(f.name, `(${f.params.join(', ')})`, vscode.SymbolKind.Function, f.line, f.endLine, f.character);
        for (const t of s.types) {
            const sym = add(t.name, 'type', vscode.SymbolKind.Struct, t.line, t.endLine, t.character);
            symbols.pop();
            for (const f of t.fields)
                sym.children.push(new vscode.DocumentSymbol(f.name, f.type || '', vscode.SymbolKind.Field,
                    lineRange(document, f.line, f.character, f.name), lineRange(document, f.line, f.character, f.name)));
            symbols.push(sym);
        }
        for (const l of s.labels)
            add(l.name, 'label', vscode.SymbolKind.Key, l.line, l.line, l.character);
        for (const c of s.constants)
            add(c.name, c.value, vscode.SymbolKind.Constant, c.line, c.line, c.character);
        for (const a of s.arrays)
            add(a.name, `(${a.sizes})${a.type ? ' as ' + a.type : ''}`, vscode.SymbolKind.Array, a.line, a.line, a.character);
        for (const g of s.globals)
            add(g.name, g.type || 'global', vscode.SymbolKind.Variable, g.line, g.line, g.character);
        symbols.sort((a, b) => a.range.start.line - b.range.start.line);
        return symbols;
    },
};

const foldingProvider = {
    provideFoldingRanges(document) {
        return language.scan(document.getText()).folds.map(f => new vscode.FoldingRange(f.start, f.end,
            f.kind === 'comment' ? vscode.FoldingRangeKind.Comment : f.kind === 'region' ? vscode.FoldingRangeKind.Region : undefined));
    },
};

const definitionProvider = {
    provideDefinition(document, position) {
        const code = maskedLine(document, position.line);
        const word = language.wordAt(code, position.character);
        if (!word)
            return null;
        const result = [];
        for (const d of declarations(programScans(document)))
            if (d.name.toUpperCase() === word.name)
                result.push(new vscode.Location(vscode.Uri.file(d.file), new vscode.Position(d.item.line, d.item.character || 0)));
        return result;
    },
};

// ------------------------------------------------------------------------------------------
// help
// ------------------------------------------------------------------------------------------
function showHelp(name) {
    const root = checkout();
    if (!root) {
        vscode.window.showWarningMessage('The DarkBASIC help comes with DarkGameKit: set darkbasic.darkGameKit to your DarkGameKit checkout.');
        return;
    }
    const helpRoot = path.join(root, 'docs', 'DBPro');
    let command = typeof name === 'string' ? index.get(name) : null;
    if (!command) {
        const editor = vscode.window.activeTextEditor;
        if (editor && editor.document.languageId === LANGUAGE) {
            const pos = editor.selection.active;
            const hit = language.commandAt(maskedLine(editor.document, pos.line), pos.character, index);
            command = hit ? hit.command : null;
        }
    }
    const page = command && command.help ? path.join(helpRoot, command.help) : path.join(helpRoot, 'main.htm');
    help.show(helpRoot, page);
}

// ------------------------------------------------------------------------------------------
// debugging
// ------------------------------------------------------------------------------------------

/** The debug adapter, inside the extension: a DebugSession that VS Code talks to directly. */
class InlineAdapter {
    constructor() {
        this.emitter = new vscode.EventEmitter();
        this.onDidSendMessage = this.emitter.event;
        this.session = new DebugSession(message => this.emitter.fire(message), {
            check: target => saveAndCheck(target, 'run'),
            build: (target, debugging, log) => {
                const { dgkc: d, options } = tool();
                return dgkc.build(d, target, Object.assign({}, options, { debugger: debugging }), log);
            },
        });
    }

    handleMessage(message) {
        this.session.handle(message);
    }

    dispose() {
        this.session.dispose();
        this.emitter.dispose();
    }
}

const debugConfigurations = {
    provideDebugConfigurations() {
        return [{ type: 'darkbasic', request: 'launch', name: 'DarkBASIC: Run Program', program: '${file}' }];
    },
    resolveDebugConfiguration(folder, config) {
        // F5 without a launch.json: the program in the active editor
        if (!config.type && !config.request && !config.name) {
            const editor = vscode.window.activeTextEditor;
            if (editor && isBasicFile(editor.document)) {
                config.type = 'darkbasic';
                config.request = 'launch';
                config.name = `DarkBASIC: ${path.basename(editor.document.fileName)}`;
                config.program = editor.document.fileName;
            }
        }
        if (!config.program) {
            vscode.window.showInformationMessage('Open a DarkBASIC program (.dba or .dbpro) to run it.');
            return undefined;
        }
        return config;
    },
};

// ------------------------------------------------------------------------------------------
function activate(context) {
    index = new language.CommandIndex(require('../data/commands.json'));
    output = vscode.window.createOutputChannel('DarkBASIC');
    diagnostics = vscode.languages.createDiagnosticCollection('darkbasic');
    help = new HelpPanel(vscode);
    status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left);
    status.tooltip = 'dgkc is checking the program';

    const projectEditor = new ProjectEditorProvider(vscode, context.extensionPath);

    context.subscriptions.push(
        output, diagnostics, status,
        vscode.commands.registerCommand('darkbasic.run', () => startProgram(true)),
        vscode.commands.registerCommand('darkbasic.debug', () => startProgram(false)),
        vscode.debug.registerDebugConfigurationProvider('darkbasic', debugConfigurations),
        vscode.debug.registerDebugAdapterDescriptorFactory('darkbasic', {
            createDebugAdapterDescriptor: () => new vscode.DebugAdapterInlineImplementation(new InlineAdapter()),
        }),
        vscode.commands.registerCommand('darkbasic.build', () => buildOrRun('build')),
        vscode.commands.registerCommand('darkbasic.export', folder => exportProgram(context, folder)),
        vscode.commands.registerCommand('darkbasic.projectSettings', projectSettings),
        vscode.window.registerCustomEditorProvider(PROJECT_VIEW, projectEditor,
            { webviewOptions: { retainContextWhenHidden: true } }),
        vscode.commands.registerCommand('darkbasic.check', () => {
            const active = activeTarget();
            if (active)
                return vscode.workspace.saveAll(false).then(() => runCheck(active.target));
        }),
        vscode.commands.registerCommand('darkbasic.help', name => showHelp(name)),
        vscode.commands.registerCommand('darkbasic.helpIndex', () => showHelp('')),
        vscode.languages.registerHoverProvider(selector, hoverProvider),
        vscode.languages.registerCompletionItemProvider(selector, completionProvider),
        vscode.languages.registerSignatureHelpProvider(selector, signatureProvider, '(', ',', ' '),
        vscode.languages.registerDocumentSymbolProvider(selector, symbolProvider),
        vscode.languages.registerFoldingRangeProvider(selector, foldingProvider),
        vscode.languages.registerDefinitionProvider(selector, definitionProvider),
        vscode.workspace.onDidSaveTextDocument(scheduleCheck),
        vscode.workspace.onDidOpenTextDocument(scheduleCheck),
        vscode.workspace.onDidChangeTextDocument(e => {
            if (e.contentChanges.length > 0)
                scheduleCheck(e.document, true);
        }),
        vscode.tasks.onDidEndTask(e => {
            if (e.execution === runExecution)
                runExecution = null;
        }),
    );
    for (const document of vscode.workspace.textDocuments)
        scheduleCheck(document);
    return { index, language, dgkc, projectEditor }; // for the tests
}

function deactivate() {
    // the temporary copies of unsaved files
    try {
        fs.rmSync(path.join(os.tmpdir(), `dgkc-unsaved-${process.pid}`), { recursive: true, force: true });
    } catch {
        // in use; the system cleans its temporary folder
    }
}

module.exports = { activate, deactivate };
