'use strict';
const { psJson, ps, q } = require('./ps.cjs');

/**
 Persistence inventory: everything that runs by itself (Run/RunOnce, Startup folder, non-Microsoft scheduled tasks,
 * automatic services outside Windows). Each item is checked against the executable's digital signature.
 */
const SCRIPT = String.raw`
function Resolve-Exe([string]$cmd){
  if(-not $cmd){return $null}
  $c=[Environment]::ExpandEnvironmentVariables($cmd.Trim())
  if($c -match '^"([^"]+)"'){ return $Matches[1] }
  if($c -match '^([A-Za-z]:\\.*?\.(?:exe|bat|cmd|ps1|vbs|js|lnk|com|scr|cpl|msi))(\s|$)'){ return $Matches[1] }
  return ($c -split '\s+')[0]
}
$items=New-Object System.Collections.ArrayList
$runKeys=@(
  @{scope='user';hive='HKCU';path='HKCU:\Software\Microsoft\Windows\CurrentVersion\Run';ap='HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run'},
  @{scope='machine';hive='HKLM';path='HKLM:\Software\Microsoft\Windows\CurrentVersion\Run';ap='HKLM:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run'},
  @{scope='machine32';hive='HKLM';path='HKLM:\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Run';ap='HKLM:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run32'},
  @{scope='user_once';hive='HKCU';path='HKCU:\Software\Microsoft\Windows\CurrentVersion\RunOnce';ap=$null},
  @{scope='machine_once';hive='HKLM';path='HKLM:\Software\Microsoft\Windows\CurrentVersion\RunOnce';ap=$null}
)
foreach($k in $runKeys){
  $p=Get-Item -LiteralPath $k.path -ErrorAction SilentlyContinue
  if(-not $p){continue}
  $appr=$null; if($k.ap){ $appr=Get-Item -LiteralPath $k.ap -ErrorAction SilentlyContinue }
  foreach($n in $p.GetValueNames()){
    if(-not $n){continue}
    $cmd=[string]$p.GetValue($n)
    $enabled=$true
    if($appr){ $b=$appr.GetValue($n); if($b -is [byte[]] -and $b.Length -gt 0 -and ($b[0] % 2) -eq 1){$enabled=$false} }
    [void]$items.Add(@{kind='run';scope=$k.scope;name=$n;command=$cmd;exe=(Resolve-Exe $cmd);enabled=$enabled;key=$k.path;approved=$k.ap})
  }
}
$folders=@(@{scope='user';path=[Environment]::GetFolderPath('Startup');ap='HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\StartupFolder'},@{scope='machine';path=[Environment]::GetFolderPath('CommonStartup');ap='HKLM:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\StartupFolder'})
foreach($f in $folders){
  if(-not (Test-Path -LiteralPath $f.path)){continue}
  $appr=Get-Item -LiteralPath $f.ap -ErrorAction SilentlyContinue
  Get-ChildItem -LiteralPath $f.path -File -Force | Where-Object { $_.Name -ne 'desktop.ini' } | ForEach-Object {
    $target=$_.FullName
    if($_.Extension -eq '.lnk'){ try{ $t=(New-Object -ComObject WScript.Shell).CreateShortcut($_.FullName).TargetPath; if($t){$target=$t} }catch{} }
    $enabled=$true
    if($appr){ $b=$appr.GetValue($_.Name); if($b -is [byte[]] -and $b.Length -gt 0 -and ($b[0] % 2) -eq 1){$enabled=$false} }
    [void]$items.Add(@{kind='folder';scope=$f.scope;name=$_.Name;command=$_.FullName;exe=$target;enabled=$enabled;key=$f.path;approved=$f.ap})
  }
}
$tasks=@(Get-ScheduledTask | Where-Object { $_.TaskPath -notlike '\Microsoft\*' -and $_.State -ne 'Disabled' })
foreach($t in $tasks){
  $a=@($t.Actions)[0]
  if(-not $a -or -not $a.Execute){continue}
  $cmd=($a.Execute + ' ' + $a.Arguments).Trim()
  [void]$items.Add(@{kind='task';scope=[string]$t.Principal.RunLevel;name=($t.TaskPath+$t.TaskName);command=$cmd;exe=(Resolve-Exe $a.Execute);enabled=$true;key=$t.TaskPath;approved=$null})
}
$svcs=@(Get-CimInstance Win32_Service | Where-Object { $_.StartMode -eq 'Auto' -and $_.PathName -and $_.PathName -notmatch '(?i)^"?[A-Z]:\\Windows\\' })
foreach($s in $svcs){
  $pn=[string]$s.PathName
  $unq=($pn -notmatch '^"') -and ($pn -match '^[A-Za-z]:\\[^"]*\s[^"]*\.exe') -and (($pn -split '\.exe',2)[0] -match '\s')
  [void]$items.Add(@{kind='service';scope=[string]$s.StartName;name=$s.Name;display=$s.DisplayName;command=$pn;exe=(Resolve-Exe $pn);enabled=($s.State -eq 'Running' -or $true);key='';approved=$null;unquoted=[bool]$unq})
}
$exes=@($items | ForEach-Object { $_.exe } | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -Unique)
$sig=@{}
foreach($e in $exes){ $s=Get-AuthenticodeSignature -LiteralPath $e; $sig[$e]=@{status=[string]$s.Status;publisher=[string]$s.SignerCertificate.Subject} }
foreach($i in $items){
  $i.exists=[bool]($i.exe -and (Test-Path -LiteralPath $i.exe))
  if($i.exe -and $sig.ContainsKey($i.exe)){ $i.sig=$sig[$i.exe] }
}
@{items=@($items)} | ConvertTo-Json -Compress -Depth 5
`;

