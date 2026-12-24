# WhiteHats File Manager

Cleanup, duplicates, empty folders, file tools and scheduled backups.

## Features

- **Duplicates**: by content (SHA-256), name and size, or name. **Similar photos and videos** by perceptual hash; the best quality one is kept by default and you can change the selection. You can also compare folders, keeping or deleting the copies in a chosen one. Removed duplicates go to the Recycle Bin.
- **Empty folders**: finds folders without files, including those that only contain other empty folders. You review the list first.
- **Tools**: large, old and empty files, heaviest folders, statistics by extension, organize by type or date, batch rename, CSV export.
- **Convert**: [compressed files, video, audio, images, disk images and documents](../converter/README.md).
- **Shred**: [erase files, the Recycle Bin and free space for good](../shredder/README.md).

## WhiteHats Backup

`WhiteHatsBackup.exe` stays in the system tray, can start with Windows and runs **several backup tasks**, each with a source, a destination and a frequency (every N minutes/hours/days, or daily at a given time).

Each run creates a new folder `source name - YYYY-MM-DD-HH-MM-SS` in the destination, copied as `.partial` and renamed only when complete. Per task you can keep only the N most recent backups and skip runs when nothing changed. Missed runs happen as soon as the program opens. Settings and log are in `%APPDATA%\WhiteHatsBackup`. Closing the window keeps it in the tray; quit from the tray icon.

## Limits

- Each backup is a full copy (no incremental mode or compression). Files locked by Windows may fail and are listed in the log.
- Similar photo/video search uses Windows thumbnails: formats without an installed codec are skipped, and the app tells you how many.

**Move by type** — moves only the chosen extensions from one folder to another, keeping folders and subfolders or putting everything in the root (repeated names get a number in front). Shows the list before moving and never overwrites.

Temporary files and cache cleanup lives in [WhiteHats Shield](../shield/README.md).
