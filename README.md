# RDLIT 0.7.0

**Raw Data Local Intelligence Terminal**  
Windows 10/11 · x64 · C++20 · Local-first

RDLIT is a local-first contact intelligence terminal. It preserves incoming
text as verifiable Raw Data before local AI proposes structured contact facts.
Evidence, subject attribution and field semantics are checked before facts
are accepted into a progressive plain-text dossier.

## Download

Get RDLIT-0.7.0-win-x64.zip from the
[GitHub Releases](https://github.com/belfegor442/RDLIT/releases/latest) page,
extract the complete archive and run Run-RDLIT.bat.

## First-time setup

1. Install [Ollama for Windows](https://ollama.com/download).
2. In PowerShell, run: ollama pull qwen3:4b-instruct-2507-q4_K_M
3. From the extracted folder, run:
   powershell -NoProfile -ExecutionPolicy Bypass -File .\models\build_rdlit_model.ps1
4. Ensure Ollama is running (ollama serve).
5. Launch Run-RDLIT.bat.

The model download is several gigabytes and is not bundled. RDLIT does not
download models automatically. Raw Data capture works without Ollama; AI
extraction and Interview require the local model service.

## Main capabilities

- Native interactive Windows TUI and CLI.
- Immutable Raw Data capture with SHA-256 integrity manifests.
- Progressive UTF-8 contact dossiers with open-vocabulary fields.
- Local Ollama extraction with evidence and attribution validation.
- Human review for ambiguous or conflicting facts.
- Adaptive Interview: RDLIT asks one question at a time to complete a dossier.
- Settings workspace with General, Storage, AI, Privacy and Offline sections. Storage path, automatic directory creation, AI enablement and model tags are editable; enforced privacy/offline policies are shown as read-only.
- Secret redaction before durable Raw Data commit.
- Local filesystem storage; no cloud account or remote AI API.

## Data and privacy

Contact data is stored locally in the package's data/Contactos directory by
default. You can inspect or change the location using :storage. Changing the
storage root does not move or delete existing data. The application connects
to Ollama on loopback (127.0.0.1:11434) only.

## Build from source

See README.txt for architecture, configuration, testing and development
instructions. The distributable ZIP does not include source build tools or
model weights.

## Release contents

The release ZIP contains the Windows x64 executable, launcher, runtime
configuration, local model prompt/Modelfile and setup script, README and
release notes. Verify the archive using SHA256-0.7.0.txt.
