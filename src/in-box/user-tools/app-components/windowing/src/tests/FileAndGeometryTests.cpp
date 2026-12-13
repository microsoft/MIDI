// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for drag geometry, fitting windows onto monitors, layout files, and the layout store.

#include "pch.h"
#include "../../../screen-color/ScreenPick.h"

#include "DockLayout.h"
#include "Geometry.h"
#include "LayoutFile.h"
#include "LayoutStore.h"

#include <filesystem>
#include <array>
#include <barrier>
#include <fstream>
#include <iterator>
#include <limits>
#include <string_view>
#include <thread>
#include <wil/resource.h>

using namespace docking;
namespace fs = std::filesystem;

namespace
{
    Layout Sample()
    {
        Layout layout;
        layout.name = L"Tracking";
        std::vector<std::unique_ptr<Node>> right;
        right.push_back(Layout::MakeGroup({ L"tracks" }));
        right.push_back(Layout::MakeGroup({ L"editor", L"assets", L"markers" }, 1));
        std::vector<std::unique_ptr<Node>> top;
        top.push_back(Layout::MakeGroup({ L"browser", L"outline" }));
        top.push_back(Layout::MakeSplit(Orientation::Vertical, std::move(right), { 1.7, 1 }));
        layout.SetMainRoot(Layout::MakeSplit(Orientation::Horizontal, std::move(top), { 1, 3 }));

        Placement p;
        p.bounds = Rect{ 2600, 40, 1200, 700 };
        p.monitor = L"\\\\.\\DISPLAY2";
        p.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        p.dpi = 144;
        WindowId editing = layout.AddFloatingWindow(Layout::MakeGroup({ L"navigator", L"messages" }), p, L"Editing");
        layout.SetPinned(editing, true);
        layout.outside.push_back(OutsideWindow{ L"tool:fabrikam-viewer", p, true, true });
        return layout;
    }

    std::vector<MonitorInfo> TwoMonitors()
    {
        return {
            MonitorInfo{ L"\\\\.\\DISPLAY1", Rect{ 0, 0, 2560, 1440 }, Rect{ 0, 0, 2560, 1392 }, 96, true },
            MonitorInfo{ L"\\\\.\\DISPLAY2", Rect{ 2560, 0, 2560, 1440 }, Rect{ 2560, 0, 2560, 1392 }, 144, false },
        };
    }

    fs::path TempFolder(_In_ wchar_t const* name)
    {
        auto path = fs::temp_directory_path() / L"windowing-tests" / name;
        std::error_code ec;
        fs::remove_all(path, ec);
        fs::create_directories(path);
        return path;
    }

    constexpr wchar_t LastFile[] = L"last-arrangement.json";

    void WriteBytes(_In_ fs::path const& path, _In_ std::string const& bytes)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        VERIFY_IS_TRUE(static_cast<bool>(file));
    }

    std::string ReadBytes(_In_ fs::path const& path)
    {
        std::ifstream file(path, std::ios::binary);
        VERIFY_IS_TRUE(static_cast<bool>(file));
        return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    }

    // Writes the last-arrangement file, reads it back, and checks the status and that the file
    // wasn't touched.
    void CheckLastFile(_In_ std::string const& bytes, _In_ LastLayoutStatus expected)
    {
        auto user = TempFolder(L"last-status");
        WriteBytes(user / LastFile, bytes);
        LayoutStore store({}, user);

        auto last = store.ReadLast();
        VERIFY_IS_TRUE(last.status == expected);
        VERIFY_IS_FALSE(last.layout.has_value());
        VERIFY_IS_FALSE(last.error.empty());
        VERIFY_IS_FALSE(store.LoadLast().has_value());
        VERIFY_IS_TRUE(ReadBytes(user / LastFile) == bytes);
    }

    struct WriteTestFolder
    {
        fs::path path;

        WriteTestFolder()
        {
            GUID id{};
            winrt::check_hresult(CoCreateGuid(&id));
            wchar_t name[39]{};
            winrt::check_bool(StringFromGUID2(id, name, static_cast<int>(std::size(name))) != 0);
            path = fs::temp_directory_path() / (std::wstring{ L"windowing-write-" } + name);
            winrt::check_bool(fs::create_directory(path));
        }

        ~WriteTestFolder()
        {
            std::error_code error;
            fs::remove_all(path, error);
            if (error) LOG_WIN32_MSG(static_cast<DWORD>(error.value()), "Unable to clean up the layout writer test folder");
        }
    };
}

class GeometryTests : public WEX::TestClass<GeometryTests>
{
public:
    TEST_CLASS(GeometryTests);

    TEST_METHOD(DiamondSitsInTheMiddleOfTheGroup)
    {
        auto guides = GroupGuides(Rect{ 100, 100, 400, 300 }, 1.0);
        VERIFY_ARE_EQUAL(size_t{ 5 }, guides.size());
        VERIFY_IS_TRUE(guides[0].side == Side::Center);
        VERIFY_IS_TRUE(guides[0].rect == (Rect{ 282, 232, 36, 36 }));
        VERIFY_IS_TRUE(guides[1].rect == (Rect{ 242, 232, 36, 36 }));

        auto hit = HitGuide(guides, 300, 250 + 40);
        VERIFY_IS_TRUE(hit.has_value());
        VERIFY_IS_TRUE(hit->side == Side::Bottom);
        VERIFY_IS_FALSE(HitGuide(guides, 100, 100).has_value());
    }

    TEST_METHOD(GuidesScaleWithTheMonitor)
    {
        auto guides = GroupGuides(Rect{ 0, 0, 1000, 1000 }, 1.5);
        VERIFY_ARE_EQUAL(54, guides[0].rect.width);
        VERIFY_ARE_EQUAL(500 + 60, guides[3].rect.x + guides[3].rect.width / 2);
    }

    TEST_METHOD(EdgeGuidesHugTheEdges)
    {
        auto guides = EdgeGuides(Rect{ 0, 0, 800, 600 }, 1.0);
        VERIFY_ARE_EQUAL(size_t{ 4 }, guides.size());
        VERIFY_IS_TRUE(guides[0].kind == GuideKind::Edge);
        VERIFY_IS_TRUE(HitGuide(guides, 26, 300)->side == Side::Left);
        VERIFY_IS_TRUE(HitGuide(guides, 400, 574)->side == Side::Bottom);
    }

    TEST_METHOD(PreviewShowsWhereTheDropLands)
    {
        Rect r{ 0, 0, 400, 200 };
        VERIFY_IS_TRUE(PreviewRect(r, Side::Left, 0.5) == (Rect{ 0, 0, 200, 200 }));
        VERIFY_IS_TRUE(PreviewRect(r, Side::Right, 0.25) == (Rect{ 300, 0, 100, 200 }));
        VERIFY_IS_TRUE(PreviewRect(r, Side::Bottom, 0.5) == (Rect{ 0, 100, 400, 100 }));
        VERIFY_IS_TRUE(PreviewRect(r, Side::Center, 0.5) == r);
    }

    TEST_METHOD(SameMonitorKeepsItsPlace)
    {
        Placement p;
        p.bounds = Rect{ 2700, 100, 800, 600 };
        p.monitor = L"\\\\.\\DISPLAY2";
        p.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        p.dpi = 144;
        bool moved = true;
        auto fit = FitToMonitors(p, TwoMonitors(), &moved);
        VERIFY_IS_FALSE(moved);
        VERIFY_IS_TRUE(fit.bounds == p.bounds);
    }

