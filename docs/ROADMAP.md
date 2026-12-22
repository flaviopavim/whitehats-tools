# Who does what, and what comes next

One job per tool: if a feature fits two, it goes where the user would look for it first.

| Tool | Owns | Does not do |
|---|---|---|
| Shield | Protecting and tuning the system: antivirus, temp/cache cleanup, startup, performance, network and password checks | Recovering lost data |
| File Manager | Organising healthy files: duplicates, similar images, empty folders, renaming | Cleaning the system |
| Backup | Scheduled copies of folders and drives | One-off disk imaging (Disk Repair) |
| Converter | Changing the format of healthy files | Repairing damaged ones |
| Crypt | Encrypting files (`.wh`) | |
| Shredder | Destroying files for good | |
| Data Repair | Fixing damaged *files* (documents, photos, videos) | Anything about disks |
| Disk Repair | Physical *media*: HDD, SSD, USB, cards, optical, floppy, phones; partitions and recovery of lost files | Fixing the content of a damaged file |
| Memory | Reading and editing process memory (advanced users) | |

## Data recovery (current priority)

- [x] RAW volumes: read through the spare boot sector, or rebuild it from the NTFS file table, without writing
- [x] RAW volumes: write the spare boot sector back (with an undo copy)
- [x] Floppy disks in Disk Repair
- [x] Camera RAW (CR2, NEF, ARW, DNG), TIFF, PSD, CAB, AIFF and MIDI in the deep scan
- [ ] Save a scan and resume it later (large disks take hours)
- [ ] Preview a file before recovering it (images, text)
- [ ] ext2/3/4, HFS+ and APFS file listing (today: signature scan only)
- [ ] Rebuild FAT32/exFAT when both boot sectors are lost
- [ ] RAID 0/1/5 reassembly from disk images
- [ ] BitLocker volumes, given the recovery key

## Other tools

- [ ] Shield: move the temp/cache cleanup out of File Manager so it exists in one place only
- [ ] Shield: large-file report (browser caches are already cleaned)
- [ ] Backup: versions with restore screen, verification after copy, backup on USB plug-in, encrypted destination
