// WAIVER(R2): test suites accumulate failure counts and drive generated sequences with loops.
#include "interior/options.h"
#include "tests/test_registry.h"

#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace tests {
namespace {

using namespace interior;

constexpr std::array<std::wstring_view, 12> kVocabulary{ L"--monitor", L"all",  L"--target",  L"1",       L"--nr-intensity", L"1.5",
                                                         L"--sr",      L"dlaa", L"--mv=nvof", L"--bogus", L"positional",     L"--nr-style=cinematic" };

[[nodiscard]] std::vector<std::wstring> RandomArguments(infra::RngState& rng) noexcept
{
    const std::uint32_t count = proptest::DrawBelow(rng, 8);
    std::vector<std::wstring> args;
    for (std::uint32_t i = 0; i < count; ++i) // WAIVER(R2): test generator.
    {
        if (proptest::DrawBool(rng))
            args.emplace_back(kVocabulary[proptest::DrawBelow(rng, static_cast<std::uint32_t>(kVocabulary.size()))]);
        else
            args.emplace_back(std::wstring(proptest::DrawBelow(rng, 70), static_cast<wchar_t>(1 + proptest::DrawBelow(rng, 300))));
    }
    return args;
}

[[nodiscard]] std::vector<std::wstring_view> Views(const std::vector<std::wstring>& args) noexcept
{
    return std::vector<std::wstring_view>(args.begin(), args.end());
}

[[nodiscard]] bool ParserNeverPanicsAndErrorsAreEnumerated(infra::RngState& rng) noexcept
{
    const std::vector<std::wstring> args = RandomArguments(rng);
    const std::vector<std::wstring_view> views = Views(args);
    const auto parsed = ParseOptions(views);
    return parsed.has_value() || static_cast<std::uint8_t>(parsed.error().kind) <= static_cast<std::uint8_t>(OptionsErrorKind::TargetWithAll);
}

[[nodiscard]] bool EmptyArgumentsGiveDefaults(infra::RngState&) noexcept
{
    const auto parsed = ParseOptions(std::span<const std::wstring_view>{});
    return parsed.has_value() && *parsed == DefaultOptions();
}

[[nodiscard]] bool MonitorIndexRoundTrips(infra::RngState& rng) noexcept
{
    const std::uint32_t index = proptest::DrawBelow(rng, 100);
    const std::wstring text = std::to_wstring(index);
    const std::array<std::wstring_view, 2> args{ L"--monitor", text };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->source.kind == MonitorSelectionKind::Index && parsed->source.index.Get() == index;
}

// Past 1 the model makes no further difference, so the parser takes 0 to 1 and refuses the rest rather
// than accepting a number that would quietly do nothing.
[[nodiscard]] bool IntensityAcceptsItsWholeRange(infra::RngState& rng) noexcept
{
    const std::wstring joined = L"--nr-intensity=" + std::to_wstring(proptest::DrawUnit(rng));
    const std::array<std::wstring_view, 1> real{ joined };
    return ParseOptions(real).has_value();
}

[[nodiscard]] bool IntensityRefusesWhatIsOutsideIt(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> above{ L"--nr-intensity=1.5" };
    const std::array<std::wstring_view, 1> below{ L"--nr-intensity=-0.5" };
    const std::array<std::wstring_view, 1> ends{ L"--nr-intensity=1" };
    return !ParseOptions(above).has_value() && !ParseOptions(below).has_value() && ParseOptions(ends).has_value();
}

[[nodiscard]] bool PassesAcceptAnyCountFromOne(infra::RngState& rng) noexcept
{
    const std::uint32_t passes = 1 + proptest::DrawBelow(rng, 100000);
    const std::wstring joined = L"--nr-passes=" + std::to_wstring(passes);
    const std::array<std::wstring_view, 1> real{ joined };
    const auto parsed = ParseOptions(real);
    return parsed.has_value() && parsed->nrPasses.Get() == passes;
}

[[nodiscard]] bool PassesRefuseZero(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> zero{ L"--nr-passes=0" };
    return !ParseOptions(zero).has_value();
}

// The strengths have no such end, and every finite value is the operator's to choose.
[[nodiscard]] bool StrengthAcceptsEveryFiniteValue(infra::RngState& rng) noexcept
{
    const float value = (proptest::DrawUnit(rng) - 0.5f) * 200.0f;
    const std::wstring joined = L"--nr-local-tone=" + std::to_wstring(value);
    const std::array<std::wstring_view, 1> real{ joined };
    return ParseOptions(real).has_value();
}

[[nodiscard]] bool IntensityRefusesWhatIsNotANumber(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> nan{ L"--nr-intensity=nan" };
    const std::array<std::wstring_view, 1> text{ L"--nr-intensity=strong" };
    return !ParseOptions(nan).has_value() && !ParseOptions(text).has_value();
}

// A motion scale is the operator's to choose the same way, and the sign is how an axis is flipped.
[[nodiscard]] bool MotionScaleAcceptsEveryFiniteValue(infra::RngState& rng) noexcept
{
    const float value = (proptest::DrawUnit(rng) - 0.5f) * 200.0f;
    const std::wstring joined = L"--mv-scale-x=" + std::to_wstring(value);
    const std::array<std::wstring_view, 1> real{ joined };
    const auto parsed = ParseOptions(real);
    // The text carries six decimal places, so the number that comes back is the same one to well within
    // anything the model could act on.
    return parsed.has_value() && parsed->mvScaleX.has_value() && std::fabs(parsed->mvScaleX->Get() - value) < 0.01f;
}

// Left out, a motion scale is absent rather than one, so the planner can put the ratio there instead.
[[nodiscard]] bool MotionScaleIsAbsentUnlessAsked(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> args{ L"--mv-scale-y=-1" };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && !parsed->mvScaleX.has_value() && parsed->mvScaleY.has_value() && parsed->mvScaleY->Get() == -1.0f;
}

[[nodiscard]] bool DepthInversionRoundTrips(infra::RngState& rng) noexcept
{
    const bool wanted = proptest::DrawBool(rng);
    const std::array<std::wstring_view, 1> args{ wanted ? L"--depth-inverted=on" : L"--depth-inverted=off" };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->depthInverted == wanted;
}

[[nodiscard]] bool TheExclusionLogIsOffUnlessAsked(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> on{ L"--exclusion-log=on" };
    const auto asked = ParseOptions(on);
    return !DefaultOptions().exclusionLog && asked.has_value() && asked->exclusionLog;
}

[[nodiscard]] bool ShowInertRoundTrips(infra::RngState& rng) noexcept
{
    const bool wanted = proptest::DrawBool(rng);
    const std::array<std::wstring_view, 1> args{ wanted ? L"--show-inert=on" : L"--show-inert=off" };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->showInert == wanted;
}

[[nodiscard]] bool TargetWithAllIsRejected(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 3> args{ L"--monitor=all", L"--target", L"0" };
    const auto parsed = ParseOptions(args);
    return !parsed.has_value() && parsed.error().kind == OptionsErrorKind::TargetWithAll;
}

[[nodiscard]] bool LastOccurrenceWins(infra::RngState& rng) noexcept
{
    const bool last = proptest::DrawBool(rng);
    const std::array<std::wstring_view, 2> args{ last ? L"--vsync=off" : L"--vsync=on", last ? L"--vsync=on" : L"--vsync=off" };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->vsync == last;
}

[[nodiscard]] bool MissingValueIsReported(infra::RngState&) noexcept
{
    const std::array<std::wstring_view, 1> args{ L"--target" };
    const auto parsed = ParseOptions(args);
    return !parsed.has_value() && parsed.error().kind == OptionsErrorKind::MissingValue;
}

[[nodiscard]] bool HelpAliasesWork(infra::RngState& rng) noexcept
{
    const std::array<std::wstring_view, 3> aliases{ L"-h", L"--help", L"/?" };
    const std::array<std::wstring_view, 1> args{ aliases[proptest::DrawBelow(rng, 3)] };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->showHelp;
}

constexpr std::array<std::pair<std::wstring_view, bool>, 8> kSpellings{
    { { L"on", true }, { L"1", true }, { L"true", true }, { L"yes", true }, { L"off", false }, { L"0", false }, { L"false", false }, { L"no", false } }
};

[[nodiscard]] bool BooleanSpellingsParse(infra::RngState& rng) noexcept
{
    const auto& [text, expected] = kSpellings[proptest::DrawBelow(rng, static_cast<std::uint32_t>(kSpellings.size()))];
    const std::array<std::wstring_view, 2> args{ L"--vsync", text };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->vsync == expected;
}

[[nodiscard]] bool HexAppIdRoundTrips(infra::RngState& rng) noexcept
{
    const std::uint64_t id = 1 + proptest::Draw(rng) % 0xFFFFFFFFull;
    const bool prefixed = proptest::DrawBool(rng);
    const std::wstring text = prefixed ? std::format(L"0x{:X}", id) : std::format(L"{:x}", id);
    const std::array<std::wstring_view, 2> args{ L"--ngx-app-id", text };
    const auto parsed = ParseOptions(args);
    return parsed.has_value() && parsed->ngxAppId.has_value() && parsed->ngxAppId->Get() == id;
}

[[nodiscard]] bool DefaultModelsMatchTheDocumentation(const Options& d) noexcept
{
    const NrTuning& t = d.tuning;
    const bool tuning = t.preset.Get() == kShippedNgxPreset && t.intensity.Get() == 1.0f && t.style == NrStyle::Standard && t.localStructure.Get() == 1.0f && t.localTone.Get() == 1.0f &&
                        t.skinStructure.Get() == -1.0f && t.autoMask && t.uiCorrection;
    return d.neuralRendering && d.nrPasses.Get() == 1 && d.sr == SrMode::Auto && d.srPreset.Get() == 0 && tuning;
}

[[nodiscard]] bool DefaultMotionMatchesTheDocumentation(const Options& d) noexcept
{
    return d.motion == MotionBackend::BuiltIn && d.motionFinestLevel.Get() == 1 && d.nvofGrid == GridSize::One && d.nvofPerf == PerfLevel::Medium && d.depthValue.Get() == 0.5f &&
           d.resetThreshold.Get() == 0.5f;
}

[[nodiscard]] bool DefaultCaptureMatchesTheDocumentation(const Options& d) noexcept
{
    return d.source.kind == MonitorSelectionKind::Primary && !d.target.has_value() && d.cursor == CursorMode::Auto && !d.vsync && d.compare == CompareMode::Off && d.format == ColorFormat::Rgba8 &&
           !d.captureBorder && d.ngxLogLevel == NgxLogLevel::Off && !d.ngxAppId.has_value() && d.ngxPath.IsEmpty() && d.appDataPath.IsEmpty();
}

[[nodiscard]] bool DefaultWindowMatchesTheDocumentation(const Options& d) noexcept
{
    return d.displayAffinity && !d.topmost && d.clickThrough && !d.redirectionBitmap && !d.debugLayer && !d.adapter.has_value() && d.logLevel == LogLevel::Info && d.logFile.IsEmpty() && !d.showHelp &&
           !d.listMonitors && !d.showInert && d.excludeOwnWindows;
}

[[nodiscard]] bool DefaultsMatchTheDocumentation(infra::RngState&) noexcept
{
    const Options d = DefaultOptions();
    return DefaultModelsMatchTheDocumentation(d) && DefaultMotionMatchesTheDocumentation(d) && DefaultCaptureMatchesTheDocumentation(d) && DefaultWindowMatchesTheDocumentation(d);
}

[[nodiscard]] bool ArgumentCountIsBoundedExactly(infra::RngState&) noexcept
{
    const std::vector<std::wstring_view> full(kMaxArguments, L"--vsync=on");
    const std::vector<std::wstring_view> over(kMaxArguments + 1, L"--vsync=on");
    const auto accepted = ParseOptions(full);
    const auto rejected = ParseOptions(over);
    return accepted.has_value() && !rejected.has_value() && rejected.error().kind == OptionsErrorKind::TooManyArguments;
}

[[nodiscard]] Options CustomBaseline() noexcept
{
    Options base = DefaultOptions();
    base.source = SourceSelection{ MonitorSelectionKind::Index, RequestedMonitorTag::Parse(2u) };
    base.target = RequestedMonitorTag::Parse(1u);
    base.adapter = RequestedAdapterTag::Parse(0u);
    base.neuralRendering = false;
    base.tuning.intensity = *NrIntensityTag::Parse(0.25f);
    base.tuning.localStructure = *StrengthTag::Parse(2.3f);
    base.tuning.localTone = *StrengthTag::Parse(0.4f);
    base.tuning.skinStructure = *SkinStrengthTag::Parse(1.8f);
    base.tuning.style = NrStyle::Cinematic;
    base.nrPasses = *PassCountTag::Parse(3u);
    base.downscale = *DownscaleFactorTag::Parse(2u);
    base.mvScaleX = *MotionScaleTag::Parse(-2.0f);
    base.mvScaleY = *MotionScaleTag::Parse(-3.0f);
    base.ngxAppId = *NgxAppIdTag::Parse(0x1234u);
    base.compare = CompareMode::Split;
    base.logLevel = LogLevel::Warn;
    base.topmost = true;
    base.debugLayer = true;
    return base;
}

[[nodiscard]] bool DownscaleOptionRoundTripsAndRejectsOutOfRange(infra::RngState& rng) noexcept
{
    const std::uint32_t valid = proptest::DrawBetween(rng, 1, kMaxDownscale);
    const std::wstring flag = L"--downscale=" + std::to_wstring(valid);
    const std::array<std::wstring_view, 1> okArgs{ flag };
    const auto ok = ParseOptions(okArgs);
    const std::array<std::wstring_view, 1> zeroArgs{ L"--downscale=0" };
    const std::array<std::wstring_view, 1> highArgs{ L"--downscale=9" };
    const auto zero = ParseOptions(zeroArgs);
    const auto high = ParseOptions(highArgs);
    return DefaultOptions().downscale.Get() == 1u && ok.has_value() && ok->downscale.Get() == valid && !zero.has_value() && zero.error().kind == OptionsErrorKind::ValueOutOfRange &&
           !high.has_value() && high.error().kind == OptionsErrorKind::ValueOutOfRange;
}

[[nodiscard]] bool EmptyArgumentsPreserveBaselineOptions(infra::RngState&) noexcept
{
    const Options base = CustomBaseline();
    const auto parsed = ParseOptionsFrom(std::span<const std::wstring_view>{}, base);
    return parsed.has_value() && *parsed == base;
}

[[nodiscard]] bool CliFlagsOverrideBaselineWithoutDisturbingOtherSettings(infra::RngState&) noexcept
{
    const Options base = CustomBaseline();
    const std::array<std::wstring_view, 2> args{ L"--nr=on", L"--nr-local-tone=1.6" };
    const auto parsed = ParseOptionsFrom(args, base);
    return parsed.has_value() && parsed->neuralRendering && std::fabs(parsed->tuning.localTone.Get() - 1.6f) < 1e-5f && parsed->tuning.intensity == base.tuning.intensity &&
           parsed->tuning.localStructure == base.tuning.localStructure && parsed->tuning.skinStructure == base.tuning.skinStructure && parsed->downscale == base.downscale &&
           parsed->compare == base.compare && parsed->logLevel == base.logLevel && parsed->mvScaleX == base.mvScaleX && parsed->mvScaleY == base.mvScaleY && parsed->ngxAppId == base.ngxAppId;
}

[[nodiscard]] bool CliMonitorWindowAndTargetReconcileAgainstBaseline(infra::RngState&) noexcept
{
    const Options indexedWithTarget = CustomBaseline();
    Options allMonitors = DefaultOptions();
    allMonitors.source = SourceSelection{ MonitorSelectionKind::All, RequestedMonitorTag::Parse(0u) };
    const std::array<std::wstring_view, 1> askAll{ L"--monitor=all" };
    const std::array<std::wstring_view, 1> askWin{ L"--window=Notepad" };
    const std::array<std::wstring_view, 1> askTarget{ L"--target=1" };
    const std::array<std::wstring_view, 2> askConflict{ L"--monitor=all", L"--target=2" };
    const auto fromAll = ParseOptionsFrom(askAll, indexedWithTarget);
    const auto fromWin = ParseOptionsFrom(askWin, indexedWithTarget);
    const auto fromTarget = ParseOptionsFrom(askTarget, allMonitors);
    const auto conflict = ParseOptionsFrom(askConflict, indexedWithTarget);
    return fromAll.has_value() && fromAll->source.kind == MonitorSelectionKind::All && !fromAll->target.has_value() && fromWin.has_value() && !fromWin->window.IsEmpty() &&
           !fromWin->target.has_value() && fromTarget.has_value() && fromTarget->source.kind == MonitorSelectionKind::Primary && fromTarget->target == RequestedMonitorTag::Parse(1u) &&
           !conflict.has_value() && conflict.error().kind == OptionsErrorKind::TargetWithAll;
}

} // namespace

