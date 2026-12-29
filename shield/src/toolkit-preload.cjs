'use strict';
const { contextBridge, ipcRenderer } = require('electron');

const call = (channel) => (...args) => ipcRenderer.invoke(channel, ...args);
const on = (channel) => (callback) => {
    const handler = (_e, payload) => callback(payload);
    ipcRenderer.on(channel, handler);
    return () => ipcRenderer.removeListener(channel, handler);
};

contextBridge.exposeInMainWorld('shield', {
    lang: ipcRenderer.sendSync('tk:lang'),
    overview: call('tk:overview'), elevate: call('tk:admin:elevate'),
    update: { start: call('tk:upd:start'), check: call('tk:upd:check'), auto: call('tk:upd:auto'), download: call('tk:upd:download') },
    clean: { scan: call('tk:clean:scan'), run: call('tk:clean:run') },
    perf: { stats: call('tk:perf:stats'), procs: call('tk:perf:procs'), kill: call('tk:perf:kill'), plans: call('tk:perf:plans'), setPlan: call('tk:perf:setplan') },
    startup: { list: call('tk:startup:list'), toggle: call('tk:startup:toggle') },
    tweaks: { list: call('tk:tweaks:list'), apply: call('tk:tweaks:apply'), restore: call('tk:tweaks:restore') },
    boost: { status: call('tk:boost:status'), candidates: call('tk:boost:candidates'), on: call('tk:boost:on'), off: call('tk:boost:off') },
    agent: { state: call('tk:agent:state'), programs: call('tk:agent:programs'), config: call('tk:agent:config'), rule: call('tk:agent:rule'), unrule: call('tk:agent:unrule') },
    hw: { identify: call('tk:hw:identify'), sample: call('tk:hw:sample') },
    disk: { images: call('tk:disk:images'), big: call('tk:disk:big'), dups: call('tk:disk:dups'), cancel: call('tk:disk:cancel'), trash: call('tk:disk:trash'), reveal: call('tk:disk:reveal') },
    hash: { pick: call('tk:hash:pick'), compare: call('tk:hash:compare') },
    av: {
        scan: call('tk:av:scan'), cancel: call('tk:av:cancel'), quarantine: call('tk:av:quarantine'), qlist: call('tk:av:qlist'), restore: call('tk:av:restore'), qdelete: call('tk:av:qdelete'),
        reveal: call('tk:av:reveal'), vt: call('tk:av:vt'), vtOpen: call('tk:vt:open'), vtState: call('tk:vt:state'), vtSet: call('tk:vt:set'),
        system: call('tk:av:system'), trust: call('tk:av:trust'), tlist: call('tk:av:tlist'), untrust: call('tk:av:untrust'),
        defStatus: call('tk:def:status'), defUpdate: call('tk:def:update'), defScan: call('tk:def:scan'), defHistory: call('tk:def:history'),
        guardGet: call('tk:guard:get'), guardSet: call('tk:guard:set'),
        onEvent: on('tk:av:event'), onGuardThreat: on('tk:guard:threat'),
    },
    audit: { run: call('tk:audit:run'), fix: call('tk:audit:fix'), last: call('tk:audit:last') },
    ports: { list: call('tk:ports:list'), block: call('tk:ports:block'), unblock: call('tk:ports:unblock') },
    ip: { list: call('tk:ip:list'), block: call('tk:ip:block'), unblock: call('tk:ip:unblock') },
    lan: { start: call('tk:lan:start'), stop: call('tk:lan:stop'), read: call('tk:lan:read'), devices: call('tk:lan:devices'), ports: call('tk:lan:ports'), wake: call('tk:lan:wake'), inventory: call('tk:lan:inventory'), save: call('tk:lan:save') },
    block: { list: call('tk:block:list'), add: call('tk:block:add'), remove: call('tk:block:remove') },
    net: { snapshot: call('tk:net:snapshot'), flushDns: call('tk:net:flushdns') },
    pw: { gen: call('tk:pw:gen'), strength: call('tk:pw:strength'), pwned: call('tk:pw:pwned') },
    x: { programs: call('tk:x:programs'), uninstall: call('tk:x:uninstall'), health: call('tk:x:health'), optimize: call('tk:x:optimize'), battery: call('tk:x:battery') },
    backup: { state: call('tk:backup:state'), add: call('tk:backup:add'), remove: call('tk:backup:remove'), dest: call('tk:backup:dest'), run: call('tk:backup:run'), cancel: call('tk:backup:cancel'), open: call('tk:backup:open'), onEvent: on('tk:backup:event') },
    remote: { state: call('tk:remote:state'), open: call('tk:remote:open'), stop: call('tk:remote:stop') },
    repair: { state: call('tk:repair:state'), open: call('tk:repair:open') },
    copy: call('tk:copy'),
    sys: { state: call('tk:sys:state'), set: call('tk:sys:set') },
    onSection: on('tk:section'), onRun: on('tk:run'), onExtScan: on('tk:ext-scan'),
});
