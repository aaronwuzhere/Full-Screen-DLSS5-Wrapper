// WAIVER(R2): test suites accumulate failure counts and drive generated sequences with loops.
#include "global_common.h"
#include "infrastructure/text.h"
#include "interior/plan.h"
#include "interior/presets.h"
#include "tests/test_registry.h"

#include <array>
#include <string_view>

namespace tests {
namespace {

using namespace interior;

[[nodiscard]] PresetSlot DrawSlot(infra::RngState& rng) noexcept
{
    return *PresetSlotTag::Parse(proptest::DrawBelow(rng, kPresetSlotCount));
}

[[nodiscard]] DirectoryPath MaxEscapedFolder() noexcept
{
    constexpr std::wstring_view pattern = L"C:\\%\u65E5 ";
    std::array<wchar_t, DirectoryPath::Capacity> chars{};
    for (std::size_t i = 0; i < chars.size(); ++i)
        chars[i] = pattern[i < 3u ? i : 3u + ((i - 3u) % 3u)];
    return *DirectoryPath::Parse(std::wstring_view(chars.data(), chars.size()));
}

[[nodiscard]] DirectoryPath DrawFolder(infra::RngState& rng) noexcept
{
    constexpr std::array<std::wstring_view, 6> paths{
        L"", L"-", L"C:\\Captures", L"D:\\Game Captures\\Run 100%\\Test", L"C:\\Users\\Caf\u00E9\\\u65E5\u672C\u8A9E\\Shots", L"\\\\server\\share\\folder with spaces\\sub%dir",
    };
    const std::uint32_t which = proptest::DrawBelow(rng, static_cast<std::uint32_t>(paths.size() + 1u));
    if (which == paths.size())
        return MaxEscapedFolder();
    return DirectoryPath::Parse(paths[which]).value_or(DirectoryPath{});
}

[[nodiscard]] float DrawRatioUnit(infra::RngState& rng) noexcept
{
    if (proptest::DrawBool(rng))
        return proptest::DrawUnit(rng);
    const std::uint32_t den = 3u + 2u * proptest::DrawBelow(rng, 5000u);
    const std::uint32_t num = proptest::DrawBelow(rng, den + 1u);
    return static_cast<float>(num) / static_cast<float>(den);
}

[[nodiscard]] float DrawScaleFloat(infra::RngState& rng) noexcept
{
    if (proptest::DrawBool(rng))
        return (proptest::DrawUnit(rng) - 0.5f) * 8.0f;
    const int num = static_cast<int>(proptest::DrawBelow(rng, 4001u)) - 2000;
    const std::uint32_t den = 3u + 2u * proptest::DrawBelow(rng, 500u);
    return static_cast<float>(num) / static_cast<float>(den);
}

[[nodiscard]] SourceSelection DrawSource(infra::RngState& rng) noexcept
{
    const std::uint32_t which = proptest::DrawBelow(rng, 3);
    if (which == 0)
        return SourceSelection{ MonitorSelectionKind::Primary, RequestedMonitorTag::Parse(0) };
    if (which == 1)
        return SourceSelection{ MonitorSelectionKind::All, RequestedMonitorTag::Parse(0) };
    return SourceSelection{ MonitorSelectionKind::Index, RequestedMonitorTag::Parse(proptest::DrawBelow(rng, 8)) };
}

[[nodiscard]] PresetSettings DrawSettings(infra::RngState& rng) noexcept
{
    const Options defaults = DefaultOptions();
    const LiveSettings baseLive = DefaultLive(defaults);
    const float skin = proptest::DrawBool(rng) ? -1.0f : DrawRatioUnit(rng) * 3.0f;
    const NrTuning tuning{
        NgxPresetTag::Parse(proptest::DrawBelow(rng, 16)).value_or(baseLive.tuning.preset),
        NrIntensityTag::Parse(DrawRatioUnit(rng)).value_or(baseLive.tuning.intensity),
        static_cast<NrStyle>(proptest::DrawBelow(rng, 3)),
        StrengthTag::Parse(DrawRatioUnit(rng) * 4.0f).value_or(baseLive.tuning.localStructure),
        StrengthTag::Parse(DrawRatioUnit(rng) * 4.0f).value_or(baseLive.tuning.localTone),
        SkinStrengthTag::Parse(skin).value_or(baseLive.tuning.skinStructure),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
    };
    const LiveSettings live{
        proptest::DrawBool(rng),
        tuning,
        PassCountTag::Parse(proptest::DrawBetween(rng, 1, 8)).value_or(baseLive.passes),
        proptest::DrawBool(rng),
        MotionScaleTag::Parse(DrawScaleFloat(rng)).value_or(baseLive.mvScaleX),
        MotionScaleTag::Parse(DrawScaleFloat(rng)).value_or(baseLive.mvScaleY),
        proptest::DrawBool(rng),
        FractionTag::Parse(DrawRatioUnit(rng)).value_or(baseLive.resetThreshold),
        DepthValueTag::Parse(DrawRatioUnit(rng)).value_or(baseLive.depth),
    };
    const SourceSelection source = DrawSource(rng);
    const std::optional<RequestedMonitor> target = (source.kind != MonitorSelectionKind::All && proptest::DrawBool(rng))
                                                       ? std::optional<RequestedMonitor>{ RequestedMonitorTag::Parse(proptest::DrawBelow(rng, 6)) }
                                                       : std::optional<RequestedMonitor>{};
    const std::optional<RequestedAdapter> adapter =
        proptest::DrawBool(rng) ? std::optional<RequestedAdapter>{ RequestedAdapterTag::Parse(proptest::DrawBelow(rng, 4)) } : std::optional<RequestedAdapter>{};
    SweepSpec sweeps{};
    for (SweepAxis& axis : sweeps)
        axis = SweepAxis{ proptest::DrawBool(rng), proptest::DrawBetween(rng, 1, 50) };
    return PresetSettings{
        live,
        static_cast<DisplayMode>(proptest::DrawBelow(rng, 3)),
        FractionTag::Parse(proptest::DrawUnit(rng)).value_or(*FractionTag::Parse(0.5f)),
        source,
        target,
        adapter,
        static_cast<ColorFormat>(proptest::DrawBelow(rng, 2)),
        DownscaleFactorTag::Parse(proptest::DrawBetween(rng, 1, kMaxDownscale)).value_or(defaults.downscale),
        static_cast<SrMode>(proptest::DrawBelow(rng, 3)),
        SrPresetTag::Parse(proptest::DrawBelow(rng, kMaxSrPreset + 1)).value_or(defaults.srPreset),
        static_cast<MotionBackend>(proptest::DrawBelow(rng, 3)),
        LevelIndexTag::Parse(proptest::DrawBelow(rng, kMaxLevels)).value_or(defaults.motionFinestLevel),
        static_cast<GridSize>(proptest::DrawBelow(rng, 3)),
        static_cast<PerfLevel>(proptest::DrawBelow(rng, 3)),
        static_cast<CursorMode>(proptest::DrawBelow(rng, 3)),
        static_cast<LogLevel>(proptest::DrawBelow(rng, 4)),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        DrawFolder(rng),
        proptest::DrawBool(rng),
        proptest::DrawBool(rng),
        sweeps,
    };
}

[[nodiscard]] PresetSettings SampleSettings() noexcept
{
    const Options options = DefaultOptions();
    constexpr SweepSpec sweeps{ { { false, 3u }, { false, 3u }, { false, 3u }, { false, 3u }, { false, 1u }, { false, 1u }, { false, 3u } } };
    return PresetSettings{ DefaultLive(options),
                           InitialDisplay(options.compare),
                           *FractionTag::Parse(0.5f),
                           options.source,
                           options.target,
                           options.adapter,
                           options.format,
                           options.downscale,
                           options.sr,
                           options.srPreset,
                           options.motion,
                           options.motionFinestLevel,
                           options.nvofGrid,
                           options.nvofPerf,
                           options.cursor,
                           options.logLevel,
                           options.captureBorder,
                           options.topmost,
                           options.redirectionBitmap,
                           options.debugLayer,
                           options.indicator,
                           options.cubinCache,
                           DirectoryPath{},
                           false,
                           false,
                           sweeps };
}

[[nodiscard]] PresetBank DrawBank(infra::RngState& rng) noexcept
{
    PresetBank bank{};
    for (std::optional<PresetSettings>& slot : bank)
    {
        if (proptest::DrawBool(rng))
            slot = DrawSettings(rng);
    }
    return bank;
}

[[nodiscard]] bool EmptySlotPressIsNoOp(infra::RngState& rng) noexcept
{
    PresetBank bank = DrawBank(rng);
    const PresetSlot emptySlot = DrawSlot(rng);
    bank[emptySlot.Get()] = std::nullopt;
    const PresetSlot otherSlot = *PresetSlotTag::Parse((emptySlot.Get() + 1u) % kPresetSlotCount);
    bank[otherSlot.Get()] = DrawSettings(rng);
    const std::optional<PresetSlot> initialActive = proptest::DrawBool(rng) ? std::optional<PresetSlot>{ otherSlot } : std::optional<PresetSlot>{};
    const PresetState initial{ bank, initialActive };
    const PresetTransition step = PressPreset(initial, emptySlot);
    return step.kind == PresetEffectKind::None && !step.applied.has_value() && step.state == initial;
}

[[nodiscard]] bool PressingSameSlotTogglesOnThenOffThenOn(infra::RngState& rng) noexcept
{
    const PresetSlot slot = DrawSlot(rng);
    const PresetSettings saved = DrawSettings(rng);
    const PresetState initial = SavePreset(PresetState{}, slot, saved);

    const PresetTransition first = PressPreset(initial, slot);
    PresetSettings expectedApplied = saved;
    expectedApplied.live.neuralRendering = true;
    const bool turnedOn = first.kind == PresetEffectKind::Activate && first.state.active == slot && first.applied == expectedApplied;

    const PresetTransition second = PressPreset(first.state, slot);
    const bool turnedOff = second.kind == PresetEffectKind::Deactivate && !second.state.active.has_value() && !second.applied.has_value();

    const PresetTransition third = PressPreset(second.state, slot);
    const bool turnedBackOn = third.kind == PresetEffectKind::Activate && third.state.active == slot && third.applied == expectedApplied;
    return turnedOn && turnedOff && turnedBackOn;
}

[[nodiscard]] bool PressingDifferentSlotSwitchesDirectly(infra::RngState& rng) noexcept
{
    const PresetSlot firstSlot = DrawSlot(rng);
    const PresetSlot secondSlot = *PresetSlotTag::Parse((firstSlot.Get() + 1u + proptest::DrawBelow(rng, kPresetSlotCount - 1u)) % kPresetSlotCount);
    const PresetSettings firstSaved = DrawSettings(rng);
    const PresetSettings secondSaved = DrawSettings(rng);
    const PresetState bankState = SavePreset(SavePreset(PresetState{}, firstSlot, firstSaved), secondSlot, secondSaved);

    const PresetTransition onFirst = PressPreset(bankState, firstSlot);
    const PresetTransition switched = PressPreset(onFirst.state, secondSlot);

    PresetSettings expectedSecond = secondSaved;
    expectedSecond.live.neuralRendering = true;
    return onFirst.state.active == firstSlot && switched.kind == PresetEffectKind::Activate && switched.state.active == secondSlot && switched.applied == expectedSecond;
}

[[nodiscard]] bool ManualModelDisableClearsActivePreset(infra::RngState& rng) noexcept
{
    const PresetSlot slot = DrawSlot(rng);
    const PresetSettings saved = DrawSettings(rng);
    const PresetTransition activated = PressPreset(SavePreset(PresetState{}, slot, saved), slot);
    LiveSettings liveOn = DefaultLive(DefaultOptions());
    liveOn.neuralRendering = true;
    LiveSettings liveOff = liveOn;
    liveOff.neuralRendering = false;

    const PresetState stillOn = ReconcilePresetActive(activated.state, liveOn);
    const PresetState reconciledOff = ReconcilePresetActive(activated.state, liveOff);
    const PresetTransition nextPress = PressPreset(reconciledOff, slot);
    return stillOn.active == slot && !reconciledOff.active.has_value() && nextPress.kind == PresetEffectKind::Activate && nextPress.state.active == slot;
}

[[nodiscard]] bool SaveClearAndAssignedMaskAgree(infra::RngState& rng) noexcept
{
    const PresetBank initialBank = DrawBank(rng);
    const PresetSlot target = DrawSlot(rng);
    const PresetSlot other = *PresetSlotTag::Parse((target.Get() + 1u) % kPresetSlotCount);
    const PresetSettings fresh = DrawSettings(rng);

    const PresetState start{ initialBank, target };
    const PresetState saved = SavePreset(start, target, fresh);
    const PresetAssignedMask maskAfterSave = AssignedPresetSlots(saved.slots);
    const PresetState clearedTarget = ClearPreset(saved, target);
    const PresetAssignedMask maskAfterClear = AssignedPresetSlots(clearedTarget.slots);

    const PresetState withOtherActive = SavePreset(PresetState{ initialBank, other }, other, fresh);
    const PresetState clearedNonActive = ClearPreset(withOtherActive, target);

    return saved.slots[target.Get()] == fresh && saved.active == target && maskAfterSave[target.Get()] && !clearedTarget.slots[target.Get()].has_value() && !clearedTarget.active.has_value() &&
           !maskAfterClear[target.Get()] && clearedNonActive.active == other;
}

[[nodiscard]] bool SerializedBankRoundTripsBitForBit(infra::RngState& rng) noexcept
{
    const PresetBank bank = DrawBank(rng);
    const PresetFileText text = SerializePresets(bank);
    const Result<PresetBank, PresetParseError> parsed = ParsePresets(text.Get());
    return parsed.has_value() && *parsed == bank;
}

[[nodiscard]] bool GoldenVectorParsesAsExpected(infra::RngState&) noexcept
{
    constexpr std::string_view kGolden =
        "# Saved presets\r\n"
        "dscreen-presets-v1\r\n"
        "\r\n"
        "F3 nr=off preset=0 intensity=0.75 style=cinematic local-structure=1.25 local-tone=0.5 skin=-1 automask=on ui-correction=off passes=2 depth-inverted=off "
        "mv-scale-x=1 mv-scale-y=-1 vsync=on reset-threshold=0.25 depth=0.5 display=split split=0.4 source=2 target=1 adapter=- format=rgba16f sr=dlaa sr-preset=3 "
        "motion=builtin mv-level=2 nvof-grid=4 nvof-perf=fast cursor=off log-level=warn capture-border=off topmost=on redirection-bitmap=off debug-layer=off indicator=on "
        "cubin-cache=on all-parameters=on capture-cursor=off sweep-intensity=on:4 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 sweep-style=on:1 sweep-mask=off:1 "
        "sweep-passes=off:3 capture-folder=C:\\Shots%0020Folder\r\n";

    const Result<PresetBank, PresetParseError> parsed = ParsePresets(kGolden);
    if (!parsed.has_value())
        return false;
    const std::optional<PresetSettings>& f3 = (*parsed)[2];
    if (!f3.has_value() || (*parsed)[0].has_value())
        return false;
    return !f3->live.neuralRendering && f3->live.tuning.intensity.Get() == 0.75f && f3->live.tuning.style == NrStyle::Cinematic && f3->live.tuning.skinStructure.Get() == -1.0f &&
           f3->live.passes.Get() == 2u && f3->display == DisplayMode::Split && f3->split.Get() == 0.4f && f3->source.kind == MonitorSelectionKind::Index && f3->source.index.Get() == 2u &&
           f3->target.has_value() && f3->target->Get() == 1u && !f3->adapter.has_value() && f3->format == ColorFormat::Rgba16f && f3->downscale.Get() == 1u && f3->sr == SrMode::Dlaa &&
           f3->srPreset.Get() == 3u && f3->nvofGrid == GridSize::Four && f3->nvofPerf == PerfLevel::Fast && f3->cursor == CursorMode::Off && f3->logLevel == LogLevel::Warn && f3->indicator &&
           f3->captureAllParameters && !f3->captureCursor && f3->sweeps[0] == (SweepAxis{ true, 4u }) && f3->sweeps[4] == (SweepAxis{ true, 1u }) && f3->captureFolder.Get() == L"C:\\Shots Folder";
}

[[nodiscard]] bool MalformedInputsReportExactErrors(infra::RngState&) noexcept
{
    const auto emptyErr = ParsePresets("   \n  # comment only\n");
    const auto headerErr = ParsePresets("wrong-header\n");
    const PresetSettings sample = SampleSettings();
    PresetBank bank{};
    bank[0] = sample;
    const PresetFileText oneSlot = SerializePresets(bank);
    const auto dupText = infra::Formatted<4096>("{}{}", oneSlot.Get(), oneSlot.Get().substr(std::string_view("dscreen-presets-v2\n").size()));
    const auto dupErr = ParsePresets(dupText.Get());

    constexpr std::string_view kBadSlot = "dscreen-presets-v1\nF13 a b\n";
    const auto badSlotErr = ParsePresets("dscreen-presets-v1\n"
                                         "F13 nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                         "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                         "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                         "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                         "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                         "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=-\n");
    const auto outOfRangeErr = ParsePresets("dscreen-presets-v1\n"
                                            "F1 nr=on preset=0 intensity=2.5 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                            "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                            "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                            "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                            "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                            "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=-\n");
    const auto badDownscaleErr = ParsePresets("dscreen-presets-v2\n"
                                              "F1 nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                              "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                              "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                              "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                              "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                              "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=- downscale=0\n");
    const auto badEscapeErr = ParsePresets("dscreen-presets-v1\n"
                                           "F1 nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                           "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                           "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                           "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                           "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                           "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=C:\\%0000\n");
    const auto targetWithAllErr = ParsePresets("dscreen-presets-v1\n"
                                               "F1 nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                               "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=all "
                                               "target=0 adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                               "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                               "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                               "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=-\n");
    const auto shortErr = ParsePresets(kBadSlot);

    return !emptyErr.has_value() && emptyErr.error().kind == PresetParseErrorKind::MissingHeader && !headerErr.has_value() && headerErr.error().kind == PresetParseErrorKind::UnknownHeader &&
           headerErr.error().line.Get() == 1u && !dupErr.has_value() && dupErr.error().kind == PresetParseErrorKind::DuplicateSlot && dupErr.error().line.Get() == 3u && !badSlotErr.has_value() &&
           badSlotErr.error().kind == PresetParseErrorKind::InvalidSlot && !outOfRangeErr.has_value() && outOfRangeErr.error().kind == PresetParseErrorKind::OutOfRange &&
           !badDownscaleErr.has_value() && badDownscaleErr.error().kind == PresetParseErrorKind::OutOfRange && !badEscapeErr.has_value() &&
           badEscapeErr.error().kind == PresetParseErrorKind::InvalidValue && !targetWithAllErr.has_value() && targetWithAllErr.error().kind == PresetParseErrorKind::InvalidValue &&
           !shortErr.has_value() && shortErr.error().kind == PresetParseErrorKind::MalformedEntry && !Describe(PresetParseErrorKind::OutOfRange).empty();
}

[[nodiscard]] bool SummaryAndPathsFollowConventions(infra::RngState&) noexcept
{
    PresetSettings s = SampleSettings();
    s.live.passes = *PassCountTag::Parse(3u);
    s.live.tuning.style = NrStyle::Natural;
    const PresetSlot f1 = *PresetSlotTag::Parse(0u);
    const PresetSlot f2 = *PresetSlotTag::Parse(1u);
    const PresetState state{ SavePreset(PresetState{}, f1, s).slots, f1 };
    PresetKeyStates keys{};
    keys[0] = PresetKeyStatus::Busy;

    const PresetSummary s1 = DescribePresetSlot(state, keys, f1);
    const PresetSummary s2 = DescribePresetSlot(state, keys, f2);

    const DirectoryPath dirNoSlash = *DirectoryPath::Parse(L"C:\\Tools");
    const DirectoryPath dirSlash = *DirectoryPath::Parse(L"C:\\Tools\\");
    const auto p1 = PresetFilePath(dirNoSlash);
    const auto p2 = PresetFilePath(dirSlash);
    const auto tmp = PresetTempFilePath(dirNoSlash);
    constexpr std::wstring_view expectedCfg = L"C:\\Tools\\" DSCREEN_WIDE(DSCREEN_FILE_STEM) L"-presets.cfg";
    constexpr std::wstring_view expectedTmp = L"C:\\Tools\\" DSCREEN_WIDE(DSCREEN_FILE_STEM) L"-presets.cfg.tmp";

    return s1.Get() == "F1 [ON, key busy]: Natural, 100%, struct 1.00, tone 1.00, 3x" && s2.Get() == "F2: Empty" && p1.has_value() && p2.has_value() && tmp.has_value() && p1->Get() == expectedCfg &&
           p2->Get() == expectedCfg && tmp->Get() == expectedTmp;
}

[[nodiscard]] bool StartupStateRoundTripsBitForBit(infra::RngState& rng) noexcept
{
    const std::optional<PresetSlot> active = proptest::DrawBool(rng) ? std::optional<PresetSlot>{ DrawSlot(rng) } : std::optional<PresetSlot>{};
    const StartupState initial{ .settings = DrawSettings(rng), .active = active };
    const StartupFileText text = SerializeStartupState(initial);
    const Result<StartupState, PresetParseError> parsed = ParseStartupState(text.Get());
    return parsed.has_value() && *parsed == initial;
}

[[nodiscard]] bool StartupOptionsOverlayRoundTripsAndUpdatesLive(infra::RngState& rng) noexcept
{
    const PresetSettings saved = DrawSettings(rng);
    const PresetSettings next = DrawSettings(rng);
    const PresetSettings roundTripped = OverlayOptionsOnPreset(saved, ApplyPresetToOptions(DefaultOptions(), saved));
    const SurfaceSettings surface{ next.cursor, next.captureBorder, true, true, next.logLevel };
    const PresetSettings updated = UpdatedLivePreset(saved, next.live, next.display, next.split, surface);
    return roundTripped == saved && updated.live == next.live && updated.display == next.display && updated.split == next.split && updated.cursor == next.cursor && updated.logLevel == next.logLevel &&
           updated.captureBorder == next.captureBorder && updated.source == saved.source && updated.downscale == saved.downscale && updated.captureFolder == saved.captureFolder &&
           updated.sweeps == saved.sweeps;
}

[[nodiscard]] bool MalformedStartupInputsReportExactErrorsAndPathsMatch(infra::RngState&) noexcept
{
    const StartupFileText valid = SerializeStartupState(StartupState{ .settings = SampleSettings(), .active = PresetSlotTag::Parse(0u).value_or(*PresetSlotTag::Parse(0u)) });
    const std::string_view entryLine = valid.Get().substr(std::string_view("dscreen-settings-v2\n").size());
    const auto dupText = infra::Formatted<3072>("{}{}", valid.Get(), entryLine);
    const auto emptyErr = ParseStartupState("  # comment\n");
    const auto headerErr = ParseStartupState("dscreen-presets-v2\n");
    const auto missingEntryErr = ParseStartupState("dscreen-settings-v2\n");
    const auto dupErr = ParseStartupState(dupText.Get());
    const auto v1Ok = ParseStartupState("dscreen-settings-v1\n"
                                        "active=- nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                        "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                        "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                        "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                        "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                        "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=-\n");
    const auto badActiveErr = ParseStartupState("dscreen-settings-v1\n"
                                                "active=F13 nr=on preset=0 intensity=1 style=standard local-structure=1 local-tone=1 skin=-1 automask=on ui-correction=off passes=1 "
                                                "depth-inverted=off mv-scale-x=1 mv-scale-y=1 vsync=on reset-threshold=0 depth=1 display=processed split=0.5 source=primary "
                                                "target=- adapter=- format=rgba8 sr=auto sr-preset=0 motion=builtin mv-level=0 nvof-grid=4 nvof-perf=slow cursor=auto "
                                                "log-level=info capture-border=on topmost=on redirection-bitmap=off debug-layer=off indicator=off cubin-cache=on "
                                                "all-parameters=off capture-cursor=off sweep-intensity=off:3 sweep-structure=off:3 sweep-tone=off:3 sweep-skin=off:3 "
                                                "sweep-style=off:1 sweep-mask=off:1 sweep-passes=off:3 capture-folder=-\n");
    const DirectoryPath dirNoSlash = *DirectoryPath::Parse(L"C:\\Tools");
    const DirectoryPath dirSlash = *DirectoryPath::Parse(L"C:\\Tools\\");
    const auto p1 = StartupFilePath(dirNoSlash);
    const auto p2 = StartupFilePath(dirSlash);
    const auto tmp = StartupTempFilePath(dirNoSlash);
    const PresetSettings def = DefaultPresetSettings(dirNoSlash);
    constexpr std::wstring_view expectedCfg = L"C:\\Tools\\" DSCREEN_WIDE(DSCREEN_FILE_STEM) L"-settings.cfg";
    constexpr std::wstring_view expectedTmp = L"C:\\Tools\\" DSCREEN_WIDE(DSCREEN_FILE_STEM) L"-settings.cfg.tmp";
    return !emptyErr.has_value() && emptyErr.error().kind == PresetParseErrorKind::MissingHeader && !headerErr.has_value() && headerErr.error().kind == PresetParseErrorKind::UnknownHeader &&
           !missingEntryErr.has_value() && missingEntryErr.error().kind == PresetParseErrorKind::MalformedEntry && !dupErr.has_value() && dupErr.error().kind == PresetParseErrorKind::MalformedEntry &&
           dupErr.error().line.Get() == 3u && v1Ok.has_value() && v1Ok->settings.downscale.Get() == 1u && !badActiveErr.has_value() && badActiveErr.error().kind == PresetParseErrorKind::InvalidSlot &&
           p1.has_value() && p2.has_value() && tmp.has_value() && p1->Get() == expectedCfg && p2->Get() == expectedCfg && tmp->Get() == expectedTmp && def.split.Get() == 0.5f &&
           def.downscale.Get() == 1u && def.captureFolder == dirNoSlash && def.sweeps == DefaultSweepSpec();
}

} // namespace

std::uint32_t PresetsSuite(std::uint64_t seed) noexcept
{
    std::uint32_t failures = 0;
    failures += Failures(proptest::ForAll("Empty preset slot press is a no-op", seed, 200, EmptySlotPressIsNoOp));
    failures += Failures(proptest::ForAll("Pressing the same preset toggles on then off then on", seed, 300, PressingSameSlotTogglesOnThenOffThenOn));
    failures += Failures(proptest::ForAll("Pressing a different preset switches directly", seed, 300, PressingDifferentSlotSwitchesDirectly));
    failures += Failures(proptest::ForAll("Manual model disable clears active preset", seed, 200, ManualModelDisableClearsActivePreset));
    failures += Failures(proptest::ForAll("Save, clear, and assigned mask agree", seed, 300, SaveClearAndAssignedMaskAgree));
    failures += Failures(proptest::ForAll("Serialized preset bank round-trips bit for bit", seed, 400, SerializedBankRoundTripsBitForBit));
    failures += Failures(proptest::ForAll("Golden preset file parses as expected", seed, 1, GoldenVectorParsesAsExpected));
    failures += Failures(proptest::ForAll("Malformed preset inputs report exact errors", seed, 1, MalformedInputsReportExactErrors));
    failures += Failures(proptest::ForAll("Preset summaries and file paths follow conventions", seed, 1, SummaryAndPathsFollowConventions));
    failures += Failures(proptest::ForAll("Startup state round-trips bit for bit", seed, 400, StartupStateRoundTripsBitForBit));
    failures += Failures(proptest::ForAll("Startup options overlay round-trips and updates live state", seed, 300, StartupOptionsOverlayRoundTripsAndUpdatesLive));
    failures += Failures(proptest::ForAll("Malformed startup inputs and paths follow conventions", seed, 1, MalformedStartupInputsReportExactErrorsAndPathsMatch));
    return failures;
}

} // namespace tests
