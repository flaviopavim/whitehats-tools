# WhiteHats Shield

Security, cleanup and performance center (Electron): Microsoft Defender integration with extra heuristics, Windows audit, network and startup review, cleanup, performance, files, backup and passwords.

The heuristics complement Microsoft Defender; they do not replace an antivirus. A "suspicious" verdict is a hint, not a proof.

## Run from source

```powershell
npm install
npm start
npm test
npm run pack
```

## Antivirus

- **Scans:** quick, full, one file or one folder, plus the Microsoft Defender engine. Suspicious files can go to an encrypted, reversible quarantine.
- **Inside archives:** ZIP, JAR and ISO 9660 disc images are read in memory (nothing is extracted), including a zip inside a zip. Limits on entries and bytes protect against "zip bombs". RAR, 7z, UDF-only images and the content of password protected entries are **not** read; a password protected archive carrying a program or script is reported for that reason.
- **System check:** crosses running processes and startup items with digital signature, folder and network connections. A single signal (unsigned, in AppData, online) is normal; only the combination is listed. It only reads. Run as administrator to see system processes.
- **Trusted files:** "Trust" stores the SHA-256 of a file so it is no longer reported. If the file changes, it is analyzed again.

## Performance, game mode and hardware

- **Game mode** switches to a high performance power plan, turns on Windows Game Mode, raises the priority of the
  game and, if you choose, lowers the priority or frees the memory of other programs. The original state is saved
  before each change and "Restore everything" puts it back. No program is closed and no frame rate is promised.
- **Hardware** shows the processor, memory modules, motherboard, graphics card, load per core and disk activity,
  using only what Windows has. Live GPU readings need an NVIDIA card (`nvidia-smi`). Processor temperature is not
  shown: it needs a sensor driver, which Shield does not install.

## Background agent

Off by default. When on, Shield stays in the tray (and can start with Windows) and:

- applies **rules per program**: priority, number of cores and a CPU limit;
- **balances the processor**: only while it is overloaded, background programs that hog it get a lower priority, and
  get it back when things calm down (conservative, balanced or aggressive);
- optionally **frees memory** of large background programs, only when memory is almost full and rarely.

Original priority and cores are saved before they change and restored, and limits are lifted, when the agent is turned
off or Shield quits. Windows processes are never touched, realtime priority is never used and no program is closed.

## Windows tweaks

A fixed list of preferences of the current user (appearance, privacy, background apps, Explorer and games), applied
one at a time. No administrator is needed and antivirus, firewall and Windows Update are never touched. The original
value is written to disk first, the result is confirmed by reading the registry back, and each tweak can be undone.

## Privacy

Everything runs locally. Two features contact external services, only when you use them: the password leak check sends the first 5 characters of the password hash to Have I Been Pwned, and the VirusTotal lookup sends a file hash using your own API key.

## Integration

Optional right-click menu "Scan with WhiteHats Shield" (under "Show more options" on Windows 11) and `whitehats-shield://` links (`av`, `clean`, `audit`…). The window is in English and Portuguese.

## Block sites

Paste an address to block it. Whole sites go to the Windows hosts file and to the Chrome, Edge and Firefox block lists; single pages only to the browser lists. Needs administrator.

## Network tools

Ping, trace route and DNS lookup, devices on the local network (IP, MAC and name), common service ports of a local device (public addresses are refused on purpose), Wake on LAN and a computer inventory that can be saved as text.

## Ports

Lists every TCP and UDP port open on the PC with the program and Windows services using it, and blocks or unblocks incoming connections with Windows Firewall rules (needs administrator).
