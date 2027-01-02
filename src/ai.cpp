#include "rdlit/ai.hpp"
#include "rdlit/contacts.hpp"
#include "rdlit/dossier.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <optional>
#include <regex>
#include <sstream>
#include <set>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace rdlit {
namespace fs = std::filesystem;
namespace {

struct JsonValue {
    enum class Type { nullValue, boolean, number, string, array, object };
    Type type = Type::nullValue;
    bool boolean = false;
    std::string text;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;
};

void appendUtf8(std::string& output, std::uint32_t codepoint) {
    if (codepoint <= 0x7Fu) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FFu) {
        output.push_back(static_cast<char>(0xC0u | (codepoint >> 6u)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint <= 0xFFFFu) {
        output.push_back(static_cast<char>(0xE0u | (codepoint >> 12u)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else {
        output.push_back(static_cast<char>(0xF0u | (codepoint >> 18u)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3Fu)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    }
}

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool parse(JsonValue& value, std::string& error) {
        if (input_.size() > 2u * 1024u * 1024u) {
            error = "JSON response exceeds the 2 MiB safety limit.";
            return false;
        }
        if (!parseValue(value, 0, error)) return false;
        skipWhitespace();
        if (position_ != input_.size()) {
            error = "Unexpected trailing bytes after JSON value.";
            return false;
        }
        return true;
    }

private:
    void skipWhitespace() {
        while (position_ < input_.size()) {
            const char ch = input_[position_];
            if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') break;
            ++position_;
        }
    }

    bool readHex4(std::uint32_t& value) {
        if (position_ + 4 > input_.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = input_[position_++];
            value <<= 4u;
            if (ch >= '0' && ch <= '9') value |= static_cast<std::uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') value |= static_cast<std::uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') value |= static_cast<std::uint32_t>(ch - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parseString(std::string& output, std::string& error) {
        if (position_ >= input_.size() || input_[position_] != '"') {
            error = "Expected JSON string.";
            return false;
        }
        ++position_;
        output.clear();
        while (position_ < input_.size()) {
            const unsigned char ch = static_cast<unsigned char>(input_[position_++]);
            if (ch == '"') return true;
            if (ch < 0x20u) {
                error = "Control character inside JSON string.";
                return false;
            }
            if (ch != '\\') {
                output.push_back(static_cast<char>(ch));
                continue;
            }
            if (position_ >= input_.size()) {
                error = "Incomplete JSON escape sequence.";
                return false;
            }
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u': {
                std::uint32_t codepoint = 0;
                if (!readHex4(codepoint)) {
                    error = "Invalid JSON Unicode escape.";
                    return false;
                }
                if (codepoint >= 0xD800u && codepoint <= 0xDBFFu) {
                    if (position_ + 2 > input_.size() ||
                        input_[position_] != '\\' || input_[position_ + 1] != 'u') {
                        error = "Unpaired high surrogate in JSON string.";
                        return false;
                    }
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!readHex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                        error = "Invalid low surrogate in JSON string.";
                        return false;
                    }
                    codepoint = 0x10000u +
                        (((codepoint - 0xD800u) << 10u) | (low - 0xDC00u));
                } else if (codepoint >= 0xDC00u && codepoint <= 0xDFFFu) {
                    error = "Unpaired low surrogate in JSON string.";
                    return false;
                }
                appendUtf8(output, codepoint);
                break;
            }
            default:
                error = "Unsupported JSON escape sequence.";
                return false;
            }
        }
        error = "Unterminated JSON string.";
        return false;
    }

    bool parseValue(JsonValue& value, unsigned depth, std::string& error) {
        if (depth > 32u) {
            error = "JSON nesting depth exceeds the safety limit.";
            return false;
        }
        skipWhitespace();
        if (position_ >= input_.size()) {
            error = "Unexpected end of JSON input.";
            return false;
        }
        const char ch = input_[position_];
        if (ch == '{') return parseObject(value, depth + 1, error);
        if (ch == '[') return parseArray(value, depth + 1, error);
        if (ch == '"') {
            value.type = JsonValue::Type::string;
            return parseString(value.text, error);
        }
        if (input_.substr(position_, 4) == "true") {
            position_ += 4;
            value.type = JsonValue::Type::boolean;
            value.boolean = true;
            return true;
        }
        if (input_.substr(position_, 5) == "false") {
            position_ += 5;
            value.type = JsonValue::Type::boolean;
            value.boolean = false;
            return true;
        }
        if (input_.substr(position_, 4) == "null") {
            position_ += 4;
            value.type = JsonValue::Type::nullValue;
            return true;
        }
        const std::size_t start = position_;
        if (ch == '-') ++position_;
        while (position_ < input_.size() &&
            ((input_[position_] >= '0' && input_[position_] <= '9') ||
             input_[position_] == '.' || input_[position_] == 'e' ||
             input_[position_] == 'E' || input_[position_] == '+' ||
             input_[position_] == '-')) {
            ++position_;
        }
        if (position_ == start) {
            error = "Unrecognized JSON value.";
            return false;
        }
        value.type = JsonValue::Type::number;
        value.text.assign(input_.substr(start, position_ - start));
        return true;
    }

    bool parseObject(JsonValue& value, unsigned depth, std::string& error) {
        ++position_;
        value.type = JsonValue::Type::object;
        value.object.clear();
        skipWhitespace();
        if (position_ < input_.size() && input_[position_] == '}') {
            ++position_;
            return true;
        }
        while (position_ < input_.size()) {
            skipWhitespace();
            std::string key;
            if (!parseString(key, error)) return false;
            skipWhitespace();
            if (position_ >= input_.size() || input_[position_] != ':') {
                error = "Expected ':' after JSON object key.";
                return false;
            }
            ++position_;
            JsonValue member;
            if (!parseValue(member, depth, error)) return false;
            if (!value.object.emplace(std::move(key), std::move(member)).second) {
                error = "Duplicate JSON object key.";
                return false;
            }
            skipWhitespace();
            if (position_ >= input_.size()) break;
            if (input_[position_] == '}') {
                ++position_;
                return true;
            }
            if (input_[position_] != ',') {
                error = "Expected ',' or '}' in JSON object.";
                return false;
            }
            ++position_;
        }
        error = "Unterminated JSON object.";
        return false;
    }

    bool parseArray(JsonValue& value, unsigned depth, std::string& error) {
        ++position_;
        value.type = JsonValue::Type::array;
        value.array.clear();
        skipWhitespace();
        if (position_ < input_.size() && input_[position_] == ']') {
            ++position_;
            return true;
        }
        while (position_ < input_.size()) {
            JsonValue item;
            if (!parseValue(item, depth, error)) return false;
            value.array.push_back(std::move(item));
            skipWhitespace();
            if (position_ >= input_.size()) break;
            if (input_[position_] == ']') {
                ++position_;
                return true;
            }
            if (input_[position_] != ',') {
                error = "Expected ',' or ']' in JSON array.";
                return false;
            }
            ++position_;
        }
        error = "Unterminated JSON array.";
        return false;
    }

    std::string_view input_;
    std::size_t position_ = 0;
};

const JsonValue* member(const JsonValue& object, const std::string& key) {
    if (object.type != JsonValue::Type::object) return nullptr;
    const auto found = object.object.find(key);
    return found == object.object.end() ? nullptr : &found->second;
}

bool stringMember(const JsonValue& object, const std::string& key, std::string& output) {
    const auto* value = member(object, key);
    if (!value || value->type != JsonValue::Type::string) return false;
    output = value->text;
    return true;
}

std::string jsonEscape(std::string_view input) {
    std::string output;
    output.reserve(input.size() + 16);
    for (const unsigned char ch : input) {
        switch (ch) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (ch < 0x20u) {
                constexpr char hex[] = "0123456789abcdef";
                output += "\\u00";
                output.push_back(hex[(ch >> 4u) & 0x0Fu]);
                output.push_back(hex[ch & 0x0Fu]);
            } else {
                output.push_back(static_cast<char>(ch));
            }
        }
    }
    return output;
}

#ifdef _WIN32
bool localHttpRequest(
    const wchar_t* method,
    const wchar_t* path,
    const std::string& requestBody,
    std::string& responseBody,
    std::string& error) {
    HINTERNET session = WinHttpOpen(
        L"RDLIT/0.7.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = "WinHTTP could not initialize.";
        return false;
    }
    WinHttpSetTimeouts(session, 2000, 2000, 90000, 90000);

    HINTERNET connection = WinHttpConnect(session, L"127.0.0.1", 11434, 0);
    if (!connection) {
        error = "Ollama is not listening on 127.0.0.1:11434.";
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET request = WinHttpOpenRequest(
        connection, method, path, nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!request) {
        error = "WinHTTP could not create the local request.";
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return false;
    }

    BOOL sent = FALSE;
    if (requestBody.empty()) {
        sent = WinHttpSendRequest(
            request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    } else {
        const wchar_t* headers = L"Content-Type: application/json; charset=utf-8\r\n";
        sent = WinHttpSendRequest(
            request, headers, static_cast<DWORD>(-1L),
            const_cast<char*>(requestBody.data()),
            static_cast<DWORD>(requestBody.size()),
            static_cast<DWORD>(requestBody.size()), 0);
    }
    if (!sent || !WinHttpReceiveResponse(request, nullptr)) {
        error = "Local Ollama request failed (WinHTTP error " +
            std::to_string(GetLastError()) + ").";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!WinHttpQueryHeaders(
            request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize,
            WINHTTP_NO_HEADER_INDEX) || statusCode < 200 || statusCode >= 300) {
        error = "Ollama returned HTTP status " + std::to_string(statusCode) + ".";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return false;
    }

    responseBody.clear();
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            error = "Could not query the local model response size.";
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connection);
            WinHttpCloseHandle(session);
            return false;
        }
        if (available == 0) break;
        if (responseBody.size() + available > 2u * 1024u * 1024u) {
            error = "Local model response exceeds the 2 MiB safety limit.";
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connection);
            WinHttpCloseHandle(session);
            return false;
        }
        std::vector<char> buffer(available);
        DWORD received = 0;
        if (!WinHttpReadData(request, buffer.data(), available, &received)) {
            error = "Could not read the local model response.";
            WinHttpCloseHandle(request);
            WinHttpCloseHandle(connection);
            WinHttpCloseHandle(session);
            return false;
        }
        responseBody.append(buffer.data(), received);
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return true;
}
#else
bool localHttpRequest(
    const wchar_t*, const wchar_t*, const std::string&,
    std::string&, std::string& error) {
    error = "The local Ollama HTTP client is currently implemented for Windows only.";
    return false;
}
#endif

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) {
            return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A'))
                                         : static_cast<char>(ch);
        });
    return value;
}

