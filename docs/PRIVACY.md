# Privacy

WhiteHats Tools has no telemetry, no analytics and no advertising. The programs do not collect information about you.
The new version notice is off unless you turn it on (you are asked once).

This program will not transfer any information to other networked systems unless specifically requested by the user
or the person installing or operating it. The features that use the network, and only when you use them:

| Feature | What is sent | Where |
|---|---|---|
| Shield: VirusTotal lookup (needs your own API key) | The SHA-256 of the chosen file, never the file | [VirusTotal](https://docs.virustotal.com/docs/privacy-policy) |
| Shield: leaked password check | The first 5 characters of the password's SHA-1, never the password | [Have I Been Pwned](https://haveibeenpwned.com/Privacy) |
| Shield: Defender update and scan | Whatever Microsoft Defender itself sends | [Microsoft](https://privacy.microsoft.com/privacystatement) |
| Shield: network tools (ping, DNS, port check, device search, Wake on LAN) | Network packets | The address you type, or your local network |
| Recovery: Windows image repair (DISM) | What Windows sends to download repair files | [Microsoft](https://privacy.microsoft.com/privacystatement) |
| File Manager: "Install FFmpeg" button | What winget sends to download the package | [Microsoft](https://privacy.microsoft.com/privacystatement), [gyan.dev](https://www.gyan.dev/ffmpeg/builds/) |
| New version notice (only if you turn it on, or click "Check now") | A request for a small file with the current version number, at most once a day; nothing about you or your files | [whitehats.com.br](https://whitehats.com.br) |
| Remote: with access turned on, or when connecting over the internet | A random 9-digit ID, public keys and the computer's network addresses, so that the two computers can find each other; screen, keyboard and files go directly from one to the other, encrypted | A meeting point at [whitehats.com.br](https://whitehats.com.br) (or the `server` you set) and the public address service of Google (`stun.l.google.com`); nothing with "Local network only" |
| Devices | Your account login and the commands for your devices | [whitehats.com.br](https://whitehats.com.br), or the server you type |

Settings, scan results, quarantine, backups and recovery files stay on your computer. The password of an encrypted
scheduled backup is stored protected by Windows for your user account (DPAPI), so that the task can run by itself.
