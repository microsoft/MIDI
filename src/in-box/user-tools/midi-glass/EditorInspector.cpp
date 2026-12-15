// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The inspector. Nothing here is modal: it always reflects the selection, and an empty
// selection shows the page's own properties rather than going blank.

#include "pch.h"
#include "EditorWindow.xaml.h"

#include "StringResources.h"
#include "ControlFactory.h"
#include "FontCatalog.h"
#include "MackieControl.h"
#include "SurfaceColors.h"
#include "HexText.h"
#include "PadGrid.h"
#include "EditorPadGridKeys.h"
#include "DeviceChoices.h"

#include <format>

namespace resources = ::midiglass::resources;

namespace winrt::midiglass::implementation
{
    namespace
    {
        namespace shapes = ::winrt::Microsoft::UI::Xaml::Shapes;

        // The order the two combo boxes offer, and what each index means. Written once so the
        // index a combo hands back is never guessed at.
        constexpr glass::ControlKind KindOrder[]
        {
            glass::ControlKind::Knob,
            glass::ControlKind::Turntable,
            glass::ControlKind::Fader,
            glass::ControlKind::Wheel,
            glass::ControlKind::Pad,
            glass::ControlKind::Button,
            glass::ControlKind::Toggle,
            glass::ControlKind::Switch,
            glass::ControlKind::XYPad,
            glass::ControlKind::Joystick,
            glass::ControlKind::Ribbon,
            glass::ControlKind::PianoKeyboard,
            glass::ControlKind::NotePads,
            glass::ControlKind::HexPads,
            glass::ControlKind::Fretboard,
            glass::ControlKind::BeatClock,
            glass::ControlKind::Lfo,
            glass::ControlKind::Steps,
            glass::ControlKind::TimeDisplay,
            glass::ControlKind::Meter,
            glass::ControlKind::Lamp,
            glass::ControlKind::Readout,
            glass::ControlKind::Label,
            glass::ControlKind::Image,
            glass::ControlKind::PageTab,
            glass::ControlKind::Panel,
            glass::ControlKind::Line,
        };

        constexpr wchar_t const* KindResourceKeys[]
        {
            L"PaletteKnob", L"PaletteTurntable", L"PaletteFader", L"PaletteWheel", L"PalettePad", L"PaletteButton",
            L"PaletteToggle", L"PaletteSwitch", L"PaletteXYPad", L"PaletteJoystick", L"PaletteRibbon",
            L"PaletteKeyboard", L"PaletteNotePads", L"PaletteHexPads", L"PaletteFretboard", L"PaletteBeatClock",
            L"PaletteLfo",
            L"PaletteSteps",
            L"PaletteTimeDisplay",
            L"PaletteMeter", L"PaletteLamp", L"PaletteReadout",
            L"PaletteLabel", L"PaletteImage", L"PalettePageTab", L"PalettePanel", L"PaletteLine",
        };

        static_assert(std::size(KindOrder) == std::size(KindResourceKeys));

        constexpr glass::MessageTrigger TriggerOrder[]
        {
            glass::MessageTrigger::Changes,
            glass::MessageTrigger::TurnsOn,
            glass::MessageTrigger::TurnsOff,
            glass::MessageTrigger::Touched,
            glass::MessageTrigger::Released,
        };

        constexpr wchar_t const* TriggerResourceKeys[]
        {
            L"TriggerChanges", L"TriggerTurnsOn", L"TriggerTurnsOff", L"TriggerTouched", L"TriggerReleased",
        };

        constexpr glass::MessageKind MessageKindOrder[]
        {
            glass::MessageKind::ControlChange,
            glass::MessageKind::Note,
            glass::MessageKind::ProgramChange,
            glass::MessageKind::PitchBend,
            glass::MessageKind::ChannelPressure,
            glass::MessageKind::PerNoteController,
            glass::MessageKind::AssignablePerNoteController,
            glass::MessageKind::RegisteredController,
            glass::MessageKind::AssignedController,
            glass::MessageKind::SystemExclusive,
            glass::MessageKind::RawUmp,
            glass::MessageKind::Sequence,
            glass::MessageKind::GoToPage,
            glass::MessageKind::PadGrid,
        };

        constexpr wchar_t const* MessageKindResourceKeys[]
        {
            L"MessageControlChange", L"MessageNote", L"MessageProgramChange", L"MessagePitchBend",
            L"MessageChannelPressure", L"MessagePerNoteController", L"MessageAssignablePerNoteController",
            L"MessageRegisteredController", L"MessageAssignedController", L"MessageSystemExclusive", L"MessageRawUmp",
            L"MessageSequence", L"MessageGoToPage", L"MessagePadGrid",
        };

        static_assert(std::size(MessageKindOrder) == std::size(MessageKindResourceKeys));

        // The per-note controllers MIDI 2.0 registers. Most mean what the control change of the
        // same number means; 3 is the note's pitch.
        struct PerNoteControllerName
        {
            uint32_t Number{ 0 };
            wchar_t const* Key{ nullptr };
        };

        constexpr PerNoteControllerName RegisteredPerNoteControllers[]
        {
            { 1, L"PerNoteModulation" },
            { 2, L"PerNoteBreath" },
            { 3, L"PerNotePitch" },
            { 7, L"PerNoteVolume" },
            { 8, L"PerNoteBalance" },
            { 10, L"PerNotePan" },
            { 11, L"PerNoteExpression" },
            { 70, L"PerNoteSoundVariation" },
            { 71, L"PerNoteTimbre" },
            { 72, L"PerNoteReleaseTime" },
            { 73, L"PerNoteAttackTime" },
            { 74, L"PerNoteBrightness" },
            { 75, L"PerNoteDecayTime" },
            { 76, L"PerNoteVibratoRate" },
            { 77, L"PerNoteVibratoDepth" },
            { 78, L"PerNoteVibratoDelay" },
            { 91, L"PerNoteReverb" },
            { 93, L"PerNoteChorus" },
        };

        winrt::hstring DescribePerNoteController(_In_ glass::MessageKind kind, _In_ uint32_t controller)
        {
            if (kind == glass::MessageKind::AssignablePerNoteController)
            {
                return resources::GetString(L"PerNoteCaptionAssignable");
            }

            for (auto const& entry : RegisteredPerNoteControllers)
            {
                if (entry.Number == controller)
                {
                    return resources::GetString(entry.Key);
                }
            }

            return resources::GetString(L"PerNoteCaptionUnnamed");
        }

        // The overrides, in the order the comp lists them. "Use the theme" is first, because it
        // is what almost every control stays at.
        constexpr glass::LabelPlacementOverride LabelPlacedOrder[]
        {
            glass::LabelPlacementOverride::UseTheme,
            glass::LabelPlacementOverride::Above,
            glass::LabelPlacementOverride::Below,
            glass::LabelPlacementOverride::InsideTop,
            glass::LabelPlacementOverride::InsideTopLeft,
            glass::LabelPlacementOverride::InsideCenter,
            glass::LabelPlacementOverride::InsideBottom,
            glass::LabelPlacementOverride::VerticalLeft,
            glass::LabelPlacementOverride::VerticalRight,
            glass::LabelPlacementOverride::Custom,
            glass::LabelPlacementOverride::None,
        };

        constexpr wchar_t const* LabelPlacedResourceKeys[]
        {
            L"LabelPlacedTheme", L"LabelPlacedAbove", L"LabelPlacedBelow",
            L"LabelPlacedInsideTop", L"LabelPlacedInsideTopLeft", L"LabelPlacedInsideCenter", L"LabelPlacedInsideBottom",
            L"LabelPlacedVerticalLeft", L"LabelPlacedVerticalRight",
            L"LabelPlacedCustom", L"LabelPlacedNone",
        };

        static_assert(std::size(LabelPlacedOrder) == std::size(LabelPlacedResourceKeys));

        constexpr glass::ShowValueOverride ShowValueOrder[]
        {
            glass::ShowValueOverride::UseTheme,
            glass::ShowValueOverride::WhileTouched,
            glass::ShowValueOverride::Always,
            glass::ShowValueOverride::Never,
        };

        constexpr wchar_t const* ShowValueResourceKeys[]
        {
            L"ShowValueTheme", L"ShowValueWhileTouched", L"ShowValueAlways", L"ShowValueNever",
        };

        static_assert(std::size(ShowValueOrder) == std::size(ShowValueResourceKeys));

        constexpr glass::ControlStyleOverride StyleOrder[]
        {
            glass::ControlStyleOverride::Plate,
            glass::ControlStyleOverride::Outline,
            glass::ControlStyleOverride::Solid,
            glass::ControlStyleOverride::Bare,
        };

        template <typename T, size_t N>
        int32_t IndexOf(T const (&values)[N], _In_ T value) noexcept
        {
            for (size_t index = 0; index < N; ++index)
            {
                if (values[index] == value)
                {
                    return static_cast<int32_t>(index);
                }
            }

            return 0;
        }

        // What the Font button has been set to, in one line. Everything left at the theme's
        // value says so rather than being listed, because a caption that always reads the same
        // tells nobody anything.
        winrt::hstring DescribeLabelFont(_In_ glass::LabelStyle const& style)
        {
            std::vector<std::wstring> parts{};

            if (!style.FontFamily.empty())
            {
                parts.push_back(::midiapp::fonts::IsInstalled(style.FontFamily)
                    ? style.FontFamily
                    : std::wstring{ resources::FormatString(L"FontMissingFormat", style.FontFamily) });
            }
            if (style.FontSize > 0.0) { parts.push_back(std::to_wstring(static_cast<int32_t>(style.FontSize)) + L" px"); }
            if (style.FontWeight > 0) { parts.push_back(std::to_wstring(style.FontWeight)); }
            if (style.Italic) { parts.push_back(std::wstring{ resources::GetString(L"FontItalic") }); }
            if (style.Underline) { parts.push_back(std::wstring{ resources::GetString(L"FontUnderline") }); }
            if (!style.Color.empty()) { parts.push_back(style.Color); }
            if (!style.Wrap) { parts.push_back(std::wstring{ resources::GetString(L"FontNoWrap") }); }
            if (style.HasBox()) { parts.push_back(std::wstring{ resources::GetString(L"FontCustomBox") }); }

            if (parts.empty())
            {
                return resources::GetString(L"FontAllFromTheme");
            }

            std::wstring text{};

            for (auto const& part : parts)
            {
                if (!text.empty()) { text += L" · "; }
                text += part;
            }

            return winrt::hstring{ text };
        }

        winrt::Windows::UI::Color ToColor(_In_ glass::ThemeColor const& color) noexcept
        {
            return winrt::Windows::UI::ColorHelper::FromArgb(255, color.R, color.G, color.B);
        }

        std::wstring FormatNumber(_In_ double value)
        {
            return std::to_wstring(static_cast<int32_t>(std::lround(value)));
        }

        // Text, a picture and a frame are not driven by anything, and nothing about them changes
        // over time either, so they have nothing to listen for and no behavior to set.
        bool IsPassive(_In_ glass::ControlKind kind) noexcept
        {
            return kind == glass::ControlKind::Label ||
                kind == glass::ControlKind::Image ||
                kind == glass::ControlKind::Panel ||
                kind == glass::ControlKind::Line;
        }

        double ParseNumber(_In_ winrt::hstring const& text, _In_ double fallback) noexcept
        {
            try
            {
                size_t consumed{ 0 };
                auto const parsed = std::stod(std::wstring{ text }, &consumed);

                return consumed == 0 ? fallback : parsed;
            }
            catch (...)
            {
                return fallback;
            }
        }

        winrt::hstring MackieFunctionName(_In_ uint32_t function)
        {
            auto const text = glass::DescribeMackieFunction(function);

            if (text.ResourceKey == nullptr)
            {
                return resources::GetString(L"MessageRowPickFunction");
            }

            return text.Number > 0
                ? resources::FormatString(text.ResourceKey, std::to_wstring(text.Number))
                : resources::GetString(text.ResourceKey);
        }

        // A page change or a sequence goes nowhere, so its device, if it kept one, says nothing.
        glass::DeviceProtocol RowProtocol(
            _In_ glass::LayoutDocument const& document,
            _In_ glass::ControlMessage const& message) noexcept
        {
            return glass::SendsToADevice(message.Kind)
                ? document.ProtocolOf(message.DeviceName)
                : glass::DeviceProtocol::Midi2;
        }
    }