std::string trimAscii(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; });
    if (first == value.end()) return {};
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; }).base();
    return std::string(first, last);
}

// Conservative duplicate candidate check. This never merges records: names
// that differ only by case/diacritics are routed to human review.
bool sameNameIgnoringDiacritics(const std::string& left, const std::string& right) {
    const std::string a = trimAscii(left);
    const std::string b = trimAscii(right);
    if (a.empty() || b.empty()) return false;
#ifdef _WIN32
    const int aLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        a.data(), static_cast<int>(a.size()), nullptr, 0);
    const int bLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        b.data(), static_cast<int>(b.size()), nullptr, 0);
    if (aLength <= 0 || bLength <= 0) return false;
    std::wstring wideA(static_cast<std::size_t>(aLength), wchar_t{});
    std::wstring wideB(static_cast<std::size_t>(bLength), wchar_t{});
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a.data(),
            static_cast<int>(a.size()), wideA.data(), aLength) != aLength ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, b.data(),
            static_cast<int>(b.size()), wideB.data(), bLength) != bLength) return false;
    return CompareStringEx(LOCALE_NAME_INVARIANT,
        NORM_IGNORECASE | NORM_IGNORENONSPACE,
        wideA.data(), aLength, wideB.data(), bLength,
        nullptr, nullptr, 0) == CSTR_EQUAL;
