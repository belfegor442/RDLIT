#include "rdlit/raw_input.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <map>
#include <sstream>
#include <set>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif

namespace rdlit {
namespace fs = std::filesystem;
namespace {

constexpr const char* kManifestVersion = "RDLIT_RAW_INPUT_V2";
constexpr const char* kLegacyManifestVersion = "RDLIT_RAW_INPUT_V1";
std::atomic<std::uint64_t> g_sequence{0};

std::string nowUtc() {
    const auto now = std::chrono::system_clock::now();
    const auto value = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &value);
#else
    gmtime_r(&value, &tm);
#endif
    std::ostringstream out;
    out << std::put_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    return out.str();
}

std::uint64_t processId() {
#ifdef _WIN32
    return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint64_t>(getpid());
#endif
}

std::string makeId() {
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto sequence = g_sequence.fetch_add(1, std::memory_order_relaxed) + 1;
    return "I-" + std::to_string(micros) + "-" +
        std::to_string(processId()) + "-" + std::to_string(sequence);
}

bool validId(const std::string& id) {
    if (id.size() < 7 || id.size() > 100 || id.rfind("I-", 0) != 0) {
        return false;
    }
    return std::all_of(id.begin() + 2, id.end(), [](unsigned char ch) {
        return (ch >= '0' && ch <= '9') || ch == '-';
    });
}

bool sha256Hex(const std::string& bytes, std::string& result, std::string& error) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<unsigned char> hashObject;
    std::array<unsigned char, 32> digest{};

    auto closeHandles = [&]() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        hash = nullptr;
        algorithm = nullptr;
    };

    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status < 0) {
        error = "Windows CNG could not open the SHA-256 provider.";
        closeHandles();
        return false;
    }

    DWORD objectLength = 0;
    DWORD returned = 0;
    status = BCryptGetProperty(
        algorithm, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<PUCHAR>(&objectLength), sizeof(objectLength),
        &returned, 0);
    if (status < 0 || objectLength == 0) {
        error = "Windows CNG could not obtain the SHA-256 workspace size.";
        closeHandles();
        return false;
    }

    DWORD digestLength = 0;
    status = BCryptGetProperty(
        algorithm, BCRYPT_HASH_LENGTH,
        reinterpret_cast<PUCHAR>(&digestLength), sizeof(digestLength),
        &returned, 0);
    if (status < 0 || digestLength != digest.size()) {
        error = "Windows CNG returned an unexpected SHA-256 digest size.";
        closeHandles();
        return false;
    }

    hashObject.resize(objectLength);
    status = BCryptCreateHash(
        algorithm, &hash, hashObject.data(), objectLength, nullptr, 0, 0);
    if (status < 0) {
        error = "Windows CNG could not create the SHA-256 hash.";
        closeHandles();
        return false;
    }

    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto remaining = bytes.size() - offset;
        const auto chunk = static_cast<ULONG>(
            std::min<std::size_t>(remaining, std::numeric_limits<ULONG>::max()));
        status = BCryptHashData(
            hash,
            reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data() + offset)),
            chunk, 0);
        if (status < 0) {
            error = "Windows CNG failed while hashing the input.";
            closeHandles();
            return false;
        }
        offset += chunk;
    }

    status = BCryptFinishHash(hash, digest.data(),
        static_cast<ULONG>(digest.size()), 0);
    if (status < 0) {
        error = "Windows CNG could not finalize the SHA-256 hash.";
        closeHandles();
        return false;
    }

    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (const auto byte : digest) {
        out << std::setw(2) << static_cast<unsigned int>(byte);
    }
    result = out.str();
    closeHandles();
    return true;
#else
    (void)bytes;
    (void)result;
    error = "This build has no configured cryptographic SHA-256 provider.";
    return false;
#endif
}

bool flushFileToDisk(const fs::path& path, std::string& error) {
#ifdef _WIN32
    HANDLE file = CreateFileW(
        path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = "Could not reopen the stored file for durable flush (Windows error " +
            std::to_string(GetLastError()) + ").";
        return false;
    }
    const BOOL flushed = FlushFileBuffers(file);
    const DWORD flushError = flushed ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!flushed) {
        error = "Could not flush the stored file to disk (Windows error " +
            std::to_string(flushError) + ").";
        return false;
    }
