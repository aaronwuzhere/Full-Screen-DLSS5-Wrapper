// WAIVER(R31): the choice lookup over small ASCII name tables is generic over the enum type; the alternative is ten identical copies (R7).
#include "interior/presets.h"

#include "global_common.h"
#include "infrastructure/array_util.h"
#include "infrastructure/bounded_vector.h"
#include "infrastructure/fold.h"
#include "infrastructure/text.h"
#include "interior/plan.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <ranges>

namespace interior {
namespace {

using infra::Fail;

constexpr std::string_view kHeaderV1 = "dscreen-presets-v1";
constexpr std::string_view kHeader = "dscreen-presets-v2";
constexpr std::string_view kStartupHeaderV1 = "dscreen-settings-v1";
constexpr std::string_view kStartupHeader = "dscreen-settings-v2";
constexpr std::string_view kEmptyToken = "-";
constexpr std::size_t kExpectedTokenCountV1 = 47;
constexpr std::size_t kExpectedTokenCount = 48;
constexpr std::size_t kSlotLineCapacity = 2400;
constexpr std::size_t kEncodedPathCapacity = DirectoryPath::Capacity * 5 + 8;
constexpr std::size_t kTokenCapacity = 64;

using SlotLine = infra::BoundedString<char, kSlotLineCapacity>;
using EncodedPath = infra::BoundedString<char, kEncodedPathCapacity>;
using TokenText = infra::BoundedString<char, kTokenCapacity>;
using LineTokens = infra::BoundedVector<std::string_view, kExpectedTokenCount + 1>;

template <class T>
struct AsciiChoice
{
    std::string_view name;
    T value;
};

template <class T, std::size_t N>
[[nodiscard]] Result<T, PresetParseErrorKind> ParseAsciiChoice(const std::array<AsciiChoice<T>, N>& table, std::string_view text) noexcept
{
    const auto found = std::ranges::find_if(table, [text](const AsciiChoice<T>& entry) { return entry.name == text; });
    if (found == table.end())
        return Fail(PresetParseErrorKind::InvalidValue);
    return found->value;
}

template <class T, std::size_t N>
[[nodiscard]] std::string_view NameOfChoice(const std::array<AsciiChoice<T>, N>& table, T value) noexcept
{
    const auto found = std::ranges::find_if(table, [value](const AsciiChoice<T>& entry) { return entry.value == value; });
    return found == table.end() ? table[0].name : found->name;
}

constexpr std::array<AsciiChoice<bool>, 2> kBools{ { { "on", true }, { "off", false } } };
constexpr std::array<AsciiChoice<NrStyle>, 3> kStyles{ { { "standard", NrStyle::Standard }, { "natural", NrStyle::Natural }, { "cinematic", NrStyle::Cinematic } } };
constexpr std::array<AsciiChoice<DisplayMode>, 3> kDisplays{ { { "processed", DisplayMode::Processed }, { "split", DisplayMode::Split }, { "original", DisplayMode::Original } } };
constexpr std::array<AsciiChoice<ColorFormat>, 2> kFormats{ { { "rgba8", ColorFormat::Rgba8 }, { "rgba16f", ColorFormat::Rgba16f } } };
constexpr std::array<AsciiChoice<SrMode>, 3> kSrModes{ { { "auto", SrMode::Auto }, { "dlaa", SrMode::Dlaa }, { "off", SrMode::Off } } };
constexpr std::array<AsciiChoice<MotionBackend>, 3> kMotions{ { { "builtin", MotionBackend::BuiltIn }, { "nvof", MotionBackend::NvOpticalFlow }, { "none", MotionBackend::None } } };
constexpr std::array<AsciiChoice<GridSize>, 3> kGrids{ { { "1", GridSize::One }, { "2", GridSize::Two }, { "4", GridSize::Four } } };
constexpr std::array<AsciiChoice<PerfLevel>, 3> kPerfs{ { { "slow", PerfLevel::Slow }, { "medium", PerfLevel::Medium }, { "fast", PerfLevel::Fast } } };
constexpr std::array<AsciiChoice<CursorMode>, 3> kCursors{ { { "auto", CursorMode::Auto }, { "on", CursorMode::On }, { "off", CursorMode::Off } } };
constexpr std::array<AsciiChoice<LogLevel>, 4> kLogs{ { { "debug", LogLevel::Debug }, { "info", LogLevel::Info }, { "warn", LogLevel::Warn }, { "error", LogLevel::Error } } };

constexpr std::array<std::string_view, kPresetSlotCount> kSlotNames{ "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12" };

constexpr std::array<std::string_view, kSweepParameterCount> kSweepKeys{ "sweep-intensity", "sweep-structure", "sweep-tone", "sweep-skin", "sweep-style", "sweep-mask", "sweep-passes" };

[[nodiscard]] PresetSettings WithModelEnabled(const PresetSettings& s) noexcept
{
    const LiveSettings live{ true, s.live.tuning, s.live.passes, s.live.depthInverted, s.live.mvScaleX, s.live.mvScaleY, s.live.vsync, s.live.resetThreshold, s.live.depth };
    return PresetSettings{ live,
                           s.display,
                           s.split,
                           s.source,
                           s.target,
                           s.adapter,
                           s.format,
                           s.downscale,
                           s.sr,
                           s.srPreset,
                           s.motion,
                           s.motionFinestLevel,
                           s.nvofGrid,
                           s.nvofPerf,
                           s.cursor,
                           s.logLevel,
                           s.captureBorder,
                           s.topmost,
                           s.redirectionBitmap,
                           s.debugLayer,
                           s.indicator,
                           s.cubinCache,
                           s.captureFolder,
                           s.captureAllParameters,
                           s.captureCursor,
                           s.sweeps };
}

[[nodiscard]] bool IsConsumed(std::from_chars_result result, const char* end) noexcept
{
    return result.ec == std::errc() && result.ptr == end;
}

[[nodiscard]] Result<std::uint32_t, PresetParseErrorKind> ParseUInt(std::string_view text) noexcept
{
    static constexpr auto ParseNonEmpty = [] [[nodiscard]] (std::string_view src) noexcept -> Result<std::uint32_t, PresetParseErrorKind> {
        std::uint32_t value = 0; // WAIVER(R2): output of std::from_chars, read once after.
        const std::from_chars_result parsed = std::from_chars(src.data(), src.data() + src.size(), value);
        return IsConsumed(parsed, src.data() + src.size()) ? Result<std::uint32_t, PresetParseErrorKind>{ value } : Fail(PresetParseErrorKind::InvalidValue);
    };
    if (text.empty())
        return Fail(PresetParseErrorKind::InvalidValue);
    return ParseNonEmpty(text);
}

[[nodiscard]] Result<float, PresetParseErrorKind> ParseFloat(std::string_view text) noexcept
{
    static constexpr auto ParseNonEmpty = [] [[nodiscard]] (std::string_view src) noexcept -> Result<float, PresetParseErrorKind> {
        float value = 0.0f; // WAIVER(R2): output of std::from_chars, read once after.
        const std::from_chars_result parsed = std::from_chars(src.data(), src.data() + src.size(), value);
        return IsConsumed(parsed, src.data() + src.size()) ? Result<float, PresetParseErrorKind>{ value } : Fail(PresetParseErrorKind::InvalidValue);
    };
    if (text.empty())
        return Fail(PresetParseErrorKind::InvalidValue);
    return ParseNonEmpty(text);
}

[[nodiscard]] TokenText FormatFloat(float value) noexcept
{
    std::array<char, 32> buffer{}; // WAIVER(R2): a local buffer filled once by std::to_chars.
    const std::to_chars_result written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    ENSURE(written.ec == std::errc());
    const std::size_t length = static_cast<std::size_t>(written.ptr - buffer.data());
    return TokenText::Parse(std::string_view(buffer.data(), length)).value_or(TokenText{});
}

[[nodiscard]] TokenText KeyFloat(std::string_view key, float value) noexcept
{
    return infra::Formatted<kTokenCapacity>("{}={}", key, FormatFloat(value).Get());
}

[[nodiscard]] TokenText KeyUInt(std::string_view key, std::uint32_t value) noexcept
{
    return infra::Formatted<kTokenCapacity>("{}={}", key, value);
}

[[nodiscard]] TokenText KeyWord(std::string_view key, std::string_view word) noexcept
{
    return infra::Formatted<kTokenCapacity>("{}={}", key, word);
}

[[nodiscard]] TokenText KeyBool(std::string_view key, bool on) noexcept
{
    return KeyWord(key, NameOfChoice(kBools, on));
}

// --- path encoding and decoding ----------------------------------------------------

[[nodiscard]] bool IsLiteralPathCodeUnit(std::uint32_t unit) noexcept
{
    static constexpr auto IsVisibleAscii = [] [[nodiscard]] (std::uint32_t u) noexcept -> bool { return u >= 0x21u && u <= 0x7Eu; };
    return IsVisibleAscii(unit) && unit != static_cast<std::uint32_t>('%');
}

[[nodiscard]] EncodedPath EncodePath(const DirectoryPath& path) noexcept
{
    static constexpr auto AppendUnit = [] [[nodiscard]] (const EncodedPath& so, wchar_t ch) noexcept -> EncodedPath {
        const std::uint32_t unit = static_cast<std::uint16_t>(ch);
        if (IsLiteralPathCodeUnit(unit))
            return infra::Formatted<kEncodedPathCapacity>("{}{}", so.Get(), static_cast<char>(unit));
        return infra::Formatted<kEncodedPathCapacity>("{}%{:04X}", so.Get(), unit);
    };

    static constexpr auto EncodeNonEmpty = [] [[nodiscard]] (std::wstring_view raw) noexcept -> EncodedPath {
        if (raw == L"-")
            return infra::Formatted<kEncodedPathCapacity>("%002D");
        return std::ranges::fold_left(raw, EncodedPath{}, AppendUnit);
    };
    if (path.IsEmpty())
        return infra::Formatted<kEncodedPathCapacity>("{}", kEmptyToken);
    return EncodeNonEmpty(path.Get());
}

struct PathDecodeState
{
    std::array<wchar_t, DirectoryPath::Capacity> chars;
    std::size_t size;
    std::uint8_t hexRemaining;
    std::uint32_t code;
};

[[nodiscard]] Result<DirectoryPath, PresetParseErrorKind> DecodePath(std::string_view encoded) noexcept
{
    static constexpr auto HexNibble = [] [[nodiscard]] (char c) noexcept -> Result<std::uint32_t, PresetParseErrorKind> {
        static constexpr auto IsDecimalDigit = [] [[nodiscard]] (char ch) noexcept -> bool { return ch >= '0' && ch <= '9'; };
        static constexpr auto IsUpperHex = [] [[nodiscard]] (char ch) noexcept -> bool { return ch >= 'A' && ch <= 'F'; };
        static constexpr auto IsLowerHex = [] [[nodiscard]] (char ch) noexcept -> bool { return ch >= 'a' && ch <= 'f'; };
        static constexpr auto UpperNibble = [] [[nodiscard]] (char ch) noexcept -> Result<std::uint32_t, PresetParseErrorKind> {
            static constexpr auto LowerNibble = [] [[nodiscard]] (char lo) noexcept -> Result<std::uint32_t, PresetParseErrorKind> {
                return IsLowerHex(lo) ? Result<std::uint32_t, PresetParseErrorKind>{ static_cast<std::uint32_t>(lo - 'a') + 10u } : Fail(PresetParseErrorKind::InvalidValue);
            };
            return IsUpperHex(ch) ? Result<std::uint32_t, PresetParseErrorKind>{ static_cast<std::uint32_t>(ch - 'A') + 10u } : LowerNibble(ch);
        };
        return IsDecimalDigit(c) ? Result<std::uint32_t, PresetParseErrorKind>{ static_cast<std::uint32_t>(c - '0') } : UpperNibble(c);
    };

    static constexpr auto PushChar = [] [[nodiscard]] (const PathDecodeState& s, std::uint32_t unit) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
        static constexpr auto PushFitted = [] [[nodiscard]] (const PathDecodeState& s, std::uint32_t unit) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
            if (s.size >= DirectoryPath::Capacity)
                return Fail(PresetParseErrorKind::OutOfRange);
            return PathDecodeState{ infra::WithElement(s.chars, s.size, static_cast<wchar_t>(unit)), s.size + 1, 0u, 0u };
        };
        if (unit == 0u)
            return Fail(PresetParseErrorKind::InvalidValue);
        return PushFitted(s, unit);
    };