#else
    return lowerAscii(a) == lowerAscii(b);
#endif
}

bool validCalendarDate(int yearValue, unsigned monthValue, unsigned dayValue) {
    using namespace std::chrono;
    const year_month_day date{year{yearValue}, month{monthValue}, day{dayValue}};
    return date.ok() && yearValue >= 1800 && yearValue <= 2200;
}

std::optional<std::string> normalizeBirthDateEvidenceInternal(const std::string& evidence) {
    const std::string lower = lowerAscii(evidence);
    const bool hasBirthCue =
        lower.find("naci") != std::string::npos ||
        lower.find("nacimiento") != std::string::npos ||
        lower.find("born") != std::string::npos ||
        lower.find("birth date") != std::string::npos;
    const bool negatedOrQuestioned =
        lower.find("no naci") != std::string::npos ||
        lower.find("nunca naci") != std::string::npos ||
        lower.find("no habia nacido") != std::string::npos ||
        lower.find("tal vez") != std::string::npos ||
        lower.find("quiz") != std::string::npos ||
        evidence.find('?') != std::string::npos ||
        evidence.find("\xC2\xBF") != std::string::npos;
    if (!hasBirthCue || negatedOrQuestioned) return std::nullopt;

    // Recognize only a complete YYYY-MM-DD token. A manual scanner avoids
    // accepting an ISO-looking substring inside a longer numeric string.
    const auto isAsciiDigit = [](unsigned char ch) {
        return ch >= '0' && ch <= '9';
    };
    const auto isIsoAdjacentToken = [](unsigned char ch) {
        return (ch >= '0' && ch <= '9') ||
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z') ||
            ch >= 0x80 || ch == '_' || ch == '/' || ch == '-';
    };
    std::optional<std::string> isoValue;
    if (evidence.size() >= 10) {
        for (std::size_t pos = 0; pos + 10 <= evidence.size(); ++pos) {
            if (!isAsciiDigit(static_cast<unsigned char>(evidence[pos])) ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 1])) ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 2])) ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 3])) ||
                evidence[pos + 4] != '-' ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 5])) ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 6])) ||
                evidence[pos + 7] != '-' ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 8])) ||
                !isAsciiDigit(static_cast<unsigned char>(evidence[pos + 9]))) {
                continue;
            }

            const unsigned char previous = pos == 0 ? 0 :
                static_cast<unsigned char>(evidence[pos - 1]);
            const unsigned char next = pos + 10 == evidence.size() ? 0 :
                static_cast<unsigned char>(evidence[pos + 10]);
            const bool leftBoundary = pos == 0 ||
                (!isIsoAdjacentToken(previous) && previous != '.');
            const bool decimalSuffix = next == '.' && pos + 11 < evidence.size() &&
                isAsciiDigit(static_cast<unsigned char>(evidence[pos + 11]));
            const bool rightBoundary = pos + 10 == evidence.size() ||
                (!isIsoAdjacentToken(next) && !decimalSuffix);
            if (!leftBoundary || !rightBoundary) continue;
            if (isoValue) return std::nullopt; // Multiple ISO dates are conflicting evidence.

            const int yearValue = std::stoi(evidence.substr(pos, 4));
            const unsigned monthValue = static_cast<unsigned>(std::stoi(evidence.substr(pos + 5, 2)));
            const unsigned dayValue = static_cast<unsigned>(std::stoi(evidence.substr(pos + 8, 2)));
            if (!validCalendarDate(yearValue, monthValue, dayValue)) return std::nullopt;
            isoValue = evidence.substr(pos, 10);
        }
    }
    if (isoValue) return isoValue;

    std::smatch match;
    static const std::regex spanishPattern(
        R"(([0-3]?[0-9])\s+de\s+([A-Za-z]+)\s+de\s+([0-9]{4}))",
        std::regex_constants::icase);
    if (!std::regex_search(evidence, match, spanishPattern)) {
        return std::nullopt; // Numeric formats such as 04/05/2012 are deliberately rejected.
    }

    const int dayValue = std::stoi(match[1].str());
    const std::string monthName = lowerAscii(match[2].str());
    const int yearValue = std::stoi(match[3].str());
    static const std::map<std::string, unsigned> months = {
        {"enero",1},{"febrero",2},{"marzo",3},{"abril",4},
        {"mayo",5},{"junio",6},{"julio",7},{"agosto",8},
        {"septiembre",9},{"setiembre",9},{"octubre",10},
        {"noviembre",11},{"diciembre",12}
    };
    const auto month = months.find(monthName);
    if (month == months.end() || dayValue < 1 ||
        !validCalendarDate(yearValue, month->second, static_cast<unsigned>(dayValue))) {
        return std::nullopt;
    }

    std::ostringstream normalized;
    normalized << std::setfill('0') << std::setw(4) << yearValue << '-'
               << std::setw(2) << month->second << '-'
               << std::setw(2) << dayValue;
    return normalized.str();
}

