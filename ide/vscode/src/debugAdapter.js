// The DarkBASIC debugger: a Debug Adapter Protocol session that builds the program with dgkc
// --debugger, runs it with DGK_DEBUGGER=1 and talks to it through its stdin and stdout (the
// protocol is described in compiler/runtime/DBProRuntime.h). Without the VS Code API: the
// extension passes in how to check and build (see extension.js).
'use strict';
const cp = require('child_process');
const fs = require('fs');
const path = require('path');
const dgkc = require('./dgkc');

const MARKER = '@@dgkdbg ';

function normalize(file) {
    const full = path.resolve(file);
    return process.platform === 'win32' || process.platform === 'darwin' ? full.toLowerCase() : full;
}

/** The lines of a file that start with ! (DBPro's breakpoints in the source), 1-based. */
function sourceBreakpoints(file) {
    try {
        return fs.readFileSync(file, 'latin1').split(/\r?\n/)
            .map((l, i) => (/^\s*!/.test(l) ? i + 1 : 0)).filter(n => n > 0);
    } catch {
        return [];
    }
}

class DebugSession {
    /**
     * send(message): delivers a DAP message to VS Code.
     * host.check(target): checks the program (and shows its errors); resolves to true if it has none.
     * host.build(target, debugger, log): builds it; resolves to the executable (or
     *   { command, args }) or null.
     */
    constructor(send, host) {
        this.sendMessage = send;
        this.host = host;
        this.seq = 1;
        this.process = null;
        this.files = null;              // the program's files, from its hello
        this.breakpoints = new Map();   // normalized path -> lines from VS Code
        this.configured = false;
        this.started = false;
        this.stopOnEntry = false;
        this.firstStop = true;
        this.frames = [];
        this.waiting = [];              // resolvers of scopes / vars / eval, in order
        this.partial = '';
        this.terminated = false;
    }

    // --------------------------------------------------------------------------------------
    // DAP plumbing
    // --------------------------------------------------------------------------------------
    respond(request, body, message) {
        this.sendMessage({
            seq: this.seq++, type: 'response', request_seq: request.seq, command: request.command,
            success: !message, message, body: body || {},
        });
    }

    event(event, body) {
        this.sendMessage({ seq: this.seq++, type: 'event', event, body: body || {} });
    }

    output(text, category = 'console') {
        this.event('output', { category, output: text });
    }

    async handle(request) {
        if (request.type !== 'request')
            return;
        const handler = this['on_' + request.command];
        if (!handler) {
            this.respond(request, {}, `${request.command} is not supported`);
            return;
        }
        try {
            await handler.call(this, request, request.arguments || {});
        } catch (e) {
            this.respond(request, {}, String(e && e.message || e));
        }
    }

    // --------------------------------------------------------------------------------------
    // the program
    // --------------------------------------------------------------------------------------
    command(text) {
        if (this.process && this.process.stdin.writable)
            this.process.stdin.write(text + '\n');
    }

    /** A command the program answers (scopes, vars, eval): resolves to its reply. */
    ask(text) {
        return new Promise(resolve => {
            this.waiting.push(resolve);
            this.command(text);
        });
    }

    fileNumber(file) {
        if (!this.files)
            return -1;
        const n = normalize(file);
        return this.files.findIndex(f => normalize(f) === n);
    }

    sendBreakpoints(index) {
        const file = this.files[index];
        const lines = new Set([...(this.breakpoints.get(normalize(file)) || []), ...sourceBreakpoints(file)]);
        this.command(`break ${index} ${[...lines].join(' ')}`.trim());
    }

    startIfReady() {
        if (this.started || !this.files || !this.configured)
            return;
        this.started = true;
        if (this.stopOnEntry)
            this.command('pause');
        this.command('run');
    }

    onProgramEvent(e) {
        switch (e.event) {
            case 'hello':
                // the program's paths, sent as bytes: UTF-8
                this.files = e.files.map(f => Buffer.from(f, 'latin1').toString('utf8'));
                this.files.forEach((_, i) => this.sendBreakpoints(i));
                this.startIfReady();
                break;
            case 'stopped': {
                this.frames = e.frames;
                let reason = e.reason;
                if (reason === 'pause' && this.firstStop && this.stopOnEntry)
                    reason = 'entry';
                this.firstStop = false;
                this.event('stopped', {
                    reason, threadId: 1, allThreadsStopped: true,
                    text: e.text || undefined, description: e.text || undefined,
                });
                break;
            }
            default: {
                const resolve = this.waiting.shift();
                if (resolve)
                    resolve(e);
            }
        }
    }

    onStdout(chunk) {
        this.partial += chunk.toString('latin1');
        let nl;
        while ((nl = this.partial.indexOf('\n')) >= 0) {
            const line = this.partial.slice(0, nl).replace(/\r$/, '');
            this.partial = this.partial.slice(nl + 1);
            const at = line.indexOf(MARKER);
            if (at >= 0) {
                if (at > 0)
                    this.output(line.slice(0, at), 'stdout');
                let event = null;
                try {
                    event = JSON.parse(line.slice(at + MARKER.length));
                } catch {
                    this.output(`(debugger: unreadable message ${line})\n`);
                }
                if (event)
                    this.onProgramEvent(event);
            } else
                this.output(line + '\n', 'stdout');
        }
    }

    end(code) {
        if (this.terminated)
            return;
        this.terminated = true;
        if (this.partial) {
            this.output(this.partial, 'stdout');
            this.partial = '';
        }
        for (const resolve of this.waiting.splice(0))
            resolve({ event: 'gone' });
        if (code !== undefined && code !== null)
            this.event('exited', { exitCode: code });
        this.event('terminated');
    }

