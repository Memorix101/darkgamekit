// The project settings form in its webview (see src/projectEditor.js). It shows the model the
// extension sends and sends back each change; the extension edits the .dbpro text.
'use strict';
(function () {
    const vscode = acquireVsCodeApi();
    const form = document.getElementById('form');
    let model = null;
    let modes = [];
    const timers = new Map();

    const MODE_TEXT = {
        window: ['Window', 'A window of the window resolution.'],
        desktop: ['Desktop', 'A window without a border that fills the desktop; the taskbar stays visible.'],
        fulldesktop: ['Full desktop', 'A window without a border that covers the whole screen (DBPro\'s default).'],
        fullscreen: ['Full screen', 'The screen switches to the full screen resolution.'],
        hidden: ['Hidden', 'No window (for programs without graphics).'],
    };

    function el(tag, attributes, ...children) {
        const e = document.createElement(tag);
        for (const [k, v] of Object.entries(attributes || {})) {
            if (k.startsWith('on'))
                e.addEventListener(k.slice(2), v);
            else if (v !== undefined && v !== null && v !== false)
                e.setAttribute(k, v === true ? '' : v);
        }
        for (const c of children)
            e.append(c);
        return e;
    }

    /** Sends a setting after typing stops (and at once when the field loses focus). */
    function sendLater(field, read, wait = 400) {
        clearTimeout(timers.get(field));
        timers.set(field, setTimeout(() => {
            timers.delete(field);
            vscode.postMessage({ type: 'set', field, value: read() });
        }, wait));
    }

    function flush(field, read) {
        if (timers.has(field)) {
            clearTimeout(timers.get(field));
            timers.delete(field);
            vscode.postMessage({ type: 'set', field, value: read() });
        }
    }

    function textField(field, label, hint, browse) {
        const id = `f-${field}`;
        const input = el('input', { id, type: 'text', value: model.settings[field], 'data-field': field, 'data-key': field, spellcheck: 'false' });
        const read = () => input.value;
        input.addEventListener('input', () => sendLater(field, read));
        input.addEventListener('blur', () => flush(field, read));
        const row = el('div', { class: 'row' }, el('label', { for: id }, label), input);
        if (browse)
            row.append(el('button', { type: 'button', onclick: () => vscode.postMessage({ type: 'browse', what: browse }) }, 'Browse…'));
        if (hint)
            row.append(el('p', { class: 'hint' }, hint));
        return row;
    }

    function resolutionField(field, label, withDepth) {
        const value = /^\s*(\d+)\s*x\s*(\d+)\s*(?:x\s*(\d+))?/i.exec(model.settings[field] || '') || [];
        const width = el('input', { type: 'number', min: '1', max: '16384', value: value[1] || '', 'aria-label': `${label} width`, 'data-field': field, 'data-key': `${field}:w` });
        const height = el('input', { type: 'number', min: '1', max: '16384', value: value[2] || '', 'aria-label': `${label} height`, 'data-field': field, 'data-key': `${field}:h` });
        const depth = el('select', { 'aria-label': `${label} colour depth`, 'data-key': `${field}:d` },
            el('option', { value: '16' }, '16 bit'), el('option', { value: '32' }, '32 bit'));
        depth.value = value[3] === '16' ? '16' : '32';
        const read = () => {
            if (!width.value || !height.value)
                return '';
            return `${width.value}x${height.value}${withDepth ? `x${depth.value}` : ''}`;
        };
        for (const input of [width, height]) {
            input.addEventListener('input', () => sendLater(field, read));
            input.addEventListener('blur', () => flush(field, read));
        }
        depth.addEventListener('change', () => vscode.postMessage({ type: 'set', field, value: read() }));
        const row = el('div', { class: 'row' }, el('label', {}, label), width, el('span', { class: 'times' }, '×'), height);
        if (withDepth)
            row.append(depth);
        return row;
    }

    function graphicsMode() {
        const current = (model.settings.graphicsMode || 'window').toLowerCase();
        const group = el('div', { class: 'modes', role: 'radiogroup', 'aria-label': 'Graphics mode' });
        for (const mode of modes) {
            const [name, text] = MODE_TEXT[mode] || [mode, ''];
            const id = `mode-${mode}`;
            group.append(el('div', { class: 'mode' },
                el('input', {
                    type: 'radio', name: 'mode', id, value: mode, checked: mode === current,
                    onchange: () => vscode.postMessage({ type: 'set', field: 'graphicsMode', value: mode }),
                }),
                el('label', { for: id }, el('strong', {}, name), ' ', el('span', { class: 'hint' }, text))));
        }
        return group;
    }

    function list(field, label, browse, hint, pattern) {
        const items = model[field];
        const send = values => vscode.postMessage({ type: 'list', field, values });
        const ul = el('ul', { class: 'list', 'aria-label': label });
        items.forEach((item, i) => {
            const input = el('input', { type: 'text', value: item, 'aria-label': `${label} ${i + 1}`, 'data-key': `${field}:${i}`, spellcheck: 'false' });
            input.addEventListener('change', () => send(items.map((x, j) => (j === i ? input.value : x))));
            ul.append(el('li', {}, input,
                el('button', { type: 'button', title: 'Remove', 'aria-label': `Remove ${item}`, onclick: () => send(items.filter((_, j) => j !== i)) }, 'Remove')));
        });
        if (items.length === 0)
            ul.append(el('li', { class: 'empty' }, 'None.'));
        const buttons = el('div', { class: 'buttons' },
            el('button', { type: 'button', onclick: () => vscode.postMessage({ type: 'browse', what: browse }) }, 'Add Files…'));
        if (pattern) {
            const input = el('input', { type: 'text', placeholder: 'or a pattern, like gfx\\*.png', 'aria-label': 'Media pattern', 'data-key': 'pattern', spellcheck: 'false' });
            const add = () => {
                if (input.value.trim())
                    send([...items, input.value.trim()]);
            };
            input.addEventListener('keydown', e => {
                if (e.key === 'Enter')
                    add();
            });
            buttons.append(input, el('button', { type: 'button', onclick: add }, 'Add Pattern'));
        }
        const section = el('div', { class: 'block' }, el('h3', {}, label), ul, buttons);
        if (hint)
            section.append(el('p', { class: 'hint' }, hint));
        return section;
    }

    function render() {
        // keep the field being typed in
        const focused = document.activeElement;
        const focusedField = focused && focused.getAttribute && focused.getAttribute('data-field');
        const focusedKey = focused && focused.getAttribute && focused.getAttribute('data-key');
        if (focusedField && timers.has(focusedField))
            return;
        const selection = focusedKey && focused.tagName === 'INPUT' && focused.type === 'text'
            ? [focused.selectionStart, focused.selectionEnd] : null;

        form.textContent = '';
        form.append(
            el('header', {},
                el('h1', {}, 'Project Settings'),
                el('button', { type: 'button', class: 'link', onclick: () => vscode.postMessage({ type: 'text' }) }, 'Edit as Text')),
            el('section', {},
                el('h2', {}, 'Program'),
                textField('main', 'Main file', 'The program that runs first.', 'main'),
                list('includes', 'Included files', 'include', 'Compiled with the main file, like #include.'),
                textField('title', 'Window title', null),
                textField('executable', 'Executable name', 'The name of the exported program.')),
            el('section', {},
                el('h2', {}, 'Display'),
                graphicsMode(),
                resolutionField('windowResolution', 'Window resolution', false),
                resolutionField('fullscreenResolution', 'Full screen resolution', true)),
            el('section', {},
                el('h2', {}, 'Media'),
                textField('mediaRoot', 'Media root', 'The folder the media paths start from; empty is the project\'s folder.', 'mediaRoot'),
                list('media', 'Media files', 'media',
                    'Exported with the program, at the same paths. A folder that matches a pattern is searched too. Without a list the export takes the whole program folder.', true)),
            el('section', {},
                el('h2', {}, 'Icon'),
                textField('icon', 'Program icon', 'An .ico file for the executable and its window (Windows).', 'icon')));
        form.removeAttribute('aria-busy');

        if (focusedKey) {
            const again = form.querySelector(`[data-key="${CSS.escape(focusedKey)}"]`);
            if (again) {
                again.focus();
                if (selection)
                    again.setSelectionRange(selection[0], selection[1]);
            }
        }
    }

    window.addEventListener('message', event => {
        const message = event.data;
        if (message.type === 'model') {
            model = message.model;
            modes = message.modes;
            document.title = message.file;
            render();
        }
    });
    vscode.postMessage({ type: 'ready' });
})();
