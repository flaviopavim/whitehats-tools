'use strict';
const { psJson } = require('./ps.cjs');

const FACTS_SCRIPT = String.raw`
function reg($p,$n){ try { (Get-ItemProperty -LiteralPath $p -Name $n -ErrorAction Stop).$n } catch { $null } }
$cv='HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
$fw=@(Get-NetFirewallProfile | ForEach-Object { @{ name=[string]$_.Name; enabled=[bool]($_.Enabled -eq 'True' -or $_.Enabled -eq 1); inbound=[string]$_.DefaultInboundAction } })
$tpm=Get-CimInstance -Namespace 'root\cimv2\security\microsofttpm' -ClassName Win32_Tpm
$bl=$null; try { $bl=(New-Object -ComObject Shell.Application).NameSpace($env:SystemDrive).Self.ExtendedProperty('System.Volume.BitLockerProtection') } catch {}
$guest=Get-LocalUser -Name 'Guest'
$admins=@(Get-LocalGroupMember -Group 'Administrators' | ForEach-Object { [string]$_.Name })
$princ=[Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
$lastUpd=reg 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\WindowsUpdate\Auto Update\Results\Install' 'LastSuccessTime'
$excl=$null; try { $p=Get-MpPreference; $excl=@($p.ExclusionPath) + @($p.ExclusionProcess) + @($p.ExclusionExtension) } catch {}
@{
  os=@{ product=[string](reg $cv 'ProductName'); display=[string](reg $cv 'DisplayVersion'); build=[string](reg $cv 'CurrentBuild'); ubr=[int](reg $cv 'UBR') }
  firewall=$fw
  uac=@{ enabled=(reg 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System' 'EnableLUA'); prompt=(reg 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System' 'ConsentPromptBehaviorAdmin') }
  rdp=@{ denied=(reg 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server' 'fDenyTSConnections'); nla=(reg 'HKLM:\SYSTEM\CurrentControlSet\Control\Terminal Server\WinStations\RDP-Tcp' 'UserAuthentication') }
  smb1=(reg 'HKLM:\SYSTEM\CurrentControlSet\Services\LanmanServer\Parameters' 'SMB1')
  secureboot=(reg 'HKLM:\SYSTEM\CurrentControlSet\Control\SecureBoot\State' 'UEFISecureBootEnabled')
  tpm=@{ present=[bool]$tpm; enabled=$(if($tpm){[bool]$tpm.IsEnabled_InitialValue}else{$false}); version=$(if($tpm){[string]$tpm.SpecVersion}else{''}) }
  bitlocker=$bl
  guestEnabled=$(if($guest){[bool]$guest.Enabled}else{$null})
  autologin=@{ on=(reg 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon' 'AutoAdminLogon'); hasPwd=[bool](reg 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon' 'DefaultPassword') }
  admins=$admins
  elevated=[bool]$princ.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
  lastUpdate=[string]$lastUpd
  smartscreen=[string](reg 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer' 'SmartScreenEnabled')
  hvci=(reg 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\HypervisorEnforcedCodeIntegrity' 'Enabled')
  remoteAssist=(reg 'HKLM:\SYSTEM\CurrentControlSet\Control\Remote Assistance' 'fAllowToGetHelp')
  defenderExclusions=$excl
} | ConvertTo-Json -Compress -Depth 4
`;

const num = (v) => (v === null || v === undefined || v === '' ? null : Number(v));

/**
 Turns collected facts into checks. status: ok | warn | bad | unknown. weight: weight in the score.
 * `defender` comes from the antivirus module. Pure function: tested without Windows.
 */
