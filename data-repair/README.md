# File and video repair

Part of [WhiteHats Recovery](../disk-repair/README.md), under **Repair** in the side menu.

Repairs corrupted data: files and videos (floppy disks are in [Recovery](../disk-repair/README.md)). **The original is never modified**; the repaired version is saved as a copy.

## Features

**Repair files** (one file or a whole folder)

- ZIP, including DOCX, XLSX, APK, JAR and EPUB: rebuilds the index, saves partial entries, detects bad CRCs.
- RAR 4 and 5: rebuilds headers and drops the truncated part (it does not rebuild damaged data or use recovery records).
- JPEG: removes junk, closes truncated files, rebuilds a lost header using a good photo from the same camera, extracts the EXIF thumbnail.
- PNG, GIF and BMP.
- Disk images (ISO/IMG/BIN): fixes the size, converts raw 2352-byte CD images and extracts files from ISO 9660, Joliet and UDF, even truncated.

**Repair videos** — MP4/MOV without the `moov` index (interrupted recordings, recovered files). Rebuilds H.264/H.265 video using a good video from the same camera as reference. Audio is recovered when the reference has it (PCM/G.711 are exact; AAC is experimental and only tested with synthetic data).