    void EditorWindow::BuildInspectorChoices()
    {
        try
        {
            BuildControlPropertyChoices();

            for (auto const* const key : KindResourceKeys)
            {
                ::midiapp::AppendChoice(KindCombo().Items(), resources::GetString(key));
            }

            for (auto const* const key : LabelPlacedResourceKeys)
            {
                ::midiapp::AppendChoice(LabelPlacedCombo().Items(), resources::GetString(key));
            }

            for (auto const* const key : ShowValueResourceKeys)
            {
                ::midiapp::AppendChoice(ShowValueCombo().Items(), resources::GetString(key));
            }

            for (auto const* const key : TriggerResourceKeys)
            {
                ::midiapp::AppendChoice(TriggerCombo().Items(), resources::GetString(key));
            }

            ::midiapp::AppendChoice(GroupCombo().Items(), resources::GetString(L"GroupAll"));

            for (int32_t channel = 1; channel <= 16; ++channel)
            {
                auto const name = resources::FormatString(L"ChannelNumberFormat", std::to_wstring(channel));

                ::midiapp::AppendChoice(ChannelCombo().Items(), name);
                ::midiapp::AppendChoice(ManySendChannelCombo().Items(), name);
                ::midiapp::AppendChoice(ManyListenChannelCombo().Items(), name);
            }

            // Listening takes any group, or one of all sixteen: what arrives is not limited to
            // the groups a device declares for sending.
            ::midiapp::AppendChoice(ManyListenGroupCombo().Items(), resources::GetString(L"GroupAny"));

            for (int32_t group = 1; group <= glass::MaximumGroupCount; ++group)
            {
                ::midiapp::AppendChoice(ManyListenGroupCombo().Items(), 
                    resources::FormatString(L"GroupNumberFormat", std::to_wstring(group)));
            }

            for (auto const* const key : { L"PickupJump", L"PickupCatch", L"PickupRelative" })
            {
                ::midiapp::AppendChoice(PickupCombo().Items(), resources::GetString(key));
            }

            // The registered per-note controllers by name. Picking one fills in its number.
            auto weak = get_weak();

            for (auto const& entry : RegisteredPerNoteControllers)
            {
                controls::MenuFlyoutItem item{};

                item.Text(resources::FormatString(
                    L"PerNoteChoiceFormat", std::to_wstring(entry.Number), std::wstring{ resources::GetString(entry.Key) }));

                auto const number = entry.Number;

                item.Click([weak, number](auto&&, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            strong->SetPerNoteController(number);
                        }
                    });

                PerNoteControllerMenu().Items().Append(item);
            }

            // Six hue slots, the theme's one neutral where it has one, and a color of this
            // control's own. A control stores a slot rather than a color, which is what makes
            // changing theme a six color operation instead of a redesign.
            RefreshHueSwatches();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to build the inspector choices.")
    }

