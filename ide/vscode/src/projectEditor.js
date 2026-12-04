// The project settings form: a custom editor for .dbpro files (DBPro's project panel). The form
// (media/project-form.js) shows the settings and sends changes; they become edits of the
// project's text document, so saving, undo and the text view work as for any file.
'use strict';
const path = require('path');
const project = require('./project');

const VIEW_TYPE = 'darkbasic.projectSettings';

/** A path for the project file: relative to base when inside it, with DBPro's backslashes on Windows. */
function relativePath(file, base) {
    const relative = path.relative(base, file);
    const inside = relative !== '' && !relative.startsWith('..') && !path.isAbsolute(relative);
    const result = inside ? relative : file;
    return process.platform === 'win32' ? result.replace(/\//g, '\\') : result;
}

/** The media root of a project: media root path= (relative to the project) or the project's folder. */
function mediaFolder(projectFile, model) {
    const folder = path.dirname(projectFile);
    const root = model.settings.mediaRoot;
    return root ? path.resolve(folder, root) : folder;
}

class ProjectEditorProvider {
    constructor(vscode, extensionPath) {
        this.vscode = vscode;
        this.extensionPath = extensionPath;
    }

    resolveCustomTextEditor(document, panel) {
        const vscode = this.vscode;
        const media = vscode.Uri.file(path.join(this.extensionPath, 'media'));
        panel.webview.options = { enableScripts: true, localResourceRoots: [media] };
        panel.webview.html = this.html(panel.webview, media);

        const send = () => panel.webview.postMessage({
            type: 'model',
            model: project.read(document.getText()),
            file: path.basename(document.fileName),
            modes: project.GRAPHICS_MODES,
        });
        const changed = vscode.workspace.onDidChangeTextDocument(e => {
            if (e.document.uri.toString() === document.uri.toString())
                send();
        });
        panel.onDidDispose(() => changed.dispose());
        panel.webview.onDidReceiveMessage(message => this.receive(document, message, send));
    }

    async receive(document, message, send) {
        const vscode = this.vscode;
        switch (message.type) {
            case 'ready':
                send();
                break;
            case 'set':
                await this.replace(document, project.setValue(document.getText(), message.field, message.value));
                break;
            case 'list':
                await this.replace(document, project.setList(document.getText(), message.field, message.values));
                break;
            case 'browse':
                await this.browse(document, message.what);
                break;
            case 'text':
                await vscode.commands.executeCommand('vscode.openWith', document.uri, 'default');
                break;
        }
    }

    /** The whole document's text replaced (one undo step). */
    async replace(document, text) {
        if (text === document.getText())
            return;
        const vscode = this.vscode;
        const edit = new vscode.WorkspaceEdit();
        const all = new vscode.Range(0, 0, document.lineCount, 0);
        edit.replace(document.uri, document.validateRange(all), text);
        await vscode.workspace.applyEdit(edit);
    }

    /** A file or folder picked for a setting, written relative to the project (or media root). */
    async browse(document, what) {
        const vscode = this.vscode;
        const folder = path.dirname(document.fileName);
        const model = project.read(document.getText());
        const root = mediaFolder(document.fileName, model);
        const kinds = {
            main: { filters: { 'DarkBASIC program': ['dba'] }, title: 'The main program' },
            include: { filters: { 'DarkBASIC program': ['dba'] }, title: 'Files to include', many: true },
            icon: { filters: { Icon: ['ico'] }, title: 'The program\'s icon' },
            media: { filters: { 'All files': ['*'] }, title: 'Media to export with the program', many: true, base: root },
            mediaRoot: { folders: true, title: 'The folder the media paths start from' },
        };
        const kind = kinds[what];
        if (!kind)
            return;
        const picked = await vscode.window.showOpenDialog({
            canSelectFiles: !kind.folders, canSelectFolders: !!kind.folders, canSelectMany: !!kind.many,
            filters: kind.filters, title: kind.title, defaultUri: vscode.Uri.file(kind.base || folder),
        });
        if (!picked || picked.length === 0)
            return;
        const files = picked.map(u => u.fsPath);
        let text = document.getText();
        if (what === 'include')
            text = project.setList(text, 'includes', [...model.includes, ...files.map(f => relativePath(f, folder))]);
        else if (what === 'media') {
            const outside = files.filter(f => relativePath(f, root) === f);
            if (outside.length > 0)
                vscode.window.showWarningMessage(`Media must be inside the media root (${root}); ${outside.length} file(s) were not added.`);
            const added = files.filter(f => !outside.includes(f)).map(f => relativePath(f, root));
            text = project.setList(text, 'media', [...model.media, ...added.filter(a => !model.media.includes(a))]);
        } else if (what === 'mediaRoot') {
            const value = relativePath(files[0], folder);
            text = project.setValue(text, 'mediaRoot', value === files[0] ? value : value + path.sep);
        } else
            text = project.setValue(text, what, relativePath(files[0], folder));
        await this.replace(document, text);
    }

    html(webview, media) {
        const uri = name => webview.asWebviewUri(this.vscode.Uri.joinPath(media, name));
        const csp = `default-src 'none'; style-src ${webview.cspSource}; script-src ${webview.cspSource};`;
        return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="${csp}">
<meta name="viewport" content="width=device-width, initial-scale=1">
<link rel="stylesheet" href="${uri('project-form.css')}">
<title>Project Settings</title>
</head>
<body>
<main id="form" aria-busy="true"></main>
<script src="${uri('project-form.js')}"></script>
</body>
</html>`;
    }
}

module.exports = { ProjectEditorProvider, VIEW_TYPE, relativePath, mediaFolder };
