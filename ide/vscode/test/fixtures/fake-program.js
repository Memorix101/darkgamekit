// Plays a DarkBASIC program built with dgkc --debugger, for the debug adapter's tests: it
// speaks the runtime's protocol (compiler/runtime/DBProRuntime.h) for a program with one file
// whose lines 1..3 run in order, line 2 inside a function "twice".
'use strict';
const readline = require('readline');

const file = process.argv[2];
const send = event => process.stdout.write('program output before ' + '@@dgkdbg ' + JSON.stringify(event) + '\n');
const breakpoints = new Set();
let pause = false;
let resume = null;
const commands = [];

const lines = readline.createInterface({ input: process.stdin });
lines.on('line', line => {
    if (line === 'pause')
        pause = true;
    commands.push(line);
    if (resume)
        resume();
});
lines.on('close', () => process.exit(0));

function next() {
    return new Promise(r => {
        const take = () => {
            if (commands.length > 0) {
                resume = null;
                r(commands.shift());
            } else
                resume = take;
        };
        take();
    });
}

function apply(command) {
    const m = /^break (\d+)((?: \d+)*)$/.exec(command);
    if (m) {
        breakpoints.clear();
        m[2].trim().split(' ').filter(x => x).forEach(x => breakpoints.add(Number(x)));
    }
}

async function stopped(reason, frames) {
    send({ event: 'stopped', reason, text: '', frames });
    for (;;) {
        const c = await next();
        if (['continue', 'next', 'in', 'out'].includes(c))
            return;
        if (c.startsWith('scopes'))
            send({ event: 'scopes', locals: 1, globals: 2 });
        else if (c.startsWith('vars 1'))
            send({ event: 'vars', vars: [{ name: 'a', value: '1', type: 'integer', ref: 0 }, { name: 'p', value: '(point)', type: 'point', ref: 3 }] });
        else if (c.startsWith('vars 3'))
            send({ event: 'vars', vars: [{ name: 'x', value: '1.5', type: 'float', ref: 0 }] });
        else if (c.startsWith('vars'))
            send({ event: 'vars', vars: [] });
        else if (c.startsWith('eval'))
            send(/ a$/.test(c) ? { event: 'eval', found: true, item: { name: 'a', value: '1', type: 'integer', ref: 0 } } : { event: 'eval', found: false });
        else
            apply(c);
    }
}

(async () => {
    send({ event: 'hello', files: [file] });
    for (;;) {
        const c = await next();
        if (c === 'run')
            break;
        apply(c);
    }
    for (let line = 1; line <= 3; line++) {
        const frames = line === 2 ? [{ name: 'twice', file: 0, line }, { name: 'main program', file: 0, line: 1 }] : [{ name: 'main program', file: 0, line }];
        if (pause) {
            pause = false;
            await stopped('pause', frames);
        } else if (breakpoints.has(line))
            await stopped('breakpoint', frames);
    }
    process.stdout.write('done\n');
    process.exit(3);
})();
