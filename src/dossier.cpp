#include "rdlit/dossier.hpp"
#include "rdlit/contacts.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rdlit {
namespace fs = std::filesystem;

namespace {
std::string oneLine(std::string value) {
    for (char& ch : value) {
        if (ch == '\r' || ch == '\n' || ch == '\t') ch = ' ';
    }
    return value;
}
bool validRawInputId(const std::string& value) {
    if (value.size() < 7 || value.size() > 100 || value.rfind("I-", 0) != 0) return false;
    return std::all_of(value.begin() + 2, value.end(),
        [](unsigned char ch) { return (ch >= '0' && ch <= '9') || ch == '-'; });
}

bool validSha256Hex(const std::string& value) {
    return value.size() == 64 && std::all_of(value.begin(), value.end(),
        [](unsigned char ch) {
            return (ch >= '0' && ch <= '9') ||
                   (ch >= 'a' && ch <= 'f') ||
                   (ch >= 'A' && ch <= 'F');
        });
}

std::string readCurrentFact(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    std::string line;
    if (!std::getline(input, line) || line != "RDLIT_FACT_V1") return {};
    while (std::getline(input, line)) {
        if (line.rfind("value=", 0) == 0) return line.substr(6);
    }
    return {};
}

bool writeAtomic(const fs::path& file, const std::string& content, std::string& error) {
    std::error_code ec;
    {
        std::ifstream existing(file, std::ios::binary);
        if (existing) {
            std::string previous;
            previous.assign(std::istreambuf_iterator<char>(existing), std::istreambuf_iterator<char>());
            if (!existing.bad() && previous == content) return true;
        }
    }
    fs::create_directories(file.parent_path(), ec);
    if (ec) {
        error = "Cannot create dossier directory: " + ec.message();
        return false;
    }
    fs::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            error = "Cannot create temporary dossier file.";
            return false;
        }
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.flush();
        if (!output) {
            error = "Dossier write failed.";
            output.close();
            fs::remove(temporary, ec);
            return false;
        }
        output.close();
        if (output.fail()) {
            error = "Dossier close failed.";
            fs::remove(temporary, ec);
            return false;
        }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), file.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "Atomic dossier replacement failed (Windows error " +
            std::to_string(GetLastError()) + ").";
        fs::remove(temporary, ec);
        return false;
    }
#else
    fs::rename(temporary, file, ec);
    if (ec) {
        error = "Atomic dossier replacement failed: " + ec.message();
        fs::remove(temporary, ec);
        return false;
    }
#endif
    return true;
}

bool validDynamicFieldId(const std::string& field) {
    if (field.empty() || field.size() > 63) return false;
    const auto alpha = [](unsigned char ch) { return ch >= 'a' && ch <= 'z'; };
    const auto digit = [](unsigned char ch) { return ch >= '0' && ch <= '9'; };
    if (!alpha(static_cast<unsigned char>(field.front())) || field.back() == '_') return false;
    bool previousUnderscore = false;
    for (const unsigned char ch : field) {
        if (ch == '_') {
            if (previousUnderscore) return false;
            previousUnderscore = true;
        } else if (alpha(ch) || digit(ch)) {
            previousUnderscore = false;
        } else return false;
    }
    static const std::set<std::string> reserved = {
        "con", "prn", "aux", "nul", "clock$", "com1", "com2", "com3",
        "com4", "com5", "com6", "com7", "com8", "com9", "lpt1", "lpt2",
        "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };
    return reserved.count(field) == 0;
}

std::map<std::string, std::string> loadFactValues(const fs::path& directory) {
    std::map<std::string, std::string> values;
    const fs::path facts = directory / "facts";
    std::error_code ec;
    if (!fs::is_directory(facts, ec) || ec) return values;
    for (fs::directory_iterator it(facts, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec) || ec || it->path().extension() != ".txt") {
            ec.clear();
            continue;
        }
        const std::string field = it->path().stem().string();
        if (!validDynamicFieldId(field)) continue;
        const auto value = readCurrentFact(it->path());
        if (!value.empty()) values.emplace(field, value);
    }
    return values;
}

