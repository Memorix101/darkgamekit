// Reading and changing a DBPro project file (.dbpro) as text: key=value lines and ; comments.
// Changes keep everything else of the file (comments, order, keys the form does not know).
'use strict';

/** The settings the project form shows, in DBPro's spelling. */
const KEYS = {
    main: 'main',
    title: 'app title',
    executable: 'executable',
    graphicsMode: 'graphics mode',
    windowResolution: 'window resolution',
    fullscreenResolution: 'fullscreen resolution',
    icon: 'icon1',
    mediaRoot: 'media root path',
};

/** Numbered lists: include1=, include2=, ... and media1=, media2=, ... */
const LISTS = { includes: 'include', media: 'media' };

const GRAPHICS_MODES = ['window', 'desktop', 'fulldesktop', 'fullscreen', 'hidden'];

function lineBreak(text) {
    return /\r\n/.test(text) ? '\r\n' : '\n';
}

/** The entries of a project: [{ key (lower case), name (as written), value, line }]. */
function entries(text) {
    const result = [];
    text.split(/\r?\n/).forEach((line, index) => {
        const m = /^\s*([^=;][^=]*?)\s*=\s*(.*?)\s*$/.exec(line);
        if (m)
            result.push({ key: m[1].toLowerCase(), name: m[1], value: m[2], line: index });
    });
    return result;
}

/** The list key's number (media3 → 3), or 0. */
function listNumber(key, prefix) {
    const m = new RegExp(`^${prefix}(\\d+)$`).exec(key);
    return m ? Number(m[1]) : 0;
}

/** The form's model of a project file: { settings: {title, ...}, includes: [...], media: [...] }. */
function read(text) {
    const all = entries(text);
    const settings = {};
    for (const [field, key] of Object.entries(KEYS)) {
        const e = all.find(x => x.key === key.toLowerCase());
        settings[field] = e ? e.value : '';
    }
    const model = { settings };
    for (const [field, prefix] of Object.entries(LISTS)) {
        // like DBPro: from 1 up to the first missing or empty entry
        const byNumber = new Map();
        for (const e of all) {
            const n = listNumber(e.key, prefix);
            if (n > 0)
                byNumber.set(n, e.value);
        }
        const list = [];
        for (let n = 1; byNumber.has(n) && byNumber.get(n) !== ''; n++)
            list.push(byNumber.get(n));
        model[field] = list;
    }
    return model;
}

/**
 * The text with one setting changed: in place if the key is there, else added at the end
 * (an empty value is kept as "key=", the way DBPro's editor writes unset fields).
 */
function setValue(text, field, value) {
    const key = KEYS[field];
    if (!key)
        throw new Error(`unknown setting ${field}`);
    value = String(value).replace(/[\r\n]+/g, ' ').trim();
    const nl = lineBreak(text);
    const lines = text.split(/\r?\n/);
    const found = entries(text).find(e => e.key === key.toLowerCase());
    if (found) {
        lines[found.line] = `${found.name}=${value}`;
        return lines.join(nl);
    }
    return appendLines(lines, [`${key}=${value}`], nl);
}

/** The text with a numbered list replaced, where the old list was (else at the end). */
function setList(text, field, values) {
    const prefix = LISTS[field];
    if (!prefix)
        throw new Error(`unknown list ${field}`);
    const nl = lineBreak(text);
    const lines = text.split(/\r?\n/);
    const old = entries(text).filter(e => listNumber(e.key, prefix) > 0).map(e => e.line);
    const fresh = values.map(v => String(v).replace(/[\r\n]+/g, ' ').trim()).filter(v => v !== '')
        .map((v, i) => `${prefix}${i + 1}=${v}`);
    if (old.length === 0)
        return fresh.length > 0 ? appendLines(lines, fresh, nl) : text;
    const out = [];
    lines.forEach((line, i) => {
        if (i === old[0])
            out.push(...fresh);
        else if (!old.includes(i))
            out.push(line);
    });
    return out.join(nl);
}

/** Lines added at the end, before the final line break. */
function appendLines(lines, added, nl) {
    const last = lines.length > 0 && lines[lines.length - 1] === '' ? lines.length - 1 : lines.length;
    lines.splice(last, 0, ...added);
    if (lines[lines.length - 1] !== '')
        lines.push('');
    return lines.join(nl);
}

/** A resolution: "800x600" or "800x600x32"; null if it is not one. */
function parseResolution(value) {
    const m = /^\s*(\d+)\s*x\s*(\d+)\s*(?:x\s*(\d+))?\s*$/i.exec(value || '');
    return m ? { width: Number(m[1]), height: Number(m[2]), depth: m[3] ? Number(m[3]) : 0 } : null;
}

/** A new project's text, like the DBPro editor's. */
function newProject(main, title) {
    return [
        '; **** Dark BASIC Professional Project File ****',
        'version=DBP1.00',
        `project name=${title}`,
        '',
        '; **** Executable Information  ***',
        'build type=exe',
        `executable=${title}.exe`,
        '',
        '; **** display mode information ****',
        `app title=${title}`,
        '; graphics mode options: fullscreen, window, desktop,fulldesktop, hidden',
        'graphics mode=window',
        'fullscreen resolution=800x600x32',
        'window resolution=800x600',
        '',
        '; **** source file information ****',
        `main=${main}`,
        '',
    ].join('\r\n');
}

module.exports = { KEYS, LISTS, GRAPHICS_MODES, entries, read, setValue, setList, parseResolution, newProject };
