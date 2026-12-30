#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace rdlit {

struct StorageLayout {
    std::filesystem::path root;
    std::filesystem::path persons;
    std::filesystem::path organizations;
    std::filesystem::path rawData;
    std::filesystem::path rawInbox;
    std::filesystem::path unclassified;
    std::filesystem::path registry;
};

struct StorageResult {
    bool ok = false;
    std::string message;
};

StorageLayout makeStorageLayout(const std::filesystem::path& root);
StorageResult prepareStorage(const StorageLayout& layout);
std::size_t countFiles(const std::filesystem::path& directory);

} // namespace rdlit