std::string fieldLabel(const std::string& field) {
    if (field == "full_name") return "Full Name";
    if (field == "birth_date") return "Birth Date";
    if (field == "origin_country") return "Origin Country";
    if (field == "linkedin") return "LinkedIn";
    if (field == "tiktok") return "TikTok";
    if (field == "instagram") return "Instagram";
    if (field == "facebook") return "Facebook";
    if (field == "x") return "X";

    std::string label;
    bool capitalize = true;
    for (const unsigned char ch : field) {
        if (ch == '_') {
            label.push_back(' ');
            capitalize = true;
        } else {
            label.push_back(capitalize && ch >= 'a' && ch <= 'z'
                ? static_cast<char>(ch - ('a' - 'A'))
                : static_cast<char>(ch));
            capitalize = false;
        }
    }
    return label;
}

std::string visibleNotes(std::string notes) {
    const std::string legacyMarker =
        "Created from an explicit first-person contact introduction.";
    const auto firstBreak = notes.find('\n');
    std::string firstLine = notes.substr(0, firstBreak);
    if (!firstLine.empty() && firstLine.back() == '\r') firstLine.pop_back();
    const bool legacyGeneratedBlock = firstLine == legacyMarker;

    std::istringstream input(notes);
    std::ostringstream output;
    std::string line;
    bool first = true;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("Source input: ", 0) == 0) continue;
        if (legacyGeneratedBlock &&
            (line == legacyMarker || line.rfind("Evidence: ", 0) == 0)) {
            continue;
        }
        if (!first) output << " | ";
        output << line;
        first = false;
    }
    return output.str();
}

std::string renderDossier(
    const PersonRecord& person,
    const std::map<std::string, std::string>& facts) {
    std::map<std::string, std::string> values = facts;
    values["full_name"] = person.name;
    if (!values.count("email") && !person.email.empty()) values["email"] = person.email;
    if (!values.count("notes")) {
        const auto notes = visibleNotes(person.notes);
        if (!notes.empty()) values["notes"] = notes;
    }

    std::ostringstream output;
    if (!person.name.empty()) {
        output << "Full Name: " << oneLine(person.name) << '\n';
    }

    for (const auto& [field, value] : values) {
        if (field == "full_name" || field == "source_events" ||
            field == "last_updated_utc" || value.empty()) continue;
        output << fieldLabel(field) << ": " << oneLine(value) << '\n';
    }
    return output.str();
}
} // namespace