    TEST_METHOD(MissingMonitorMovesToTheNearestOne)
    {
        Placement p;
        p.bounds = Rect{ 5200, 100, 800, 600 };
        p.monitor = L"\\\\.\\DISPLAY3";
        p.monitorRect = Rect{ 5120, 0, 1920, 1080 };
        p.dpi = 96;
        bool moved = false;
        auto fit = FitToMonitors(p, TwoMonitors(), &moved);
        VERIFY_IS_TRUE(moved);
        VERIFY_IS_TRUE(fit.monitor == L"\\\\.\\DISPLAY2");
        VERIFY_ARE_EQUAL(uint32_t{ 144 }, fit.dpi);
        // Same size to the eye at the new scale, and fully on the new monitor's work area.
        VERIFY_ARE_EQUAL(1200, fit.bounds.width);
        VERIFY_ARE_EQUAL(900, fit.bounds.height);
        VERIFY_IS_TRUE(fit.bounds.x >= 2560 && fit.bounds.Right() <= 5120);
        VERIFY_IS_TRUE(fit.bounds.y >= 0 && fit.bounds.Bottom() <= 1392);
    }

    TEST_METHOD(OffscreenWindowIsPulledBack)
    {
        Placement p;
        p.bounds = Rect{ 2300, 1300, 800, 600 };
        p.monitor = L"\\\\.\\DISPLAY1";
        p.monitorRect = Rect{ 0, 0, 2560, 1440 };
        auto fit = FitToMonitors(p, TwoMonitors());
        VERIFY_ARE_EQUAL(2560 - 800, fit.bounds.x);
        VERIFY_ARE_EQUAL(1392 - 600, fit.bounds.y);
    }

    TEST_METHOD(TooBigShrinksToFit)
    {
        Placement p;
        p.bounds = Rect{ 0, 0, 4000, 3000 };
        p.monitor = L"\\\\.\\DISPLAY1";
        p.monitorRect = Rect{ 0, 0, 2560, 1440 };
        auto fit = FitToMonitors(p, TwoMonitors());
        VERIFY_ARE_EQUAL(2560, fit.bounds.width);
        VERIFY_ARE_EQUAL(1392, fit.bounds.height);
    }

    TEST_METHOD(ARememberedFloatComesBackWhereItWas)
    {
        Placement remembered;
        remembered.bounds = Rect{ 2700, 100, 800, 600 };
        remembered.monitor = L"\\\\.\\DISPLAY2";
        remembered.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        remembered.dpi = 144;
        remembered.maximized = true;
        Placement start;
        start.bounds = Rect{ 300, 300, 520, 380 };
        start.monitor = L"\\\\.\\DISPLAY1";
        start.monitorRect = Rect{ 0, 0, 2560, 1440 };

        auto const placed = FloatPlacement(FloatSources{ remembered, 1000, 680 }, start, TwoMonitors());
        VERIFY_IS_TRUE(placed.bounds == remembered.bounds);
        VERIFY_IS_TRUE(placed.monitor == L"\\\\.\\DISPLAY2");
        VERIFY_ARE_EQUAL(uint32_t{ 144 }, placed.dpi);
        VERIFY_IS_FALSE(placed.maximized);

        // Off the edge of its monitor now: pulled back on, still on that monitor.
        remembered.bounds = Rect{ 4800, 1200, 800, 600 };
        auto const pulled = FloatPlacement(FloatSources{ remembered }, start, TwoMonitors());
        VERIFY_IS_TRUE(pulled.bounds == (Rect{ 5120 - 800, 1392 - 600, 800, 600 }));
        VERIFY_IS_TRUE(pulled.monitor == L"\\\\.\\DISPLAY2");
    }

    TEST_METHOD(ARememberedFloatOnAMissingMonitorKeepsOnlyItsSize)
    {
        Placement remembered;
        remembered.bounds = Rect{ 5200, 100, 800, 600 };
        remembered.monitor = L"\\\\.\\DISPLAY3";
        remembered.monitorRect = Rect{ 5120, 0, 1920, 1080 };
        remembered.dpi = 96;
        Placement start;
        start.bounds = Rect{ 2700, 200, 520, 380 };
        start.monitor = L"\\\\.\\DISPLAY2";
        start.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        start.dpi = 144;

        // The same size to the eye at the new monitor's scale, where the pane is, not centered.
        auto const placed = FloatPlacement(FloatSources{ remembered, 1000, 680 }, start, TwoMonitors());
        VERIFY_IS_TRUE(placed.bounds == (Rect{ 2700, 200, 1200, 900 }));
        VERIFY_IS_TRUE(placed.monitor == L"\\\\.\\DISPLAY2");
        VERIFY_IS_FALSE(placed.maximized);
    }

    TEST_METHOD(ATornOffFloatTakesOnlyTheRememberedSize)
    {
        Placement remembered;
        remembered.bounds = Rect{ 100, 100, 800, 600 };
        remembered.monitor = L"\\\\.\\DISPLAY1";
        remembered.monitorRect = Rect{ 0, 0, 2560, 1440 };
        Placement start;
        start.bounds = Rect{ 4900, 1300, 520, 380 };
        start.monitor = L"\\\\.\\DISPLAY2";
        start.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        start.dpi = 144;

        // It stays under the pointer even past the screen's edge, at the size to the eye.
        auto const torn = FloatPlacement(FloatSources{ remembered }, start, TwoMonitors(), true);
        VERIFY_IS_TRUE(torn.bounds == (Rect{ 4900, 1300, 1200, 900 }));

        // Too big for the screen: smaller, but still under the pointer.
        remembered.bounds = Rect{ 0, 0, 2000, 1200 };
        auto const shrunk = FloatPlacement(FloatSources{ remembered }, start, TwoMonitors(), true);
        VERIFY_IS_TRUE(shrunk.bounds == (Rect{ 4900, 1300, 2560, 1392 }));
    }

    TEST_METHOD(ARecommendedSizeIsUsedUntilThePaneHasFloated)
    {
        Placement start;
        start.bounds = Rect{ 2600, 100, 300, 900 };
        start.monitor = L"\\\\.\\DISPLAY2";
        start.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        start.dpi = 144;

        auto const placed = FloatPlacement(FloatSources{ std::nullopt, 1000, 680 }, start, TwoMonitors());
        VERIFY_IS_TRUE(placed.bounds == (Rect{ 2600, 100, 1500, 1020 }));
        VERIFY_IS_FALSE(placed.maximized);

        // A remembered window with no size isn't a memory.
        Placement empty;
        empty.monitor = L"\\\\.\\DISPLAY1";
        VERIFY_IS_TRUE(FloatPlacement(FloatSources{ empty, 1000, 680 }, start, TwoMonitors()).bounds == placed.bounds);
    }

    TEST_METHOD(NothingToGoOnKeepsTheStart)
    {
        Placement start;
        start.bounds = Rect{ 5000, 1300, 300, 900 };
        start.monitor = L"\\\\.\\DISPLAY2";
        start.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        start.dpi = 144;

        for (auto const& sources : { FloatSources{}, FloatSources{ std::nullopt, 0, 680 }, FloatSources{ std::nullopt, 1000, 0 } })
        {
            VERIFY_IS_TRUE(FloatPlacement(sources, start, TwoMonitors()) == start);
            VERIFY_IS_TRUE(FloatPlacement(sources, start, TwoMonitors(), true) == start);
        }
    }