function evaluate(f, defender, now = Date.now()) {
    const checks = [];
    const add = (id, status, weight, detail, extra = {}) => checks.push({ id, status, weight, detail: detail ?? null, ...extra });

    // Antivirus
    if (!defender?.available) add('av_engine', 'warn', 12, 'unavailable');
    else if (!defender.enabled) add('av_engine', 'bad', 12, 'off');
    else add('av_engine', 'ok', 12);
    if (defender?.available) {
        add('av_realtime', defender.realtime ? 'ok' : 'bad', 12);
        const age = defender.signatureAgeDays;
        add('av_signatures', Number.isFinite(age) ? (age <= 3 ? 'ok' : age <= 14 ? 'warn' : 'bad') : 'unknown', 6, Number.isFinite(age) ? String(age) : null);
        add('av_tamper', defender.tamper ? 'ok' : 'warn', 4);
    }

    // Firewall
    const fw = Array.isArray(f.firewall) ? f.firewall : [];
    if (fw.length) {
        const off = fw.filter((p) => !p.enabled).map((p) => p.name);
        add('firewall', off.length === 0 ? 'ok' : off.length === fw.length ? 'bad' : 'warn', 12, off.join(', ') || null);
    } else add('firewall', 'unknown', 12);

    // UAC
    const uac = num(f.uac?.enabled);
    add('uac', uac === 1 ? (num(f.uac?.prompt) === 0 ? 'warn' : 'ok') : uac === 0 ? 'bad' : 'unknown', 8, num(f.uac?.prompt) === 0 ? 'no_prompt' : null);

    // Updates
    const last = f.lastUpdate ? Date.parse(f.lastUpdate.replace(' ', 'T')) || Date.parse(f.lastUpdate) : NaN;
    if (Number.isFinite(last)) {
        const days = Math.floor((now - last) / 86_400_000);
        add('updates', days <= 35 ? 'ok' : days <= 90 ? 'warn' : 'bad', 8, String(days));
    } else add('updates', 'unknown', 8);

    // Criptografia/boot
    const bl = num(f.bitlocker);
    add('bitlocker', bl === 1 || bl === 3 ? 'ok' : bl === 0 || bl === 2 ? 'warn' : 'unknown', 6);
    const sb = num(f.secureboot);
    add('secureboot', sb === 1 ? 'ok' : sb === 0 ? 'warn' : 'unknown', 5);
    add('tpm', f.tpm?.present ? (f.tpm.enabled ? 'ok' : 'warn') : 'warn', 3, f.tpm?.version ? String(f.tpm.version).split(',')[0] : null);
    const hv = num(f.hvci);
    add('hvci', hv === 1 ? 'ok' : 'warn', 3);

    // Attack surface
    const rdpOn = num(f.rdp?.denied) === 0;
    add('rdp', f.rdp?.denied === null || f.rdp?.denied === undefined ? 'unknown' : !rdpOn ? 'ok' : num(f.rdp?.nla) === 1 ? 'warn' : 'bad', 7, rdpOn ? (num(f.rdp?.nla) === 1 ? 'on_nla' : 'on_no_nla') : null);
    const smb1 = num(f.smb1);
    add('smb1', smb1 === 1 ? 'bad' : 'ok', 5);
    add('remote_assist', num(f.remoteAssist) === 1 ? 'warn' : 'ok', 2);
    add('guest', f.guestEnabled === true ? 'bad' : 'ok', 3);
    const auto = String(f.autologin?.on ?? '') === '1';
    add('autologin', auto ? (f.autologin?.hasPwd ? 'bad' : 'warn') : 'ok', 4);
    add('smartscreen', /^off$/i.test(f.smartscreen ?? '') ? 'bad' : 'ok', 4);
    const excl = (Array.isArray(f.defenderExclusions) ? f.defenderExclusions : f.defenderExclusions ? [f.defenderExclusions] : []).filter((x) => x && !/administrator/i.test(String(x)));
    if (f.defenderExclusions === null || f.defenderExclusions === undefined || (excl.length === 0 && /administrator/i.test(String(f.defenderExclusions[0] ?? '')))) add('av_exclusions', 'unknown', 4);
    else add('av_exclusions', excl.length === 0 ? 'ok' : 'warn', 4, String(excl.length));
    // Current account as a permanent administrator
    add('admin_session', f.elevated ? 'warn' : 'ok', 3);

    const known = checks.filter((c) => c.status !== 'unknown');
    const total = known.reduce((s, c) => s + c.weight, 0);
    const gained = known.reduce((s, c) => s + c.weight * (c.status === 'ok' ? 1 : c.status === 'warn' ? 0.5 : 0), 0);
    const score = total ? Math.round((gained / total) * 100) : 0;
    const os = f.os ? { ...f.os, product: Number(f.os.build) >= 22000 ? String(f.os.product).replace('Windows 10', 'Windows 11') : f.os.product } : null;
    return { score, checks, os, elevated: Boolean(f.elevated), admins: f.admins ?? [] };
}

/** Fix shortcuts (known URIs only; the UI sends just the id of the check). */
const FIX_URIS = {
    av_engine: 'windowsdefender:', av_realtime: 'windowsdefender://threatsettings', av_signatures: 'ms-settings:windowsupdate', av_tamper: 'windowsdefender://threatsettings',
    firewall: 'windowsdefender://network', updates: 'ms-settings:windowsupdate', bitlocker: 'ms-settings:deviceencryption', uac: 'ms-settings:signinoptions',
    guest: 'ms-settings:otherusers', smartscreen: 'windowsdefender://appbrowser', hvci: 'windowsdefender://coreisolation', secureboot: 'ms-settings:recovery',
    rdp: 'ms-settings:remotedesktop', remote_assist: 'ms-settings:remotedesktop', av_exclusions: 'windowsdefender://threatsettings',
};

async function collect() {
    return psJson(FACTS_SCRIPT, { timeoutMs: 90_000 }) ?? {};
}

module.exports = { collect, evaluate, FIX_URIS };
