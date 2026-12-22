'use strict';
/**
 WhiteHats Shield heuristic engine: inspects the content/name of a file and returns scored findings.
 * It is NOT a signature antivirus: it complements Microsoft Defender, which remains the real-time
 * protection engine. Verdicts say "suspicious", never certainty.
 * * The attack chains below are deliberately assembled from pieces, so that this source code does not
 * trigger antivirus software (Defender included) when it is packaged or scanned.
 */
const path = require('node:path');

const re = (parts, flags = 'i') => new RegExp(Array.isArray(parts) ? parts.join('') : parts, flags);

// EICAR (industry standard test file, harmless), in pieces.
const EICAR = ['X5O!P%@AP[4\\PZX54(P^)7CC)7}$', 'EICAR-STANDARD-ANTIVIRUS', '-TEST-FILE!$H+H*'].join('');

const EXEC_EXT = new Set(['.exe', '.dll', '.scr', '.com', '.pif', '.sys', '.cpl', '.msi', '.ocx']);
const SCRIPT_EXT = new Set(['.bat', '.cmd', '.ps1', '.psm1', '.vbs', '.vbe', '.js', '.jse', '.wsf', '.wsh', '.hta', '.reg', '.sct', '.jar']);
const OFFICE_MACRO_EXT = new Set(['.docm', '.xlsm', '.pptm', '.dotm', '.xlam', '.xlsb']);
const OFFICE_EXT = new Set(['.doc', '.xls', '.ppt', '.docx', '.xlsx', '.pptx', '.rtf']);
const DOC_DECOY_EXT = ['pdf', 'doc', 'docx', 'xls', 'xlsx', 'ppt', 'pptx', 'txt', 'jpg', 'jpeg', 'png', 'mp3', 'mp4', 'zip', 'rar'];
const SCANNABLE_EXT = new Set([...EXEC_EXT, ...SCRIPT_EXT, ...OFFICE_MACRO_EXT, '.lnk', '.iso', '.img', '.inf']);