#else
    (void)path;
#endif
    return true;
}

bool writeDurableFile(
    const fs::path& path, const std::string& content, std::string& error) {
    if (content.size() > static_cast<std::size_t>(
            std::numeric_limits<std::streamsize>::max())) {
        error = "Input is too large for the current file writer.";
        return false;
    }

    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "Could not create " + path.filename().string() + ".";
            return false;
        }
        if (!content.empty()) {
            output.write(content.data(),
                static_cast<std::streamsize>(content.size()));
        }
        output.flush();
        if (!output) {
            error = "Writing " + path.filename().string() + " failed.";
            output.close();
            std::error_code ignored;
            fs::remove(path, ignored);
            return false;
        }
        output.close();
        if (output.fail()) {
            error = "Closing " + path.filename().string() + " failed.";
            std::error_code ignored;
            fs::remove(path, ignored);
            return false;
        }
    }

    if (!flushFileToDisk(path, error)) {
        std::error_code ignored;
        fs::remove(path, ignored);
        return false;
    }
    return true;
}

bool readBinaryFile(
    const fs::path& path, std::string& content, std::string& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "Cannot open " + path.filename().string() + ".";
        return false;
    }
    content.assign(std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>());
    if (input.bad()) {
        error = "Reading " + path.filename().string() + " failed.";
        return false;
    }
    return true;
}

struct RedactionResult {
    std::string text;
    std::uint64_t count = 0;
    std::set<std::string> categories;
};

bool asciiWordCharacter(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9') || ch == '_';
}

char asciiLower(unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') :
        static_cast<char>(ch);
}

bool startsWithInsensitive(
    const std::string& text, std::size_t position, const std::string& needle) {
    if (position + needle.size() > text.size()) return false;
    for (std::size_t i = 0; i < needle.size(); ++i) {
        if (asciiLower(static_cast<unsigned char>(text[position + i])) !=
            asciiLower(static_cast<unsigned char>(needle[i]))) return false;
    }
    return true;
}

