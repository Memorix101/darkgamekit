// Finding and calling dgkc, the DarkBASIC compiler (compiler/DarkBasicCompiler), and reading
// .dbpro projects. Plain Node, no VS Code API.
'use strict';
const fs = require('fs');
const path = require('path');
const cp = require('child_process');

const exe = process.platform === 'win32' ? 'dgkc.exe' : 'dgkc';

/** Whether a folder is a DarkGameKit checkout. */
function isCheckout(dir) {
    return !!dir && fs.existsSync(path.join(dir, 'DarkGameKit_Lib', 'DarkGameKit.h'));
}

/** The first checkout among a folder and the folders above it. */
function checkoutAbove(dir) {
    for (let d = dir ? path.resolve(dir) : null; d; ) {
        if (isCheckout(d))
            return d;
        const up = path.dirname(d);
        if (up === d)
            break;
        d = up;
    }
    return null;
}

/**
 * The DarkGameKit checkout: the setting, DGK_ROOT, or a checkout above one of the given folders
 * (the workspace folders, the extension's own folder, dgkc's folder).
 */
function findCheckout(setting, folders) {
    for (const candidate of [setting, process.env.DGK_ROOT])
        if (candidate && isCheckout(candidate))
            return path.resolve(candidate);
    for (const f of folders) {
        const found = checkoutAbove(f);
        if (found)
            return found;
    }
    return null;
}

/**
 * How to start dgkc: { command, args } with the arguments that come before dgkc's own.
 * The setting wins; then a dgkc built or published in the checkout; then dgkc on the PATH.
 */
function findDgkc(setting, checkout) {
    if (setting)
        return /\.dll$/i.test(setting) ? { command: 'dotnet', args: [setting] } : { command: setting, args: [] };
    if (checkout) {
        const bin = path.join(checkout, 'compiler', 'DarkBasicCompiler', 'bin');
        const candidates = [];
        for (const config of ['Release', 'Debug']) {
            const tfmRoot = path.join(bin, config);
            if (!fs.existsSync(tfmRoot))
                continue;
            for (const tfm of fs.readdirSync(tfmRoot)) {
                const dir = path.join(tfmRoot, tfm);
                candidates.push(path.join(dir, exe));
                if (fs.existsSync(dir) && fs.statSync(dir).isDirectory())
                    for (const rid of fs.readdirSync(dir))
                        candidates.push(path.join(dir, rid, 'publish', exe), path.join(dir, rid, exe));
            }
        }
        const existing = candidates.filter(c => fs.existsSync(c) && fs.statSync(c).isFile());
        existing.sort((a, b) => fs.statSync(b).mtimeMs - fs.statSync(a).mtimeMs); // the newest build
        if (existing.length > 0)
            return { command: existing[0], args: [] };
    }
    return { command: 'dgkc', args: [] };
}

// ------------------------------------------------------------------------------------------
// projects
// ------------------------------------------------------------------------------------------

/** A .dbpro project: its main file and includes (absolute paths) and its settings. */
function readProject(file) {
    const dir = path.dirname(file);
    const project = { file, main: null, includes: [], settings: {} };
    let text;
    try {
        text = fs.readFileSync(file, 'latin1');
    } catch {
        return project;
    }
    for (const line of text.split(/\r?\n/)) {
        const m = /^\s*([^=;]+?)\s*=\s*(.*?)\s*$/.exec(line);
        if (!m)
            continue;
        const key = m[1].toLowerCase();
        project.settings[key] = m[2];
        if (key === 'main' && m[2] !== '')
            project.main = path.resolve(dir, m[2]);
        else if (/^include\d+$/.test(key) && m[2] !== '')
            project.includes.push(path.resolve(dir, m[2]));
    }
    return project;
}

function samePath(a, b) {
    return process.platform === 'win32' || process.platform === 'darwin'
        ? path.resolve(a).toLowerCase() === path.resolve(b).toLowerCase()
        : path.resolve(a) === path.resolve(b);
}

/**
 * What dgkc builds for a file: the file itself if it is a project; the project in its folder
 * (or the folder above) that names it as main file or include; otherwise the file.
 */
