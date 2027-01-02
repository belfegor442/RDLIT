RDLIT
Raw Data Local Intelligence Terminal
====================================

Release: 0.7.0
Platform: Windows 10/11 x64
Implementation: C++20 / MSVC
Build system: CMake
Persistence: local filesystem (no SQLite)
Local inference: Ollama over loopback only

FIRST DISTRIBUTABLE RELEASE — 0.7.0
===================================
This package is a self-contained Windows x64 application bundle. Extract the
complete ZIP to a writable folder and run Run-RDLIT.bat. No compiler or
administrator rights are required for normal use.

FIRST-TIME LOCAL AI SETUP
1. Install Ollama for Windows from https://ollama.com/download.
2. Open PowerShell and download the shared local model:
     ollama pull qwen3:4b-instruct-2507-q4_K_M
   This model powers both the Interview assistant and the extraction model.
3. From the extracted RDLIT folder, create the RDLIT extraction model:
     powershell -NoProfile -ExecutionPolicy Bypass -File .\models\build_rdlit_model.ps1
4. Start Ollama if it is not already running:
     ollama serve
5. Run Run-RDLIT.bat.

The model download is several gigabytes and is not included in the release ZIP.
RDLIT does not download models automatically. Raw Data capture and filesystem
features remain available when Ollama is not connected; AI extraction and
Interview require the local model service.

INTERVIEW
The Interview section lets RDLIT ask one question at a time to build or extend
a contact dossier. Select an existing contact or specify a new one. Answers
remain temporary until the interview is finished; :cancel discards the session.
On finish, the transcript enters the normal Raw Data intake, redaction,
evidence-validation and review pipeline. Model output is a proposal, not
verified truth, and items requiring review remain subject to human approval.
PRODUCT PURPOSE
RDLIT is a local-first contact intelligence terminal. It commits incoming
text before interpretation, preserves a verifiable Raw Data record, and uses
local AI to propose structured contact facts. The application validates
evidence, attribution, field identifiers and field-specific semantics before
persisting facts or refreshing a dossier.

RELEASE 0.7.0
- Progressive dossier: a new person starts with only `Full Name: ...`.
- Dossiers are plain UTF-8 lists; each known attribute occupies one `Field: Value` line.
- No fixed categories, sections, predefined empty fields or generated templates.
- Open-vocabulary fields remain supported and receive readable labels.
- `profile.txt`, `dossier.txt` and `:person show` show the same current list.
- Source links and exact evidence remain in dedicated `sources/`, `facts/` and
  `facts/history/` records; the list stays free of IDs, timestamps and evidence.
- Explicitly stated age may be stored. Age is never calculated from birth_date.
- Existing generated V1/V2 dossier templates are removed during safe dossier refresh;
  person metadata, Raw Data, source links, fact records and history are retained.
- Extraction model: `rdlit-extractor:0.1.7`.

CORE CAPABILITIES
- Native Windows C++20 terminal application.
- Interactive terminal UI (TUI) with navigation, workspace, system status and command bar.
- Settings workspace: 1-5 switch General, Storage, AI, Privacy and Offline sections. Storage supports changing the data directory (P) and automatic directory creation (C). AI supports enable/disable (E) and editing extraction/interview model tags (X/A). Editable values persist in config/rdlit.toml. Privacy and offline policies are displayed read-only because the current build enforces them.
- Keyboard navigation: arrow keys, Tab, Enter, F1 Help, F2 Search, F3 Capture, F5 Refresh.
- The original command-line interface remains available when input/output are redirected or no interactive console is present.
- Single-line and multiline raw text capture.
- Optional user-supplied context stored separately from the captured text.
- Deterministic redaction of recognized secrets before durable Raw Data commit.
- Versioned manifests, byte lengths and SHA-256 integrity verification.
- Processing states: pending, processing, completed, needs_review, failed.
- Person CRUD, exact-name matching and verified dossier display.
- Local Ollama extraction into persons, facts and review items.
- Exact evidence checks against the committed source payload.
- Explicit subject attribution; unrelated people's facts are not transferred.
- Birth-date normalization from valid ISO dates or Spanish written-month
  dates; ambiguous numeric dates are routed to review. Explicit age extraction
  is supported separately and is never inferred from a birth date.
- Origin-country extraction requires explicit positive origin wording;
  birthplace and residence are not origin.
- Multi-value fact aggregation, evidence history and scalar conflict review.
- Read-only review commands that verify source hashes and evidence.
- Configurable filesystem storage root.

LOCAL MODEL
Model tag:
  rdlit-extractor:0.1.7

Base model:
  qwen3:4b-instruct-2507-q4_K_M

The model is an Ollama Modelfile/prompt customization of existing Qwen3
weights. It is not LoRA/QLoRA and does not fine-tune or modify the base weights.
Model weights are not bundled with the RDLIT source tree.

