// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The middle of the status bar says what the toolbar button under the pointer does, with its keys:
// "Click or Space: Play or stop". The text and the rules come from CommandKit's ActionHints, and
// the pointer tracking from the docking library's ActionHintAttachment.
//
// Only buttons whose click runs the same command as its keys say so. A button that opens a list
// or a panel by itself doesn't claim the command's keys do the same.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "StringResources.h"
#include "StatusHints.h"

#include <utility>

namespace res = ::midisequencer::resources;

namespace midisequencer::status
{
    namespace
    {
        bool ContainsFocus(_In_ winrt::Microsoft::UI::Xaml::UIElement const& element)
        {
            namespace xaml = winrt::Microsoft::UI::Xaml;
            auto const root = element.XamlRoot();
            auto current = root ? xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>() : nullptr;
            for (; current; current = xaml::Media::VisualTreeHelper::GetParent(current))
            {
                if (current == element) { return true; }
            }
            return false;
        }
    }

    _Use_decl_annotations_
    std::optional<Hints> Native(Context const& context)
    {
        namespace xaml = winrt::Microsoft::UI::Xaml;
        namespace controls = xaml::Controls;
        for (auto current = context.Source; current; current = xaml::Media::VisualTreeHelper::GetParent(current))
        {
            if (auto const control = current.try_as<controls::Control>(); control && !control.IsEnabled()) { return Hints{}; }
            auto name = xaml::Automation::AutomationProperties::GetName(current);
            if (name.empty())
            {
                if (auto const content = current.try_as<controls::ContentControl>())
                {
                    if (auto const text = content.Content().try_as<winrt::Windows::Foundation::IPropertyValue>();
                        text && text.Type() == winrt::Windows::Foundation::PropertyType::String) { name = text.GetString(); }
                }
            }
            if (auto const slider = current.try_as<controls::Slider>())
            {
                if (name.empty()) { return Hints{}; }
                Hints result{ { {}, std::wstring{ res::GetString(L"ActionHintDrag") }, std::wstring{ name } } };
                auto const root = slider.XamlRoot();
                auto focus = root ? xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>() : nullptr;
                for (; focus; focus = xaml::Media::VisualTreeHelper::GetParent(focus))
                {
                    if (focus == slider)
                    {
                        result.push_back({ {}, std::wstring{ res::GetString(L"ActionHintArrows") }, std::wstring{ name } });
                        break;
                    }
                }
                return result;
            }
            if (auto const text = current.try_as<controls::TextBox>())
            {
                Hints result{ Gesture(L"ActionHintDrag", L"ActionHintSelectText") };
                if (!text.IsReadOnly()) { result.push_back(Gesture(L"ActionHintClick", L"ActionHintEditText")); }
                if (ContainsFocus(text))
                {
                    result.push_back(Gesture(L"ActionHintCtrlA", L"ActionHintSelectAllText"));
                    if (text.SelectionLength() > 0) { result.push_back(Gesture(L"ActionHintCtrlC", L"ActionHintCopyText")); }
                    if (!text.IsReadOnly()) { result.push_back(Gesture(L"ActionHintCtrlV", L"ActionHintPasteText")); }
                }
                return result;
            }
            if (auto const toggle = current.try_as<controls::ToggleSwitch>())
            {
                if (name.empty()) { name = winrt::unbox_value_or<winrt::hstring>(toggle.Header(), {}); }
                Hints result{ { {}, std::wstring{ res::GetString(L"ActionHintClick") },
                    name.empty() ? std::wstring{ res::GetString(L"ActionHintToggleSetting") } : std::wstring{ name } } };
                if (ContainsFocus(toggle)) { result.push_back(Gesture(L"ActionHintSpace", L"ActionHintToggleSetting")); }
                return result;
            }
            if (auto const spectrum = current.try_as<controls::Primitives::ColorSpectrum>())
            {
                Hints result{ Gesture(L"ActionHintDrag", L"ActionHintChooseColor") };
                if (ContainsFocus(spectrum)) { result.push_back(Gesture(L"ActionHintArrows", L"ActionHintChooseColor")); }
                return result;
            }
            if (auto const menu = current.try_as<controls::MenuFlyoutItem>())
            {
                if (name.empty()) { name = menu.Text(); }
                Hints result{ { {}, std::wstring{ res::GetString(L"ActionHintClick") }, std::wstring{ name } } };
                if (!menu.KeyboardAcceleratorTextOverride().empty())
                {
                    result.push_back({ {}, std::wstring{ menu.KeyboardAcceleratorTextOverride() }, std::wstring{ name } });
                }
                if (ContainsFocus(menu)) { result.push_back({ {}, std::wstring{ res::GetString(L"ActionHintEnter") }, std::wstring{ name } }); }
                return result;
            }
            if (current.try_as<controls::MenuFlyoutSubItem>())
            {
                return Hints{ Gesture(L"ActionHintPoint", L"ActionHintOpenMenu") };
            }
            if (auto const item = current.try_as<controls::Primitives::SelectorItem>())
            {
                Hints result{ Gesture(L"ActionHintClick", L"ActionHintSelectItem") };
                if (ContainsFocus(item)) { result.push_back(Gesture(L"ActionHintArrows", L"ActionHintNavigateItems")); }
                return result;
            }
            if (current.try_as<controls::Primitives::ButtonBase>() || current.try_as<controls::ComboBox>() || current.try_as<controls::NumberBox>())
            {
                if (name.empty()) { return Hints{}; }
                return Hints{ { {}, std::wstring{ res::GetString(L"ActionHintClick") }, std::wstring{ name } } };
            }
            if (current == context.Element) { break; }
        }
        return std::nullopt;
    }
}

