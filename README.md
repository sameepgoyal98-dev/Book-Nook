# Book Nook for Windows
Download [BookNook.exe](https://github.com/sameepgoyal98-dev/Book-Nook/releases/latest/download/BookNook.exe) and open it to read a PDF, EPUB, or TXT file. Your bookshelf, bookmarks, highlights and reading preferences are stored on your computer. Discuss in ChatGPT copies your selection or page for discussion. Google meaning opens a dictionary search.

## Updating
Open the same BookNook.exe each time. It starts the newest installed reader immediately, then checks this repository's latest public release. It stages a newer reader after checking GitHub's SHA-256 digest. The following launch uses it. The bundled reader works offline.

## Building
The native reader source is in native/. On Debian trixie x86-64, install gcc, binutils, libllvm19, python3 and python3-pil. Run python3 build_windows.py. The Windows x64 GUI reader is written to build/BookNook.exe.

A change to the reader, launcher, or build files on main starts a new release. You can also run Build Book Nook manually in GitHub Actions. The workflow builds the native reader, embeds it in the Windows launcher, and publishes both executables. Only source code and build configuration belong in this repository.