/** Rules over script text. [id, regex, points, description] */
const SCRIPT_RULES = [
    ['ps_encoded', re(['powershell[^\\n]{0,80}\\s-(?:e|en|enc|enco|encod|encode|encoded)(?:c|co|com|comm|comma|comman|command)?\\s+[A-Za-z0-9+/=]{40,}']), 40, 'PowerShell with a Base64 encoded command'],
    ['ps_download_exec', re(['(?:iex|invoke-expression)[^\\n]{0,160}(?:downloadstring|downloadfile|net\\.webclient|invoke-webrequest|iwr)|(?:downloadstring|net\\.webclient)[^\\n]{0,160}(?:iex|invoke-expression)']), 55, 'Downloads and runs code from the internet (PowerShell)'],
    ['ps_b64_invoke', re(['frombase64string[^\\n]{0,200}(?:invoke|iex|assembly)']), 30, 'Decodes Base64 and runs it in memory'],
    ['ps_hidden', re(['-w(?:indowstyle)?\\s+hidden|-nop(?:rofile)?\\s+-(?:w|ep|exec)[^\\n]{0,40}bypass']), 12, 'Hidden PowerShell / bypassing the execution policy'],
    ['amsi_bypass', re(['amsi', 'initfailed|amsi', 'utils|amsi', 'scanbuffer']), 60, 'Attempt to disable AMSI (script protection)'],
    ['cred_dump', re(['seku', 'rlsa::|mimi', 'katz|lsass[^\\n]{0,40}(?:minidump|comsvcs)|comsvcs\\.dll[^\\n]{0,40}minidump']), 85, 'Credential theft tool/technique'],
    ['certutil_dl', re(['certutil[^\\n]{0,60}-(?:urlcache|verifyctl)[^\\n]{0,40}-?(?:split|f)\\b']), 45, 'certutil used to download files'],
    ['bitsadmin_dl', re(['bitsadmin[^\\n]{0,40}/transfer']), 30, 'bitsadmin used to download files'],
    ['regsvr_remote', re(['regsvr32[^\\n]{0,60}/i:https?://']), 60, 'regsvr32 carregando script remoto'],
    ['mshta_remote', re(['mshta(?:\\.exe)?\\s+(?:https?:|vbscript:|javascript:)']), 50, 'mshta running remote/inline content'],
    ['shadow_delete', re(['(?:vssadmin[^\\n]{0,30}delete\\s+shadows|wmic[^\\n]{0,30}shadowcopy[^\\n]{0,10}delete|wbadmin[^\\n]{0,20}delete\\s+(?:catalog|backup))']), 80, 'Deletes shadow copies/backups (ransomware pattern)'],
    ['bcdedit_recovery', re(['bcdedit[^\\n]{0,60}(?:recoveryenabled\\s+no|bootstatuspolicy\\s+ignoreallfailures)']), 60, 'Disables Windows recovery (ransomware pattern)'],
    ['defender_off', re(['(?:set-mppreference[^\\n]{0,60}-disable(?:realtimemonitoring|behaviormonitoring|ioavprotection)\\s+\\$?true|add-mppreference[^\\n]{0,30}-exclusionpath)']), 55, 'Disables or adds exclusions to Windows Defender'],
    ['vbs_dropper', re(['createobject\\(["\']?(?:msxml2\\.xmlhttp|microsoft\\.xmlhttp|winhttp\\.winhttprequest)[^\\n]*[\\s\\S]{0,600}(?:adodb\\.stream|savetofile)']), 50, 'VBS script that downloads and writes a file (dropper)'],
    ['wsh_shell_run', re(['wscript\\.shell[\\s\\S]{0,300}\\.(?:run|exec)\\([^)]*(?:powershell|cmd(?:\\.exe)?\\s*/c|mshta|certutil)']), 30, 'Script que dispara PowerShell/cmd'],
    ['reverse_shell', re(['(?:new-object\\s+net\\.sockets\\.tcpclient|socket\\.socket\\([^)]*\\)[\\s\\S]{0,200}(?:subprocess|os\\.dup2)|/dev/tcp/\\d)']), 55, 'Reverse shell pattern'],
    ['reg_run_persist', re(['(?:reg\\s+add|new-itemproperty)[^\\n]{0,120}\\\\currentversion\\\\run(?:once)?\\b']), 20, 'Creates persistence at Windows startup'],
    ['eval_obfuscation', re(['(?:eval|unescape|string\\.fromcharcode)\\([^\\n]{0,40}(?:unescape|fromcharcode|atob)\\([^\\n]{200,}']), 30, 'JavaScript muito ofuscado'],
];

/** PE imports that together indicate injection/spying behaviour. */
const API_GROUPS = [
    ['pe_injection', ['VirtualAllocEx', 'WriteProcessMemory', 'CreateRemoteThread', 'NtUnmapViewOfSection', 'QueueUserAPC', 'SetThreadContext', 'NtWriteVirtualMemory'], 3, 40, 'APIs for injecting code into other processes'],
    ['pe_keylog', ['SetWindowsHookEx', 'GetAsyncKeyState', 'GetKeyboardState', 'GetForegroundWindow'], 3, 28, 'Typical keylogger APIs'],
    ['pe_downloader', ['URLDownloadToFile', 'InternetOpenUrl', 'InternetReadFile', 'WinExec', 'ShellExecute'], 3, 20, 'Download and execute APIs'],
    ['pe_antidebug', ['IsDebuggerPresent', 'CheckRemoteDebuggerPresent', 'NtQueryInformationProcess', 'OutputDebugString'], 3, 15, 'Anti-debugging techniques'],
    ['pe_crypto_ransom', ['CryptEncrypt', 'CryptGenKey', 'CryptAcquireContext', 'FindFirstFile', 'FindNextFile', 'MoveFileEx'], 5, 15, 'API combination common in ransomware'],
];

