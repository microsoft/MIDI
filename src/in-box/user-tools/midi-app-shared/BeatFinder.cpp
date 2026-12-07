// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "BeatFinder.h"

#include "TapTempo.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace midiapp
{
    namespace
    {
        // How much the tracker follows the playing.
        struct Following
        {
            double Window;          // how far from the prediction an onset can be, in beats
            double Phase;           // how far the beat moves to that onset, 0 to 1
            double Period;          // how much the beat length follows the last beat, 0 to 1
            double Slowest;         // the beat length's limits, as a share of the first one
            double Fastest;
        };

        Following FollowingFor(BeatFollow follow) noexcept
        {
            switch (follow)
            {
            case BeatFollow::Steady: return { 0.15, 0.35, 0.05, 1.18, 0.85 };

            // As far as a tapped interval may stray before TapTempo hears a new tempo.
            case BeatFollow::Free: return { 0.25, 1.0, 0.5, TapTempo::OutlierHighFactor, TapTempo::OutlierLowFactor };
            default: return { 0.2, 0.75, 0.25, 1.5, 0.65 };
            }
        }

        struct Tracked
        {
            std::vector<double> Beats{};
            double Matched{ 0 };
        };

        Tracked TrackFrom(std::vector<Onset> const& onsets, size_t first, double period, Following const& follow)
        {
            Tracked tracked{};
            auto const lastOnset = onsets.back().Seconds;
            auto const slowest = period * follow.Slowest;
            auto const fastest = period * follow.Fastest;
            auto length = period;
            auto beat = onsets[first].Seconds;

            tracked.Beats.push_back(beat);
            tracked.Matched = onsets[first].Weight;

            // Onsets are sorted, so each search starts where the last one ended.
            size_t from = first + 1;

            while (tracked.Beats.size() < MaximumFoundBeats)
            {
                auto const predicted = beat + length;
                auto const reach = follow.Window * length;

                if (predicted > lastOnset + reach)
                {
                    break;
                }

                while (from < onsets.size() && onsets[from].Seconds < predicted - reach)
                {
                    ++from;
                }

                // The onset to follow: close to the prediction and played hard.
                double best{ 0 };
                std::optional<size_t> chosen{};

                for (auto i = from; i < onsets.size() && onsets[i].Seconds <= predicted + reach; ++i)
                {
                    auto const off = (onsets[i].Seconds - predicted) / (0.5 * reach);
                    auto const score = onsets[i].Weight * std::exp(-off * off);

                    if (score > best)
                    {
                        best = score;
                        chosen = i;
                    }
                }

                auto next = predicted;

                if (chosen.has_value())
                {
                    next = predicted + follow.Phase * (onsets[*chosen].Seconds - predicted);
                    tracked.Matched += onsets[*chosen].Weight;
                    from = *chosen + 1;
                }

                length = std::clamp(length + follow.Period * ((next - beat) - length), fastest, slowest);
                beat = next;
                tracked.Beats.push_back(beat);
            }

            return tracked;
        }
    }

    _Use_decl_annotations_
    std::vector<Onset> FindOnsets(std::vector<Onset> hits, double mergeSeconds)
    {
        std::vector<Onset> onsets{};

        if (hits.size() > MaximumBeatFinderHits)
        {
            hits.resize(MaximumBeatFinderHits);
        }

        std::erase_if(hits, [](Onset const& hit) { return !std::isfinite(hit.Seconds) || !std::isfinite(hit.Weight); });
        std::stable_sort(hits.begin(), hits.end(), [](Onset const& a, Onset const& b) { return a.Seconds < b.Seconds; });

        double groupStart{ 0 };

        for (auto const& hit : hits)
        {
            // A note played very softly still counts a little: it was played.
            auto const weight = std::max(0.05, hit.Weight);

            if (!onsets.empty() && hit.Seconds - groupStart <= mergeSeconds)
            {
                onsets.back().Weight += weight;
            }
            else
            {
                groupStart = hit.Seconds;
                onsets.push_back(Onset{ hit.Seconds, weight });
            }
        }

        return onsets;
    }

    _Use_decl_annotations_
    double EstimateBeatPeriod(std::vector<Onset> const& onsets, double guessSeconds)
    {
        if (onsets.size() < 2 || !(guessSeconds > 0.0) || !std::isfinite(guessSeconds))
        {
            return 0.0;
        }

        // The start of the part: the tempo the person began with, which the tracker then follows.
        auto const until = onsets.front().Seconds + guessSeconds * 16.0;
        auto used = static_cast<size_t>(std::distance(onsets.begin(), std::upper_bound(onsets.begin(), onsets.end(), until,
            [](double value, Onset const& onset) { return value < onset.Seconds; })));
        used = std::min(onsets.size(), std::max<size_t>(used, 12));
        used = std::min<size_t>(used, 1000);

        constexpr double Step = 1.005;
        constexpr int Multiples = 4;

        double bestScore{ 0 };
        double bestPeriod{ 0 };

        for (auto period = guessSeconds * TapTempo::OutlierLowFactor; period <= guessSeconds * TapTempo::OutlierHighFactor; period *= Step)
        {
            auto const spread = std::max(0.015, 0.05 * period);
            double score{ 0 };

            for (size_t i = 0; i < used; ++i)
            {
                for (size_t j = i + 1; j < used && j - i <= 64; ++j)
                {
                    auto const gap = onsets[j].Seconds - onsets[i].Seconds;

                    if (gap > (Multiples + 0.5) * period)
                    {
                        break;
                    }

                    auto const beats = std::round(gap / period);

                    if (beats < 1.0)
                    {
                        continue;
                    }

                    // Off by this many seconds from a whole number of beats. Gaps of one beat count
                    // most, so half the beat length doesn't win by fitting everything twice.
                    auto const off = gap - beats * period;
                    score += onsets[i].Weight * onsets[j].Weight * std::exp(-(off * off) / (2.0 * spread * spread)) / beats;
                }
            }

            // Closer to the guess wins a near tie.
            auto const distance = std::log(period / guessSeconds);
            score *= std::exp(-(distance * distance) / (2.0 * 0.2 * 0.2));

            if (score > bestScore)
            {
                bestScore = score;
                bestPeriod = period;
            }
        }

        return bestPeriod;
    }

    _Use_decl_annotations_
    std::vector<double> TrackBeats(std::vector<Onset> const& onsets, double periodSeconds, BeatFollow follow)
    {
        if (onsets.empty() || !(periodSeconds > 0.0) || !std::isfinite(periodSeconds))
        {
            return {};
        }

        auto const following = FollowingFor(follow);
        Tracked best{};
        auto const firstChoices = onsets.front().Seconds + 2.0 * periodSeconds;

        for (size_t first = 0; first < onsets.size() && first < 16 && onsets[first].Seconds <= firstChoices; ++first)
        {
            auto tracked = TrackFrom(onsets, first, periodSeconds, following);

            if (tracked.Matched > best.Matched + 1e-9)
            {
                best = std::move(tracked);
            }
        }

        return best.Beats;
    }

    _Use_decl_annotations_
    std::vector<BeatTempo> TemposForBeats(
        std::vector<double> const& beats,
        double quarterNotesPerBeat,
        double minimumBeatsPerMinute,
        double maximumBeatsPerMinute,
        size_t maximumTempos,
        double tolerance)
    {
        std::vector<BeatTempo> tempos{};

        if (beats.size() < 2 || !(quarterNotesPerBeat > 0.0) || maximumTempos == 0)
        {
            return tempos;
        }

        auto const highest = std::max(minimumBeatsPerMinute, maximumBeatsPerMinute);

        // From beat a to beat b, in quarter notes a minute.
        auto const tempo = [&](size_t a, size_t b)
        {
            auto const seconds = beats[b] - beats[a];
            return seconds > 0.0 ? 60.0 * static_cast<double>(b - a) * quarterNotesPerBeat / seconds : highest;
        };

        tolerance = tolerance > 0.0 ? tolerance : 0.5;

        for (int attempt = 0; attempt < 40; ++attempt)
        {
            tempos.clear();
            size_t a{ 0 };

            while (a + 1 < beats.size())
            {
                auto low = tempo(a, a + 1);
                auto high = low;
                auto b = a + 1;

                // Take in the next beat while every beat in the group stays near the group's tempo.
                while (b + 1 < beats.size())
                {
                    auto const next = tempo(b, b + 1);
                    auto const newLow = std::min(low, next);
                    auto const newHigh = std::max(high, next);
                    auto const average = tempo(a, b + 1);

                    if (average - newLow > tolerance || newHigh - average > tolerance)
                    {
                        break;
                    }

                    low = newLow;
                    high = newHigh;
                    ++b;
                }

                tempos.push_back(BeatTempo{ a, std::clamp(tempo(a, b), minimumBeatsPerMinute, highest) });
                a = b;
            }

            if (tempos.size() <= maximumTempos)
            {
                break;
            }

            tolerance *= 2.0;
        }

        // Still too many (only with wildly uneven playing): keep the first ones.
        if (tempos.size() > maximumTempos)
        {
            tempos.resize(maximumTempos);
        }

        return tempos;
    }
}
