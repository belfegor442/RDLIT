# RDLIT

**Raw Data Local Intelligence Terminal**

RDLIT is a fully local Windows terminal for capturing and preserving raw user input before any analysis.

## Download

The current public test build is **RDLIT 0.3.2**.

Download RDLIT-0.3.2-win-x64.zip from the latest release:
https://github.com/belfegor442/RDLIT/releases/latest

1. Extract the ZIP.
2. Run START_RDLIT.bat.
3. Type :help for the command reference.

## Included in 0.3.2

- Colored terminal presentation with a restrained 16-color palette.
- Automatic single-line text capture.
- Multiline capture with :capture, :end and :cancel.
- Optional user context stored separately from the original.
- Filesystem-based entries with versioned manifests.
- SHA-256 integrity verification.
- Input listing, reading and verification.
- Person record add/list/show/search/edit commands.

## Offline operation

The application contains no network client, cloud backend, remote AI API or automatic model download. It does not require an internet connection to run.

## Limitations

This build captures text from the terminal. File import, links, images, audio, video, OCR, transcription, local AI, semantic search, organizations and relationships are not implemented. Files are not encrypted.

This is the first public test build, not a hardened production security product.

## Data

The initial workspace is created beside the application in data/Contactos. Use :storage to inspect the location or :storage set "PATH" to change it. Changing the storage path does not move or delete the previous data.
