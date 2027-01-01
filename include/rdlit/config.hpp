#pragma once

#include <filesystem>
#include <string>

namespace rdlit {

struct AppConfig {
    std::filesystem::path storageRoot;
    bool createStorageIfMissing = true;
    std::string aiBackend = "disabled";
    std::string aiModel = "rdlit-extractor:0.1.7";
    std::string assistantModel = "qwen3:4b-instruct-2507-q4_K_M";
    bool aiEnabled = false;
};

AppConfig loadConfig(
    const std::filesystem::path& configFile,
    const std::filesystem::path& applicationRoot);

bool saveStorageRoot(
    const std::filesystem::path& configFile,
    const std::filesystem::path& storageRoot);

} // namespace rdlit