bool validateOriginCountry(const std::string& value, const std::string& evidence) {
    if (value.empty()) return false;
    const std::string lower = lowerAscii(evidence);
    if (lower.find(lowerAscii(value)) == std::string::npos) return false;
    const bool negatedOrQuestioned =
        lower.find("no es de ") != std::string::npos ||
        lower.find("no es originario de ") != std::string::npos ||
        lower.find("no es originaria de ") != std::string::npos ||
        lower.find("no procede de ") != std::string::npos ||
        lower.find("no proviene de ") != std::string::npos ||
        lower.find("no es cierto que ") != std::string::npos ||
        lower.find("no se sabe si ") != std::string::npos ||
        lower.find("tal vez") != std::string::npos ||
        lower.find("quiz") != std::string::npos ||
        evidence.find('?') != std::string::npos ||
        evidence.find("\xC2\xBF") != std::string::npos;
    if (negatedOrQuestioned) return false;

    const bool explicitOrigin =
        lower.find("es de ") != std::string::npos ||
        lower.find("originario de ") != std::string::npos ||
        lower.find("originaria de ") != std::string::npos ||
        lower.find("procede de ") != std::string::npos ||
        lower.find("proviene de ") != std::string::npos ||
        lower.find("su pais de origen es ") != std::string::npos ||
        lower.find("su país de origen es ") != std::string::npos;
    return explicitOrigin;
}