function shannon(buf) {
    if (!buf.length) return 0;
    const counts = new Uint32Array(256);
    for (let i = 0; i < buf.length; i++) counts[buf[i]]++;
    let h = 0;
    for (let i = 0; i < 256; i++) {
        if (!counts[i]) continue;
        const p = counts[i] / buf.length;
        h -= p * Math.log2(p);
    }
    return h;
}

/** Reads the PE header: sections and entropy. Returns null if it is not a valid PE. */
function parsePE(buf) {
    if (buf.length < 0x100 || buf[0] !== 0x4d || buf[1] !== 0x5a) return null;
    const peOff = buf.readUInt32LE(0x3c);
    if (peOff < 0 || peOff + 24 > buf.length || buf.toString('latin1', peOff, peOff + 4) !== 'PE\0\0') return null;
    const nSections = buf.readUInt16LE(peOff + 6);
    const optSize = buf.readUInt16LE(peOff + 20);
    const secStart = peOff + 24 + optSize;
    const sections = [];
    for (let i = 0; i < Math.min(nSections, 96); i++) {
        const o = secStart + i * 40;
        if (o + 40 > buf.length) break;
        const name = buf.toString('latin1', o, o + 8).replace(/\0.*$/, '');
        const rawSize = buf.readUInt32LE(o + 16);
        const rawPtr = buf.readUInt32LE(o + 20);
        const flags = buf.readUInt32LE(o + 36);
        const data = rawPtr < buf.length ? buf.subarray(rawPtr, Math.min(buf.length, rawPtr + Math.min(rawSize, 4 * 1024 * 1024))) : Buffer.alloc(0);
        sections.push({ name, rawSize, entropy: data.length > 512 ? shannon(data) : 0, executable: Boolean(flags & 0x20000000), writable: Boolean(flags & 0x80000000) });
    }
    return { sections, isDll: Boolean(buf.readUInt16LE(peOff + 22) & 0x2000) };
}

const USER_WRITABLE = /\\(?:appdata|temp|downloads|desktop|users\\public|programdata)\\/i;
const TEMP_LIKE = /\\(?:appdata\\local\\temp|windows\\temp|downloads)\\/i;

/** Detection by name/path (cheap, without reading the file). */
function analyzeName(file) {
    const findings = [];
    const base = path.basename(file);
    const ext = path.extname(base).toLowerCase();
    if (/[‮‭]/.test(base)) findings.push({ id: 'rtl_override', score: 60, text: 'Name uses a right-to-left override (RTLO) character to hide the real extension' });
    const dbl = base.toLowerCase().match(/\.([a-z0-9]{2,5})(?:\s+)?\.(exe|scr|com|pif|bat|cmd|vbs|js|jse|wsf|hta|ps1)$/);
    if (dbl && DOC_DECOY_EXT.includes(dbl[1])) findings.push({ id: 'double_ext', score: 45, text: `Double extension (.${dbl[1]}.${dbl[2]}) disguising an executable` });
    if (/\s{8,}\.(?:exe|scr|bat|cmd)$/i.test(base)) findings.push({ id: 'space_pad', score: 35, text: 'Name padded with spaces to hide the extension' });
    if (base.toLowerCase() === 'autorun.inf' && /^[a-z]:\\autorun\.inf$/i.test(file)) findings.push({ id: 'autorun_inf', score: 30, text: 'autorun.inf at the drive root (classic USB propagation vector)' });
    return { findings, ext, base };
}

/**
 Analyzes a file. `buf` = beginning of the file (up to a few MB); `size` = real size.
 * @returns {{ score:number, verdict:'clean'|'suspicious'|'malicious', findings:{id:string,score:number,text:string}[], kind:string, pe?:object }}
 */
