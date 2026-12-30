# RDLIT — Raw Data Local Intelligence Terminal

**Current project version: 0.6.1**  
Native Windows x64 application written in C++20, built with CMake and MSVC.

RDLIT is a local-first contact intelligence terminal. It commits incoming text as verifiable Raw Data before interpretation, then uses a local Ollama model to propose structured facts. The application validates evidence, attribution and field semantics before persisting records.

## Repository contents

- `src/`, `include/`: C++ application source and headers.
- `config/`: runtime configuration.
- `models/`: Ollama Modelfile and system prompt (not model weights).
- `tests/`: PowerShell integration, regression and safety tests.
- `training/`: model evaluation, dataset tooling and training scripts.
- `docs/`: architecture documentation.
- `RELEASE_NOTES.txt`: release history and 0.6.1 verification notes.
- `README.txt`: complete product documentation and build/run instructions.

## Build

Requirements: Windows 10/11 x64, CMake 3.21+, Visual Studio 2022 with Desktop development with C++, and the Windows SDK.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel 8
ctest --test-dir build -C Release --output-on-failure
```

## Privacy and repository scope

Runtime contact records, local model weights, virtual environments, caches, build directories and generated binaries are not stored in this source repository. RDLIT uses local inference through Ollama; it does not require a remote AI API.

See [README.txt](README.txt), [architecture](docs/ARCHITECTURE.txt) and [release notes](RELEASE_NOTES.txt) for full details.