    static constexpr auto StepChar = [] [[nodiscard]] (const PathDecodeState& s, char c) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
        static constexpr auto StepHex = [] [[nodiscard]] (const PathDecodeState& s, char c) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
            static constexpr auto AdvanceHex = [] [[nodiscard]] (const PathDecodeState& s, std::uint32_t nextCode) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
                if (s.hexRemaining == 1u)
                    return PushChar(s, nextCode);
                return PathDecodeState{ s.chars, s.size, static_cast<std::uint8_t>(s.hexRemaining - 1u), nextCode };
            };
            return HexNibble(c).and_then([&s](std::uint32_t nibble) { return AdvanceHex(s, (s.code << 4u) | nibble); });
        };

        static constexpr auto StepPlain = [] [[nodiscard]] (const PathDecodeState& s, char c) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
            static constexpr auto StepLiteral = [] [[nodiscard]] (const PathDecodeState& s, std::uint32_t unit) noexcept -> Result<PathDecodeState, PresetParseErrorKind> {
                return IsLiteralPathCodeUnit(unit) ? PushChar(s, unit) : Fail(PresetParseErrorKind::InvalidValue);
            };
            if (c == '%')
                return PathDecodeState{ s.chars, s.size, 4u, 0u };
            return StepLiteral(s, static_cast<unsigned char>(c));
        };
        return s.hexRemaining == 0u ? StepPlain(s, c) : StepHex(s, c);
    };

    static constexpr auto FinishDecode = [] [[nodiscard]] (const PathDecodeState& s) noexcept -> Result<DirectoryPath, PresetParseErrorKind> {
        if (s.hexRemaining != 0u)
            return Fail(PresetParseErrorKind::InvalidValue);
        return DirectoryPath::Parse(std::wstring_view(s.chars.data(), s.size)).transform_error([](infra::StringTooLong) { return PresetParseErrorKind::OutOfRange; });
    };

    static constexpr auto DecodeNonEmpty = [] [[nodiscard]] (std::string_view text) noexcept -> Result<DirectoryPath, PresetParseErrorKind> {
        if (text == kEmptyToken)
            return DirectoryPath{};
        return infra::FoldResult(text, Result<PathDecodeState, PresetParseErrorKind>(PathDecodeState{ {}, 0, 0u, 0u }), StepChar).and_then(FinishDecode);
    };
    if (encoded.empty())
        return Fail(PresetParseErrorKind::InvalidValue);
    return DecodeNonEmpty(encoded);
}

// --- entry formatting and parsing --------------------------------------------------

[[nodiscard]] Result<std::string_view, PresetParseErrorKind> ExpectEntry(std::string_view token, std::string_view expectedKey) noexcept
{
    static constexpr auto KeyMatches = [] [[nodiscard]] (std::string_view token, std::size_t eq, std::string_view expectedKey) noexcept -> bool {
        return eq != std::string_view::npos && token.substr(0, eq) == expectedKey;
    };
    const std::size_t eq = token.find('=');
    if (!KeyMatches(token, eq, expectedKey))
        return Fail(PresetParseErrorKind::MalformedEntry);
    return token.substr(eq + 1);
}

template <class Tag>
[[nodiscard]] Result<typename decltype(Tag::Parse(0.0f))::value_type, PresetParseErrorKind> ParseStrongFloat(std::string_view token, std::string_view key) noexcept
{
    return ExpectEntry(token, key).and_then(ParseFloat).and_then([](float v) { return Tag::Parse(v).transform_error([](UnitError) { return PresetParseErrorKind::OutOfRange; }); });
}

