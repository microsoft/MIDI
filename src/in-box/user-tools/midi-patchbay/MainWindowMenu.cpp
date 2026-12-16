// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The menu bar under the title bar. Each item runs a command from PatchbayCommands.cpp and shows
// that command's keys, so a key the customer changes shows here too. An item for a command that
// can't run now is dimmed, and hovering it says why. A few items run the docking library's own
// window commands; they take their names from the registry, and are hidden when the window
// couldn't be docked.

#include "pch.h"
#include "MainWindow.xaml.h"

#include "StringResources.h"

namespace patchbay = ::midipatchbay;
namespace resources = ::midipatchbay::resources;

namespace winrt::midipatchbay::implementation
{
    namespace
    {
        namespace automation = winrt::Microsoft::UI::Xaml::Automation;

        constexpr uint16_t KeyF4 = 0x73;

        // Not a command: a submenu that lists the patch's endpoints each time the menu opens.
        constexpr wchar_t const* TestEndpointSubmenu = L"@testEndpoint";

        struct MenuSpec
        {
            wchar_t const* TitleKey{};
            wchar_t const* AccessKeyKey{};

            // Command ids in order. Null is a separator.
            std::vector<wchar_t const*> Ids{};
        };

        // First names for the menus. They follow Windows MIDI Sequencer where the two apps share a
        // job, so the same command is in the same place in both.
        std::vector<MenuSpec> const& MenuSpecs()
        {
            static std::vector<MenuSpec> const menus{
                { L"MenuBarFile", L"MenuBarFileAccessKey",
                    { L"file.save", L"file.deletePatch", nullptr, L"file.closeWindow" } },
                { L"MenuBarEdit", L"MenuBarEditAccessKey",
                    { L"edit.undo", L"edit.redo", nullptr, L"edit.cut", L"edit.copy", L"edit.paste",
                      L"edit.duplicate", L"edit.delete", nullptr, L"edit.stepSettings", nullptr, L"edit.selectAll", nullptr, L"settings.open" } },
                { L"MenuBarView", L"MenuBarViewAccessKey",
                    { L"app.commandPalette", nullptr, L"view.zoomIn", L"view.zoomOut", L"view.zoomToFit", nullptr,
                      L"view.steps", L"view.endpoints", L"view.inspector", L"view.memoriesAndTags" } },
                { L"MenuBarPatch", L"MenuBarPatchAccessKey",
                    { L"patch.routing", L"patch.startAutomatically", L"patch.waitForSendComplete", nullptr,
                      L"insert.endpoint", L"insert.loopback", nullptr,
                      L"patch.autoArrange", nullptr, L"patch.watch", L"patch.showLoop" } },
                { L"MenuBarTools", L"MenuBarToolsAccessKey",
                    { L"view.liveRouting", nullptr, TestEndpointSubmenu, L"tools.traceMessages", nullptr,
                      L"script.run", L"script.stop" } },
                { L"MenuBarWindow", L"MenuBarWindowAccessKey",
                    { L"window.library", nullptr, L"window.nextGroup", L"window.switcher", nullptr,
                      L"layout.reset", L"window.resetPlacements" } },
                { L"MenuBarHelp", L"MenuBarHelpAccessKey",
                    { L"app.onlineHelp", nullptr, L"app.about" } },
            };

            return menus;
        }

        struct MenuEntry
        {
            controls::MenuFlyoutItem Item{ nullptr };
            std::wstring Id{};
            bool Toggle{ false };

            // One of the docking library's commands rather than one of the app's.
            bool Registry{ false };
        };
    }