    TEST_METHOD(AFirstFloatFitsTheContentThenTheSizeAskedForThenTheDockedSize)
    {
        using WindowSize = std::pair<int32_t, int32_t>;
        FloatChrome const chrome{ 32, 4, 16, 8, 800, 560 };

        // A toolbar's content on one row: the gap on each side, the title bar and the frame added,
        // rounded up. It comes before a window size and a docked size.
        FloatRequest toolbar;
        toolbar.contentWidth = 1503.5;
        toolbar.contentHeight = 52;
        toolbar.width = 1000;
        toolbar.height = 680;
        toolbar.dockedWidth = 1900;
        toolbar.dockedHeight = 60;
        VERIFY_IS_TRUE(RecommendedFloatSize(toolbar, chrome) == (WindowSize{ 1528, 100 }));

        // The window size asked for comes before the docked size.
        FloatRequest settings;
        settings.width = 1000;
        settings.height = 680;
        settings.dockedWidth = 300;
        settings.dockedHeight = 200;
        VERIFY_IS_TRUE(RecommendedFloatSize(settings, chrome) == (WindowSize{ 1000, 680 }));

        // Arrangement: its docked group with the frame around it, never smaller than the least size.
        FloatRequest arrangement;
        arrangement.dockedWidth = 1200.2;
        arrangement.dockedHeight = 420;
        VERIFY_IS_TRUE(RecommendedFloatSize(arrangement, chrome) == (WindowSize{ 1217, 560 }));
        arrangement.dockedWidth = 500;
        arrangement.dockedHeight = 900;
        VERIFY_IS_TRUE(RecommendedFloatSize(arrangement, chrome) == (WindowSize{ 800, 908 }));

        // A content size that isn't a positive number falls through to the next size.
        FloatRequest bad;
        bad.contentWidth = std::numeric_limits<double>::quiet_NaN();
        bad.contentHeight = 52;
        bad.dockedWidth = 1200;
        bad.dockedHeight = 600;
        VERIFY_IS_TRUE(RecommendedFloatSize(bad, chrome) == (WindowSize{ 1216, 608 }));
        bad.contentWidth = -1;
        VERIFY_IS_TRUE(RecommendedFloatSize(bad, chrome) == (WindowSize{ 1216, 608 }));

        // Nothing usable (a collapsed Arrangement has no docked size): 0 by 0, so the start is kept.
        FloatRequest half;
        half.width = 1000;
        half.dockedHeight = 400;
        for (auto const& none : { FloatRequest{}, half })
        {
            VERIFY_IS_TRUE(RecommendedFloatSize(none, chrome) == (WindowSize{ 0, 0 }));
        }

        // Far bigger than any screen stays a whole number of pixels; FloatPlacement fits it on one.
        FloatRequest huge;
        huge.contentWidth = 1e12;
        huge.contentHeight = 52;
        VERIFY_IS_TRUE(RecommendedFloatSize(huge, chrome) == (WindowSize{ 32767, 100 }));
    }

    TEST_METHOD(ARememberedFloatStillBeatsTheFirstFloatSize)
    {
        Placement start;
        start.bounds = Rect{ 2600, 100, 1200, 840 };
        start.monitor = L"\\\\.\\DISPLAY2";
        start.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        start.dpi = 144;
        FloatRequest toolbar;
        toolbar.contentWidth = 1503.5;
        toolbar.contentHeight = 52;
        auto const [width, height] = RecommendedFloatSize(toolbar, FloatChrome{ 32, 4, 16, 8, 800, 560 });

        // Not floated yet: long and narrow, the same size to the eye on a 150% monitor.
        auto const first = FloatPlacement(FloatSources{ std::nullopt, width, height }, start, TwoMonitors());
        VERIFY_IS_TRUE(first.bounds == (Rect{ 2600, 100, 2292, 150 }));

        // Floated before: back where it was, at that size.
        Placement remembered = first;
        remembered.bounds = Rect{ 2700, 900, 1800, 300 };
        auto const again = FloatPlacement(FloatSources{ remembered, width, height }, start, TwoMonitors());
        VERIFY_IS_TRUE(again.bounds == remembered.bounds);

        // A tear-off keeps the long, narrow shape under the pointer.
        auto const torn = FloatPlacement(FloatSources{ std::nullopt, width, height }, start, TwoMonitors(), true);
        VERIFY_IS_TRUE(torn.bounds == (Rect{ 2600, 100, 2292, 150 }));
    }

    TEST_METHOD(AResetWindowIsCenteredOnThePrimaryMonitor)
    {
        auto const main = ResetPlacement(TwoMonitors(), 1440, 900);
        VERIFY_IS_TRUE(main.bounds == (Rect{ 560, 246, 1440, 900 }));
        VERIFY_IS_TRUE(main.monitor == L"\\\\.\\DISPLAY1");
        VERIFY_IS_TRUE(main.monitorRect == (Rect{ 0, 0, 2560, 1440 }));
        VERIFY_ARE_EQUAL(96u, main.dpi);
        VERIFY_IS_FALSE(main.maximized);

        // The primary monitor wins wherever it is in the list, and its scale applies: 800 by 560
        // is 1200 by 840 at 150%.
        auto monitors = TwoMonitors();
        monitors[0].primary = false;
        monitors[1].primary = true;
        auto const scaled = ResetPlacement(monitors, 800, 560);
        VERIFY_IS_TRUE(scaled.bounds == (Rect{ 3240, 276, 1200, 840 }));
        VERIFY_IS_TRUE(scaled.monitor == L"\\\\.\\DISPLAY2");
        VERIFY_ARE_EQUAL(144u, scaled.dpi);

        // No primary monitor: the first. No monitors at all: a 1920 by 1080 screen.
        monitors[1].primary = false;
        VERIFY_IS_TRUE(ResetPlacement(monitors, 800, 560).monitor == L"\\\\.\\DISPLAY1");
        auto const none = ResetPlacement({}, 800, 560);
        VERIFY_IS_TRUE(none.bounds == (Rect{ 560, 260, 800, 560 }));
        VERIFY_ARE_EQUAL(96u, none.dpi);

        // A monitor that reports no work area uses its whole rectangle.
        std::vector<MonitorInfo> bare{ MonitorInfo{ L"\\\\.\\DISPLAY9", Rect{ 0, 0, 1024, 768 }, Rect{}, 0, true } };
        auto const onBare = ResetPlacement(bare, 800, 560);
        VERIFY_IS_TRUE(onBare.bounds == (Rect{ 112, 104, 800, 560 }));
        VERIFY_ARE_EQUAL(96u, onBare.dpi);
    }

