'use strict';
const test = require('node:test');
const assert = require('node:assert');
const language = require('../src/language');

const index = new language.CommandIndex(require('../data/commands.json'));

test('comments and strings are masked', () => {
    const { code, markers } = language.maskLines([
        'print "a : rem" : rem comment',
        "x = 1 ` note",
        "y = 2 ' note",
        'remstart',
        'not code',
        'remend z = 3',
        'hidestart',
        'w = 4 // note',
        'hideend',
    ].join('\n'));
    assert.strictEqual(code[0], 'print "' + ' '.repeat('a : rem'.length) + '" :            ');
    assert.strictEqual(code[1].trim(), 'x = 1');
    assert.strictEqual(code[2].trim(), 'y = 2');
    assert.strictEqual(code[4].trim(), '');
    assert.strictEqual(code[5].trim(), 'z = 3');
    assert.strictEqual(code[7].trim(), 'w = 4');
    assert.deepStrictEqual(markers.map(m => m.kind), ['remstart', 'remend', 'hidestart', 'hideend']);
});

test('statements split at colons, and at semicolons outside PRINT lines', () => {
    assert.deepStrictEqual(language.statements('a = 1 : b = 2; c = 3').map(s => s.text.trim()), ['a = 1', 'b = 2', 'c = 3']);
    assert.deepStrictEqual(language.statements('print a; b : c = 1').map(s => s.text.trim()), ['print a; b', 'c = 1']);
});

test('scan finds declarations and blocks', () => {
    const s = language.scan([
        '#constant MAX = 10',      // 0
        '#include "helpers.dba"',  // 1
        'type point',              // 2
        '  x as float',            // 3
        '  y# ',                   // 4
        'endtype',                 // 5
        'global score as integer', // 6
        'dim grid(MAX, MAX) as point', // 7
        'do',                      // 8
        '  if score > 3',          // 9
        '    gosub bonus',         // 10
        '  endif',                 // 11
        '  if score = 0 then end', // 12
        '  for i = 1 to 3',        // 13
        '    next array index grid()', // 14
        '  next i',                // 15
        'loop',                    // 16
        'bonus:',                  // 17
        'return',                  // 18
        'function add(a, b#)',     // 19
        '  local dim tmp(2)',      // 20
        'endfunction a',           // 21
        'remstart',                // 22
        'remend',                  // 23
    ].join('\n'));
    assert.deepStrictEqual(s.constants.map(c => [c.name, c.value]), [['MAX', '10']]);
    assert.deepStrictEqual(s.includes.map(i => i.file), ['helpers.dba']);
    assert.strictEqual(s.types[0].name, 'point');
    assert.deepStrictEqual(s.types[0].fields.map(f => [f.name, f.type]), [['x', 'float'], ['y#', undefined]]);
    assert.deepStrictEqual(s.globals.map(g => [g.name, g.type]), [['score', 'integer']]);
    assert.deepStrictEqual(s.arrays.map(a => [a.name, a.scope, a.type]), [['grid', 'global', 'point'], ['tmp', 'local', undefined]]);
    assert.deepStrictEqual(s.labels.map(l => [l.name, l.line]), [['bonus', 17]]);
    assert.deepStrictEqual(s.functions.map(f => [f.name, f.params, f.line, f.endLine, f.returns]), [['add', ['a', 'b#'], 19, 21, 'a']]);
    const folds = s.folds.map(f => `${f.kind}:${f.start}-${f.end}`);
    assert.deepStrictEqual(folds.sort(), ['comment:22-23', 'do:8-16', 'for:13-15', 'function:19-21', 'if:9-11', 'type:2-5'].sort());
});

test('the command at a position is the longest name around it', () => {
    const line = 'position object 1, x#, object position y(2), 0';
    const at = (word) => language.commandAt(line, line.indexOf(word) + 1, index);
    assert.strictEqual(at('position object').command.name, 'POSITION OBJECT');
    assert.strictEqual(at('object 1').command.name, 'POSITION OBJECT');
    assert.strictEqual(at('position y').command.name, 'OBJECT POSITION Y');
    assert.strictEqual(language.commandAt(line, line.indexOf('x#'), index), null);
    const s = 'a$ = inkey$()';
    assert.strictEqual(language.commandAt(s, 6, index).command.name, 'INKEY$');
});

test('call context: brackets and command statements', () => {
    let c = language.callContext('x = object position y(', index);
    assert.strictEqual(c.command.name, 'OBJECT POSITION Y');
    assert.strictEqual(c.parameter, 0);
    c = language.callContext('position object 1, 2', index);
    assert.strictEqual(c.command.name, 'POSITION OBJECT');
    assert.strictEqual(c.parameter, 1);
    c = language.callContext('a = 1 : text 10, 20, ', index);
    assert.strictEqual(c.command.name, 'TEXT');
    assert.strictEqual(c.parameter, 2);
    c = language.callContext('r = add(1, ', index);
    assert.deepStrictEqual([c.name, c.command, c.parameter], ['add', null, 1]);
    assert.strictEqual(language.callContext('position obj', index), null);
});

test('completion replaces the typed start of a multi-word command', () => {
    assert.deepStrictEqual(language.completionPrefix('  position obj', index), { start: 2, text: 'position obj' });
    assert.deepStrictEqual(language.completionPrefix('x = 1 + sc', index), { start: 8, text: 'sc' });
});

test('syntax lines come from the help page or the command rows', () => {
    assert.deepStrictEqual(language.syntaxLines(index.get('TEXT')), ['TEXT X,Y,String']);
    const fake = { name: 'FOO', rows: [{ params: ['A'] }, { params: [], returns: 'Integer' }] };
    assert.deepStrictEqual(language.syntaxLines(fake), ['FOO A', 'Return Integer=FOO()']);
});