function analyze(file, buf, size = buf.length) {
    const { findings, ext } = analyzeName(file);
    let kind = 'other';

    if (size <= 4096 && buf.includes(Buffer.from(EICAR, 'latin1'))) {
        findings.push({ id: 'eicar', score: 100, text: 'EICAR test file (industry standard; harmless, but detected on purpose)' });
    }

    const pe = EXEC_EXT.has(ext) || (buf[0] === 0x4d && buf[1] === 0x5a) ? parsePE(buf) : null;
    if (pe) {
        kind = pe.isDll ? 'dll' : 'exe';
        const flat = buf.toString('latin1');
        for (const [id, apis, need, score, text] of API_GROUPS) {
            const hits = apis.filter((a) => flat.includes(a));
            if (hits.length >= need) findings.push({ id, score, text: `${text} (${hits.slice(0, 4).join(', ')})` });
        }
        const packed = pe.sections.filter((s) => s.entropy > 7.3 && s.rawSize > 4096);
        if (packed.length) findings.push({ id: 'high_entropy', score: 18, text: `Section with entropy ${packed[0].entropy.toFixed(2)}/8 (packed or encrypted executable: ${packed[0].name || 'unnamed'})` });
        const rwx = pe.sections.find((s) => s.executable && s.writable);
        if (rwx) findings.push({ id: 'rwx_section', score: 10, text: `Executable and writable section (${rwx.name || 'unnamed'})` });
        const upx = pe.sections.some((s) => /^upx\d?$/i.test(s.name));
        if (upx) findings.push({ id: 'upx', score: 6, text: 'Packed with UPX' });
        if (USER_WRITABLE.test(file) && findings.length) findings.push({ id: 'user_dir_exe', score: 8, text: 'Executable in a user-writable folder (Temp, AppData, Downloads)' });
    } else if (SCRIPT_EXT.has(ext) || ext === '.lnk' || ext === '.inf') {
        kind = ext === '.lnk' ? 'shortcut' : 'script';
        const utf16 = buf.length > 4 && buf.subarray(0, 400).filter((b) => b === 0).length > 100;
        const text = utf16 ? buf.toString('utf16le') : buf.toString('latin1');
        for (const [id, rx, score, desc] of SCRIPT_RULES) if (rx.test(text)) findings.push({ id, score, text: desc });
        if (ext === '.lnk' && /(?:p\0?o\0?w\0?e\0?r\0?s\0?h\0?e\0?l\0?l|c\0?m\0?d\0?\.\0?e\0?x\0?e\0? \0?\/\0?c|m\0?s\0?h\0?t\0?a)/i.test(text) && TEMP_LIKE.test(file)) {
            findings.push({ id: 'lnk_shell', score: 40, text: 'Atalho baixado que dispara PowerShell/cmd/mshta' });
        }
    } else if (OFFICE_MACRO_EXT.has(ext) || (OFFICE_EXT.has(ext) && buf[0] === 0x50 && buf[1] === 0x4b)) {
        kind = 'document';
        if (buf.includes(Buffer.from('vbaProject.bin', 'latin1'))) findings.push({ id: 'office_macro', score: OFFICE_MACRO_EXT.has(ext) ? 22 : 40, text: 'Office document with macros (VBA)' });
    } else if (OFFICE_EXT.has(ext) && buf[0] === 0xd0 && buf[1] === 0xcf) {
        kind = 'document';
        if (/(?:autoopen|document_open|workbook_open|auto_open)/i.test(buf.toString('latin1'))) findings.push({ id: 'office_macro_auto', score: 40, text: 'Office document with an auto-run macro' });
    }

    const score = Math.min(100, findings.reduce((s, f) => s + f.score, 0));
    const verdict = score >= 70 ? 'malicious' : score >= 30 ? 'suspicious' : 'clean';
    return { score, verdict, findings, kind, pe: pe ? { sections: pe.sections.length } : undefined };
}

module.exports = { analyze, analyzeName, parsePE, shannon, EICAR, SCANNABLE_EXT, EXEC_EXT, SCRIPT_EXT };
