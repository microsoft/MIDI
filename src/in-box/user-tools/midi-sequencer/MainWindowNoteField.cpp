// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The note field (comp 11, part B; Pete, December 1 2026: "Any note entry should work the same
// way"). Every note number in the sequencer is entered with it: the name and the number in one
// box, a keyboard or drum list to pick from, and Listen, which takes the next key played. What it
// shows and reads is in NoteFieldText.h.

#include "pch.h"
#include "MiddleC.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "NoteFieldText.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        constexpr double FieldHeight = 30.0;
        constexpr double ButtonWidth = 28.0;
        constexpr float PickerWidth = 392.0f;
        constexpr float PickerHeight = 86.0f;
        constexpr auto ListenTime = std::chrono::seconds{ 10 };
        constexpr auto RefocusTime = std::chrono::seconds{ 2 };
        constexpr auto PreviewTime = std::chrono::milliseconds{ 400 };
        constexpr size_t MaximumListenSources = 64;

        // General MIDI names drums 35 to 81.
        constexpr uint8_t FirstDrumName = 35;
        constexpr uint8_t LastDrumName = 81;

        constexpr std::array<wchar_t const*, ::midisequencer::DrumGroupCount> DrumGroupKeys{
            L"NoteFieldDrumsKicks", L"NoteFieldDrumsHats", L"NoteFieldDrumsToms", L"NoteFieldDrumsCymbals", L"NoteFieldDrumsPercussion" };

        // The controls are held weakly, so their own handlers don't keep them alive.
        struct FieldState
        {
            NoteFieldSpec Spec{};
            uint8_t Value{ 60 };
            bool Listening{ false };
            winrt::weak_ref<controls::TextBox> Box{};
            winrt::weak_ref<primitives::ToggleButton> Listen{};
            winrt::weak_ref<controls::Border> Frame{};
            winrt::weak_ref<controls::Border> Underline{};
        };

        struct PickerState
        {
            uint8_t First{ 48 };
            int32_t Cursor{ 60 };
            bool Focused{ false };
        };

        bool ShiftDown() noexcept
        {
            try
            {
                auto const state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(winrt::Windows::System::VirtualKey::Shift);
                return (state & winrt::Windows::UI::Core::CoreVirtualKeyStates::Down) == winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
            }
            catch (...)
            {
                return false;
            }
        }

        // Said by a screen reader without moving the focus.
        void Announce(_In_ xaml::UIElement const& element, _In_ winrt::hstring const& text) noexcept
        {
            try
            {
                namespace peers = automation::Peers;
                auto peer = peers::FrameworkElementAutomationPeer::FromElement(element);

                if (peer == nullptr)
                {
                    peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(element);
                }

                if (peer != nullptr)
                {
                    peer.RaiseNotificationEvent(peers::AutomationNotificationKind::ActionCompleted, peers::AutomationNotificationProcessing::ImportantMostRecent, text, L"NoteField");
                }
            }
            catch (...)
            {
            }
        }

        controls::TextBlock Text(_In_ winrt::hstring const& text, _In_ media::Brush const& brush, _In_ double size)
        {
            controls::TextBlock block{};
            block.Text(text);
            block.FontSize(size);
            block.Foreground(brush);
            block.VerticalAlignment(xaml::VerticalAlignment::Center);
            return block;
        }

        void ShapeFieldButton(_In_ controls::Control const& button, _In_ wchar_t const* glyph, _In_ media::Brush const& divider)
        {
            button.FontFamily(media::FontFamily{ L"Segoe Fluent Icons" });
            button.FontSize(13);
            button.Width(ButtonWidth);
            button.Height(FieldHeight - 2.0);
            button.MinWidth(0);
            button.MinHeight(0);
            button.Padding(xaml::Thickness{ 0 });
            button.BorderThickness(xaml::Thickness{ 1, 0, 0, 0 });
            button.BorderBrush(divider);
            button.CornerRadius(xaml::CornerRadius{ 0, 0, 0, 0 });
            button.Background(media::SolidColorBrush{ winrt::Microsoft::UI::Colors::Transparent() });

            if (auto const content = button.try_as<controls::ContentControl>())
            {
                content.Content(winrt::box_value(winrt::hstring{ glyph }));
            }
        }

        int32_t TagNumber(_In_ foundation::IInspectable const& item) noexcept
        {
            try
            {
                if (auto const element = item.try_as<xaml::FrameworkElement>())
                {
                    return winrt::unbox_value_or<int32_t>(element.Tag(), -1);
                }
            }
            catch (...)
            {
            }

            return -1;
        }
    }

    // ---------------------------------------------------------------- drawing the keys

    _Use_decl_annotations_
    void DrawPianoKeys(
        canvas::CanvasDrawingSession const& ds,
        ::midisequencer::Palette const& colors,
        uint8_t first,
        uint8_t last,
        float width,
        float height,
        std::function<bool(int32_t)> const& lit,
        int32_t cursor)
    {
        canvasText::CanvasTextFormat format{};
        format.FontFamily(L"Segoe UI Variable Text");
        format.FontSize(9.0f);
        format.HorizontalAlignment(canvasText::CanvasHorizontalAlignment::Center);
        format.WordWrapping(canvasText::CanvasWordWrapping::NoWrap);

        auto const on = [&lit](int32_t note) { return lit && lit(note); };

        for (auto n = static_cast<int32_t>(first); n <= static_cast<int32_t>(last); ++n)
        {
            if (seq::IsBlackPianoKey(n))
            {
                continue;
            }

            auto const box = seq::PianoKeyBox(first, last, width, height, static_cast<uint8_t>(n));
            ds.FillRectangle(box.X, box.Y, box.Width, box.Height, on(n) ? colors.Accent : colors.KeyWhite);
            ds.DrawRectangle(box.X, box.Y, box.Width, box.Height, colors.KeyEdge, 1.0f);

            if (n % 12 == 0 && box.Width >= 8.0f)
            {
                ds.DrawText(winrt::hstring{ L"C" + std::to_wstring(midiapp::middlec::NoteOctave(n)) }, box.X - 4.0f, box.Height - 13.0f, box.Width + 8.0f, 12.0f,
                    on(n) ? colors.KeyBlack : colors.KeyLabel, format);
            }
        }

        for (auto n = static_cast<int32_t>(first); n <= static_cast<int32_t>(last); ++n)
        {
            if (seq::IsBlackPianoKey(n))
            {
                auto const box = seq::PianoKeyBox(first, last, width, height, static_cast<uint8_t>(n));
                ds.FillRoundedRectangle(box.X, box.Y, box.Width, box.Height, 1.5f, 1.5f, on(n) ? colors.Accent : colors.KeyBlack);
            }
        }

        if (cursor >= first && cursor <= last)
        {
            auto const box = seq::PianoKeyBox(first, last, width, height, static_cast<uint8_t>(cursor));
            ds.DrawRectangle(box.X + 1.0f, box.Y + 1.0f, std::max(1.0f, box.Width - 2.0f), std::max(1.0f, box.Height - 2.0f), colors.SelectionStroke, 2.0f);
        }
    }

    // ---------------------------------------------------------------- the field

    _Use_decl_annotations_
    xaml::FrameworkElement ClipEditorController::MakeNoteField(NoteFieldSpec const& spec)
    {
        auto state = std::make_shared<FieldState>();
        state->Spec = spec;
        state->Value = std::min<uint8_t>(spec.Value, 127);

        auto const weak = WeakEditor();
        auto const key = L"note:" + std::wstring{ spec.Label };
        auto const label = std::wstring{ spec.Label };
        auto const drums = spec.Drums;
        auto const accent = App().BrushFor(App().m_palette.Accent);
        auto const stroke = App().ThemeBrush(L"SeqStrokeStrongBrush");
        auto const divider = App().ThemeBrush(L"SeqCardStrokeBrush");

        auto const textFor = [weak, drums](uint8_t value)
        {
            auto s = weak.get();
            return s ? seq::NoteFieldText(value, drums, s->App().DrumNames(), seq::CurrentNoteSpelling()) : std::to_wstring(value);
        };

        auto const show = [state, textFor, label]()
        {
            if (auto const box = state->Box.get())
            {
                auto const text = textFor(state->Value);
                box.Text(winrt::hstring{ text });
                automation::AutomationProperties::SetName(box, res::FormatString(L"NoteFieldNameFormat", label, text));
            }
        };

        // Each change once, after the event that made it: the change can build the panel again.
        auto const commit = [weak, state, show, key](uint8_t value, bool keepFocus)
        {
            auto s = weak.get();

            if (!s)
            {
                return;
            }

            auto const changed = value != state->Value;
            state->Value = value;
            show();

            if (!changed || !state->Spec.Changed)
            {
                return;
            }

            if (keepFocus)
            {
                s->AskToRefocus(key);
            }

            if (!s->QueueEditorEdit([apply = state->Spec.Changed, value]()
            {
                try
                {
                    apply(value);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to change a note.")
            })) { MIDIAPP_LOG_WARNING(L"The dispatcher refused a pending note-field edit."); }
        };

        auto const setListening = [state, show, accent, stroke](bool on)
        {
            state->Listening = on;

            if (auto const box = state->Box.get())
            {
                box.PlaceholderText(on ? res::GetString(L"NoteFieldListening") : winrt::hstring{});

                if (on)
                {
                    box.Text(winrt::hstring{});
                }
                else
                {
                    show();
                }
            }

            if (auto const listen = state->Listen.get())
            {
                listen.IsChecked(on);
            }

            if (auto const frame = state->Frame.get())
            {
                frame.BorderBrush(on ? accent : stroke);
            }
        };

        // ---- the text box

        controls::TextBox box{};
        media::SolidColorBrush const clear{ winrt::Microsoft::UI::Colors::Transparent() };

        for (auto const resource : { L"TextControlBackground", L"TextControlBackgroundPointerOver", L"TextControlBackgroundFocused", L"TextControlBackgroundDisabled",
            L"TextControlBorderBrush", L"TextControlBorderBrushPointerOver", L"TextControlBorderBrushFocused", L"TextControlBorderBrushDisabled" })
        {
            box.Resources().Insert(winrt::box_value(winrt::hstring{ resource }), clear);
        }

        box.Resources().Insert(winrt::box_value(L"TextControlBorderThemeThickness"), winrt::box_value(xaml::Thickness{ 0 }));
        box.Resources().Insert(winrt::box_value(L"TextControlBorderThemeThicknessFocused"), winrt::box_value(xaml::Thickness{ 0 }));
        box.BorderThickness(xaml::Thickness{ 0 });
        box.MinWidth(0);
        box.MinHeight(0);
        box.Height(FieldHeight - 2.0);
        box.Padding(xaml::Thickness{ 8, 5, 4, 4 });
        box.FontSize(13);
        box.VerticalContentAlignment(xaml::VerticalAlignment::Center);
        box.IsSpellCheckEnabled(false);
        box.MaxLength(64);
        box.IsEnabled(spec.Enabled);
        automation::AutomationProperties::SetHelpText(box, res::GetString(drums ? L"NoteFieldDrumHelp" : L"NoteFieldHelp"));
        controls::ToolTipService::SetToolTip(box, winrt::box_value(res::GetString(drums ? L"NoteFieldDrumHelp" : L"NoteFieldHelp")));
        state->Box = winrt::make_weak(box);
        show();

        box.GotFocus([weak, state, drums, commit](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto s = weak.get();
                if (!s) { return; }
                s->m_noteField = state->Box;
                s->m_finishNoteField = [weak, state, drums, commit]()
                {
                    auto view = weak.get();
                    auto field = state->Box.get();
                    if (!view || !field) { return seq::CommandStale(seq::StaleReason::ObjectGone); }
                    auto value = seq::ParseNoteField(std::wstring_view{ field.Text() }, drums, view->App().DrumNames());
                    if (!value || state->Listening) { return seq::CommandNotAvailable(L"ClipEditorFinishField"); }
                    commit(*value, false);
                    return seq::CommandDone();
                };
                if (auto const underline = state->Underline.get())
                {
                    underline.Visibility(xaml::Visibility::Visible);
                }

                sender.as<controls::TextBox>().SelectAll();

                if (state->Spec.Focused)
                {
                    state->Spec.Focused();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to focus a note.")
        });

        box.LostFocus([state, show, commit, drums, weak](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                if (auto const underline = state->Underline.get())
                {
                    underline.Visibility(xaml::Visibility::Collapsed);
                }

                auto s = weak.get();

                if (!s || state->Listening)
                {
                    return;
                }

                auto const parsed = seq::ParseNoteField(std::wstring_view{ sender.as<controls::TextBox>().Text() }, drums, s->App().DrumNames());

                if (parsed.has_value())
                {
                    commit(*parsed, false);
                }
                else
                {
                    show();
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to read a note.")
        });

        box.PreviewKeyDown([state, show, commit, drums, weak, textFor](foundation::IInspectable const& sender, input::KeyRoutedEventArgs const& args)
        {
            try
            {
                using winrt::Windows::System::VirtualKey;
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                auto const box = sender.as<controls::TextBox>();
                auto const typed = seq::ParseNoteField(std::wstring_view{ box.Text() }, drums, s->App().DrumNames());

                auto const step = [&](int32_t by)
                {
                    commit(seq::MoveNote(typed.value_or(state->Value), by), true);
                    box.SelectAll();
                    args.Handled(true);
                };

                switch (args.Key())
                {
                case VirtualKey::Up:
                    step(1);
                    break;

                case VirtualKey::Down:
                    step(-1);
                    break;

                case VirtualKey::PageUp:
                    step(12);
                    break;

                case VirtualKey::PageDown:
                    step(-12);
                    break;

                case VirtualKey::Enter:
                    if (typed.has_value())
                    {
                        commit(*typed, true);
                        box.SelectAll();
                    }
                    else
                    {
                        show();
                        Announce(box, res::GetString(drums ? L"NoteFieldNotADrum" : L"NoteFieldNotANote"));
                    }

                    args.Handled(true);
                    break;

                case VirtualKey::Escape:
                    if (state->Listening)
                    {
                        s->App().StopNoteListen();
                        args.Handled(true);
                    }
                    else if (std::wstring_view{ box.Text() } != textFor(state->Value))
                    {
                        show();
                        box.SelectAll();
                        args.Handled(true);
                    }

                    break;

                default:
                    break;
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to change a note.")
        });

        RefocusIfAsked(box, key);

        if (spec.FocusFirst)
        {
            box.Loaded([](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    sender.as<controls::TextBox>().Focus(xaml::FocusState::Programmatic);
                }
                catch (...)
                {
                }
            });
        }

        // ---- the keyboard or drum list

        auto const showKeyboard = [weak, state, commit, textFor](xaml::FrameworkElement const& anchor)
        {
            auto s = weak.get();

            if (!s)
            {
                return;
            }

            auto picker = std::make_shared<PickerState>();
            picker->First = seq::PickerFirstNote(state->Value);
            picker->Cursor = state->Value;

            controls::Flyout flyout{};
            auto const secondary = s->App().BrushFor(s->App().m_palette.Text3);

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Width(PickerWidth);

            controls::Grid top{};

            for (auto const width : { xaml::GridLengthHelper::Auto(), xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto() })
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                top.ColumnDefinitions().Append(column);
            }

            auto const arrow = [](wchar_t const* glyph, wchar_t const* nameKey)
            {
                controls::Button button{};
                button.Content(winrt::box_value(winrt::hstring{ glyph }));
                button.FontFamily(media::FontFamily{ L"Segoe Fluent Icons" });
                button.FontSize(11);
                button.Width(30);
                button.Height(26);
                button.MinHeight(0);
                button.Padding(xaml::Thickness{ 0 });
                automation::AutomationProperties::SetName(button, res::GetString(nameKey));
                controls::ToolTipService::SetToolTip(button, winrt::box_value(res::GetString(nameKey)));
                return button;
            };

            auto lower = arrow(L"\uE76B", L"NoteFieldOctaveDown");
            top.Children().Append(lower);

            auto title = Text(winrt::hstring{}, s->App().BrushFor(s->App().m_palette.Text), 12);
            title.HorizontalAlignment(xaml::HorizontalAlignment::Center);
            controls::Grid::SetColumn(title, 1);
            top.Children().Append(title);

            auto higher = arrow(L"\uE76C", L"NoteFieldOctaveUp");
            controls::Grid::SetColumn(higher, 2);
            top.Children().Append(higher);
            panel.Children().Append(top);

            canvasXaml::CanvasControl keys{};
            keys.ClearColor(winrt::Microsoft::UI::Colors::Transparent());
            keys.Width(PickerWidth);
            keys.Height(PickerHeight);
            keys.IsTabStop(true);
            keys.UseSystemFocusVisuals(true);
            controls::ToolTipService::SetToolTip(keys, winrt::box_value(res::GetString(L"NoteFieldPickerHelp")));
            automation::AutomationProperties::SetHelpText(keys, res::GetString(L"NoteFieldPickerKeysHelp"));
            panel.Children().Append(keys);

            controls::Grid bottom{};

            for (auto const width : { xaml::GridLengthHelper::Auto(), xaml::GridLength{ 1, xaml::GridUnitType::Star } })
            {
                controls::ColumnDefinition column{};
                column.Width(width);
                bottom.ColumnDefinitions().Append(column);
            }

            auto current = Text(winrt::hstring{}, s->App().BrushFor(s->App().m_palette.Text), 12);
            bottom.Children().Append(current);

            auto help = Text(res::GetString(L"NoteFieldPickerHelp"), secondary, 11);
            help.HorizontalAlignment(xaml::HorizontalAlignment::Right);
            controls::Grid::SetColumn(help, 1);
            bottom.Children().Append(help);
            panel.Children().Append(bottom);

            // Held weakly: the keyboard's own handlers keep this.
            auto const refresh = [picker, titleRef = winrt::make_weak(title), keysRef = winrt::make_weak(keys), currentRef = winrt::make_weak(current), textFor](bool announce)
            {
                auto const title = titleRef.get();
                auto const keys = keysRef.get();
                auto const current = currentRef.get();

                if (title == nullptr || keys == nullptr || current == nullptr)
                {
                    return;
                }

                auto const last = seq::PickerLastNote(picker->First);
                title.Text(res::FormatString(L"NoteFieldOctavesFormat", midiapp::middlec::NoteOctave(picker->First), midiapp::middlec::NoteOctave(last)));

                auto const text = textFor(static_cast<uint8_t>(picker->Cursor));
                current.Text(winrt::hstring{ text });
                automation::AutomationProperties::SetName(keys, res::FormatString(L"NoteFieldPickerNameFormat", text));
                keys.Invalidate();

                if (announce)
                {
                    Announce(keys, winrt::hstring{ text });
                }
            };

            auto const moveCursor = [picker, refresh](int32_t note)
            {
                picker->Cursor = std::clamp(note, 0, 127);

                if (picker->Cursor < picker->First || picker->Cursor > seq::PickerLastNote(picker->First))
                {
                    picker->First = seq::PickerFirstNote(static_cast<uint8_t>(picker->Cursor));
                }

                refresh(true);
            };

            auto const choose = [commit, flyoutRef = winrt::make_weak(flyout)](int32_t note)
            {
                if (auto const shown = flyoutRef.get())
                {
                    shown.Hide();
                }

                if (note >= 0 && note <= 127)
                {
                    commit(static_cast<uint8_t>(note), true);
                }
            };

            lower.Click([picker, refresh](auto&&, auto&&)
            {
                picker->First = static_cast<uint8_t>(std::max(0, picker->First - 12));
                refresh(false);
            });

            higher.Click([picker, refresh](auto&&, auto&&)
            {
                picker->First = static_cast<uint8_t>(std::min(120, picker->First + 12));
                refresh(false);
            });

            keys.Draw([weak, picker, state](canvasXaml::CanvasControl const& sender, canvasXaml::CanvasDrawEventArgs const& args)
            {
                try
                {
                    if (auto s = weak.get())
                    {
                        auto const chosen = static_cast<int32_t>(state->Value);
                        DrawPianoKeys(args.DrawingSession(), s->App().m_palette, picker->First, seq::PickerLastNote(picker->First),
                            static_cast<float>(sender.ActualWidth()), static_cast<float>(sender.ActualHeight()),
                            [chosen](int32_t note) { return note == chosen; }, picker->Focused ? picker->Cursor : -1);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to draw the keyboard.")
            });

            keys.GotFocus([picker](foundation::IInspectable const& sender, auto&&)
            {
                picker->Focused = true;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            });

            keys.LostFocus([picker](foundation::IInspectable const& sender, auto&&)
            {
                picker->Focused = false;
                sender.as<canvasXaml::CanvasControl>().Invalidate();
            });

            keys.PointerPressed([weak, picker, refresh, choose](foundation::IInspectable const& sender, input::PointerRoutedEventArgs const& args)
            {
                try
                {
                    auto const canvas = sender.as<canvasXaml::CanvasControl>();
                    auto const at = args.GetCurrentPoint(canvas).Position();
                    auto const note = seq::PianoKeyAt(picker->First, seq::PickerLastNote(picker->First),
                        static_cast<float>(canvas.ActualWidth()), static_cast<float>(canvas.ActualHeight()), at.X, at.Y);
                    args.Handled(true);

                    if (note < 0)
                    {
                        return;
                    }

                    // Shift hears it first; a plain click chooses it.
                    if (ShiftDown())
                    {
                        picker->Cursor = note;
                        refresh(false);

                        if (auto s = weak.get())
                        {
                            s->PreviewNote(static_cast<uint8_t>(note));
                        }

                        return;
                    }

                    choose(note);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to pick a note.")
            });

            keys.KeyDown([weak, picker, moveCursor, choose](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    switch (args.Key())
                    {
                    case VirtualKey::Left:
                        moveCursor(picker->Cursor - 1);
                        break;

                    case VirtualKey::Right:
                        moveCursor(picker->Cursor + 1);
                        break;

                    case VirtualKey::Up:
                    case VirtualKey::PageUp:
                        moveCursor(picker->Cursor + 12);
                        break;

                    case VirtualKey::Down:
                    case VirtualKey::PageDown:
                        moveCursor(picker->Cursor - 12);
                        break;

                    case VirtualKey::Space:
                        if (auto s = weak.get())
                        {
                            s->PreviewNote(static_cast<uint8_t>(picker->Cursor));
                        }

                        break;

                    case VirtualKey::Enter:
                        choose(picker->Cursor);
                        break;

                    default:
                        return;
                    }

                    args.Handled(true);
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to pick a note.")
            });

            flyout.Opened([keys](auto&&, auto&&)
            {
                keys.Focus(xaml::FocusState::Programmatic);
            });

            refresh(false);
            flyout.Content(panel);
            flyout.ShowAt(anchor);
        };

        auto const showDrums = [weak, state, commit](xaml::FrameworkElement const& anchor)
        {
            auto s = weak.get();

            if (!s)
            {
                return;
            }

            auto const names = s->App().DrumNames();
            auto const text = s->App().BrushFor(s->App().m_palette.Text);
            auto const secondary = s->App().BrushFor(s->App().m_palette.Text3);
            auto const chosen = state->Value;

            controls::Flyout flyout{};

            controls::StackPanel panel{};
            panel.Spacing(8);
            panel.Width(300);

            controls::TextBox find{};
            find.PlaceholderText(res::GetString(L"NoteFieldFindDrum"));
            find.IsSpellCheckEnabled(false);
            find.MaxLength(64);
            automation::AutomationProperties::SetName(find, res::GetString(L"NoteFieldFindDrum"));
            panel.Children().Append(find);

            controls::ListView list{};
            list.Height(320);
            list.SelectionMode(controls::ListViewSelectionMode::Single);
            list.IsItemClickEnabled(true);
            automation::AutomationProperties::SetName(list, res::GetString(L"NoteFieldDrumList"));
            panel.Children().Append(list);

            panel.Children().Append(Text(res::GetString(L"NoteFieldDrumsPickerHelp"), secondary, 11));

            auto const fill = [list, names, text, secondary, chosen](std::wstring_view typed)
            {
                list.Items().Clear();
                auto const found = seq::FindDrums(typed, names);

                for (uint8_t group = 0; group < ::midisequencer::DrumGroupCount; ++group)
                {
                    auto headed{ false };

                    for (auto const number : found)
                    {
                        if (static_cast<uint8_t>(seq::GeneralMidiDrumGroup(number)) != group)
                        {
                            continue;
                        }

                        if (!headed)
                        {
                            headed = true;

                            controls::ListViewItem heading{};
                            auto title = Text(res::GetString(DrumGroupKeys[group]), secondary, 11);
                            title.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
                            heading.Content(title);
                            heading.IsEnabled(false);
                            heading.IsTabStop(false);
                            heading.MinHeight(24);
                            list.Items().Append(heading);
                        }

                        auto const drum = std::find_if(names.begin(), names.end(), [number](seq::DrumName const& candidate) { return candidate.Number == number; });
                        auto const name = drum != names.end() ? drum->Name : std::wstring{};

                        controls::Grid row{};
                        controls::ColumnDefinition nameColumn{};
                        nameColumn.Width(xaml::GridLength{ 1, xaml::GridUnitType::Star });
                        row.ColumnDefinitions().Append(nameColumn);
                        row.ColumnDefinitions().Append(controls::ColumnDefinition{});
                        row.ColumnDefinitions().GetAt(1).Width(xaml::GridLengthHelper::Auto());
                        row.Children().Append(Text(winrt::hstring{ name }, text, 12));

                        auto numberText = Text(winrt::hstring{ std::to_wstring(number) }, secondary, 12);
                        controls::Grid::SetColumn(numberText, 1);
                        row.Children().Append(numberText);
                        row.Tag(winrt::box_value(static_cast<int32_t>(number)));

                        controls::ListViewItem item{};
                        item.Content(row);
                        item.Tag(winrt::box_value(static_cast<int32_t>(number)));
                        item.MinHeight(28);
                        automation::AutomationProperties::SetName(item, winrt::hstring{ name + L" " + std::to_wstring(number) });
                        list.Items().Append(item);

                        if (number == chosen)
                        {
                            list.SelectedItem(item);
                        }
                    }
                }

                if (found.empty())
                {
                    controls::ListViewItem none{};
                    none.Content(Text(res::GetString(L"NoteFieldNoDrums"), secondary, 12));
                    none.IsEnabled(false);
                    list.Items().Append(none);
                }
            };

            auto const choose = [weak, commit, flyoutRef = winrt::make_weak(flyout)](int32_t number)
            {
                if (number < 0 || number > 127)
                {
                    return;
                }

                // Shift hears it first; a plain click chooses it.
                if (ShiftDown())
                {
                    if (auto s = weak.get())
                    {
                        s->PreviewNote(static_cast<uint8_t>(number));
                    }

                    return;
                }

                if (auto const shown = flyoutRef.get())
                {
                    shown.Hide();
                }

                commit(static_cast<uint8_t>(number), true);
            };

            fill(L"");

            find.TextChanged([fill](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    fill(std::wstring_view{ sender.as<controls::TextBox>().Text() });
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to find a drum.")
            });

            find.KeyDown([list, choose](foundation::IInspectable const&, input::KeyRoutedEventArgs const& args)
            {
                try
                {
                    using winrt::Windows::System::VirtualKey;

                    if (args.Key() != VirtualKey::Enter && args.Key() != VirtualKey::Down)
                    {
                        return;
                    }

                    for (auto const& item : list.Items())
                    {
                        auto const container = item.try_as<controls::ListViewItem>();

                        if (container != nullptr && container.IsEnabled() && TagNumber(container) >= 0)
                        {
                            if (args.Key() == VirtualKey::Enter)
                            {
                                choose(TagNumber(container));
                            }
                            else
                            {
                                container.Focus(xaml::FocusState::Keyboard);
                            }

                            args.Handled(true);
                            return;
                        }
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to pick a drum.")
            });

            list.ItemClick([choose](auto&&, controls::ItemClickEventArgs const& args)
            {
                try
                {
                    choose(TagNumber(args.ClickedItem()));
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to pick a drum.")
            });

            flyout.Opened([find, list](auto&&, auto&&)
            {
                try
                {
                    find.Focus(xaml::FocusState::Programmatic);

                    if (auto const selected = list.SelectedItem())
                    {
                        list.ScrollIntoView(selected);
                    }
                }
                catch (...)
                {
                }
            });

            flyout.Content(panel);
            flyout.ShowAt(anchor);
        };

        // ---- the buttons

        controls::Button keyboard{};
        ShapeFieldButton(keyboard, drums ? L"\uE8FD" : L"\uE765", divider);
        keyboard.IsEnabled(spec.Enabled);
        auto const keyboardName = res::FormatString(drums ? L"NoteFieldDrumListFormat" : L"NoteFieldKeyboardFormat", label);
        automation::AutomationProperties::SetName(keyboard, keyboardName);
        controls::ToolTipService::SetToolTip(keyboard, winrt::box_value(keyboardName));

        primitives::ToggleButton listen{};
        ShapeFieldButton(listen, L"\uE720", divider);
        listen.CornerRadius(xaml::CornerRadius{ 0, 3, 3, 0 });
        listen.IsEnabled(spec.Enabled);
        auto const listenName = res::FormatString(L"NoteFieldListenFormat", label);
        automation::AutomationProperties::SetName(listen, listenName);
        automation::AutomationProperties::SetHelpText(listen, res::GetString(L"NoteFieldListenHelp"));
        controls::ToolTipService::SetToolTip(listen, winrt::box_value(res::GetString(L"NoteFieldListenHelp")));
        state->Listen = winrt::make_weak(listen);

        // ---- the frame round them

        controls::Grid grid{};

        for (auto const width : { xaml::GridLength{ 1, xaml::GridUnitType::Star }, xaml::GridLengthHelper::Auto(), xaml::GridLengthHelper::Auto() })
        {
            controls::ColumnDefinition column{};
            column.Width(width);
            grid.ColumnDefinitions().Append(column);
        }

        grid.Children().Append(box);
        controls::Grid::SetColumn(keyboard, 1);
        grid.Children().Append(keyboard);
        controls::Grid::SetColumn(listen, 2);
        grid.Children().Append(listen);

        // The accent line under the box while it has the focus, as a text box has.
        controls::Border underline{};
        underline.Height(2);
        underline.VerticalAlignment(xaml::VerticalAlignment::Bottom);
        underline.Background(accent);
        underline.IsHitTestVisible(false);
        underline.Visibility(xaml::Visibility::Collapsed);
        grid.Children().Append(underline);
        state->Underline = winrt::make_weak(underline);

        controls::Border frame{};
        frame.Height(FieldHeight);
        frame.Width(spec.Width);
        frame.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        frame.CornerRadius(xaml::CornerRadius{ 4, 4, 4, 4 });
        frame.BorderThickness(xaml::Thickness{ 1 });
        frame.BorderBrush(stroke);
        frame.Background(App().ThemeBrush(L"SeqChipBrush"));
        frame.Child(grid);
        state->Frame = winrt::make_weak(frame);

        keyboard.Click([showKeyboard, showDrums, drums, frame = winrt::make_weak(frame)](auto&&, auto&&)
        {
            try
            {
                if (auto const anchor = frame.get())
                {
                    drums ? showDrums(anchor) : showKeyboard(anchor);
                }
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to show the note picker.")
        });

        listen.Click([weak, state, setListening, commit, textFor](foundation::IInspectable const& sender, auto&&)
        {
            try
            {
                auto s = weak.get();

                if (!s)
                {
                    return;
                }

                if (state->Listening)
                {
                    s->App().StopNoteListen();
                    return;
                }

                setListening(true);
                Announce(sender.as<xaml::UIElement>(), res::GetString(L"NoteFieldListeningAnnounce"));

                auto const button = winrt::make_weak(sender.as<primitives::ToggleButton>());

                s->m_ownedListenToken = s->App().StartNoteListen(s->TrackId(), [state, setListening, commit, textFor, button](uint8_t note)
                {
                    setListening(false);
                    commit(note, true);

                    if (auto const element = button.get())
                    {
                        Announce(element, res::FormatString(L"NoteFieldHeardFormat", textFor(note)));
                    }
                },
                [setListening, button]()
                {
                    setListening(false);

                    if (auto const element = button.get())
                    {
                        Announce(element, res::GetString(L"NoteFieldListenStopped"));
                    }
                });
            }
            MIDIAPP_CATCH_AND_LOG(L"Unable to listen for a key.")
        });

        // Esc stops listening wherever the focus is in the field.
        grid.KeyDown([weak, state](auto&&, input::KeyRoutedEventArgs const& args)
        {
            if (args.Key() == winrt::Windows::System::VirtualKey::Escape && state->Listening)
            {
                if (auto s = weak.get())
                {
                    s->App().StopNoteListen();
                    args.Handled(true);
                }
            }
        });

        if (!spec.Enabled)
        {
            frame.Opacity(0.45);
        }

        if (!spec.Header)
        {
            return frame;
        }

        controls::TextBlock header{};
        header.Text(spec.Label);
        header.Margin(xaml::Thickness{ 0, 0, 0, 8 });

        controls::StackPanel withHeader{};
        withHeader.Children().Append(header);
        withHeader.Children().Append(frame);
        return withHeader;
    }

    // ---------------------------------------------------------------- what it needs

    bool ClipEditorController::EditorPlaysDrums() const noexcept
    {
        auto const track = EditorTrack();

        if (track == nullptr)
        {
            return false;
        }

        if (track->Destination.Channel >= 0)
        {
            return track->Destination.Channel == 9;
        }

        // A track that keeps each message's channel plays the generator's own.
        auto const clip = seq::FindClip(App().m_doc, ClipId());
        return clip != nullptr && clip->Generator.has_value() && clip->Generator->Channel == 9;
    }

    std::vector<seq::DrumName> const& MainWindow::DrumNames()
    {
        if (m_drumNames.empty())
        {
            for (auto note = FirstDrumName; note <= LastDrumName; ++note)
            {
                m_drumNames.push_back(seq::DrumName{ note, std::wstring{ res::GetString(L"DrumName" + std::to_wstring(note)) } });
            }
        }

        return m_drumNames;
    }

    _Use_decl_annotations_
    void ClipEditorController::PreviewNote(uint8_t note) noexcept
    {
        try
        {
            if (m_previewNote >= 0)
            {
                AuditionNote(static_cast<uint8_t>(m_previewNote), false);
            }

            m_previewNote = note;
            AuditionNote(note, true);

            if (m_previewTimer == nullptr)
            {
                m_previewTimer = EditorQueue().CreateTimer();
                m_previewTimer.IsRepeating(false);
                m_previewTimer.Interval(PreviewTime);
                m_previewTimer.Tick([weak = WeakEditor()](auto&&, auto&&)
                {
                    if (auto s = weak.get(); s && s->m_previewNote >= 0)
                    {
                        s->AuditionNote(static_cast<uint8_t>(std::exchange(s->m_previewNote, -1)), false);
                    }
                });
            }

            m_previewTimer.Stop();
            m_previewTimer.Start();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a note.")
    }

    // ---------------------------------------------------------------- Listen

    _Use_decl_annotations_
    uint64_t MainWindow::StartNoteListen(std::wstring const& trackId, std::function<void(uint8_t)> heard, std::function<void()> ended) noexcept
    {
        try
        {
            StopNoteListen();

            std::vector<std::wstring> ids{};
            int8_t group{ -1 };
            uint16_t channels{ 0xFFFF };

            // The track's source when it has one, on its group and channels; otherwise any source.
            if (auto const track = seq::FindTrack(m_doc, trackId); track != nullptr && !track->Source.Endpoint.IsEmpty() && m_directory != nullptr)
            {
                if (auto id = m_directory->ResolveId(track->Source.Endpoint); !id.empty())
                {
                    ids.push_back(std::move(id));
                    group = track->Source.Group;
                    channels = track->Source.Channels;
                }
            }

            if (ids.empty() && m_directory != nullptr)
            {
                for (auto const& endpoint : m_directory->Snapshot())
                {
                    if (endpoint.Live.SourceGroupCount() > 0 && !endpoint.Live.EndpointDeviceId.empty() && ids.size() < MaximumListenSources)
                    {
                        ids.push_back(endpoint.Live.EndpointDeviceId);
                    }
                }
            }

            {
                std::scoped_lock guard{ m_inputLock };
                m_noteListenIds = std::move(ids);
                m_noteListenGroup = group;
                m_noteListenChannels = channels;
                ++m_noteListenToken;
            }

            m_noteListenHeard = std::move(heard);
            m_noteListenEnded = std::move(ended);

            if (m_noteListenTimer == nullptr)
            {
                m_noteListenTimer = DispatcherQueue().CreateTimer();
                m_noteListenTimer.IsRepeating(false);
                m_noteListenTimer.Interval(ListenTime);
                m_noteListenTimer.Tick([weak = get_weak()](auto&&, auto&&)
                {
                    if (auto s = weak.get())
                    {
                        s->StopNoteListen();
                    }
                });
            }

            m_noteListenTimer.Stop();
            m_noteListenTimer.Start();
            PrepareConnectionsAsync();
            return m_noteListenToken;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to listen for a key.")
        StopNoteListen();
        return 0;
    }

    void MainWindow::StopNoteListen() noexcept
    {
        try
        {
            auto listening{ false };

            {
                std::scoped_lock guard{ m_inputLock };
                listening = !m_noteListenIds.empty() || m_noteListenEnded != nullptr;
                m_noteListenIds.clear();
                ++m_noteListenToken;
            }

            if (m_noteListenTimer != nullptr)
            {
                m_noteListenTimer.Stop();
            }

            m_noteListenHeard = nullptr;
            auto const ended = std::exchange(m_noteListenEnded, nullptr);

            if (ended)
            {
                ended();
            }

            if (listening)
            {
                PrepareConnectionsAsync();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to stop listening for a key.")
    }

    _Use_decl_annotations_
    void MainWindow::NoteListenHeard(uint64_t token, uint8_t note) noexcept
    {
        try
        {
            {
                std::scoped_lock guard{ m_inputLock };

                if (token != m_noteListenToken)
                {
                    return;
                }

                m_noteListenIds.clear();
                ++m_noteListenToken;
            }

            if (m_noteListenTimer != nullptr)
            {
                m_noteListenTimer.Stop();
            }

            m_noteListenEnded = nullptr;
            auto const heard = std::exchange(m_noteListenHeard, nullptr);

            if (heard)
            {
                heard(note);
            }

            PrepareConnectionsAsync();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the key played.")
    }

    _Use_decl_annotations_
    void MainWindow::HearNoteListen(std::wstring const& endpointId, uint32_t const* words, uint8_t wordCount) noexcept
    {
        // On the service's thread. Quick, and nothing here touches XAML.
        try
        {
            auto const heard = seq::NoteOnIn(words, wordCount);

            if (!heard.has_value())
            {
                return;
            }

            uint64_t token{ 0 };

            {
                std::scoped_lock guard{ m_inputLock };

                if (m_noteListenIds.empty() ||
                    (m_noteListenGroup >= 0 && heard->Group != static_cast<uint8_t>(m_noteListenGroup)) ||
                    (m_noteListenChannels & (1u << heard->Channel)) == 0)
                {
                    return;
                }

                auto const matches = std::any_of(m_noteListenIds.begin(), m_noteListenIds.end(), [&endpointId](std::wstring const& id)
                {
                    try
                    {
                        return midiapp::EndpointIdsMatch(winrt::hstring{ id }, winrt::hstring{ endpointId });
                    }
                    catch (...)
                    {
                        return false;
                    }
                });

                if (!matches)
                {
                    return;
                }

                // Only the first key counts.
                m_noteListenIds.clear();
                token = m_noteListenToken;
            }

            if (m_uiQueue != nullptr)
            {
                m_uiQueue.TryEnqueue([weak = get_weak(), token, note = heard->Number]()
                {
                    if (auto s = weak.get())
                    {
                        s->NoteListenHeard(token, note);
                    }
                });
            }
        }
        catch (...)
        {
        }
    }

    std::vector<std::wstring> MainWindow::NoteListenSources()
    {
        std::scoped_lock guard{ m_inputLock };
        return m_noteListenIds;
    }

    // ---------------------------------------------------------------- the focus after a rebuild

    _Use_decl_annotations_
    void ClipEditorController::AskToRefocus(std::wstring const& key) noexcept
    {
        try
        {
            m_refocusKey = key;
            m_refocusAsked = std::chrono::steady_clock::now();
        }
        catch (...)
        {
        }
    }

    _Use_decl_annotations_
    void ClipEditorController::RefocusIfAsked(controls::Control const& control, std::wstring const& key) noexcept
    {
        try
        {
            if (m_refocusKey.empty() || m_refocusKey != key || std::chrono::steady_clock::now() - m_refocusAsked > RefocusTime)
            {
                return;
            }

            m_refocusKey.clear();

            control.Loaded([](foundation::IInspectable const& sender, auto&&)
            {
                try
                {
                    sender.as<controls::Control>().Focus(xaml::FocusState::Keyboard);
                }
                catch (...)
                {
                }
            });
        }
        catch (...)
        {
        }
    }
}
