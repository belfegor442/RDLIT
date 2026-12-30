#pragma once
#include <cstddef>
#include <filesystem>
#include <string>

namespace rdlit {
enum class DataTxtPatchStatus { updated, unchanged, notFound, ambiguous, conflict, invalid, ioError };
struct DataTxtPatchResult {
    DataTxtPatchStatus status = DataTxtPatchStatus::invalid;
    std::string message;
    std::string previousValue;
    std::string newValue;
};
struct DataTxtReadResult {
    DataTxtPatchStatus status = DataTxtPatchStatus::invalid;
    std::string message;
    std::string value;
};
DataTxtReadResult readDataTxtField(
    const std::filesystem::path& file,
    const std::string& fieldLabel,
    const std::string& section = {});
struct DataTxtContactResolution {
    DataTxtPatchStatus status = DataTxtPatchStatus::invalid;
    std::string message;
    std::filesystem::path contactDirectory;
    std::size_t matches = 0;
};
DataTxtContactResolution resolveDataTxtContactByExactName(
    const std::filesystem::path& contactsRoot,
    const std::string& fullName);
DataTxtPatchResult patchDataTxtField(
    const std::filesystem::path& file,
    const std::string& fieldLabel,
    const std::string& newValue,
    const std::string& expectedCurrentValue = {},
    const std::string& section = {});
}