'use strict';
const test = require('node:test');
const assert = require('node:assert');
const project = require('../src/project');

const sample = [
    '; **** Dark BASIC Professional Project File ****',
    'version=DBP1.00',
    'app title=My Game',
    '; graphics mode options: fullscreen, window, desktop,fulldesktop, hidden',
    'graphics mode=fulldesktop',
    'window resolution=640x480',
    'media root path=',
    'media1=gfx\\*.png',
    'media2=snd\\boom.wav',
    'media4=after a gap.png',
    'main=game.dba',
    'include1=util.dba',
    '',
].join('\r\n');

test('a project is read', () => {
    const model = project.read(sample);
    assert.strictEqual(model.settings.title, 'My Game');
    assert.strictEqual(model.settings.graphicsMode, 'fulldesktop');
    assert.strictEqual(model.settings.main, 'game.dba');
    assert.strictEqual(model.settings.icon, '');
    // like DBPro, the list ends at the first missing number
    assert.deepStrictEqual(model.media, ['gfx\\*.png', 'snd\\boom.wav']);
    assert.deepStrictEqual(model.includes, ['util.dba']);
});

test('a setting changes in place and keeps the rest', () => {
    const text = project.setValue(sample, 'graphicsMode', 'window');
    assert.match(text, /\r\ngraphics mode=window\r\n/);
    assert.strictEqual(text.split('\r\n').length, sample.split('\r\n').length);
    assert.match(text, /; graphics mode options/);
    const added = project.setValue(sample, 'icon', 'game.ico');
    assert.ok(added.endsWith('include1=util.dba\r\nicon1=game.ico\r\n'));
    assert.strictEqual(project.read(added).settings.icon, 'game.ico');
    assert.match(project.setValue(sample, 'title', 'two\r\nlines'), /app title=two lines\r\n/);
});

test('a list is rewritten where it was', () => {
    const text = project.setList(sample, 'media', ['a.png', 'b\\*.*']);
    assert.match(text, /media root path=\r\nmedia1=a\.png\r\nmedia2=b\\\*\.\*\r\nmain=game\.dba/);
    assert.doesNotMatch(text, /media4/);
    assert.deepStrictEqual(project.read(text).media, ['a.png', 'b\\*.*']);
    const none = project.setList(sample, 'media', []);
    assert.deepStrictEqual(project.read(none).media, []);
    assert.match(none, /media root path=\r\nmain=game\.dba/);
    const fresh = project.setList('main=a.dba\n', 'includes', ['b.dba', 'c.dba']);
    assert.strictEqual(fresh, 'main=a.dba\ninclude1=b.dba\ninclude2=c.dba\n');
});

test('resolutions are read', () => {
    assert.deepStrictEqual(project.parseResolution('800x600'), { width: 800, height: 600, depth: 0 });
    assert.deepStrictEqual(project.parseResolution('1024 x 768 x 32'), { width: 1024, height: 768, depth: 32 });
    assert.strictEqual(project.parseResolution('big'), null);
});

test('a new project reads back', () => {
    const model = project.read(project.newProject('game.dba', 'Game'));
    assert.strictEqual(model.settings.main, 'game.dba');
    assert.strictEqual(model.settings.graphicsMode, 'window');
    assert.strictEqual(model.settings.executable, 'Game.exe');
});
