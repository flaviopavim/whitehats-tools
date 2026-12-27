'use strict';
/**
 The hands of the background agent: one PowerShell process that stays alive and answers JSON lines. It keeps the
 original priority and cores of everything it changes and puts them back, lifting CPU limits too, when its input
 closes, so nothing stays altered if Shield quits or crashes.
 */
const { spawn } = require('node:child_process');

const SCRIPT = String.raw`
$ErrorActionPreference='SilentlyContinue';$ProgressPreference='SilentlyContinue';[Console]::OutputEncoding=[Text.Encoding]::UTF8
Add-Type -TypeDefinition @'
using System;using System.Runtime.InteropServices;
public static class WHA{
 [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint pid);
 public static int Front(){uint p;GetWindowThreadProcessId(GetForegroundWindow(),out p);return (int)p;}
 [DllImport("kernel32.dll")] static extern IntPtr CreateJobObject(IntPtr a,string n);
 [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr j,IntPtr p);
 [StructLayout(LayoutKind.Sequential)] struct Rate{public uint Flags;public uint Value;}
 [DllImport("kernel32.dll")] static extern bool SetInformationJobObject(IntPtr j,int c,ref Rate r,int n);
 [DllImport("psapi.dll")] public static extern bool EmptyWorkingSet(IntPtr p);
 public static IntPtr Job(IntPtr process){var j=CreateJobObject(IntPtr.Zero,null);return AssignProcessToJobObject(j,process)?j:IntPtr.Zero;}
 public static bool Cap(IntPtr job,int percent){var r=new Rate();if(percent>0){r.Flags=5;r.Value=(uint)(percent*100);}return SetInformationJobObject(job,15,ref r,8);}
}
'@
$session=(Get-Process -Id $PID).SessionId
$paths=@{};$orig=@{};$jobs=@{}
function Find($id,$start){$p=Get-Process -Id $id;if($p -and [string]$p.StartTime.ToFileTimeUtc() -eq $start){$p}}
function Back($id){
 $o=$orig[$id];$j=$jobs[$id]
 if($j){[void][WHA]::Cap($j,0)}
 if($o){$p=Find $id $o.start;if($p){if($o.priority){$p.PriorityClass=$o.priority};if($o.cores){$p.ProcessorAffinity=[IntPtr][int64]$o.cores}}}
 $orig.Remove($id)
}
function Sample{
 $list=foreach($p in [Diagnostics.Process]::GetProcesses()){
  if($p.SessionId -ne $session){continue}
  try{$start=[string]$p.StartTime.ToFileTimeUtc();$cpu=[int64]$p.TotalProcessorTime.TotalMilliseconds;$prio=[string]$p.PriorityClass}catch{continue}
  $k="$($p.Id):$start";if(-not $paths.ContainsKey($k)){$paths[$k]=[string]$p.Path}
  @{id=$p.Id;name=$p.ProcessName;path=$paths[$k];start=$start;cpuMs=$cpu;ws=$p.WorkingSet64;priority=$prio}
 }
 @{front=[WHA]::Front();list=@($list)}
}
while($null -ne ($line=[Console]::In.ReadLine())){
 $c=$line|ConvertFrom-Json;$r=@{ok=$false}
 try{
  if($c.cmd -eq 'sample'){$r=Sample;$r.ok=$true}
  elseif($c.cmd -eq 'apply'){
   $p=Find $c.id $c.start
   if($p){
    $id=[int]$c.id;if(-not $orig[$id]){$orig[$id]=@{start=$c.start;priority=$null;cores=$null}};$o=$orig[$id];$r.ok=$true
    if($c.priority){$was=[string]$p.PriorityClass;if(-not $o.priority){$o.priority=$was};$p.PriorityClass=$c.priority;$p.Refresh();if([string]$p.PriorityClass -ne $c.priority){$r.ok=$false};$r.priority=$o.priority}
    if($c.cores){$was=[int64]$p.ProcessorAffinity;if(-not $o.cores){$o.cores=$was};$p.ProcessorAffinity=[IntPtr][int64]$c.cores;$p.Refresh();if([int64]$p.ProcessorAffinity -ne [int64]$c.cores){$r.ok=$false};$r.cores=[string]$o.cores}
    if($c.limit){$j=$jobs[$id];if(-not $j){$j=[WHA]::Job($p.Handle)};if($j -ne [IntPtr]::Zero -and [WHA]::Cap($j,[int]$c.limit)){$jobs[$id]=$j}else{$r.ok=$false}}
   }
  }
  elseif($c.cmd -eq 'restore'){$id=[int]$c.id;if($c.priority -or $c.cores){$orig[$id]=@{start=$c.start;priority=$c.priority;cores=$c.cores}};Back $id;$r.ok=$true}
  elseif($c.cmd -eq 'trim'){$n=0;foreach($id in $c.ids){$p=Get-Process -Id $id;if($p -and [WHA]::EmptyWorkingSet($p.Handle)){$n++}};$r=@{ok=$true;count=$n}}
 }catch{$r=@{ok=$false}}
 $r.seq=$c.seq
 [Console]::Out.WriteLine((ConvertTo-Json $r -Compress -Depth 4));[Console]::Out.Flush()
}
foreach($id in @($orig.Keys)+@($jobs.Keys)){Back $id}
`;

function createHost() {
    let child = null;
    let seq = 0;
    let buffer = '';
    const waiting = new Map();

    function drop() {
        child = null;
        buffer = '';
        for (const w of waiting.values()) w.resolve({ ok: false });
        waiting.clear();
    }

    function start() {
        if (child) return;
        child = spawn('powershell.exe', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-EncodedCommand', Buffer.from(SCRIPT, 'utf16le').toString('base64')], { windowsHide: true, stdio: ['pipe', 'pipe', 'ignore'] });
        child.stdout.setEncoding('utf8');
        child.stdout.on('data', (text) => {
            buffer += text;
            let at;
            while ((at = buffer.indexOf('\n')) >= 0) {
                const line = buffer.slice(0, at).trim();
                buffer = buffer.slice(at + 1);
                try {
                    const msg = JSON.parse(line);
                    waiting.get(msg.seq)?.resolve(msg);
                    waiting.delete(msg.seq);
                } catch { /* not an answer */ }
            }
        });
        const mine = child;
        const gone = () => { if (child === mine) drop(); }; // a helper already replaced must not end the new one
        child.on('error', gone);
        child.on('exit', gone);
        child.stdin.on('error', () => undefined);
    }

    return {
        get pid() { return child?.pid ?? 0; },
        send(cmd, args = {}) {
            start();
            return new Promise((resolve) => {
                const id = ++seq;
                const timer = setTimeout(() => { waiting.delete(id); resolve({ ok: false }); }, 30_000);
                timer.unref?.();
                waiting.set(id, { resolve: (v) => { clearTimeout(timer); resolve(v); } });
                child.stdin.write(`${JSON.stringify({ ...args, cmd, seq: id })}\n`);
            });
        },
        /** Closing the input makes the helper restore everything and leave. */
        stop() {
            const old = child;
            child = null;
            buffer = '';
            old?.stdin.end();
        },
    };
}

module.exports = { createHost };