    TEST_METHOD(AResetWindowFitsWhollyInsideTheWorkArea)
    {
        // Too big: the whole work area. Too small: no smaller than FitToMonitors makes a window.
        VERIFY_IS_TRUE(ResetPlacement(TwoMonitors(), 4000, 3000).bounds == (Rect{ 0, 0, 2560, 1392 }));
        VERIFY_IS_TRUE(ResetPlacement(TwoMonitors(), 10, 10).bounds == (Rect{ 1180, 636, 200, 120 }));
        VERIFY_IS_TRUE(ResetPlacement(TwoMonitors(), 0, -5).bounds == (Rect{ 1180, 636, 200, 120 }));

        // Windows reset together step down and to the right, so each title bar shows.
        VERIFY_IS_TRUE(ResetPlacement(TwoMonitors(), 800, 560, 2, 32).bounds == (Rect{ 944, 480, 800, 560 }));
        auto monitors = TwoMonitors();
        monitors[0].primary = false;
        monitors[1].primary = true;
        VERIFY_IS_TRUE(ResetPlacement(monitors, 800, 560, 2, 32).bounds == (Rect{ 3336, 372, 1200, 840 }));
        VERIFY_IS_TRUE(ResetPlacement(TwoMonitors(), 800, 560, -3, 32) == ResetPlacement(TwoMonitors(), 800, 560));

        // A step that would run off the work area stops at its edge.
        auto const atEdge = ResetPlacement(TwoMonitors(), 2000, 1300, 9, 32);
        VERIFY_IS_TRUE(atEdge.bounds == (Rect{ 560, 92, 2000, 1300 }));

        for (int cascade = 0; cascade < 40; ++cascade)
        {
            auto const placed = ResetPlacement(TwoMonitors(), 1700, 1100, cascade, 48);
            VERIFY_IS_TRUE(placed.bounds.x >= 0 && placed.bounds.Right() <= 2560);
            VERIFY_IS_TRUE(placed.bounds.y >= 0 && placed.bounds.Bottom() <= 1392);
            VERIFY_IS_FALSE(placed.maximized);
        }
    }
};

class LayoutFileTests : public WEX::TestClass<LayoutFileTests>
{
public:
    TEST_CLASS(LayoutFileTests);

    TEST_METHOD(OverlappingWritesOwnSeparateTemporaryFiles)
    {
        WriteTestFolder folder;
        auto path = folder.path / L"layout.json";
        auto oldTemp = folder.path / L"layout.json.tmp";
        VERIFY_IS_TRUE(WriteUtf8File(oldTemp, L"unrelated temporary file"));
        wil::unique_hfile reserved{ CreateFileW(oldTemp.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };
        VERIFY_IS_TRUE(static_cast<bool>(reserved));

        std::array<std::wstring, 2> content{ std::wstring(256 * 1024, L'A'), std::wstring(256 * 1024, L'B') };
        std::array<bool, 2> saved{};
        std::barrier ready(2);
        std::jthread first([&] { ready.arrive_and_wait(); saved[0] = WriteUtf8File(path, content[0]); });
        ready.arrive_and_wait();
        saved[1] = WriteUtf8File(path, content[1]);
        first.join();
        VERIFY_IS_TRUE(saved[0] && saved[1]);
        auto final = ReadUtf8File(path);
        VERIFY_IS_TRUE(final.has_value() && (*final == content[0] || *final == content[1]));
        reserved.reset();
        VERIFY_IS_TRUE(ReadUtf8File(oldTemp) == std::optional<std::wstring>{ L"unrelated temporary file" });
        VERIFY_ARE_EQUAL(size_t{ 2 }, static_cast<size_t>(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator{})));
    }