bool tokenCharacter(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
        (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
        ch == '.' || ch == '+' || ch == '/' || ch == '=';
}

bool isKnownApiToken(const std::string& token) {
    const auto starts = [&](const char* prefix) {
        return startsWithInsensitive(token, 0, prefix);
    };
    return (starts("sk-") && token.size() >= 23) ||
        ((starts("ghp_") || starts("gho_") || starts("ghu_") ||
          starts("ghs_") || starts("ghr_")) && token.size() >= 24) ||
        (starts("glpat-") && token.size() >= 26) ||
        ((starts("xoxb-") || starts("xoxp-") || starts("xoxa-") ||
          starts("xoxr-") || starts("xoxs-")) && token.size() >= 16) ||
        (starts("akia") && token.size() == 20);
}

bool isJwt(const std::string& token) {
    if (token.rfind("eyJ", 0) != 0) return false;
    const auto first = token.find('.');
    if (first == std::string::npos || first < 10) return false;
    const auto second = token.find('.', first + 1);
    if (second == std::string::npos || second - first < 11 ||
        token.size() - second < 11) return false;
    return true;
}

bool findCredentialLabel(
    const std::string& line, std::size_t& valueStart) {
    static const std::vector<std::string> labels = {
        "one-time code", "one time code", "verification code",
        "recovery code", "seed phrase", "api_key", "api-key", "api key",
        "access_token", "access-token", "access token",
        "refresh_token", "refresh-token", "refresh token",
        "password", "passwd", "passphrase", "contraseÃ±a", "contrasena",
        "clave", "pin", "otp", "token", "secret",
        "codigo de verificacion", "cÃ³digo de verificaciÃ³n",
        "frase de recuperacion", "frase de recuperaciÃ³n"
    };

    for (std::size_t position = 0; position < line.size(); ++position) {
        for (const auto& label : labels) {
            if (!startsWithInsensitive(line, position, label)) continue;
            const std::size_t labelEnd = position + label.size();
            if (position > 0 &&
                asciiWordCharacter(static_cast<unsigned char>(line[position - 1]))) continue;
            if (labelEnd < line.size() &&
                asciiWordCharacter(static_cast<unsigned char>(line[labelEnd]))) continue;

            std::size_t cursor = labelEnd;
            while (cursor < line.size() &&
                (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
            if (startsWithInsensitive(line, cursor, "is") &&
                (cursor + 2 == line.size() || line[cursor + 2] == ' ' || line[cursor + 2] == '\t')) {
                cursor += 2;
                while (cursor < line.size() &&
                    (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
            } else if (startsWithInsensitive(line, cursor, "es") &&
                (cursor + 2 == line.size() || line[cursor + 2] == ' ' || line[cursor + 2] == '\t')) {
                cursor += 2;
                while (cursor < line.size() &&
                    (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
            } else if (cursor < line.size() && line[cursor] == '-') {
                if (cursor + 1 >= line.size() || line[cursor + 1] != '>') continue;
                cursor += 2;
                while (cursor < line.size() &&
                    (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
            } else if (cursor < line.size() && (line[cursor] == ':' || line[cursor] == '=')) {
                ++cursor;
                while (cursor < line.size() &&
                    (line[cursor] == ' ' || line[cursor] == '\t')) ++cursor;
            } else {
                continue;
            }
            if (cursor < line.size()) {
                valueStart = cursor;
                return true;
            }
        }
    }
    return false;
}

RedactionResult redactSensitiveInput(const std::string& input) {
    RedactionResult result;
    std::string working = input;

    // PEM private-key material can span multiple lines.
    std::size_t begin = 0;
    while ((begin = working.find("-----BEGIN ", begin)) != std::string::npos) {
        const auto keyMarker = working.find("PRIVATE KEY-----", begin);
        if (keyMarker == std::string::npos) break;
        const auto endMarker = working.find("-----END ", keyMarker);
        if (endMarker == std::string::npos) break;
        const auto endKeyMarker = working.find("PRIVATE KEY-----", endMarker);
        if (endKeyMarker == std::string::npos) break;
        const auto end = endKeyMarker + std::string("PRIVATE KEY-----").size();
        working.replace(begin, end - begin, "[REDACTED_PRIVATE_KEY]");
        ++result.count;
        result.categories.insert("private_key");
        begin += std::string("[REDACTED_PRIVATE_KEY]").size();
    }

    std::string output;
    output.reserve(working.size());
    std::size_t lineStart = 0;
    while (lineStart <= working.size()) {
        const auto newline = working.find('\n', lineStart);
        const auto lineEnd = newline == std::string::npos ? working.size() : newline;
        std::string line = working.substr(lineStart, lineEnd - lineStart);

        std::size_t valueStart = 0;
        if (findCredentialLabel(line, valueStart)) {
            line.replace(valueStart, std::string::npos, "[REDACTED]");
            ++result.count;
            result.categories.insert("credential");
        } else {
            struct Span { std::size_t start; std::size_t end; std::string category; };
            std::vector<Span> spans;

            // Bearer authorization values are redacted independently of labels.
            for (std::size_t position = 0; position < line.size(); ++position) {
                if (!startsWithInsensitive(line, position, "bearer")) continue;
                if (position > 0 && asciiWordCharacter(static_cast<unsigned char>(line[position - 1]))) continue;
                std::size_t tokenStart = position + 6;
                if (tokenStart < line.size() && line[tokenStart] != ' ' && line[tokenStart] != '\t') continue;
                while (tokenStart < line.size() &&
                    (line[tokenStart] == ' ' || line[tokenStart] == '\t')) ++tokenStart;
                std::size_t tokenEnd = tokenStart;
                while (tokenEnd < line.size() && tokenCharacter(static_cast<unsigned char>(line[tokenEnd]))) ++tokenEnd;
                while (tokenEnd > tokenStart &&
                    (line[tokenEnd - 1] == '.' || line[tokenEnd - 1] == ',' || line[tokenEnd - 1] == ';')) --tokenEnd;
                if (tokenEnd - tokenStart >= 16) spans.push_back({tokenStart, tokenEnd, "bearer_token"});
            }

            // Recognise common API-key prefixes and JWT-shaped access tokens.
            for (std::size_t position = 0; position < line.size();) {
                if (!tokenCharacter(static_cast<unsigned char>(line[position]))) {
                    ++position;
                    continue;
                }
                if (position > 0 && tokenCharacter(static_cast<unsigned char>(line[position - 1]))) {
                    ++position;
                    continue;
                }
                std::size_t tokenEnd = position;
                while (tokenEnd < line.size() && tokenCharacter(static_cast<unsigned char>(line[tokenEnd]))) ++tokenEnd;
                std::string token = line.substr(position, tokenEnd - position);
                while (!token.empty() &&
                    (token.back() == '.' || token.back() == ',' || token.back() == ';' ||
                     token.back() == '!' || token.back() == '?')) {
                    token.pop_back();
                    --tokenEnd;
                }
                if (isKnownApiToken(token)) spans.push_back({position, tokenEnd, "api_token"});
                else if (isJwt(token)) spans.push_back({position, tokenEnd, "api_token"});
                position = std::max(position + 1, tokenEnd);
            }

            std::sort(spans.begin(), spans.end(),
                [](const Span& left, const Span& right) { return left.start < right.start; });
            std::vector<Span> merged;
            for (const auto& span : spans) {
                if (merged.empty() || span.start > merged.back().end) {
                    merged.push_back(span);
                } else {
                    merged.back().end = std::max(merged.back().end, span.end);
                    if (span.category == "bearer_token") merged.back().category = span.category;
                }
            }
            for (auto it = merged.rbegin(); it != merged.rend(); ++it) {
                line.replace(it->start, it->end - it->start, "[REDACTED]");
                ++result.count;
                result.categories.insert(it->category);
            }
        }

        output += line;
        if (newline == std::string::npos) break;
        output.push_back('\n');
        lineStart = newline + 1;
    }

    result.text = std::move(output);
    return result;
}
bool validRedactionCategories(const std::string& categories) {
    if (categories.empty()) return true;
    static const std::set<std::string> allowed = {
        "credential", "api_token", "bearer_token", "private_key"
    };
    std::set<std::string> parsed;
    std::size_t start = 0;
    while (start < categories.size()) {
        const auto comma = categories.find(',', start);
        const auto end = comma == std::string::npos ? categories.size() : comma;
        const auto item = categories.substr(start, end - start);
        if (item.empty() || !allowed.count(item) || !parsed.insert(item).second) return false;
        if (comma == std::string::npos) return true;
        start = comma + 1;
    }
    return false;
}

std::string joinRedactionCategories(const std::set<std::string>& categories) {
    std::string result;
    for (const auto& category : categories) {
        if (!result.empty()) result += ",";
        result += category;
    }
    return result;
}
std::string manifestText(const RawInputRecord& record) {
    std::ostringstream out;
    out << kManifestVersion << '\n'
        << "id=" << record.id << '\n'
        << "kind=" << record.kind << '\n'
        << "source=" << record.source << '\n'
        << "received_utc=" << record.receivedUtc << '\n'
        << "original_file=" << record.originalFile << '\n'
        << "original_bytes=" << record.originalBytes << '\n'
        << "original_sha256=" << record.originalSha256 << '\n'
        << "context_file=" << record.contextFile << '\n'
        << "context_bytes=" << record.contextBytes << '\n'
        << "context_sha256=" << record.contextSha256 << '\n'
        << "redaction_count=" << record.redactionCount << '\n'
        << "redaction_categories=" << record.redactionCategories << '\n'
        << "processing_state=" << record.processingState << '\n';
    return out.str();
}


bool parseUnsigned(
    const std::string& text, std::uint64_t& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} &&
        parsed.ptr == text.data() + text.size();
}

bool readManifest(
    const fs::path& directory, RawInputRecord& record, std::string& error) {
    std::string text;
    if (!readBinaryFile(directory / "manifest.txt", text, error)) return false;

    std::istringstream input(text);
    std::string line;
    if (!std::getline(input, line)) {
        error = "Unsupported or corrupt raw-input manifest.";
        return false;
    }
    const bool versionTwo = line == kManifestVersion;
    if (!versionTwo && line != kLegacyManifestVersion) {
        error = "Unsupported or corrupt raw-input manifest version.";
        return false;
    }

    std::map<std::string, std::string> fields;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) {
            error = "Malformed raw-input manifest line.";
            return false;
        }
        const auto key = line.substr(0, equals);
        if (fields.count(key) != 0) {
            error = "Duplicate raw-input manifest field: " + key;
            return false;
        }
        fields.emplace(key, line.substr(equals + 1));
    }

    const char* required[] = {
        "id", "kind", "source", "received_utc", "original_file",
        "original_bytes", "original_sha256", "context_file",
        "context_bytes", "context_sha256", "processing_state"
    };
    for (const auto* key : required) {
        if (fields.find(key) == fields.end()) {
            error = std::string("Missing raw-input manifest field: ") + key;
            return false;
        }
    }

    record.id = fields["id"];
    record.kind = fields["kind"];
    record.source = fields["source"];
    record.receivedUtc = fields["received_utc"];
    record.originalFile = fields["original_file"];
    record.originalSha256 = fields["original_sha256"];
    record.contextFile = fields["context_file"];
    record.contextSha256 = fields["context_sha256"];
    record.processingState = fields["processing_state"];
    record.redactionCount = 0;
    record.redactionCategories.clear();

    if (versionTwo) {
        if (!fields.count("redaction_count") || !fields.count("redaction_categories") ||
            !parseUnsigned(fields["redaction_count"], record.redactionCount)) {
            error = "Raw-input manifest has invalid redaction metadata.";
            return false;
        }
        record.redactionCategories = fields["redaction_categories"];
        if (!validRedactionCategories(record.redactionCategories) ||
            ((record.redactionCount == 0) != record.redactionCategories.empty())) {
            error = "Raw-input manifest has inconsistent redaction metadata.";
            return false;
        }
    }

    const bool validProcessingState =
        record.processingState == "pending" ||
        record.processingState == "processing" ||
        record.processingState == "completed" ||
        record.processingState == "needs_review" ||
        record.processingState == "failed";
    if (!validId(record.id) || record.kind != "text" ||
        record.source != "terminal" || record.originalFile != "original.txt" ||
        !validProcessingState) {
        error = "Raw-input manifest contains an unsupported or unsafe value.";
        return false;
    }
    if (!parseUnsigned(fields["original_bytes"], record.originalBytes) ||
        !parseUnsigned(fields["context_bytes"], record.contextBytes)) {
        error = "Raw-input manifest contains an invalid byte count.";
        return false;
    }
    if (record.contextFile != "" && record.contextFile != "context.txt") {
        error = "Raw-input context path is invalid.";
        return false;
    }
    if (record.contextFile.empty() &&
        (record.contextBytes != 0 || !record.contextSha256.empty())) {
        error = "Raw-input manifest has inconsistent optional context fields.";
        return false;
    }
    if (!record.contextFile.empty() &&
        (record.contextBytes == 0 || record.contextSha256.size() != 64)) {
        error = "Raw-input manifest has incomplete context integrity fields.";
        return false;
    }
    if (record.originalSha256.size() != 64) {
        error = "Raw-input manifest has an invalid SHA-256 value.";
        return false;
    }
    return true;
}
bool verifyPayload(
    const fs::path& path,
    std::uint64_t expectedBytes,
    const std::string& expectedHash,
    std::string& content,
    std::string& error) {
    if (!readBinaryFile(path, content, error)) return false;
    if (content.size() != expectedBytes) {
        error = path.filename().string() + " size does not match the manifest.";
        return false;
    }
    std::string actualHash;
    if (!sha256Hex(content, actualHash, error)) return false;
    if (actualHash != expectedHash) {
        error = path.filename().string() + " SHA-256 does not match the manifest.";
        return false;
    }
    return true;
}

} // namespace

RawInputResult captureRawText(
    const fs::path& inboxRoot,
    const std::string& originalText,
    const std::string& contextText) {
    RawInputResult result;
    if (originalText.empty()) {
        result.message = "Empty input was not stored.";
        return result;
    }

    const RedactionResult sanitizedOriginal = redactSensitiveInput(originalText);
    const RedactionResult sanitizedContext = redactSensitiveInput(contextText);
    const std::string& storedOriginal = sanitizedOriginal.text;
    const std::string& storedContext = sanitizedContext.text;
    if (storedOriginal.empty()) {
        result.message = "Input became empty during sensitive-data sanitization; nothing was stored.";
        return result;
    }

    std::string hashError;
    RawInputRecord record;
    record.kind = "text";
    record.source = "terminal";
    record.receivedUtc = nowUtc();
    record.originalFile = "original.txt";
    record.originalBytes = static_cast<std::uint64_t>(storedOriginal.size());
    if (!sha256Hex(storedOriginal, record.originalSha256, hashError)) {
        result.message = hashError;
        return result;
    }
    if (!storedContext.empty()) {
        record.contextFile = "context.txt";
        record.contextBytes = static_cast<std::uint64_t>(storedContext.size());
        if (!sha256Hex(storedContext, record.contextSha256, hashError)) {
            result.message = hashError;
            return result;
        }
    }
    record.redactionCount = sanitizedOriginal.count + sanitizedContext.count;
    std::set<std::string> allCategories = sanitizedOriginal.categories;
    allCategories.insert(sanitizedContext.categories.begin(), sanitizedContext.categories.end());
    record.redactionCategories = joinRedactionCategories(allCategories);
    record.processingState = "pending";

    std::error_code ec;
    fs::create_directories(inboxRoot, ec);
    if (ec) {
        result.message = "Cannot prepare the raw-input inbox: " + ec.message();
        return result;
    }

    fs::path stagingDirectory;
    fs::path finalDirectory;
    bool allocated = false;
    for (int attempt = 0; attempt < 100; ++attempt) {
        record.id = makeId();
        stagingDirectory = inboxRoot / (".staging-" + record.id);
        finalDirectory = inboxRoot / record.id;
        ec.clear();
        if (fs::create_directory(stagingDirectory, ec)) {
            allocated = true;
            break;
        }
        if (ec && ec != std::errc::file_exists) {
            result.message = "Cannot allocate a staging directory: " + ec.message();
            return result;
        }
    }
    if (!allocated) {
        result.message = "Could not allocate a unique raw-input identifier.";
        return result;
    }

    auto failAndCleanup = [&](const std::string& message) {
        std::error_code ignored;
        fs::remove_all(stagingDirectory, ignored);
        result.message = message;
        return result;
    };

    if (!writeDurableFile(
            stagingDirectory / record.originalFile, storedOriginal, hashError)) {
        return failAndCleanup(hashError);
    }
    if (!storedContext.empty() &&
        !writeDurableFile(
            stagingDirectory / record.contextFile, storedContext, hashError)) {
        return failAndCleanup(hashError);
    }
    if (!writeDurableFile(
            stagingDirectory / "manifest.txt", manifestText(record), hashError)) {
        return failAndCleanup(hashError);
    }

    std::string stagedOriginal;
    if (!verifyPayload(stagingDirectory / record.originalFile,
            record.originalBytes, record.originalSha256, stagedOriginal, hashError)) {
        return failAndCleanup("Pre-commit verification failed: " + hashError);
    }
    if (!storedContext.empty()) {
        std::string stagedContext;
        if (!verifyPayload(stagingDirectory / record.contextFile,
                record.contextBytes, record.contextSha256, stagedContext, hashError)) {
            return failAndCleanup("Context pre-commit verification failed: " + hashError);
        }
    }

    ec.clear();
    fs::rename(stagingDirectory, finalDirectory, ec);
    if (ec) {
        return failAndCleanup("Could not commit the raw input: " + ec.message());
    }

    result.ok = true;
    result.message = record.redactionCount
        ? "Sensitive values were redacted before persistence; the stored copy was verified."
        : "Raw input persisted and verified.";
    result.record = std::move(record);
    result.originalText = storedOriginal;
    result.contextText = storedContext;
    return result;
}
RawInputResult readRawInput(const fs::path& inboxRoot, const std::string& id) {
    RawInputResult result;
    if (!validId(id)) {
        result.message = "Invalid raw-input ID.";
        return result;
    }

    const auto directory = inboxRoot / id;
    std::string error;
    if (!readManifest(directory, result.record, error)) {
        result.message = error;
        return result;
    }
    if (result.record.id != id) {
        result.message = "Manifest ID does not match its directory name.";
        return result;
    }
    if (!verifyPayload(
            directory / result.record.originalFile,
            result.record.originalBytes,
            result.record.originalSha256,
            result.originalText, error)) {
        result.message = "Original integrity verification failed: " + error;
        return result;
    }
    if (!result.record.contextFile.empty() &&
        !verifyPayload(
            directory / result.record.contextFile,
            result.record.contextBytes,
            result.record.contextSha256,
            result.contextText, error)) {
        result.message = "Context integrity verification failed: " + error;
        return result;
    }

    result.ok = true;
    result.message = "Manifest, original and optional context verified.";
    return result;
}

std::vector<RawInputRecord> listRawInputs(
    const fs::path& inboxRoot, std::string& error) {
    std::vector<RawInputRecord> records;
    error.clear();
    std::error_code ec;
    if (!fs::exists(inboxRoot, ec)) {
        if (ec) error = "Cannot inspect raw-input inbox: " + ec.message();
        return records;
    }
    if (!fs::is_directory(inboxRoot, ec) || ec) {
        error = "Raw-input inbox is not an accessible directory.";
        return records;
    }

    for (fs::directory_iterator it(inboxRoot, fs::directory_options::skip_permission_denied, ec),
         end; it != end && !ec; it.increment(ec)) {
        std::error_code typeError;
        if (!it->is_directory(typeError) || typeError) continue;
        const auto name = it->path().filename().string();
        if (!validId(name)) continue;

        RawInputRecord record;
        std::string manifestError;
        if (!readManifest(it->path(), record, manifestError) || record.id != name) {
            if (!error.empty()) error += " ";
            error += "Skipped " + name + ": " + manifestError;
            continue;
        }
        records.push_back(std::move(record));
    }
    if (ec) {
        if (!error.empty()) error += " ";
        error += "Inbox enumeration failed: " + ec.message();
    }

    std::sort(records.begin(), records.end(),
        [](const RawInputRecord& left, const RawInputRecord& right) {
            if (left.receivedUtc != right.receivedUtc) {
                return left.receivedUtc > right.receivedUtc;
            }
            return left.id > right.id;
        });
    return records;
}

std::size_t countRawInputs(const fs::path& inboxRoot) {
    std::string ignored;
    return listRawInputs(inboxRoot, ignored).size();
}

bool updateRawInputProcessingState(
    const fs::path& inboxRoot,
    const std::string& id,
    const std::string& state,
    std::string& error) {
    static const std::vector<std::string> allowed = {
        "pending", "processing", "completed", "needs_review", "failed"
    };
    if (!validId(id) ||
        std::find(allowed.begin(), allowed.end(), state) == allowed.end()) {
        error = "Invalid raw-input ID or processing state.";
        return false;
    }

    const fs::path directory = inboxRoot / id;
    RawInputRecord record;
    if (!readManifest(directory, record, error) || record.id != id) {
        if (error.empty()) error = "Raw-input manifest ID mismatch.";
        return false;
    }

    // Verify the immutable source before changing any processing metadata.
    std::string original;
    if (!verifyPayload(directory / record.originalFile,
            record.originalBytes, record.originalSha256, original, error)) {
        error = "Cannot update processing state because original integrity failed: " + error;
        return false;
    }

    record.processingState = state;
    const fs::path manifest = directory / "manifest.txt";
    const fs::path temporary = directory / "manifest.txt.tmp";
    if (!writeDurableFile(temporary, manifestText(record), error)) {
        return false;
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), manifest.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "Could not atomically update raw-input processing state (Windows error " +
            std::to_string(GetLastError()) + ").";
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
#else
    std::error_code ec;
    fs::rename(temporary, manifest, ec);
    if (ec) {
        error = "Could not atomically update raw-input processing state: " + ec.message();
        fs::remove(temporary, ec);
        return false;
    }
#endif
    error.clear();
    return true;
}

} // namespace rdlit