    // --------------------------------------------------------------------------------------
    // requests
    // --------------------------------------------------------------------------------------
    on_initialize(request) {
        this.respond(request, {
            supportsConfigurationDoneRequest: true,
            supportsEvaluateForHovers: true,
            supportsTerminateRequest: true,
        });
        this.event('initialized');
    }

    async on_launch(request, args) {
        const program = args.program;
        if (!program || !fs.existsSync(program)) {
            this.respond(request, {}, `No DarkBASIC program to run (${program || 'none given'}).`);
            return;
        }
        const target = dgkc.targetFor(program);
        const debugging = !args.noDebug;
        this.stopOnEntry = !!args.stopOnEntry;
        if (!(await this.host.check(target))) {
            this.respond(request, {}, `${path.basename(target)} has errors.`);
            return;
        }
        this.output(`dgkc: building ${path.basename(target)}${debugging ? ' for the debugger' : ''}\n`);
        const exe = await this.host.build(target, debugging, text => this.output(text));
        if (!exe) {
            this.respond(request, {}, `${path.basename(target)} could not be built (see the Debug Console).`);
            return;
        }
        // the program runs in its folder (the main file's), like dgkc --run
        let main = target;
        if (/\.dbpro$/i.test(target))
            main = dgkc.readProject(target).main || target;
        const env = Object.assign({}, process.env, { DGKC_ECHO: '1' }, debugging ? { DGK_DEBUGGER: '1' } : {});
        const start = typeof exe === 'string' ? { command: exe, args: [] } : exe; // tests pass { command, args }
        this.process = cp.spawn(start.command, start.args, { cwd: path.dirname(main), env, stdio: ['pipe', 'pipe', 'pipe'], windowsHide: false });
        this.process.stdout.on('data', c => this.onStdout(c));
        this.process.stderr.on('data', c => this.output(c.toString('latin1'), 'stderr'));
        this.process.on('error', e => {
            this.output(`could not start ${exe}: ${e.message}\n`, 'stderr');
            this.end();
        });
        this.process.on('exit', code => this.end(code));
        if (!debugging)
            this.process.stdin.end();
        this.respond(request);
    }

    on_setBreakpoints(request, args) {
        const file = args.source && args.source.path;
        const lines = (args.breakpoints || []).map(b => b.line);
        if (file) {
            this.breakpoints.set(normalize(file), lines);
            const index = this.fileNumber(file);
            if (index >= 0)
                this.sendBreakpoints(index);
        }
        this.respond(request, { breakpoints: lines.map(line => ({ verified: true, line })) });
    }

    on_configurationDone(request) {
        this.configured = true;
        this.respond(request);
        this.startIfReady();
    }

    on_threads(request) {
        this.respond(request, { threads: [{ id: 1, name: 'main' }] });
    }

    on_stackTrace(request) {
        const frames = this.frames.map((f, i) => {
            const file = this.files && f.file >= 0 ? this.files[f.file] : null;
            return {
                id: i, name: f.name, line: f.line, column: 1,
                source: file ? { name: path.basename(file), path: file } : undefined,
            };
        });
        this.respond(request, { stackFrames: frames, totalFrames: frames.length });
    }

    async on_scopes(request, args) {
        const reply = await this.ask(`scopes ${args.frameId || 0}`);
        if (reply.event !== 'scopes') {
            this.respond(request, { scopes: [] });
            return;
        }
        const frame = this.frames[args.frameId || 0];
        const main = frame && frame.name === 'main program' && args.frameId === this.frames.length - 1;
        this.respond(request, {
            scopes: [
                { name: main ? 'Main Program' : 'Locals', variablesReference: reply.locals, expensive: false },
                { name: 'Globals', variablesReference: reply.globals, expensive: false },
            ],
        });
    }

    async on_variables(request, args) {
        const reply = await this.ask(`vars ${args.variablesReference}`);
        const vars = reply.event === 'vars' ? reply.vars : [];
        this.respond(request, {
            variables: vars.map(v => ({ name: v.name, value: v.value, type: v.type, variablesReference: v.ref })),
        });
    }

    async on_evaluate(request, args) {
        const expression = (args.expression || '').trim();
        if (!this.frames.length || !/^[A-Za-z_][\w$#]*(\s*(\.\s*[A-Za-z_][\w$#]*|\([^()]*\)))*$/.test(expression)) {
            this.respond(request, {}, 'not available');
            return;
        }
        const reply = await this.ask(`eval ${args.frameId || 0} ${expression}`);
        if (reply.event !== 'eval' || !reply.found) {
            this.respond(request, {}, `${expression} is not known here`);
            return;
        }
        this.respond(request, { result: reply.item.value, type: reply.item.type, variablesReference: reply.item.ref });
    }

    resume(request, command, body) {
        this.frames = [];
        this.command(command);
        this.respond(request, body);
    }

    on_continue(request) { this.resume(request, 'continue', { allThreadsContinued: true }); }
    on_next(request) { this.resume(request, 'next'); }
    on_stepIn(request) { this.resume(request, 'in'); }
    on_stepOut(request) { this.resume(request, 'out'); }

    on_pause(request) {
        this.command('pause');
        this.respond(request);
    }

    kill() {
        if (this.process && this.process.exitCode === null) {
            try {
                this.process.kill();
            } catch {
                // already gone
            }
        }
    }

    on_terminate(request) {
        this.kill();
        this.respond(request);
    }

    on_disconnect(request) {
        this.kill();
        this.respond(request);
    }

    dispose() {
        this.kill();
    }
}

module.exports = { DebugSession, sourceBreakpoints, MARKER };
