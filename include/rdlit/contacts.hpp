#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace rdlit {
struct PersonRecord {
    std::string id;
    std::string name;
    std::string email;
    std::string notes;
    std::string createdUtc;
    std::string updatedUtc;
};
struct RecordResult {
    bool ok = false;
    std::string message;
    PersonRecord person;
};
RecordResult createPerson(const std::filesystem::path& personsRoot,
    const std::string& name, const std::string& email, const std::string& notes);
RecordResult readPerson(const std::filesystem::path& personsRoot, const std::string& id);
RecordResult updatePerson(const std::filesystem::path& personsRoot, const std::string& id,
    const std::string& field, const std::string& value);
std::vector<PersonRecord> listPeople(const std::filesystem::path& personsRoot,
    std::string& error);
std::vector<PersonRecord> searchPeople(const std::filesystem::path& personsRoot,
    const std::string& query, std::string& error);
std::filesystem::path personDirectoryPath(const std::filesystem::path& personsRoot,
    const std::string& personId);
}