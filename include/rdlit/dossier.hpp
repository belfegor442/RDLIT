#pragma once
#include <cstddef>
#include <filesystem>
#include <string>

namespace rdlit {
bool refreshPersonDossier(
    const std::filesystem::path& personsRoot,
    const std::string& personId,
    std::string& error);

bool refreshAllPersonDossiers(
    const std::filesystem::path& personsRoot,
    std::size_t& refreshed,
    std::size_t& failed,
    std::string& error);
} // namespace rdlit