bool refreshPersonDossier(
    const fs::path& personsRoot,
    const std::string& personId,
    std::string& error) {
    error.clear();
    const auto personDirectory = personDirectoryPath(personsRoot, personId);
    if (personDirectory.empty()) {
        error = "Person directory could not be resolved for dossier refresh.";
        return false;
    }
    const auto profile = readPerson(personsRoot, personId);
    if (!profile.ok) {
        error = "Person profile could not be read for dossier refresh: " + profile.message;
        return false;
    }

    // Remove only legacy templates generated by previous RDLIT versions.
    // User-created files with another format are left untouched.
    const fs::path legacyTemplatePath = personDirectory / "dossier.template.txt";
    {
        std::ifstream legacyTemplate(legacyTemplatePath, std::ios::binary);
        std::string header;
        if (legacyTemplate && std::getline(legacyTemplate, header) &&
            (header == "RDLIT_DOSSIER_TEMPLATE_V1" ||
             header == "RDLIT_DOSSIER_TEMPLATE_V2")) {
            legacyTemplate.close();
            std::error_code removeError;
            fs::remove(legacyTemplatePath, removeError);
            if (removeError) {
                error = "Could not remove obsolete generated dossier template: " +
                    removeError.message();
                return false;
            }
        }
    }

    const auto facts = loadFactValues(personDirectory);
    std::set<std::string> sourceInputIds;

    // Backward compatibility: early 0.5.0 profiles stored this link in notes.
    std::istringstream legacyNotes(profile.person.notes);
    std::string noteLine;
    const std::string legacyPrefix = "Source input: ";
    while (std::getline(legacyNotes, noteLine)) {
        if (!noteLine.empty() && noteLine.back() == '\r') noteLine.pop_back();
        if (noteLine.rfind(legacyPrefix, 0) == 0) {
            const std::string rawId = noteLine.substr(legacyPrefix.size());
            if (validRawInputId(rawId)) sourceInputIds.insert(rawId);
        }
    }
    std::error_code ec;
    const fs::path history = personDirectory / "facts" / "history";
    const bool historyExists = fs::exists(history, ec);
    if (ec) {
        error = "Could not inspect dossier evidence history: " + ec.message();
        return false;
    }
    if (historyExists) {
        if (!fs::is_directory(history, ec) || ec) {
            error = "Dossier evidence history path exists but is not a readable directory.";
            return false;
        }
        for (fs::directory_iterator it(history, ec), end; it != end && !ec; it.increment(ec)) {
            if (it->is_regular_file(ec) && !ec) {
                std::ifstream factInput(it->path(), std::ios::binary);
                std::string factLine;
                while (std::getline(factInput, factLine)) {
                    if (factLine.rfind("raw_input_id=", 0) == 0) {
                        sourceInputIds.insert(factLine.substr(13));
                        break;
                    }
                }
                if (factInput.bad()) {
                    error = "Could not read dossier fact provenance: " + it->path().filename().string();
                    return false;
                }
            }
            ec.clear();
        }
        if (ec) {
            error = "Could not enumerate dossier evidence history: " + ec.message();
            return false;
        }
    }

    // Dedicated source records cover contact introductions that produced no facts.
    const fs::path sources = personDirectory / "sources";
    const bool sourcesExists = fs::exists(sources, ec);
    if (ec) {
        error = "Could not inspect profile source records: " + ec.message();
        return false;
    }
    if (sourcesExists) {
        if (!fs::is_directory(sources, ec) || ec) {
            error = "Profile source-record path exists but is not a readable directory.";
            return false;
        }
        for (fs::directory_iterator it(sources, ec), end; it != end && !ec; it.increment(ec)) {
            if (it->is_regular_file(ec) && !ec && it->path().extension() == ".txt") {
                std::ifstream sourceInput(it->path(), std::ios::binary);
                if (!sourceInput) {
                    error = "Could not read profile source record: " + it->path().filename().string();
                    return false;
                }

                std::string sourceLine;
                std::string sourceType;
                std::string rawId;
                std::string sourceHash;
                bool validHeader = false;
                while (std::getline(sourceInput, sourceLine)) {
                    if (sourceLine == "RDLIT_PROFILE_SOURCE_V1") validHeader = true;
                    else if (sourceLine.rfind("source_type=", 0) == 0) sourceType = sourceLine.substr(12);
                    else if (sourceLine.rfind("raw_input_id=", 0) == 0) rawId = sourceLine.substr(13);
                    else if (sourceLine.rfind("source_sha256=", 0) == 0) sourceHash = sourceLine.substr(14);
                }
                if (sourceInput.bad()) {
                    error = "Could not finish reading profile source record: " + it->path().filename().string();
                    return false;
                }
                if (!validHeader || sourceType != "contact_introduction" ||
                    !validRawInputId(rawId) || !validSha256Hex(sourceHash) ||
                    it->path().stem().string() != rawId) {
                    error = "Malformed or mismatched profile source record: " + it->path().filename().string();
                    return false;
                }
                sourceInputIds.insert(rawId);
            }
            ec.clear();
        }
        if (ec) {
            error = "Could not enumerate profile source records: " + ec.message();
            return false;
        }
    }

    const std::string rendered = renderDossier(profile.person, facts);
    if (!writeAtomic(personDirectory / "dossier.txt", rendered, error)) return false;
    return writeAtomic(personDirectory / "profile.txt", rendered, error);
}
bool refreshAllPersonDossiers(
    const fs::path& personsRoot,
    std::size_t& refreshed,
    std::size_t& failed,
    std::string& error) {
    refreshed = 0;
    failed = 0;
    error.clear();
    std::string listError;
    const auto people = listPeople(personsRoot, listError);
    if (!listError.empty()) error = listError;
    for (const auto& person : people) {
        std::string personError;
        if (refreshPersonDossier(personsRoot, person.id, personError)) {
            ++refreshed;
        } else {
            ++failed;
            if (!error.empty()) error += " ";
            error += person.id + ": " + personError;
        }
    }
    return failed == 0;
}
} // namespace rdlit