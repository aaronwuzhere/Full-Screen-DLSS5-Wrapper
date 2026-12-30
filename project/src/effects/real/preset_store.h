#pragma once
#include "effects/real/com.h"
#include "interior/presets.h"

namespace real {

// Reads <stem>-presets.cfg beside the executable; an absent file means no presets have been saved yet.
[[nodiscard]] infra::Result<interior::PresetBank, Error> LoadPresetBank(const interior::DirectoryPath& executableDirectory) noexcept;

// Writes <stem>-presets.cfg atomically via <stem>-presets.cfg.tmp beside the executable.
[[nodiscard]] infra::Status<Error> SavePresetBank(const interior::DirectoryPath& executableDirectory, const interior::PresetBank& slots) noexcept;

// Reads <stem>-settings.cfg beside the executable; an absent file yields std::nullopt so factory defaults apply.
[[nodiscard]] infra::Result<std::optional<interior::StartupState>, Error> LoadStartupState(const interior::DirectoryPath& executableDirectory) noexcept;

// Writes <stem>-settings.cfg atomically via <stem>-settings.cfg.tmp beside the executable.
[[nodiscard]] infra::Status<Error> SaveStartupState(const interior::DirectoryPath& executableDirectory, const interior::StartupState& state) noexcept;

} // namespace real