template <class Tag>
[[nodiscard]] Result<typename decltype(Tag::Parse(0u))::value_type, PresetParseErrorKind> ParseStrongUInt(std::string_view token, std::string_view key) noexcept
{
    return ExpectEntry(token, key).and_then(ParseUInt).and_then([](std::uint32_t v) { return Tag::Parse(v).transform_error([](UnitError) { return PresetParseErrorKind::OutOfRange; }); });
}

[[nodiscard]] Result<bool, PresetParseErrorKind> ParseEntryBool(std::string_view token, std::string_view key) noexcept
{
    return ExpectEntry(token, key).and_then([](std::string_view v) { return ParseAsciiChoice(kBools, v); });
}

[[nodiscard]] TokenText FormatSource(const SourceSelection& source) noexcept
{
    switch (source.kind)
    {
    case MonitorSelectionKind::Primary: return KeyWord("source", "primary");
    case MonitorSelectionKind::All: return KeyWord("source", "all");
    case MonitorSelectionKind::Index: return KeyUInt("source", source.index.Get());
    }
    return KeyWord("source", "primary");
}

[[nodiscard]] Result<SourceSelection, PresetParseErrorKind> ParseSource(std::string_view token) noexcept
{
    static constexpr auto ParseSourceValue = [] [[nodiscard]] (std::string_view value) noexcept -> Result<SourceSelection, PresetParseErrorKind> {
        static constexpr auto ParseAllOrIndex = [] [[nodiscard]] (std::string_view rest) noexcept -> Result<SourceSelection, PresetParseErrorKind> {
            if (rest == "all")
                return SourceSelection{ MonitorSelectionKind::All, RequestedMonitorTag::Parse(0) };
            return ParseUInt(rest).transform([](std::uint32_t idx) { return SourceSelection{ MonitorSelectionKind::Index, RequestedMonitorTag::Parse(idx) }; });
        };
        if (value == "primary")
            return SourceSelection{ MonitorSelectionKind::Primary, RequestedMonitorTag::Parse(0) };
        return ParseAllOrIndex(value);
    };
    return ExpectEntry(token, "source").and_then(ParseSourceValue);
}

[[nodiscard]] TokenText FormatOptionalUInt(std::string_view key, std::optional<std::uint32_t> value) noexcept
{
    return value.has_value() ? KeyUInt(key, *value) : KeyWord(key, kEmptyToken);
}

[[nodiscard]] Result<std::optional<std::uint32_t>, PresetParseErrorKind> ParseOptionalUInt(std::string_view token, std::string_view key) noexcept
{
    static constexpr auto ValueOrEmpty = [] [[nodiscard]] (std::string_view value) noexcept -> Result<std::optional<std::uint32_t>, PresetParseErrorKind> {
        if (value == kEmptyToken)
            return std::optional<std::uint32_t>{};
        return ParseUInt(value).transform([](std::uint32_t v) { return std::optional<std::uint32_t>{ v }; });
    };
    return ExpectEntry(token, key).and_then(ValueOrEmpty);
}

[[nodiscard]] TokenText FormatSweep(std::size_t index, const SweepAxis& axis) noexcept
{
    return infra::Formatted<kTokenCapacity>("{}={}:{}", kSweepKeys[index], NameOfChoice(kBools, axis.on), axis.values);
}

[[nodiscard]] Result<SweepAxis, PresetParseErrorKind> ParseSweep(std::string_view token, std::size_t index) noexcept
{
    static constexpr auto ParseAxisValue = [] [[nodiscard]] (std::string_view value) noexcept -> Result<SweepAxis, PresetParseErrorKind> {
        const std::size_t colon = value.find(':');
        if (colon == std::string_view::npos)
            return Fail(PresetParseErrorKind::MalformedEntry);
        return ParseAsciiChoice(kBools, value.substr(0, colon)).and_then([value, colon](bool on) {
            return ParseUInt(value.substr(colon + 1)).transform([on](std::uint32_t count) { return SweepAxis{ on, count }; });
        });
    };
    return ExpectEntry(token, kSweepKeys[index]).and_then(ParseAxisValue);
}

[[nodiscard]] SlotLine AppendPart(const SlotLine& line, std::string_view part) noexcept
{
    return infra::Formatted<kSlotLineCapacity>("{} {}", line.Get(), part);
}

[[nodiscard]] SlotLine SerializeEntryLine(std::string_view headToken, const PresetSettings& p) noexcept
{
    static constexpr auto WithTokens = [] [[nodiscard]] (const SlotLine& start, std::span<const TokenText> parts) noexcept -> SlotLine {
        return std::ranges::fold_left(parts, start, [](const SlotLine& so, const TokenText& part) { return AppendPart(so, part.Get()); });
    };

    static constexpr auto LiveTokens = [] [[nodiscard]] (const LiveSettings& l) noexcept -> std::array<TokenText, 16> {
        return { KeyBool("nr", l.neuralRendering),
                 KeyUInt("preset", l.tuning.preset.Get()),
                 KeyFloat("intensity", l.tuning.intensity.Get()),
                 KeyWord("style", NameOfChoice(kStyles, l.tuning.style)),
                 KeyFloat("local-structure", l.tuning.localStructure.Get()),
                 KeyFloat("local-tone", l.tuning.localTone.Get()),
                 KeyFloat("skin", l.tuning.skinStructure.Get()),
                 KeyBool("automask", l.tuning.autoMask),
                 KeyBool("ui-correction", l.tuning.uiCorrection),
                 KeyUInt("passes", l.passes.Get()),
                 KeyBool("depth-inverted", l.depthInverted),
                 KeyFloat("mv-scale-x", l.mvScaleX.Get()),
                 KeyFloat("mv-scale-y", l.mvScaleY.Get()),
                 KeyBool("vsync", l.vsync),
                 KeyFloat("reset-threshold", l.resetThreshold.Get()),
                 KeyFloat("depth", l.depth.Get()) };
    };

    static constexpr auto SessionTokens = [] [[nodiscard]] (const PresetSettings& p) noexcept -> std::array<TokenText, 22> {
        const std::optional<std::uint32_t> target = p.target.transform([](RequestedMonitor m) { return m.Get(); });
        const std::optional<std::uint32_t> adapter = p.adapter.transform([](RequestedAdapter a) { return a.Get(); });
        return { KeyWord("display", NameOfChoice(kDisplays, p.display)),
                 KeyFloat("split", p.split.Get()),
                 FormatSource(p.source),
                 FormatOptionalUInt("target", target),
                 FormatOptionalUInt("adapter", adapter),
                 KeyWord("format", NameOfChoice(kFormats, p.format)),
                 KeyWord("sr", NameOfChoice(kSrModes, p.sr)),
                 KeyUInt("sr-preset", p.srPreset.Get()),
                 KeyWord("motion", NameOfChoice(kMotions, p.motion)),
                 KeyUInt("mv-level", p.motionFinestLevel.Get()),
                 KeyWord("nvof-grid", NameOfChoice(kGrids, p.nvofGrid)),
                 KeyWord("nvof-perf", NameOfChoice(kPerfs, p.nvofPerf)),
                 KeyWord("cursor", NameOfChoice(kCursors, p.cursor)),
                 KeyWord("log-level", NameOfChoice(kLogs, p.logLevel)),
                 KeyBool("capture-border", p.captureBorder),
                 KeyBool("topmost", p.topmost),
                 KeyBool("redirection-bitmap", p.redirectionBitmap),
                 KeyBool("debug-layer", p.debugLayer),
                 KeyBool("indicator", p.indicator),
                 KeyBool("cubin-cache", p.cubinCache),
                 KeyBool("all-parameters", p.captureAllParameters),
                 KeyBool("capture-cursor", p.captureCursor) };
    };
    const std::array<TokenText, kSweepParameterCount> sweeps = infra::Generated<TokenText, kSweepParameterCount>([&p](std::size_t i) { return FormatSweep(i, p.sweeps[i]); });
    const SlotLine head = WithTokens(WithTokens(infra::Formatted<kSlotLineCapacity>("{}", headToken), LiveTokens(p.live)), SessionTokens(p));
    const SlotLine withSweeps = WithTokens(head, sweeps);
    return infra::Formatted<kSlotLineCapacity>("{} capture-folder={} downscale={}\n", withSweeps.Get(), EncodePath(p.captureFolder).Get(), p.downscale.Get());
}

