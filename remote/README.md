# WhiteHats Remote

Remote assistance for Windows 10/11: see and control another computer, send files, browse its folders and keep two folders in step. The same program is used on both sides.

It is the engine of the Ponte project and talks the same protocol: on the same network the two connect to each other, and over the internet they do when both use the same meeting point.

## Use it

**On the computer to be helped**

1. Open WhiteHats Remote and turn on **Allow access to this computer**. It is off until you do.
2. Give the **ID** and the **password** to the person you trust.
3. When they connect, answer the question. A red bar stays on top of the screen, with **Disconnect**, while someone is inside.

**On the computer that helps**

Open **Access another computer**, type the ID and the password and press **Connect**. Computers of the same network show up in the list by themselves.

| In the access window | How |
|---|---|
| Send files | drop them on the window, or **Send file** (they go to Downloads) |
| Download, or send into a folder | **Remote files** |
| Keep two folders in step | **Remote files**, open the folder, **Synchronize this folder** |
| Other monitor | **Next monitor** |
| Full screen | button, or `Ctrl+Alt+Enter` |
| Copy and paste text | automatic, both ways |

## Options

| Option | Default | What it does |
|---|---|---|
| Ask me before letting someone in | on | Each new address needs a "yes" at the computer. Turn it off to reach a computer with nobody in front of it |
| No password for computers of my local network | off | Anyone on the same network can ask for access without the password |
| Local network only | off | Never contacts the internet |
| Start with Windows | off | Starts hidden near the clock, with access on |

## Security

- Traffic is encrypted with ECDH P-256 and AES-256-GCM. It has **not** been through a security audit.
- Over the internet the password authenticates both sides; after 5 wrong tries the computer refuses for 1 minute. It has 8 characters and is stored protected by Windows (DPAPI).
- The meeting point only introduces one computer to the other, but whoever controls it could try to stand in the middle and guess the password. Use **New password** from time to time.
- Whoever gets in controls the computer and can read and write its files. Support scams work this way: never give the ID and password to someone who called you.

## Limits

- The sign-in screen, the locked screen and the administrator prompt (UAC) cannot be controlled. Programs running as administrator only obey if Remote does too.
- No audio. Folders are only transferred by synchronizing, up to 5000 files.
- Some networks (strict carrier NAT, corporate firewalls) block the direct connection; there is no relay server.
- Windows may ask to let the program through the firewall the first time: allow it on private networks.

## Your own meeting point

The program uses `https://whitehats.com.br/remote-signal/signal.php`. To use another one, publish [`server/signal.php`](server/signal.php) on any site with PHP and put its address in `server=` under `[access]` in `%LOCALAPPDATA%\WhiteHatsTools\Remote\remote.ini`. The log is `remote.log`, in the same folder.
