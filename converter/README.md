# Converter

Part of [WhiteHats File Manager](../file-manager/README.md), under **Convert** in the side menu.

Converts files. The original is never changed and nothing is overwritten.

| Page | Does |
|---|---|
| Compressed files | ZIP, 7z, RAR, TAR, GZ, BZ2, XZ, CAB and ISO into ZIP, 7z, TAR, TAR.GZ, TAR.XZ, TAR.BZ2, GZ or a folder; compresses files and folders |
| Video | MP4 and WMV |
| Audio | MP3, M4A, WAV, FLAC and WMA, also extracting the audio of a video |
| Images | PNG, JPG, BMP, TIFF, GIF and PDF |
| Disk images | IMG/RAW, VHD, VHDX, flat VMDK and IMG.GZ, converted among themselves (ISO only as input) |

| Documents and data (no extra software) | CSV ↔ JSON ↔ XLSX, and to HTML; TXT/Markdown/HTML to DOCX, TXT or HTML; DOCX to TXT or HTML (text only); SRT ↔ VTT |
| Documents with layout | PDF, DOC, DOCX, ODT, RTF among themselves — needs LibreOffice or Microsoft Word |

It uses what Windows already has (`tar.exe`, Media Foundation, WIC), so nothing else has to be installed.

- **RAR**: reading works out of the box; *creating* RAR needs WinRAR installed (proprietary format).
- **More media formats** (MKV, WebM, AVI, MOV, OGG, Opus): put `ffmpeg.exe` next to the program or on the PATH.
- Password-protected archives are not supported.
