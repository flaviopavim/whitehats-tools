# WhiteHats Recovery

Recovery and repair of physical media: hard disks, SSDs, USB drives, memory cards, CD/DVD/Blu-ray and phones. Accessing disks requires administrator.

> **Warning.** Features that write to a disk can destroy data. Back up first, double check which disk is selected, and never recover files to the same drive you are recovering from.

## Features

**Corrupted files and videos** — see [file and video repair](../data-repair/README.md).

**File recovery** — quick scan (NTFS `$MFT`, FAT32/exFAT, Recycle Bin) and deep scan by file signature (images, videos, documents, audio, archives, databases…), with filters by folder, type and chance. Sources: a drive, a disk image, a partition, or a **shadow copy (VSS)**, which helps on SSDs with TRIM. Results keep the folder tree when the file system still has it. On NTFS the deep scan also looks for old MFT records, and it can follow fragmented files across free space when the pieces are in order.

**Browse and copy** — tick “also files not deleted” (on by itself for RAW volumes) to list the whole tree of an NTFS, FAT32 or exFAT volume, not only the deleted files, and copy what you need without writing to the source. NTFS compressed and encrypted (EFS) files are listed but cannot be copied yet.

**Preview** — images, plain text and the text of Office/OpenDocument files are shown before recovering (the first 32 MB); anything else is shown as bytes. PDF pages and videos are not rendered.

**Saved scans** — “Save scan…” keeps the result in a `.whscan` file on another drive, and “Open scan…” brings it back without reading the disk again. It holds the list and where the data is, not the data: the same source must be connected.

**Disks and partitions** — disk map including hidden/EFI partitions, search for lost partitions, sector zero (MBR/GPT) backup, restore and repair, disk images with SHA-256 (`.img`/`.vhd`), and an interactive partitioner where changes are planned first and written only when you click Apply. Every write makes a backup, asks for typed confirmation and verifies afterwards.

**Floppy disks** — retries bad sectors, rebuilds the boot sector, merges the two FAT12 copies, extracts the files and saves a repaired image. The floppy is only read. Tested with images, not with a real floppy drive.

**RAW volumes** — “File recovery” reads an NTFS, FAT32 or exFAT volume through its spare boot sector, and rebuilds the NTFS boot sector from the file table when both are lost, all in memory. “Repair RAW partition” writes the spare back after saving the old bytes. Do not let Windows format the volume.

**Drive letters** — lists every volume (disks, USB drives, cards, CD/DVD, floppies), with or without a letter and including RAW ones, and lets you give, change or remove the letter. Nothing is written to the media. The Windows drive is protected.

**Explore, mirror, convert** — recognizes NTFS, exFAT, FAT, BitLocker, ReFS, ext2/3/4, Btrfs, XFS, F2FS, SquashFS, LUKS, swap, LVM2, RAID, HFS+, APFS, ISO9660, ZFS and more, and reads ext2/3/4 from Windows (read only). Partition or disk to image and back, direct mirror, folder mirroring that moves removed files aside instead of deleting them, MBR ⇄ GPT, FAT → NTFS and `.img` ⇄ `.vhd`. The Windows disk is never accepted as a destination.

## Bootable USB drive

Writes an ISO or IMG file to a pen drive. **Everything on the pen drive is erased.** The method is chosen from the file, and you can force the other one:

- **Sector by sector** (IMG files and "hybrid" ISOs, which covers most Linux and rescue disks): the image is written as it is and then read back and compared byte by byte.
- **Copy files** (the Windows installer and other UEFI ISOs): the drive gets one FAT32 partition of up to 32 GB and the files are copied and compared. An `install.wim` over 4 GB is split with DISM, which comes with Windows.

Only USB, SD and removable drives are listed, never the disk Windows runs from, and you have to type a word to confirm. Drives made by copying files boot in **UEFI** mode only (not in legacy BIOS/CSM). An `install.esd` over 4 GB is not supported. Nothing inside the ISO is executed.

**Not tested on a real pen drive yet:** the copy, comparison and ISO mounting were tested with files; partitioning, formatting, raw writing and the DISM split were not.

**Health and rescue** — SMART (SATA) and NVMe health, speed test, read-only surface scan, rescue of a failing disk in several passes with a resumable map, fake capacity test for USB drives and cards, removal of the "shortcut virus" effects, and phone/tablet backup over MTP.

**Optical and removable media** — sector by sector rescue of CD/DVD/Blu-ray and floppies, audio CD to WAV. Copy protection is not circumvented.

## Windows repair

For a Windows that crashes or fails to update: `sfc /scannow`, DISM (CheckHealth, ScanHealth, RestoreHealth) and a
read-only `chkdsk` of the Windows disk, with their real output in the window. The commands are a fixed list and run
from System32. Operations that can replace system files ask first and cannot be stopped halfway.

## Command line

`recover drives | disks | layout | findparts | scan | recover | shadows | selftest`

`recover scan SH:<n>:<letter>` scans a shadow copy.

## Limits

- On SSDs with TRIM, deleted files are usually zeroed. Try shadow copies and write nothing to the disk.
- The partitioner only moves the right edge of a partition. FAT, exFAT, BitLocker and ReFS are not resized. NTFS is not expanded when mirrored to a bigger disk.
- Phones: Windows only shows existing files over MTP, so **deleted files cannot be recovered from the phone** by USB. App data and SMS are not covered.
- Many USB adapters, sticks and cards do not expose SMART. Bad sectors are only isolated at file system level (chkdsk).
- **Not tested on real hardware:** writing to physical disks, volume locking, formatting, SMART, chkdsk, VSS and optical drive commands were developed and tested against image files only. Reports and fixes are very welcome.
