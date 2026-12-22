'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { group, valid, validAddress } = require('../src/tools/ports.cjs');

test('ports are grouped, marked as blocked and stay listed while blocked', () => {
    const rows = [
        { proto: 'TCP', port: 445, addr: '0.0.0.0', pid: 4 }, { proto: 'TCP', port: 445, addr: '::', pid: 4 },
        { proto: 'TCP', port: 9000, addr: '127.0.0.1', pid: 10, process: 'dev' },
    ];
    const out = group(rows, ['WhiteHats Shield TCP 445', 'WhiteHats Shield UDP 5355', 'Someone else TCP 9000']);
    assert.strictEqual(out.length, 3);
    assert.deepStrictEqual(out.map((p) => [p.proto, p.port, p.blocked, p.reachable]), [['TCP', 445, true, true], ['UDP', 5355, true, false], ['TCP', 9000, false, false]]);
    assert.ok(valid('TCP', 80) && !valid('TCP', 0) && !valid('TCP', 70000) && !valid('ICMP', 1));
});

test('only sensible IP addresses and ranges are blocked', () => {
    assert.strictEqual(validAddress(' 192.168.0.5 '), '192.168.0.5');
    assert.strictEqual(validAddress('203.0.113.0/24'), '203.0.113.0/24');
    for (const bad of ['', '127.0.0.1', '0.0.0.0/0', '10.0.0.0/4', '1.2.3', 'example.com', '1.2.3.4 any', '::1']) assert.strictEqual(validAddress(bad), null, bad);
});
