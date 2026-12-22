'use strict';
const fs = require('node:fs');
const path = require('node:path');

/** JSON on disk with atomic writes (writes a .tmp and renames it): a power cut cannot corrupt the queue. */
function jsonStore(file) {
    return {
        load() {
            for (const candidate of [file, `${file}.tmp`]) {
                try {
                    return JSON.parse(fs.readFileSync(candidate, 'utf8'));
                } catch {
                    /* try the next one */
                }
            }
            return null;
        },
        save(value) {
            fs.mkdirSync(path.dirname(file), { recursive: true });
            const tmp = `${file}.tmp`;
            fs.writeFileSync(tmp, JSON.stringify(value));
            fs.renameSync(tmp, file);
        },
    };
}

module.exports = { jsonStore };
