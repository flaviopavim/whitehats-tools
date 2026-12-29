# WhiteHats File Manager

Duplicates, empty folders, file tools, scheduled backups, encryption, conversion and secure erasing in one program. It runs without administrator rights; use "Run as administrator" to work inside protected folders.

## Features

- **Duplicates**: by content (SHA-256), name and size, or name. **Similar photos and videos** by perceptual hash; the best quality one is kept by default and you can change the selection. You can also compare folders, keeping or deleting the copies in a chosen one. Removed duplicates go to the Recycle Bin.
- **Empty folders**: finds folders without files, including those that only contain other empty folders. You review the list first.
- **Tools**: large, old and empty files, heaviest folders, statistics by extension, organize by type or date, batch rename, CSV export.
- **Convert**: [compressed files, video, audio, images, disk images and documents](../converter/README.md).
- **Shred**: [erase files, the Recycle Bin and free space for good](../shredder/README.md).

- **Encrypt and sign**: [password protected `.whz` files, steganography, signatures, hashes and codes](../crypt/README.md).
- **Rename in bulk**: filters (extensions, text or regular expression in the name, size, modification date, subfolders) choose the files; rules build the new name (find and replace, prefix and suffix, letter case, accents, spaces, file date, numbering per folder). Every new name is shown before applying, nothing is overwritten and the last renaming can be undone. Extensions are kept; hidden and system files, Windows and Program Files are left alone.
- **Move by type**: moves only the chosen extensions from one folder to another, keeping folders and subfolders or putting everything in the root (repeated names get a number in front). Shows the list before moving and never overwrites.

## Scheduled backups

Run **several backup tasks**, each with a source, a destination and a frequency (every N minutes/hours/days, or daily at a given time).

Each run creates a new folder `source name - YYYY-MM-DD-HH-MM-SS` in the destination, copied as `.partial` and renamed only when complete. Per task you can keep only the N most recent backups and skip runs when nothing changed. Missed runs happen as soon as the program opens. Settings and log are in `%APPDATA%\WhiteHatsBackup`. A task can also:

- **check the copy** against the original after copying (on by default; takes longer);
- **encrypt** each backup into a password protected `.whz` file (the password is stored protected by Windows for your user, so the task runs by itself; to open a backup on another computer you type it);
- run **when the destination drive is plugged in** (the drive is recognized by its serial number, even under another letter);
- **restore** files or folders from any version into a new folder, without overwriting anything.

While there is at least one task, closing the window keeps File Manager in the system tray (quit from the tray icon) and, unless you turn it off, Windows starts it there at logon.

## Limits

- Each backup is a full copy (no incremental mode or compression). Files locked by Windows may fail and are listed in the log.
- Similar photo/video search uses Windows thumbnails: formats without an installed codec are skipped, and the app tells you how many.

Temporary files and cache cleanup lives in [WhiteHats Shield](../shield/README.md).
