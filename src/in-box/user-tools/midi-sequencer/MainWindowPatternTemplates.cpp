// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Starter patterns and hearing steps (design section 27). Templates in a pattern's header lists
// drum machine style starters for a drum pattern, and basslines and sequences in a chosen key for
// a melodic one. When the pattern already has steps, it asks whether to replace them or to add the
// template on top. New acid line, under the key, makes a random acid bassline the same way (design
// section 52). Hear steps plays a step's sound as it's turned on, so a drum can be heard while
// it's being added.

#include "pch.h"
#include "MainWindow.xaml.h"
#include "ClipEditorWidgets.h"

#include "NoteSpelling.h"
#include "PatternTemplates.h"
#include "SequencePatternDynamics.h"
#include "SequencePatternEvents.h"
#include "SequencePatternSlide.h"
#include "SequencePatternTiming.h"
#include "StringResources.h"

namespace res = ::midisequencer::resources;

namespace winrt::midisequencer::implementation
{
    namespace
    {
        // How long a step heard while editing sounds.
        constexpr uint64_t StepPreviewMilliseconds = 250;

        wchar_t const* GroupKey(seq::PatternTemplateGroup group) noexcept
        {
            switch (group)
            {
            case seq::PatternTemplateGroup::Electronic: return L"PatternTemplateGroupElectronic";
            case seq::PatternTemplateGroup::HipHop: return L"PatternTemplateGroupHipHop";
            case seq::PatternTemplateGroup::World: return L"PatternTemplateGroupWorld";
            case seq::PatternTemplateGroup::Basslines: return L"PatternTemplateGroupBasslines";
            case seq::PatternTemplateGroup::Sequences: return L"PatternTemplateGroupSequences";
            case seq::PatternTemplateGroup::DrumMachine:
            default: return L"PatternTemplateGroupDrumMachine";
            }
        }

        winrt::hstring TemplateName(std::wstring_view id)
        {
            return res::GetString(L"PatternTemplate" + std::wstring{ id });
        }
    }

    // ---------------------------------------------------------------- the Templates menu

    void ClipEditorController::OnPatternTemplatesOpening(foundation::IInspectable const&, foundation::IInspectable const&)
    {
        try
        {
            auto menu = Widgets().PatternTemplatesMenu;
            menu.Items().Clear();

            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value())
            {
                return;
            }

            auto const mode = clip->Pattern->Mode;
            auto weak = WeakEditor();

            // A melodic template goes in a key, chosen here and kept while the window is open.
            if (mode == seq::PatternMode::Melodic)
            {
                controls::MenuFlyoutSubItem key{};
                key.Text(res::FormatString(L"PatternTemplateKeyFormat", seq::PlainNoteName(static_cast<uint8_t>(m_templateKey % 12))));

                for (uint8_t i = 0; i < 12; ++i)
                {
                    controls::RadioMenuFlyoutItem item{};
                    item.Text(winrt::hstring{ seq::PlainNoteName(i) });
                    item.GroupName(L"PatternTemplateKey");
                    item.IsChecked(i == m_templateKey);

                    item.Click([weak, i](auto&&, auto&&)
                    {
                        if (auto strong = weak.get())
                        {
                            strong->m_templateKey = i;
                        }
                    });

                    key.Items().Append(item);
                }

                menu.Items().Append(key);

                // A random acid line in the chosen key, different each click.
                controls::MenuFlyoutItem acid{};
                acid.Text(res::GetString(L"PatternNewAcidLine"));
                controls::ToolTipService::SetToolTip(acid, winrt::box_value(res::GetString(L"PatternNewAcidLineHelp")));
                automation::AutomationProperties::SetHelpText(acid, res::GetString(L"PatternNewAcidLineHelp"));

                acid.Click([weak](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->UseNewAcidLine();
                    }
                });

                menu.Items().Append(acid);
                menu.Items().Append(controls::MenuFlyoutSeparator{});
            }

            // The templates for this kind of pattern, a submenu for each group, in the list's order.
            controls::MenuFlyoutSubItem group{ nullptr };
            std::optional<seq::PatternTemplateGroup> groupShown{};

