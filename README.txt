RDLIT
Raw Data Local Intelligence Terminal
====================================

Release: 0.6.1
Platform: Windows 10/11 x64
Implementation: C++20 / MSVC
Build system: CMake
Persistence: local filesystem (no SQLite)
Local inference: Ollama over loopback only

PRODUCT PURPOSE
RDLIT is a local-first contact intelligence terminal. It commits incoming
text before interpretation, preserves a verifiable Raw Data record, and uses
local AI to propose structured contact facts. The application validates
evidence, attribution, field identifiers and field-specific semantics before
persisting facts or refreshing a dossier.

Release notes, architecture, build instructions and source code are included
in this repository. Runtime contact records and model weights are excluded.

See RELEASE_NOTES.txt and docs/ARCHITECTURE.txt for release details.
