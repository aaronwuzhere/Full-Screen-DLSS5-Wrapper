#include "effects/real/preset_store.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace real {
namespace {

using infra::Fail;
using infra::Result;
using infra::Status;

struct StoreCalls
{
    ApiCall pathTooLong;
    ApiCall openFile;
    ApiCall readFile;
    ApiCall fileTooLarge;
    ApiCall parseFile;
    ApiCall writeFile;
    ApiCall replaceFile;
};

constexpr StoreCalls kPresetCalls{
    ApiCall::PresetPathTooLong, ApiCall::OpenPresetFile, ApiCall::ReadPresetFile, ApiCall::PresetFileTooLarge, ApiCall::ParsePresetFile, ApiCall::WritePresetFile, ApiCall::ReplacePresetFile,
};

constexpr StoreCalls kStartupCalls{
    ApiCall::StartupPathTooLong, ApiCall::OpenStartupFile, ApiCall::ReadStartupFile, ApiCall::StartupFileTooLarge, ApiCall::ParseStartupFile, ApiCall::WriteStartupFile, ApiCall::ReplaceStartupFile,
};

[[nodiscard]] std::uint32_t PackParseError(const interior::PresetParseError& err) noexcept
{
    return (err.line.Get() << 8u) | static_cast<std::uint32_t>(err.kind);
}

[[nodiscard]] bool IsMissingFileError(DWORD code) noexcept
{
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND;
}

[[nodiscard]] bool FitsBuffer(LONGLONG size, std::size_t capacity) noexcept
{
    return size >= 0 && static_cast<std::uint64_t>(size) <= capacity;
}

[[nodiscard]] Result<interior::FilePath, Error> CheckedPath(const Result<interior::FilePath, infra::StringTooLong>& path, ApiCall pathTooLong) noexcept
{
    return path.transform_error([pathTooLong](infra::StringTooLong) { return Error{ pathTooLong, 0 }; });
}

[[nodiscard]] Result<DWORD, Error> VerifiedFileSize(HANDLE file, std::size_t capacity, const StoreCalls& calls) noexcept
{
    LARGE_INTEGER size{ .QuadPart = 0 }; // WAIVER(R2): filled once by GetFileSizeEx.
    return CheckBool(::GetFileSizeEx(file, &size), calls.readFile).and_then([&size, capacity, &calls]() -> Result<DWORD, Error> {
        if (!FitsBuffer(size.QuadPart, capacity))
            return Fail(Error{ calls.fileTooLarge, 0 });
        return static_cast<DWORD>(size.QuadPart);
    });
}

template <std::size_t Capacity, class Value, class ParseFn>
[[nodiscard]] Result<Value, Error> ReadAndParseFile(HANDLE file, const StoreCalls& calls, ParseFn parse) noexcept
{
    static constexpr auto ParseRead = [] [[nodiscard]] (std::string_view view, DWORD expected, DWORD readBytes, const StoreCalls& calls, ParseFn parse) noexcept -> Result<Value, Error> {
        if (readBytes != expected)
            return Fail(Error{ calls.readFile, readBytes });
        return parse(view).transform_error([&calls](const interior::PresetParseError& err) { return Error{ calls.parseFile, PackParseError(err) }; });
    };

    static constexpr auto ReadExact = [] [[nodiscard]] (HANDLE handle, DWORD expected, const StoreCalls& calls, ParseFn parse) noexcept -> Result<Value, Error> {
        std::array<char, Capacity> bytes{}; // WAIVER(R2): filled once by ReadFile before parsing.
        DWORD readBytes = 0;                // WAIVER(R2): filled once by ReadFile.
        return CheckBool(::ReadFile(handle, bytes.data(), expected, &readBytes, nullptr), calls.readFile).and_then([&] {
            return ParseRead(std::string_view(bytes.data(), expected), expected, readBytes, calls, parse);
        });
    };
    return VerifiedFileSize(file, Capacity, calls).and_then([file, &calls, parse](DWORD expected) { return ReadExact(file, expected, calls, parse); });
}

template <std::size_t Capacity, class Value, class ParseFn>
[[nodiscard]] Result<std::optional<Value>, Error> LoadOptionalFile(const interior::FilePath& path, const StoreCalls& calls, ParseFn parse) noexcept
{
    static constexpr auto MissingOrOpenError = [] [[nodiscard]] (ApiCall openCall) noexcept -> Result<std::optional<Value>, Error> {
        const DWORD code = ::GetLastError();
        return IsMissingFileError(code) ? Result<std::optional<Value>, Error>{ std::optional<Value>{} } : Fail(Error{ openCall, static_cast<std::uint32_t>(code) });
    };
    const HANDLE raw = ::CreateFileW(path.CString(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        return MissingOrOpenError(calls.openFile);
    const UniqueHandle file(raw);
    return ReadAndParseFile<Capacity, Value>(file.get(), calls, parse).transform([](const Value& value) { return std::optional<Value>{ value }; });
}

[[nodiscard]] Status<Error> WriteTempFile(const interior::FilePath& tempPath, std::string_view content, ApiCall writeCall) noexcept
{
    static constexpr auto FlushAndClose = [] [[nodiscard]] (UniqueHandle file, DWORD expected, DWORD written, ApiCall writeCall) noexcept -> Status<Error> {
        if (written != expected)
            return Fail(Error{ writeCall, written });
        return CheckBool(::FlushFileBuffers(file.get()), writeCall).and_then([&file, writeCall] { return CheckBool(::CloseHandle(file.release()), writeCall); });
    };

    static constexpr auto WriteAll = [] [[nodiscard]] (UniqueHandle file, std::string_view bytes, ApiCall writeCall) noexcept -> Status<Error> {
        const DWORD expected = static_cast<DWORD>(bytes.size());
        DWORD written = 0; // WAIVER(R2): filled once by WriteFile.
        return CheckBool(::WriteFile(file.get(), bytes.data(), expected, &written, nullptr), writeCall).and_then([&] { return FlushAndClose(std::move(file), expected, written, writeCall); });
    };
    const HANDLE raw = ::CreateFileW(tempPath.CString(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        return Fail(LastError(writeCall));
    return WriteAll(UniqueHandle(raw), content, writeCall);
}

[[nodiscard]] Status<Error> SaveAtomically(const Result<interior::FilePath, infra::StringTooLong>& target, const Result<interior::FilePath, infra::StringTooLong>& temp, std::string_view content,
                                           const StoreCalls& calls) noexcept
{
    return CheckedPath(target, calls.pathTooLong).and_then([&](const interior::FilePath& targetPath) {
        return CheckedPath(temp, calls.pathTooLong).and_then([&](const interior::FilePath& tempPath) {
            return WriteTempFile(tempPath, content, calls.writeFile).and_then([&] {
                return CheckBool(::MoveFileExW(tempPath.CString(), targetPath.CString(), MOVEFILE_REPLACE_EXISTING), calls.replaceFile);
            });
        });
    });
}

} // namespace

Result<interior::PresetBank, Error> LoadPresetBank(const interior::DirectoryPath& executableDirectory) noexcept
{
    return CheckedPath(interior::PresetFilePath(executableDirectory), kPresetCalls.pathTooLong).and_then([](const interior::FilePath& path) {
        return LoadOptionalFile<interior::kPresetFileCapacity, interior::PresetBank>(path, kPresetCalls, interior::ParsePresets).transform([](const std::optional<interior::PresetBank>& loaded) {
            return loaded.value_or(interior::PresetBank{});
        });
    });
}

// Interruption model (R24): presets are written to <stem>-presets.cfg.tmp, flushed, closed, and moved over
// <stem>-presets.cfg with MOVEFILE_REPLACE_EXISTING. An interruption before the move leaves the prior preset
// file intact; any leftover .tmp file is overwritten with CREATE_ALWAYS on the next save.
Status<Error> SavePresetBank(const interior::DirectoryPath& executableDirectory, const interior::PresetBank& slots) noexcept
{
    const interior::PresetFileText text = interior::SerializePresets(slots);
    return SaveAtomically(interior::PresetFilePath(executableDirectory), interior::PresetTempFilePath(executableDirectory), text.Get(), kPresetCalls);
}

Result<std::optional<interior::StartupState>, Error> LoadStartupState(const interior::DirectoryPath& executableDirectory) noexcept
{
    return CheckedPath(interior::StartupFilePath(executableDirectory), kStartupCalls.pathTooLong).and_then([](const interior::FilePath& path) {
        return LoadOptionalFile<interior::kStartupFileCapacity, interior::StartupState>(path, kStartupCalls, interior::ParseStartupState);
    });
}

// Interruption model (R24): settings are written to <stem>-settings.cfg.tmp, flushed, closed, and moved over
// <stem>-settings.cfg with MOVEFILE_REPLACE_EXISTING so an interrupted write never truncates the prior file.
Status<Error> SaveStartupState(const interior::DirectoryPath& executableDirectory, const interior::StartupState& state) noexcept
{
    const interior::StartupFileText text = interior::SerializeStartupState(state);
    return SaveAtomically(interior::StartupFilePath(executableDirectory), interior::StartupTempFilePath(executableDirectory), text.Get(), kStartupCalls);
}

} // namespace real
