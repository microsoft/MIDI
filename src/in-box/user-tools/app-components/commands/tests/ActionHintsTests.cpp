// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for the status bar's action hints: which element's hints show, keys that follow overrides,
// commands that can't run left out, and nothing left on the line after Unregister or Close, even
// when a provider calls them while it's being asked.

#include "pch.h"

#include "ActionHints.h"
#include "CommandRegistry.h"

#include <memory>
#include <stdexcept>

using namespace commandkit;

namespace
{
    Shortcut Keys(_In_ wchar_t const* text)
    {
        auto shortcut = ParseShortcut(text);
        VERIFY_IS_TRUE(shortcut.has_value());
        return shortcut.value_or(Shortcut{});
    }

    CommandInfo Command(_In_ wchar_t const* id, _In_ wchar_t const* name, _In_ std::vector<Shortcut> defaults)
    {
        CommandInfo info;
        info.id = id;
        info.name = name;
        info.group = L"Test";
        info.defaults = std::move(defaults);
        return info;
    }

    ActionHints::Provider Says(_In_ std::wstring gesture, _In_ std::wstring action)
    {
        return [gesture, action]() { return std::vector<ActionHint>{ { {}, gesture, action } }; };
    }

    // Everything the sink was given, in order.
    struct Line
    {
        std::shared_ptr<std::vector<std::wstring>> written{ std::make_shared<std::vector<std::wstring>>() };

        ActionHints::Sink Sink() const
        {
            auto const out = written;
            return [out](std::wstring const& text) { out->push_back(text); };
        }

        std::wstring Last() const
        {
            return written->empty() ? std::wstring{} : written->back();
        }
    };
}

class ActionHintsTests : public WEX::TestClass<ActionHintsTests>
{
public:
    TEST_CLASS(ActionHintsTests);

    TEST_METHOD(TheDeepestElementShowsAndLeavingFallsBack)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const pane = hints.Register(Says(L"Drag", L"Move the pane"));
        auto const button = hints.Register(Says(L"Click", L"Play"));
        VERIFY_ARE_NOT_EQUAL(0, pane);
        VERIFY_ARE_NOT_EQUAL(pane, button);

