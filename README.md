# WhiteHats Tools

Open source security and maintenance tools for Windows. Every tool lives in its own folder, and a single installer lets you pick the ones you want.

> **Read this first.** Some of these tools write to disks, erase files for good or change the memory of running programs. Read the warnings of a tool before using it, keep backups, and only use them on computers and data that are yours or that you are authorized to work on.

## The tools

In the order the installer lists them:

| Tool | Folder | What it does | Needs admin |
|---|---|---|---|
| [WhiteHats Shield](shield/README.md) | `shield/` | Antivirus helper (Microsoft Defender + heuristics), Windows audit, cleanup, performance, game mode, hardware monitor, background process agent, Windows tweaks, passwords, ports, site blocking and network tools | Only for some actions |
| [WhiteHats File Manager](file-manager/README.md) | `file-manager/`, `crypt/`, `converter/`, `shredder/` | Duplicates, empty folders, batch tools, bulk renaming, [scheduled backups](file-manager/README.md#scheduled-backups), [encryption and signatures](crypt/README.md), [converting](converter/README.md) and [shredding](shredder/README.md) | No (run as administrator for system folders) |
| [WhiteHats Recovery](disk-repair/README.md) | `disk-repair/`, `data-repair/` | Recovers deleted files, repairs disks, partitions, discs, USB drives and Windows itself (SFC, DISM), writes [bootable pen drives](disk-repair/README.md#bootable-usb-drive), and [repairs corrupted files and videos](data-repair/README.md) | Yes, to access disks |
| [WhiteHats Remote](remote/README.md) | `remote/` | Remote assistance: see and control another computer, send files, keep folders in step (off until you allow it) | No |
| [WhiteHats Devices](devices/README.md) | `devices/` | Controls ESP32/ESP8266 boards and other devices over the internet, with a WhiteHats account | No |
| [WhiteHats Memory](memory/README.md) | `memory/` | Finds and changes values in the memory of a program (advanced; not checked by default) | Yes |

## Install

1. Get `WhiteHatsTools-Setup.exe` from the [releases](https://github.com/flaviopavim/whitehats-tools/releases), or build it yourself (see below).
2. Run it and check the tools you want.
3. To add or remove a tool later, run the installer again: checking adds, unchecking removes. Uninstalling never deletes your files, recoveries or backups.

WhiteHats Backup and WhiteHats Crypt are now part of File Manager: updating an older installation replaces them and keeps the backup tasks, the encrypted files and the right-click menu. If you have backup tasks, quit File Manager from the tray icon before updating.

On Windows 11 the **WhiteHats** right-click menu is under "Show more options". The installer has an optional checkbox (off by default) that brings back the classic right-click menu for your user, which shows it on the first level. It takes effect after signing out; uninstalling undoes it.

The programs are not code signed, so Windows SmartScreen may warn about them.

Silent install options: `/S`, `/COMPONENTS=shield,files,disk,remote,devices,memory`, `/CLASSICMENU`, `/LANG=en|pt|es|ja|zh`, `/nodesktop`, `/uninstall`, `/D=folder` (must be last).

## Languages

The C++ tools speak English, Português, Español, 日本語 and 中文. They start in the language of Windows and you can change it at the bottom of the side menu. Shield has its window in English and Portuguese.

## Build from source

Requirements:

- Windows 10 or 11, 64-bit
- [MSYS2](https://www.msys2.org/) with the ucrt64 compiler and zlib: `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-zlib`
- [Node.js](https://nodejs.org/) (only for Shield)

Then run:

```powershell
.\build.bat
```

The script expects MSYS2 in `C:\msys64`. It compiles the programs into `build\`, runs the tests (C++ and Shield) and produces `dist\WhiteHatsTools-Setup.exe`.

## Automatic builds

[![Build](https://github.com/flaviopavim/whitehats-tools/actions/workflows/build.yml/badge.svg)](https://github.com/flaviopavim/whitehats-tools/actions/workflows/build.yml)

GitHub builds and tests every change on a clean Windows machine ([workflow](.github/workflows/build.yml)). A tag such as `v2.0.0` publishes a release with the installer and its SHA-256, plus a [provenance attestation](https://docs.github.com/actions/security-guides/using-artifact-attestations-to-establish-provenance-for-builds) that you can check with the GitHub CLI:

```powershell
gh attestation verify WhiteHatsTools-Setup.exe --repo flaviopavim/whitehats-tools
```

## Repository layout

| Folder | Content |
|---|---|
| `shield/`, `file-manager/`, `disk-repair/`, `remote/`, `devices/`, `memory/` | One program each |
| `crypt/`, `converter/`, `shredder/`, `data-repair/` | Engines and pages that are part of File Manager and Recovery |
| `common/` | Shared code of the C++ tools: UI, translations, resources |
| `installer/` | The single installer |
| `tests/` | Tests of the C++ engines and their sample files |

The C++ tools are plain C++17 and Win32, statically linked. Each program is a `src/gui.cpp` plus header-only engines and pages, so an engine can be read and tested on its own. Shield is an Electron app.

## Contributing

Issues and pull requests are welcome.

- Code and comments are written in English.
- Engines have no UI code and are covered by `tests/selftest.cpp` (C++) or `shield/test/` (Shield). Add a test with your change and run `build.bat`.
- User facing text is written in English in the source. That text is the translation key: add the translations to `common/lang/*.lang` (`English<TAB>translation`).
- Test destructive features on disk images or scratch folders, never on data you care about.
- Never commit personal files, keys, passwords or real user data.

Planned: WhiteHats Devices, a controller for WhiteHats devices.

## Code signing policy

See the [code signing policy](docs/CODE_SIGNING.md) and the [privacy statement](docs/PRIVACY.md). The releases are not signed yet.

## License

[MIT](LICENSE). The software comes with no warranty: you are responsible for how you use it.

See [who does what and what comes next](docs/ROADMAP.md).
