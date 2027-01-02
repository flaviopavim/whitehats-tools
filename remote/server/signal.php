<?php
// Meeting point: only exchanges addresses and public keys. Video, keyboard and files go directly from one computer
// to the other and never pass through here. Copy this file to a site; it needs write permission in its folder.

header('Content-Type: text/plain; charset=utf-8');
header('Cache-Control: no-store');

const DIR = __DIR__ . '/signal_data';
const GUARD = "<?php exit; ?>\n";   // keeps the data file from being read through the web
const HOST_TTL = 15;                // a host counts as online for 15 s after its last poll
const REQ_TTL = 30;
const KEEP = 30 * 86400;            // an ID not seen for 30 days is forgotten
const MAX_IDS = 20000;              // anyone can register an ID: this keeps the disk from filling up

function out($s) { echo $s, "\n"; exit; }

function field($name, $regex) {
    $v = isset($_POST[$name]) ? (string)$_POST[$name] : '';
    if (!preg_match($regex, $v)) out('ERR field ' . $name);
    return $v;
}

if ($_SERVER['REQUEST_METHOD'] !== 'POST') out('OK signal');

$a     = field('a', '/^(poll|connect|answer|wait)$/');
$id    = field('id', '/^\d{9}$/');
$isHost = ($a === 'poll' || $a === 'answer');

if (!is_dir(DIR) && !@mkdir(DIR, 0700) && !is_dir(DIR)) out('ERR no write permission');

$path = DIR . '/' . $id . '.php';
if (!$isHost && !is_file($path)) out('OFFLINE');
if ($isHost && !is_file($path)) {
    $all = glob(DIR . '/*.php') ?: [];
    foreach ($all as $k => $old)
        if (time() - (int)@filemtime($old) > KEEP) { @unlink($old); unset($all[$k]); }
    if (count($all) >= MAX_IDS) out('ERR full');
}

$f = @fopen($path, 'c+');
if (!$f) out('ERR no write permission');
flock($f, LOCK_EX);
$raw = stream_get_contents($f);
$d = json_decode(substr($raw, strlen(GUARD)), true);
if (!is_array($d)) $d = ['token' => '', 'seen' => 0, 'req' => [], 'ans' => []];

$now = time();
foreach (['req', 'ans'] as $k)
    foreach ($d[$k] as $sid => $e)
        if ($now - $e['t'] > REQ_TTL) unset($d[$k][$sid]);

if ($isHost) {
    $hash = hash('sha256', field('token', '/^[0-9a-f]{64}$/'));
    if ($d['token'] === '') $d['token'] = $hash;          // the first to register an ID keeps it
    if (!hash_equals($d['token'], $hash)) out('TAKEN');
    $d['seen'] = $now;
}

$reply = 'OK';
$sidRe  = '/^[0-9a-f]{32}$/';
$pubRe  = '/^[0-9a-f]{128}$/';
$candRe = '/^[0-9a-fA-F.:\/,]{0,1000}$/';

if ($a === 'poll') {
    foreach ($d['req'] as $sid => $e) $reply .= "\nREQ $sid {$e['pub']} {$e['cand']}";
    $d['req'] = [];
} elseif ($a === 'answer') {
    $sid = field('sid', $sidRe);
    $d['ans'][$sid] = ['t' => $now, 'pub' => field('pub', $pubRe), 'cand' => field('cand', $candRe)];
} elseif ($a === 'connect') {
    if ($now - $d['seen'] > HOST_TTL) $reply = 'OFFLINE';
    elseif (count($d['req']) >= 8) $reply = 'BUSY';
    else {
        $sid = field('sid', $sidRe);
        $d['req'][$sid] = ['t' => $now, 'pub' => field('pub', $pubRe), 'cand' => field('cand', $candRe)];
    }
} else { // wait
    $sid = field('sid', $sidRe);
    if (isset($d['ans'][$sid])) {
        $reply = "ANS {$d['ans'][$sid]['pub']} {$d['ans'][$sid]['cand']}";
        unset($d['ans'][$sid]);
    } else $reply = 'WAIT';
}

rewind($f);
ftruncate($f, 0);
fwrite($f, GUARD . json_encode($d));
fflush($f);
flock($f, LOCK_UN);
fclose($f);
out($reply);