        hints.Enter(pane, 3);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), line.Last());

        hints.Enter(button, 5);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Play"), line.Last());

        // The pane's Entered comes again as the pointer moves inside the button. The button stays.
        hints.Enter(pane, 3);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Play"), line.Last());

        hints.Leave(button);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), line.Last());

        hints.Leave(pane);
        VERIFY_ARE_EQUAL(std::wstring{}, line.Last());
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());

        // Unknown tokens do nothing.
        auto const count = line.written->size();
        hints.Enter(999);
        hints.Leave(999);
        hints.Unregister(999);
        VERIFY_ARE_EQUAL(count, line.written->size());
    }

    TEST_METHOD(AtTheSameDepthTheLastEnteredShows)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const first = hints.Register(Says(L"Click", L"First"));
        auto const second = hints.Register(Says(L"Click", L"Second"));
        hints.Enter(first, 2);
        hints.Enter(second, 2);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Second"), line.Last());

        hints.Leave(second);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: First"), line.Last());
    }

    TEST_METHOD(ElementsThePointerLeftWithoutSayingSoAreDropped)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const toolbar = hints.Register(Says(L"Drag", L"Move the toolbar"));
        auto const stop = hints.Register(Says(L"Click", L"Stop"));
        auto const play = hints.Register(Says(L"Click", L"Play"));

        // One movement enters the Stop button and, as the event goes up, the toolbar around it.
        hints.Enter(stop, 4, 10);
        hints.Enter(toolbar, 2, 10);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Stop"), line.Last());

        // Stop collapses under the pointer and never says it left. The next movement enters Play.
        hints.Enter(play, 4, 11);
        hints.Enter(toolbar, 2, 11);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Play"), line.Last());

        // Stop was dropped, so leaving Play shows the toolbar, not Stop.
        hints.Leave(play);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the toolbar"), line.Last());
    }

    TEST_METHOD(RefreshAsksAgainWhenACommandCanRunAgain)
    {
        CommandRegistry registry;
        bool canUndo = false;
        VERIFY_IS_TRUE(registry.Register(Command(L"test.undo", L"Undo", {}), [] {}, [&canUndo] { return canUndo; }));

        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const button = hints.Register([]() { return std::vector<ActionHint>{ { L"test.undo", L"Click", {} } }; });
        hints.Enter(button);
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());

        canUndo = true;
        hints.Refresh();
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Undo"), line.Last());
    }

    TEST_METHOD(CommandKeysFollowOverridesAndWhatCantRunIsLeftOut)
    {
        CommandRegistry registry;
        bool canPlay = true;
        VERIFY_IS_TRUE(registry.Register(Command(L"test.play", L"Play or stop", { Keys(L"Space") }), [] {}, [&canPlay] { return canPlay; }));

        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const button = hints.Register([]()
        {
            return std::vector<ActionHint>{
                { L"test.play", L"Click", {} },
                { L"test.nothingHere", L"Click", L"Never shown" },
            };
        });
        hints.Enter(button);
        auto const space = DisplayText(Keys(L"Space"));
        VERIFY_ARE_EQUAL(std::wstring(L"Click or ") + space + L": Play or stop", line.Last());

        // The line changes with the keys, while the pointer stays where it is.
        registry.SetOverride(L"test.play", { Keys(L"Ctrl+P"), Keys(L"P") });
        VERIFY_ARE_EQUAL(std::wstring(L"Click or ") + DisplayText(Keys(L"Ctrl+P")) + L" or " + DisplayText(Keys(L"P")) + L": Play or stop", line.Last());

        // With no keys only the gesture is left, and with no gesture either there's nothing to say.
        registry.SetOverride(L"test.play", {});
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Play or stop"), line.Last());
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Text({ { L"test.play", {}, {} } }));

        // A command that can't run now isn't something the pointer can do.
        canPlay = false;
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Text({ { L"test.play", L"Click", {} } }));
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Scrub"), hints.Text({ { L"test.play", L"Click", {} }, { {}, L"Drag", L"Scrub" } }));
    }

    TEST_METHOD(ACommandRegisteredWhileHoveringShowsUp)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const button = hints.Register([]() { return std::vector<ActionHint>{ { L"test.record", L"Click", L"Record" } }; });
        hints.Enter(button);
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());

        VERIFY_IS_TRUE(registry.Register(Command(L"test.record", L"Record", {}), [] {}));
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Record"), line.Last());

        VERIFY_IS_TRUE(registry.Unregister(L"test.record"));
        VERIFY_ARE_EQUAL(std::wstring{}, line.Last());
    }

    TEST_METHOD(UnregisterAndCloseLeaveTheLineEmpty)
    {
        CommandRegistry registry;
        Line line;
        {
            ActionHints hints(registry);
            hints.SetSink(line.Sink());

            auto const button = hints.Register(Says(L"Click", L"Stop"));
            hints.Enter(button);
            VERIFY_ARE_EQUAL(std::wstring(L"Click: Stop"), line.Last());

            // An element that goes away while the pointer is over it takes its hints with it.
            hints.Unregister(button);
            VERIFY_ARE_EQUAL(std::wstring{}, line.Last());
            hints.Enter(button);
            VERIFY_ARE_EQUAL(std::wstring{}, line.Last());

            auto const other = hints.Register(Says(L"Click", L"Loop"));
            hints.Enter(other);
            VERIFY_ARE_EQUAL(std::wstring(L"Click: Loop"), line.Last());

            hints.Close();
            VERIFY_ARE_EQUAL(std::wstring{}, line.Last());

            // After Close nothing reaches the sink, and nothing registers.
            auto const count = line.written->size();
            VERIFY_ARE_EQUAL(0, hints.Register(Says(L"Click", L"Late")));
            hints.Enter(other);
            hints.SetSink(line.Sink());
            hints.Close();
            VERIFY_ARE_EQUAL(count, line.written->size());
        }

        // The registry outlives the hints: its listeners are gone, so changing overrides is safe.
        registry.SetOverride(L"test.anything", { Keys(L"F5") });
    }

    TEST_METHOD(AProviderOrSinkThatFailsShowsNothing)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());

        auto const good = hints.Register(Says(L"Click", L"Mute"));
        auto const bad = hints.Register([]() -> std::vector<ActionHint> { throw std::runtime_error("provider failed"); });

        hints.Enter(good, 1);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Mute"), line.Last());

        // The failing element is deeper, so its (missing) hints win: the line is cleared, not left
        // showing the element underneath.
        hints.Enter(bad, 2);
        VERIFY_ARE_EQUAL(std::wstring{}, line.Last());

        hints.Leave(bad);
        VERIFY_ARE_EQUAL(std::wstring(L"Click: Mute"), line.Last());

        hints.SetSink([](std::wstring const&) { throw std::runtime_error("sink failed"); });
        hints.Leave(good);
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());
    }

    TEST_METHOD(AProviderThatUnregistersOrClosesLeavesNoStaleLine)
    {
        CommandRegistry registry;
        ActionHints hints(registry);
        Line line;
        hints.SetSink(line.Sink());
        auto const wrote = [&line](std::wstring const& text)
        {
            return std::find(line.written->begin(), line.written->end(), text) != line.written->end();
        };

        // An element that unregisters itself while it's asked, then answers anyway.
        auto const self = std::make_shared<int>(0);
        *self = hints.Register([&hints, self]()
        {
            hints.Unregister(*self);
            return std::vector<ActionHint>{ { {}, L"Click", L"Gone" } };
        });
        hints.Enter(*self);
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());
        VERIFY_IS_TRUE(line.written->empty());

        // Inside a pane, the pane's hints show instead, whether the element answers or fails.
        auto const pane = hints.Register(Says(L"Drag", L"Move the pane"));
        hints.Enter(pane, 1);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), line.Last());
        auto const child = std::make_shared<int>(0);
        *child = hints.Register([&hints, child]()
        {
            hints.Unregister(*child);
            return std::vector<ActionHint>{ { {}, L"Click", L"Gone" } };
        });
        hints.Enter(*child, 2);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), hints.Shown());
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), line.Last());

        auto const failing = std::make_shared<int>(0);
        *failing = hints.Register([&hints, failing]() -> std::vector<ActionHint>
        {
            hints.Unregister(*failing);
            throw std::runtime_error("provider failed after unregistering");
        });
        hints.Enter(*failing, 2);
        VERIFY_ARE_EQUAL(std::wstring(L"Drag: Move the pane"), hints.Shown());
        VERIFY_ARE_EQUAL(size_t{ 1 }, line.written->size());

        // An element that closes the service while it's asked leaves the line empty.
        auto const closing = hints.Register([&hints]()
        {
            hints.Close();
            return std::vector<ActionHint>{ { {}, L"Click", L"Gone" } };
        });
        hints.Enter(closing, 2);
        VERIFY_ARE_EQUAL(std::wstring{}, hints.Shown());
        VERIFY_ARE_EQUAL(std::wstring{}, line.Last());
        VERIFY_IS_FALSE(wrote(L"Click: Gone"));
        VERIFY_ARE_EQUAL(0, hints.Register(Says(L"Click", L"Late")));
    }

    TEST_METHOD(TheLineIsKeptShort)
    {
        CommandRegistry registry;
        ActionHints hints(registry);

        std::vector<ActionHint> many{};
        for (int i = 0; i < 10; ++i)
        {
            many.push_back({ {}, L"Click", L"Action " + std::to_wstring(i) });
        }
        auto const text = hints.Text(many);
        VERIFY_IS_TRUE(text.find(L"Action 5") != std::wstring::npos);
        VERIFY_IS_TRUE(text.find(L"Action 6") == std::wstring::npos);

        auto const longest = hints.Text({ { {}, L"Click", std::wstring(1000, L'x') } });
        VERIFY_ARE_EQUAL(ActionHints::MaximumText, longest.size());
        VERIFY_IS_TRUE(longest.back() == L'\u2026');
    }
};
