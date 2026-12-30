#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace rdlit {

struct RawInputRecord {
    std::string id;
    std::string kind;
    std::string source;
    std::string receivedUtc;
    std::string originalFile;
    std::uint64_t originalBytes = 0;
    std::string originalSha256;
    std::string contextFile;
    std::uint64_t contextBytes = 0;
    std::string contextSha256;
    std::uint64_t redactionCount = 0;
    std::string redactionCategories;
    std::string processingState;
};

struct RawInputResult {
    bool ok = false;
    std::string message;
    RawInputRecord record;
    std::string originalText;
    std::string contextText;
};

// Persists the input after removing recognisable credentials and access tokens.
// The stored payload and its SHA-256 describe the redacted copy, not the
// unredacted text typed by the user. Context is sanitized independently.
RawInputResult captureRawText(
    const std::filesystem::path& inboxRoot,
    const std::string& originalText,
    const std::string& contextText = {});

// Reads the manifest and verifies stored payloads against their SHA-256 hashes.
RawInputResult readRawInput(
    const std::filesystem::path& inboxRoot,
    const std::string& id);

std::vector<RawInputRecord> listRawInputs(
    const std::filesystem::path& inboxRoot,
    std::string& error);

std::size_t countRawInputs(const std::filesystem::path& inboxRoot);

bool updateRawInputProcessingState(
    const std::filesystem::path& inboxRoot,
    const std::string& id,
    const std::string& state,
    std::string& error);

} // namespace rdlit