// --- slot parsing ------------------------------------------------------------------

[[nodiscard]] Result<NrTuning, PresetParseErrorKind> ParseTuning(const LineTokens& t) noexcept
{
    return ParseStrongUInt<NgxPresetTag>(t.At(2), "preset").and_then([&t](NgxPreset preset) {
        return ParseStrongFloat<NrIntensityTag>(t.At(3), "intensity").and_then([&t, preset](NrIntensity intensity) {
            return ExpectEntry(t.At(4), "style").and_then([](std::string_view v) { return ParseAsciiChoice(kStyles, v); }).and_then([&t, preset, intensity](NrStyle style) {
                return ParseStrongFloat<StrengthTag>(t.At(5), "local-structure").and_then([&t, preset, intensity, style](Strength structure) {
                    return ParseStrongFloat<StrengthTag>(t.At(6), "local-tone").and_then([&t, preset, intensity, style, structure](Strength tone) {
                        return ParseStrongFloat<SkinStrengthTag>(t.At(7), "skin").and_then([&t, preset, intensity, style, structure, tone](SkinStrength skin) {
                            return ParseEntryBool(t.At(8), "automask").and_then([&t, preset, intensity, style, structure, tone, skin](bool mask) {
                                return ParseEntryBool(t.At(9), "ui-correction").transform([&](bool ui) { return NrTuning{ preset, intensity, style, structure, tone, skin, mask, ui }; });
                            });
                        });
                    });
                });
            });
        });
    });
}

[[nodiscard]] Result<LiveSettings, PresetParseErrorKind> ParseLive(const LineTokens& t) noexcept
{
    return ParseEntryBool(t.At(1), "nr").and_then([&t](bool nr) {
        return ParseTuning(t).and_then([&t, nr](const NrTuning& tuning) {
            return ParseStrongUInt<PassCountTag>(t.At(10), "passes").and_then([&t, nr, &tuning](PassCount passes) {
                return ParseEntryBool(t.At(11), "depth-inverted").and_then([&t, nr, &tuning, passes](bool inverted) {
                    return ParseStrongFloat<MotionScaleTag>(t.At(12), "mv-scale-x").and_then([&t, nr, &tuning, passes, inverted](MotionScale sx) {
                        return ParseStrongFloat<MotionScaleTag>(t.At(13), "mv-scale-y").and_then([&t, nr, &tuning, passes, inverted, sx](MotionScale sy) {
                            return ParseEntryBool(t.At(14), "vsync").and_then([&t, nr, &tuning, passes, inverted, sx, sy](bool vsync) {
                                return ParseStrongFloat<FractionTag>(t.At(15), "reset-threshold").and_then([&t, nr, &tuning, passes, inverted, sx, sy, vsync](Fraction threshold) {
                                    return ParseStrongFloat<DepthValueTag>(t.At(16), "depth").transform([&](DepthValue depth) {
                                        return LiveSettings{ nr, tuning, passes, inverted, sx, sy, vsync, threshold, depth };
                                    });
                                });
                            });
                        });
                    });
                });
            });
        });
    });
}

struct ParsedPipeline
{
    DisplayMode display;
    Fraction split;
    SourceSelection source;
    std::optional<RequestedMonitor> target;
    std::optional<RequestedAdapter> adapter;
    ColorFormat format;
    SrMode sr;
    SrPreset srPreset;
    MotionBackend motion;
    LevelIndex mvLevel;
    GridSize grid;
    PerfLevel perf;
};

[[nodiscard]] Result<ParsedPipeline, PresetParseErrorKind> ParsePipeline(const LineTokens& t) noexcept
{
    static constexpr auto ParseTargets = [] [[nodiscard]] (const LineTokens& t, DisplayMode display, Fraction split,
                                                           const SourceSelection& source) noexcept -> Result<ParsedPipeline, PresetParseErrorKind> {
        static constexpr auto ResolveTarget = [] [[nodiscard]] (const SourceSelection& src,
                                                                std::optional<std::uint32_t> targetRaw) noexcept -> Result<std::optional<RequestedMonitor>, PresetParseErrorKind> {
            static constexpr auto ConflictsWithAll = [] [[nodiscard]] (const SourceSelection& sel, std::optional<std::uint32_t> raw) noexcept -> bool {
                return sel.kind == MonitorSelectionKind::All && raw.has_value();
            };
            if (ConflictsWithAll(src, targetRaw))
                return Fail(PresetParseErrorKind::InvalidValue);
            return targetRaw.transform(RequestedMonitorTag::Parse);
        };
        return ParseOptionalUInt(t.At(20), "target")
            .and_then([&](std::optional<std::uint32_t> targetRaw) { return ResolveTarget(source, targetRaw); })
            .and_then([&](std::optional<RequestedMonitor> target) {
                return ParseOptionalUInt(t.At(21), "adapter").and_then([&](std::optional<std::uint32_t> adapterRaw) {
                    return ExpectEntry(t.At(22), "format").and_then([](std::string_view v) { return ParseAsciiChoice(kFormats, v); }).and_then([&](ColorFormat format) {
                        return ExpectEntry(t.At(23), "sr").and_then([](std::string_view v) { return ParseAsciiChoice(kSrModes, v); }).and_then([&](SrMode sr) {
                            return ParseStrongUInt<SrPresetTag>(t.At(24), "sr-preset").and_then([&](SrPreset srPreset) {
                                return ExpectEntry(t.At(25), "motion").and_then([](std::string_view v) { return ParseAsciiChoice(kMotions, v); }).and_then([&](MotionBackend motion) {
                                    return ParseStrongUInt<LevelIndexTag>(t.At(26), "mv-level").and_then([&](LevelIndex mvLevel) {
                                        return ExpectEntry(t.At(27), "nvof-grid").and_then([](std::string_view v) { return ParseAsciiChoice(kGrids, v); }).and_then([&](GridSize grid) {
                                            return ExpectEntry(t.At(28), "nvof-perf").and_then([](std::string_view v) { return ParseAsciiChoice(kPerfs, v); }).transform([&](PerfLevel perf) {
                                                return ParsedPipeline{ display, split,   source, target, adapterRaw.transform(RequestedAdapterTag::Parse), format, sr, srPreset,
                                                                       motion,  mvLevel, grid,   perf };
                                            });
                                        });
                                    });
                                });
                            });
                        });
                    });
                });
            });
    };
    return ExpectEntry(t.At(17), "display").and_then([](std::string_view v) { return ParseAsciiChoice(kDisplays, v); }).and_then([&t](DisplayMode display) {
        return ParseStrongFloat<FractionTag>(t.At(18), "split").and_then([&t, display](Fraction split) {
            return ParseSource(t.At(19)).and_then([&t, display, split](const SourceSelection& source) { return ParseTargets(t, display, split, source); });
        });
    });
}

struct ParsedSurfaceFlags
{
    CursorMode cursor;
    LogLevel logLevel;
    bool captureBorder;
    bool topmost;
    bool redirectionBitmap;
    bool debugLayer;
    bool indicator;
    bool cubinCache;
    bool captureAllParameters;
    bool captureCursor;
};

