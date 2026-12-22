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
