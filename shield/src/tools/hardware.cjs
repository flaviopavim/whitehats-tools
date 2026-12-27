'use strict';
/**
 Hardware monitor, only with what Windows already has: identification (CIM), load of each core, disk activity and,
 when the NVIDIA driver provides nvidia-smi, the GPU. What cannot be read is left out, never invented; CPU
 temperature needs a sensor driver, which Shield does not install.
 */
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFile } = require('node:child_process');
const { psJson } = require('./ps.cjs');

const IDENTITY = "$c=Get-CimInstance Win32_Processor|Select-Object -First 1;$b=Get-CimInstance Win32_BaseBoard;$s=Get-CimInstance Win32_ComputerSystem;$bios=Get-CimInstance Win32_BIOS;$o=Get-CimInstance Win32_OperatingSystem;"
    + "@{cpu=[string]$c.Name;cores=[int]$c.NumberOfCores;threads=[int]$c.NumberOfLogicalProcessors;machine=\"$($s.Manufacturer) $($s.Model)\";board=\"$($b.Manufacturer) $($b.Product)\";bios=[string]$bios.SMBIOSBIOSVersion;os=\"$($o.Caption) $($o.Version)\";ram=[int64]$s.TotalPhysicalMemory;"
    + "modules=@(Get-CimInstance Win32_PhysicalMemory|ForEach-Object{@{size=[int64]$_.Capacity;mhz=[int]$_.ConfiguredClockSpeed;slot=[string]$_.DeviceLocator}});gpus=@(Get-CimInstance Win32_VideoController|ForEach-Object{@{name=[string]$_.Name;driver=[string]$_.DriverVersion}})}|ConvertTo-Json -Compress -Depth 4";
const DISKS = "Get-CimInstance Win32_PerfFormattedData_PerfDisk_PhysicalDisk|Where-Object{$_.Name -ne '_Total'}|ForEach-Object{[pscustomobject]@{name=[string]$_.Name;read=[int64]$_.DiskReadBytesPersec;write=[int64]$_.DiskWriteBytesPersec;busy=[int](100-$_.PercentIdleTime)}}|ConvertTo-Json -Compress";

/** nvidia-smi only from where the driver installs it, never from the PATH or the current folder. */
function nvidiaSmi() {
    const list = [path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'nvidia-smi.exe'), path.join(process.env.ProgramFiles || 'C:\\Program Files', 'NVIDIA Corporation', 'NVSMI', 'nvidia-smi.exe')];
    return list.find((p) => fs.existsSync(p)) ?? null;
}

/** Pure (tested): "name, util, used MiB, total MiB, temp" per line. "[N/A]" becomes null. */
function parseNvidia(text) {
    const num = (s) => (Number.isFinite(Number(s)) && s !== '' ? Number(s) : null);
    return String(text).split(/\r?\n/).map((l) => l.split(',').map((x) => x.trim())).filter((f) => f.length >= 5)
        .map(([name, util, used, total, temp]) => ({ name, util: num(util), used: num(used) === null ? null : num(used) * 1048576, total: num(total) === null ? null : num(total) * 1048576, temp: num(temp) }));
}

const gpus = () => new Promise((resolve) => {
    const exe = nvidiaSmi();
    if (!exe) return resolve([]);
    execFile(exe, ['--query-gpu=name,utilization.gpu,memory.used,memory.total,temperature.gpu', '--format=csv,noheader,nounits'], { windowsHide: true, timeout: 8000 }, (err, out) => resolve(err ? [] : parseNvidia(out)));
});

function createHardware() {
    let identity = null;
    let previous = null;
    return {
        async identify() {
            identity ??= await psJson(IDENTITY, { timeoutMs: 45_000 });
            return identity;
        },
        async sample() {
            const now = os.cpus().map((c) => ({ idle: c.times.idle, total: Object.values(c.times).reduce((a, b) => a + b, 0) }));
            const cores = now.map((c, i) => {
                const p = previous?.[i];
                const total = c.total - (p?.total ?? 0);
                return total > 0 ? Math.max(0, Math.min(100, Math.round((1 - (c.idle - (p?.idle ?? 0)) / total) * 100))) : 0;
            });
            previous = now;
            const [disks, gpu] = await Promise.all([psJson(DISKS, { asArray: true, timeoutMs: 20_000 }).catch(() => []), gpus()]);
            return { cores, disks, gpu };
        },
    };
}

module.exports = { createHardware, parseNvidia };