[[nodiscard]] Result<ParsedSurfaceFlags, PresetParseErrorKind> ParseSurfaceFlags(const LineTokens& t) noexcept
{
    return ExpectEntry(t.At(29), "cursor").and_then([](std::string_view v) { return ParseAsciiChoice(kCursors, v); }).and_then([&t](CursorMode cursor) {
        return ExpectEntry(t.At(30), "log-level").and_then([](std::string_view v) { return ParseAsciiChoice(kLogs, v); }).and_then([&t, cursor](LogLevel logLevel) {
            return ParseEntryBool(t.At(31), "capture-border").and_then([&t, cursor, logLevel](bool border) {
                return ParseEntryBool(t.At(32), "topmost").and_then([&t, cursor, logLevel, border](bool topmost) {
                    return ParseEntryBool(t.At(33), "redirection-bitmap").and_then([&t, cursor, logLevel, border, topmost](bool redir) {
                        return ParseEntryBool(t.At(34), "debug-layer").and_then([&t, cursor, logLevel, border, topmost, redir](bool debug) {
                            return ParseEntryBool(t.At(35), "indicator").and_then([&t, cursor, logLevel, border, topmost, redir, debug](bool ind) {
                                return ParseEntryBool(t.At(36), "cubin-cache").and_then([&t, cursor, logLevel, border, topmost, redir, debug, ind](bool cache) {
                                    return ParseEntryBool(t.At(37), "all-parameters").and_then([&t, cursor, logLevel, border, topmost, redir, debug, ind, cache](bool allParams) {
                                        return ParseEntryBool(t.At(38), "capture-cursor").transform([&](bool capCursor) {
                                            return ParsedSurfaceFlags{ cursor, logLevel, border, topmost, redir, debug, ind, cache, allParams, capCursor };
                                        });
                                    });
                                });
                            });
                        });
                    });
                });
            });
        });
    });
}

[[nodiscard]] Result<SweepSpec, PresetParseErrorKind> ParseSweeps(const LineTokens& t) noexcept
{
    const auto step = [&t](const SweepSpec& acc, std::size_t i) -> Result<SweepSpec, PresetParseErrorKind> {
        return ParseSweep(t.At(39 + i), i).transform([&acc, i](const SweepAxis& axis) { return infra::WithElement(acc, i, axis); });
    };
    return infra::FoldResult(std::views::iota(std::size_t{ 0 }, kSweepParameterCount), Result<SweepSpec, PresetParseErrorKind>(SweepSpec{}), step);
}

[[nodiscard]] Result<PresetSlot, PresetParseErrorKind> ParseSlotName(std::string_view token) noexcept
{
    const auto found = std::ranges::find(kSlotNames, token);
    if (found == kSlotNames.end())
        return Fail(PresetParseErrorKind::InvalidSlot);
    const std::uint32_t index = static_cast<std::uint32_t>(std::ranges::distance(kSlotNames.begin(), found));
    return PresetSlotTag::Parse(index).transform_error([](UnitError) { return PresetParseErrorKind::InvalidSlot; });
}

[[nodiscard]] Result<PresetSettings, PresetParseErrorKind> ParseSettingsTokens(const LineTokens& t, std::uint8_t version) noexcept
{
    static constexpr auto ParseDownscale = [] [[nodiscard]] (const LineTokens& tokens, std::uint8_t fmtVersion) noexcept -> Result<DownscaleFactor, PresetParseErrorKind> {
        static constexpr auto kDefaultDownscale = DownscaleFactorTag::Parse(1);
        static_assert(kDefaultDownscale.has_value());
        if (fmtVersion < 2u)
            return *kDefaultDownscale;
        return ParseStrongUInt<DownscaleFactorTag>(tokens.At(47), "downscale");
    };
    return ParseLive(t).and_then([&t, version](const LiveSettings& live) {
        return ParsePipeline(t).and_then([&t, version, &live](const ParsedPipeline& pipe) {
            return ParseSurfaceFlags(t).and_then([&t, version, &live, &pipe](const ParsedSurfaceFlags& flags) {
                return ParseSweeps(t).and_then([&t, version, &live, &pipe, &flags](const SweepSpec& sweeps) {
                    return ExpectEntry(t.At(46), "capture-folder").and_then(DecodePath).and_then([&](const DirectoryPath& folder) {
                        return ParseDownscale(t, version).transform([&](DownscaleFactor downscale) {
                            return PresetSettings{ live,
                                                   pipe.display,
                                                   pipe.split,
                                                   pipe.source,
                                                   pipe.target,
                                                   pipe.adapter,
                                                   pipe.format,
                                                   downscale,
                                                   pipe.sr,
                                                   pipe.srPreset,
                                                   pipe.motion,
                                                   pipe.mvLevel,
                                                   pipe.grid,
                                                   pipe.perf,
                                                   flags.cursor,
                                                   flags.logLevel,
                                                   flags.captureBorder,
                                                   flags.topmost,
                                                   flags.redirectionBitmap,
                                                   flags.debugLayer,
                                                   flags.indicator,
                                                   flags.cubinCache,
                                                   folder,
                                                   flags.captureAllParameters,
                                                   flags.captureCursor,
                                                   sweeps };
                        });
                    });
                });
            });
        });
    });
}

[[nodiscard]] std::string_view TrimmedLine(std::string_view raw) noexcept
{
    static constexpr auto IsSpace = [] [[nodiscard]] (char c) noexcept -> bool {
        static constexpr auto IsControlSpace = [] [[nodiscard]] (char ch) noexcept -> bool { return ch == '\t' || ch == '\r'; };
        return c == ' ' || IsControlSpace(c);
    };
    const auto first = std::ranges::find_if_not(raw, IsSpace);
    if (first == raw.end())
        return std::string_view{};
    const auto last = std::ranges::find_if_not(std::views::reverse(raw), IsSpace).base();
    return std::string_view(first, last);
}

struct TokenScanState
{
    LineTokens tokens;
    std::size_t start;
};

[[nodiscard]] Result<LineTokens, PresetParseErrorKind> SplitLineTokens(std::string_view line) noexcept
{
    static constexpr auto IsWordBoundary = [] [[nodiscard]] (std::string_view text, std::size_t pos) noexcept -> bool { return pos == text.size() || text[pos] == ' '; };

    static constexpr auto FinishWord = [] [[nodiscard]] (const TokenScanState& acc, std::string_view text, std::size_t pos) noexcept -> Result<TokenScanState, PresetParseErrorKind> {
        const std::string_view word = text.substr(acc.start, pos - acc.start);
        if (word.empty())
            return TokenScanState{ acc.tokens, pos + 1 };
        return acc.tokens.Push(word).transform([pos](const LineTokens& next) { return TokenScanState{ next, pos + 1 }; }).transform_error([](infra::CapacityExceeded) {
            return PresetParseErrorKind::MalformedEntry;
        });
    };
    const auto step = [line](const TokenScanState& acc, std::size_t pos) -> Result<TokenScanState, PresetParseErrorKind> {
        return IsWordBoundary(line, pos) ? FinishWord(acc, line, pos) : Result<TokenScanState, PresetParseErrorKind>{ acc };
    };
    return infra::FoldResult(std::views::iota(std::size_t{ 0 }, line.size() + 1), Result<TokenScanState, PresetParseErrorKind>(TokenScanState{ LineTokens{}, 0 }), step)
        .transform([](const TokenScanState& done) { return done.tokens; });
}

struct FileParseState
{
    PresetBank slots;
    std::uint32_t line;
    std::optional<std::uint8_t> version;
    std::size_t lineStart;
};

struct StartupParseState
{
    std::optional<StartupState> entry;
    std::uint32_t line;
    std::optional<std::uint8_t> version;
    std::size_t lineStart;
};

[[nodiscard]] bool IsIgnorableLine(std::string_view line) noexcept
{
    return line.empty() || line.starts_with('#');
}

[[nodiscard]] bool IsLineBoundary(std::string_view src, std::size_t pos) noexcept
{
    return pos == src.size() || src[pos] == '\n';
}

[[nodiscard]] std::optional<std::uint8_t> PresetFormatVersion(std::string_view line) noexcept
{
    if (line == kHeader)
        return std::uint8_t{ 2 };
    if (line == kHeaderV1)
        return std::uint8_t{ 1 };
    return std::nullopt;
}

