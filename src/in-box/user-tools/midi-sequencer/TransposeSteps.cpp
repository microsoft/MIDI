// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "TransposeSteps.h"
#include "Harmony.h"

#include <algorithm>
#include <vector>

namespace midisequencer
{
    namespace
    {
        // Far enough to reach any note from any other in the scale with the fewest notes, and
        // small enough that the arithmetic below can't overflow.
        constexpr int32_t MaximumSteps = 1000;

        // The semitones of a scale above its root, lowest first, starting with the root.
        std::vector<int32_t> ScaleIntervals(ScaleKind const scale)
        {
            std::vector<int32_t> steps{};

            for (auto const pitchClass : midiapp::ScalePitchClasses(midiapp::MusicKey{ 0, scale }))
            {
                steps.push_back(pitchClass % 12);
            }

            steps.push_back(0);
            std::sort(steps.begin(), steps.end());
            steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
            return steps;
        }

        int32_t FloorDivide(int32_t const value, int32_t const by) noexcept
        {
            return value >= 0 ? value / by : -((-value + by - 1) / by);
        }

        // Where a note is in a scale: the step at or below it, counted from the root at octave 0
        // (negative below it), and how many semitones above that step the note is.
        struct ScalePlace
        {
            int32_t Step{ 0 };
            int32_t Above{ 0 };
        };

        ScalePlace PlaceInScale(std::vector<int32_t> const& intervals, int32_t const root, int32_t const note) noexcept
        {
            auto const count = static_cast<int32_t>(intervals.size());
            auto const relative = note - root;
            auto const octave = FloorDivide(relative, 12);
            auto const within = relative - octave * 12;

            int32_t degree{ 0 };

            for (int32_t i = 0; i < count; ++i)
            {
                if (intervals[static_cast<size_t>(i)] <= within)
                {
                    degree = i;
                }
            }

            return ScalePlace{ octave * count + degree, within - intervals[static_cast<size_t>(degree)] };
        }

        int32_t PitchOfStep(std::vector<int32_t> const& intervals, int32_t const root, int32_t const step) noexcept
        {
            auto const count = static_cast<int32_t>(intervals.size());
            auto const octave = FloorDivide(step, count);
            return root + octave * 12 + intervals[static_cast<size_t>(step - octave * count)];
        }

        // A note moved a number of steps, without folding it back into 0 to 127.
        int32_t MovedPitch(std::vector<int32_t> const& intervals, int32_t const root, int32_t const note, int32_t const steps) noexcept
        {
            auto const place = PlaceInScale(intervals, root, note);
            return PitchOfStep(intervals, root, place.Step + std::clamp(steps, -MaximumSteps, MaximumSteps)) + place.Above;
        }

        int32_t FoldIntoRange(int32_t value) noexcept
        {
            if (value > 127)
            {
                value -= ((value - 127 + 11) / 12) * 12;
            }

            if (value < 0)
            {
                value += ((-value + 11) / 12) * 12;
            }

            return std::clamp(value, 0, 127);
        }

        std::vector<int32_t> SortedPitchClasses(std::vector<int32_t> const& notes, int32_t const root)
        {
            std::vector<int32_t> classes{};

            for (auto const note : notes)
            {
                classes.push_back(((note - root) % 12 + 12) % 12);
            }

            std::sort(classes.begin(), classes.end());
            classes.erase(std::unique(classes.begin(), classes.end()), classes.end());
            return classes;
        }

        bool TypeHasClasses(ChordType const type, std::vector<int32_t> const& classes)
        {
            std::vector<int32_t> intervals{};

            for (auto const interval : midiapp::ChordIntervals(type))
            {
                intervals.push_back(static_cast<int32_t>(interval));
            }

            return SortedPitchClasses(intervals, 0) == classes;
        }
    }

    _Use_decl_annotations_
    KeyChange TransposeScaleAt(Sequence const& sequence, int64_t songTick) noexcept
    {
        if (sequence.Harmony)
        {
            if (auto const key = KeyAt(*sequence.Harmony, songTick); key != nullptr)
            {
                return *key;
            }
        }

        return KeyChange{ 0, 0, ScaleKind::Major };
    }

    _Use_decl_annotations_
    int32_t TransposeStepsForAmount(KeyChange const& scale, uint8_t noTransposeKey, int32_t amount) noexcept
    {
        try
        {
            auto const intervals = ScaleIntervals(scale.Scale);
            auto const root = static_cast<int32_t>(scale.Root % 12);
            auto const from = static_cast<int32_t>(noTransposeKey & 0x7F);
            auto const to = from + std::clamp(amount, -MaximumSteps, MaximumSteps);
            return PlaceInScale(intervals, root, to).Step - PlaceInScale(intervals, root, from).Step;
        }
        catch (...)
        {
            return amount;
        }
    }

    _Use_decl_annotations_
    uint8_t MoveNoteByScaleSteps(uint8_t note, KeyChange const& scale, int32_t steps) noexcept
    {
        try
        {
            if (steps == 0)
            {
                return note;
            }

            auto const intervals = ScaleIntervals(scale.Scale);
            return static_cast<uint8_t>(FoldIntoRange(MovedPitch(intervals, static_cast<int32_t>(scale.Root % 12), note & 0x7F, steps)));
        }
        catch (...)
        {
            return note;
        }
    }

    _Use_decl_annotations_
    ChordEvent ChordMovedByScaleSteps(ChordEvent chord, KeyChange const& scale, int32_t steps) noexcept
    {
        try
        {
            if (steps == 0)
            {
                return chord;
            }

            auto const intervals = ScaleIntervals(scale.Scale);
            auto const scaleRoot = static_cast<int32_t>(scale.Root % 12);
            auto const root = 60 + static_cast<int32_t>(chord.Root % 12);

            std::vector<int32_t> moved{};

            for (auto const interval : midiapp::ChordIntervals(chord.Type))
            {
                moved.push_back(MovedPitch(intervals, scaleRoot, root + static_cast<int32_t>(interval), steps));
            }

            if (moved.empty())
            {
                moved.push_back(MovedPitch(intervals, scaleRoot, root, steps));
            }

            auto const movedRoot = moved.front();
            auto const classes = SortedPitchClasses(moved, movedRoot);

            // The chord's own type first, so a chord that keeps its shape keeps its name.
            if (!TypeHasClasses(chord.Type, classes))
            {
                for (size_t i = 0; i < midiapp::ChordTypeCount; ++i)
                {
                    auto const type = static_cast<ChordType>(i);

                    if (TypeHasClasses(type, classes))
                    {
                        chord.Type = type;
                        break;
                    }
                }
            }

            chord.Root = static_cast<uint8_t>(((movedRoot % 12) + 12) % 12);

            if (chord.Bass.has_value())
            {
                auto const bass = MovedPitch(intervals, scaleRoot, 48 + static_cast<int32_t>(*chord.Bass % 12), steps);
                auto const bassClass = static_cast<uint8_t>(((bass % 12) + 12) % 12);
                chord.Bass = bassClass == chord.Root ? std::nullopt : std::optional<uint8_t>{ bassClass };
            }
        }
        catch (...)
        {
        }

        return chord;
    }
}
