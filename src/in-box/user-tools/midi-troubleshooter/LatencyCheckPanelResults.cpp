// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The results half of the DPC latency check page: the plain-words answer, the drivers that held
// audio up, and the technical report. See LatencyCheckPanel.xaml.h.

#include "pch.h"
#include "LatencyCheckPanel.xaml.h"

#include "LatencyCheckText.h"
#include "LatencyReportWriter.h"
#include "StringResources.h"

namespace latency = ::miditroubleshooter::latency;
namespace res = ::miditroubleshooter::resources;

namespace winrt::miditroubleshooter::implementation
{
    namespace
    {
        controls::InfoBarSeverity SeverityFor(_In_ latency::Verdict const verdict) noexcept
        {
            switch (verdict)
            {
            case latency::Verdict::Good: return controls::InfoBarSeverity::Success;
            case latency::Verdict::Caution: return controls::InfoBarSeverity::Warning;
            case latency::Verdict::Problem: return controls::InfoBarSeverity::Error;
            case latency::Verdict::NotEnoughData:
            default: return controls::InfoBarSeverity::Informational;
            }
        }

        // a line that has nothing to say takes no room
        void SetLine(_In_ controls::TextBlock const& block, _In_ std::wstring const& text)
        {
            block.Text(text);
            block.Visibility(text.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
        }

        // OverviewTile severities: 0 OK, 1 warning, 2 error, 3 information, 4 not used
        int32_t TileSeverity(_In_ latency::Verdict const verdict) noexcept
        {
            switch (verdict)
            {
            case latency::Verdict::Good: return 0;
            case latency::Verdict::Caution: return 1;
            case latency::Verdict::Problem: return 2;
            case latency::Verdict::NotEnoughData:
            default: return 3;
            }
        }

        winrt::hstring PillText(_In_ latency::Verdict const verdict) noexcept
        {
            switch (verdict)
            {
            case latency::Verdict::Good: return res::GetString(L"LatencyPillOk");
            case latency::Verdict::Caution: return res::GetString(L"LatencyPillReview");
            case latency::Verdict::Problem: return res::GetString(L"LatencyPillProblem");
            case latency::Verdict::NotEnoughData:
            default: return {};
            }
        }

        // a tile for a wait: its longest, colored by how much it matters, and how often it was long
        void ShowWaitTile(
            _In_ miditroubleshooter::OverviewTile const& tile,
            _In_ bool const watched,
            _In_ uint64_t const longestMicroseconds,
            _In_ uint64_t const lateMoments,
            _In_ std::wstring_view const notWatchedKey,
            _In_ std::wstring_view const notWatchedDetailKey)
        {
            tile.LinkText({});

            if (!watched)
            {
                tile.Severity(4);
                tile.PillText({});
                tile.CompactValue(true);
                tile.Value(res::GetString(notWatchedKey));
                tile.Detail(res::GetString(notWatchedDetailKey));
                return;
            }

            auto const verdict = latency::VerdictFor(longestMicroseconds);
            auto const samples = latency::text::Count(latency::SamplesAt48Kilohertz(longestMicroseconds));

            tile.Severity(TileSeverity(verdict));
            tile.PillSeverity(TileSeverity(verdict));
            tile.PillText(PillText(verdict));
            tile.CompactValue(false);
            tile.Value(latency::text::Milliseconds(longestMicroseconds));

            switch (verdict)
            {
            case latency::Verdict::Problem:
                tile.Detail(lateMoments == 1 ?
                    res::FormatString(L"LatencyTileProblemOnceFormat", samples) :
                    res::FormatString(L"LatencyTileProblemManyFormat", latency::text::Count(lateMoments), samples));
                break;

            case latency::Verdict::Caution:
                // short enough for most buffers, long enough to click at the smallest ones
                tile.Detail(res::FormatString(L"LatencyTileCautionFormat", samples));
                break;

            default:
                tile.Detail(res::GetString(L"LatencyTileGoodDetail"));
                break;
            }
        }

        std::wstring ProcessorName()
        {
            wchar_t buffer[256]{};
            DWORD size{ sizeof(buffer) };

            if (::RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS)
            {
                return {};
            }

            std::wstring name{ buffer };

            // some processors pad the name with spaces
            while (!name.empty() && name.back() == L' ')
            {
                name.pop_back();
            }

            return name;
        }

        std::wstring CurrentTime()
        {
            SYSTEMTIME now{};
            ::GetLocalTime(&now);

            return std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        }
    }

