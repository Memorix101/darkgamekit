// The DarkBASIC Professional help (docs/DBPro in the DarkGameKit checkout) in a VS Code panel.
// Links between help pages stay in the panel, example programs open in the editor and web
// links in the browser.
'use strict';
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');

/**
 * Rewrites a help page for a webview: resource paths (images, backgrounds) become webview
 * URIs, links report their target to the extension, and the page keeps its own colours.
 * toResource(absolutePath) gives a webview URI string.
 */
function rewritePage(html, pageFile, toResource, cspSource) {
    const dir = path.dirname(pageFile);
    const nonce = crypto.randomBytes(16).toString('hex');
    const resolve = ref => path.resolve(dir, decodeURIComponent(ref.replace(/\\/g, '/')));
    html = html.replace(/\b(src|background)\s*=\s*"([^"]*)"/gi, (all, attr, ref) => {
        if (/^[a-z]+:/i.test(ref) || ref === '')
            return all;
        return `${attr}="${toResource(resolve(ref))}"`;
    });
    html = html.replace(/\bhref\s*=\s*"([^"]*)"/gi, (all, ref) =>
        `href="#" data-target="${ref.replace(/"/g, '&quot;')}"`);
    const head = [
        `<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src ${cspSource} https: data:; style-src ${cspSource} 'unsafe-inline'; script-src 'nonce-${nonce}';">`,
        // the pages were made for black text on a light background, whatever the editor's theme
        '<style>html, body { background-color: #ffffff; color: #000000; } a { color: #0d4283; }</style>',
    ].join('\n');
    const script = `<script nonce="${nonce}">
const vscode = acquireVsCodeApi();
document.addEventListener('click', e => {
    const a = e.target.closest('a[data-target]');
    if (!a) return;
    e.preventDefault();
    vscode.postMessage({ target: a.getAttribute('data-target') });
});
</script>`;
    html = /<head>/i.test(html) ? html.replace(/<head>/i, `<head>\n${head}`) : `${head}\n${html}`;
    html = /<\/body>/i.test(html) ? html.replace(/<\/body>/i, `${script}\n</body>`) : html + script;
    return html;
}

/** What a link of a help page points to: { kind: 'page'|'file'|'web'|'none', target }. */
function resolveLink(ref, pageFile) {
    if (!ref || ref.startsWith('#'))
        return { kind: 'none' };
    if (/^(https?|mailto):/i.test(ref))
        return { kind: 'web', target: ref };
    const clean = decodeURIComponent(ref.replace(/\\/g, '/').replace(/#.*$/, ''));
    const target = path.resolve(path.dirname(pageFile), clean);
    if (/\.html?$/i.test(target))
        return { kind: 'page', target };
    return { kind: 'file', target };
}

/** The help panel (one, reused). vscode is the VS Code API. */
class HelpPanel {
    constructor(vscode) {
        this.vscode = vscode;
        this.panel = null;
        this.page = null;
        this.helpRoot = null;
    }

    show(helpRoot, pageFile) {
        const vscode = this.vscode;
        this.helpRoot = helpRoot;
        if (!this.panel) {
            this.panel = vscode.window.createWebviewPanel('darkbasicHelp', 'DarkBASIC Help',
                { viewColumn: vscode.ViewColumn.Beside, preserveFocus: true },
                { enableScripts: true, localResourceRoots: [vscode.Uri.file(helpRoot)] });
            this.panel.onDidDispose(() => { this.panel = null; });
            this.panel.webview.onDidReceiveMessage(m => this.follow(m.target));
        } else
            this.panel.reveal(undefined, true);
        this.load(pageFile);
    }

    load(pageFile) {
        let html;
        try {
            html = fs.readFileSync(pageFile, 'latin1');
        } catch {
            this.vscode.window.showWarningMessage(`DarkBASIC help page not found: ${pageFile}`);
            return;
        }
        this.page = pageFile;
        const webview = this.panel.webview;
        const title = /<b>\s*([^<]+?)\s*<\/b>/i.exec(html.slice(html.search(/Function Head|<body/i)));
        this.panel.title = title ? `Help: ${title[1].trim()}` : 'DarkBASIC Help';
        webview.html = rewritePage(html, pageFile, p => webview.asWebviewUri(this.vscode.Uri.file(p)).toString(),
            webview.cspSource);
    }

    follow(ref) {
        const vscode = this.vscode;
        const link = resolveLink(ref, this.page);
        if (link.kind === 'page')
            this.load(link.target);
        else if (link.kind === 'web')
            vscode.env.openExternal(vscode.Uri.parse(link.target));
        else if (link.kind === 'file') {
            if (/\.(dba|dbpro|txt)$/i.test(link.target))
                vscode.window.showTextDocument(vscode.Uri.file(link.target), { viewColumn: vscode.ViewColumn.One });
            else
                vscode.env.openExternal(vscode.Uri.file(link.target));
        }
    }
}

module.exports = { rewritePage, resolveLink, HelpPanel };