Prerequisites:
- Windows Ollama installed.
- The base model qwen3:4b-instruct-2507-q4_K_M already present locally.
- The local model can be created without downloading anything when the base
  model is already installed.

Create or rebuild the model:
  powershell -NoProfile -ExecutionPolicy Bypass -File .\models\build_rdlit_model.ps1

Start the local inference service:
  ollama serve

Run the release executable:
  .\Run-RDLIT.bat

The application connects only to 127.0.0.1:11434 using a no-proxy WinHTTP
session. It does not call a remote model API, download models automatically,
or start Ollama automatically. When Ollama is unavailable, Raw Data capture
remains available; inference is reported as unavailable/failed.

CONFIGURATION
Main configuration:
  config/rdlit.toml

Relevant settings:
  [application]
  version = "0.7.0"

  [storage]
  root = "../../data/Contactos"

  [ai]
  backend = "ollama"
  model = "rdlit-extractor:0.1.7"
  enabled = true
  remote_api = false

The storage path is relative to the executable directory. The supplied configuration resolves the default data root to the package-level
data/Contactos directory when using the included release folder layout.

Storage can also be inspected or changed at runtime:
  :storage
  :storage set "E:\My Data"

Changing the root does not move, copy or delete existing data. The application
does not silently migrate records between storage roots.

RAW INPUT COMMANDS
  <ordinary text>               Commit one line as raw input
  :capture                      Start multiline capture
  :capture --context "..."      Store separate user-supplied context
  :input list                   List input manifests
  :input show <ID>              Verify and display original/context
  :input verify <ID>            Verify payload hashes
  :review list                  List AI items requiring human review
  :review show <INPUT-ID>       Verify and inspect one review item

Inside multiline capture:
  :end      Commit
  :cancel   Discard unfinished capture
  ::end     Include the literal text ':end'

INTERACTIVE TERMINAL UI
The default launcher Run-RDLIT.bat starts the interactive TUI in a native
Windows console. Use the arrow keys to move through the navigation panel and
record lists, Tab to switch focus, and Enter to open a section or selected
record. F1 opens help, F2 searches contacts, F3 starts multiline Raw Data
capture, and F5 refreshes status. The RDLIT> command bar accepts the existing
commands and ordinary raw text. While editing a command, Left/Right move the
UTF-8-aware cursor, Home/End move to the beginning/end, Backspace removes the
previous character and Delete removes the next character. Long command results
can be browsed with Up/Down, PgUp/PgDn, Home and End when the command bar is
not being edited. Type :quit to close the application.
When stdin/stdout are redirected, the application automatically retains the
plain CLI mode for scripts and integration tests.

SYSTEM COMMANDS
  :help
  :status
  :storage
  :storage set "PATH"
  :scan
  :model
  :delivery <ve> <va> <vr> <de> <da> <dr>
  :review list
  :review show <INPUT-ID>
  :clear
  :quit

PERSON COMMANDS
  :person add "Name" "email@example.invalid" "Notes"
  :person list
  :person show <ID>
  :person search "query"
  :person edit <ID> <name|email|notes> "new value"

:person show reads the current plain-text dossier (`profile.txt`). Every
accepted attribute, including open-vocabulary fields, is listed. Source
evidence, Raw Data links and fact history remain separately preserved in
`sources/` and `facts/history/`. An explicitly stated
age is stored; an age is never calculated from birth_date.

DELIVERY SUMMARY
  :delivery <ve> <va> <vr> <de> <da> <dr>
  ve = values edited; va/vr = values added/removed.
  de = documents edited; da/dr = documents added/removed.
  Example: :delivery 3 5 2 2 3 1

The output is a colored terminal list with separate VALUES and DOCUMENTS
sections and individual Edited / Added / Removed entries. The command formats
caller-supplied counters; it does not edit documents or track changes
automatically.

STORAGE LAYOUT
<configured storage root>/
  Personas/<PERSON-ID>/
    profile.meta.txt
    profile.txt
    dossier.txt
    sources/<INPUT-ID>.txt
    facts/
      <FIELD>.txt
      history/<INPUT-ID>-<FIELD>-<SEQUENCE>.txt
  Raw Data/
    Inbox/<INPUT-ID>/
      original.txt
      manifest.txt
      context.txt       (optional; separate from original)
  Registro/
    AI Review/<INPUT-ID>.txt
  Organizaciones/
  Sin clasificar/

The exact directory contents depend on which features have been used. The
human-readable dossier is a normal text list (`Field: Value`) containing only
attributes currently known. There is no generated dossier template, category
section list or empty-field scaffold. `facts/<FIELD>.txt` holds the current
value for each learned field; its `history/` records retain source ID, SHA-256
and exact evidence. Every accepted observation is retained in history;
existing scalar values are not silently overwritten when a conflict arrives.
The Ollama JSON response is an extraction transport format only, not the
person dossier or its on-disk display format.