    _Use_decl_annotations_
    void LatencyCheckPanel::ShowSummaryTiles(latency::Assessment const& assessment) noexcept
    {
        try
        {
            // without the data to judge, the numbers would only mislead
            if (assessment.Overall == latency::Verdict::NotEnoughData)
            {
                SummaryTiles().Visibility(xaml::Visibility::Collapsed);
                return;
            }

            SummaryTiles().Visibility(xaml::Visibility::Visible);

            // the longest hold-up of anything the check watched, which decides the answer
            auto const longest = (std::max)(assessment.LongestHoldUpMicroseconds, assessment.MidiLongestHoldUpMicroseconds);
            auto const longWaits = assessment.LateMoments + assessment.MidiLateMoments;

            auto const holdUp = HoldUpTile();
            holdUp.Label(res::GetString(L"LatencyTileHoldUpLabel"));
            holdUp.LinkText({});
            holdUp.Severity(TileSeverity(assessment.Overall));
            holdUp.PillSeverity(TileSeverity(assessment.Overall));
            holdUp.PillText(PillText(assessment.Overall));
            holdUp.Value(latency::text::Milliseconds(longest));
            holdUp.Detail(
                assessment.OnlyTestThreadHeldUp ?
                    (assessment.TestLateMoments == 1 ?
                        res::GetString(L"LatencyTileHoldUpTestOnce") :
                        res::FormatString(L"LatencyTileHoldUpTestFormat", latency::text::Count(assessment.TestLateMoments))) :
                longWaits == 0 ?
                    res::GetString(L"LatencyTileNeverLong") :
                longWaits == 1 ?
                    res::GetString(L"LatencyTileLongOnce") :
                    res::FormatString(L"LatencyTileLongManyFormat", latency::text::Count(longWaits)));

            AudioTile().Label(res::GetString(L"LatencyTileAudioLabel"));
            ShowWaitTile(AudioTile(), assessment.HadAudioApp, assessment.AudioLongestHoldUpMicroseconds, assessment.AudioLateMoments,
                L"LatencyTileAudioNotPlaying", L"LatencyTileAudioNotPlayingDetail");

            MidiTile().Label(res::GetString(L"LatencyTileMidiLabel"));
            ShowWaitTile(MidiTile(), assessment.HadMidiService, assessment.MidiLongestHoldUpMicroseconds, assessment.MidiLateMoments,
                L"LatencyTileMidiNotBusy", L"LatencyTileMidiNotBusyDetail");

            auto const buffer = BufferTile();
            buffer.Label(res::GetString(L"LatencyTileBufferLabel"));
            buffer.LinkText({});

            if (assessment.RiskyBufferMicroseconds >= latency::CautionMicroseconds)
            {
                buffer.Severity(TileSeverity(assessment.Overall));
                buffer.PillSeverity(TileSeverity(assessment.Overall));
                buffer.PillText(PillText(assessment.Overall));
                buffer.CompactValue(false);
                buffer.Value(res::FormatString(L"LatencyTileBufferValueFormat",
                    latency::text::Count(latency::SamplesAt48Kilohertz(assessment.RiskyBufferMicroseconds))));
                buffer.ValueSuffix(res::GetString(L"LatencyTileBufferSuffix"));
                buffer.Detail(res::GetString(L"LatencyTileBufferRisk"));
            }
            else
            {
                buffer.Severity(0);
                buffer.PillSeverity(0);
                buffer.PillText(PillText(latency::Verdict::Good));
                buffer.CompactValue(true);
                buffer.Value(res::GetString(L"LatencyTileBufferAny"));
                buffer.ValueSuffix({});
                buffer.Detail(res::GetString(L"LatencyTileBufferAnyDetail"));
            }
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the DPC latency check's summary tiles.")
    }

    void LatencyCheckPanel::ClearResults() noexcept
    {
        try
        {
            m_report.clear();

            ResultsPanel().Visibility(xaml::Visibility::Collapsed);
            ShowTraceButton().Visibility(xaml::Visibility::Collapsed);

            CulpritsPanel().Children().Clear();
            AdvicePanel().Children().Clear();
            RanLongPanel().Children().Clear();
            NotesPanel().Children().Clear();
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to clear the DPC latency check results.")
    }

    _Use_decl_annotations_
    void LatencyCheckPanel::ShowOutcome(std::shared_ptr<latency::CheckOutcome const> const& outcome) noexcept
    {
        try
        {
            ClearResults();

            auto const& results = outcome->Data;
            auto const& assessment = outcome->Summary;

            auto const style = [this](wchar_t const* const key)
                {
                    return Resources().Lookup(winrt::box_value(key)).as<xaml::Style>();
                };

            VerdictBar().Severity(SeverityFor(assessment.Overall));
            VerdictBar().Title(latency::text::VerdictTitle(assessment));
            VerdictBar().Message(latency::text::VerdictShort(assessment));

            ShowSummaryTiles(assessment);

            // the full explanation, for anyone who wants it, under Details
            SetLine(VerdictDetailText(), assessment.Overall == latency::Verdict::NotEnoughData ? std::wstring{} : latency::text::VerdictMessage(assessment));

            auto heldUp = latency::text::HeldUpLine(assessment);
            auto const testHeldUp = latency::text::TestHeldUpLine(assessment);

            if (!testHeldUp.empty())
            {
                heldUp = heldUp.empty() ? testHeldUp : heldUp + L" " + testHeldUp;
            }

            SetLine(HeldUpText(), heldUp);
            SetLine(MidiHeldUpText(), latency::text::MidiHeldUpLine(assessment));
            SetLine(BufferText(), latency::text::BufferLine(assessment));

            auto const anyDetail =
                VerdictDetailText().Visibility() == xaml::Visibility::Visible ||
                HeldUpText().Visibility() == xaml::Visibility::Visible ||
                MidiHeldUpText().Visibility() == xaml::Visibility::Visible ||
                BufferText().Visibility() == xaml::Visibility::Visible;

            DetailsExpander().Visibility(anyDetail ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            for (auto const& culprit : assessment.Culprits)
            {
                auto const module = results.Drivers[culprit.Driver].Module;

                // everything the old card said, folded away under the tile
                controls::StackPanel content{};
                content.Spacing(4);

                if (auto const details = latency::text::DriverDetails(results, module); !details.empty())
                {
                    controls::TextBlock detailsText{};
                    detailsText.Style(style(L"LatencySecondaryTextStyle"));
                    detailsText.Text(details);
                    content.Children().Append(detailsText);
                }

                controls::TextBlock impact{};
                impact.Style(style(L"LatencyBodyTextStyle"));
                impact.Text(latency::text::CulpritImpact(culprit));
                content.Children().Append(impact);

                if (auto const advice = latency::text::CulpritAdvice(results, culprit); !advice.empty())
                {
                    controls::TextBlock adviceText{};
                    adviceText.Style(style(L"LatencyBodyTextStyle"));
                    adviceText.Text(advice);
                    content.Children().Append(adviceText);
                }

                controls::Expander more{};
                more.Header(winrt::box_value(res::GetString(L"LatencyCauseDetailsHeader")));
                more.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
                more.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
                more.Content(content);

                // the tile shows its extra content above its detail line, so the summary goes
                // in here too, to keep it above the expander
                controls::TextBlock summary{};
                summary.Style(style(L"LatencySecondaryTextStyle"));
                summary.Text(latency::text::CulpritSummary(results, culprit));

                controls::StackPanel extra{};
                extra.Spacing(8);
                extra.Children().Append(summary);
                extra.Children().Append(more);

                miditroubleshooter::OverviewTile tile{};
                tile.Glyph(L"\xE950");
                tile.Label(latency::text::DriverTitle(results, module));
                tile.Severity(TileSeverity(culprit.Severity));
                tile.PillSeverity(TileSeverity(culprit.Severity));
                tile.PillText(PillText(culprit.Severity));
                tile.Value(latency::text::Milliseconds(culprit.LongestMicroseconds));
                tile.ValueSuffix(res::GetString(L"LatencyTileAtATime"));
                tile.Detail({});
                tile.LinkText({});
                tile.Extra(extra);

                CulpritsPanel().Children().Append(tile);
            }

            CulpritsHeading().Visibility(assessment.Culprits.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            // only the test thread waited long: these could hold audio up, rather than did
            CulpritsHeading().Text(res::GetString(assessment.OnlyTestThreadHeldUp ? L"LatencyCulpritsHeadingCould" : L"LatencyCulpritsHeadingDid"));

            auto const advice = latency::text::ExtraAdvice(assessment);

            for (auto const& line : advice)
            {
                controls::TextBlock text{};
                text.Style(style(L"LatencyBodyTextStyle"));
                text.Text(line);

                AdvicePanel().Children().Append(text);
            }

            AdviceHeading().Visibility(advice.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);

            // drivers that ran long but held nothing up, for reference
            for (auto const& culprit : assessment.RanLong)
            {
                controls::TextBlock text{};
                text.Style(style(L"LatencyBodyTextStyle"));
                text.Text(latency::text::RanLongLine(results, culprit));

                RanLongPanel().Children().Append(text);
            }

            auto const ranLongVisibility = assessment.RanLong.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible;
            RanLongExpander().Visibility(ranLongVisibility);
            RanLongExpander().IsExpanded(false);
            RanLongExpander().Header(winrt::box_value(res::FormatString(L"LatencyRanLongHeaderFormat", static_cast<uint32_t>(assessment.RanLong.size()))));

            for (auto const& line : latency::text::Notes(*outcome))
            {
                controls::TextBlock text{};
                text.Style(style(L"LatencySecondaryTextStyle"));
                text.Text(line);

                NotesPanel().Children().Append(text);
            }

            NotesExpander().Visibility(NotesPanel().Children().Size() == 0 ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
            NotesExpander().IsExpanded(false);
            DetailsExpander().IsExpanded(false);

            m_report = BuildReport(*outcome);

            ShowTraceButton().Visibility(results.Trace.Live && !m_savedTracePath.empty() ?
                xaml::Visibility::Visible : xaml::Visibility::Collapsed);

            ResultsPanel().Visibility(xaml::Visibility::Visible);

            // the report buttons follow whether there's a report now
            SetState(m_state);
        }
        MIDI_TSHOOT_CATCH_AND_LOG(L"Unable to show the DPC latency check results.")
    }

    _Use_decl_annotations_
    std::wstring LatencyCheckPanel::BuildReport(latency::CheckOutcome const& outcome) const
    {
        latency::ReportContext context{};
        context.ToolVersion = m_host.System.ToolVersion;
        context.CurrentTime = CurrentTime();
        context.RunningElevated = m_host.Elevated;

        // only a check run here is about this PC
        if (outcome.Data.Trace.Live)
        {
            context.OsVersion = m_host.System.WindowsVersion;
            context.Architecture = m_host.System.WindowsArchitecture;
            context.ProcessorName = ProcessorName();
            context.SavedTracePath = outcome.Data.Trace.SourcePath;
        }

        context.Session = outcome.Session;
        context.Findings = latency::text::Findings(outcome);

        return latency::WriteReport(outcome.Data, outcome.Summary, context);
    }
}