bool isSupportedFactField(const std::string& field) {
    // Open vocabulary: a field is accepted by a safe identifier contract,
    // not by membership in a predefined business taxonomy.
    if (field.empty() || field.size() > 63) return false;
    const auto alpha = [](unsigned char ch) {
        return ch >= 'a' && ch <= 'z';
    };
    const auto digit = [](unsigned char ch) {
        return ch >= '0' && ch <= '9';
    };
    if (!alpha(static_cast<unsigned char>(field.front())) ||
        field.back() == '_') return false;
    bool previousUnderscore = false;
    for (const unsigned char ch : field) {
        if (ch == '_') {
            if (previousUnderscore) return false;
            previousUnderscore = true;
        } else if (alpha(ch) || digit(ch)) {
            previousUnderscore = false;
        } else {
            return false;
        }
    }
    static const std::set<std::string> reserved = {
        "con", "prn", "aux", "nul", "clock$", "com1", "com2", "com3",
        "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2",
        "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };
    return reserved.count(field) == 0;
}

bool isMultiValueFactField(const std::string& field) {
    static const std::vector<std::string> fields = {
        "instagram", "tiktok", "x", "facebook", "linkedin", "other_social",
        "relationships", "family_relationship", "friend_relationship",
        "partner_relationship", "professional_relationship", "personality_traits",
        "strengths", "weaknesses", "hobbies", "likes", "dislikes", "preferences",
        "behavior_patterns", "routines", "recurring_events", "notes", "important_dates"
    };
    return std::find(fields.begin(), fields.end(), field) != fields.end();
}

bool isRelationshipFactField(const std::string& field) {
    return field == "relationships" || field == "family_relationship" ||
        field == "friend_relationship" || field == "partner_relationship" ||
        field == "professional_relationship";
}

bool containsInsensitive(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return false;
    return lowerAscii(haystack).find(lowerAscii(needle)) != std::string::npos;
}

bool isDerivedFactField(const std::string& field) {
    // "age" is allowed only when the source explicitly states it and the
    // proposed value is found verbatim in its evidence. Reject computed aliases.
    static const std::set<std::string> fields = {
        "age_years", "current_age", "years_old"
    };
    return fields.count(field) != 0;
}

bool validateGroundedFact(const AiFactProposal& fact) {
    if (!isSupportedFactField(fact.field) || isDerivedFactField(fact.field) ||
        fact.value.empty() || fact.value.size() > 2000 || fact.evidence.empty() ||
        fact.evidence.size() > 10000) return false;

    if (fact.field == "birth_date") {
        const auto normalized = normalizeBirthDateEvidenceInternal(fact.evidence);
        return normalized && *normalized == fact.value;
    }
    if (fact.field == "origin_country") {
        return validateOriginCountry(fact.value, fact.evidence);
    }
    if (fact.field == "age") {
        const auto evidence = lowerAscii(fact.evidence);
        const bool explicitAgeCue =
            evidence.find("años") != std::string::npos ||
            evidence.find("ano ") != std::string::npos ||
            evidence.find("edad") != std::string::npos ||
            evidence.find("years old") != std::string::npos ||
            evidence.find("year old") != std::string::npos ||
            evidence.find("years of age") != std::string::npos ||
            evidence.find("aged ") != std::string::npos ||
            evidence.find("age:") != std::string::npos ||
            evidence.find("age is ") != std::string::npos;
        return explicitAgeCue && containsInsensitive(fact.evidence, fact.value);
    }

    // Except for normalized birth dates, the proposed value must be copied
    // literally from the quoted source evidence. No model paraphrases are stored.
    if (!containsInsensitive(fact.evidence, fact.value)) return false;

    if (fact.field == "personality_traits") {
        const auto evidence = lowerAscii(fact.evidence);
        if (evidence.find("fortaleza") != std::string::npos ||
            evidence.find("debilidad") != std::string::npos) return false;
    }    if (fact.field == "sex") {
        const auto evidence = lowerAscii(fact.evidence);
        const bool explicitCue =
            evidence.find("sexo") != std::string::npos ||
            evidence.find("genero") != std::string::npos ||
            evidence.find("genero") != std::string::npos ||
            evidence.find("soy hombre") != std::string::npos ||
            evidence.find("soy mujer") != std::string::npos ||
            evidence.find("es hombre") != std::string::npos ||
            evidence.find("es mujer") != std::string::npos ||
            evidence.find("no binario") != std::string::npos ||
            evidence.find("non-binary") != std::string::npos;
        return explicitCue;
    }
    if (fact.field == "phone") {
        const auto digits = std::count_if(fact.value.begin(), fact.value.end(),
            [](unsigned char ch) { return ch >= '0' && ch <= '9'; });
        return digits >= 7;
    }
    if (fact.field == "email") {
        const auto at = fact.value.find('@');
        const auto dot = fact.value.find('.', at == std::string::npos ? 0 : at + 1);
        return at != std::string::npos && at > 0 &&
            dot != std::string::npos && dot > at + 1 && dot + 1 < fact.value.size();
    }
    if (fact.field == "instagram" || fact.field == "tiktok" || fact.field == "x" ||
        fact.field == "facebook" || fact.field == "linkedin" ||
        fact.field == "other_social") {
        const auto value = lowerAscii(fact.value);
        return value.find('@') != std::string::npos ||
            value.find("http://") != std::string::npos ||
            value.find("https://") != std::string::npos ||
            value.find(".com/") != std::string::npos;
    }
    return true;
}
std::string normalizeMentionName(std::string name) {
    name = trimAscii(std::move(name));
    // The local model sometimes includes the Spanish object preposition in
    // the entity name ("A Elena" instead of "Elena"). Keep source evidence,
    // but normalize the entity key before profile matching.
    if (name.size() > 2 && (name[0] == 'A' || name[0] == 'a') && name[1] == ' ') {
        name.erase(0, 2);
    }
    return trimAscii(std::move(name));
}

void appendDeterministicFacts(
    const std::string& originalText,
    const std::vector<AiPersonMention>& persons,
    std::vector<AiFactProposal>& output) {
    auto add = [&](const std::string& subject, const std::string& field,
                   const std::string& rawValue, const std::string& evidence) {
        std::string value = trimAscii(rawValue);
        if (field == "hobbies" && value.rfind("l ", 0) == 0) value.erase(0, 2);
        if (isRelationshipFactField(field) && value.rfind("es ", 0) == 0) value.erase(0, 3);
        if (subject.empty() || value.empty() || evidence.empty()) return;
        AiFactProposal fact{subject, field, value, evidence};
        if (!validateGroundedFact(fact)) return;
        const auto duplicate = std::find_if(output.begin(), output.end(),
            [&](const AiFactProposal& existing) {
                return existing.subjectName == fact.subjectName &&
                    existing.field == fact.field &&
                    lowerAscii(existing.value) == lowerAscii(fact.value);
            });
        if (duplicate == output.end()) output.push_back(std::move(fact));
    };

    auto isEmailChar = [](unsigned char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
            ch == '%' || ch == '+' || ch == '-';
    };
    auto isPhoneChar = [](unsigned char ch) {
        return (ch >= '0' && ch <= '9') || ch == '+' || ch == '-' ||
            ch == '(' || ch == ')' || ch == ' ' || ch == '.';
    };

    std::size_t lineStart = 0;
    while (lineStart <= originalText.size()) {
        const auto newline = originalText.find('\n', lineStart);
        const auto lineEnd = newline == std::string::npos ? originalText.size() : newline;
        const std::string line = originalText.substr(lineStart, lineEnd - lineStart);
        const std::string lower = lowerAscii(line);
        if (!line.empty()) {
            struct PersonPosition { std::size_t position; std::string name; };
            std::vector<PersonPosition> matches;
            for (const auto& person : persons) {
                const std::string name = normalizeMentionName(person.name);
                if (name.empty()) continue;
                const auto position = line.find(name);
                if (position != std::string::npos) {
                    const auto duplicate = std::find_if(matches.begin(), matches.end(),
                        [&](const PersonPosition& existing) { return existing.name == name; });
                    if (duplicate == matches.end()) matches.push_back({position, name});
                }
            }
            std::sort(matches.begin(), matches.end(),
                [](const PersonPosition& left, const PersonPosition& right) {
                    if (left.position != right.position) return left.position < right.position;
                    return left.name.size() > right.name.size();
                });

            if (!matches.empty()) {
                const std::string& subject = matches.front().name;
                const bool singleSubjectInLine = matches.size() == 1;
                const auto sentenceEnd = [&](std::size_t from) {
                    std::size_t end = line.find_first_of(".!?;", from);
                    return end == std::string::npos ? line.size() : end;
                };
                const auto captureAfter = [&](std::size_t start,
                    const std::vector<std::string>& stopPhrases = {}) {
                    std::size_t end = sentenceEnd(start);
                    for (const auto& stop : stopPhrases) {
                        const auto found = lower.find(stop, start);
                        if (found != std::string::npos) end = std::min(end, found);
                    }
                    return trimAscii(line.substr(start, end - start));
                };
                const auto afterPhrase = [&](const std::string& phrase,
                    const std::vector<std::string>& stopPhrases = {}) {
                    const auto position = lower.find(phrase);
                    if (position == std::string::npos) return std::string{};
                    return captureAfter(position + phrase.size(), stopPhrases);
                };

                // Birth date and origin are rule-extracted as well as model-extracted.
                if (singleSubjectInLine) {
                    const auto birth = normalizeBirthDateEvidenceInternal(line);
                    if (birth) add(subject, "birth_date", *birth, line);
                    const auto originPos = lower.find("es de ");
                    if (originPos != std::string::npos) {
                        add(subject, "origin_country",
                            captureAfter(originPos + 6, {" y "}), line);
                    } else {
                        const auto originPos2 = lower.find("originario de ");
                        if (originPos2 != std::string::npos) {
                            add(subject, "origin_country",
                                captureAfter(originPos2 + 14, {" y "}), line);
                        }
                    }
                }

                // Email address: exact token only, never infer from a display name.
                if (singleSubjectInLine) {
                    for (std::size_t at = 1; at + 3 < line.size(); ++at) {
                        if (line[at] != '@') continue;
                        std::size_t begin = at;
                        while (begin > 0 && isEmailChar(static_cast<unsigned char>(line[begin - 1]))) --begin;
                        std::size_t end = at + 1;
                        while (end < line.size() &&
                            ((line[end] >= 'a' && line[end] <= 'z') ||
                             (line[end] >= 'A' && line[end] <= 'Z') ||
                             (line[end] >= '0' && line[end] <= '9') ||
                             line[end] == '.' || line[end] == '-')) ++end;
                        while (end > at + 1 && line[end - 1] == '.') --end;
                        const std::string address = line.substr(begin, end - begin);
                        const auto dot = address.find('.', at - begin + 1);
                        if (begin < at && dot != std::string::npos &&
                            dot > at - begin + 1 && dot + 1 < address.size()) {
                            add(subject, "email", address, line);
                            break;
                        }
                    }
                }

                // Phone number requires an explicit telephone-related cue.
                if (singleSubjectInLine) {
                    static const std::vector<std::string> phoneCues = {
                        "telefono", "telÃ©fono", "movil", "mÃ³vil", "celular",
                        "whatsapp", "phone", "numero de telefono", "nÃºmero de telÃ©fono"
                    };
                    std::size_t cue = std::string::npos;
                    std::size_t cueLength = 0;
                    for (const auto& item : phoneCues) {
                        const auto found = lower.find(item);
                        if (found != std::string::npos &&
                            (cue == std::string::npos || found < cue)) {
                            cue = found;
                            cueLength = item.size();
                        }
                    }
                    // UTF-8 "telÃ©fono" contains a two-byte accented character.
                    // Locate the stable ASCII fragments instead of comparing mojibake literals.
                    if (cue == std::string::npos) {
                        const auto tel = lower.find("tel");
                        if (tel != std::string::npos) {
                            const auto fono = lower.find("fono", tel + 3);
                            if (fono != std::string::npos && fono - tel <= 6) {
                                cue = tel;
                                cueLength = fono + 4 - tel;
                            }
                        }
                    }                    if (cue != std::string::npos) {
                        std::size_t start = cue + cueLength;
                        while (start < line.size() &&
                            !((line[start] >= '0' && line[start] <= '9') || line[start] == '+')) ++start;
                        std::size_t end = start;
                        while (end < line.size() && isPhoneChar(static_cast<unsigned char>(line[end]))) ++end;
                        std::string number = trimAscii(line.substr(start, end - start));
                        while (!number.empty() &&
                            (number.back() == '.' || number.back() == ',')) number.pop_back();
                        add(subject, "phone", number, line);
                    }
                }

                // Social handles are stored against the platform explicitly named.
                if (singleSubjectInLine) {
                    static const std::pair<const char*, const char*> platforms[] = {
                        {"instagram","instagram"},{"tiktok","tiktok"},
                        {"twitter","x"},{"facebook","facebook"},
                        {"linkedin","linkedin"},{"snapchat","other_social"},
                        {"twitch","other_social"},{"youtube","other_social"},
                        {"discord","other_social"}
                    };
                    for (const auto& platform : platforms) {
                        const auto position = lower.find(platform.first);
                        if (position == std::string::npos) continue;
                        const auto at = line.find('@', position + std::strlen(platform.first));
                        const auto url = line.find("http", position + std::strlen(platform.first));
                        std::size_t start = std::string::npos;
                        if (at != std::string::npos && at - position < 100) start = at;
                        else if (url != std::string::npos && url - position < 100) start = url;
                        if (start == std::string::npos) continue;
                        std::size_t end = start;
                        while (end < line.size() && line[end] != ' ' && line[end] != '\t' &&
                            line[end] != ',' && line[end] != ';' && line[end] != ')' &&
                            line[end] != ']' && line[end] != '}') ++end;
                        while (end > start &&
                            (line[end - 1] == '.' || line[end - 1] == '!' || line[end - 1] == '?')) --end;
                        add(subject, platform.second, line.substr(start, end - start), line);
                    }
                }

                // Explicit sex/gender statements only.
                if (singleSubjectInLine) {
                    if (lower.find("es mujer") != std::string::npos ||
                        lower.find("soy mujer") != std::string::npos ||
                        lower.find("sexo: mujer") != std::string::npos ||
                        lower.find("genero: mujer") != std::string::npos ||
                        lower.find("gÃ©nero: mujer") != std::string::npos) {
                        add(subject, "sex", "mujer", line);
                    } else if (lower.find("es hombre") != std::string::npos ||
                        lower.find("soy hombre") != std::string::npos ||
                        lower.find("sexo: hombre") != std::string::npos ||
                        lower.find("genero: hombre") != std::string::npos ||
                        lower.find("gÃ©nero: hombre") != std::string::npos) {
                        add(subject, "sex", "hombre", line);
                    } else if (lower.find("no binario") != std::string::npos) {
                        add(subject, "sex", "no binario", line);
                    }
                }

                if (singleSubjectInLine) {
                    // Preferences, dislikes and positive interests.
                    auto value = afterPhrase("no le gusta ", {});
                    if (value.empty()) value = afterPhrase("no le gustan ", {});
                    if (!value.empty()) add(subject, "dislikes", value, line);

                    value = afterPhrase("prefiere ", {" y no le gusta", " y no le gustan"});
                    if (!value.empty() && value.rfind("que le llamen ", 0) != 0 &&
                        value.rfind("que la llamen ", 0) != 0) {
                        add(subject, "preferences", value, line);
                    }

                    const auto likePos = lower.find("le gusta ");
                    if (likePos != std::string::npos &&
                        !(likePos >= 3 && lower.substr(likePos - 3, 3) == "no ")) {
                        value = captureAfter(likePos + 9, {" y ", " pero "});
                        if (!value.empty()) {
                            add(subject, "likes", value, line);
                            add(subject, "hobbies", value, line);
                        }
                    }
                    const auto enjoyPos = lower.find("disfruta de");
                    if (enjoyPos != std::string::npos) {
                        std::size_t start = enjoyPos + std::string("disfruta de").size();
                        while (start < line.size() && line[start] == ' ') ++start;
                                                if (start + 1 < line.size() && line[start] == 'l' && line[start + 1] == ' ') start += 2;
value = captureAfter(start, {" y ", " pero "});
                        if (!value.empty()) add(subject, "hobbies", value, line);
