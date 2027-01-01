#include "rdlit/config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rdlit {
namespace {

std::string trim(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    if (first == value.end()) return {};
    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return std::string(first, last);
}

bool parseString(const std::string& raw, std::string& value) {
    const std::string text = trim(raw);
    if (text.size() < 2) return false;

    const char quote = text.front();
    if ((quote != '"' && quote != '\'') || text.back() != quote) return false;

    value.clear();
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        char ch = text[i];
        if (quote == '"' && ch == '\\') {
            // The final quote is the closing delimiter, not an escape target.
            if (++i >= text.size() - 1) return false;
            switch (text[i]) {
            case '\\': value.push_back('\\'); break;
            case '"': value.push_back('"'); break;
            case 'n': value.push_back('\n'); break;
            case 'r': value.push_back('\r'); break;
            case 't': value.push_back('\t'); break;
            default: return false;
            }
        } else {
            if (quote == '"' && ch == '"') return false;
            value.push_back(ch);
        }
    }
    return true;
}

std::string quoteToml(const std::string& value) {
    std::string result = "\"";
    for (const char ch : value) {
        if (ch == '\\' || ch == '"') result.push_back('\\');
        if (ch == '\n') {
            result += "\\n";
        } else if (ch == '\r') {
            result += "\\r";
        } else if (ch == '\t') {
            result += "\\t";
        } else {
            result.push_back(ch);
        }
    }
    result.push_back('"');
    return result;
}

std::filesystem::path pathFromUtf8(const std::string& value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const unsigned char ch : value) encoded.push_back(static_cast<char8_t>(ch));
    return std::filesystem::path(encoded);
}

std::string pathToUtf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

} // namespace

AppConfig loadConfig(
    const std::filesystem::path& configFile,
    const std::filesystem::path& applicationRoot) {

    AppConfig config;
    config.storageRoot = applicationRoot / "data" / "Contactos";

    std::ifstream input(configFile, std::ios::binary);
    if (!input) return config;

    bool inStorageSection = false;
    bool inAiSection = false;
    std::string line;
    while (std::getline(input, line)) {
        const std::string clean = trim(line);
        if (clean.empty() || clean.front() == '#') continue;

        if (clean.front() == '[' && clean.back() == ']') {
            const std::string section = trim(clean.substr(1, clean.size() - 2));
            inStorageSection = section == "storage";
            inAiSection = section == "ai";
            continue;
        }

        if (!inStorageSection && !inAiSection) continue;
        const auto equals = clean.find('=');
        if (equals == std::string::npos) continue;

        const std::string key = trim(clean.substr(0, equals));
        const std::string rawValue = trim(clean.substr(equals + 1));
        if (inStorageSection && key == "root") {
            std::string value;
            if (parseString(rawValue, value) && !value.empty()) {
                auto selected = pathFromUtf8(value);
                if (selected.is_relative()) selected = applicationRoot / selected;
                config.storageRoot = std::filesystem::absolute(selected).lexically_normal();
            }
        } else if (inStorageSection && key == "create_if_missing") {
            config.createStorageIfMissing = (rawValue == "true");
        } else if (inAiSection && key == "backend") {
            std::string value;
            if (parseString(rawValue, value) && !value.empty()) config.aiBackend = value;
        } else if (inAiSection && key == "model") {
            std::string value;
            if (parseString(rawValue, value) && !value.empty()) config.aiModel = value;
        } else if (inAiSection && key == "assistant_model") {
            std::string value;
            if (parseString(rawValue, value) && !value.empty()) config.assistantModel = value;
        } else if (inAiSection && key == "enabled") {
            config.aiEnabled = (rawValue == "true");
        }
    }

    return config;
}

bool saveStorageRoot(
    const std::filesystem::path& configFile,
    const std::filesystem::path& storageRoot) {

    std::vector<std::string> lines;
    {
        std::ifstream input(configFile, std::ios::binary);
        if (input) {
            std::string line;
            while (std::getline(input, line)) lines.push_back(line);
        }
    }

    bool storageSectionFound = false;
    bool rootFound = false;
    std::size_t storageSectionEnd = lines.size();

    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string clean = trim(lines[i]);
        if (clean.size() >= 2 && clean.front() == '[' && clean.back() == ']') {
            if (storageSectionFound) {
                storageSectionEnd = i;
                break;
            }
            storageSectionFound = (trim(clean.substr(1, clean.size() - 2)) == "storage");
            continue;
        }

        if (storageSectionFound) {
            const auto equals = clean.find('=');
            if (equals != std::string::npos && trim(clean.substr(0, equals)) == "root") {
                lines[i] = "root = " + quoteToml(pathToUtf8(storageRoot));
                rootFound = true;
                break;
            }
        }
    }

    if (!rootFound) {
        if (!storageSectionFound) {
            if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
            lines.emplace_back("[storage]");
            lines.emplace_back("root = " + quoteToml(pathToUtf8(storageRoot)));
            lines.emplace_back("create_if_missing = true");
        } else {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(storageSectionEnd),
                "root = " + quoteToml(pathToUtf8(storageRoot)));
        }
    }

    const auto temporary = configFile.parent_path() / (configFile.filename().wstring() + L".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        for (const auto& line : lines) output << line << "\n";
        output.flush();
        if (!output) {
            output.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
    }

#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), configFile.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return false;
    }
#else
    std::error_code ec;
    std::filesystem::rename(temporary, configFile, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return false;
    }
#endif
    return true;
}

} // namespace rdlit
