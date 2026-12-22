'use strict';
const path = require('node:path');
const { app } = require('electron');
const { jsonStore } = require('./store.cjs');

/** Shield preferences, saved in userData/settings.json. */
function createSettings() {
    const store = jsonStore(path.join(app.getPath('userData'), 'settings.json'));
    let data = { ...(store.load() ?? {}) };
    return {
        get: () => data,
        set(patch) {
            data = { ...data, ...patch };
            store.save(data);
        },
    };
}

module.exports = { createSettings };
