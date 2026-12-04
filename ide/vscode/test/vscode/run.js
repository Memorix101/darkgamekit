// Runs the extension in VS Code with test/vscode/suite.js (a separate instance with its own
// profile). node test/vscode/run.js [--build]
//   VSCODE_EXECUTABLE  a VS Code to use (default: download one with @vscode/test-electron)
//   --build            also build a program with dgkc (needs CMake and a C++ compiler)
//   DGKC_BUILD_DIR     dgkc's build directory for that (default: dgkc's own)
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');
const { runTests } = require('@vscode/test-electron');

async function main() {
    const extensionDevelopmentPath = path.resolve(__dirname, '..', '..');
    const workspace = fs.mkdtempSync(path.join(os.tmpdir(), 'darkbasic-vscode-'));
    fs.writeFileSync(path.join(workspace, 'main.dba'), [
        'rem test program',
        '#include "util.dba"',
        'sync on',
        'position object 1, 0, 0, 0',
        'x = twice(3)',
        'print x',
        'end',
        '',
    ].join('\r\n'));
    fs.writeFileSync(path.join(workspace, 'util.dba'), [
        'function twice(a)',
        '  r = a * 2',
        'endfunction r',
        '',
    ].join('\r\n'));
    fs.writeFileSync(path.join(workspace, 'broken.dba'), 'print 1\r\nfoo bar baz(\r\n');
    fs.writeFileSync(path.join(workspace, 'tiny.dba'), 'print "hello"\r\nend\r\n');
    fs.writeFileSync(path.join(workspace, 'debug.dba'), [
        '#include "util.dba"',
        'total = 0',
        'for i = 1 to 3',
        '  total = total + twice(i)',
        'next i',
        'print total',
        'end',
        '',
    ].join('\r\n'));
    // a project with a media list, for the export
    fs.mkdirSync(path.join(workspace, 'game', 'media'), { recursive: true });
    fs.writeFileSync(path.join(workspace, 'game', 'game.dba'), 'print "game"\r\nend\r\n');
    fs.writeFileSync(path.join(workspace, 'game', 'media', 'level.txt'), 'level 1\r\n');
    fs.writeFileSync(path.join(workspace, 'game', 'media', 'notes.doc'), 'not media\r\n');
    fs.writeFileSync(path.join(workspace, 'game', 'game.dbpro'), [
        '; project',
        'main=game.dba',
        'app title=Game',
        'executable=My Game.exe',
        'media1=media\\*.txt',
        '',
    ].join('\r\n'));
    const userData = fs.mkdtempSync(path.join(os.tmpdir(), 'darkbasic-vscode-user-'));
    try {
        const code = await runTests({
            vscodeExecutablePath: process.env.VSCODE_EXECUTABLE || undefined,
            extensionDevelopmentPath,
            extensionTestsPath: path.join(__dirname, 'suite.js'),
            launchArgs: [workspace, '--disable-extensions', '--user-data-dir', userData, '--skip-welcome', '--skip-release-notes'],
            extensionTestsEnv: {
                DARKBASIC_TEST_BUILD: process.argv.includes('--build') ? '1' : '',
                DGKC_BUILD_DIR: process.env.DGKC_BUILD_DIR || '',
            },
        });
        process.exitCode = code;
    } catch (e) {
        console.error(e);
        process.exitCode = 1;
    } finally {
        fs.rmSync(workspace, { recursive: true, force: true });
        try {
            fs.rmSync(userData, { recursive: true, force: true });
        } catch {
            // VS Code may still hold a file
        }
    }
}

main();
