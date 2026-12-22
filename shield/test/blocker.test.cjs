'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { normalize, hostsWith, firefoxPattern } = require('../src/tools/blocker.cjs');

test('site addresses are normalized and junk is refused', () => {
    assert.deepStrictEqual(normalize('https://www.Example.com/a/b/'), { host: 'example.com', path: '/a/b' });
    assert.deepStrictEqual(normalize('example.com'), { host: 'example.com', path: '' });
    for (const bad of ['', 'localhost', 'a b.com', 'file:///c:/x', '10.0.0.1', 'x.com\n0.0.0.0 y.com']) assert.strictEqual(normalize(bad), null, bad);
});

test('the hosts file keeps foreign lines and our block is replaced, not piled up', () => {
    const original = '# mine\r\n127.0.0.1 localhost\r\n';
    const once = hostsWith(original, [{ host: 'a.com', path: '' }, { host: 'b.com', path: '/x' }]);
    assert.ok(once.includes('0.0.0.0 a.com') && once.includes('0.0.0.0 www.a.com') && !once.includes('b.com'));
    assert.strictEqual(hostsWith(once, [{ host: 'a.com', path: '' }, { host: 'b.com', path: '/x' }]), once);
    assert.strictEqual(hostsWith(once, []), original);
    assert.strictEqual(firefoxPattern({ host: 'b.com', path: '/x' }), '*://*.b.com/x*');
});
