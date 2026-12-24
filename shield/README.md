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