std::uint32_t OptionsSuite(std::uint64_t seed) noexcept
{
    std::uint32_t failures = 0;
    failures += Failures(proptest::ForAll("the defaults match the documentation", seed, 1, DefaultsMatchTheDocumentation));
    failures += Failures(proptest::ForAll("the argument count is bounded exactly", seed, 1, ArgumentCountIsBoundedExactly));
    failures += Failures(proptest::ForAll("boolean spellings parse", seed, 40, BooleanSpellingsParse));
    failures += Failures(proptest::ForAll("--ngx-app-id round-trips", seed, 200, HexAppIdRoundTrips));
    failures += Failures(proptest::ForAll("option parser never panics on random input", seed, 3000, ParserNeverPanicsAndErrorsAreEnumerated));
    failures += Failures(proptest::ForAll("empty arguments give the defaults", seed, 1, EmptyArgumentsGiveDefaults));
    failures += Failures(proptest::ForAll("--monitor N round-trips", seed, 200, MonitorIndexRoundTrips));
    failures += Failures(proptest::ForAll("--nr-intensity accepts its whole range", seed, 300, IntensityAcceptsItsWholeRange));
    failures += Failures(proptest::ForAll("--nr-intensity refuses what is outside it", seed, 1, IntensityRefusesWhatIsOutsideIt));
    failures += Failures(proptest::ForAll("--nr-passes accepts any count from one", seed, 100, PassesAcceptAnyCountFromOne));
    failures += Failures(proptest::ForAll("--nr-passes refuses zero", seed, 1, PassesRefuseZero));
    failures += Failures(proptest::ForAll("--downscale round-trips 1..8 and rejects out of range", seed, 40, DownscaleOptionRoundTripsAndRejectsOutOfRange));
    failures += Failures(proptest::ForAll("--nr-local-tone accepts every finite value", seed, 300, StrengthAcceptsEveryFiniteValue));
    failures += Failures(proptest::ForAll("--nr-intensity refuses what is not a number", seed, 1, IntensityRefusesWhatIsNotANumber));
    failures += Failures(proptest::ForAll("--mv-scale-x accepts every finite value", seed, 300, MotionScaleAcceptsEveryFiniteValue));
    failures += Failures(proptest::ForAll("a motion scale not asked for stays absent", seed, 1, MotionScaleIsAbsentUnlessAsked));
    failures += Failures(proptest::ForAll("--depth-inverted round-trips", seed, 20, DepthInversionRoundTrips));
    failures += Failures(proptest::ForAll("--show-inert round-trips", seed, 20, ShowInertRoundTrips));
    failures += Failures(proptest::ForAll("the exclusion log is off unless asked for", seed, 1, TheExclusionLogIsOffUnlessAsked));
    failures += Failures(proptest::ForAll("--target with --monitor all is rejected", seed, 1, TargetWithAllIsRejected));
    failures += Failures(proptest::ForAll("last occurrence wins", seed, 20, LastOccurrenceWins));
    failures += Failures(proptest::ForAll("missing value is reported", seed, 1, MissingValueIsReported));
    failures += Failures(proptest::ForAll("help aliases work", seed, 10, HelpAliasesWork));
    failures += Failures(proptest::ForAll("empty arguments preserve baseline options", seed, 1, EmptyArgumentsPreserveBaselineOptions));
    failures += Failures(proptest::ForAll("CLI flags override baseline without disturbing other settings", seed, 1, CliFlagsOverrideBaselineWithoutDisturbingOtherSettings));
    failures += Failures(proptest::ForAll("CLI monitor, window, and target reconcile against baseline", seed, 1, CliMonitorWindowAndTargetReconcileAgainstBaseline));
    return failures;
}

} // namespace tests
