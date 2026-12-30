#include "interior/plan.h"

#include "infrastructure/fold.h"
#include "interior/pyramid.h"

#include <algorithm>
#include <array>

namespace interior {
namespace {

using infra::Fail;

using QualityOrder = std::array<SrQuality, 6>;

constexpr QualityOrder kNativeOrder{ SrQuality::Dlaa, SrQuality::Quality, SrQuality::UltraQuality, SrQuality::Balanced, SrQuality::Performance, SrQuality::UltraPerformance };
constexpr QualityOrder kQualityOrder{ SrQuality::Quality, SrQuality::Balanced, SrQuality::UltraQuality, SrQuality::Dlaa, SrQuality::Performance, SrQuality::UltraPerformance };
constexpr QualityOrder kBalancedOrder{ SrQuality::Balanced, SrQuality::Quality, SrQuality::Performance, SrQuality::UltraQuality, SrQuality::UltraPerformance, SrQuality::Dlaa };
constexpr QualityOrder kPerformanceOrder{ SrQuality::Performance, SrQuality::Balanced, SrQuality::UltraPerformance, SrQuality::Quality, SrQuality::UltraQuality, SrQuality::Dlaa };
constexpr QualityOrder kUltraOrder{ SrQuality::UltraPerformance, SrQuality::Performance, SrQuality::Balanced, SrQuality::Quality, SrQuality::UltraQuality, SrQuality::Dlaa };

[[nodiscard]] bool IsWithin(PixelCount value, PixelCount low, PixelCount high) noexcept
{
    return value >= low && value <= high;
}

[[nodiscard]] bool ContainsHeight(const QualityRange& range, const Extent& input) noexcept
{
    return IsWithin(input.height, range.minimum.height, range.maximum.height);
}

[[nodiscard]] bool Contains(const QualityRange& range, const Extent& input) noexcept
{
    static constexpr auto ContainsWidth = [] [[nodiscard]] (const QualityRange& range, const Extent& input) noexcept -> bool {
        return IsWithin(input.width, range.minimum.width, range.maximum.width);
    };
    return ContainsWidth(range, input) && ContainsHeight(range, input);
}

} // namespace

Extent WorkingExtent(const Options& options, const Extent& source) noexcept
{
    return options.neuralRendering ? Downscaled(source, options.downscale) : source;
}

bool WantsSuperResolution(const Options& options, const Extent& work, const Extent& target) noexcept
{
    static constexpr auto IsAutoUpscale = [] [[nodiscard]] (const Options& options, const Extent& work, const Extent& target) noexcept -> bool {
        static constexpr auto IsSameExtent = [] [[nodiscard]] (const Extent& a, const Extent& b) noexcept -> bool { return a == b; };
        return options.sr == SrMode::Auto && !IsSameExtent(work, target);
    };
    return options.sr == SrMode::Dlaa || IsAutoUpscale(options, work, target);
}

std::optional<SrQuality> ChooseQuality(const QualityTable& table, const Extent& input, const Extent& output) noexcept
{
    static constexpr auto Ratio = [] [[nodiscard]] (const Extent& input, const Extent& output) noexcept -> float {
        return static_cast<float>(output.width.Get()) / static_cast<float>(input.width.Get());
    };

    static constexpr auto OrderFor = [] [[nodiscard]] (float ratio) noexcept -> const QualityOrder& {
        static constexpr auto OrderAboveNative = [] [[nodiscard]] (float ratio) noexcept -> const QualityOrder& {
            static constexpr auto OrderAboveQuality = [] [[nodiscard]] (float ratio) noexcept -> const QualityOrder& {
                static constexpr auto OrderAbovePerformance = [] [[nodiscard]] (float ratio) noexcept -> const QualityOrder& { return ratio <= 2.4f ? kPerformanceOrder : kUltraOrder; };
                return ratio <= 1.85f ? kBalancedOrder : OrderAbovePerformance(ratio);
            };
            return ratio <= 1.6f ? kQualityOrder : OrderAboveQuality(ratio);
        };
        return ratio <= 1.05f ? kNativeOrder : OrderAboveNative(ratio);
    };

    static constexpr auto Fits = [] [[nodiscard]] (const QualityTable& table, SrQuality quality, const Extent& input) noexcept -> bool {
        static constexpr auto RangeOf = [] [[nodiscard]] (const QualityTable& table, SrQuality quality) noexcept -> std::optional<QualityRange> {
            const auto items = table.Items();
            const auto found = std::ranges::find_if(items, [quality](const QualityRange& r) { return r.quality == quality; });
            if (found == items.end())
                return std::nullopt;
            return *found;
        };
        const std::optional<QualityRange> range = RangeOf(table, quality);
        return range.has_value() && Contains(*range, input);
    };
    const QualityOrder& order = OrderFor(Ratio(input, output));
    const auto found = std::ranges::find_if(order, [&](SrQuality q) { return Fits(table, q, input); });
    if (found == order.end())
        return std::nullopt;
    return *found;
}

LiveSettings StartingLive(const SessionPlan& plan) noexcept
{
    return LiveSettings{ plan.neuralRendering, plan.tuning, plan.passes, plan.depthInverted, plan.mvScaleX, plan.mvScaleY, plan.vsync, plan.resetThreshold, plan.depth };
}

DisplayMode InitialDisplay(CompareMode compare) noexcept
{
    switch (compare)
    {
    case CompareMode::Off: return DisplayMode::Processed;
    case CompareMode::Split: return DisplayMode::Split;
    case CompareMode::Original: return DisplayMode::Original;
    }
    return DisplayMode::Processed;
}

Result<SessionPlan, PlanError> PlanSession(const Options& options, const Geometry& geometry, const QualityTable& table) noexcept
{
    // If DLSS SR cannot bridge work -> target (for example, pre-downscale 4x+ exceeds Ultra Performance's 3x
    // range), fall back cleanly to bilinear presentation rather than failing session startup.
    static constexpr auto ChooseSuperResolution = [] [[nodiscard]] (const Options& options, const Extent& work, const Extent& target, const QualityTable& table) noexcept -> std::optional<SrChoice> {
        if (!WantsSuperResolution(options, work, target))
            return std::nullopt;
        return ChooseQuality(table, work, target).transform([&](SrQuality quality) { return SrChoice{ quality, work, target, options.srPreset, options.format == ColorFormat::Rgba16f }; });
    };

    static constexpr auto Assemble = [] [[nodiscard]] (const Options& o, const Geometry& g, const std::optional<SrChoice>& sr, const Extent& work, const Extent& flow) noexcept -> SessionPlan {
        static constexpr auto WantsCursor = [] [[nodiscard]] (const Options& options, const Geometry& geometry) noexcept -> bool {
            switch (options.cursor)
            {
            case CursorMode::On: return true;
            case CursorMode::Off: return false;
            case CursorMode::Auto: return !IsSameRect(geometry.sourceRect, geometry.targetRect);
            }
            return false;
        };

        static constexpr auto ClampedFinest = [] [[nodiscard]] (LevelIndex requested, LevelCount levels) noexcept -> LevelIndex {
            const Result<LevelIndex, UnitError> clamped = LevelIndexTag::Parse(std::min(requested.Get(), levels.Get() - 1));
            ENSURE(clamped.has_value());
            return *clamped;
        };

        // Motion vectors are computed at the working size and measured in working-size pixels, so the default
        // scale is 1.0; an explicit operator override is passed through unchanged.
        static constexpr auto kUnitScale = MotionScaleTag::Parse(1.0f);
        static_assert(kUnitScale.has_value());
        const LevelCount levels = LevelCountFor(work);
        return SessionPlan{ g.sourceExtent,
                            g.targetExtent,
                            work,
                            sr,
                            o.neuralRendering,
                            o.tuning,
                            o.nrPasses,
                            o.motion,
                            levels,
                            ClampedFinest(o.motionFinestLevel, levels),
                            o.nvofGrid,
                            o.nvofPerf,
                            flow,
                            o.mvScaleX.value_or(*kUnitScale),
                            o.mvScaleY.value_or(*kUnitScale),
                            o.depthInverted,
                            o.depthValue,
                            o.resetThreshold,
                            o.format,
                            InitialDisplay(o.compare),
                            WantsCursor(o, g),
                            o.vsync };
    };
    const Extent work = WorkingExtent(options, geometry.sourceExtent);
    const std::optional<SrChoice> sr = ChooseSuperResolution(options, work, geometry.targetExtent, table);
    return GridExtent(work, GridCells(options.nvofGrid)).transform_error([](PyramidError) { return PlanError::Arithmetic; }).transform([&](const Extent& flow) {
        return Assemble(options, geometry, sr, work, flow);
    });
}

std::string_view Describe(PlanError error) noexcept
{
    switch (error)
    {
    case PlanError::Arithmetic: return "arithmetic overflow while planning";
    case PlanError::Levels: return "no usable pyramid level";
    }
    return "planning error";
}

std::string_view Describe(SrQuality quality) noexcept
{
    switch (quality)
    {
    case SrQuality::Dlaa: return "DLAA";
    case SrQuality::UltraQuality: return "Ultra Quality";
    case SrQuality::Quality: return "Quality";
    case SrQuality::Balanced: return "Balanced";
    case SrQuality::Performance: return "Performance";
    case SrQuality::UltraPerformance: return "Ultra Performance";
    }
    return "?";
}

} // namespace interior
