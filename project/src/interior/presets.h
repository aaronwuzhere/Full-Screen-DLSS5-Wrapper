#pragma once
#include "infrastructure/bounded_string.h"
#include "infrastructure/result.h"
#include "infrastructure/strong.h"
#include "interior/enums.h"
#include "interior/options.h"
#include "interior/sweep.h"
#include "interior/units.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace interior {

struct PresetLineNumberTag;
using PresetLineNumber = infra::Strong<std::uint32_t, PresetLineNumberTag>;
struct PresetLineNumberTag
{
    [[nodiscard]] static constexpr PresetLineNumber Parse(std::uint32_t raw) noexcept { return PresetLineNumber(raw); }
};

enum class PresetKeyStatus : std::uint8_t { Unassigned, Registered, Busy };

using PresetKeyStates = std::array<PresetKeyStatus, kPresetSlotCount>;
using PresetAssignedMask = std::array<bool, kPresetSlotCount>;

struct PresetSettings
{
    LiveSettings live;
    DisplayMode display;
    Fraction split;
    SourceSelection source;
    std::optional<RequestedMonitor> target;
    std::optional<RequestedAdapter> adapter;
    ColorFormat format;
    DownscaleFactor downscale;
    SrMode sr;
    SrPreset srPreset;
    MotionBackend motion;
    LevelIndex motionFinestLevel;
    GridSize nvofGrid;
    PerfLevel nvofPerf;
    CursorMode cursor;
    LogLevel logLevel;
    bool captureBorder;
    bool topmost;
    bool redirectionBitmap;
    bool debugLayer;
    bool indicator;
    bool cubinCache;
    DirectoryPath captureFolder;
    bool captureAllParameters;
    bool captureCursor;
    SweepSpec sweeps;
    [[nodiscard]] friend constexpr bool operator==(const PresetSettings&, const PresetSettings&) noexcept = default;
};

using PresetBank = std::array<std::optional<PresetSettings>, kPresetSlotCount>;

struct PresetState
{
    PresetBank slots;
    std::optional<PresetSlot> active;
    [[nodiscard]] friend constexpr bool operator==(const PresetState&, const PresetState&) noexcept = default;
};

enum class PresetEffectKind : std::uint8_t { None, Activate, Deactivate };

struct PresetTransition
{
    PresetState state;
    PresetEffectKind kind;
    std::optional<PresetSettings> applied;
    [[nodiscard]] friend constexpr bool operator==(const PresetTransition&, const PresetTransition&) noexcept = default;
};

struct StartupState
{
    PresetSettings settings;
    std::optional<PresetSlot> active;
    [[nodiscard]] friend constexpr bool operator==(const StartupState&, const StartupState&) noexcept = default;
};

using PresetSummary = infra::BoundedString<char, 96>;

// GROWTH-SITE: twelve slots with full settings and escaped 260-code-unit capture paths fit well inside 32 KB.
constexpr std::size_t kPresetFileCapacity = 32768;
using PresetFileText = infra::BoundedString<char, kPresetFileCapacity>;

// GROWTH-SITE: one startup line with full settings and an escaped 260-code-unit capture path fits inside 4 KB.
constexpr std::size_t kStartupFileCapacity = 4096;
using StartupFileText = infra::BoundedString<char, kStartupFileCapacity>;

enum class PresetParseErrorKind : std::uint8_t {
    MissingHeader,
    UnknownHeader,
    InvalidSlot,
    DuplicateSlot,
    MalformedEntry,
    InvalidValue,
    OutOfRange,
};

struct PresetParseError
{
    PresetParseErrorKind kind;
    PresetLineNumber line;
    [[nodiscard]] friend constexpr bool operator==(const PresetParseError&, const PresetParseError&) noexcept = default;
};

[[nodiscard]] SweepSpec DefaultSweepSpec() noexcept;
[[nodiscard]] CompareMode CompareOfDisplay(DisplayMode display) noexcept;
[[nodiscard]] PresetSettings DefaultPresetSettings(const DirectoryPath& captureFolder) noexcept;
[[nodiscard]] Options ApplyPresetToOptions(const Options& base, const PresetSettings& settings) noexcept;
[[nodiscard]] PresetSettings OverlayOptionsOnPreset(const PresetSettings& base, const Options& options) noexcept;
[[nodiscard]] PresetSettings UpdatedLivePreset(const PresetSettings& current, const LiveSettings& live, DisplayMode display, Fraction split, const SurfaceSettings& surface) noexcept;
[[nodiscard]] PresetState ReconcilePresetActive(const PresetState& state, const LiveSettings& current) noexcept;
[[nodiscard]] PresetTransition PressPreset(const PresetState& state, PresetSlot slot) noexcept;
[[nodiscard]] PresetState SavePreset(const PresetState& state, PresetSlot slot, const PresetSettings& settings) noexcept;
[[nodiscard]] PresetState ClearPreset(const PresetState& state, PresetSlot slot) noexcept;
[[nodiscard]] PresetAssignedMask AssignedPresetSlots(const PresetBank& slots) noexcept;
[[nodiscard]] PresetSummary DescribePresetSlot(const PresetState& state, const PresetKeyStates& keys, PresetSlot slot) noexcept;
[[nodiscard]] Result<FilePath, infra::StringTooLong> PresetFilePath(const DirectoryPath& executableDirectory) noexcept;
[[nodiscard]] Result<FilePath, infra::StringTooLong> PresetTempFilePath(const DirectoryPath& executableDirectory) noexcept;
[[nodiscard]] PresetFileText SerializePresets(const PresetBank& slots) noexcept;
[[nodiscard]] Result<PresetBank, PresetParseError> ParsePresets(std::string_view text) noexcept;
[[nodiscard]] Result<FilePath, infra::StringTooLong> StartupFilePath(const DirectoryPath& executableDirectory) noexcept;
[[nodiscard]] Result<FilePath, infra::StringTooLong> StartupTempFilePath(const DirectoryPath& executableDirectory) noexcept;
[[nodiscard]] StartupFileText SerializeStartupState(const StartupState& state) noexcept;
[[nodiscard]] Result<StartupState, PresetParseError> ParseStartupState(std::string_view text) noexcept;
[[nodiscard]] std::string_view Describe(PresetParseErrorKind kind) noexcept;

} // namespace interior
