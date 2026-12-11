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
        AttachStatusHints(element, [](auto const& context) { return seq::status::Native(context).value_or(seq::status::Hints{}); });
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
        // The attachments go first, so no pointer event reaches the hints while they close.
        m_actionHintAttachments.clear();
        m_editorHintAttachments.clear();
        if (auto const hints = std::exchange(m_actionHints, nullptr))
        {
            hints->Close();
        }
    }
}