const SUSPECT_DIR = /\\(?:appdata\\local\\temp|windows\\temp|downloads|users\\public|\$recycle\.bin|programdata)\\/i;
const PUBLISHER_RE = /CN=("[^"]+"|[^,]+)/;

/** Scores and labels a persistence item. Pure (tested). */
function assess(item) {
    const flags = [];
    let risk = 0;
    const exe = String(item.exe ?? '');
    const status = item.sig?.status;
    if (item.exe && !item.exists && item.kind !== 'service') { flags.push('missing'); risk += 10; }
    if (item.exists && status && status !== 'Valid') {
        if (status === 'NotSigned') { flags.push('unsigned'); risk += 15; } else if (status === 'HashMismatch' || status === 'NotTrusted' || status === 'Incompatible') { flags.push('bad_signature'); risk += 40; }
    }
    if (SUSPECT_DIR.test(exe) && status !== 'Valid') { flags.push('odd_location'); risk += 25; }
    if (/(?:powershell|pwsh|wscript|cscript|mshta|cmd)(?:\.exe)?\b/i.test(item.command ?? '') && /(?:-enc|-e\s|-w\s+hidden|http|\.vbs|\.js|\.hta)/i.test(item.command ?? '')) { flags.push('script_launcher'); risk += 35; }
    if (item.unquoted && item.kind === 'service') { flags.push('unquoted_path'); risk += 30; }
    if (item.exists && /\.(?:scr|pif|com)$/i.test(exe)) { flags.push('odd_extension'); risk += 15; }
    const publisher = (String(item.sig?.publisher ?? '').match(PUBLISHER_RE)?.[1] ?? '').replace(/"/g, '');
    return { risk: Math.min(100, risk), level: risk >= 50 ? 'high' : risk >= 20 ? 'medium' : 'low', flags, publisher };
}

function createStartup() {
    let known = new Map(); // id → item bruto

    return {
        async list() {
            const data = await psJson(SCRIPT, { timeoutMs: 180_000 });
            known = new Map();
            let seq = 0;
            const items = (data?.items ?? []).map((raw) => {
                const id = `s${++seq}`;
                known.set(id, raw);
                const a = assess(raw);
                return { id, kind: raw.kind, scope: raw.scope, name: raw.name, display: raw.display ?? null, command: raw.command, exe: raw.exe, exists: raw.exists, enabled: raw.enabled, canToggle: Boolean(raw.approved) && (raw.kind === 'run' || raw.kind === 'folder'), signature: raw.sig?.status ?? null, ...a };
            });
            items.sort((a, b) => b.risk - a.risk || a.name.localeCompare(b.name));
            return items;
        },
        /** Enables/disables like Task Manager (StartupApproved): reversible, deletes nothing. */
        async setEnabled(id, enabled) {
            const raw = known.get(id);
            if (!raw || !raw.approved || !['run', 'folder'].includes(raw.kind)) return { error: 'unsupported' };
            const bytes = enabled ? '02,00,00,00,00,00,00,00,00,00,00,00' : '03,00,00,00,00,00,00,00,00,00,00,00';
            const out = await ps(`$h=@(${bytes});if(-not (Test-Path -LiteralPath ${q(raw.approved)})){New-Item -Path ${q(raw.approved)} -Force|Out-Null};Set-ItemProperty -LiteralPath ${q(raw.approved)} -Name ${q(raw.name)} -Value ([byte[]]$h) -Type Binary -ErrorAction Stop;'ok'`, { timeoutMs: 20_000 }).catch(() => '');
            if (!out.includes('ok')) return { error: 'denied' };
            raw.enabled = enabled;
            return { ok: true };
        },
    };
}

module.exports = { createStartup, assess };