namespace winrt::midisequencer::implementation
{
    _Use_decl_annotations_
    void MainWindow::AttachStatusHints(xaml::UIElement const& element, docking::ui::ActionHintAttachment::ContextProvider provider)
    {
        if (!m_actionHints || !element || m_closing) { return; }
        std::erase_if(m_actionHintAttachments, [](auto const& attachment) { return !attachment.Attached(); });
        m_actionHintAttachments.emplace_back(m_actionHints, element, [weak = get_weak(), provider = std::move(provider)](auto const& context)
        {
            if (auto window = weak.get(); window && !window->m_closing) { return provider(context); }
            return seq::status::Hints{};
        });
    }

    _Use_decl_annotations_
    void MainWindow::BindNativeStatusHints(xaml::UIElement const& element)
    {
        if (!m_actionHints || !element || m_closing) { return; }
        std::erase_if(m_nativeHintRoots, [](auto const& root) { return !root.get(); });
        if (std::any_of(m_nativeHintRoots.begin(), m_nativeHintRoots.end(), [&](auto const& root) { return root.get() == element; })) { return; }
        AttachStatusHints(element, [](auto const& context) { return seq::status::Native(context).value_or(seq::status::Hints{}); });
        m_nativeHintRoots.push_back(winrt::make_weak(element));
    }

