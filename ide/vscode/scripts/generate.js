// Builds the extension's generated files from the DarkGameKit checkout:
//   syntaxes/darkbasic.tmLanguage.json  the grammar, with every DBPro command
//   data/commands.json                   the commands for hovers, completion and help: their
//                                        rows from tools/commands/commands.json and, from the
//                                        help pages in docs/DBPro/commands, the summary, syntax
//                                        and parameters
// Run it after tools/commands/commands.json or the help pages change: node scripts/generate.js
'use strict';
const fs = require('fs');
const path = require('path');

const extensionDir = path.resolve(__dirname, '..');
const root = path.resolve(extensionDir, '..', '..');
const helpRoot = path.join(root, 'docs', 'DBPro');

// the words the compiler handles itself (compiler/DarkBasicCompiler/Parser.cs)
const controlKeywords = [
    'IF', 'THEN', 'ELSE', 'ENDIF', 'FOR', 'TO', 'STEP', 'NEXT', 'WHILE', 'ENDWHILE', 'REPEAT', 'UNTIL',
    'DO', 'LOOP', 'EXIT', 'SELECT', 'CASE DEFAULT', 'CASE', 'ENDCASE', 'ENDSELECT', 'GOTO', 'GOSUB', 'RETURN',
    'END', 'FUNCTION', 'ENDFUNCTION', 'EXITFUNCTION',
];
const declarationKeywords = ['DIM', 'UNDIM', 'GLOBAL', 'LOCAL', 'TYPE', 'ENDTYPE', 'AS'];
const statementKeywords = ['DATA', 'READ', 'RESTORE', 'INC', 'DEC', 'PRINT', 'INPUT'];
const operatorKeywords = ['AND', 'OR', 'NOT', 'XOR', 'MOD', 'DIV'];
const typeNames = ['DOUBLE INTEGER', 'DOUBLE FLOAT', 'INTEGER', 'FLOAT', 'STRING', 'DWORD', 'BOOLEAN', 'BYTE', 'WORD'];

const typeLetters = {
    L: 'Integer', F: 'Float', S: 'String', D: 'Dword', O: 'Double Float', R: 'Double Integer',
    B: 'Boolean', Y: 'Byte', W: 'Word', X: 'Integer',
};

// ------------------------------------------------------------------------------------------
// help pages
// ------------------------------------------------------------------------------------------
function decode(html) {
    return html
        .replace(/<br\s*\/?>/gi, '\n')
        .replace(/<[^>]*>/g, '')
        .replace(/&nbsp;/g, ' ')
        .replace(/&lt;/g, '<')
        .replace(/&gt;/g, '>')
        .replace(/&quot;/g, '"')
        .replace(/&#(\d+);/g, (_, n) => String.fromCharCode(Number(n)))
        .replace(/&amp;/g, '&');
}

function clean(text) {
    return decode(text).split('\n').map(l => l.trim()).filter(l => l !== '').join(' ').trim();
}

/** The section of a help page that follows its blue heading (Syntax, Parameters, ...). */
function section(html, heading) {
    const re = new RegExp('<b>&nbsp;\\s*' + heading + '\\s*</b>', 'i');
    const m = re.exec(html);
    if (!m)
        return null;
    const rest = html.slice(m.index + m[0].length);
    const next = rest.search(/<!--\s*\w+\s*-->|<b>&nbsp;/i);
    return next >= 0 ? rest.slice(0, next) : rest;
}

function readHelp(file) {
    const html = fs.readFileSync(file, 'latin1');
    const page = {};
    const head = /<!--\s*Function Head\s*-->([\s\S]*?)<!--/i.exec(html);
    if (head) {
        const p = /<p>([\s\S]*?)<\/p>/i.exec(head[1]);
        if (p)
            page.summary = clean(p[1]);
    }
    const syntax = section(html, 'Syntax');
    if (syntax) {
        const lines = [];
        for (const pre of syntax.matchAll(/<pre>([\s\S]*?)<\/pre>/gi))
            for (const l of decode(pre[1]).split('\n'))
                if (l.trim() !== '')
                    lines.push(l.trim());
        page.syntax = lines;
    }
    const params = section(html, 'Parameters');
    if (params) {
        page.params = [];
        for (const m of params.matchAll(/<pre>([\s\S]*?)<\/pre>\s*<blockquote>([\s\S]*?)<\/blockquote>/gi)) {
            const parts = m[2].split(/<br\s*\/?>/i);
            page.params.push({
                name: clean(m[1]),
                type: clean(parts[0]),
                doc: clean(parts.slice(1).join(' ')),
            });
        }
    }
    const returns = section(html, 'Returns');
    if (returns) {
        const p = /<p>([\s\S]*?)<\/p>/i.exec(returns);
        if (p)
            page.returnsDoc = clean(p[1]);
    }
    return page;
}

function findHelpPages() {
    const pages = new Map(); // upper-case command name -> path relative to docs/DBPro
    function walk(dir) {
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
            const full = path.join(dir, entry.name);
            if (entry.isDirectory())
                walk(full);
            else if (/\.htm$/i.test(entry.name)) {
                const name = entry.name.replace(/\.htm$/i, '').toUpperCase();
                if (!pages.has(name))
                    pages.set(name, path.relative(helpRoot, full).split(path.sep).join('/'));
            }
        }
    }
    walk(path.join(helpRoot, 'commands'));
    return pages;
}