    void MainWindow::InitializeMenuBar() noexcept
    {
        try
        {
            auto const weak = get_weak();
            auto const entries = std::make_shared<std::vector<MenuEntry>>();
            auto const testSubmenu = std::make_shared<controls::MenuFlyoutSubItem>(nullptr);

            controls::MenuBar bar{};

            for (auto const& menu : MenuSpecs())
            {
                controls::MenuBarItem barItem{};
                barItem.Title(resources::GetString(menu.TitleKey));
                barItem.AccessKey(resources::GetString(menu.AccessKeyKey));

                for (auto const* id : menu.Ids)
                {
                    if (id == nullptr)
                    {
                        barItem.Items().Append(controls::MenuFlyoutSeparator{});
                        continue;
                    }

                    if (std::wstring_view{ id } == TestEndpointSubmenu)
                    {
                        controls::MenuFlyoutSubItem submenu{};
                        submenu.Text(resources::GetString(L"MenuTestEndpoint"));
                        automation::AutomationProperties::SetAutomationId(submenu, L"tools.testEndpoint@menu.main");
                        barItem.Items().Append(submenu);
                        *testSubmenu = submenu;
                        continue;
                    }

                    auto const* spec = patchbay::commands::FindCommandSpec(id);

                    if (spec == nullptr)
                    {
                        // The docking library's command: named once it's registered.
                        controls::MenuFlyoutItem item{};
                        item.Visibility(xaml::Visibility::Collapsed);
                        automation::AutomationProperties::SetAutomationId(item, winrt::hstring{ std::wstring{ id } + L"@menu.main" });

                        item.Click([weak, commandId = std::wstring{ id }](auto&&, auto&&)
                            {
                                if (auto strong = weak.get())
                                {
                                    strong->RunCommand(commandId, commandkit::Source::Menu);
                                }
                            });

                        barItem.Items().Append(item);
                        entries->push_back(MenuEntry{ item, id, false, true });
                        continue;
                    }

                    controls::MenuFlyoutItem item = spec->Toggle
                        ? controls::MenuFlyoutItem{ controls::ToggleMenuFlyoutItem{} }
                        : controls::MenuFlyoutItem{};

                    item.Text(resources::GetString(spec->NameKey));
                    automation::AutomationProperties::SetAutomationId(item, winrt::hstring{ std::wstring{ id } + L"@menu.main" });

                    item.Click([weak, commandId = std::wstring{ id }](auto&&, auto&&)
                        {
                            if (auto strong = weak.get())
                            {
                                strong->RunCommand(commandId, commandkit::Source::Menu);
                            }
                        });

                    barItem.Items().Append(item);
                    entries->push_back(MenuEntry{ item, id, spec->Toggle });
                }

                // A menu's items load each time it opens, so this shows what can run right then.
                if (barItem.Items().Size() > 0)
                {
                    if (auto const first = barItem.Items().GetAt(0).try_as<xaml::FrameworkElement>())
                    {
                        first.Loaded([weak](auto&&, auto&&)
                            {
                                if (auto strong = weak.get(); strong != nullptr && strong->m_refreshMenuBar)
                                {
                                    strong->m_refreshMenuBar();
                                }
                            });
                    }
                }

                bar.Items().Append(barItem);
            }

            m_refreshMenuBar = [weak, entries, testSubmenu]()
                {
                    auto strong = weak.get();

                    if (strong == nullptr)
                    {
                        return;
                    }

                    try
                    {
                        if (auto const& submenu = *testSubmenu)
                        {
                            submenu.Items().Clear();
                            strong->AppendEndpointTestItems(submenu.Items());
                        }

                        for (auto const& entry : *entries)
                        {
                            if (entry.Registry)
                            {
                                auto const* info = strong->m_closing ? nullptr : strong->m_commands.Find(entry.Id);

                                entry.Item.Visibility(info != nullptr ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

                                if (info != nullptr)
                                {
                                    auto const whyNot = strong->m_commands.WhyNot(entry.Id);

                                    entry.Item.Text(winrt::hstring{ info->name });
                                    entry.Item.KeyboardAcceleratorTextOverride(strong->ShortcutText(entry.Id));
                                    entry.Item.IsEnabled(whyNot.empty());
                                    controls::ToolTipService::SetToolTip(entry.Item,
                                        whyNot.empty() ? nullptr : winrt::box_value(winrt::hstring{ whyNot }));
                                    automation::AutomationProperties::SetHelpText(entry.Item, winrt::hstring{ whyNot });
                                }

                                continue;
                            }

                            auto keys = strong->ShortcutText(entry.Id);

                            // Closing a window has no key of its own; Windows closes it with Alt+F4.
                            if (keys.empty() && entry.Id == L"file.closeWindow")
                            {
                                keys = winrt::hstring{ commandkit::DisplayText(commandkit::Shortcut{ { commandkit::KeyChord{ KeyF4, commandkit::Alt } } }) };
                            }

                            entry.Item.KeyboardAcceleratorTextOverride(keys);

                            auto const whyNot = strong->CommandWhyNot(entry.Id);
                            entry.Item.IsEnabled(whyNot.empty());
                            controls::ToolTipService::SetToolTip(entry.Item,
                                whyNot.empty() ? nullptr : winrt::box_value(winrt::hstring{ whyNot }));
                            automation::AutomationProperties::SetHelpText(entry.Item, winrt::hstring{ whyNot });

                            if (entry.Toggle)
                            {
                                if (auto const toggle = entry.Item.try_as<controls::ToggleMenuFlyoutItem>())
                                {
                                    toggle.IsChecked(strong->CommandChecked(entry.Id));
                                }
                            }
                        }
                    }
                    MIDIAPP_CATCH_AND_LOG(L"Unable to update the menu bar.")
                };

            // Docked, the menus move up into the title bar (MainWindowDocking.cpp).
            MenuBarHost().Child(bar);
            m_menuBar = bar;

            m_refreshMenuBar();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the menu bar.")
    }
}