function targetFor(file) {
    if (/\.dbpro$/i.test(file))
        return file;
    const dirs = [path.dirname(file), path.dirname(path.dirname(file))];
    for (const dir of dirs) {
        let entries = [];
        try {
            entries = fs.readdirSync(dir);
        } catch {
            continue;
        }
        const projects = entries.filter(e => /\.dbpro$/i.test(e)).map(e => path.join(dir, e));
        // the file's own project (name.dba.dbpro) first
        projects.sort((a, b) => Number(samePath(b, file + '.dbpro')) - Number(samePath(a, file + '.dbpro')));
        for (const p of projects) {
            const project = readProject(p);
            if ((project.main && samePath(project.main, file)) || project.includes.some(i => samePath(i, file)))
                return project.main && samePath(project.main, file) && samePath(p, file + '.dbpro') ? file : p;
        }
    }
    return file;
}

// ------------------------------------------------------------------------------------------
// output
// ------------------------------------------------------------------------------------------

/** dgkc's messages: file(line,column): error|warning: text. */
function parseMessages(output) {
    const result = [];
    for (const line of output.split(/\r?\n/)) {
        const m = /^(.*)\((\d+),(\d+)\): (error|warning): (.*)$/.exec(line.trim());
        if (m)
            result.push({ file: m[1], line: Number(m[2]), column: Number(m[3]), severity: m[4], message: m[5] });
    }
    return result;
}

/**
 * The arguments for a dgkc run. mode: 'check', 'build', 'run' or 'export' (to
 * options.exportDirectory; always the release build).
 */
function argumentsFor(target, mode, options) {
    const args = [target];
    if (mode === 'check')
        args.push('--check');
    else if (mode === 'export')
        args.push('--export', options.exportDirectory);
    else
        args.push(mode === 'run' ? '--run' : '--build');
    const builds = mode === 'build' || mode === 'run';
    if (builds && options.debug)
        args.push('--debug');
    if (builds && options.debugger)
        args.push('--debugger');
    if (options.checkout)
        args.push('--dgk', options.checkout);
    if (mode !== 'check' && options.buildDirectory)
        args.push('--build-dir', options.buildDirectory);
    if (mode === 'check')
        for (const u of options.unsaved || [])
            args.push('--unsaved', u.file, u.content); // an editor's unsaved text, in a temporary file
    return args;
}

/** Runs dgkc --check: resolves to { code, output, messages }. */
function check(dgkc, target, options) {
    return new Promise(resolve => {
        const args = [...dgkc.args, ...argumentsFor(target, 'check', options)];
        cp.execFile(dgkc.command, args, { cwd: path.dirname(target), timeout: 60000, windowsHide: true },
            (error, stdout, stderr) => {
                const output = `${stdout || ''}${stderr || ''}`;
                const code = error ? (typeof error.code === 'number' ? error.code : -1) : 0;
                resolve({ code, output, messages: parseMessages(output), spawnError: error && error.code === 'ENOENT' });
            });
    });
}

/**
 * Runs dgkc --build, passing its output to log as it comes: resolves to the executable it
 * built, or null.
 */
function build(dgkc, target, options, log) {
    return new Promise(resolve => {
        const args = [...dgkc.args, ...argumentsFor(target, 'build', options)];
        let exe = null;
        let child;
        try {
            child = cp.spawn(dgkc.command, args, { cwd: path.dirname(target), windowsHide: true });
        } catch (e) {
            log(`could not start dgkc: ${e.message}\n`);
            resolve(null);
            return;
        }
        let pending = '';
        const read = chunk => {
            const text = chunk.toString();
            log(text);
            // the executable's path, from the line "dgkc: built <path>" (which may come in pieces)
            pending = (pending + text).slice(-4096);
            const m = /dgkc: built (.+?)\r?\n/.exec(pending);
            if (m)
                exe = m[1].trim();
        };
        child.stdout.on('data', read);
        child.stderr.on('data', read);
        child.on('error', e => {
            log(`could not start dgkc (${dgkc.command}): ${e.message}\n`);
            resolve(null);
        });
        child.on('close', code => resolve(code === 0 && exe && fs.existsSync(exe) ? exe : null));
    });
}

module.exports = {
    isCheckout, checkoutAbove, findCheckout, findDgkc, readProject, targetFor, parseMessages, argumentsFor,
    check, build, samePath,
};