[[nodiscard]] std::optional<std::uint8_t> StartupFormatVersion(std::string_view line) noexcept
{
    if (line == kStartupHeader)
        return std::uint8_t{ 2 };
    if (line == kStartupHeaderV1)
        return std::uint8_t{ 1 };
    return std::nullopt;
}

[[nodiscard]] Result<LineTokens, PresetParseErrorKind> CheckTokenCount(const LineTokens& tokens, std::uint8_t version) noexcept
{
    const std::size_t expected = version >= 2u ? kExpectedTokenCount : kExpectedTokenCountV1;
    if (tokens.Size() != expected)
        return Fail(PresetParseErrorKind::MalformedEntry);
    return tokens;
}

[[nodiscard]] Result<std::optional<PresetSlot>, PresetParseErrorKind> ParseActiveToken(std::string_view token) noexcept
{
    static constexpr auto ActiveOrEmpty = [] [[nodiscard]] (std::string_view value) noexcept -> Result<std::optional<PresetSlot>, PresetParseErrorKind> {
        if (value == kEmptyToken)
            return std::optional<PresetSlot>{};
        return ParseSlotName(value).transform([](PresetSlot slot) { return std::optional<PresetSlot>{ slot }; });
    };
    return ExpectEntry(token, "active").and_then(ActiveOrEmpty);
}

[[nodiscard]] Result<FilePath, infra::StringTooLong> JoinedPresetPath(const DirectoryPath& directory, std::wstring_view suffix) noexcept
{
    static constexpr auto NeedsSeparator = [] [[nodiscard]] (const DirectoryPath& dir) noexcept -> bool {
        static constexpr auto EndsWithSeparator = [] [[nodiscard]] (std::wstring_view text) noexcept -> bool {
            static constexpr auto IsSeparator = [] [[nodiscard]] (wchar_t ch) noexcept -> bool { return ch == L'\\' || ch == L'/'; };
            return !text.empty() && IsSeparator(text.back());
        };
        return !dir.IsEmpty() && !EndsWithSeparator(dir.Get());
    };
    const std::wstring_view sep = NeedsSeparator(directory) ? L"\\" : L"";
    std::array<wchar_t, FilePath::Capacity + 2> buffer{}; // WAIVER(R2): a local buffer filled once, before use.
    const std::format_to_n_result<wchar_t*> written =
        std::format_to_n(buffer.data(), static_cast<std::ptrdiff_t>(buffer.size()), L"{}{}{}{}", directory.Get(), sep, DSCREEN_WIDE(DSCREEN_FILE_STEM), suffix);
    const std::size_t length = infra::ClampedLength(written.size, buffer.size());
    return FilePath::Parse(std::wstring_view(buffer.data(), length));
}

} // namespace

SweepSpec DefaultSweepSpec() noexcept
{
    return SweepSpec{ { { false, 3u }, { false, 3u }, { false, 3u }, { false, 3u }, { false, 1u }, { false, 1u }, { false, 3u } } };
}

CompareMode CompareOfDisplay(DisplayMode display) noexcept
{
    switch (display)
    {
    case DisplayMode::Processed: return CompareMode::Off;
    case DisplayMode::Split: return CompareMode::Split;
    case DisplayMode::Original: return CompareMode::Original;
    }
    return CompareMode::Off;
}

PresetSettings DefaultPresetSettings(const DirectoryPath& captureFolder) noexcept
{
    static constexpr auto kCentreSplit = FractionTag::Parse(0.5f);
    static_assert(kCentreSplit.has_value());
    const Options d = DefaultOptions();
    return PresetSettings{ .live = DefaultLive(d),
                           .display = InitialDisplay(d.compare),
                           .split = *kCentreSplit,
                           .source = d.source,
                           .target = d.target,
                           .adapter = d.adapter,
                           .format = d.format,
                           .downscale = d.downscale,
                           .sr = d.sr,
                           .srPreset = d.srPreset,
                           .motion = d.motion,
                           .motionFinestLevel = d.motionFinestLevel,
                           .nvofGrid = d.nvofGrid,
                           .nvofPerf = d.nvofPerf,
                           .cursor = d.cursor,
                           .logLevel = d.logLevel,
                           .captureBorder = d.captureBorder,
                           .topmost = d.topmost,
                           .redirectionBitmap = d.redirectionBitmap,
                           .debugLayer = d.debugLayer,
                           .indicator = d.indicator,
                           .cubinCache = d.cubinCache,
                           .captureFolder = captureFolder,
                           .captureAllParameters = false,
                           .captureCursor = false,
                           .sweeps = DefaultSweepSpec() };
}

Options ApplyPresetToOptions(const Options& base, const PresetSettings& s) noexcept
{
    return Options{ .showHelp = base.showHelp,
                    .listMonitors = base.listMonitors,
                    .source = s.source,
                    .window = base.window,
                    .target = s.target,
                    .neuralRendering = s.live.neuralRendering,
                    .tuning = s.live.tuning,
                    .nrPasses = s.live.passes,
                    .downscale = s.downscale,
                    .sr = s.sr,
                    .srPreset = s.srPreset,
                    .motion = s.motion,
                    .motionFinestLevel = s.motionFinestLevel,
                    .nvofGrid = s.nvofGrid,
                    .nvofPerf = s.nvofPerf,
                    .depthValue = s.live.depth,
                    .depthInverted = s.live.depthInverted,
                    .mvScaleX = s.live.mvScaleX,
                    .mvScaleY = s.live.mvScaleY,
                    .resetThreshold = s.live.resetThreshold,
                    .cursor = s.cursor,
                    .vsync = s.live.vsync,
                    .compare = CompareOfDisplay(s.display),
                    .format = s.format,
                    .captureBorder = s.captureBorder,
                    .ngxPath = base.ngxPath,
                    .ngxAppId = base.ngxAppId,
                    .ngxProjectId = base.ngxProjectId,
                    .ngxLogLevel = base.ngxLogLevel,
                    .appDataPath = base.appDataPath,
                    .displayAffinity = base.displayAffinity,
                    .topmost = s.topmost,
                    .clickThrough = base.clickThrough,
                    .redirectionBitmap = s.redirectionBitmap,
                    .debugLayer = s.debugLayer,
                    .adapter = s.adapter,
                    .logLevel = s.logLevel,
                    .logFile = base.logFile,
                    .gui = base.gui,
                    .console = base.console,
                    .indicator = s.indicator,
                    .cubinCache = s.cubinCache,
                    .showInert = base.showInert,
                    .excludeOwnWindows = base.excludeOwnWindows,
                    .exclusionLog = base.exclusionLog };
}

PresetSettings OverlayOptionsOnPreset(const PresetSettings& base, const Options& o) noexcept
{
    return PresetSettings{ .live = DefaultLive(o),
                           .display = InitialDisplay(o.compare),
                           .split = base.split,
                           .source = o.source,
                           .target = o.target,
                           .adapter = o.adapter,
                           .format = o.format,
                           .downscale = o.downscale,
                           .sr = o.sr,
                           .srPreset = o.srPreset,
                           .motion = o.motion,
                           .motionFinestLevel = o.motionFinestLevel,
                           .nvofGrid = o.nvofGrid,
                           .nvofPerf = o.nvofPerf,
                           .cursor = o.cursor,
                           .logLevel = o.logLevel,
                           .captureBorder = o.captureBorder,
                           .topmost = o.topmost,
                           .redirectionBitmap = o.redirectionBitmap,
                           .debugLayer = o.debugLayer,
                           .indicator = o.indicator,
                           .cubinCache = o.cubinCache,
                           .captureFolder = base.captureFolder,
                           .captureAllParameters = base.captureAllParameters,
                           .captureCursor = base.captureCursor,
                           .sweeps = base.sweeps };
}

