# Book Nook

Book Nook is a native Windows reader for PDF, EPUB, and TXT books. The reader stores books, bookmarks, highlights, position, and appearance preferences locally on the laptop.

## Automatic updates

Download and launch BookNook.exe from the Releases page. The launcher opens the currently installed reader immediately, then checks for newer public GitHub releases. A verified newer reader is staged and used the next time BookNook.exe is opened.

GitHub Actions packages the current reader into a launcher on every update to the main branch. App data is not sent to GitHub.

## Release pipeline

The current reader executable is stored as Base64 in release/BookNook.exe.b64 to let GitHub Actions produce the initial release. Replace that file when a new native reader build is ready. GitHub Actions creates a versioned release containing BookNook.exe and BookNookReader.exe.