    // Rebuilt rather than recolored, because a theme can arrive with a neutral where the last
    // one had none. Called on every theme change: before this the swatches kept the previous
    // theme's six colors and a customer picked from a palette that was no longer there.
    void EditorWindow::RefreshHueSwatches()
    {
        try
        {
            if (HueSlotHost() == nullptr)
            {
                return;
            }

            HueSlotHost().Items().Clear();

            // The swatch is the whole tile rather than a small square inside a button, because
            // the comp's row of color is the thing being chosen; a button around it is chrome
            // that pushes six swatches wider than the pane.
            for (int32_t slot = 0; slot < glass::HueSlotCount; ++slot)
            {
                controls::Button swatch{};

                swatch.Width(26);
                swatch.Height(26);
                swatch.MinWidth(0);
                swatch.Padding({ 0, 0, 0, 0 });
                swatch.CornerRadius({ 5, 5, 5, 5 });
                swatch.BorderThickness({ 0, 0, 0, 0 });
                swatch.Background(media::SolidColorBrush(
                    ToColor(m_theme.HueSlots[static_cast<size_t>(slot)])));
                swatch.Tag(box_value(slot));

                xaml::Automation::AutomationProperties::SetName(swatch, resources::FormatString(
                    L"HueSlotAccessibleFormat", std::to_wstring(slot + 1)));

                swatch.Click({ this, &EditorWindow::OnHueSlotClick });

                HueSlotHost().Items().Append(swatch);
            }

            // The seventh, and it is the absence of a color. Only offered by a theme that has
            // one, because on the others it would be a swatch that does nothing.
            if (glass::HasNeutralColor(m_theme))
            {
                controls::Button neutral{};

                neutral.Width(26);
                neutral.Height(26);
                neutral.MinWidth(0);
                neutral.Padding({ 0, 0, 0, 0 });
                neutral.CornerRadius({ 5, 5, 5, 5 });
                neutral.BorderThickness({ 0, 0, 0, 0 });
                neutral.Background(media::SolidColorBrush(ToColor(m_theme.NeutralColor)));
                neutral.Tag(box_value(glass::NeutralSlot));

                xaml::Automation::AutomationProperties::SetName(
                    neutral, resources::GetString(L"HueSlotNeutralName"));

                controls::ToolTipService::SetToolTip(
                    neutral, box_value(resources::GetString(L"HueSlotNeutralName")));

                neutral.Click({ this, &EditorWindow::OnHueSlotClick });

                HueSlotHost().Items().Append(neutral);
            }

            // A color of this control's own, outside the theme. Last, and drawn as a spectrum,
            // because it is the one choice that will not move when the theme changes.
            {
                controls::Button custom{};

                custom.Width(26);
                custom.Height(26);
                custom.MinWidth(0);
                custom.Padding({ 0, 0, 0, 0 });
                custom.CornerRadius({ 5, 5, 5, 5 });
                custom.BorderThickness({ 0, 0, 0, 0 });
                custom.Tag(box_value(glass::LiteralHue));
                custom.IsEnabled(false);

                media::LinearGradientBrush spectrum{};

                spectrum.StartPoint({ 0.0, 0.0 });
                spectrum.EndPoint({ 1.0, 1.0 });

                constexpr uint32_t wheel[]{ 0xFF4D4D, 0xFFE04D, 0x5BE87F, 0x4CE0FF, 0x6B7BFF, 0xFF6BD6 };

                for (size_t i = 0; i < std::size(wheel); ++i)
                {
                    media::GradientStop stop{};

                    stop.Offset(static_cast<double>(i) / (std::size(wheel) - 1));
                    stop.Color(winrt::Windows::UI::ColorHelper::FromArgb(
                        255,
                        static_cast<uint8_t>((wheel[i] >> 16) & 0xFF),
                        static_cast<uint8_t>((wheel[i] >> 8) & 0xFF),
                        static_cast<uint8_t>(wheel[i] & 0xFF)));

                    spectrum.GradientStops().Append(stop);
                }

                custom.Background(spectrum);

                xaml::Automation::AutomationProperties::SetName(
                    custom, resources::GetString(L"HueSlotCustomName"));

                controls::ToolTipService::SetToolTip(
                    custom, box_value(resources::GetString(L"HueSlotCustomName")));

                HueSlotHost().Items().Append(custom);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to lay out the color swatches.")
    }

    glass::Control const* EditorWindow::SingleSelectedControl() const
    {
        auto const selected = m_editor.SelectedControls();

        return selected.size() == 1 ? selected[0] : nullptr;
    }

    std::vector<std::wstring> EditorWindow::EditTargets() const
    {
        std::vector<std::wstring> targets{};

        for (auto const* const control : m_editor.SelectedControls())
        {
            targets.push_back(control->Id);
        }

        return targets;
    }

    _Use_decl_annotations_
    void EditorWindow::SetManyEditMode(bool many)
    {
        auto const shown = many ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;

        // Things only one control can answer: its text, its kind, its own picture or keys.
        LabelBox().IsEnabled(!many);
        KindCombo().IsEnabled(!many);
        AspectLockToggle().IsEnabled(!many);
        PreviewHeading().Visibility(shown);
        PreviewHost().Visibility(shown);

        // One control's messages and what it listens for, or where several send and listen.
        auto const several = many ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;

        MidiPanel().Visibility(shown);
        ManySendPanel().Visibility(several);
        MidiInPanel().Visibility(shown);
        ManyListenPanel().Visibility(several);

        if (many)
        {
            TicksPanel().Visibility(xaml::Visibility::Collapsed);
            PicturePanel().Visibility(xaml::Visibility::Collapsed);
            LinePanel().Visibility(xaml::Visibility::Collapsed);
            SwitchPanel().Visibility(xaml::Visibility::Collapsed);
            ReadoutPanel().Visibility(xaml::Visibility::Collapsed);
            KeyboardPanel().Visibility(xaml::Visibility::Collapsed);
            PadGridPanel().Visibility(xaml::Visibility::Collapsed);
            FretboardPanel().Visibility(xaml::Visibility::Collapsed);
        }
    }

    // What several selected controls have in common. A setting they disagree on shows blank,
    // and picking a value for it sets it on all of them.
    void EditorWindow::RefreshCommonProperties()
    {
        auto const selected = m_editor.SelectedControls();

        if (selected.empty())
        {
            return;
        }

        auto const& first = *selected.front();

        auto const allShare = [&selected](auto const& same)
            {
                for (auto const* const control : selected)
                {
                    if (!same(*control))
                    {
                        return false;
                    }
                }

                return true;
            };

        // The box around all of them. Typing a new one moves or scales the lot.
        auto const bounds = m_editor.SelectionBounds();

        BoundsX().Text(winrt::hstring{ FormatNumber(bounds.X) });
        BoundsY().Text(winrt::hstring{ FormatNumber(bounds.Y) });
        BoundsWidth().Text(winrt::hstring{ FormatNumber(bounds.Width) });
        BoundsHeight().Text(winrt::hstring{ FormatNumber(bounds.Height) });

        for (auto const& box : { BoundsX(), BoundsY(), BoundsWidth(), BoundsHeight() })
        {
            box.IsEnabled(!m_editor.SelectionHasLocked());
        }

        LabelBox().Text(L"");
        KindCombo().SelectedIndex(-1);
        AspectLockToggle().IsChecked(false);

        SyncStyleSegments(allShare([&first](glass::Control const& control) { return control.Style == first.Style; })
            ? first.Style
            : static_cast<glass::ControlStyleOverride>(-1));

        auto const placed = [](glass::LabelPlacementOverride placement)
            {
                return placement == glass::LabelPlacementOverride::Inside
                    ? glass::LabelPlacementOverride::InsideBottom
                    : placement;
            };

        LabelPlacedCombo().SelectedIndex(
            allShare([&](glass::Control const& control) { return placed(control.LabelPlaced) == placed(first.LabelPlaced); })
                ? IndexOf(LabelPlacedOrder, placed(first.LabelPlaced))
                : -1);

        ShowValueCombo().SelectedIndex(
            allShare([&first](glass::Control const& control) { return control.ShowValue == first.ShowValue; })
                ? IndexOf(ShowValueOrder, first.ShowValue)
                : -1);

        auto anyShowsAValue = false;

        for (auto const* const control : selected)
        {
            anyShowsAValue = anyShowsAValue || glass::ShowsAValueReadout(control->Kind);
        }

        ShowValueLabel().Visibility(anyShowsAValue ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
        ShowValueCombo().Visibility(anyShowsAValue ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

        LabelWidthBox().Value(
            allShare([&first](glass::Control const& control) { return control.LabelLook.WidthPercent == first.LabelLook.WidthPercent; })
                ? first.LabelLook.WidthPercent
                : std::numeric_limits<double>::quiet_NaN());

        auto const sameFont = allShare([&first](glass::Control const& control)
            {
                auto const& left = control.LabelLook;
                auto const& right = first.LabelLook;

                return left.FontFamily == right.FontFamily && left.FontSize == right.FontSize &&
                    left.FontWeight == right.FontWeight && left.Italic == right.Italic &&
                    left.Underline == right.Underline && left.Color == right.Color;
            });

        LabelFontCaption().Text(sameFont
            ? winrt::hstring{ DescribeLabelFont(first.LabelLook) }
            : resources::GetString(L"InspectorMixedFonts"));
    }

    // Where several selected controls send, and where the ones that listen do. A box they
    // disagree on is blank, and picking a value for it sets it on all of them.
    void EditorWindow::RefreshManyDestinations()
    {
        try
        {
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            auto const show = [](xaml::UIElement const& element, bool visible)
                {
                    element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                };

            auto const targets = EditTargets();
            auto const& devices = m_editor.Document().Devices;

            // ---- where they send ----

            auto const send = m_editor.SharedSendDestination(targets);

            ManySendCaption().Text(send.DeviceRows == 1
                ? resources::GetString(L"ManySendCaptionOne")
                : resources::FormatString(L"ManySendCaptionFormat", std::to_wstring(send.DeviceRows)));

            ManySendDeviceCombo().Items().Clear();

            auto sendDevice = -1;

            for (size_t index = 0; index < devices.size(); ++index)
            {
                ::midiglass::AppendDeviceChoice(ManySendDeviceCombo().Items(), devices[index]);

                if (send.Fields.DeviceName == devices[index].Name)
                {
                    sendDevice = static_cast<int32_t>(index);
                }
            }

            ManySendDeviceCombo().SelectedIndex(sendDevice);

            // The groups the one device they share declares, the same way a single message
            // offers them. While they go to different devices, every group is offered.
            auto declared = false;
            auto const offered = OfferedGroups(send.Fields.DeviceName.value_or(std::wstring{}), declared);
            auto const sendGroup = send.Fields.GroupIndex;

            ManySendGroupCombo().Items().Clear();
            m_manySendGroupChoices.clear();

            ::midiapp::AppendChoice(ManySendGroupCombo().Items(), resources::GetString(L"GroupAll"));
            m_manySendGroupChoices.push_back(glass::AllGroups);

            auto sendGroupIndex = sendGroup == glass::AllGroups ? 0 : -1;

            for (int32_t group = 0; group < glass::MaximumGroupCount; ++group)
            {
                if (!offered[static_cast<size_t>(group)] && sendGroup != group)
                {
                    continue;
                }

                ::midiapp::AppendChoice(ManySendGroupCombo().Items(), 
                    resources::FormatString(L"GroupNumberFormat", std::to_wstring(group + 1)));

                m_manySendGroupChoices.push_back(group);

                if (sendGroup == group)
                {
                    sendGroupIndex = static_cast<int32_t>(m_manySendGroupChoices.size()) - 1;
                }
            }

            ManySendGroupCombo().SelectedIndex(sendGroupIndex);

            ManySendChannelCombo().SelectedIndex(send.Fields.ChannelIndex.has_value()
                ? std::clamp(*send.Fields.ChannelIndex, 0, 15)
                : -1);

            show(ManySendChannelLabel(), send.ChannelRows > 0);
            show(ManySendChannelCombo(), send.ChannelRows > 0);

            // ---- where they listen ----

            auto const listen = m_editor.SharedListenDestination(targets);

            ManyListenCaption().Text(listen.DeviceRows == 0
                ? resources::GetString(L"ManyListenNothing")
                : listen.DeviceRows == 1
                    ? resources::GetString(L"ManyListenCaptionOne")
                    : resources::FormatString(L"ManyListenCaptionFormat", std::to_wstring(listen.DeviceRows)));

            show(ManyListenFields(), listen.DeviceRows > 0);

            ManyListenDeviceCombo().Items().Clear();
            m_manyListenDeviceNames.clear();

            ::midiapp::AppendChoice(ManyListenDeviceCombo().Items(), resources::GetString(L"FeedbackAnyDevice"));
            m_manyListenDeviceNames.push_back({});

            auto listenDevice = listen.Fields.DeviceName == std::wstring{} ? 0 : -1;

            for (auto const& device : devices)
            {
                if (listen.Fields.DeviceName == device.Name)
                {
                    listenDevice = static_cast<int32_t>(m_manyListenDeviceNames.size());
                }

                ::midiglass::AppendDeviceChoice(ManyListenDeviceCombo().Items(), device);
                m_manyListenDeviceNames.push_back(device.Name);
            }

            ManyListenDeviceCombo().SelectedIndex(listenDevice);

            auto const listenGroup = listen.Fields.GroupIndex;

            ManyListenGroupCombo().SelectedIndex(!listenGroup.has_value()
                ? -1
                : *listenGroup == glass::AllGroups
                    ? 0
                    : std::clamp(*listenGroup, 0, glass::MaximumGroupCount - 1) + 1);

            ManyListenChannelCombo().SelectedIndex(listen.Fields.ChannelIndex.has_value()
                ? std::clamp(*listen.Fields.ChannelIndex, 0, 15)
                : -1);

            show(ManyListenChannelLabel(), listen.ChannelRows > 0);
            show(ManyListenChannelCombo(), listen.ChannelRows > 0);

            m_updatingInspector = previous;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to show where the selected controls send and listen.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnManySendChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const combo = sender.try_as<controls::ComboBox>();

            if (combo == nullptr || combo.SelectedIndex() < 0)
            {
                return;
            }

            auto const index = static_cast<size_t>(combo.SelectedIndex());

            glass::DestinationFields change{};

            if (combo == ManySendDeviceCombo())
            {
                auto const& devices = m_editor.Document().Devices;

                if (index >= devices.size())
                {
                    return;
                }

                change.DeviceName = devices[index].Name;
            }
            else if (combo == ManySendGroupCombo())
            {
                if (index >= m_manySendGroupChoices.size())
                {
                    return;
                }

                change.GroupIndex = m_manySendGroupChoices[index];
            }
            else if (combo == ManySendChannelCombo())
            {
                change.ChannelIndex = static_cast<int32_t>(index);
            }
            else
            {
                return;
            }

            if (m_editor.SetSendDestination(EditTargets(), change))
            {
                MarkChanged();
            }

            // The groups on offer follow the device, so the panel is filled in again either way.
            RefreshManyDestinations();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change where the selected controls send.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnManyListenChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const combo = sender.try_as<controls::ComboBox>();

            if (combo == nullptr || combo.SelectedIndex() < 0)
            {
                return;
            }

            auto const index = static_cast<size_t>(combo.SelectedIndex());

            glass::DestinationFields change{};

            if (combo == ManyListenDeviceCombo())
            {
                if (index >= m_manyListenDeviceNames.size())
                {
                    return;
                }

                change.DeviceName = m_manyListenDeviceNames[index];
            }
            else if (combo == ManyListenGroupCombo())
            {
                // The first entry is "any group", which the model writes as -1.
                change.GroupIndex = index == 0 ? glass::AllGroups : static_cast<int32_t>(index) - 1;
            }
            else if (combo == ManyListenChannelCombo())
            {
                change.ChannelIndex = static_cast<int32_t>(index);
            }
            else
            {
                return;
            }

            if (m_editor.SetListenDestination(EditTargets(), change))
            {
                RebuildSurface();
                MarkChanged();
            }

            RefreshManyDestinations();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change where the selected controls listen.")
    }

    // The position and size boxes and nothing else, for the pointer-move path.
    void EditorWindow::RefreshInspectorGeometry()
    {
        try
        {
            auto const* const control = SingleSelectedControl();

            glass::EditRect bounds{};

            if (control != nullptr)
            {
                bounds = { control->X, control->Y, control->Width, control->Height };
            }
            else if (m_editor.Selection().size() > 1)
            {
                bounds = m_editor.SelectionBounds();
            }
            else
            {
                return;
            }

            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            BoundsX().Text(winrt::hstring{ FormatNumber(bounds.X) });
            BoundsY().Text(winrt::hstring{ FormatNumber(bounds.Y) });
            BoundsWidth().Text(winrt::hstring{ FormatNumber(bounds.Width) });
            BoundsHeight().Text(winrt::hstring{ FormatNumber(bounds.Height) });

            m_updatingInspector = previous;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the position and size.")
    }

    void EditorWindow::RefreshInspector()
    {
        try
        {
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            // The monitor rail follows the selection, because "is this thing sending what I
            // think it is" is a question about one control.
            RebuildMonitorList();

            auto const* const control = SingleSelectedControl();
            auto const selectedCount = m_editor.Selection().size();
            auto const many = control == nullptr && selectedCount > 1;

            LookTab().IsEnabled(control != nullptr || many);
            BehaviorTab().IsEnabled(control != nullptr);
            MidiTab().IsEnabled(control != nullptr);
            MidiInTab().IsEnabled(control != nullptr);

            // Nothing selected says so and nothing else. A selection of several keeps its heading,
            // which counts them and carries Duplicate and Delete, and a Look tab of what they
            // share: color, style, how the labels sit, the box around them all.
            InspectorEmptyText().Visibility(selectedCount == 0
                ? xaml::Visibility::Visible
                : xaml::Visibility::Collapsed);

            InspectorHeader().Visibility(selectedCount == 0
                ? xaml::Visibility::Collapsed
                : xaml::Visibility::Visible);

            InspectorBody().Visibility(control == nullptr && !many
                ? xaml::Visibility::Collapsed
                : xaml::Visibility::Visible);

            SetManyEditMode(many);

            if (control == nullptr)
            {
                auto const groupId = m_editor.SelectedGroupId();

                if (!groupId.empty())
                {
                    // A whole group is what one click on the canvas picks, and it has a name of
                    // its own, typed into the heading the way a control's is.
                    InspectorKindText().Text(
                        resources::FormatString(L"InspectorGroupSelectedFormat", std::to_wstring(selectedCount)));
                    InspectorTitleText().Text(winrt::hstring{ m_editor.GroupName(groupId) });
                    InspectorTitleText().PlaceholderText(
                        resources::FormatString(L"OutlineGroupFormat", std::to_wstring(m_editor.GroupNumber(groupId))));
                    InspectorTitleText().IsReadOnly(false);

                    xaml::Automation::AutomationProperties::SetName(
                        InspectorTitleText(), resources::GetString(L"InspectorTitleGroupAccessibleName"));
                }
                else
                {
                    InspectorKindText().Text(resources::GetString(L"InspectorManySelected"));
                    InspectorTitleText().Text(
                        resources::FormatString(L"EditorSelectedFormat", std::to_wstring(selectedCount)));
                    InspectorTitleText().PlaceholderText(L"");

                    // "11 selected" is a count, not a name. Nothing to rename, so nothing to type in.
                    InspectorTitleText().IsReadOnly(true);

                    xaml::Automation::AutomationProperties::SetName(
                        InspectorTitleText(), resources::GetString(L"InspectorTitleControlAccessibleName"));
                }

                m_preview.Teardown();

                m_messageIndex = -1;
                MessageList().Items().Clear();

                MidiPane().IsEnabled(false);
                MidiInPane().IsEnabled(false);
                BehaviorPane().IsEnabled(false);

                if (many)
                {
                    // What several share: how they look, and where they send and listen. The
                    // rest belongs to one control at a time.
                    auto const selected = m_editor.SelectedControls();

                    auto const listens = std::any_of(selected.begin(), selected.end(),
                        [](glass::Control const* candidate) { return !IsPassive(candidate->Kind); });

                    MidiTab().IsEnabled(m_editor.SharedSendDestination(EditTargets()).DeviceRows > 0);
                    MidiInTab().IsEnabled(listens);

                    LookPane().IsEnabled(true);
                    MidiPane().IsEnabled(true);
                    MidiInPane().IsEnabled(true);

                    if (m_inspectorTab == 3 ||
                        (m_inspectorTab == 1 && !MidiTab().IsEnabled()) ||
                        (m_inspectorTab == 2 && !MidiInTab().IsEnabled()))
                    {
                        SelectInspectorTab(0);
                    }

                    RefreshCommonProperties();
                    RefreshManyDestinations();

                    m_updatingInspector = previous;
                    return;
                }

                // Emptied and grayed, not left as they were. Leaving the last control's numbers
                // under a heading that says "Page" is what made three disabled tabs look like
                // three broken ones.
                BoundsX().Text(L"");
                BoundsY().Text(L"");
                BoundsWidth().Text(L"");
                BoundsHeight().Text(L"");
                LabelBox().Text(L"");
                LabelFontCaption().Text(L"");

                LookPane().IsEnabled(false);

                m_updatingInspector = previous;
                return;
            }

            LookPane().IsEnabled(true);
            MidiPane().IsEnabled(true);
            MidiInPane().IsEnabled(true);
            BehaviorPane().IsEnabled(true);

            auto const kindIndex = IndexOf(KindOrder, control->Kind);

            InspectorKindText().Text(resources::GetString(KindResourceKeys[kindIndex]));

            // A placeholder, not text: whatever the box holds is written back into the label.
            InspectorTitleText().Text(winrt::hstring{ control->Label });
            InspectorTitleText().PlaceholderText(resources::GetString(L"InspectorUnnamedControl"));

            InspectorTitleText().IsReadOnly(false);

            xaml::Automation::AutomationProperties::SetName(
                InspectorTitleText(), resources::GetString(L"InspectorTitleControlAccessibleName"));

            BoundsX().Text(winrt::hstring{ FormatNumber(control->X) });
            BoundsY().Text(winrt::hstring{ FormatNumber(control->Y) });
            BoundsWidth().Text(winrt::hstring{ FormatNumber(control->Width) });
            BoundsHeight().Text(winrt::hstring{ FormatNumber(control->Height) });

            // A locked control keeps its place, so its numbers are shown and not taken.
            for (auto const& box : { BoundsX(), BoundsY(), BoundsWidth(), BoundsHeight() })
            {
                box.IsEnabled(!control->Locked);
            }

            AspectLockToggle().IsChecked(control->AspectLocked);

            LabelBox().Text(winrt::hstring{ control->Label });
            KindCombo().SelectedIndex(kindIndex);
            PickupCombo().SelectedIndex(static_cast<int32_t>(control->Pickup));

            // A knob already turns from where it is, and a button has no position to pick up.
            PickupPanel().Visibility(glass::UsesAbsolutePosition(control->Kind)
                ? xaml::Visibility::Visible
                : xaml::Visibility::Collapsed);

            LabelPlacedCombo().SelectedIndex(IndexOf(LabelPlacedOrder,
                control->LabelPlaced == glass::LabelPlacementOverride::Inside
                    ? glass::LabelPlacementOverride::InsideBottom
                    : control->LabelPlaced));

            ShowValueCombo().SelectedIndex(IndexOf(ShowValueOrder, control->ShowValue));

            // Only a control with travel has a number worth reading inside it. A stopwatch
            // already shows its own figure and a caption has none at all, so the row is hidden
            // for them rather than left there doing nothing.
            auto const showsAValue = glass::ShowsAValueReadout(control->Kind);

            ShowValueLabel().Visibility(showsAValue
                ? xaml::Visibility::Visible
                : xaml::Visibility::Collapsed);

            ShowValueCombo().Visibility(showsAValue
                ? xaml::Visibility::Visible
                : xaml::Visibility::Collapsed);

            LabelWidthBox().Value(control->LabelLook.WidthPercent);
            LabelFontCaption().Text(DescribeLabelFont(control->LabelLook));

            SyncStyleSegments(control->Style);
            RefreshPreview(*control);

            SendOnStartSwitch().IsOn(control->SendsValueOnStart);
            StartsDisabledSwitch().IsOn(control->StartsDisabled);
            StartsHiddenSwitch().IsOn(control->StartsHidden);
            DefaultValueSlider().Value(control->DefaultValue * 100.0);
            DefaultValueYSlider().Value(control->DefaultValueY * 100.0);
            ReturnsToDefaultSwitch().IsOn(control->ReturnsToDefault);
            LightsFromCenterSwitch().IsOn(control->LightsFromCenter);
            LightsFromCenterPanel().Visibility(
                control->Kind == glass::ControlKind::Knob || control->Kind == glass::ControlKind::Fader
                    ? xaml::Visibility::Visible
                    : xaml::Visibility::Collapsed);
            SendIntervalBox().Value(control->SendIntervalMilliseconds);
            KeyboardOrderBox().Value(control->KeyboardOrder);

            // A control that only displays has nothing to send, so the MIDI tab would be a page
            // of controls that do nothing. It is disabled rather than hidden, because a tab that
            // comes and goes is harder to find than one that is visibly not for this control.
            // A root or scale picker picks a key instead of sending, and nothing moves it but a
            // finger.
            auto const picker = glass::IsKeyPicker(*control);

            MidiTab().IsEnabled(glass::SendsAnything(control->Kind) && !picker);

            // The mirror of that: text, a picture and a frame are not driven by anything, and
            // nothing about them changes over time either.
            auto const passive = IsPassive(control->Kind);

            MidiInTab().IsEnabled(!passive && !picker);
            BehaviorTab().IsEnabled(!passive);

            // A disabled tab cannot be left showing, or the pane reads as broken rather than as
            // not applicable.
            if ((m_inspectorTab == 1 && !MidiTab().IsEnabled()) ||
                (m_inspectorTab == 2 && !MidiInTab().IsEnabled()) ||
                (m_inspectorTab == 3 && !BehaviorTab().IsEnabled()))
            {
                SelectInspectorTab(0);
            }

            RefreshKindPanels(*control);
            RefreshFeedbackPanel(*control);

            RefreshMessageList();

            m_updatingInspector = previous;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the inspector.")
    }

    void EditorWindow::RefreshMessageList()
    {
        try
        {
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;
            auto restore = wil::scope_exit([this, previous]() { m_updatingInspector = previous; });

            // Clearing the rows raises SelectionChanged. It must not replace the row being edited.
            MessageList().Items().Clear();

            auto const* const control = SingleSelectedControl();

            if (control == nullptr)
            {
                m_messageIndex = -1;
                ShowMessageSelectionNote();
                RefreshMessageFields();
                return;
            }

            for (size_t index = 0; index < control->Messages.size(); ++index)
            {
                auto const& message = control->Messages[index];

                // The list is narrow, so an RPN, an NRPN or a per-note row uses a short name.
                auto const kindName =
                    message.Kind == glass::MessageKind::RegisteredController ? resources::GetString(L"MessageRowRegisteredController") :
                    message.Kind == glass::MessageKind::AssignedController ? resources::GetString(L"MessageRowAssignedController") :
                    message.Kind == glass::MessageKind::PerNoteController ? resources::GetString(L"MessageRowPerNoteController") :
                    message.Kind == glass::MessageKind::AssignablePerNoteController ? resources::GetString(L"MessageRowAssignablePerNoteController") :
                    resources::GetString(MessageKindResourceKeys[IndexOf(MessageKindOrder, message.Kind)]);

                // A per-note row names its controller, then the note it acts on.
                auto const numberText = glass::IsPerNoteController(message.Kind)
                    ? std::wstring{ resources::FormatString(L"PerNoteRowNumberFormat",
                        std::to_wstring(message.Controller), std::to_wstring(message.Number)) }
                    : glass::FormatMessageNumber(message.Kind, message.Number);

                auto text = resources::FormatString(
                    L"MessageRowFormat",
                    resources::GetString(TriggerResourceKeys[IndexOf(TriggerOrder, message.Trigger)]),
                    kindName,
                    numberText,
                    message.DeviceName.empty()
                        ? std::wstring{ resources::GetString(L"MessageNoDevice") }
                        : message.DeviceName);

                // A page change has no number and no device, so its row names the page instead.
                if (message.Kind == glass::MessageKind::GoToPage)
                {
                    auto const* const page = m_editor.Document().FindPage(message.TargetPageId);

                    text = resources::FormatString(
                        L"MessageRowPageFormat",
                        resources::GetString(TriggerResourceKeys[IndexOf(TriggerOrder, message.Trigger)]),
                        page == nullptr
                            ? std::wstring{ resources::GetString(L"StepNoPage") }
                            : page->Name);
                }

                if (message.Kind == glass::MessageKind::Unrecognized)
                {
                    text = resources::FormatString(
                        L"MessageRowUnrecognizedFormat",
                        resources::GetString(TriggerResourceKeys[IndexOf(TriggerOrder, message.Trigger)]));
                }

                // A pad grid row has no device either. It names what it does.
                if (message.Kind == glass::MessageKind::PadGrid)
                {
                    auto const function = static_cast<size_t>(message.PadFunction);

                    text = resources::FormatString(
                        L"MessageRowPadGridFormat",
                        resources::GetString(TriggerResourceKeys[IndexOf(TriggerOrder, message.Trigger)]),
                        resources::GetString(function < std::size(PadGridFunctionKeys) ? PadGridFunctionKeys[function] : PadGridFunctionKeys[0]));
                }

                // A Mackie Control row is its function, and a row that has none yet says so.
                if (message.Kind == glass::MessageKind::MackieControl ||
                    RowProtocol(m_editor.Document(), message) == glass::DeviceProtocol::MackieControl)
                {
                    text = resources::FormatString(
                        L"MessageRowMackieFormat",
                        message.Kind == glass::MessageKind::MackieControl
                            ? MackieFunctionName(message.Number)
                            : resources::GetString(L"MessageRowPickFunction"),
                        message.DeviceName);
                }

                // Every row of a switch otherwise reads the same. The position is the difference.
                if (control->Kind == glass::ControlKind::Switch && message.Position >= 0)
                {
                    auto const position = static_cast<size_t>(message.Position);

                    text = resources::FormatString(
                        L"SwitchPositionItemFormat",
                        position < control->Switch.Positions.size() && !control->Switch.Positions[position].empty()
                            ? control->Switch.Positions[position]
                            : std::to_wstring(position + 1),
                        text);
                }

                controls::ListViewItem item{};

                item.Content(box_value(text));
                item.Tag(box_value(static_cast<int32_t>(index)));

                xaml::Automation::AutomationProperties::SetName(item, text);

                MessageList().Items().Append(item);
            }

            if (control->Messages.empty())
            {
                m_messageIndex = -1;
            }
            else
            {
                if (m_messageIndex < 0 || m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
                {
                    m_messageIndex = 0;
                }

                RestoreMessageSelection();
            }

            RemoveMessageButton().IsEnabled(m_messageIndex >= 0);
            ShowMessageSelectionNote();

            RefreshMessageFields();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the message list.")
    }

    void EditorWindow::RefreshMessageFields()
    {
        try
        {
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            // The device list is rebuilt here rather than once at startup, because renaming a
            // destination is a one place edit and every row has to follow it.
            DeviceCombo().Items().Clear();

            for (auto const& device : m_editor.Document().Devices)
            {
                ::midiglass::AppendDeviceChoice(DeviceCombo().Items(), device);
            }

            auto const* const control = SingleSelectedControl();

            auto const valid = control != nullptr &&
                m_messageIndex >= 0 &&
                m_messageIndex < static_cast<int32_t>(control->Messages.size());

            // A row a newer version wrote is shown and kept exactly as the file has it.
            auto const unrecognized = valid &&
                control->Messages[static_cast<size_t>(m_messageIndex)].Kind == glass::MessageKind::Unrecognized;

            auto const editable = valid && !unrecognized;

            MessageFieldsGrid().Visibility(unrecognized ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            TriggerCombo().IsEnabled(editable);
            KindMessageCombo().IsEnabled(editable);
            DeviceCombo().IsEnabled(editable);
            GroupCombo().IsEnabled(editable);
            ChannelCombo().IsEnabled(editable);
            MessageNumberBox().IsEnabled(editable);
            MessageValueBox().IsEnabled(editable);
            MessageSecondValueBox().IsEnabled(editable);
            PerNoteControllerBox().IsEnabled(editable);
            AttributeTypeBox().IsEnabled(editable);
            AttributeDataBox().IsEnabled(editable);
            RemoveMessageButton().IsEnabled(editable);

            if (!editable)
            {
                SwitchPositionRow().Visibility(xaml::Visibility::Collapsed);
                SysExPanel().Visibility(xaml::Visibility::Collapsed);
                RawWordsPanel().Visibility(xaml::Visibility::Collapsed);
                SequencePanel().Visibility(xaml::Visibility::Collapsed);
                TargetPagePanel().Visibility(xaml::Visibility::Collapsed);
                MessageProtocolText().Visibility(xaml::Visibility::Collapsed);
                MessageControllerLabel().Visibility(xaml::Visibility::Collapsed);
                PerNoteControllerPanel().Visibility(xaml::Visibility::Collapsed);
                MessageAttributeLabel().Visibility(xaml::Visibility::Collapsed);
                AttributePanel().Visibility(xaml::Visibility::Collapsed);

                if (unrecognized)
                {
                    MessageProtocolText().Text(resources::GetString(L"MessageUnrecognizedNote"));
                    MessageProtocolText().Visibility(xaml::Visibility::Visible);
                }

                m_updatingInspector = previous;
                return;
            }

            auto const& message = control->Messages[static_cast<size_t>(m_messageIndex)];

            // A switch row says which position sends it. Every other control has no such thing.
            auto const isSwitch = control->Kind == glass::ControlKind::Switch;

            SwitchPositionRow().Visibility(isSwitch ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            if (isSwitch)
            {
                SwitchPositionCombo().Items().Clear();
                ::midiapp::AppendChoice(SwitchPositionCombo().Items(), resources::GetString(L"SwitchPositionEvery"));

                auto const positions = glass::SwitchPositionCount(*control);

                for (int32_t position = 0; position < positions; ++position)
                {
                    auto const name = static_cast<size_t>(position) < control->Switch.Positions.size()
                        ? control->Switch.Positions[static_cast<size_t>(position)]
                        : std::wstring{};

                    ::midiapp::AppendChoice(SwitchPositionCombo().Items(), winrt::hstring{ resources::FormatString(
                        L"SwitchPositionItemFormat", std::to_wstring(position + 1), name) });
                }

                SwitchPositionCombo().SelectedIndex(std::clamp(message.Position + 1, 0, positions));
            }

            TriggerCombo().SelectedIndex(IndexOf(TriggerOrder, message.Trigger));
            RefreshWhatChoices(*control, message);

            auto deviceIndex = -1;

            for (size_t index = 0; index < m_editor.Document().Devices.size(); ++index)
            {
                if (m_editor.Document().Devices[index].Name == message.DeviceName)
                {
                    deviceIndex = static_cast<int32_t>(index);
                    break;
                }
            }

            DeviceCombo().SelectedIndex(deviceIndex);
            DeviceResolvedText().Text(DescribeResolvedDevice(message.DeviceName));

            RefreshGroupChoices(message.DeviceName, message.GroupIndex);

            ChannelCombo().SelectedIndex(std::clamp(message.ChannelIndex, 0, 15));
            MessageNumberBox().Value(message.Number);
            ParameterBankBox().Value(glass::ControllerBank(message.Number));
            ParameterIndexBox().Value(glass::ControllerIndex(message.Number));
            PerNoteControllerBox().Value(message.Controller);
            AttributeTypeBox().Text(winrt::hstring{ glass::FormatHexNumber(message.AttributeType, 2) });
            AttributeDataBox().Text(winrt::hstring{ glass::FormatHexNumber(message.AttributeData, 4) });

            RefreshMessageKindFields(*control);
            ShowMixedMessageFields(*control);

            m_updatingInspector = previous;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to refresh the message fields.")
    }

    _Use_decl_annotations_
    std::array<bool, glass::MaximumGroupCount> EditorWindow::OfferedGroups(
        std::wstring const& deviceName,
        bool& declared) const
    {
        std::array<bool, glass::MaximumGroupCount> offered{};
        offered.fill(true);

        declared = false;

        if (!m_showAllGroups)
        {
            if (auto const* const device = m_editor.Document().FindDevice(deviceName))
            {
                auto const resolved = midiapp::EndpointCatalog::Current().Resolve(
                    device->Match, device->MatchMode, device->Match.TransportSuppliedEndpointName);

                if (resolved.has_value() && resolved->DestinationGroupCount() > 0)
                {
                    offered = resolved->DestinationGroups;
                    declared = true;
                }
            }
        }

        return offered;
    }

    // The groups this message could sensibly go to. A device that declares four of them has
    // twelve that go nowhere, and a control pointed at one of those is a control that silently
    // does nothing. The group the message already uses is always offered, so opening a layout
    // built against other hardware never quietly rewrites it.
    _Use_decl_annotations_
    void EditorWindow::RefreshGroupChoices(std::wstring const& deviceName, int32_t selectedGroup)
    {
        auto const previous = m_updatingInspector;
        m_updatingInspector = true;

        auto declared = false;
        auto const offered = OfferedGroups(deviceName, declared);

        GroupCombo().Items().Clear();
        m_groupChoices.clear();

        ::midiapp::AppendChoice(GroupCombo().Items(), resources::GetString(L"GroupAll"));
        m_groupChoices.push_back(glass::AllGroups);

        auto chosen = 0;

        for (int32_t group = 0; group < glass::MaximumGroupCount; ++group)
        {
            if (!offered[static_cast<size_t>(group)] && group != selectedGroup)
            {
                continue;
            }

            ::midiapp::AppendChoice(GroupCombo().Items(), 
                resources::FormatString(L"GroupNumberFormat", std::to_wstring(group + 1)));

            m_groupChoices.push_back(group);

            if (group == selectedGroup)
            {
                chosen = static_cast<int32_t>(m_groupChoices.size()) - 1;
            }
        }

        GroupCombo().SelectedIndex(chosen);

        AllGroupsCheck().IsChecked(m_showAllGroups);

        auto const declaredCount = static_cast<int32_t>(m_groupChoices.size()) - 1;

        GroupSourceText().Text(!declared
            ? winrt::hstring{}
            : declaredCount == 1
                ? resources::GetString(L"GroupsFromDeviceOne")
                : resources::FormatString(L"GroupsFromDeviceFormat", std::to_wstring(declaredCount)));

        m_updatingInspector = previous;
    }

    _Use_decl_annotations_
    void EditorWindow::OnShowAllGroupsChanged(
        foundation::IInspectable const& sender,
        xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector || !m_loaded)
        {
            return;
        }

        m_showAllGroups = AllGroupsCheck().IsChecked().GetBoolean();

        RefreshMessageFields();
    }

    // Which of the message rows make sense for this kind. A dump has no controller number and a
    // control change has no bytes, so showing a field that cannot be answered is worse than
    // hiding it.
    _Use_decl_annotations_
    void EditorWindow::RefreshMessageKindFields(glass::Control const& control)
    {
        if (m_messageIndex < 0 || m_messageIndex >= static_cast<int32_t>(control.Messages.size()))
        {
            return;
        }

        auto const& message = control.Messages[static_cast<size_t>(m_messageIndex)];

        RefreshMessageKindFields(message);
        RefreshValueFields(control, message);

        auto const show = [](xaml::UIElement const& element, bool visible)
            {
                element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            };

        // A Mackie Control function decides its own message, so every field that would say what
        // the message is goes away, and the caption says what the function does instead.
        auto const mackie = RowProtocol(m_editor.Document(), message) == glass::DeviceProtocol::MackieControl;

        show(MessageWhenLabel(), !mackie);
        show(TriggerCombo(), !mackie);

        if (mackie)
        {
            for (auto const& element : std::initializer_list<xaml::UIElement>{
                MessageChannelLabel(), ChannelCombo(), MessageNumberLabel(), MessageNumberBox(),
                MessageParameterLabel(), ParameterPanel(), DetentPanel(), SysExPanel(), RawWordsPanel(),
                SequencePanel(), TargetPagePanel(), MessageControllerLabel(), PerNoteControllerPanel(),
                MessageAttributeLabel(), AttributePanel() })
            {
                show(element, false);
            }

            auto const picked = message.Kind == glass::MessageKind::MackieControl
                ? glass::ShapeOfMackieFunction(message.Number)
                : glass::MackieShape::None;

            MessageProtocolText().Text(resources::GetString(
                glass::MackiePickerFor(control.Kind).empty() ? L"MackieNothingForThisControl" :
                picked == glass::MackieShape::Button ? L"MackieButtonCaption" :
                picked == glass::MackieShape::Fader ? L"MackieFaderCaption" :
                picked == glass::MackieShape::Encoder ? L"MackieEncoderCaption" :
                L"MackiePickCaption"));

            show(MessageProtocolText(), true);
        }

        // A clock generates its own stream. Its row is there so it knows where to send, and
        // asking somebody to type the words it will send would be a question with no answer.
        if (control.Kind == glass::ControlKind::BeatClock)
        {
            RawWordsPanel().Visibility(xaml::Visibility::Collapsed);
            DetentPanel().Visibility(xaml::Visibility::Collapsed);
            MessageChannelLabel().Visibility(xaml::Visibility::Collapsed);
            ChannelCombo().Visibility(xaml::Visibility::Collapsed);
            MessageNumberLabel().Visibility(xaml::Visibility::Collapsed);
            MessageNumberBox().Visibility(xaml::Visibility::Collapsed);
            MessageParameterLabel().Visibility(xaml::Visibility::Collapsed);
            ParameterPanel().Visibility(xaml::Visibility::Collapsed);
            MessageControllerLabel().Visibility(xaml::Visibility::Collapsed);
            PerNoteControllerPanel().Visibility(xaml::Visibility::Collapsed);
            MessageAttributeLabel().Visibility(xaml::Visibility::Collapsed);
            AttributePanel().Visibility(xaml::Visibility::Collapsed);
        }

        // Same for a keyboard and a grid of pads: the key or the pad decides the note, so the
        // number on the row is not a question anybody can answer.
        if (control.Kind == glass::ControlKind::PianoKeyboard || glass::IsPadGrid(control.Kind))
        {
            MessageNumberLabel().Visibility(xaml::Visibility::Collapsed);
            MessageNumberBox().Visibility(xaml::Visibility::Collapsed);
        }
    }

    _Use_decl_annotations_
    void EditorWindow::RefreshMessageKindFields(glass::ControlMessage const& message)
    {
        auto const show = [](xaml::UIElement const& element, bool visible)
            {
                element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            };

        auto const kind = message.Kind;

        auto const isChannelVoice =
            kind != glass::MessageKind::SystemExclusive &&
            kind != glass::MessageKind::RawUmp &&
            kind != glass::MessageKind::Sequence &&
            kind != glass::MessageKind::GoToPage &&
            kind != glass::MessageKind::PadGrid;

        auto const usesDevice = kind != glass::MessageKind::Sequence &&
            kind != glass::MessageKind::GoToPage &&
            kind != glass::MessageKind::PadGrid;
        auto const usesGroup = usesDevice;

        auto const bankAndIndex = glass::HasBankAndIndex(kind);

        show(MessageDeviceLabel(), usesDevice);
        show(DevicePanel(), usesDevice);
        show(MessageGroupLabel(), usesGroup);
        show(GroupPanel(), usesGroup);
        show(MessageChannelLabel(), isChannelVoice);
        show(ChannelCombo(), isChannelVoice);
        show(MessageNumberLabel(), isChannelVoice && !bankAndIndex);
        show(MessageNumberBox(), isChannelVoice && !bankAndIndex);
        show(MessageParameterLabel(), bankAndIndex);
        show(ParameterPanel(), bankAndIndex);

        // A note and a per-note controller are both numbered by the note they play or act on.
        auto const perNote = glass::IsPerNoteController(kind);

        MessageNumberLabel().Text(resources::GetString(
            kind == glass::MessageKind::Note || perNote ? L"MessageNumberNoteLabel" : L"MessageNumberPlainLabel"));

        show(MessageControllerLabel(), perNote);
        show(PerNoteControllerPanel(), perNote);

        if (perNote)
        {
            // Assignable numbers have no names to pick from: the instrument decides what they are.
            show(PerNoteControllerPicker(), kind == glass::MessageKind::PerNoteController);

            PerNoteControllerCaption().Text(DescribePerNoteController(kind, message.Controller));
        }

        auto const attribute = glass::SendsNoteAttribute(message, RowProtocol(m_editor.Document(), message));

        show(MessageAttributeLabel(), attribute);
        show(AttributePanel(), attribute);

        show(SysExPanel(), kind == glass::MessageKind::SystemExclusive);
        show(RawWordsPanel(), kind == glass::MessageKind::RawUmp);
        show(SequencePanel(), kind == glass::MessageKind::Sequence);
        show(TargetPagePanel(), kind == glass::MessageKind::GoToPage);
        show(PadGridRowPanel(), kind == glass::MessageKind::PadGrid);

        if (kind == glass::MessageKind::PadGrid)
        {
            RefreshPadGridRowFields(message);
        }

        // Stops only mean something on a message that carries a position. There is nothing to
        // step through on a page change or a dump.
        auto const stepping =
            kind == glass::MessageKind::ControlChange ||
            kind == glass::MessageKind::PitchBend ||
            kind == glass::MessageKind::ChannelPressure ||
            glass::IsPerNoteController(kind) ||
            kind == glass::MessageKind::RegisteredController ||
            kind == glass::MessageKind::AssignedController;

        show(DetentPanel(), stepping);

        if (stepping)
        {
            DetentModeCombo().SelectedIndex(static_cast<int32_t>(message.Detents.Mode));

            show(DetentStepBox(), message.Detents.Mode == glass::DetentMode::EvenSteps);
            show(DetentStopsPanel(), message.Detents.Mode == glass::DetentMode::ExplicitValues);

            DetentStepBox().Value(message.Detents.Step);

            if (message.Detents.Mode == glass::DetentMode::ExplicitValues)
            {
                RebuildDetentStopRows();
            }

            DetentCaption().Text(
                message.Detents.Mode == glass::DetentMode::Continuous
                    ? resources::GetString(L"DetentContinuousCaption")
                    : message.Detents.Mode == glass::DetentMode::EvenSteps
                        ? resources::GetString(L"DetentStepCaption")
                        : resources::GetString(L"DetentListCaption"));
        }

        if (kind == glass::MessageKind::SystemExclusive)
        {
            SysExBox().Text(winrt::hstring{ glass::FormatHexBytes(message.SystemExclusive) });

            SysExCaption().Text(message.SystemExclusive.empty()
                ? resources::GetString(L"SysExEmpty")
                : resources::FormatString(
                    L"SysExByteCountFormat", static_cast<int32_t>(message.SystemExclusive.size())));
        }
        else if (kind == glass::MessageKind::RawUmp)
        {
            RawWordsBox().Text(winrt::hstring{ glass::FormatHexWords(message.RawWords) });
        }
        else if (kind == glass::MessageKind::Sequence)
        {
            RefreshSequenceChoices(message.SequenceName);
        }
        else if (kind == glass::MessageKind::GoToPage)
        {
            TargetPageCombo().Items().Clear();

            auto selected = -1;

            for (size_t index = 0; index < m_editor.Document().Pages.size(); ++index)
            {
                auto const& page = m_editor.Document().Pages[index];

                ::midiapp::AppendKeyedChoice(TargetPageCombo().Items(), page.Name, page.Id);

                if (page.Id == message.TargetPageId)
                {
                    selected = static_cast<int32_t>(index);
                }
            }

            TargetPageCombo().SelectedIndex(selected);
        }
    }

    _Use_decl_annotations_
    void EditorWindow::RefreshWhatChoices(glass::Control const& control, glass::ControlMessage const& message)
    {
        auto const protocol = RowProtocol(m_editor.Document(), message);

        // MIDI 1.0 has no per-note controller, but a row that already is one keeps it on offer so
        // the list still shows what it is.
        auto const offersPerNote =
            protocol != glass::DeviceProtocol::Midi1 || glass::IsPerNoteController(message.Kind);

        auto const key = protocol == glass::DeviceProtocol::MackieControl
            ? L"mackie:" + std::to_wstring(static_cast<int32_t>(control.Kind))
            : std::wstring{ offersPerNote ? L"all" : L"midi1" };

        if (key != m_whatListKey)
        {
            m_whatListKey = key;
            m_whatChoices.clear();
            KindMessageCombo().Items().Clear();

            if (protocol == glass::DeviceProtocol::MackieControl)
            {
                for (auto const& entry : glass::MackiePickerFor(control.Kind))
                {
                    if (entry.HeadingKey != nullptr)
                    {
                        controls::ComboBoxItem heading{};
                        heading.Content(box_value(resources::GetString(entry.HeadingKey)));
                        heading.IsEnabled(false);

                        KindMessageCombo().Items().Append(heading);
                    }
                    else
                    {
                        ::midiapp::AppendChoice(KindMessageCombo().Items(), MackieFunctionName(entry.Function));
                    }

                    m_whatChoices.emplace_back(glass::MessageKind::MackieControl, entry.Function);
                }

                // What a button can do inside the layout does not depend on the device.
                for (auto const kind : { glass::MessageKind::Sequence, glass::MessageKind::GoToPage, glass::MessageKind::PadGrid })
                {
                    ::midiapp::AppendChoice(KindMessageCombo().Items(), 
                        resources::GetString(MessageKindResourceKeys[IndexOf(MessageKindOrder, kind)]));

                    m_whatChoices.emplace_back(kind, 0u);
                }
            }
            else
            {
                for (size_t index = 0; index < std::size(MessageKindOrder); ++index)
                {
                    if (glass::IsPerNoteController(MessageKindOrder[index]) && !offersPerNote)
                    {
                        continue;
                    }

                    ::midiapp::AppendChoice(KindMessageCombo().Items(), resources::GetString(MessageKindResourceKeys[index]));
                    m_whatChoices.emplace_back(MessageKindOrder[index], 0u);
                }
            }
        }

        auto selected = -1;

        for (size_t index = 0; index < m_whatChoices.size(); ++index)
        {
            auto const& [kind, function] = m_whatChoices[index];

            if (kind == message.Kind &&
                (kind != glass::MessageKind::MackieControl ||
                    (function == message.Number && function != glass::MackieNoFunction)))
            {
                selected = static_cast<int32_t>(index);
                break;
            }
        }

        KindMessageCombo().SelectedIndex(selected);
    }

    _Use_decl_annotations_
    void EditorWindow::RefreshValueFields(glass::Control const& control, glass::ControlMessage const& message)
    {
        UNREFERENCED_PARAMETER(control);

        auto const show = [](xaml::UIElement const& element, bool visible)
            {
                element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
            };

        auto const kind = message.Kind;
        auto const protocol = RowProtocol(m_editor.Document(), message);

        auto const note = kind == glass::MessageKind::Note;

        auto const ranged =
            kind == glass::MessageKind::ControlChange ||
            kind == glass::MessageKind::PitchBend ||
            kind == glass::MessageKind::ChannelPressure ||
            glass::IsPerNoteController(kind) ||
            kind == glass::MessageKind::RegisteredController ||
            kind == glass::MessageKind::AssignedController;

        if (protocol == glass::DeviceProtocol::MackieControl || (!note && !ranged))
        {
            for (auto const& element : std::initializer_list<xaml::UIElement>{
                MessageValueLabel(), MessageValueBox(), MessageSecondValueLabel(), MessageSecondValueBox(),
                MessageProtocolText() })
            {
                show(element, false);
            }

            return;
        }

        // A row sent when the control lands on something sends the top of its range, and one
        // sent when it lets go sends the bottom. One that follows the control sends both.
        auto const landsOn =
            (message.Position >= 0 && message.Trigger != glass::MessageTrigger::TurnsOff) ||
            message.Trigger == glass::MessageTrigger::TurnsOn ||
            message.Trigger == glass::MessageTrigger::Touched;

        auto const letsGo =
            message.Trigger == glass::MessageTrigger::TurnsOff ||
            message.Trigger == glass::MessageTrigger::Released;

        wchar_t const* firstKey{ nullptr };
        wchar_t const* secondKey{ nullptr };

        if (note)
        {
            firstKey = letsGo ? L"ValueReleaseVelocity" : L"ValueVelocity";
            m_valueEditsMaximum = !letsGo;

            if (!landsOn && !letsGo)
            {
                secondKey = L"ValueReleaseVelocity";
                m_secondValueEditsMaximum = false;
            }
        }
        else if (landsOn || letsGo)
        {
            firstKey = L"ValueValue";
            m_valueEditsMaximum = landsOn;
        }
        else
        {
            firstKey = L"ValueFrom";
            m_valueEditsMaximum = false;
            secondKey = L"ValueTo";
            m_secondValueEditsMaximum = true;
        }

        auto const raw = glass::RawValueMaximum(message, protocol);

        auto const configure = [&](controls::TextBlock const& label, controls::NumberBox const& box, wchar_t const* labelKey, bool editsMaximum)
            {
                auto const name = resources::GetString(labelKey);

                label.Text(raw > 0 ? name : resources::FormatString(L"ValuePercentLabelFormat", name));

                // A MIDI 1.0 note on at velocity 0 is a note off, so a note plays at 1 or more.
                auto const lowest = note && editsMaximum && raw > 0 ? 1 : 0;

                box.Minimum(static_cast<double>(lowest));
                box.Maximum(raw > 0 ? static_cast<double>(raw) : 100.0);
                box.SmallChange(1.0);
                box.LargeChange(raw > 127 ? 1024.0 : 10.0);
                box.Value(glass::ShownValue(editsMaximum ? message.Maximum : message.Minimum, message, protocol));

                xaml::Automation::AutomationProperties::SetName(box, raw > 0
                    ? resources::FormatString(L"ValueRawNameFormat", name, std::to_wstring(lowest), std::to_wstring(raw))
                    : resources::FormatString(L"ValuePercentNameFormat", name));
            };

        configure(MessageValueLabel(), MessageValueBox(), firstKey, m_valueEditsMaximum);

        show(MessageValueLabel(), true);
        show(MessageValueBox(), true);

        if (secondKey != nullptr)
        {
            configure(MessageSecondValueLabel(), MessageSecondValueBox(), secondKey, m_secondValueEditsMaximum);
        }

        show(MessageSecondValueLabel(), secondKey != nullptr);
        show(MessageSecondValueBox(), secondKey != nullptr);

        MessageProtocolText().Text(resources::GetString(raw > 0 ? L"ValueUnitsMidi1" : L"ValueUnitsMidi2"));
        show(MessageProtocolText(), true);
    }

    _Use_decl_annotations_
    void EditorWindow::RefreshSequenceChoices(std::wstring const& selectedName)
    {
        SequenceCombo().Items().Clear();

        auto selected = -1;

        for (size_t index = 0; index < m_editor.Document().Sequences.size(); ++index)
        {
            auto const& sequence = m_editor.Document().Sequences[index];

            ::midiapp::AppendKeyedChoice(SequenceCombo().Items(), sequence.Name, sequence.Name);

            if (sequence.Name == selectedName)
            {
                selected = static_cast<int32_t>(index);
            }
        }

        SequenceCombo().SelectedIndex(selected);

        auto const* const sequence = m_editor.Document().FindSequence(selectedName);

        EditSequenceButton().IsEnabled(sequence != nullptr);
        DeleteSequenceButton().IsEnabled(sequence != nullptr);

        SequenceCaption().Text(sequence == nullptr
            ? resources::GetString(L"SequenceNoneChosen")
            : resources::FormatString(
                L"SequenceStepCountFormat", static_cast<int32_t>(sequence->Steps.size())));
    }

    // ---------------------------------------------------------------- look

    _Use_decl_annotations_
    void EditorWindow::OnBoundsChanged(foundation::IInspectable const& sender, controls::TextChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const* const control = SingleSelectedControl();

            if (control == nullptr)
            {
                // Several: the numbers are the box around them all.
                if (m_editor.Selection().size() > 1)
                {
                    auto const bounds = m_editor.SelectionBounds();

                    if (m_editor.SetSelectionBounds(
                        ParseNumber(BoundsX().Text(), bounds.X),
                        ParseNumber(BoundsY().Text(), bounds.Y),
                        ParseNumber(BoundsWidth().Text(), bounds.Width),
                        ParseNumber(BoundsHeight().Text(), bounds.Height)))
                    {
                        RebuildSurface();
                        UpdateStatusBar();
                        MarkChanged();
                    }
                }

                return;
            }

            auto const id = control->Id;

            // Typed in, so it is exact and never snapped. The grid is for dragging.
            auto const x = ParseNumber(BoundsX().Text(), control->X);
            auto const y = ParseNumber(BoundsY().Text(), control->Y);
            auto const width = ParseNumber(BoundsWidth().Text(), control->Width);
            auto const height = ParseNumber(BoundsHeight().Text(), control->Height);

            // The inspector is deliberately not refreshed here. Rewriting the box somebody is
            // typing in would move their caret, and a half-typed number would be rounded under
            // their hands.
            if (m_editor.SetControlBounds(id, x, y, width, height))
            {
                RebuildSurface();
                UpdateStatusBar();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to set the control bounds.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnAspectLockToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlAspectLocked(control->Id, AspectLockToggle().IsChecked().GetBoolean()))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnLabelChanged(foundation::IInspectable const& sender, controls::TextChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        // The name is edited in two places — the heading and the Label row — and they have to
        // stay in step without setting each other off.
        auto const fromTitle = sender.try_as<controls::TextBox>() == InspectorTitleText();

        auto const* const control = SingleSelectedControl();

        // Without one control, the heading names a whole group or counts several, and a count is
        // read only. A page is renamed from the page rail.
        if (control == nullptr)
        {
            auto const groupId = m_editor.SelectedGroupId();

            if (fromTitle &&
                !groupId.empty() &&
                m_editor.SetGroupName(groupId, std::wstring{ InspectorTitleText().Text() }))
            {
                RebuildOutline();
                MarkChanged();
            }

            return;
        }

        auto const text = std::wstring{ fromTitle ? InspectorTitleText().Text() : LabelBox().Text() };

        auto const id = control->Id;

        if (m_editor.SetControlLabel(id, text))
        {
            RebuildSurface();
            RebuildOutline();

            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            if (fromTitle)
            {
                LabelBox().Text(winrt::hstring{ text });
            }
            else
            {
                InspectorTitleText().Text(winrt::hstring{ text });
            }

            m_updatingInspector = previous;

            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnLabelWidthChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const value = LabelWidthBox().Value();

        if (!std::isfinite(value))
        {
            return;
        }

        auto changed = false;

        {
            glass::EditBatch batch{ m_editor };

            for (auto const& id : EditTargets())
            {
                if (auto const* const control = m_editor.Document().FindControl(id))
                {
                    auto style = control->LabelLook;
                    style.WidthPercent = value;

                    changed = m_editor.SetControlLabelStyle(id, style) || changed;
                }
            }
        }

        if (changed)
        {
            RebuildSurface();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnLabelFontClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        // Several at once start from the first one's font, and the result goes on all of them.
        if (auto const targets = EditTargets(); !targets.empty())
        {
            ShowLabelFontDialog(targets.front());
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnKindChanged(foundation::IInspectable const& sender, controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();
        auto const index = KindCombo().SelectedIndex();

        if (control == nullptr || index < 0 || index >= static_cast<int32_t>(std::size(KindOrder)))
        {
            return;
        }

        if (m_editor.SetControlKind(control->Id, KindOrder[index]))
        {
            RebuildSurface();
            RebuildOutline();
            RefreshInspector();
            MarkChanged();
        }
    }

    // ---------------------------------------------------------------- theme overrides

    _Use_decl_annotations_
    void EditorWindow::SyncStyleSegments(glass::ControlStyleOverride style)
    {
        StyleThemeSegment().IsChecked(style == glass::ControlStyleOverride::UseTheme);
        StylePlateSegment().IsChecked(style == glass::ControlStyleOverride::Plate);
        StyleOutlineSegment().IsChecked(style == glass::ControlStyleOverride::Outline);
        StyleSolidSegment().IsChecked(style == glass::ControlStyleOverride::Solid);
        StyleBareSegment().IsChecked(style == glass::ControlStyleOverride::Bare);
    }

    _Use_decl_annotations_
    void EditorWindow::OnStyleChecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector || !m_loaded)
        {
            return;
        }

        try
        {
            auto const toggle = sender.try_as<controls::Primitives::ToggleButton>();
            auto const targets = EditTargets();

            if (toggle == nullptr || targets.empty())
            {
                return;
            }

            auto const tag = std::wstring{ winrt::unbox_value_or<winrt::hstring>(toggle.Tag(), L"") };

            auto const style =
                tag == L"theme" ? glass::ControlStyleOverride::UseTheme :
                tag == L"plate" ? glass::ControlStyleOverride::Plate :
                tag == L"outline" ? glass::ControlStyleOverride::Outline :
                tag == L"solid" ? glass::ControlStyleOverride::Solid :
                glass::ControlStyleOverride::Bare;

            // One group, so picking a segment turns the others off. Nothing else does that for
            // a row of ToggleButtons.
            auto const previous = m_updatingInspector;
            m_updatingInspector = true;
            SyncStyleSegments(style);
            m_updatingInspector = previous;

            auto changed = false;

            {
                glass::EditBatch batch{ m_editor };

                for (auto const& id : targets)
                {
                    changed = m_editor.SetControlStyle(id, style) || changed;
                }
            }

            if (changed)
            {
                RebuildSurface();
                RefreshInspector();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the control style.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnStyleUnchecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector || !m_loaded)
        {
            return;
        }

        try
        {
            auto const toggle = sender.try_as<controls::Primitives::ToggleButton>();
            auto const selected = m_editor.SelectedControls();

            if (toggle == nullptr || selected.empty())
            {
                return;
            }

            // Clicking the segment that is already on leaves it on. Turning the last one off
            // would show a style group that claims the control is drawn no way at all.
            auto const tag = std::wstring{ winrt::unbox_value_or<winrt::hstring>(toggle.Tag(), L"") };

            auto const style =
                tag == L"theme" ? glass::ControlStyleOverride::UseTheme :
                tag == L"plate" ? glass::ControlStyleOverride::Plate :
                tag == L"outline" ? glass::ControlStyleOverride::Outline :
                tag == L"solid" ? glass::ControlStyleOverride::Solid :
                glass::ControlStyleOverride::Bare;

            auto const allThisStyle = std::all_of(selected.begin(), selected.end(),
                [style](glass::Control const* control) { return control->Style == style; });

            if (allThisStyle)
            {
                auto const previous = m_updatingInspector;
                m_updatingInspector = true;
                toggle.IsChecked(true);
                m_updatingInspector = previous;
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to return the control style to the theme.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnLabelPlacedChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const index = LabelPlacedCombo().SelectedIndex();
        auto const targets = EditTargets();

        if (targets.empty() || index < 0 || index >= static_cast<int32_t>(std::size(LabelPlacedOrder)))
        {
            return;
        }

        auto const placement = LabelPlacedOrder[index];

        auto changed = false;

        {
            glass::EditBatch batch{ m_editor };

            for (auto const& id : targets)
            {
                // Choosing a placement from the list is choosing a rule, so it throws away the
                // box that was dragged by hand. Custom itself is not choosable from here: it only
                // means "wherever the handles were dragged to", and with no box there is nothing
                // for it to mean.
                if (placement != glass::LabelPlacementOverride::Custom)
                {
                    changed = m_editor.ClearControlLabelBox(id) || changed;
                    changed = m_editor.SetControlLabelPlacement(id, placement) || changed;
                }
            }
        }

        if (changed)
        {
            RebuildSurface();
            RefreshInspector();
            MarkChanged();
        }
        else
        {
            // Picking Custom with nothing dragged leaves the list saying something the control
            // is not doing, so it snaps back to what is true.
            RefreshInspector();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnShowValueChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const index = ShowValueCombo().SelectedIndex();
        auto const targets = EditTargets();

        if (targets.empty() || index < 0 || index >= static_cast<int32_t>(std::size(ShowValueOrder)))
        {
            return;
        }

        auto changed = false;

        {
            glass::EditBatch batch{ m_editor };

            for (auto const& id : targets)
            {
                changed = m_editor.SetControlShowValue(id, ShowValueOrder[index]) || changed;
            }
        }

        if (changed)
        {
            RebuildSurface();
            MarkChanged();
        }
    }

    // ---------------------------------------------------------------- the tabs

    namespace
    {
        // A Tag set in XAML is a string, whatever it looks like. Unboxing one as an int gives
        // the fallback silently, which turned the tab handlers into a pair that called each
        // other until the stack ran out.
        int32_t TagIndex(_In_ foundation::IInspectable const& sender) noexcept
        {
            try
            {
                auto const element = sender.try_as<xaml::FrameworkElement>();

                if (element == nullptr)
                {
                    return 0;
                }

                auto const tag = std::wstring{ winrt::unbox_value_or<winrt::hstring>(element.Tag(), L"0") };

                return tag.empty() ? 0 : std::stoi(tag);
            }
            catch (...)
            {
                return 0;
            }
        }
    }

    // Underline tabs behave like radio buttons: exactly one is on, and unpicking the one that is
    // on puts it straight back rather than leaving the strip showing none.
    _Use_decl_annotations_
    void EditorWindow::SelectInspectorTab(int32_t index)
    {
        try
        {
            m_inspectorTab = index;

            LookTab().IsChecked(index == 0);
            MidiTab().IsChecked(index == 1);
            MidiInTab().IsChecked(index == 2);
            BehaviorTab().IsChecked(index == 3);

            auto const show = [](xaml::UIElement const& element, bool visible)
                {
                    element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                };

            show(LookTabLine(), index == 0);
            show(MidiTabLine(), index == 1);
            show(MidiInTabLine(), index == 2);
            show(BehaviorTabLine(), index == 3);

            show(LookPane(), index == 0);
            show(MidiPane(), index == 1);
            show(MidiInPane(), index == 2);
            show(BehaviorPane(), index == 3);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the inspector tab.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnInspectorTabChecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (!m_loaded)
        {
            return;
        }

        if (auto const toggle = sender.try_as<controls::Primitives::ToggleButton>())
        {
            SelectInspectorTab(TagIndex(sender));
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnInspectorTabUnchecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (!m_loaded)
        {
            return;
        }

        if (auto const toggle = sender.try_as<controls::Primitives::ToggleButton>())
        {
            if (TagIndex(sender) == m_inspectorTab)
            {
                toggle.IsChecked(true);
            }
        }
    }

    _Use_decl_annotations_
    void EditorWindow::SelectLeftTab(int32_t index)
    {
        try
        {
            m_leftTab = index;

            PaletteTab().IsChecked(index == 0);
            OutlineTab().IsChecked(index == 1);

            auto const show = [](xaml::UIElement const& element, bool visible)
                {
                    element.Visibility(visible ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
                };

            show(PaletteTabLine(), index == 0);
            show(OutlineTabLine(), index == 1);

            show(PalettePane(), index == 0);
            show(OutlinePane(), index == 1);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the left pane tab.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnLeftTabChecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (!m_loaded)
        {
            return;
        }

        if (auto const toggle = sender.try_as<controls::Primitives::ToggleButton>())
        {
            SelectLeftTab(TagIndex(sender));
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnLeftTabUnchecked(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (!m_loaded)
        {
            return;
        }

        if (auto const toggle = sender.try_as<controls::Primitives::ToggleButton>())
        {
            if (TagIndex(sender) == m_leftTab)
            {
                toggle.IsChecked(true);
            }
        }
    }

    // ---------------------------------------------------------------- the header menu

    _Use_decl_annotations_
    void EditorWindow::OnDuplicateSelectionClick(
        foundation::IInspectable const& sender,
        xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_editor.DuplicateSelection())
        {
            RebuildSurface();
            RebuildOutline();
            RefreshInspector();
            UpdateStatusBar();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnDeleteSelectionClick(
        foundation::IInspectable const& sender,
        xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_editor.DeleteSelection())
        {
            RebuildSurface();
            RebuildOutline();
            RefreshInspector();
            UpdateStatusBar();
            MarkChanged();
        }
    }

    // The control drawn the way it will actually look, so a style or a color is judged rather
    // than imagined. One control on its own deck, at whatever size fits the box.
    _Use_decl_annotations_
    void EditorWindow::RefreshPreview(glass::Control const& control)
    {
        try
        {
            PreviewDeck().Fill(glass::MakeDeckBrush(m_theme.Deck));

            glass::LayoutDocument single{};

            single.PageWidth = 244;
            single.PageHeight = 92;

            glass::Page page{};

            auto copy = control;

            // Centered at its own size, unless it is bigger than the box.
            auto const scale = std::min(1.0,
                std::min(200.0 / std::max(1.0, control.Width), 64.0 / std::max(1.0, control.Height)));

            copy.Width = std::max(8.0, control.Width * scale);
            copy.Height = std::max(8.0, control.Height * scale);
            copy.X = (single.PageWidth - copy.Width) / 2.0;
            copy.Y = (single.PageHeight - copy.Height) / 2.0 - 6.0;

            page.Controls.push_back(copy);
            single.Pages.push_back(std::move(page));

            PreviewCanvas().Width(single.PageWidth);
            PreviewCanvas().Height(single.PageHeight);

            m_preview.Teardown();
            m_preview.Build(PreviewCanvas(), single, m_theme, 0);
            m_preview.SetValue(0, control.DefaultValue > 0.0 ? control.DefaultValue : 0.62);

            // The wall and its texture under the control, the glass over it.
            glass::ApplyDeckOverlay(
                PreviewDeck(), m_theme, single.PageWidth, single.PageHeight, 1.0,
                glass::DeckOverlayLayer::BeneathControls);

            glass::ApplyDeckOverlay(
                PreviewCanvas(), m_theme, single.PageWidth, single.PageHeight, 1.0,
                glass::DeckOverlayLayer::AboveControls);

            if (auto const element = m_preview.ElementAt(0))
            {
                element.IsHitTestVisible(false);

                // The inspector above already names the control; a screen reader reading the
                // preview too would say everything twice.
                xaml::Automation::AutomationProperties::SetAccessibilityView(
                    element, xaml::Automation::Peers::AccessibilityView::Raw);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to draw the preview.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnHueSlotClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        auto const button = sender.try_as<controls::Button>();
        auto const targets = EditTargets();

        if (targets.empty() || button == nullptr)
        {
            return;
        }

        auto const slot = winrt::unbox_value_or<int32_t>(button.Tag(), 0);

        auto changed = false;

        {
            glass::EditBatch batch{ m_editor };

            for (auto const& id : targets)
            {
                changed = m_editor.SetControlHueSlot(id, slot) || changed;
            }
        }

        if (changed)
        {
            RebuildSurface();
            MarkChanged();
        }
    }

    // ---------------------------------------------------------------- what it sends

    _Use_decl_annotations_
    void EditorWindow::OnMessageSelectionChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        ReadMessageSelection();

        RemoveMessageButton().IsEnabled(m_messageIndex >= 0);
        ShowMessageSelectionNote();

        RefreshMessageFields();
    }

    _Use_decl_annotations_
    void EditorWindow::OnAddMessageClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        auto const* const control = SingleSelectedControl();

        if (control != nullptr && m_editor.AddMessage(control->Id))
        {
            m_messageIndex = static_cast<int32_t>(SingleSelectedControl()->Messages.size()) - 1;
            ForgetMessageSelection();

            RefreshMessageList();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnRemoveMessageClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        auto const* const control = SingleSelectedControl();
        auto const indexes = SelectedMessageIndexes();

        if (control != nullptr && !indexes.empty() &&
            (indexes.size() == 1
                ? m_editor.RemoveMessage(control->Id, indexes.front())
                : m_editor.RemoveMessages(control->Id, indexes)))
        {
            m_messageIndex = -1;
            ForgetMessageSelection();

            RefreshMessageList();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageFieldChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const* const control = SingleSelectedControl();

            if (control == nullptr ||
                m_messageIndex < 0 ||
                m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
            {
                return;
            }

            auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

            auto const triggerIndex = TriggerCombo().SelectedIndex();
            auto const kindIndex = KindMessageCombo().SelectedIndex();
            auto const deviceIndex = DeviceCombo().SelectedIndex();
            auto const groupIndex = GroupCombo().SelectedIndex();
            auto const channelIndex = ChannelCombo().SelectedIndex();

            if (triggerIndex >= 0 && triggerIndex < static_cast<int32_t>(std::size(TriggerOrder)))
            {
                message.Trigger = TriggerOrder[triggerIndex];
            }

            if (deviceIndex >= 0 && deviceIndex < static_cast<int32_t>(m_editor.Document().Devices.size()))
            {
                message.DeviceName = m_editor.Document().Devices[static_cast<size_t>(deviceIndex)].Name;
            }

            // The list only holds the groups the device declares, so its index is not the group
            // number. m_groupChoices is what turns one into the other.
            if (groupIndex >= 0 && groupIndex < static_cast<int32_t>(m_groupChoices.size()))
            {
                message.GroupIndex = m_groupChoices[static_cast<size_t>(groupIndex)];
            }

            if (channelIndex >= 0)
            {
                message.ChannelIndex = channelIndex;
            }

            if (control->Kind == glass::ControlKind::Switch)
            {
                auto const positionIndex = SwitchPositionCombo().SelectedIndex();

                if (positionIndex >= 0)
                {
                    message.Position = positionIndex - 1;
                }
            }

            if (kindIndex >= 0 && kindIndex < static_cast<int32_t>(m_whatChoices.size()))
            {
                auto const [kind, function] = m_whatChoices[static_cast<size_t>(kindIndex)];

                if (kind != glass::MessageKind::MackieControl)
                {
                    message.Kind = kind;

                    // An RPN or NRPN number goes up to 16383; every other kind stops at 127.
                    if (!glass::HasBankAndIndex(message.Kind))
                    {
                        message.Number = (std::min)(message.Number, 127u);
                    }
                }
                else if (function != glass::MackieNoFunction)
                {
                    // A function is the whole message, so it is sent whenever the control moves.
                    message.Kind = kind;
                    message.Number = function;
                    message.Trigger = glass::MessageTrigger::Changes;
                    message.ChannelIndex = 0;
                    message.Position = -1;
                }
            }

            auto const id = control->Id;
            auto const index = static_cast<size_t>(m_messageIndex);

            if (IsEditingSeveralMessages())
            {
                ApplyMessageFieldToSelection(sender, message);
                return;
            }

            if (m_editor.SetMessage(id, index, message))
            {
                RefreshMessageList();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the message.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageNumberChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control == nullptr ||
            m_messageIndex < 0 ||
            m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return;
        }

        auto const value = MessageNumberBox().Value();

        if (!std::isfinite(value))
        {
            return;
        }

        if (IsEditingSeveralMessages())
        {
            auto const number = static_cast<uint32_t>(std::clamp(std::lround(value), 0L, 127L));

            EditSelectedMessages([number](glass::ControlMessage& m) { m.Number = number; return true; }, true);
            return;
        }

        auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

        message.Number = static_cast<uint32_t>(std::clamp(std::lround(value), 0L, 127L));

        auto const id = control->Id;
        auto const index = static_cast<size_t>(m_messageIndex);

        if (m_editor.SetMessage(id, index, message))
        {
            RefreshMessageList();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageValueChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control == nullptr ||
            m_messageIndex < 0 ||
            m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return;
        }

        auto const shown = sender.Value();

        if (!std::isfinite(shown))
        {
            return;
        }

        if (IsEditingSeveralMessages())
        {
            SetSelectedMessageValues(shown, sender == MessageSecondValueBox());
            return;
        }

        auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

        auto const editsMaximum = sender == MessageSecondValueBox()
            ? m_secondValueEditsMaximum
            : m_valueEditsMaximum;

        auto const value = glass::ValueFromShown(shown, message, RowProtocol(m_editor.Document(), message));

        (editsMaximum ? message.Maximum : message.Minimum) = value;

        auto const id = control->Id;
        auto const index = static_cast<size_t>(m_messageIndex);

        // The list is left alone so the field keeps focus while somebody types or spins it.
        if (m_editor.SetMessage(id, index, message))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnMessageParameterChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const* const control = SingleSelectedControl();

            if (control == nullptr ||
                m_messageIndex < 0 ||
                m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
            {
                return;
            }

            auto const bank = ParameterBankBox().Value();
            auto const index = ParameterIndexBox().Value();

            if (!std::isfinite(bank) || !std::isfinite(index))
            {
                return;
            }

            if (IsEditingSeveralMessages())
            {
                auto const number = glass::ControllerNumber(
                    static_cast<uint32_t>(std::clamp(std::lround(bank), 0L, 127L)),
                    static_cast<uint32_t>(std::clamp(std::lround(index), 0L, 127L)));

                // Only rows that take a bank and an index have one to set.
                EditSelectedMessages([number](glass::ControlMessage& m)
                    {
                        if (!glass::HasBankAndIndex(m.Kind))
                        {
                            return false;
                        }

                        m.Number = number;
                        return true;
                    }, true);

                return;
            }

            auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

            message.Number = glass::ControllerNumber(
                static_cast<uint32_t>(std::clamp(std::lround(bank), 0L, 127L)),
                static_cast<uint32_t>(std::clamp(std::lround(index), 0L, 127L)));

            auto const id = control->Id;
            auto const messageIndex = static_cast<size_t>(m_messageIndex);

            if (m_editor.SetMessage(id, messageIndex, message))
            {
                RefreshMessageList();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the message parameter.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnPerNoteControllerChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const value = PerNoteControllerBox().Value();

        if (!std::isfinite(value))
        {
            return;
        }

        SetPerNoteController(static_cast<uint32_t>(
            std::clamp(std::lround(value), 0L, static_cast<long>(glass::MaximumPerNoteController))));
    }

    _Use_decl_annotations_
    void EditorWindow::SetPerNoteController(uint32_t controller)
    {
        try
        {
            auto const* const control = SingleSelectedControl();

            if (control == nullptr ||
                m_messageIndex < 0 ||
                m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
            {
                return;
            }

            if (IsEditingSeveralMessages())
            {
                auto const clamped = (std::min)(controller, glass::MaximumPerNoteController);

                EditSelectedMessages([clamped](glass::ControlMessage& m)
                    {
                        if (!glass::IsPerNoteController(m.Kind))
                        {
                            return false;
                        }

                        m.Controller = clamped;
                        return true;
                    }, true);

                return;
            }

            auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

            message.Controller = (std::min)(controller, glass::MaximumPerNoteController);

            auto const id = control->Id;
            auto const index = static_cast<size_t>(m_messageIndex);

            if (m_editor.SetMessage(id, index, message))
            {
                RefreshMessageList();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the per-note controller.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnAttributeChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        CommitAttribute();
    }

    _Use_decl_annotations_
    void EditorWindow::OnAttributeKeyDown(
        foundation::IInspectable const& sender,
        xaml::Input::KeyRoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);

        if (args.Key() == winrt::Windows::System::VirtualKey::Enter)
        {
            args.Handled(true);
            CommitAttribute();
        }
    }

    void EditorWindow::CommitAttribute()
    {
        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const* const control = SingleSelectedControl();

            if (control == nullptr ||
                m_messageIndex < 0 ||
                m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
            {
                return;
            }

            auto message = control->Messages[static_cast<size_t>(m_messageIndex)];

            uint32_t type{ 0 };
            uint32_t data{ 0 };

            if (IsEditingSeveralMessages())
            {
                // A blank box, where the rows disagree, leaves that half as each row has it.
                auto const hasType = glass::TryParseHexNumber(std::wstring_view{ AttributeTypeBox().Text() }, glass::MaximumAttributeType, type);
                auto const hasData = glass::TryParseHexNumber(std::wstring_view{ AttributeDataBox().Text() }, glass::MaximumAttributeData, data);

                EditSelectedMessages([hasType, hasData, type, data](glass::ControlMessage& m)
                    {
                        if (m.Kind != glass::MessageKind::Note || (!hasType && !hasData))
                        {
                            return false;
                        }

                        if (hasType) { m.AttributeType = type; }
                        if (hasData) { m.AttributeData = data; }

                        return true;
                    }, true);

                return;
            }

            // A typo puts back what was there rather than quietly becoming zero.
            if (glass::TryParseHexNumber(std::wstring_view{ AttributeTypeBox().Text() }, glass::MaximumAttributeType, type))
            {
                message.AttributeType = type;
            }

            if (glass::TryParseHexNumber(std::wstring_view{ AttributeDataBox().Text() }, glass::MaximumAttributeData, data))
            {
                message.AttributeData = data;
            }

            auto const id = control->Id;
            auto const index = static_cast<size_t>(m_messageIndex);

            if (m_editor.SetMessage(id, index, message))
            {
                MarkChanged();
            }

            auto const previous = m_updatingInspector;
            m_updatingInspector = true;

            AttributeTypeBox().Text(winrt::hstring{ glass::FormatHexNumber(message.AttributeType, 2) });
            AttributeDataBox().Text(winrt::hstring{ glass::FormatHexNumber(message.AttributeData, 4) });

            m_updatingInspector = previous;
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change the note attribute.")
    }

    // ---------------------------------------------------------------- behavior

    _Use_decl_annotations_
    void EditorWindow::OnSendOnStartToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlSendsValueOnStart(control->Id, SendOnStartSwitch().IsOn()))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnReturnsToDefaultToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlReturnsToDefault(control->Id, ReturnsToDefaultSwitch().IsOn()))
        {
            // The surface reads this when it attaches the pointer handlers, so it has to be
            // rebuilt for the change to be felt rather than only saved.
            RebuildSurface();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnLightsFromCenterToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlLightsFromCenter(control->Id, LightsFromCenterSwitch().IsOn()))
        {
            // Turning it on can move the starting value to the middle, so the whole inspector
            // is read again rather than only the switch.
            RebuildSurface();
            RefreshInspector();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnDefaultValueChanged(
        foundation::IInspectable const& sender,
        controls::Primitives::RangeBaseValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlDefaultValue(control->Id, DefaultValueSlider().Value() / 100.0))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnDefaultValueYChanged(
        foundation::IInspectable const& sender,
        controls::Primitives::RangeBaseValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlDefaultValueY(control->Id, DefaultValueYSlider().Value() / 100.0))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnStartsOnToggled(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const* const control = SingleSelectedControl();

        if (control != nullptr &&
            m_editor.SetControlDefaultValue(control->Id, StartsOnSwitch().IsOn() ? 1.0 : 0.0))
        {
            // The page shows the switch the way it will open, so the change is seen as well as
            // saved.
            RebuildSurface();
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnSendIntervalChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const value = SendIntervalBox().Value();
        auto const* const control = SingleSelectedControl();

        if (control != nullptr && std::isfinite(value) &&
            m_editor.SetControlSendInterval(control->Id, static_cast<int32_t>(std::lround(value))))
        {
            MarkChanged();
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnPickupChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const index = PickupCombo().SelectedIndex();
        auto const* const control = SingleSelectedControl();

        if (control != nullptr && index >= 0 && index <= 2 &&
            m_editor.SetControlPickup(control->Id, static_cast<glass::PickupMode>(index)))
        {
            MarkChanged();
        }
    }

    // ---------------------------------------------------------------- the message payloads

    bool EditorWindow::TryEditSelectedMessage(_In_ std::function<bool(glass::ControlMessage&)> const& edit)
    {
        auto const* const control = SingleSelectedControl();

        if (control == nullptr ||
            m_messageIndex < 0 ||
            m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return false;
        }

        // A payload belongs to a kind of message, so with several rows picked it goes to every
        // picked row of the same kind as the one shown, and the others keep theirs.
        auto const kind = control->Messages[static_cast<size_t>(m_messageIndex)].Kind;

        return EditSelectedMessages([&edit, kind](glass::ControlMessage& message)
            {
                return message.Kind == kind && edit(message);
            }, true);
    }

    _Use_decl_annotations_
    void EditorWindow::OnSysExChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const text = std::wstring{ SysExBox().Text() };

            auto const bytes = glass::ParseHexBytes(text, glass::MaximumSystemExclusiveBytes);

            // Nothing readable means nothing is written. Half a dump is worse than none, and
            // saying so is more use than quietly keeping the last good value.
            if (bytes.empty() && !text.empty())
            {
                SysExCaption().Text(resources::GetString(L"SysExNotReadable"));
                return;
            }

            TryEditSelectedMessage([&bytes](glass::ControlMessage& message)
                {
                    if (message.SystemExclusive == bytes)
                    {
                        return false;
                    }

                    message.SystemExclusive = bytes;
                    return true;
                });

            SysExCaption().Text(bytes.empty()
                ? resources::GetString(L"SysExEmpty")
                : resources::FormatString(L"SysExByteCountFormat", static_cast<int32_t>(bytes.size())));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the system exclusive bytes.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnRawWordsChanged(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const words = glass::ParseHexWords(std::wstring{ RawWordsBox().Text() }, 4);

            TryEditSelectedMessage([&words](glass::ControlMessage& message)
                {
                    if (message.RawWords == words)
                    {
                        return false;
                    }

                    message.RawWords = words;
                    return true;
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the raw words.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnSequenceChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const index = SequenceCombo().SelectedIndex();

            if (index < 0 || index >= static_cast<int32_t>(m_editor.Document().Sequences.size()))
            {
                return;
            }

            auto const name = m_editor.Document().Sequences[static_cast<size_t>(index)].Name;

            if (TryEditSelectedMessage([&name](glass::ControlMessage& message)
                {
                    if (message.SequenceName == name)
                    {
                        return false;
                    }

                    message.SequenceName = name;
                    return true;
                }))
            {
                RefreshSequenceChoices(name);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to choose the sequence.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnTargetPageChanged(
        foundation::IInspectable const& sender,
        controls::SelectionChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        try
        {
            auto const index = TargetPageCombo().SelectedIndex();

            if (index < 0 || index >= static_cast<int32_t>(m_editor.Document().Pages.size()))
            {
                return;
            }

            auto const id = m_editor.Document().Pages[static_cast<size_t>(index)].Id;

            TryEditSelectedMessage([&id](glass::ControlMessage& message)
                {
                    if (message.TargetPageId == id)
                    {
                        return false;
                    }

                    message.TargetPageId = id;
                    return true;
                });
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to choose the page.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnSysExFromFileClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        try
        {
            std::vector<uint8_t> bytes{};

            if (!TryReadSystemExclusiveFile(bytes))
            {
                return;
            }

            TryEditSelectedMessage([&bytes](glass::ControlMessage& message)
                {
                    message.SystemExclusive = bytes;
                    return true;
                });

            RefreshMessageFields();
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to read the system exclusive file.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnNewSequenceClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        try
        {
            auto const name = m_editor.AddSequence(std::wstring{ resources::GetString(L"SequenceDefaultName") });

            if (name.empty())
            {
                return;
            }

            // The new sequence is what the row plays, so the next thing somebody does is add
            // steps to it rather than hunting for it in a list.
            TryEditSelectedMessage([&name](glass::ControlMessage& message)
                {
                    message.SequenceName = name;
                    return true;
                });

            RefreshSequenceChoices(name);
            MarkChanged();

            ShowSequenceDialog(name);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to add a sequence.")
    }

    _Use_decl_annotations_
    void EditorWindow::OnEditSequenceClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        auto const* const control = SingleSelectedControl();

        if (control == nullptr ||
            m_messageIndex < 0 ||
            m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return;
        }

        auto const name = control->Messages[static_cast<size_t>(m_messageIndex)].SequenceName;

        if (!name.empty())
        {
            ShowSequenceDialog(name);
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnDeleteSequenceClick(foundation::IInspectable const& sender, xaml::RoutedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        auto const* const control = SingleSelectedControl();

        if (control == nullptr ||
            m_messageIndex < 0 ||
            m_messageIndex >= static_cast<int32_t>(control->Messages.size()))
        {
            return;
        }

        auto const name = control->Messages[static_cast<size_t>(m_messageIndex)].SequenceName;

        if (m_editor.Document().FindSequence(name) != nullptr)
        {
            DeleteSequenceWithConfirmation(name);
        }
    }

    _Use_decl_annotations_
    winrt::fire_and_forget EditorWindow::DeleteSequenceWithConfirmation(std::wstring sequenceName)
    {
        auto strong = get_strong();
        auto asked = false;

        try
        {
            auto const users = m_editor.CountControlsUsingSequence(sequenceName);

            if (users > 1)
            {
                if (m_openDialog != nullptr)
                {
                    co_return;
                }

                controls::TextBlock body{};
                body.TextWrapping(xaml::TextWrapping::Wrap);
                body.Width(360.0);
                body.Text(resources::FormatString(
                    L"DeleteSequenceInUseFormat", sequenceName, std::to_wstring(users)));

                controls::ContentDialog dialog{};
                dialog.XamlRoot(RootGrid().XamlRoot());
                dialog.Title(box_value(resources::GetString(L"DeleteSequenceTitle")));
                dialog.PrimaryButtonText(resources::GetString(L"DeleteSequenceAccept"));
                dialog.CloseButtonText(resources::GetString(L"DialogCancel"));
                dialog.DefaultButton(controls::ContentDialogButton::Close);
                dialog.Content(body);

                asked = true;
                m_openDialog = dialog.ShowAsync();
                auto const result = co_await m_openDialog;
                m_openDialog = nullptr;

                if (result != controls::ContentDialogResult::Primary)
                {
                    co_return;
                }
            }

            if (m_editor.RemoveSequence(sequenceName))
            {
                RefreshInspector();
                MarkChanged();
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to delete the sequence.")

        if (asked)
        {
            m_openDialog = nullptr;
        }
    }

    _Use_decl_annotations_
    void EditorWindow::OnKeyboardOrderChanged(
        controls::NumberBox const& sender,
        controls::NumberBoxValueChangedEventArgs const& args)
    {
        UNREFERENCED_PARAMETER(sender);
        UNREFERENCED_PARAMETER(args);

        if (m_updatingInspector)
        {
            return;
        }

        auto const value = KeyboardOrderBox().Value();
        auto const* const control = SingleSelectedControl();

        if (control != nullptr && std::isfinite(value) &&
            m_editor.SetKeyboardOrder(control->Id, static_cast<int32_t>(std::lround(value))))
        {
            RebuildOutline();
            UpdateOverlay();
            MarkChanged();
        }
    }
}
