#include "rdlit/storage.hpp"

#include <chrono>
#include <fstream>
#include <system_error>

namespace rdlit {

StorageLayout makeStorageLayout(const std::filesystem::path& root) {
    return StorageLayout{
        root,
        root / "Personas",
        root / "Organizaciones",
        root / "Raw Data",
        root / "Raw Data" / "Inbox",
        root / "Sin clasificar",
        root / "Registro"
    };
}

StorageResult prepareStorage(const StorageLayout& layout) {
    namespace fs = std::filesystem;
    std::error_code ec;

    if (fs::exists(layout.root, ec) && !ec && !fs::is_directory(layout.root, ec)) {
        return {false, "The selected storage path exists but is not a directory."};
    }
    ec.clear();

    fs::create_directories(layout.root, ec);
    if (ec) return {false, "Cannot create storage root: " + ec.message()};

    const fs::path directories[] = {
        layout.persons, layout.organizations, layout.rawData, layout.rawInbox,
        layout.unclassified, layout.registry
    };

    for (const auto& directory : directories) {
        ec.clear();
        fs::create_directories(directory, ec);
        if (ec) return {false, "Cannot create '" + directory.string() + "': " + ec.message()};
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path probe = layout.root / (".rdlit-write-test-" + std::to_string(stamp));
    {
        std::ofstream test(probe, std::ios::binary | std::ios::trunc);
        if (!test) return {false, "Storage folder is not writable."};
        test << "RDLIT storage validation";
        test.flush();
        if (!test) {
            test.close();
            fs::remove(probe, ec);
            return {false, "Storage write test failed."};
        }
    }

    ec.clear();
    fs::remove(probe, ec);
    if (ec) return {false, "Storage is writable, but the temporary validation file could not be removed."};

    return {true, "Storage is ready and writable."};
}

std::size_t countFiles(const std::filesystem::path& directory) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(directory, ec) || ec) return 0;

    std::size_t count = 0;
    fs::recursive_directory_iterator it(
        directory, fs::directory_options::skip_permission_denied, ec);
    const fs::recursive_directory_iterator end;

    while (it != end) {
        if (ec) {
            ec.clear();
            it.increment(ec);
            continue;
        }
        if (it->is_regular_file(ec) && !ec) ++count;
        ec.clear();
        it.increment(ec);
    }
    return count;
}

} // namespace rdlit