FACT EXTRACTION POLICY
Known fields include:
- age: exact age explicitly stated in the source; never inferred from birth_date.
- birth_date: valid strict ISO or Spanish written-month dates only.
- origin_country: explicit positive origin predicate only.
- sex, phone, email, social profiles, relationships, personality traits,
  interests, preferences, strengths, weaknesses, routines and similar facts
  only when directly stated and field-specific validation passes.

Open-vocabulary fields:
- A concrete attribute not represented by a known field may be stored under a
  new safe snake_case identifier (for example radio_license_class).
- The value must be supported by exact source evidence.
- Unknown fields are scalar by default; conflicting values go to review.
- All learned fields, including open-vocabulary attributes, are rendered directly as human-readable `Field: Value` lines.

Not accepted:
- Age inferred or calculated from birth_date. Only an age explicitly stated in source evidence is stored.
- Birthplace, residence, travel or nationality used as inferred origin.
- Inferred identity, sex/gender or other sensitive characteristics.
- Unsupported values, paraphrases, guesses or cross-person attribution.
- Ambiguous numeric dates such as 04/05/2012.
- Negated, questioned or contradictory claims.
- Secrets such as passwords, access tokens and recovery phrases.

The model response is untrusted. JSON Schema validates structure, not truth.
The C++ layer verifies source evidence, safe field identifiers, explicit
subject attribution and field-specific semantics. Fact persistence repeats
the safety checks before filesystem access. A deterministic date scanner
also detects ambiguous numeric birth dates independently of the model.
Unresolved items enter AI Review; review commands never automatically edit a
profile. Existing malformed or conflicting fact files are preserved.

OFFLINE, PRIVACY AND SECURITY
- Runtime inference is local through Ollama on 127.0.0.1:11434.
- No remote AI API, telemetry, automatic model download or SQLite database is
  part of the RDLIT runtime.
- Recognized secrets are redacted before durable Raw Data commit; the stored
  payload and its manifest hash refer to the committed, redacted content.
- Sensitive traits are never inferred from names, pronouns, writing style or
  behavior. Explicit fields are accepted only where the application policy
  permits and direct evidence exists.
- Files are not encrypted. Protect the Windows account and storage directory.
- RDLIT is not a hardened security product.

BUILD
Requirements:
- CMake 3.21+
- Visual Studio 2022 with Desktop development with C++ (MSVC C++20)
- Windows SDK with WinHTTP and BCrypt libraries
- Ollama and the local model for AI-specific tests/runtime

From this directory:
  cmake -S . -B build-v061-tui -G "Visual Studio 17 2022" -A x64
  cmake --build build-v061-tui --config Release --parallel 8
  ctest --test-dir build-v061-tui -C Release --output-on-failure

MODEL-ONLY REGRESSION
  powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\run_ai_regression.ps1 -Model rdlit-extractor:0.1.7

APPLICATION INTEGRATION
Uses a temporary storage root and restores the executable's configuration:
  powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\ai_app_integration.ps1 -Executable ".\Run-RDLIT.bat"

OPEN-VOCABULARY ATTRIBUTE TEST
Uses synthetic data, verifies dynamic fields in the dossier and checks secret
redaction before Raw Data commit:
  powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\openfields_dynamic_e2e.ps1 -Executable ".\Run-RDLIT.bat"

ENTITY RESOLUTION SAFETY TEST
Checks that an accent-only name variant is treated as a duplicate candidate,
not silently merged or created as a second profile:
  powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\entity_resolution_e2e.ps1 -Executable ".\Run-RDLIT.bat"

CURRENT LIMITATIONS
- Supported ingestion is terminal text only. File, URL, image, audio and video
  ingestion, OCR and transcription are not implemented.
- Extraction quality is bounded by the local model; deterministic C++ checks
  reduce unsupported output but do not make semantic interpretation infallible.
- AI Review is a human review queue, not an automatic truth resolver.
- Exact-name matching does not prove real-world identity. Case/diacritic-only
  name variants are detected as possible duplicates and sent to AI Review;
  RDLIT never merges those records automatically. There is no fuzzy,
  biometric or external identity matching.
- No organization-management CRUD or relationship-management interface.
- No multi-process storage locking or transaction journal.
- No file encryption or hardened security boundary.
- Fact-store schema migration tooling is not implemented.
- Raw-input manifests are versioned; only supported manifest structures can
  be read.

DESIGN RULES
- Commit the redacted Raw Data payload and verify its SHA-256 before inference.
- Never replace committed Raw Data with an interpretation.
- Treat model output as untrusted.
- Store facts separately with evidence and source provenance.
- Reject ambiguous dates, unsafe field names and conflicting scalar facts.
- Store age only when directly stated in exact source evidence; never calculate it from birth_date.
- Do not infer identity or sensitive traits.
- Do not claim ingestion formats or capabilities that are not implemented.