PresetSettings UpdatedLivePreset(const PresetSettings& current, const LiveSettings& live, DisplayMode display, Fraction split, const SurfaceSettings& surface) noexcept
{
    return PresetSettings{ .live = live,
                           .display = display,
                           .split = split,
                           .source = current.source,
                           .target = current.target,
                           .adapter = current.adapter,
                           .format = current.format,
                           .downscale = current.downscale,
                           .sr = current.sr,
                           .srPreset = current.srPreset,
                           .motion = current.motion,
                           .motionFinestLevel = current.motionFinestLevel,
                           .nvofGrid = current.nvofGrid,
                           .nvofPerf = current.nvofPerf,
                           .cursor = surface.cursor,
                           .logLevel = surface.logLevel,
                           .captureBorder = surface.captureBorder,
                           .topmost = current.topmost,
                           .redirectionBitmap = current.redirectionBitmap,
                           .debugLayer = current.debugLayer,
                           .indicator = current.indicator,
                           .cubinCache = current.cubinCache,
                           .captureFolder = current.captureFolder,
                           .captureAllParameters = current.captureAllParameters,
                           .captureCursor = current.captureCursor,
                           .sweeps = current.sweeps };
}

PresetState ReconcilePresetActive(const PresetState& state, const LiveSettings& current) noexcept
{
    static constexpr auto StaysActive = [] [[nodiscard]] (const PresetState& s, const LiveSettings& live) noexcept -> bool {
        static constexpr auto HasActiveSavedSlot = [] [[nodiscard]] (const PresetState& st) noexcept -> bool { return st.active.has_value() && st.slots[st.active->Get()].has_value(); };
        return live.neuralRendering && HasActiveSavedSlot(s);
    };
    if (StaysActive(state, current))
        return state;
    return PresetState{ state.slots, std::nullopt };
}

PresetTransition PressPreset(const PresetState& state, PresetSlot slot) noexcept
{
    static constexpr auto ToggleSlot = [] [[nodiscard]] (const PresetState& state, PresetSlot slot, const PresetSettings& saved) noexcept -> PresetTransition {
        if (state.active == slot)
            return PresetTransition{ PresetState{ state.slots, std::nullopt }, PresetEffectKind::Deactivate, std::nullopt };
        return PresetTransition{ PresetState{ state.slots, slot }, PresetEffectKind::Activate, WithModelEnabled(saved) };
    };
    const std::optional<PresetSettings>& saved = state.slots[slot.Get()];
    if (!saved.has_value())
        return PresetTransition{ state, PresetEffectKind::None, std::nullopt };
    return ToggleSlot(state, slot, *saved);
}

PresetState SavePreset(const PresetState& state, PresetSlot slot, const PresetSettings& settings) noexcept
{
    return PresetState{ infra::WithElement(state.slots, slot.Get(), std::optional<PresetSettings>{ settings }), state.active };
}

PresetState ClearPreset(const PresetState& state, PresetSlot slot) noexcept
{
    const std::optional<PresetSlot> active = state.active == slot ? std::optional<PresetSlot>{} : state.active;
    return PresetState{ infra::WithElement(state.slots, slot.Get(), std::optional<PresetSettings>{}), active };
}

PresetAssignedMask AssignedPresetSlots(const PresetBank& slots) noexcept
{
    return infra::Generated<bool, kPresetSlotCount>([&slots](std::size_t i) { return slots[i].has_value(); });
}

PresetSummary DescribePresetSlot(const PresetState& state, const PresetKeyStates& keys, PresetSlot slot) noexcept
{
    static constexpr auto FormatSavedSlot = [] [[nodiscard]] (std::string_view name, const PresetSettings& entry, bool active, PresetKeyStatus keyStatus) noexcept -> PresetSummary {
        static constexpr auto StyleTitle = [] [[nodiscard]] (NrStyle style) noexcept -> std::string_view {
            constexpr std::array<std::string_view, 3> titles{ "Standard", "Natural", "Cinematic" };
            return titles[std::min<std::size_t>(static_cast<std::size_t>(style), titles.size() - 1)];
        };

        static constexpr auto StatusTag = [] [[nodiscard]] (bool isActive, PresetKeyStatus status) noexcept -> std::string_view {
            static constexpr auto InactiveTag = [] [[nodiscard]] (PresetKeyStatus st) noexcept -> std::string_view { return st == PresetKeyStatus::Busy ? " [key busy]" : ""; };
            static constexpr auto ActiveTag = [] [[nodiscard]] (PresetKeyStatus st) noexcept -> std::string_view { return st == PresetKeyStatus::Busy ? " [ON, key busy]" : " [ON]"; };
            return isActive ? ActiveTag(status) : InactiveTag(status);
        };

        static constexpr auto PassesSuffix = [] [[nodiscard]] (PassCount passes) noexcept -> infra::BoundedString<char, 16> {
            if (passes.Get() <= 1u)
                return infra::BoundedString<char, 16>{};
            return infra::Formatted<16>(", {}x", passes.Get());
        };
        const NrTuning& t = entry.live.tuning;
        const long pct = std::lround(100.0 * static_cast<double>(t.intensity.Get()));
        return infra::Formatted<PresetSummary::Capacity>("{}{}: {}, {}%, struct {:.2f}, tone {:.2f}{}", name, StatusTag(active, keyStatus), StyleTitle(t.style), pct,
                                                         static_cast<double>(t.localStructure.Get()), static_cast<double>(t.localTone.Get()), PassesSuffix(entry.live.passes).Get());
    };
    const std::size_t idx = slot.Get();
    const std::optional<PresetSettings>& entry = state.slots[idx];
    return entry.has_value() ? FormatSavedSlot(kSlotNames[idx], *entry, state.active == slot, keys[idx]) : infra::Formatted<PresetSummary::Capacity>("{}: Empty", kSlotNames[idx]);
}

Result<FilePath, infra::StringTooLong> PresetFilePath(const DirectoryPath& executableDirectory) noexcept
{
    return JoinedPresetPath(executableDirectory, L"-presets.cfg");
}

Result<FilePath, infra::StringTooLong> PresetTempFilePath(const DirectoryPath& executableDirectory) noexcept
{
    return JoinedPresetPath(executableDirectory, L"-presets.cfg.tmp");
}

PresetFileText SerializePresets(const PresetBank& slots) noexcept
{
    static constexpr auto AppendSlot = [] [[nodiscard]] (const PresetFileText& so, std::size_t i, const PresetBank& bank) noexcept -> PresetFileText {
        if (!bank[i].has_value())
            return so;
        return infra::Formatted<kPresetFileCapacity>("{}{}", so.Get(), SerializeEntryLine(kSlotNames[i], *bank[i]).Get());
    };
    const PresetFileText header = infra::Formatted<kPresetFileCapacity>("{}\n", kHeader);
    return std::ranges::fold_left(std::views::iota(std::size_t{ 0 }, static_cast<std::size_t>(kPresetSlotCount)), header,
                                  [&slots](const PresetFileText& so, std::size_t i) { return AppendSlot(so, i, slots); });
}

