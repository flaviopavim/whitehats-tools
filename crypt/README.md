# Encryption and signatures

Pages of [WhiteHats File Manager](../file-manager/README.md). They put files and folders into a single password protected `.whz` file, hide data inside other files, sign files and compute hashes.

- Right-click a file or folder › **Encrypt with WhiteHats (.whz)**. Double-click a `.whz` file to open it. On Windows 11 the menu entry is under "Show more options". Files made up to version 2.6.0 end in `.wh`: open them from the Decrypt page.
- Opening always extracts into a new folder; nothing is overwritten.
- **There is no password recovery.** If you lose the password, the content is lost.
- Symbolic links and junctions are not included.

## Format

40-byte header (`WHCRYPT1`, flags, scrypt parameters, salt, nonce prefix, chunk size) followed by 1 MiB chunks encrypted with AES-256-GCM. The key comes from scrypt over the NFKC password. The header and the last-chunk mark are authenticated, so tampering and truncation are detected. File names are encrypted too. See `src/whcrypt.h`.

The code has automated tests but has not had an independent security audit.