// ------------------------------------------------------------------------------------------
// commands
// ------------------------------------------------------------------------------------------
function buildCommands() {
    const rows = JSON.parse(fs.readFileSync(path.join(root, 'tools', 'commands', 'commands.json'), 'utf8'));
    const helpPages = findHelpPages();
    const commands = new Map();
    for (const r of rows) {
        const name = r.command.toUpperCase();
        let c = commands.get(name);
        if (!c) {
            c = { name, category: r.category, keyword: !!r.keyword, rows: [] };
            commands.set(name, c);
        }
        const params = r.params.split(',').map(p => p.trim()).filter(p => p !== '');
        const row = { params };
        if (r.returns)
            row.returns = typeLetters[r.returns] || 'Integer';
        if (!c.rows.some(x => x.returns === row.returns && x.params.join() === row.params.join()))
            c.rows.push(row);
    }
    for (const c of commands.values()) {
        const help = helpPages.get(c.name);
        if (help) {
            c.help = help;
            Object.assign(c, readHelp(path.join(helpRoot, help)));
        }
    }
    return [...commands.values()].sort((a, b) => a.name.localeCompare(b.name));
}

// ------------------------------------------------------------------------------------------
// grammar
// ------------------------------------------------------------------------------------------
function escapeRegex(s) {
    return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
}

/** An alternation of words (longest first), with the spaces of multi-word names as \s+. */
function alternation(names) {
    return [...new Set(names)]
        .sort((a, b) => b.length - a.length || a.localeCompare(b))
        .map(n => n.split(' ').map(escapeRegex).join('\\s+'))
        .join('|');
}

/** Words at word boundaries; a name without $ or # does not match the start of a longer name. */
function words(names) {
    return `(?i)(?<![\\w$#])(?:${alternation(names)})(?![\\w$#])`;
}

