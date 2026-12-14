// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Geometry for drags and monitors. See Geometry.h.

#include "pch.h"
#include "Geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace docking
{
    namespace
    {
        int32_t Scaled(_In_ int value, _In_ double scale)
        {
            return static_cast<int32_t>(std::lround(value * scale));
        }

        Rect Centered(_In_ int32_t cx, _In_ int32_t cy, _In_ int32_t size)
        {
            return Rect{ cx - size / 2, cy - size / 2, size, size };
        }

        int64_t Overlap(_In_ Rect a, _In_ Rect b)
        {
            int64_t w = std::min(a.Right(), b.Right()) - std::max(a.x, b.x);
            int64_t h = std::min(a.Bottom(), b.Bottom()) - std::max(a.y, b.y);
            return (w > 0 && h > 0) ? w * h : 0;
        }

        double Distance(_In_ Rect a, _In_ Rect b)
        {
            double dx = (a.x + a.width / 2.0) - (b.x + b.width / 2.0);
            double dy = (a.y + a.height / 2.0) - (b.y + b.height / 2.0);
            return std::sqrt(dx * dx + dy * dy);
        }

        // A scaled size in physical pixels: at least 1, and well inside what a Rect holds, whatever
        // a layout file said.
        int32_t PixelSize(_In_ double value)
        {
            if (!(value >= 1.0))
            {
                return 1;
            }

            return static_cast<int32_t>(std::lround(std::min(value, 1000000.0)));
        }

        // The least window FitToMonitors and ResetPlacement make, in physical pixels, when the work
        // area has room for it.
        constexpr int32_t LeastWidth = 200;
        constexpr int32_t LeastHeight = 120;
    }

    _Use_decl_annotations_
    std::vector<Guide> GroupGuides(Rect group, double scale)
    {
        int32_t size = Scaled(GuideButtonSize, scale);
        int32_t step = Scaled(GuideButtonSpacing, scale);
        int32_t cx = group.x + group.width / 2;
        int32_t cy = group.y + group.height / 2;

        return {
            Guide{ GuideKind::Group, Side::Center, Centered(cx, cy, size) },
            Guide{ GuideKind::Group, Side::Left, Centered(cx - step, cy, size) },
            Guide{ GuideKind::Group, Side::Top, Centered(cx, cy - step, size) },
            Guide{ GuideKind::Group, Side::Right, Centered(cx + step, cy, size) },
            Guide{ GuideKind::Group, Side::Bottom, Centered(cx, cy + step, size) },
        };
    }

    _Use_decl_annotations_
    std::vector<Guide> EdgeGuides(Rect area, double scale)
    {
        int32_t size = Scaled(GuideButtonSize, scale);
        int32_t inset = Scaled(EdgeGuideInset, scale);
        int32_t cx = area.x + area.width / 2;
        int32_t cy = area.y + area.height / 2;

        return {
            Guide{ GuideKind::Edge, Side::Left, Centered(area.x + inset, cy, size) },
            Guide{ GuideKind::Edge, Side::Top, Centered(cx, area.y + inset, size) },
            Guide{ GuideKind::Edge, Side::Right, Centered(area.Right() - inset, cy, size) },
            Guide{ GuideKind::Edge, Side::Bottom, Centered(cx, area.Bottom() - inset, size) },
        };
    }

    _Use_decl_annotations_
    Rect DiamondBounds(Rect group, double scale)
    {
        int32_t size = Scaled(GuideButtonSpacing * 2 + GuideButtonSize + 8, scale);
        return Centered(group.x + group.width / 2, group.y + group.height / 2, size);
    }

    _Use_decl_annotations_
    std::optional<Guide> HitGuide(std::vector<Guide> const& guides, int32_t x, int32_t y)
    {
        for (auto const& guide : guides)
        {
            if (guide.rect.Contains(x, y))
            {
                return guide;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    double PreviewFraction(GuideKind kind)
    {
        return kind == GuideKind::Edge ? 0.25 : 0.5;
    }

    _Use_decl_annotations_
    Rect PreviewRect(Rect target, Side side, double fraction)
    {
        Rect r = target;
        int32_t w = static_cast<int32_t>(std::lround(target.width * fraction));
        int32_t h = static_cast<int32_t>(std::lround(target.height * fraction));

        switch (side)
        {
        case Side::Left:
            r.width = w;
            break;
        case Side::Right:
            r.x = target.Right() - w;
            r.width = w;
            break;
        case Side::Top:
            r.height = h;
            break;
        case Side::Bottom:
            r.y = target.Bottom() - h;
            r.height = h;
            break;
        case Side::Center:
            break;
        }

        return r;
    }

    _Use_decl_annotations_
    int MonitorFor(Rect bounds, std::vector<MonitorInfo> const& monitors)
    {
        int best = -1;
        int64_t bestArea = 0;

        for (size_t i = 0; i < monitors.size(); i++)
        {
            int64_t area = Overlap(bounds, monitors[i].rect);

            if (area > bestArea)
            {
                bestArea = area;
                best = static_cast<int>(i);
            }
        }

        return best;
    }

    _Use_decl_annotations_
    Placement FitToMonitors(Placement const& saved, std::vector<MonitorInfo> const& monitors, bool* moved)
    {
        if (moved)
        {
            *moved = false;
        }

        if (monitors.empty())
        {
            return saved;
        }

        int index = -1;

        if (!saved.monitor.empty())
        {
            for (size_t i = 0; i < monitors.size(); i++)
            {
                if (monitors[i].name == saved.monitor)
                {
                    index = static_cast<int>(i);
                    break;
                }
            }
        }

        Rect from = saved.monitorRect.Empty() ? saved.bounds : saved.monitorRect;
        bool changed = false;

        if (index < 0 && saved.monitorRect.Empty())
        {
            index = MonitorFor(saved.bounds, monitors);
            changed = index < 0;
        }

        if (index < 0)
        {
            double best = std::numeric_limits<double>::max();

            for (size_t i = 0; i < monitors.size(); i++)
            {
                double d = Distance(from, monitors[i].rect);

                if (d < best)
                {
                    best = d;
                    index = static_cast<int>(i);
                }
            }

            changed = true;
        }

        auto const& to = monitors[static_cast<size_t>(index)];
        Placement result = saved;
        result.monitor = to.name;
        result.monitorRect = to.rect;
        result.dpi = to.dpi;
        Rect work = to.work.Empty() ? to.rect : to.work;
        Rect b = saved.bounds;

        if (!saved.monitorRect.Empty() && saved.monitorRect != to.rect)
        {
            // Same spot on the new monitor, in proportion; same size to the eye.
            double rx = saved.monitorRect.width > 0 ? double(b.x - saved.monitorRect.x) / saved.monitorRect.width : 0;
            double ry = saved.monitorRect.height > 0 ? double(b.y - saved.monitorRect.y) / saved.monitorRect.height : 0;
            double dpiScale = saved.dpi > 0 ? double(to.dpi) / saved.dpi : 1.0;
            b.width = static_cast<int32_t>(std::lround(b.width * dpiScale));
            b.height = static_cast<int32_t>(std::lround(b.height * dpiScale));
            b.x = to.rect.x + static_cast<int32_t>(std::lround(rx * to.rect.width));
            b.y = to.rect.y + static_cast<int32_t>(std::lround(ry * to.rect.height));
        }
        else if (changed)
        {
            b.x = work.x + (work.width - b.width) / 2;
            b.y = work.y + (work.height - b.height) / 2;
        }

        b.width = std::clamp(b.width, std::min(LeastWidth, work.width), work.width);
        b.height = std::clamp(b.height, std::min(LeastHeight, work.height), work.height);
        b.x = std::clamp(b.x, work.x, work.Right() - b.width);
        b.y = std::clamp(b.y, work.y, work.Bottom() - b.height);
        result.bounds = b;

        if (moved)
        {
            *moved = changed;
        }

        return result;
    }

    _Use_decl_annotations_
    Placement FloatPlacement(FloatSources const& sources, Placement const& start, std::vector<MonitorInfo> const& monitors, bool followsPointer)
    {
        double const startDpi = start.dpi > 0 ? start.dpi : 96.0;

        // A size at start's place, fitted on the screen. A window that follows the pointer stays
        // where the pointer holds it, so only its size is fitted.
        auto sized = [&](double width, double height)
        {
            Placement placement = start;
            placement.maximized = false;
            placement.bounds.width = PixelSize(width);
            placement.bounds.height = PixelSize(height);
            Placement fitted = FitToMonitors(placement, monitors);

            if (followsPointer)
            {
                fitted.bounds.x = start.bounds.x;
                fitted.bounds.y = start.bounds.y;
            }

            return fitted;
        };

        if (sources.remembered && !sources.remembered->bounds.Empty())
        {
            Placement const& remembered = *sources.remembered;

            if (!followsPointer)
            {
                bool moved = false;
                Placement fitted = FitToMonitors(remembered, monitors, &moved);

                if (!moved)
                {
                    fitted.maximized = false;
                    return fitted;
                }
            }

            double const scale = remembered.dpi > 0 ? startDpi / remembered.dpi : 1.0;
            return sized(remembered.bounds.width * scale, remembered.bounds.height * scale);
        }

        if (sources.recommendedWidth > 0 && sources.recommendedHeight > 0)
        {
            double const scale = startDpi / 96.0;
            return sized(sources.recommendedWidth * scale, sources.recommendedHeight * scale);
        }

        return start;
    }

    _Use_decl_annotations_
    std::pair<int32_t, int32_t> RecommendedFloatSize(FloatRequest const& request, FloatChrome const& chrome)
    {
        // Far bigger than any screen: FloatPlacement fits the window on one.
        auto const usable = [](double value) { return std::isfinite(value) && value > 0; };
        auto const whole = [](double value) { return static_cast<int32_t>(std::clamp(std::ceil(value), 1.0, 32767.0)); };

        if (usable(request.contentWidth) && usable(request.contentHeight))
        {
            return { whole(request.contentWidth + 2 * chrome.gap + chrome.frameWidth),
                whole(request.contentHeight + 2 * chrome.gap + chrome.titleBar + chrome.frameHeight) };
        }

        if (request.width > 0 && request.height > 0)
        {
            return { request.width, request.height };
        }

        if (usable(request.dockedWidth) && usable(request.dockedHeight))
        {
            return { std::max(whole(request.dockedWidth + chrome.frameWidth), chrome.leastWidth),
                std::max(whole(request.dockedHeight + chrome.frameHeight), chrome.leastHeight) };
        }

        return { 0, 0 };
    }

    _Use_decl_annotations_
    Placement ResetPlacement(std::vector<MonitorInfo> const& monitors, int32_t width, int32_t height, int32_t cascade, int32_t step)
    {
        MonitorInfo home{ L"", Rect{ 0, 0, 1920, 1080 }, Rect{ 0, 0, 1920, 1080 }, 96, true };

        if (!monitors.empty())
        {
            auto const primary = std::ranges::find_if(monitors, [](MonitorInfo const& m) { return m.primary; });
            home = primary != monitors.end() ? *primary : monitors.front();
        }

        Rect work = home.work.Empty() ? home.rect : home.work;

        if (work.Empty())
        {
            work = Rect{ 0, 0, 1920, 1080 };
        }

        double const scale = home.dpi > 0 ? home.dpi / 96.0 : 1.0;
        int32_t const w = std::clamp(PixelSize(width * scale), std::min(LeastWidth, work.width), work.width);
        int32_t const h = std::clamp(PixelSize(height * scale), std::min(LeastHeight, work.height), work.height);
        int32_t const offset = static_cast<int32_t>(std::lround(std::clamp(static_cast<double>(cascade) * step, 0.0, 100000.0) * scale));

        Placement placement;
        placement.monitor = home.name;
        placement.monitorRect = home.rect;
        placement.dpi = home.dpi > 0 ? home.dpi : 96;
        placement.bounds.width = w;
        placement.bounds.height = h;
        placement.bounds.x = std::clamp(work.x + (work.width - w) / 2 + offset, work.x, work.Right() - w);
        placement.bounds.y = std::clamp(work.y + (work.height - h) / 2 + offset, work.y, work.Bottom() - h);
        return placement;
    }
}
