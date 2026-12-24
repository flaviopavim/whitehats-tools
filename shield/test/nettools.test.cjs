'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { isLocal, validTarget, magicPacket } = require('../src/tools/nettools.cjs');

test('only local addresses are scanned and only safe targets reach a command', () => {
    for (const ip of ['127.0.0.1', '10.1.2.3', '172.31.0.1', '192.168.0.10', '169.254.1.1']) assert.ok(isLocal(ip), ip);
    for (const ip of ['8.8.8.8', '172.32.0.1', '193.168.0.1', 'example.com']) assert.ok(!isLocal(ip), ip);
    assert.ok(validTarget('example.com') && validTarget('192.168.0.1') && validTarget('::1'));
    for (const bad of ['', '-n', '/?', 'a b', 'a&calc', 'a|b', '%PATH%']) assert.ok(!validTarget(bad), bad);
});

test('Wake on LAN magic packet', () => {
    const p = magicPacket('AA:BB:CC:DD:EE:FF');
    assert.strictEqual(p.length, 102);
    assert.strictEqual(p.subarray(96).toString('hex'), 'aabbccddeeff');
    assert.strictEqual(magicPacket('AA:BB:CC'), null);
});