    TEST_METHOD(FailedReplacementKeepsTheDestinationAndRemovesItsOwnTemp)
    {
        WriteTestFolder folder;
        auto path = folder.path / L"layout.json";
        VERIFY_IS_TRUE(WriteUtf8File(path, L"original"));
        wil::unique_hfile locked{ CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };
        VERIFY_IS_TRUE(static_cast<bool>(locked));
        VERIFY_IS_FALSE(WriteUtf8File(path, L"replacement"));
        locked.reset();
        VERIFY_IS_TRUE(ReadUtf8File(path) == std::optional<std::wstring>{ L"original" });
        VERIFY_ARE_EQUAL(size_t{ 1 }, static_cast<size_t>(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator{})));
    }

    TEST_METHOD(UnpairedSurrogatesAndEmptyTextKeepTheirSavedForm)
    {
        WriteTestFolder folder;
        auto path = folder.path / L"layout.json";
        VERIFY_IS_TRUE(WriteUtf8File(path, L"Piano \u00E9"));
        VERIFY_IS_TRUE(ReadUtf8File(path) == std::optional<std::wstring>{ L"Piano \u00E9" });
        VERIFY_IS_TRUE(WriteUtf8File(path, std::wstring(1, L'\xD800')));
        VERIFY_IS_TRUE(ReadUtf8File(path) == std::optional<std::wstring>{ L"\uFFFD" });
        VERIFY_IS_TRUE(WriteUtf8File(path, L""));
        VERIFY_IS_TRUE(ReadUtf8File(path) == std::optional<std::wstring>{ L"" });
        VERIFY_ARE_EQUAL(size_t{ 1 }, static_cast<size_t>(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator{})));
    }

    TEST_METHOD(RoundTripKeepsEverything)
    {
        auto layout = Sample();
        layout.Fill(L"tracks");
        auto json = ToJson(layout, 2);
        int order = 0;
        std::wstring error;
        auto back = FromJson(json, &error, &order);
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_ARE_EQUAL(2, order);
        VERIFY_IS_TRUE(back->IsTidy());
        VERIFY_IS_TRUE(ToJson(*back, 2) == json);
        VERIFY_IS_TRUE(back->name == L"Tracking");
        VERIFY_ARE_EQUAL(size_t{ 2 }, back->Windows().size());
        VERIFY_IS_TRUE(back->Windows()[1]->pinned);
        VERIFY_IS_TRUE(back->Windows()[1]->name == L"Editing");
        VERIFY_ARE_EQUAL(uint32_t{ 144 }, back->Windows()[1]->placement.dpi);
        VERIFY_IS_TRUE(back->MainWindow()->filled == L"tracks");
        VERIFY_IS_TRUE(*back->FindNode(back->Find(L"assets")->group)->ActivePane() == L"assets");
        VERIFY_ARE_EQUAL(size_t{ 1 }, back->outside.size());
        VERIFY_IS_TRUE(back->outside[0] == layout.outside[0]);
    }

    TEST_METHOD(ScreenColorUsesTheClickedPixelLeftAndAboveThePrimaryMonitor)
    {
        wil::unique_hdc dc{ CreateCompatibleDC(nullptr) };
        VERIFY_IS_TRUE(static_cast<bool>(dc));
        BITMAPINFO info{};
        info.bmiHeader = { sizeof(BITMAPINFOHEADER), 2, -1, 1, 32, BI_RGB };
        void* bits{};
        wil::unique_hbitmap bitmap{ CreateDIBSection(dc.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0) };
        VERIFY_IS_TRUE(static_cast<bool>(bitmap));
        auto previous = SelectObject(dc.get(), bitmap.get());
        auto deselect = wil::scope_exit([&] { SelectObject(dc.get(), previous); });
        auto pixels = static_cast<uint32_t*>(bits);
        pixels[0] = 0x00123456;
        pixels[1] = 0x00F3C280;
        VERIFY_IS_TRUE(SetViewportOrgEx(dc.get(), 1600, 900, nullptr) != FALSE);
        VERIFY_IS_TRUE(screencolor::detail::ReadPixel(dc.get(), static_cast<DWORD>(MAKELONG(-1599, -900))) == 0xFFF3C280u);
        VERIFY_IS_FALSE(screencolor::detail::ReadPixel(dc.get(), static_cast<DWORD>(MAKELONG(-1601, -900))).has_value());
    }

    TEST_METHOD(ScreenColorSelectionRequiresAnUncanceledClick)
    {
        screencolor::detail::ScreenPickGesture pick;
        pick.Start();
        VERIFY_IS_FALSE(pick.Release());
        pick.Press();
        pick.Cancel();
        VERIFY_IS_FALSE(pick.Release());
        pick.Start();
        pick.Press();
        VERIFY_IS_TRUE(pick.Release());
        VERIFY_IS_FALSE(pick.Release());
    }

    TEST_METHOD(SingleFloatingTabFillFollowsTheWindowNotItsBounds)
    {
        Layout layout;
        layout.SetMainRoot(Layout::MakeGroup({ L"tracks" }));
        auto id = layout.AddFloatingWindow(Layout::MakeGroup({ L"stage" }), {});
        auto host = layout.Window(id);
        VERIFY_IS_TRUE(layout.FilledPane(*host, false).empty());
        VERIFY_IS_TRUE(layout.FilledPane(*layout.MainWindow(), true).empty());
        VERIFY_IS_TRUE(layout.FilledPane(*host, true) == L"stage");
        VERIFY_IS_TRUE(layout.Dock(L"tracks", host->root->id, Side::Right));
        VERIFY_IS_TRUE(layout.FilledPane(*host, true).empty());
        VERIFY_IS_TRUE(layout.Close(L"tracks"));
        VERIFY_IS_TRUE(layout.FilledPane(*host, true) == L"stage");
        VERIFY_IS_TRUE(layout.Unfill(id, true));

        auto loaded = FromJson(ToJson(layout));
        VERIFY_IS_TRUE(loaded.has_value());
        id = loaded->Find(L"stage")->window;
        VERIFY_IS_TRUE(loaded->FilledPane(*loaded->Window(id), true).empty());
        VERIFY_IS_TRUE(loaded->CloseWindow(id));
        auto reopened = FromJson(ToJson(*loaded));
        VERIFY_IS_TRUE(reopened.has_value());
        VERIFY_IS_TRUE(reopened->Open(L"stage"));
        host = reopened->Window(reopened->Find(L"stage")->window);
        VERIFY_IS_TRUE(reopened->FilledPane(*host, true).empty());
        VERIFY_IS_TRUE(reopened->Open(L"tracks"));
        VERIFY_IS_TRUE(reopened->Dock(L"stage", reopened->Find(L"tracks")->group, Side::Center));
        id = reopened->Float(L"stage", {});
        host = reopened->Window(id);
        VERIFY_IS_TRUE(host != nullptr && reopened->FilledPane(*host, true).empty());
        VERIFY_IS_TRUE(reopened->Fill(L"stage", true));
        VERIFY_IS_TRUE(reopened->FilledPane(*host, true) == L"stage");
        VERIFY_IS_TRUE(reopened->AddTab(L"mixer", host->root->id));
        VERIFY_IS_TRUE(reopened->FilledPane(*host, true).empty());
        VERIFY_IS_FALSE(host->placement.maximized);
    }

    TEST_METHOD(RoundTripKeepsCollapsedGroups)
    {
        auto layout = Sample();
        NodeId bottom = layout.Find(L"editor")->group;
        VERIFY_IS_TRUE(layout.Collapse(bottom, Side::Bottom));
        VERIFY_IS_TRUE(layout.SetCollapsedSize(bottom, 320));
        auto json = ToJson(layout);
        std::wstring error;
        auto back = FromJson(json, &error);
        VERIFY_IS_TRUE(back.has_value());
        VERIFY_IS_TRUE(back->IsTidy());
        VERIFY_IS_TRUE(ToJson(*back) == json);

        auto place = back->Find(L"assets");
        VERIFY_IS_TRUE(place->collapsed);
        auto c = back->Collapsed(place->group);
        VERIFY_ARE_EQUAL(static_cast<int>(Side::Bottom), static_cast<int>(c->edge));
        VERIFY_ARE_EQUAL(320.0, c->size);
        VERIFY_IS_TRUE(*c->group->ActivePane() == L"assets");

        // It docks back below Tracks, where it was.
        VERIFY_IS_TRUE(back->Expand(place->group));
        VERIFY_IS_TRUE(back->IsTidy());
        auto column = back->MainWindow()->root->children[1].get();
        VERIFY_IS_TRUE(column->orientation == Orientation::Vertical);
        VERIFY_ARE_EQUAL(back->Find(L"assets")->group, column->children[1]->id);

        VERIFY_IS_FALSE(FromJson(LR"({"format": 1, "windows": [{"main": true, "collapsed": [{"tabs": ["navigator"], "edge": "middle"}]}]})", &error).has_value());
    }

    TEST_METHOD(BadFilesAreRefusedWithAReason)
    {
        std::wstring error;
        VERIFY_IS_FALSE(FromJson(L"not json", &error).has_value());
        VERIFY_IS_FALSE(error.empty());
        VERIFY_IS_FALSE(FromJson(LR"({"format": 99, "windows": []})", &error).has_value());
        VERIFY_IS_FALSE(FromJson(LR"({"format": 1, "windows": [{"main": true, "root": {"split": "sideways", "children": []}}]})", &error).has_value());
        VERIFY_IS_FALSE(FromJson(LR"({"format": 1, "windows": [{"main": true, "root": {"tabs": [""]}}]})", &error).has_value());
    }

    TEST_METHOD(WrongTypedValuesAreRefusedWithAReason)
    {
        auto refused = [](_In_ std::wstring_view json)
        {
            std::wstring error;
            int order = 0;
            VERIFY_IS_FALSE(FromJson(json, &error, &order).has_value());
            VERIFY_IS_FALSE(error.empty());
        };

        refused(LR"({"format": "1", "windows": []})");
        refused(LR"({"format": 1, "name": 5, "windows": []})");
        refused(LR"({"format": 1, "order": "first", "windows": []})");
        refused(LR"({"format": 1, "windows": "none"})");
        refused(LR"({"format": 1, "windows": [{"main": "yes"}]})");
        refused(LR"({"format": 1, "windows": [{"main": true, "root": {"tabs": ["tracks"], "active": "0"}}]})");
        refused(LR"({"format": 1, "windows": [{"main": true, "placement": {"x": "left"}, "root": {"tabs": ["tracks"]}}]})");
        refused(LR"({"format": 1, "windows": [{"main": true, "root": {"tabs": ["tracks"]}, "collapsed": [{"tabs": ["mixer"], "edge": "left", "size": "big"}]}]})");
        refused(LR"({"format": 1, "windows": [{"main": true, "root": {"tabs": ["tracks"]}}], "outside": [{"id": 7}]})");
    }

    TEST_METHOD(OutOfRangeNumbersTakeTheNearestLimit)
    {
        int order = 0;
        auto layout = FromJson(LR"({"format": 1, "order": 1e300, "windows": [{"main": true, "placement": {"x": 1e300, "y": -1e300, "width": 1600.9, "height": 1000}, "root": {"tabs": ["tracks", "mixer"], "active": 1e300}}]})", nullptr, &order);
        VERIFY_IS_TRUE(layout.has_value());
        VERIFY_ARE_EQUAL((std::numeric_limits<int>::max)(), order);
        auto const& bounds = layout->MainWindow()->placement.bounds;
        VERIFY_ARE_EQUAL((std::numeric_limits<int32_t>::max)(), bounds.x);
        VERIFY_ARE_EQUAL((std::numeric_limits<int32_t>::min)(), bounds.y);
        VERIFY_ARE_EQUAL(int32_t{ 1600 }, bounds.width);
        VERIFY_IS_TRUE(*layout->FindNode(layout->Find(L"mixer")->group)->ActivePane() == L"mixer");

        VERIFY_IS_TRUE(FromJson(LR"({"format": 1, "order": -1e300, "windows": [{"main": true, "root": {"tabs": ["tracks"]}}]})", nullptr, &order).has_value());
        VERIFY_ARE_EQUAL((std::numeric_limits<int>::min)(), order);

        // Numbers in range read as before: truncated toward zero.
        VERIFY_IS_TRUE(FromJson(LR"({"format": 1.9, "order": 3.7, "windows": [{"main": true, "root": {"tabs": ["tracks"]}}]})", nullptr, &order).has_value());
        VERIFY_ARE_EQUAL(3, order);
        VERIFY_IS_FALSE(FromJson(LR"({"format": 1e300, "windows": [{"main": true, "root": {"tabs": ["tracks"]}}]})").has_value());
        VERIFY_IS_FALSE(FromJson(LR"({"format": -1e300, "windows": [{"main": true, "root": {"tabs": ["tracks"]}}]})").has_value());
    }

    TEST_METHOD(ClosedSingletonRestoresItsFloatingHost)
    {
        for (auto saveAndLoad : { false, true })
        {
            Layout layout;
            layout.SetMainRoot(Layout::MakeGroup({ L"tracks" }));
            auto const placement = Sample().Windows()[1]->placement;
            auto const window = layout.AddFloatingWindow(Layout::MakeGroup({ L"stage" }), placement, L"Stage");
            layout.SetPinned(window, true);
            VERIFY_IS_TRUE(layout.Close(L"stage"));
            VERIFY_ARE_EQUAL(size_t{ 1 }, layout.Windows().size());
            if (saveAndLoad)
            {
                auto const json = ToJson(layout);
                auto restored = FromJson(json);
                VERIFY_IS_TRUE(restored.has_value());
                VERIFY_IS_TRUE(ToJson(*restored) == json);
                layout = std::move(*restored);
            }
            auto const unrelated = layout.AddFloatingWindow(Layout::MakeGroup({ L"mixer" }), {});
            bool usedFallback = false;
            VERIFY_IS_TRUE(layout.Open(L"stage", [&](Layout&, PaneId const&) { usedFallback = true; return false; }));
            VERIFY_IS_FALSE(usedFallback);
            auto const reopened = layout.Window(layout.Find(L"stage")->window);
            VERIFY_IS_FALSE(reopened->isMain);
            VERIFY_IS_TRUE(reopened->id != unrelated);
            VERIFY_IS_TRUE(reopened->placement == placement);
            VERIFY_IS_TRUE(reopened->name == L"Stage");
            VERIFY_IS_TRUE(reopened->pinned);
            VERIFY_IS_TRUE(layout.IsTidy());
        }
    }

    TEST_METHOD(ClosedPeersShareTheirLatestFloatingHost)
    {
        Layout layout;
        layout.SetMainRoot(Layout::MakeGroup({ L"tracks" }));
        auto const window = layout.AddFloatingWindow(Layout::MakeGroup({ L"a", L"b", L"c" }), {});
        VERIFY_IS_TRUE(layout.Close(L"a"));
        auto const placement = Sample().Windows()[1]->placement;
        layout.SetPlacement(window, placement);
        layout.SetName(window, L"Updated");
        layout.SetPinned(window, true);
        VERIFY_IS_TRUE(layout.CloseWindow(window));
        auto restored = FromJson(ToJson(layout));
        VERIFY_IS_TRUE(restored.has_value());
        auto const unrelated = restored->AddFloatingWindow(Layout::MakeGroup({ L"other" }), {});
        VERIFY_IS_TRUE(restored->Open(L"a"));
        VERIFY_IS_TRUE(restored->Open(L"c"));
        VERIFY_IS_TRUE(restored->Open(L"b"));
        auto const reopened = restored->Find(L"a")->window;
        VERIFY_IS_TRUE(reopened != unrelated);
        VERIFY_ARE_EQUAL(reopened, restored->Find(L"b")->window);
        VERIFY_ARE_EQUAL(reopened, restored->Find(L"c")->window);
        VERIFY_IS_TRUE(restored->Window(reopened)->placement == placement);
        VERIFY_IS_TRUE(restored->Window(reopened)->name == L"Updated");
        VERIFY_IS_TRUE(restored->Window(reopened)->pinned);
        VERIFY_IS_TRUE(restored->IsTidy());
    }

    TEST_METHOD(ReopeningBesideALiveNeighborDoesNotMoveTheHost)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(layout.Close(L"navigator"));
        auto const window = layout.Find(L"messages")->window;
        Placement moved{ Rect{ 100, 100, 700, 500 }, L"\\\\.\\DISPLAY1", Rect{ 0, 0, 2560, 1440 }, 96, false };
        layout.SetPlacement(window, moved);
        layout.SetName(window, L"Changed");
        layout.SetPinned(window, false);
        VERIFY_IS_TRUE(layout.Close(L"outline"));
        auto restored = FromJson(ToJson(layout));
        VERIFY_IS_TRUE(restored.has_value());
        VERIFY_IS_TRUE(restored->Open(L"navigator"));
        VERIFY_IS_TRUE(restored->Open(L"outline"));
        VERIFY_ARE_EQUAL(restored->Find(L"messages")->group, restored->Find(L"navigator")->group);
        VERIFY_ARE_EQUAL(restored->Find(L"browser")->group, restored->Find(L"outline")->group);
        auto const host = restored->Window(restored->Find(L"navigator")->window);
        VERIFY_IS_TRUE(host->placement == moved);
        VERIFY_IS_TRUE(host->name == L"Changed");
        VERIFY_IS_FALSE(host->pinned);
    }

    TEST_METHOD(ReopenedPlacementFitsAChangedMonitorSet)
    {
        auto layout = Sample();
        auto const window = layout.Find(L"navigator")->window;
        VERIFY_IS_TRUE(layout.CloseWindow(window));
        auto restored = FromJson(ToJson(layout));
        VERIFY_IS_TRUE(restored.has_value());
        VERIFY_IS_TRUE(restored->Open(L"navigator"));
        auto monitors = TwoMonitors();
        monitors.resize(1);
        auto const fitted = FitToMonitors(restored->Window(restored->Find(L"navigator")->window)->placement, monitors);
        VERIFY_IS_TRUE(fitted.monitor == monitors[0].name);
        VERIFY_ARE_EQUAL(uint32_t{ 96 }, fitted.dpi);
        VERIFY_ARE_EQUAL(800, fitted.bounds.width);
        VERIFY_IS_TRUE(fitted.bounds.x >= 0 && fitted.bounds.Right() <= 2560);
    }

    TEST_METHOD(OldLayoutsAndUnknownClosedPanesKeepTheirFallback)
    {
        auto layout = FromJson(LR"({"format":1,"windows":[{"main":true,"root":{"tabs":["tracks"]}}]})");
        VERIFY_IS_TRUE(layout.has_value());
        VERIFY_IS_TRUE(layout->Open(L"stage"));
        VERIFY_ARE_EQUAL(layout->MainWindow()->id, layout->Find(L"stage")->window);
        auto const window = layout->Float(L"stage", Sample().Windows()[1]->placement);
        VERIFY_IS_TRUE(layout->CloseWindow(window));
        layout->Reconcile({ L"tracks" });
        VERIFY_IS_TRUE(layout->closedHints.empty());
        VERIFY_IS_TRUE(layout->Open(L"stage"));
        VERIFY_ARE_EQUAL(layout->MainWindow()->id, layout->Find(L"stage")->window);
    }

    TEST_METHOD(InvalidClosedPaneHintsAreRefused)
    {
        for (auto const json : {
            LR"({"format":1,"closed":false})",
            LR"({"format":1,"closed":[{"pane":"","window":0}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":-1}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":0.5}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1e30}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1,"side":"nowhere"}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1,"floating":false}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1,"floating":{"placement":{"width":1e30}}}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1,"floating":{"placement":{},"pinned":"yes"}}]})",
            LR"({"format":1,"closed":[{"pane":"stage","window":1},{"pane":"stage","window":1}]})" })
        {
            std::wstring error;
            VERIFY_IS_FALSE(FromJson(json, &error).has_value());
            VERIFY_IS_FALSE(error.empty());
        }
    }

    TEST_METHOD(WhereEachPaneLastFloatedRoundTrips)
    {
        auto layout = Sample();
        VERIFY_IS_TRUE(ToJson(layout).find(L"lastFloating") == std::wstring::npos);

        Placement where;
        where.bounds = Rect{ 2700, 100, 800, 600 };
        where.monitor = L"\\\\.\\DISPLAY2";
        where.monitorRect = Rect{ 2560, 0, 2560, 1440 };
        where.dpi = 144;
        where.maximized = true;
        Placement other;
        other.bounds = Rect{ -1800, 40, 640, 480 };
        layout.lastFloating[L"tracks"] = where;
        layout.lastFloating[L"meter"] = other;

        auto const json = ToJson(layout);
        std::wstring error;
        auto back = FromJson(json, &error);
        VERIFY_IS_TRUE(back.has_value(), error.c_str());
        VERIFY_IS_TRUE(back->lastFloating == layout.lastFloating);
        VERIFY_IS_TRUE(ToJson(*back) == json);

        // A file from before has none, and still loads.
        auto old = FromJson(LR"({"format":1,"windows":[{"main":true,"root":{"tabs":["tracks"]}}]})");
        VERIFY_IS_TRUE(old.has_value());
        VERIFY_IS_TRUE(old->lastFloating.empty());
    }

    TEST_METHOD(InvalidLastFloatingWindowsAreRefused)
    {
        auto const valid = FromJson(LR"({"format":1,"lastFloating":[{"pane":"stage","placement":{"width":800,"height":600}}]})");
        VERIFY_IS_TRUE(valid.has_value());
        VERIFY_ARE_EQUAL(size_t{ 1 }, valid->lastFloating.size());
        VERIFY_ARE_EQUAL(800, valid->lastFloating.at(L"stage").bounds.width);

        for (auto const json : {
            LR"({"format":1,"lastFloating":false})",
            LR"({"format":1,"lastFloating":[5]})",
            LR"({"format":1,"lastFloating":[{"placement":{}}]})",
            LR"({"format":1,"lastFloating":[{"pane":"","placement":{}}]})",
            LR"({"format":1,"lastFloating":[{"pane":5,"placement":{}}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage"}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage","placement":false}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage","placement":{"width":1e30}}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage","placement":{"x":0.5}}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage","placement":{"maximized":"no"}}]})",
            LR"({"format":1,"lastFloating":[{"pane":"stage","placement":{}},{"pane":"stage","placement":{}}]})" })
        {
            std::wstring error;
            VERIFY_IS_FALSE(FromJson(json, &error).has_value());
            VERIFY_IS_FALSE(error.empty());
        }
    }

    TEST_METHOD(OddFilesAreTidiedUp)
    {
        // A split with one child, a pane named twice, a zero weight, and an empty floating window.
        auto layout = FromJson(LR"({"format": 1, "windows": [
            {"main": true, "root": {"split": "horizontal", "weights": [0, 1], "children": [
                {"split": "horizontal", "children": [{"tabs": ["a", "b"]}]},
                {"tabs": ["c", "a"], "active": 7}]}},
            {"main": false}]})");
        VERIFY_IS_TRUE(layout.has_value());
        VERIFY_IS_TRUE(layout->IsTidy());
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout->Windows().size());
        VERIFY_ARE_EQUAL(size_t{ 3 }, layout->AllPanes().size());
    }

    TEST_METHOD(StoreListsStockThenYours)
    {
        auto stock = TempFolder(L"stock");
        auto user = TempFolder(L"user");
        auto a = Sample();
        a.name = L"Editing";
        WriteUtf8File(stock / L"editing.json", ToJson(a, 3));
        a.name = L"Tracking";
        WriteUtf8File(stock / L"tracking.json", ToJson(a, 1));
        WriteUtf8File(stock / L"broken.json", L"{ nope");

        LayoutStore store(stock, user);
        std::wstring error;
        VERIFY_IS_FALSE(store.Save(L"Editing", a, &error).has_value());
        VERIFY_IS_TRUE(store.Save(L"Two-monitor setup", a).has_value());
        VERIFY_IS_TRUE(store.Save(L"A: piano / takes?", a).has_value());
        VERIFY_IS_TRUE(store.SaveLast(a));

        auto list = store.List();
        VERIFY_ARE_EQUAL(size_t{ 4 }, list.size());
        VERIFY_IS_TRUE(list[0].name == L"Tracking" && list[0].stock);
        VERIFY_IS_TRUE(list[1].name == L"Editing" && list[1].stock);
        VERIFY_IS_TRUE(list[2].name == L"A: piano / takes?" && !list[2].stock);
        VERIFY_IS_TRUE(list[2].path.filename() == L"A- piano - takes-.json");
        VERIFY_IS_TRUE(list[3].name == L"Two-monitor setup");

        auto loaded = store.Load(list[3]);
        VERIFY_IS_TRUE(loaded.has_value());
        VERIFY_IS_TRUE(loaded->name == L"Two-monitor setup");
        VERIFY_IS_TRUE(store.LoadLast().has_value());

        // Saving again under the same name replaces the file, whatever its case.
        VERIFY_IS_TRUE(store.Save(L"two-monitor SETUP", a).has_value());
        VERIFY_ARE_EQUAL(size_t{ 4 }, store.List().size());

        auto renamed = store.Rename(*store.FindByName(L"Two-monitor setup"), L"Review setup");
        VERIFY_IS_TRUE(renamed.has_value());
        VERIFY_IS_TRUE(store.FindByName(L"Review setup").has_value());
        VERIFY_IS_FALSE(store.FindByName(L"Two-monitor setup").has_value());
        VERIFY_IS_FALSE(store.Rename(list[0], L"x").has_value());
        VERIFY_IS_FALSE(store.Delete(list[0]));
        VERIFY_IS_TRUE(store.Delete(*store.FindByName(L"Review setup")));
        VERIFY_ARE_EQUAL(size_t{ 3 }, store.List().size());
    }

    TEST_METHOD(NamedLayoutsLeaveOutWhereThePanesLastFloated)
    {
        auto user = TempFolder(L"last-floating");
        LayoutStore store({}, user);
        auto layout = Sample();
        Placement where;
        where.bounds = Rect{ 2700, 100, 800, 600 };
        layout.lastFloating[L"tracks"] = where;

        VERIFY_IS_TRUE(store.Save(L"Review", layout).has_value());
        auto named = store.Load(*store.FindByName(L"Review"));
        VERIFY_IS_TRUE(named.has_value());
        VERIFY_IS_TRUE(named->lastFloating.empty());

        VERIFY_IS_TRUE(store.SaveLast(layout));
        auto last = store.LoadLast();
        VERIFY_IS_TRUE(last.has_value());
        VERIFY_IS_TRUE(last->lastFloating == layout.lastFloating);
        VERIFY_ARE_EQUAL(size_t{ 1 }, layout.lastFloating.size());
    }

    TEST_METHOD(DamagedUserLayoutIsLeftOutWithoutStoppingTheOthers)
    {
        auto user = TempFolder(L"user-damaged");
        LayoutStore store({}, user);
        VERIFY_IS_TRUE(store.Save(L"Good", Sample()).has_value());
        auto const bad = user / L"bad.json";
        std::string const badBytes = "{\"format\": 1, \"name\": 5, \"windows\": []}";
        WriteBytes(bad, badBytes);

        auto list = store.List();
        VERIFY_ARE_EQUAL(size_t{ 1 }, list.size());
        VERIFY_IS_TRUE(list[0].name == L"Good");
        VERIFY_IS_TRUE(store.Load(list[0]).has_value());

        LayoutEntry const entry{ L"bad", bad, false, 0 };
        std::wstring error;
        VERIFY_IS_FALSE(store.Load(entry, &error).has_value());
        VERIFY_IS_FALSE(error.empty());
        error.clear();
        VERIFY_IS_FALSE(store.Rename(entry, L"Fixed", &error).has_value());
        VERIFY_IS_FALSE(error.empty());
        VERIFY_IS_TRUE(ReadBytes(bad) == badBytes);

        WriteBytes(user / LastFile, "{\"format\": 1, \"windows\": [{\"main\": \"yes\"}]}");
        VERIFY_IS_FALSE(store.LoadLast().has_value());
        VERIFY_IS_TRUE(store.ReadLast().status == LastLayoutStatus::Invalid);
    }

    TEST_METHOD(LastLayoutIsMissingOnlyWhenWindowsSaysSo)
    {
        auto user = TempFolder(L"last-missing");
        LayoutStore store({}, user);
        auto last = store.ReadLast();
        VERIFY_IS_TRUE(last.status == LastLayoutStatus::Missing);
        VERIFY_IS_FALSE(last.layout.has_value());
        VERIFY_IS_TRUE(last.error.empty());
        VERIFY_IS_FALSE(store.LoadLast().has_value());

        // A user folder that doesn't exist yet is path not found.
        LayoutStore noFolder({}, user / L"not-yet" / L"deeper");
        VERIFY_IS_TRUE(noFolder.ReadLast().status == LastLayoutStatus::Missing);
    }

    TEST_METHOD(LastLayoutLoads)
    {
        auto user = TempFolder(L"last-loaded");
        LayoutStore store({}, user);
        auto sample = Sample();
        VERIFY_IS_TRUE(store.SaveLast(sample));

        auto last = store.ReadLast();
        VERIFY_IS_TRUE(last.status == LastLayoutStatus::Loaded);
        VERIFY_IS_TRUE(last.layout.has_value());
        VERIFY_IS_TRUE(last.error.empty());
        VERIFY_IS_TRUE(last.layout->AllPanes() == sample.AllPanes());
        VERIFY_IS_TRUE(store.LoadLast().has_value());

        // A byte order mark is allowed.
        auto bytes = ReadBytes(user / LastFile);
        WriteBytes(user / LastFile, "\xEF\xBB\xBF" + bytes);
        VERIFY_IS_TRUE(store.ReadLast().status == LastLayoutStatus::Loaded);
    }

    TEST_METHOD(LastLayoutThatCantBeOpenedIsUnreadable)
    {
        // A folder with the file's name.
        auto user = TempFolder(L"last-folder");
        fs::create_directory(user / LastFile);
        LayoutStore store({}, user);
        auto last = store.ReadLast();
        VERIFY_IS_TRUE(last.status == LastLayoutStatus::Unreadable);
        VERIFY_IS_FALSE(last.layout.has_value());
        VERIFY_IS_FALSE(last.error.empty());
        VERIFY_IS_FALSE(store.LoadLast().has_value());
        VERIFY_IS_TRUE(fs::is_directory(user / LastFile));

        // A file another handle holds without sharing.
        auto shared = TempFolder(L"last-locked");
        LayoutStore locked({}, shared);
        VERIFY_IS_TRUE(locked.SaveLast(Sample()));
        auto bytes = ReadBytes(shared / LastFile);
        {
            wil::unique_hfile holder{ CreateFileW((shared / LastFile).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };
            VERIFY_IS_TRUE(static_cast<bool>(holder));
            auto held = locked.ReadLast();
            VERIFY_IS_TRUE(held.status == LastLayoutStatus::Unreadable);
            VERIFY_IS_FALSE(held.error.empty());
        }
        VERIFY_IS_TRUE(ReadBytes(shared / LastFile) == bytes);
        VERIFY_IS_TRUE(locked.ReadLast().status == LastLayoutStatus::Loaded);
    }

    TEST_METHOD(LastLayoutThatIsntALayoutIsInvalid)
    {
        CheckLastFile("", LastLayoutStatus::Invalid);
        CheckLastFile("\xEF\xBB\xBF", LastLayoutStatus::Invalid);
        CheckLastFile("{ nope", LastLayoutStatus::Invalid);
        CheckLastFile("{\"format\": 1, \"name\": \"\xC3\x28\"}", LastLayoutStatus::Invalid);
        CheckLastFile("[1]", LastLayoutStatus::Invalid);
        CheckLastFile("{\"windows\": []}", LastLayoutStatus::Invalid);
        CheckLastFile("{\"format\": 0, \"windows\": []}", LastLayoutStatus::Invalid);
        CheckLastFile("{\"format\": -1e300, \"windows\": []}", LastLayoutStatus::Invalid);
        CheckLastFile("{\"format\": \"2\", \"windows\": []}", LastLayoutStatus::Invalid);
        CheckLastFile("{\"format\": 1, \"windows\": [5]}", LastLayoutStatus::Invalid);
    }

    TEST_METHOD(NewerLastLayoutIsUnsupportedAndLeftAlone)
    {
        auto newer = std::to_string(LayoutFormat + 1);
        CheckLastFile("{\"format\": " + newer + ", \"name\": \"Later\", \"windows\": [{\"main\": true, \"root\": {\"tabs\": [\"tracks\"]}}]}", LastLayoutStatus::Unsupported);
        // Newer files may change anything else, so only the format number decides.
        CheckLastFile("{\"format\": " + newer + ", \"windows\": \"elsewhere\"}", LastLayoutStatus::Unsupported);
        CheckLastFile("{\"format\": 1e300}", LastLayoutStatus::Unsupported);
    }
};