Result<PresetBank, PresetParseError> ParsePresets(std::string_view text) noexcept
{
    static constexpr auto ParseContentLine = [] [[nodiscard]] (const FileParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<FileParseState, PresetParseError> {
        static constexpr auto ParseHeaderLine = [] [[nodiscard]] (const FileParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<FileParseState, PresetParseError> {
            const std::optional<std::uint8_t> version = PresetFormatVersion(line);
            return version.has_value() ? Result<FileParseState, PresetParseError>{ FileParseState{ s.slots, s.line, version, s.lineStart } }
                                       : Fail(PresetParseError{ PresetParseErrorKind::UnknownHeader, at });
        };

        static constexpr auto ParseSlotLine = [] [[nodiscard]] (const FileParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<FileParseState, PresetParseError> {
            static constexpr auto InsertSlot = [] [[nodiscard]] (const FileParseState& s, PresetSlot slot, const PresetSettings& settings,
                                                                 PresetLineNumber at) noexcept -> Result<FileParseState, PresetParseError> {
                if (s.slots[slot.Get()].has_value())
                    return Fail(PresetParseError{ PresetParseErrorKind::DuplicateSlot, at });
                return FileParseState{ infra::WithElement(s.slots, slot.Get(), std::optional<PresetSettings>{ settings }), s.line, s.version, s.lineStart };
            };
            const std::uint8_t version = *s.version;
            return SplitLineTokens(line)
                .and_then([version](const LineTokens& tokens) { return CheckTokenCount(tokens, version); })
                .and_then([version](const LineTokens& tokens) {
                    return ParseSlotName(tokens.At(0)).and_then([&tokens, version](PresetSlot slot) {
                        return ParseSettingsTokens(tokens, version).transform([slot](const PresetSettings& settings) { return std::pair{ slot, settings }; });
                    });
                })
                .transform_error([at](PresetParseErrorKind kind) { return PresetParseError{ kind, at }; })
                .and_then([&s, at](const std::pair<PresetSlot, PresetSettings>& entry) { return InsertSlot(s, entry.first, entry.second, at); });
        };
        if (!s.version.has_value())
            return ParseHeaderLine(s, line, at);
        return ParseSlotLine(s, line, at);
    };

    static constexpr auto FinishLine = [] [[nodiscard]] (const FileParseState& s, std::string_view src, std::size_t pos) noexcept -> Result<FileParseState, PresetParseError> {
        const std::uint32_t nextLine = s.line + 1u;
        const std::string_view trimmed = TrimmedLine(src.substr(s.lineStart, pos - s.lineStart));
        const FileParseState advanced{ s.slots, nextLine, s.version, pos + 1 };
        return IsIgnorableLine(trimmed) ? Result<FileParseState, PresetParseError>{ advanced } : ParseContentLine(advanced, trimmed, PresetLineNumberTag::Parse(nextLine));
    };
    const auto step = [text](const FileParseState& s, std::size_t pos) -> Result<FileParseState, PresetParseError> {
        return IsLineBoundary(text, pos) ? FinishLine(s, text, pos) : Result<FileParseState, PresetParseError>{ s };
    };
    return infra::FoldResult(std::views::iota(std::size_t{ 0 }, text.size() + 1), Result<FileParseState, PresetParseError>(FileParseState{ PresetBank{}, 0u, std::nullopt, 0 }), step)
        .and_then([](const FileParseState& done) -> Result<PresetBank, PresetParseError> {
            if (!done.version.has_value())
                return Fail(PresetParseError{ PresetParseErrorKind::MissingHeader, PresetLineNumberTag::Parse(1u) });
            return done.slots;
        });
}

Result<FilePath, infra::StringTooLong> StartupFilePath(const DirectoryPath& executableDirectory) noexcept
{
    return JoinedPresetPath(executableDirectory, L"-settings.cfg");
}

Result<FilePath, infra::StringTooLong> StartupTempFilePath(const DirectoryPath& executableDirectory) noexcept
{
    return JoinedPresetPath(executableDirectory, L"-settings.cfg.tmp");
}

StartupFileText SerializeStartupState(const StartupState& state) noexcept
{
    const TokenText activeToken = state.active.has_value() ? KeyWord("active", kSlotNames[state.active->Get()]) : KeyWord("active", kEmptyToken);
    return infra::Formatted<kStartupFileCapacity>("{}\n{}", kStartupHeader, SerializeEntryLine(activeToken.Get(), state.settings).Get());
}

Result<StartupState, PresetParseError> ParseStartupState(std::string_view text) noexcept
{
    static constexpr auto ParseContentLine = [] [[nodiscard]] (const StartupParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<StartupParseState, PresetParseError> {
        static constexpr auto ParseHeaderLine = [] [[nodiscard]] (const StartupParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<StartupParseState, PresetParseError> {
            const std::optional<std::uint8_t> version = StartupFormatVersion(line);
            return version.has_value() ? Result<StartupParseState, PresetParseError>{ StartupParseState{ s.entry, s.line, version, s.lineStart } }
                                       : Fail(PresetParseError{ PresetParseErrorKind::UnknownHeader, at });
        };

        static constexpr auto ParseEntryLine = [] [[nodiscard]] (const StartupParseState& s, std::string_view line, PresetLineNumber at) noexcept -> Result<StartupParseState, PresetParseError> {
            static constexpr auto ParseSingleEntry = [] [[nodiscard]] (std::string_view line, std::uint8_t version) noexcept -> Result<StartupState, PresetParseErrorKind> {
                return SplitLineTokens(line).and_then([version](const LineTokens& tokens) { return CheckTokenCount(tokens, version); }).and_then([version](const LineTokens& tokens) {
                    return ParseActiveToken(tokens.At(0)).and_then([&tokens, version](std::optional<PresetSlot> active) {
                        return ParseSettingsTokens(tokens, version).transform([active](const PresetSettings& settings) { return StartupState{ .settings = settings, .active = active }; });
                    });
                });
            };
            if (s.entry.has_value())
                return Fail(PresetParseError{ PresetParseErrorKind::MalformedEntry, at });
            return ParseSingleEntry(line, *s.version)
                .transform([&s](const StartupState& parsed) { return StartupParseState{ std::optional<StartupState>{ parsed }, s.line, s.version, s.lineStart }; })
                .transform_error([at](PresetParseErrorKind kind) { return PresetParseError{ kind, at }; });
        };
        if (!s.version.has_value())
            return ParseHeaderLine(s, line, at);
        return ParseEntryLine(s, line, at);
    };

    static constexpr auto FinishLine = [] [[nodiscard]] (const StartupParseState& s, std::string_view src, std::size_t pos) noexcept -> Result<StartupParseState, PresetParseError> {
        const std::uint32_t nextLine = s.line + 1u;
        const std::string_view trimmed = TrimmedLine(src.substr(s.lineStart, pos - s.lineStart));
        const StartupParseState advanced{ s.entry, nextLine, s.version, pos + 1 };
        return IsIgnorableLine(trimmed) ? Result<StartupParseState, PresetParseError>{ advanced } : ParseContentLine(advanced, trimmed, PresetLineNumberTag::Parse(nextLine));
    };

    static constexpr auto FinalizeStartup = [] [[nodiscard]] (const StartupParseState& done) noexcept -> Result<StartupState, PresetParseError> {
        static constexpr auto RequireEntry = [] [[nodiscard]] (const StartupParseState& s) noexcept -> Result<StartupState, PresetParseError> {
            if (!s.entry.has_value())
                return Fail(PresetParseError{ PresetParseErrorKind::MalformedEntry, PresetLineNumberTag::Parse(std::max(s.line, 1u)) });
            return *s.entry;
        };
        if (!done.version.has_value())
            return Fail(PresetParseError{ PresetParseErrorKind::MissingHeader, PresetLineNumberTag::Parse(1u) });
        return RequireEntry(done);
    };
    const auto step = [text](const StartupParseState& s, std::size_t pos) -> Result<StartupParseState, PresetParseError> {
        return IsLineBoundary(text, pos) ? FinishLine(s, text, pos) : Result<StartupParseState, PresetParseError>{ s };
    };
    return infra::FoldResult(std::views::iota(std::size_t{ 0 }, text.size() + 1), Result<StartupParseState, PresetParseError>(StartupParseState{ std::nullopt, 0u, std::nullopt, 0 }), step)
        .and_then(FinalizeStartup);
}

std::string_view Describe(PresetParseErrorKind kind) noexcept
{
    switch (kind)
    {
    case PresetParseErrorKind::MissingHeader: return "preset file is empty or missing its header";
    case PresetParseErrorKind::UnknownHeader: return "unrecognised preset file header";
    case PresetParseErrorKind::InvalidSlot: return "preset slot must be F1 through F12";
    case PresetParseErrorKind::DuplicateSlot: return "preset slot appears more than once";
    case PresetParseErrorKind::MalformedEntry: return "malformed preset entry";
    case PresetParseErrorKind::InvalidValue: return "invalid preset value";
    case PresetParseErrorKind::OutOfRange: return "preset value out of range";
    }
    return "preset file parse error";
}

} // namespace interior
