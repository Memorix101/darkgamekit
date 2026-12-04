// Tokenizes DarkBASIC lines with the generated grammar, as VS Code does (vscode-textmate with
// Oniguruma). Needs the dev dependencies: npm install.
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const path = require('path');

let textmate, oniguruma;
try {
    textmate = require('vscode-textmate');
    oniguruma = require('vscode-oniguruma');
} catch {
    test('grammar (needs npm install)', { skip: true }, () => {});
    return;
}

async function loadGrammar() {
    const wasm = fs.readFileSync(require.resolve('vscode-oniguruma/release/onig.wasm')).buffer;
    await oniguruma.loadWASM(wasm);
    const registry = new textmate.Registry({
        onigLib: Promise.resolve({
            createOnigScanner: p => new oniguruma.OnigScanner(p),
            createOnigString: s => new oniguruma.OnigString(s),
        }),
        loadGrammar: async () => {
            const file = path.join(__dirname, '..', 'syntaxes', 'darkbasic.tmLanguage.json');
            return textmate.parseRawGrammar(fs.readFileSync(file, 'utf8'), file);
        },
    });
    return registry.loadGrammar('source.darkbasic');
}

/** The scope of each token of the lines: [text, last scope] pairs, without plain spaces. */
function tokenize(grammar, lines) {
    let state = textmate.INITIAL;
    const result = [];
    for (const line of lines) {
        const r = grammar.tokenizeLine(line, state);
        for (const t of r.tokens) {
            const text = line.slice(t.startIndex, t.endIndex);
            if (text.trim() !== '')
                result.push([text, t.scopes[t.scopes.length - 1]]);
        }
        state = r.ruleStack;
    }
    return result;
}

test('the grammar tokenizes DarkBASIC', async () => {
    const grammar = await loadGrammar();
    const scopeOf = (tokens, text) => (tokens.find(t => t[0] === text) || [])[1];

    let t = tokenize(grammar, ['position object 1, x#, 0 : a$ = inkey$() : text 0, 0, "rem not a comment"']);
    assert.strictEqual(scopeOf(t, 'position object'), 'support.function.darkbasic');
    assert.strictEqual(scopeOf(t, 'x#'), 'variable.other.float.darkbasic');
    assert.strictEqual(scopeOf(t, 'a$'), 'variable.other.string.darkbasic');
    assert.strictEqual(scopeOf(t, 'inkey$'), 'support.function.darkbasic');
    assert.strictEqual(scopeOf(t, 'text'), 'support.function.darkbasic');
    assert.strictEqual(scopeOf(t, '"rem not a comment"'), 'string.quoted.double.darkbasic');

    t = tokenize(grammar, ['remstart', 'print 1', 'remend', 'rem a comment', "x = 1 ` note", 'y = 0x1F + %101 + 1.5e3']);
    assert.strictEqual(scopeOf(t, 'print 1'), 'comment.block.darkbasic');
    assert.strictEqual(scopeOf(t, 'rem a comment'), 'comment.line.darkbasic');
    assert.strictEqual(scopeOf(t, '` note'), 'comment.line.darkbasic');
    assert.strictEqual(scopeOf(t, '0x1F'), 'constant.numeric.hex.darkbasic');
    assert.strictEqual(scopeOf(t, '%101'), 'constant.numeric.binary.darkbasic');
    assert.strictEqual(scopeOf(t, '1.5e3'), 'constant.numeric.float.darkbasic');

    t = tokenize(grammar, ['function add(a as integer, b#)', 'endfunction a', 'main:', 'gosub main', 'dim map(10) as double float',
        '#constant SIZE 10', '#include "lib.dba"', 'if a and b then end', 'remember = 1']);
    assert.strictEqual(scopeOf(t, 'add'), 'entity.name.function.darkbasic');
    assert.strictEqual(scopeOf(t, 'integer'), 'storage.type.darkbasic');
    assert.strictEqual(scopeOf(t, 'double float'), 'storage.type.darkbasic');
    assert.strictEqual(scopeOf(t, 'main'), 'entity.name.label.darkbasic');
    assert.strictEqual(scopeOf(t, 'gosub'), 'keyword.control.darkbasic');
    assert.strictEqual(scopeOf(t, 'SIZE'), 'variable.other.constant.darkbasic');
    assert.strictEqual(scopeOf(t, '"lib.dba"'), 'string.quoted.double.include.darkbasic');
    assert.strictEqual(scopeOf(t, 'and'), 'keyword.operator.word.darkbasic');
    // a variable that starts like REM is not a comment
    assert.strictEqual(scopeOf(t, 'remember'), 'variable.other.darkbasic');
});
