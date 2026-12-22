# WhiteHats Crypt

Puts files and folders into a single password protected `.wh` file.

- Right-click a file or folder › **Encrypt with WhiteHats (.wh)**. Double-click a `.wh` file to open it. On Windows 11 the menu entry is under "Show more options".
- Opening always extracts into a new folder; nothing is overwritten.
- **There is no password recovery.** If you lose the password, the content is lost.
- Symbolic links and junctions are not included.

## Format

40-byte header (`WHCRYPT1`, flags, scrypt parameters, salt, nonce prefix, chunk size) followed by 1 MiB chunks encrypted with AES-256-GCM. The key comes from scrypt over the NFKC password. The header and the last-chunk mark are authenticated, so tampering and truncation are detected. File names are encrypted too. See `src/whcrypt.h`.

The code has automated tests but has not had an independent security audit.