    _Use_decl_annotations_
    void MainWindow::ObserveStatusHintPopups(xaml::XamlRoot const& root)
    {
        if (!root || !m_actionHints || m_closing) { return; }
        auto const owned = RootGrid().XamlRoot() == root ||
            std::any_of(m_shellHostWindows.begin(), m_shellHostWindows.end(), [&](auto const& entry)
            {
                auto const host = entry.second.get();
                return host && host.Content() && host.Content().XamlRoot() == root;
            });
        if (!owned) { return; }
        BindNativeStatusHints(root.Content());
        std::function<void(controls::MenuFlyoutItemBase const&)> bindItem = [&](auto const& item)
        {
            BindNativeStatusHints(item);
            if (auto const submenu = item.template try_as<controls::MenuFlyoutSubItem>())
            {
                for (auto const& child : submenu.Items()) { bindItem(child); }
            }
        };
        for (auto const& popup : media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
        {
            if (!popup.IsOpen() || !popup.Child()) { continue; }
            BindNativeStatusHints(popup.Child());
            if (auto const menu = popup.Child().try_as<controls::MenuFlyoutPresenter>())
            {
                for (auto const& item : menu.Items())
                {
                    if (auto const entry = item.try_as<controls::MenuFlyoutItemBase>()) { bindItem(entry); }
                }
            }
        }
    }

    _Use_decl_annotations_
    void MainWindow::BindMixerStatusHints(controls::Slider const& slider, bool reset)
    {
        AttachStatusHints(slider, [reset](auto const& context)
        {
            auto hints = seq::status::Native(context).value_or(seq::status::Hints{});
            if (hints.empty()) { return hints; }
            if (context.Shift) { hints.front().gesture = std::wstring{ res::GetString(L"ActionHintFineDrag") }; }
            hints.push_back({ {}, std::wstring{ res::GetString(L"ActionHintWheel") }, hints.front().action });
            if (reset) { hints.push_back(seq::status::Gesture(L"ActionHintDoubleClick", L"ActionHintResetValue")); }
            return hints;
        });
    }

    void MainWindow::InitializeStatusHints() noexcept
    {
        try
        {
            if (m_actionHints) { return; }
            auto const hints = std::make_shared<commandkit::ActionHints>(m_commandRegistry);
            hints->SetSink([weak = get_weak()](std::wstring const& text)
            {
                if (auto const window = weak.get())
                {
                    window->ActionHintText().Text(text);
                }
            });
            m_actionHints = hints;
            m_actionHintFocus = input::FocusManager::GotFocus(
                [weak = get_weak(), expected = std::weak_ptr{ hints }](auto&&, input::FocusManagerGotFocusEventArgs const& args) noexcept
            {
                try
                {
                    auto const window = weak.get();
                    auto const element = args.NewFocusedElement().try_as<xaml::UIElement>();
                    if (!window || window->m_closing || !element) { return; }
                    auto const source = winrt::make_weak(element);
                    THROW_HR_IF(E_ABORT, !window->DispatcherQueue().TryEnqueue(
                        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak, source, expected]() noexcept
                    {
                        try
                        {
                            auto const window = weak.get();
                            auto const element = source.get();
                            if (window && element && expected.lock() == window->m_actionHints)
                            {
                                window->ObserveStatusHintPopups(element.XamlRoot());
                            }
                        }
                        MIDIAPP_CATCH_AND_LOG(L"Unable to attach action help to a focused popup.")
                    }));
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to observe popup focus for action help.")
            });
            BindNativeStatusHints(RootGrid());

            auto const click = std::wstring{ res::GetString(L"ActionHintClick") };
            auto const runs = [&](xaml::UIElement const& element, std::wstring id)
            {
                m_actionHintAttachments.emplace_back(hints, element, [click, id = std::move(id)]()
                {
                    return std::vector<commandkit::ActionHint>{ { id, click, {} } };
                });
            };

            runs(GoToStartButton(), L"transport.goToStart");
            runs(PreviousBarButton(), L"transport.stepBarBack");
            runs(PlayButton(), L"transport.playStop");
            runs(StopButton(), L"transport.stop");
            runs(NextBarButton(), L"transport.stepBarForward");
            runs(GoToEndButton(), L"transport.goToSongEnd");
            runs(RecordButton(), L"record.record");
            runs(PerformanceToggle(), L"record.recordPerformance");
            runs(CaptureButton(), L"record.capture");
            runs(LoopToggle(), L"tempo.loop");
            runs(TapTempoButton(), L"tempo.tapTempo");
            runs(UndoButton(), L"edit.undo");
            runs(RedoButton(), L"edit.redo");
            runs(AddTrackButton(), L"track.addTrack");
            runs(LauncherToggle(), L"arrange.launcher");

            // The Speed button opens a list. Its keys change the speed without the list.
            m_actionHintAttachments.emplace_back(hints, SpeedButton(), []()
            {
                return std::vector<commandkit::ActionHint>{
                    { L"transport.speedSlower", {}, {} },
                    { L"transport.speedFaster", {}, {} },
                    { L"transport.speedNormal", {}, {} },
                };
            });
            BindArrangementStatusHints();
            BindEditorStatusHints(m_editorCanvas);
            BindNativeStatusHints(EditorPanel());
            BindNativeStatusHints(MixerPanel());
        }
        catch (...)
        {
            // The status bar line is help, not a feature the window needs: carry on without it.
            LOG_CAUGHT_EXCEPTION();
            CloseStatusHints();
        }
    }

    void MainWindow::CloseStatusHints() noexcept
    {
        try { if (m_actionHintFocus) { input::FocusManager::GotFocus(std::exchange(m_actionHintFocus, {})); } }
        MIDIAPP_CATCH_AND_LOG(L"Unable to detach popup action-help focus observation.")
        m_nativeHintRoots.clear();
        // The attachments go first, so no pointer event reaches the hints while they close.
        m_actionHintAttachments.clear();
        m_editorHintAttachments.clear();
        if (auto const hints = std::exchange(m_actionHints, nullptr))
        {
            hints->Close();
        }
    }
}