function buildGrammar(commands) {
    const keywordWords = new Set([...controlKeywords, ...declarationKeywords, ...statementKeywords,
        ...operatorKeywords, ...typeNames, 'REM', 'REMSTART', 'REMEND', '#INCLUDE', '#CONSTANT']);
    const commandNames = commands
        .filter(c => !c.keyword && !keywordWords.has(c.name))
        .map(c => c.name);
    const keywordCommands = commands
        .filter(c => c.keyword && !keywordWords.has(c.name) && !c.name.startsWith('#'))
        .map(c => c.name); // array commands, SAVE ARRAY, ...

    return {
        $schema: 'https://raw.githubusercontent.com/martinring/tmlanguage/master/tmlanguage.json',
        name: 'DarkBASIC Professional',
        scopeName: 'source.darkbasic',
        comment: 'Generated by scripts/generate.js from tools/commands/commands.json; do not edit.',
        patterns: [
            { include: '#comments' },
            { include: '#strings' },
            { include: '#preprocessor' },
            { include: '#function' },
            { include: '#type' },
            { include: '#label' },
            { include: '#keywords' },
            { include: '#commands' },
            { include: '#numbers' },
            { include: '#operators' },
            { include: '#variables' },
        ],
        repository: {
            comments: {
                patterns: [
                    {
                        name: 'comment.block.darkbasic',
                        begin: '(?i)(?<![\\w$#])remstart(?![\\w$#])',
                        end: '(?i)(?<![\\w$#])remend(?![\\w$#])',
                    },
                    {
                        name: 'comment.line.region.darkbasic',
                        match: '(?i)(?<![\\w$#])(?:hidestart|hideend)(?![\\w$#]).*$',
                    },
                    {
                        name: 'comment.line.darkbasic',
                        match: "(?i)(?:(?<![\\w$#])rem(?![\\w$#])|`|'|//).*$",
                    },
                ],
            },
            strings: {
                // no escapes: a string ends at the next quote or the end of the line
                name: 'string.quoted.double.darkbasic',
                match: '"[^"\\n]*"?',
            },
            preprocessor: {
                patterns: [
                    {
                        match: '(?i)(#include)\\s+("[^"\\n]*"?)',
                        captures: {
                            1: { name: 'keyword.control.directive.include.darkbasic' },
                            2: { name: 'string.quoted.double.include.darkbasic' },
                        },
                    },
                    {
                        match: '(?i)(#constant)\\s+([A-Za-z_]\\w*[$#]?)',
                        captures: {
                            1: { name: 'keyword.control.directive.constant.darkbasic' },
                            2: { name: 'variable.other.constant.darkbasic' },
                        },
                    },
                ],
            },
            function: {
                patterns: [
                    {
                        match: '(?i)(?<![\\w$#])(function)\\s+([A-Za-z_]\\w*[$#]?)',
                        captures: {
                            1: { name: 'keyword.control.function.darkbasic' },
                            2: { name: 'entity.name.function.darkbasic' },
                        },
                    },
                ],
            },
            type: {
                patterns: [
                    {
                        match: '(?i)(?<![\\w$#])(type)\\s+([A-Za-z_]\\w*)',
                        captures: {
                            1: { name: 'storage.type.struct.darkbasic' },
                            2: { name: 'entity.name.type.darkbasic' },
                        },
                    },
                    {
                        match: `(?i)(?<![\\w$#])(as)\\s+(${alternation(typeNames)}|[A-Za-z_]\\w*)(?![\\w$#])`,
                        captures: {
                            1: { name: 'keyword.other.as.darkbasic' },
                            2: { name: 'storage.type.darkbasic' },
                        },
                    },
                ],
            },
            label: {
                // a label: a name and a colon with nothing between them, first on its line
                match: '^\\s*([A-Za-z_]\\w*):(?!=)',
                captures: { 1: { name: 'entity.name.label.darkbasic' } },
            },
            keywords: {
                patterns: [
                    { name: 'keyword.control.darkbasic', match: words(controlKeywords) },
                    { name: 'storage.modifier.darkbasic', match: words(declarationKeywords) },
                    { name: 'keyword.other.statement.darkbasic', match: words([...statementKeywords, ...keywordCommands]) },
                    { name: 'keyword.operator.word.darkbasic', match: words(operatorKeywords) },
                    { name: 'storage.type.darkbasic', match: words(typeNames) },
                ],
            },
            commands: {
                name: 'support.function.darkbasic',
                match: words(commandNames),
            },
            numbers: {
                patterns: [
                    { name: 'constant.numeric.hex.darkbasic', match: '(?i)\\b0x[0-9a-f]+\\b' },
                    { name: 'constant.numeric.octal.darkbasic', match: '(?i)\\b0c[0-7]+\\b' },
                    { name: 'constant.numeric.binary.darkbasic', match: '%[01]+\\b' },
                    { name: 'constant.numeric.float.darkbasic', match: '(?i)(?<![\\w$#])(?:\\d+\\.\\d*|\\.\\d+)(?:e[+-]?\\d+)?|\\b\\d+e[+-]?\\d+\\b' },
                    { name: 'constant.numeric.integer.darkbasic', match: '\\b\\d+\\b' },
                ],
            },
            operators: {
                patterns: [
                    { name: 'keyword.operator.comparison.darkbasic', match: '<>|><|<=|=<|>=|=>|<|>|=' },
                    { name: 'keyword.operator.bitwise.darkbasic', match: '<<|>>|&&|\\|\\||~~|\\.\\.' },
                    { name: 'keyword.operator.arithmetic.darkbasic', match: '%%|[+\\-*/^]' },
                    { name: 'punctuation.separator.statement.darkbasic', match: ':' },
                ],
            },
            variables: {
                patterns: [
                    { name: 'variable.other.float.darkbasic', match: '[A-Za-z_]\\w*#' },
                    { name: 'variable.other.string.darkbasic', match: '[A-Za-z_]\\w*\\$' },
                    { name: 'variable.other.darkbasic', match: '[A-Za-z_]\\w*' },
                ],
            },
        },
    };
}

// ------------------------------------------------------------------------------------------
function write(file, value) {
    const full = path.join(extensionDir, file);
    fs.mkdirSync(path.dirname(full), { recursive: true });
    fs.writeFileSync(full, JSON.stringify(value, null, 1) + '\n');
    console.log(`wrote ${file} (${Math.round(fs.statSync(full).size / 1024)} KB)`);
}

const commands = buildCommands();
write('syntaxes/darkbasic.tmLanguage.json', buildGrammar(commands));
write('data/commands.json', commands);
const withHelp = commands.filter(c => c.help).length;
console.log(`${commands.length} commands, ${withHelp} with a help page`);
