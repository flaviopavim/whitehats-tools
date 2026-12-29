'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { newer, valid } = require('../src/tools/update.cjs');

test('update: only real version numbers are compared', () => {
    assert.ok(valid('2.8.0'));
    for (const bad of ['', '<!DOCTYPE html>', '2', '2.8.0-beta', '2..8']) assert.ok(!valid(bad), bad);
    assert.ok(newer('2.10.0', '2.9.0'));
    assert.ok(newer('3.0', '2.9.9'));
    assert.ok(!newer('2.8.0', '2.8.0'));
    assert.ok(!newer('2.7.0', '2.8.0'));
    assert.ok(!newer('error', '2.8.0'));
});
