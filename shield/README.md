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
