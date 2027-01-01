#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace rdlit {

struct AiPersonMention {
    std::string name;
    std::string evidence;
};

struct AiFactProposal {
    std::string subjectName;
    std::string field;
    std::string value;
    std::string evidence;
};

struct AiReviewItem {
    std::string reason;
    std::string evidence;
};

struct AiExtractionResult {
    bool ok = false;
    std::string message;
    std::vector<AiPersonMention> persons;
    std::vector<AiFactProposal> facts;
    std::vector<AiReviewItem> review;
};

struct AiChatTurn {
    std::string role;
    std::string content;
};

struct AiChatResult {
    bool ok = false;
    std::string response;
    std::string error;
};

struct AiApplyResult {
    bool ok = false;
    bool needsReview = false;
    std::size_t factsAdded = 0;
    std::size_t factsUnchanged = 0;
    std::size_t profilesCreated = 0;
    std::vector<std::string> messages;
};

AiExtractionResult extractFactsWithLocalModel(
    const std::string& originalText,
    const std::string& modelName);

AiChatResult generateInterviewQuestion(
    const std::string& modelName,
    const std::string& interviewContext,
    const std::vector<AiChatTurn>& history,
    const std::string& interviewInstruction);

AiApplyResult applyVerifiedFacts(
    const std::filesystem::path& personsRoot,
    const std::filesystem::path& reviewRoot,
    const std::string& rawInputId,
    const std::string& originalSha256,
    const AiExtractionResult& extraction);

bool isLocalOllamaAvailable(const std::string& modelName);

// Deterministic birth-date validation; independent of model output.
std::optional<std::string> normalizeBirthDateEvidence(const std::string& evidence);

// Deterministic preflight detector; independent of model output.
std::vector<std::string> findAmbiguousNumericBirthDates(const std::string& originalText);

// Deterministically recognizes explicit first-person contact introductions.
std::vector<AiPersonMention> findExplicitContactIntroductions(const std::string& originalText);

} // namespace rdlit