            for (auto const& source : seq::PatternTemplates())
            {
                if (source.Mode != mode)
                {
                    continue;
                }

                if (!groupShown.has_value() || *groupShown != source.Group)
                {
                    group = controls::MenuFlyoutSubItem{};
                    group.Text(res::GetString(GroupKey(source.Group)));
                    menu.Items().Append(group);
                    groupShown = source.Group;
                }

                controls::MenuFlyoutItem item{};
                item.Text(TemplateName(source.Id));
                controls::ToolTipService::SetToolTip(item, winrt::box_value(res::FormatString(L"PatternTemplateTempoFormat", static_cast<uint32_t>(source.BeatsPerMinute))));

                item.Click([weak, id = std::wstring{ source.Id }](auto&&, auto&&)
                {
                    if (auto strong = weak.get())
                    {
                        strong->UsePatternTemplate(id);
                    }
                });

                group.Items().Append(item);
            }
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to list the templates.")
    }

    _Use_decl_annotations_
    void ClipEditorController::UsePatternTemplate(std::wstring const& id) noexcept
    {
        try
        {
            auto const source = seq::FindPatternTemplate(id);
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (source == nullptr || clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->Mode != source->Mode)
            {
                return;
            }

            auto const name = std::wstring{ TemplateName(source->Id) };
            auto const made = std::make_shared<seq::PatternSettings const>(seq::MakePatternFromTemplate(*source, m_templateKey, clip->Pattern->Channel));

            UseMadePattern(made, std::wstring{ res::FormatString(L"UndoUseTemplateFormat", name) }, std::wstring{ res::FormatString(L"UndoAddTemplateFormat", name) },
                res::FormatString(L"PatternTemplateAskTitleFormat", name), res::GetString(L"PatternTemplateAskText"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the template.")
    }

    void ClipEditorController::UseNewAcidLine() noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->Mode != seq::PatternMode::Melodic)
            {
                return;
            }

            // A new seed each click, from the clip's own, so each click makes a different line.
            ++m_acidLineCount;
            auto const seed = clip->Seed ^ (m_acidLineCount * 0x9E3779B9u);
            auto const made = std::make_shared<seq::PatternSettings const>(seq::MakeAcidLine(m_templateKey, seed, clip->Pattern->Channel));

            UseMadePattern(made, std::wstring{ res::GetString(L"UndoUseAcidLine") }, std::wstring{ res::GetString(L"UndoAddAcidLine") },
                res::GetString(L"PatternAcidLineAskTitle"), res::GetString(L"PatternAcidLineAskText"));
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to make an acid line.")
    }

    _Use_decl_annotations_
    void ClipEditorController::UseMadePattern(
        std::shared_ptr<seq::PatternSettings const> const& made,
        std::wstring const& replaceName,
        std::wstring const& addName,
        winrt::hstring const& askTitle,
        winrt::hstring const& askText) noexcept
    {
        try
        {
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (made == nullptr || clip == nullptr || !clip->Pattern.has_value() || clip->Pattern->Mode != made->Mode)
            {
                return;
            }

            // Applied as one undo step, to the clip that was open when it was picked.
            auto const use = [weak = WeakEditor(), clipId = ClipId(), replaceName, addName, made](bool replace)
            {
                auto strong = weak.get();

                if (strong == nullptr || strong->ClipId() != clipId)
                {
                    return;
                }

                strong->m_pattern.ClearSelection();

                strong->EditPattern(replace ? replaceName : addName,
                    [&made, replace](seq::PatternSettings& pattern)
                    {
                        if (replace)
                        {
                            // Settings this version doesn't know stay with the pattern, and so
                            // do its Humanize, its timing, its dynamics, how it slides and its
                            // event lanes.
                            auto replaced = *made;
                            replaced.Unknown = pattern.Unknown;
                            replaced.Humanize = pattern.Humanize;
                            seq::KeepPatternTiming(pattern, replaced);
                            seq::KeepPatternDynamics(pattern, replaced);
                            seq::KeepPatternSlide(pattern, replaced);
                            seq::KeepPatternEvents(pattern, replaced);
                            pattern = std::move(replaced);
                        }
                        else
                        {
                            seq::OverlayPattern(pattern, *made);
                        }
                    });

                // A melodic step turned on next starts from the root.
                if (made->Mode == seq::PatternMode::Melodic && !made->Lanes.empty())
                {
                    strong->m_pattern.SetNextNote(made->Lanes.front().Note);
                }
            };

            if (!seq::PatternHasSteps(*clip->Pattern))
            {
                use(true);
                return;
            }

            // Steps are on already: replace them, or add the new steps on top of them.
            [](ClipEditorRef strong, winrt::hstring title, winrt::hstring ask, std::function<void(bool)> answer) -> winrt::fire_and_forget
            {
                try
                {
                    controls::TextBlock text{};
                    text.Text(ask);
                    text.TextWrapping(xaml::TextWrapping::Wrap);
                    text.MaxWidth(440);

                    controls::ContentDialog dialog{};
                    auto const checkTarget = strong->CheckClipEditorDialog(false);
                    dialog.XamlRoot(strong->Widgets().EditorPanel.XamlRoot());
                    dialog.Title(winrt::box_value(title));
                    dialog.Content(text);
                    dialog.PrimaryButtonText(res::GetString(L"PatternTemplateReplace"));
                    dialog.SecondaryButtonText(res::GetString(L"PatternTemplateAddOnTop"));
                    dialog.CloseButtonText(res::GetString(L"DialogCancel"));
                    dialog.DefaultButton(controls::ContentDialogButton::Primary);
                    dialog.RequestedTheme(strong->Widgets().EditorPanel.ActualTheme());

                    auto const result = co_await dialog.ShowAsync();

                    if (result == controls::ContentDialogResult::None || !checkTarget()) { co_return; }
                    if (result == controls::ContentDialogResult::Primary)
                    {
                        answer(true);
                    }
                    else if (result == controls::ContentDialogResult::Secondary)
                    {
                        answer(false);
                    }
                }
                MIDIAPP_CATCH_AND_LOG(L"Unable to ask how to use the template.")
            }(KeepEditor(), askTitle, askText, use);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to use the template.")
    }

    // ---------------------------------------------------------------- hearing steps

    void ClipEditorController::OnPatternHearClick(foundation::IInspectable const&, xaml::RoutedEventArgs const&)
    {
        try
        {
            seq::AppSettings::Current().HearPatternSteps(Widgets().PatternHearToggle.IsChecked().GetBoolean());
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to change whether steps are heard.")
    }

    _Use_decl_annotations_
    void ClipEditorController::HearPatternStep(uint8_t note, uint16_t velocity) noexcept
    {
        try
        {
            if (!seq::AppSettings::Current().HearPatternSteps())
            {
                return;
            }

            auto const track = EditorTrack();
            auto const clip = seq::FindClip(App().m_doc, ClipId());

            if (track == nullptr || track->Destination.Endpoint.IsEmpty() || clip == nullptr || !clip->Pattern.has_value())
            {
                return;
            }

            // On the pattern's channel unless the track's destination sets one, the same as when
            // the pattern plays. A drum pattern is usually on channel 10.
            seq::Note value{};
            value.Number = static_cast<uint8_t>(note & 0x7F);
            value.Channel = clip->Pattern->Channel;
            value.Velocity = std::max<uint16_t>(velocity, 1);
            value.ReleaseVelocity = 0x8000;

            uint32_t on[2]{};
            uint32_t off[2]{};
            seq::BuildNoteOn(value, track->Destination.Group, on);
            seq::BuildNoteOff(value, track->Destination.Group, off);

            App().SendNow(track->Destination, on, 2);

            // The note off goes now as well, for the service to send a moment later, so nothing
            // here has to remember the note or keep a timer.
            auto const later = midi2::MidiClock::Now() + midi2::MidiClock::TimestampFrequency() * StepPreviewMilliseconds / 1000;
            App().SendNow(track->Destination, off, 2, later);
        }
        MIDIAPP_CATCH_AND_LOG(L"Unable to play a step.")
    }
}
