// The DarkBASIC Professional language as the editor needs it: comments and strings, the
// blocks and declarations of a file, and the (multi-word) command at a position. It follows
// dgkc's lexer and parser (compiler/DarkBasicCompiler) and does not use the VS Code API, so it
// can be tested with plain Node.
'use strict';

/** Masks comments and the text of strings with spaces, line by line (same lengths). */
function maskLines(text) {
    const lines = text.split(/\r?\n/);
    const out = [];
    const markers = []; // { line, kind: 'remstart'|'remend'|'hidestart'|'hideend' }
    let inRem = false;
    for (let n = 0; n < lines.length; n++) {
        const src = lines[n];
        let code = '';
        let i = 0;
        while (i < src.length) {
            if (inRem) {
                const m = /(?<![\w$#])remend(?![\w$#])/i.exec(src.slice(i));
                if (!m) {
                    code += ' '.repeat(src.length - i);
                    i = src.length;
                    break;
                }
                code += ' '.repeat(m.index + m[0].length);
                i += m.index + m[0].length;
                inRem = false;
                markers.push({ line: n, kind: 'remend' });
                continue;
            }
            const c = src[i];
            if (c === '"') {
                let j = i + 1;
                while (j < src.length && src[j] !== '"')
                    j++;
                code += '"' + ' '.repeat(Math.max(0, j - i - 1)) + (j < src.length ? '"' : '');
                i = j < src.length ? j + 1 : j;
                continue;
            }
            if (c === '`' || c === "'" || (c === '/' && src[i + 1] === '/')) {
                code += ' '.repeat(src.length - i);
                break;
            }
            if (/[A-Za-z_]/.test(c) && (i === 0 || !/[\w$#]/.test(src[i - 1]))) {
                const m = /^[A-Za-z_]\w*[$#]?/.exec(src.slice(i));
                const word = m[0].toUpperCase();
                if (word === 'REM' || word === 'HIDESTART' || word === 'HIDEEND') {
                    if (word !== 'REM')
                        markers.push({ line: n, kind: word.toLowerCase() });
                    code += ' '.repeat(src.length - i);
                    break;
                }
                if (word === 'REMSTART') {
                    markers.push({ line: n, kind: 'remstart' });
                    code += ' '.repeat(m[0].length);
                    i += m[0].length;
                    inRem = true;
                    continue;
                }
                code += m[0];
                i += m[0].length;
                continue;
            }
            code += c;
            i++;
        }
        out.push(code);
    }
    return { lines, code: out, markers };
}

/** The statements of a masked line: split at ':' and, outside PRINT/INPUT lines, at ';'. */
function statements(code) {
    const result = [];
    const splitSemicolon = !/(?<![\w$#])(print|input)(?![\w$#])/i.test(code);
    let depth = 0;
    let start = 0;
    for (let i = 0; i <= code.length; i++) {
        const c = code[i];
        if (c === '(' || c === '[')
            depth++;
        else if (c === ')' || c === ']')
            depth = Math.max(0, depth - 1);
        const end = i === code.length || (depth === 0 && (c === ':' || (c === ';' && splitSemicolon)));
        if (end) {
            const text = code.slice(start, i);
            if (text.trim() !== '')
                result.push({ text, start });
            start = i + 1;
        }
    }
    return result;
}

const keywords = new Set([
    'IF', 'THEN', 'ELSE', 'ENDIF', 'FOR', 'TO', 'STEP', 'NEXT', 'WHILE', 'ENDWHILE', 'REPEAT', 'UNTIL',
    'DO', 'LOOP', 'EXIT', 'SELECT', 'CASE', 'ENDCASE', 'ENDSELECT', 'GOTO', 'GOSUB', 'RETURN', 'END',
    'FUNCTION', 'ENDFUNCTION', 'EXITFUNCTION', 'DIM', 'UNDIM', 'GLOBAL', 'LOCAL', 'TYPE', 'ENDTYPE', 'AS',
    'DATA', 'READ', 'RESTORE', 'INC', 'DEC', 'PRINT', 'INPUT', 'AND', 'OR', 'NOT', 'XOR', 'MOD', 'DIV',
    'SYNC', 'BOOLEAN', 'BYTE', 'WORD', 'DWORD', 'INTEGER', 'FLOAT', 'STRING', 'DOUBLE', 'REMEND', 'DEFAULT',
]);

const blockEnds = {
    ENDFUNCTION: 'function', ENDTYPE: 'type', ENDIF: 'if', NEXT: 'for', ENDWHILE: 'while', UNTIL: 'repeat',
    LOOP: 'do', ENDSELECT: 'select', ENDCASE: 'case',
};
const blockStarts = { FOR: 'for', WHILE: 'while', REPEAT: 'repeat', DO: 'do', SELECT: 'select', CASE: 'case' };

const typePattern = '(double\\s+integer|double\\s+float|[A-Za-z_]\\w*)';

/**
 * The declarations and blocks of a file: functions, types, labels, #constants, arrays, globals,
 * #includes and the ranges that fold (lines are 0-based).
 */
function scan(text) {
    const { lines, code, markers } = maskLines(text);
    const result = {
        functions: [], types: [], labels: [], constants: [], arrays: [], globals: [], includes: [], folds: [],
    };
    const stack = []; // { kind, line, item }
    const open = (kind, line, item) => stack.push({ kind, line, item });
    const close = (kind, line) => {
        for (let k = stack.length - 1; k >= 0; k--) {
            if (stack[k].kind !== kind)
                continue;
            const b = stack.splice(k)[0];
            if (line > b.line)
                result.folds.push({ start: b.line, end: line, kind });
            if (b.item)
                b.item.endLine = line;
            return b;
        }
        return null;
    };

    for (let n = 0; n < code.length; n++) {
        let line = code[n];
        const label = /^(\s*)([A-Za-z_]\w*):(?!=)/.exec(line);
        if (label && !keywords.has(label[2].toUpperCase())) {
            result.labels.push({ name: label[2], line: n, character: label[1].length });
            line = ' '.repeat(label[0].length) + line.slice(label[0].length);
        }
        const inType = stack.length > 0 && stack[stack.length - 1].kind === 'type';
        for (const st of statements(line)) {
            const s = st.text;
            const lead = s.length - s.trimStart().length;
            const at = st.start + lead;
            const body = s.trim();
            const first = (/^[#A-Za-z_]\w*[$#]?/.exec(body) || [''])[0].toUpperCase();
            const rest = body.slice(first.length).trim();
            let m;
            if (first === 'FUNCTION' && (m = /^([A-Za-z_]\w*[$#]?)\s*(?:\(([^)]*)\)?)?/.exec(rest))) {
                const fn = {
                    name: m[1], params: (m[2] || '').split(',').map(p => p.trim()).filter(p => p !== ''),
                    line: n, character: at + body.indexOf(m[1], first.length), endLine: n,
                };
                result.functions.push(fn);
                open('function', n, fn);
            } else if (first === 'ENDFUNCTION') {
                const b = close('function', n);
                if (b && rest !== '')
                    b.item.returns = rest;
            } else if (first === 'TYPE' && (m = /^([A-Za-z_]\w*)/.exec(rest))) {
                const ty = { name: m[1], fields: [], line: n, character: at + body.indexOf(m[1], first.length), endLine: n };
                result.types.push(ty);
                open('type', n, ty);
            } else if (first in blockEnds) {
                if (first === 'NEXT' && /^array(?![\w$#])/i.test(rest))
                    continue; // NEXT ARRAY INDEX
                close(blockEnds[first], n);
            } else if (first === 'IF') {
                if (!/(?<![\w$#])then(?![\w$#])/i.test(rest))
                    open('if', n);
            } else if (first in blockStarts) {
                open(blockStarts[first], n); // every CASE ends with ENDCASE
            } else if (first === '#CONSTANT' && (m = /^([A-Za-z_]\w*[$#]?)\s*=?\s*(.*)$/.exec(rest))) {
                result.constants.push({
                    name: m[1], value: lines[n].slice(at).replace(/^#constant\s+[A-Za-z_]\w*[$#]?\s*=?\s*/i, '').trim(),
                    line: n, character: at + body.indexOf(m[1], first.length),
                });
            } else if (first === '#INCLUDE' && (m = /^"/.exec(rest))) {
                const quote = lines[n].indexOf('"', at);
                const end = lines[n].indexOf('"', quote + 1);
                result.includes.push({ file: lines[n].slice(quote + 1, end < 0 ? undefined : end), line: n });
            } else if (first === 'DIM' || ((first === 'GLOBAL' || first === 'LOCAL') && /^dim(?![\w$#])/i.test(rest))) {
                const list = first === 'DIM' ? rest : rest.slice(3);
                for (const a of list.matchAll(new RegExp('([A-Za-z_]\\w*[$#]?)\\s*\\(([^)]*)\\)(?:\\s+as\\s+' + typePattern + ')?', 'gi'))) {
                    result.arrays.push({
                        name: a[1], sizes: a[2], type: a[3], line: n, character: at + body.indexOf(a[1]),
                        scope: first === 'LOCAL' ? 'local' : 'global',
                    });
                }
            } else if (first === 'GLOBAL') {
                for (const g of rest.matchAll(new RegExp('([A-Za-z_]\\w*[$#]?)(?:\\s+as\\s+' + typePattern + ')?', 'gi'))) {
                    if (keywords.has(g[1].toUpperCase()))
                        continue;
                    result.globals.push({ name: g[1], type: g[2], line: n, character: at + body.indexOf(g[1]) });
                }
            } else if (inType && first !== '' && !keywords.has(first)) {
                m = new RegExp('^([A-Za-z_]\\w*[$#]?)(?:\\s+as\\s+' + typePattern + ')?', 'i').exec(body);
                stack[stack.length - 1].item.fields.push({ name: m[1], type: m[2], line: n, character: at });
            }
        }
    }
    // REMSTART..REMEND and HIDESTART..HIDEEND fold as well
    for (const [startKind, endKind, kind] of [['remstart', 'remend', 'comment'], ['hidestart', 'hideend', 'region']]) {
        const starts = [];
        for (const m of markers) {
            if (m.kind === startKind)
                starts.push(m.line);
            else if (m.kind === endKind && starts.length > 0) {
                const s = starts.pop();
                if (m.line > s)
                    result.folds.push({ start: s, end: m.line, kind });
            }
        }
    }
    result.folds.sort((a, b) => a.start - b.start || b.end - a.end);
    return result;
}

// ------------------------------------------------------------------------------------------
// commands
// ------------------------------------------------------------------------------------------

/** Command lookup: by upper-case name, and the prefixes of multi-word names. */
class CommandIndex {
    constructor(commands) {
        this.commands = commands;
        this.byName = new Map(commands.map(c => [c.name, c]));
        this.prefixes = new Set();
        this.maxWords = 1;
        for (const c of commands) {
            const parts = c.name.split(' ');
            this.maxWords = Math.max(this.maxWords, parts.length);
            for (let k = 1; k < parts.length; k++)
                this.prefixes.add(parts.slice(0, k).join(' '));
        }
    }

    get(name) {
        return this.byName.get(name.toUpperCase());
    }
}

/** The words of a masked line with their positions. */
function wordsOf(code) {
    const result = [];
    for (const m of code.matchAll(/(?<![\w$#])#?[A-Za-z_]\w*[$#]?/g))
        result.push({ text: m[0].toUpperCase(), start: m.index, end: m.index + m[0].length });
    return result;
}

/** Whether only spaces separate two words, so they can belong to one command name. */
function joined(code, a, b) {
    return /^[ \t]+$/.test(code.slice(a.end, b.start));
}

/**
 * The command at a character of a line (the longest name that covers it, as dgkc reads the
 * longest name first): { command, start, end } or null.
 */
function commandAt(lineCode, character, index) {
    const ws = wordsOf(lineCode);
    const k = ws.findIndex(w => character >= w.start && character <= w.end);
    if (k < 0)
        return null;
    let best = null;
    for (let i = Math.max(0, k - index.maxWords + 1); i <= k; i++) {
        let name = ws[i].text;
        let ok = true;
        for (let j = i + 1; j <= k && ok; j++) {
            if (!joined(lineCode, ws[j - 1], ws[j]))
                ok = false;
            else
                name += ' ' + ws[j].text;
        }
        if (!ok)
            continue;
        // extend past the cursor word as long as the name stays a command or a prefix of one
        let j = k;
        let found = index.get(name) ? j : -1;
        while (j + 1 < ws.length && joined(lineCode, ws[j], ws[j + 1]) && index.prefixes.has(name)) {
            name += ' ' + ws[++j].text;
            if (index.get(name))
                found = j;
        }
        if (found < 0)
            continue;
        const full = ws.slice(i, found + 1).map(w => w.text).join(' ');
        const length = ws[found].end - ws[i].start;
        if (!best || length > best.end - best.start)
            best = { command: index.get(full), start: ws[i].start, end: ws[found].end };
    }
    return best;
}

/** The name (word) at a character of a line, with its $ or # suffix: { name, start, end } or null. */
function wordAt(lineCode, character) {
    for (const w of wordsOf(lineCode))
        if (character >= w.start && character <= w.end)
            return { name: w.text, start: w.start, end: w.end };
    return null;
}

/**
 * Where the call around the cursor starts: for `name(a, b|` the name and the parameter (1)
 * the cursor is in; for a command statement `position object 1, 2|` the command at the start
 * of the statement. textBefore is the masked line up to the cursor.
 * Returns { name, isCommand, command, parameter } or null.
 */
function callContext(textBefore, index) {
    // innermost unclosed bracket
    let depth = 0;
    let commas = 0;
    for (let i = textBefore.length - 1; i >= 0; i--) {
        const c = textBefore[i];
        if (c === ')' || c === ']')
            depth++;
        else if (c === '[')
            depth = Math.max(0, depth - 1);
        else if (c === '(') {
            if (depth > 0) {
                depth--;
                continue;
            }
            const before = textBefore.slice(0, i).replace(/\s+$/, '');
            const call = commandEndingAt(before, index);
            if (call)
                return { name: call.name, command: call.command, parameter: commas };
            const fn = /([A-Za-z_]\w*[$#]?)$/.exec(before);
            return fn ? { name: fn[1], command: null, parameter: commas } : null;
        } else if (c === ',' && depth === 0)
            commas++;
        else if (c === ':' && depth === 0)
            break;
    }
    // a command statement: its name starts the statement
    const sts = statements(textBefore);
    if (sts.length === 0)
        return null;
    const last = sts[sts.length - 1];
    if (last.start + last.text.length < textBefore.trimEnd().length && /[:;]\s*$/.test(textBefore))
        return null;
    const body = last.text.replace(/^\s+/, '');
    const offset = last.start + (last.text.length - body.length);
    const ws = wordsOf(body);
    let name = '';
    let found = null;
    for (let j = 0; j < ws.length; j++) {
        if (j > 0 && !joined(body, ws[j - 1], ws[j]))
            break;
        name = j === 0 ? ws[0].text : name + ' ' + ws[j].text;
        if (index.get(name))
            found = { command: index.get(name), end: ws[j].end };
        if (!index.prefixes.has(name))
            break;
    }
    if (!found || ws.length === 0 || ws[0].start !== 0)
        return null;
    const args = body.slice(found.end);
    if (offset + found.end >= textBefore.length || !/^\s/.test(args))
        return null; // still typing the name
    let d = 0;
    let n = 0;
    for (const c of args) {
        if (c === '(' || c === '[')
            d++;
        else if (c === ')' || c === ']')
            d = Math.max(0, d - 1);
        else if (c === ',' && d === 0)
            n++;
    }
    return { name: found.command.name, command: found.command, parameter: n };
}

/** The command whose name ends a (masked) text, e.g. "x = object position x" -> OBJECT POSITION X. */
function commandEndingAt(text, index) {
    const ws = wordsOf(text);
    if (ws.length === 0 || ws[ws.length - 1].end !== text.length)
        return null;
    let best = null;
    let name = '';
    for (let i = ws.length - 1; i >= 0 && ws.length - i <= index.maxWords; i--) {
        if (i < ws.length - 1 && !joined(text, ws[i], ws[i + 1]))
            break;
        name = name === '' ? ws[i].text : ws[i].text + ' ' + name;
        if (index.get(name))
            best = { name, command: index.get(name) };
    }
    return best;
}

/**
 * The words before the cursor that a completion replaces: the longest run of trailing words
 * that begins a command name (so "position obj" completes to "position object"), or the last
 * word. Returns { start, text } (start is a character of the line).
 */
function completionPrefix(textBefore, index) {
    const ws = wordsOf(textBefore);
    const lastWord = /[#A-Za-z_]\w*[$#]?$/.exec(textBefore);
    const end = textBefore.length;
    if (!lastWord)
        return { start: end, text: '' };
    const last = ws.length - 1;
    for (let i = Math.max(0, last - index.maxWords + 1); i < last; i++) {
        let ok = true;
        for (let j = i + 1; j <= last && ok; j++)
            ok = joined(textBefore, ws[j - 1], ws[j]);
        if (!ok)
            continue;
        const typed = ws.slice(i, last).map(w => w.text).join(' ');
        if (index.prefixes.has(typed))
            return { start: ws[i].start, text: textBefore.slice(ws[i].start) };
    }
    return { start: lastWord.index, text: lastWord[0] };
}

/** How a command reads in code: lower case, like DBPro's examples. */
function displayName(name) {
    return name.toLowerCase();
}

/** The syntax lines of a command: from its help page, or built from its rows. */
function syntaxLines(command) {
    if (command.syntax && command.syntax.length > 0)
        return command.syntax;
    return command.rows.map(r => {
        const args = r.params.join(', ');
        return r.returns ? `Return ${r.returns}=${command.name}(${args})` : `${command.name}${args ? ' ' + args : ''}`;
    });
}

module.exports = {
    maskLines, statements, scan, CommandIndex, commandAt, wordAt, callContext, completionPrefix,
    commandEndingAt, displayName, syntaxLines, keywords,
};
