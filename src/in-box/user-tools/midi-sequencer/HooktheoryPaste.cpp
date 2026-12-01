// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "HooktheoryPaste.h"

#include "Harmony.h"

#include "ChordTheory.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <limits>
#include <optional>
#include <string>

namespace midisequencer
{
    namespace
    {
        namespace json = ::winrt::Windows::Data::Json;

        constexpr int64_t MaximumTick = SequenceLimits{}.MaximumTick;

        // The only modern layout version this app knows.
        constexpr std::wstring_view ModernVersion = L"hooktheory-clipboard-v1";
        constexpr std::wstring_view ModernVersionFamily = L"hooktheory-clipboard";

        using ScaleSteps = std::array<int, 7>;

        constexpr ScaleSteps MajorSteps{ 0, 2, 4, 5, 7, 9, 11 };
        constexpr ScaleSteps HarmonicMinorSteps{ 0, 2, 3, 5, 7, 8, 11 };

        // A scale by the name it's given: its steps, and the key this app shows for it.
        struct NamedScale
        {
            std::wstring_view Name{};
            ScaleSteps Steps{};
            ScaleKind Kind{ ScaleKind::Major };
            bool Exact{ true };
        };

        // Locrian, melodic minor and the dominant modes have no scale of their own here. Their
        // own steps place the notes and chords, and the key shown is the scale that shares the
        // most notes with them, the third first.
        constexpr std::array<NamedScale, 14> NamedScales{ {
            { L"major", { 0, 2, 4, 5, 7, 9, 11 }, ScaleKind::Major, true },
            { L"ionian", { 0, 2, 4, 5, 7, 9, 11 }, ScaleKind::Major, true },
            { L"minor", { 0, 2, 3, 5, 7, 8, 10 }, ScaleKind::NaturalMinor, true },
            { L"naturalminor", { 0, 2, 3, 5, 7, 8, 10 }, ScaleKind::NaturalMinor, true },
            { L"aeolian", { 0, 2, 3, 5, 7, 8, 10 }, ScaleKind::NaturalMinor, true },
            { L"dorian", { 0, 2, 3, 5, 7, 9, 10 }, ScaleKind::Dorian, true },
            { L"phrygian", { 0, 1, 3, 5, 7, 8, 10 }, ScaleKind::Phrygian, true },
            { L"lydian", { 0, 2, 4, 6, 7, 9, 11 }, ScaleKind::Lydian, true },
            { L"mixolydian", { 0, 2, 4, 5, 7, 9, 10 }, ScaleKind::Mixolydian, true },
            { L"harmonicminor", { 0, 2, 3, 5, 7, 8, 11 }, ScaleKind::HarmonicMinor, true },
            { L"locrian", { 0, 1, 3, 5, 6, 8, 10 }, ScaleKind::Phrygian, false },
            { L"melodicminor", { 0, 2, 3, 5, 7, 9, 11 }, ScaleKind::Dorian, false },
            { L"phrygiandominant", { 0, 1, 4, 5, 7, 8, 10 }, ScaleKind::Phrygian, false },
            { L"lydiandominant", { 0, 2, 4, 6, 7, 9, 10 }, ScaleKind::Lydian, false },
        } };

        int Mod12(_In_ int value) noexcept
        {
            return ((value % 12) + 12) % 12;
        }

        // Semitones from the scale's tonic to a degree counted from 1, which can go past 7 (9 is
        // 2 an octave up) or below 1.
        int DegreeSemitones(_In_ ScaleSteps const& steps, _In_ int degree) noexcept
        {
            auto const index = degree - 1;
            auto const octave = index >= 0 ? index / 7 : -((-index + 6) / 7);
            return steps[static_cast<size_t>(index - octave * 7)] + octave * 12;
        }

        std::wstring Normalized(_In_ std::wstring_view text)
        {
            std::wstring result{};

            for (auto const c : text)
            {
                if (c != L' ' && c != L'_' && c != L'-')
                {
                    result.push_back(static_cast<wchar_t>(std::towlower(c)));
                }
            }

            return result;
        }

        NamedScale const* FindScale(_In_ std::wstring_view name)
        {
            auto const key = Normalized(name);

            for (auto const& scale : NamedScales)
            {
                if (scale.Name == key)
                {
                    return &scale;
                }
            }

            return nullptr;
        }

        // ---- values of the right kind, or nothing ----

        json::IJsonValue Member(_In_ json::JsonObject const& object, _In_ wchar_t const* name)
        {
            if (object == nullptr || !object.HasKey(name))
            {
                return nullptr;
            }

            return object.GetNamedValue(name);
        }

        json::JsonObject ObjectMember(_In_ json::JsonObject const& object, _In_ wchar_t const* name)
        {
            auto const value = Member(object, name);
            return value != nullptr && value.ValueType() == json::JsonValueType::Object ? value.GetObject() : nullptr;
        }

        json::JsonArray ArrayMember(_In_ json::JsonObject const& object, _In_ wchar_t const* name)
        {
            auto const value = Member(object, name);
            return value != nullptr && value.ValueType() == json::JsonValueType::Array ? value.GetArray() : nullptr;
        }

        std::optional<double> NumberMember(_In_ json::JsonObject const& object, _In_ wchar_t const* name)
        {
            auto const value = Member(object, name);

            if (value == nullptr || value.ValueType() != json::JsonValueType::Number)
            {
                return std::nullopt;
            }

            auto const number = value.GetNumber();
            return std::isfinite(number) ? std::optional<double>{ number } : std::nullopt;
        }

        std::optional<int> WholeNumber(_In_ json::IJsonValue const& value, _In_ int lowest, _In_ int highest)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Number)
            {
                return std::nullopt;
            }

            auto const number = value.GetNumber();

            if (!std::isfinite(number) || number != std::floor(number) || number < lowest || number > highest)
            {
                return std::nullopt;
            }

            return static_cast<int>(number);
        }

        std::optional<int> WholeNumberMember(_In_ json::JsonObject const& object, _In_ wchar_t const* name, _In_ int lowest, _In_ int highest)
        {
            return WholeNumber(Member(object, name), lowest, highest);
        }

        std::optional<std::wstring> StringMember(_In_ json::JsonObject const& object, _In_ wchar_t const* name)
        {
            auto const value = Member(object, name);

            if (value == nullptr || value.ValueType() != json::JsonValueType::String)
            {
                return std::nullopt;
            }

            return std::wstring{ value.GetString() };
        }

        bool IsRest(_In_ json::JsonObject const& object)
        {
            auto const value = Member(object, L"isRest");
            return value != nullptr && value.ValueType() == json::JsonValueType::Boolean && value.GetBoolean();
        }

        // An empty array, null, an empty string or no value at all.
        bool IsEmpty(_In_ json::IJsonValue const& value)
        {
            if (value == nullptr)
            {
                return true;
            }

            switch (value.ValueType())
            {
            case json::JsonValueType::Null:
                return true;
            case json::JsonValueType::Array:
                return value.GetArray().Size() == 0;
            case json::JsonValueType::String:
                return value.GetString().empty();
            default:
                return false;
            }
        }

        // "G", "Bb", "F#", "E♭". Pitch class 0 to 11.
        std::optional<int> ReadTonic(_In_ std::wstring_view text)
        {
            if (text.empty() || text.size() > 4)
            {
                return std::nullopt;
            }

            static constexpr std::array<int, 7> Letters{ 9, 11, 0, 2, 4, 5, 7 };
            auto const letter = std::towupper(text.front());

            if (letter < L'A' || letter > L'G')
            {
                return std::nullopt;
            }

            auto pitch = Letters[static_cast<size_t>(letter - L'A')];

            for (auto const c : text.substr(1))
            {
                if (c == L'b' || c == L'\u266D')
                {
                    --pitch;
                }
                else if (c == L'#' || c == L'\u266F')
                {
                    ++pitch;
                }
                else
                {
                    return std::nullopt;
                }
            }

            return Mod12(pitch);
        }

        // A degree with its accidentals: "5", "b2", "#4", or a plain number. Degree 1 to 7, and
        // the accidentals as semitones.
        struct Degree
        {
            int Number{ 1 };
            int Accidental{ 0 };
        };

        std::optional<Degree> ReadDegree(_In_ json::IJsonValue const& value)
        {
            if (value == nullptr)
            {
                return std::nullopt;
            }

            if (value.ValueType() == json::JsonValueType::Number)
            {
                auto const number = WholeNumber(value, 1, 7);
                return number.has_value() ? std::optional<Degree>{ Degree{ *number, 0 } } : std::nullopt;
            }

            if (value.ValueType() != json::JsonValueType::String)
            {
                return std::nullopt;
            }

            auto const text = value.GetString();
            std::wstring_view view{ text };

            if (view.empty() || view.size() > 4)
            {
                return std::nullopt;
            }

            Degree degree{};

            while (view.size() > 1)
            {
                if (view.front() == L'b' || view.front() == L'\u266D')
                {
                    --degree.Accidental;
                }
                else if (view.front() == L'#' || view.front() == L'\u266F')
                {
                    ++degree.Accidental;
                }
                else
                {
                    break;
                }

                view.remove_prefix(1);
            }

            if (view.size() != 1 || view.front() < L'1' || view.front() > L'7')
            {
                return std::nullopt;
            }

            degree.Number = view.front() - L'0';
            return degree;
        }

        // ---- time ----

        // Turns a layout's times into this app's ticks.
        struct Clock
        {
            bool Modern{ true };
            double BaseTick{ 0 };

            std::optional<int64_t> Ticks(_In_ double value, _In_ bool isStart) const noexcept
            {
                double ticks{};

                if (Modern)
                {
                    ticks = (isStart ? value - BaseTick : value) * static_cast<double>(TicksPerQuarterNote) / static_cast<double>(HooktheoryTicksPerQuarterNote);
                }
                else
                {
                    ticks = (isStart ? value - 1.0 : value) * static_cast<double>(TicksPerQuarterNote);
                }

                if (!std::isfinite(ticks) || ticks < -0.5 || ticks > static_cast<double>(MaximumTick))
                {
                    return std::nullopt;
                }

                return std::max<int64_t>(0, std::llround(ticks));
            }

            std::optional<int64_t> Start(_In_ json::JsonObject const& item) const
            {
                auto const value = NumberMember(item, Modern ? L"startTick" : L"beat");
                return value.has_value() ? Ticks(*value, true) : std::nullopt;
            }

            std::optional<int64_t> Duration(_In_ json::JsonObject const& item) const
            {
                auto const value = NumberMember(item, Modern ? L"durationTicks" : L"duration");
                return value.has_value() ? Ticks(*value, false) : std::nullopt;
            }
        };

        // ---- keys ----

        struct ReadKey
        {
            int64_t Tick{ 0 };
            int Tonic{ 0 };
            ScaleSteps Steps{ MajorSteps };
            ScaleKind Kind{ ScaleKind::Major };
        };

        void ReadKeys(_In_ json::JsonArray const& keys, _In_ Clock const& clock, _Inout_ HooktheoryPaste& paste, _Inout_ std::vector<ReadKey>& result)
        {
            if (keys == nullptr)
            {
                return;
            }

            for (auto const& value : keys)
            {
                if (result.size() >= MaximumHooktheoryKeys || value.ValueType() != json::JsonValueType::Object)
                {
                    ++paste.SkippedKeys;
                    continue;
                }

                auto const item = value.GetObject();
                auto const tick = clock.Start(item);
                auto const tonicText = StringMember(item, L"tonic");
                auto const tonic = tonicText.has_value() ? ReadTonic(*tonicText) : std::nullopt;

                if (!tick.has_value() || !tonic.has_value())
                {
                    ++paste.SkippedKeys;
                    continue;
                }

                ReadKey key{ *tick, *tonic, MajorSteps, ScaleKind::Major };
                auto const scaleName = StringMember(item, L"scale");
                auto const scale = scaleName.has_value() ? FindScale(*scaleName) : nullptr;

                if (scale != nullptr)
                {
                    key.Steps = scale->Steps;
                    key.Kind = scale->Kind;

                    if (!scale->Exact)
                    {
                        ++paste.ApproximatedKeys;
                    }
                }
                else
                {
                    // A scale this app doesn't know: major, or natural minor when its name says so.
                    if (scaleName.has_value() && Normalized(*scaleName).find(L"minor") != std::wstring::npos)
                    {
                        key.Steps = NamedScales[2].Steps;
                        key.Kind = ScaleKind::NaturalMinor;
                    }

                    ++paste.ApproximatedKeys;
                }

                result.push_back(key);
            }

            std::stable_sort(result.begin(), result.end(), [](ReadKey const& a, ReadKey const& b) { return a.Tick < b.Tick; });

            // Two at one time: the later one.
            for (size_t i = 1; i < result.size();)
            {
                if (result[i].Tick == result[i - 1].Tick)
                {
                    result.erase(result.begin() + static_cast<ptrdiff_t>(i - 1));
                }
                else
                {
                    ++i;
                }
            }

            // Notes and chords before the first key are read in it, so it starts at 0.
            if (!result.empty())
            {
                result.front().Tick = 0;
            }
        }

        ReadKey const& KeyAtTick(_In_ std::vector<ReadKey> const& keys, _In_ int64_t tick) noexcept
        {
            static ReadKey const CMajor{};

            if (keys.empty())
            {
                return CMajor;
            }

            auto const* found = &keys.front();

            for (auto const& key : keys)
            {
                if (key.Tick > tick)
                {
                    break;
                }

                found = &key;
            }

            return *found;
        }

        // Degree 1 at octave 0: the tonic nearest middle C.
        int TonicNote(_In_ int tonic) noexcept
        {
            return tonic <= 6 ? 60 + tonic : 48 + tonic;
        }

        // ---- notes ----

        void ReadNotes(
            _In_ json::JsonArray const& notes,
            _In_ Clock const& clock,
            _In_ std::vector<ReadKey> const& keys,
            _Inout_ HooktheoryPaste& paste)
        {
            if (notes == nullptr)
            {
                return;
            }

            for (auto const& value : notes)
            {
                if (value.ValueType() != json::JsonValueType::Object)
                {
                    ++paste.SkippedNotes;
                    continue;
                }

                auto const item = value.GetObject();
                auto const tick = clock.Start(item);
                auto const length = clock.Duration(item);

                if (!tick.has_value() || !length.has_value() || *length <= 0 || *tick + *length > MaximumTick)
                {
                    ++paste.SkippedNotes;
                    continue;
                }

                paste.Length = std::max(paste.Length, *tick + *length);

                if (IsRest(item))
                {
                    continue;
                }

                if (paste.Notes.size() >= MaximumHooktheoryNotes)
                {
                    ++paste.SkippedNotes;
                    continue;
                }

                auto const degree = ReadDegree(Member(item, L"sd"));
                auto const octaveValue = Member(item, L"octave");
                auto const octave = octaveValue == nullptr ? std::optional<int>{ 0 } : WholeNumber(octaveValue, -10, 10);

                if (!degree.has_value() || !octave.has_value())
                {
                    ++paste.SkippedNotes;
                    continue;
                }

                auto const& key = KeyAtTick(keys, *tick);
                auto const number = TonicNote(key.Tonic) + DegreeSemitones(key.Steps, degree->Number) + degree->Accidental + *octave * 12;

                if (number < 0 || number > 127)
                {
                    ++paste.SkippedNotes;
                    continue;
                }

                Note note{};
                note.Tick = *tick;
                note.Length = *length;
                note.Number = static_cast<uint8_t>(number);
                note.Velocity = HooktheoryNoteVelocity;
                paste.Notes.push_back(note);
            }

            std::stable_sort(paste.Notes.begin(), paste.Notes.end(), [](Note const& a, Note const& b)
            {
                return a.Tick != b.Tick ? a.Tick < b.Tick : a.Number < b.Number;
            });
        }

        // ---- chords ----

        // The notes of a chord as semitones above its root, by the part each plays.
        enum Part : size_t
        {
            RootPart,
            ThirdPart,
            FifthPart,
            SeventhPart,
            NinthPart,
            EleventhPart,
            ThirteenthPart,
            PartCount,
        };

        struct ChordParts
        {
            std::array<std::optional<int>, PartCount> Parts{};

            // Notes added past the stacked ones (an added second, fourth or sixth).
            std::vector<int> Added{};
        };

        // The chord type whose notes are these, or the nearest, with approximated set.
        ChordType MatchChordType(_In_ std::vector<int> const& semitones, _Inout_ bool& approximated)
        {
            std::array<bool, 12> wanted{};

            for (auto const s : semitones)
            {
                wanted[static_cast<size_t>(Mod12(s))] = true;
            }

            auto best = ChordType::Major;
            auto bestScore = std::numeric_limits<int>::min();

            for (size_t i = 0; i < midiapp::ChordTypeCount; ++i)
            {
                auto const type = static_cast<ChordType>(i);
                std::array<bool, 12> has{};

                for (auto const interval : midiapp::ChordIntervals(type))
                {
                    has[static_cast<size_t>(interval % 12)] = true;
                }

                if (has == wanted)
                {
                    return type;
                }

                int common{ 0 };
                int missing{ 0 };
                int extra{ 0 };

                for (size_t pc = 0; pc < 12; ++pc)
                {
                    common += (has[pc] && wanted[pc]) ? 1 : 0;
                    missing += (has[pc] && !wanted[pc]) ? 1 : 0;
                    extra += (!has[pc] && wanted[pc]) ? 1 : 0;
                }

                // Keep what the chord has; adding a note is worse than leaving one out.
                auto const score = common * 3 - missing * 2 - extra * 2;

                if (score > bestScore)
                {
                    bestScore = score;
                    best = type;
                }
            }

            approximated = true;
            return best;
        }

        // The scale a chord's degrees are counted in: borrowed when it says so.
        ScaleSteps ChordScale(_In_ json::IJsonValue const& borrowed, _In_ ReadKey const& key, _Inout_ bool& approximated)
        {
            if (IsEmpty(borrowed))
            {
                return key.Steps;
            }

            if (borrowed.ValueType() == json::JsonValueType::String)
            {
                if (auto const scale = FindScale(borrowed.GetString()); scale != nullptr)
                {
                    return scale->Steps;
                }

                approximated = true;
                return key.Steps;
            }

            // Seven numbers: the semitones from the key's tonic to each degree of the borrowed
            // scale, which can be below 0 (a lowered tonic).
            if (borrowed.ValueType() == json::JsonValueType::Array)
            {
                auto const list = borrowed.GetArray();

                if (list.Size() == 7)
                {
                    ScaleSteps steps{};
                    auto good{ true };

                    for (uint32_t i = 0; i < 7 && good; ++i)
                    {
                        auto const step = WholeNumber(list.GetAt(i), -12, 24);
                        good = step.has_value();
                        steps[i] = step.value_or(0);
                    }

                    if (good)
                    {
                        return steps;
                    }
                }
            }

            approximated = true;
            return key.Steps;
        }

        // Alterations as "b5", "#9", "#11", "b13". Returns false for anything else.
        bool ApplyAlteration(_In_ json::IJsonValue const& value, _Inout_ ChordParts& chord)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::String)
            {
                return false;
            }

            auto const text = Normalized(value.GetString());
            std::wstring_view view{ text };
            int shift{ 0 };

            if (!view.empty() && (view.front() == L'b' || view.front() == L'\u266D'))
            {
                shift = -1;
            }
            else if (!view.empty() && (view.front() == L'#' || view.front() == L'\u266F'))
            {
                shift = 1;
            }
            else
            {
                return false;
            }

            view.remove_prefix(1);

            struct Altered
            {
                std::wstring_view Text;
                Part Slot;
                int Natural;
            };

            static constexpr std::array<Altered, 4> Degrees{ {
                { L"5", FifthPart, 7 },
                { L"9", NinthPart, 14 },
                { L"11", EleventhPart, 17 },
                { L"13", ThirteenthPart, 21 },
            } };

            for (auto const& degree : Degrees)
            {
                if (degree.Text == view)
                {
                    chord.Parts[degree.Slot] = degree.Natural + shift;
                    return true;
                }
            }

            return false;
        }

        struct ReadChordResult
        {
            std::optional<ChordEvent> Chord{};
            bool Approximated{ false };
        };

        ReadChordResult ReadChord(_In_ json::JsonObject const& item, _In_ ReadKey const& key, _In_ bool modern)
        {
            ReadChordResult result{};
            auto approximated{ false };

            auto const root = WholeNumberMember(item, L"root", 1, 7);

            if (!root.has_value())
            {
                return result;
            }

            auto type = WholeNumberMember(item, L"type", 0, 99).value_or(5);
            size_t stacked{ 3 };

            switch (type)
            {
            case 5: stacked = 3; break;
            case 7: stacked = 4; break;
            case 9: stacked = 5; break;
            case 11: stacked = 6; break;
            case 13: stacked = 7; break;
            default:
                type = 5;
                approximated = true;
                break;
            }

            auto const scale = ChordScale(Member(item, L"borrowed"), key, approximated);

            // A secondary chord, "V/x": the chord on a degree of the major scale of another
            // chord's root. The older layout puts the target degree in root and the secondary
            // degree in applied; the modern one the other way around.
            int tonic = key.Tonic;
            auto steps = scale;
            auto degree = *root;

            auto const appliedValue = Member(item, L"applied");
            auto const applied = WholeNumber(appliedValue, 0, 7);

            if (!applied.has_value() && !IsEmpty(appliedValue))
            {
                approximated = true;
            }

            if (applied.has_value() && *applied > 0)
            {
                auto const target = modern ? *applied : *root;
                auto const secondary = modern ? *root : *applied;

                // A minor chord on the target gets a diminished seventh as its seventh-degree
                // chord (vii°7/ii), as in its harmonic minor; anything else counts in major.
                auto const targetIsMinor = DegreeSemitones(scale, target + 2) - DegreeSemitones(scale, target) == 3;

                tonic = key.Tonic + DegreeSemitones(scale, target);
                steps = (secondary == 7 && stacked >= 4 && targetIsMinor) ? HarmonicMinorSteps : MajorSteps;
                degree = secondary;
            }

            auto const rootSemitones = DegreeSemitones(steps, degree);
            auto const above = [&](int count) { return DegreeSemitones(steps, degree + count) - rootSemitones; };

            ChordParts chord{};

            for (size_t i = 0; i < stacked; ++i)
            {
                chord.Parts[i] = above(static_cast<int>(i) * 2);
            }

            // A list that isn't one is left out.
            for (auto const name : { L"suspensions", L"adds", L"omits", L"alterations" })
            {
                auto const value = Member(item, name);

                if (!IsEmpty(value) && value.ValueType() != json::JsonValueType::Array)
                {
                    approximated = true;
                }
            }

            // Suspended: the third becomes a major second or a perfect fourth.
            if (auto const suspensions = ArrayMember(item, L"suspensions"); suspensions != nullptr)
            {
                std::vector<int> suspended{};

                for (auto const& value : suspensions)
                {
                    auto const which = WholeNumber(value, 0, 99);

                    if (which == 2 || which == 4)
                    {
                        suspended.push_back(*which == 2 ? 2 : 5);
                    }
                    else
                    {
                        approximated = true;
                    }
                }

                if (!suspended.empty())
                {
                    chord.Parts[ThirdPart] = suspended.front();
                    chord.Added.insert(chord.Added.end(), suspended.begin() + 1, suspended.end());
                }
            }

            // Added notes: 2 or 9, 4 or 11, 6 or 13, in the chord's scale.
            if (auto const adds = ArrayMember(item, L"adds"); adds != nullptr)
            {
                for (auto const& value : adds)
                {
                    auto const which = WholeNumber(value, 2, 13);

                    if (which.has_value() && *which != 3 && *which != 5 && *which != 7 && *which != 8 && *which != 10 && *which != 12)
                    {
                        auto const simple = *which > 7 ? *which - 7 : *which;
                        chord.Added.push_back(above(simple - 1) + (*which > 7 ? 12 : 0));
                    }
                    else
                    {
                        approximated = true;
                    }
                }
            }

            auto omittedFifth{ false };

            if (auto const omits = ArrayMember(item, L"omits"); omits != nullptr)
            {
                for (auto const& value : omits)
                {
                    auto const which = WholeNumber(value, 0, 99);

                    if (which == 3)
                    {
                        chord.Parts[ThirdPart].reset();
                    }
                    else if (which == 5)
                    {
                        chord.Parts[FifthPart].reset();
                        omittedFifth = true;
                    }
                    else
                    {
                        approximated = true;
                    }
                }
            }

            if (auto const alterations = ArrayMember(item, L"alterations"); alterations != nullptr)
            {
                for (auto const& value : alterations)
                {
                    if (!ApplyAlteration(value, chord))
                    {
                        approximated = true;
                    }
                }
            }

            if (!IsEmpty(Member(item, L"substitutions")))
            {
                approximated = true;
            }

            // The bass: the inversion's chord note, or a pedal note in the key.
            std::optional<int> bass{};
            auto const inversion = WholeNumberMember(item, L"inversion", 0, 99).value_or(0);

            if (inversion > 0)
            {
                auto const part = static_cast<size_t>(inversion);

                if (part <= SeventhPart && part < stacked && chord.Parts[part].has_value())
                {
                    bass = *chord.Parts[part];
                }
                else
                {
                    approximated = true;
                }
            }

            auto const pedalValue = Member(item, L"pedal");

            if (!IsEmpty(pedalValue))
            {
                if (auto const pedal = ReadDegree(pedalValue); pedal.has_value())
                {
                    bass = key.Tonic + DegreeSemitones(key.Steps, pedal->Number) + pedal->Accidental - (tonic + rootSemitones);
                }
                else
                {
                    approximated = true;
                }
            }

            // As this app writes them: an eleventh leaves out a major third, and a thirteenth
            // leaves out the eleventh.
            if (stacked == 6 && chord.Parts[ThirdPart] == 4 && chord.Parts[EleventhPart] == 17)
            {
                chord.Parts[ThirdPart].reset();
            }

            if (stacked == 7)
            {
                chord.Parts[EleventhPart].reset();
            }

            std::vector<int> semitones{};

            for (auto const& part : chord.Parts)
            {
                if (part.has_value())
                {
                    semitones.push_back(*part);
                }
            }

            semitones.insert(semitones.end(), chord.Added.begin(), chord.Added.end());

            auto typeApproximated{ false };
            auto chordType = MatchChordType(semitones, typeApproximated);

            // A chord without its fifth still has its name.
            if (typeApproximated && omittedFifth)
            {
                auto withFifth = semitones;
                withFifth.push_back(7);
                auto again{ false };
                auto const type2 = MatchChordType(withFifth, again);

                if (!again)
                {
                    chordType = type2;
                    typeApproximated = false;
                }
            }

            ChordEvent event{};
            event.Root = static_cast<uint8_t>(Mod12(tonic + rootSemitones));
            event.Type = chordType;

            if (bass.has_value() && Mod12(*bass) != 0)
            {
                event.Bass = static_cast<uint8_t>(Mod12(tonic + rootSemitones + *bass));
            }

            result.Chord = event;
            result.Approximated = approximated || typeApproximated;
            return result;
        }

        void ReadChords(
            _In_ json::JsonArray const& chords,
            _In_ Clock const& clock,
            _In_ std::vector<ReadKey> const& keys,
            _Inout_ HooktheoryPaste& paste)
        {
            if (chords == nullptr)
            {
                return;
            }

            for (auto const& value : chords)
            {
                if (value.ValueType() != json::JsonValueType::Object)
                {
                    ++paste.SkippedChords;
                    continue;
                }

                auto const item = value.GetObject();
                auto const tick = clock.Start(item);
                auto const length = clock.Duration(item);

                if (!tick.has_value() || !length.has_value() || *length <= 0 || *tick + *length > MaximumTick)
                {
                    ++paste.SkippedChords;
                    continue;
                }

                paste.Length = std::max(paste.Length, *tick + *length);

                if (IsRest(item))
                {
                    continue;
                }

                if (paste.Chords.size() >= MaximumHooktheoryChords)
                {
                    ++paste.SkippedChords;
                    continue;
                }

                auto const read = ReadChord(item, KeyAtTick(keys, *tick), clock.Modern);

                if (!read.Chord.has_value())
                {
                    ++paste.SkippedChords;
                    continue;
                }

                auto chord = *read.Chord;
                chord.Tick = *tick;
                chord.Length = *length;
                paste.Chords.push_back(chord);
                paste.ApproximatedChords += read.Approximated ? 1 : 0;
            }

            std::stable_sort(paste.Chords.begin(), paste.Chords.end(), [](ChordEvent const& a, ChordEvent const& b) { return a.Tick < b.Tick; });

            // Two at one time: the later one. One that runs into the next is cut short.
            for (size_t i = 1; i < paste.Chords.size();)
            {
                if (paste.Chords[i].Tick == paste.Chords[i - 1].Tick)
                {
                    paste.Chords.erase(paste.Chords.begin() + static_cast<ptrdiff_t>(i - 1));
                    continue;
                }

                auto& before = paste.Chords[i - 1];
                before.Length = std::min(before.Length, paste.Chords[i].Tick - before.Tick);
                ++i;
            }
        }

        size_t CountEntries(_In_ json::JsonObject const& payload)
        {
            size_t count{ 0 };

            for (auto const name : { L"meters", L"tempos", L"swings", L"sections", L"breaks", L"audioClips" })
            {
                if (auto const list = ArrayMember(payload, name); list != nullptr)
                {
                    count += list.Size();
                }
            }

            return count;
        }

        HooktheoryPaste Read(_In_ std::wstring_view text)
        {
            HooktheoryPaste paste{};

            if (text.size() > MaximumHooktheoryTextLength)
            {
                paste.Status = HooktheoryStatus::TooLarge;
                return paste;
            }

            // JSON text, an object, and nothing else.
            auto const first = text.find_first_not_of(L" \t\r\n\uFEFF");

            if (first == std::wstring_view::npos || text[first] != L'{')
            {
                return paste;
            }

            json::JsonObject root{ nullptr };

            if (!json::JsonObject::TryParse(winrt::hstring{ text.substr(first) }, root) || root == nullptr)
            {
                return paste;
            }

            auto const modern = ObjectMember(root, L"modern");
            auto const version = StringMember(modern, L"version");
            auto const payload = ObjectMember(modern, L"payload");

            auto const olderLooksRight = ArrayMember(root, L"keys") != nullptr &&
                (ArrayMember(root, L"notes") != nullptr || ArrayMember(root, L"chords") != nullptr);

            json::JsonObject source{ nullptr };

            if (payload != nullptr && version == ModernVersion)
            {
                source = payload;
                paste.Layout = HooktheoryLayout::Modern;
            }
            else if (olderLooksRight)
            {
                source = root;
                paste.Layout = HooktheoryLayout::Older;
            }
            else if (payload != nullptr && version.has_value() && version->starts_with(ModernVersionFamily))
            {
                // A newer version, and nothing else to read: read it as the one this app knows.
                source = payload;
                paste.Layout = HooktheoryLayout::Modern;
            }
            else
            {
                return paste;
            }

            Clock clock{ paste.Layout == HooktheoryLayout::Modern, 0 };

            auto const keys = ArrayMember(source, L"keys");
            auto const notes = ArrayMember(source, L"notes");
            auto const chords = ArrayMember(source, L"chords");

            // A copy from the middle of a song may count from where the copy started.
            if (clock.Modern)
            {
                if (auto const base = NumberMember(source, L"baseTick"); base.has_value() && *base > 0)
                {
                    auto everyStartAfter{ true };

                    for (auto const& list : { keys, notes, chords })
                    {
                        if (list == nullptr)
                        {
                            continue;
                        }

                        for (auto const& value : list)
                        {
                            if (value.ValueType() == json::JsonValueType::Object)
                            {
                                auto const start = NumberMember(value.GetObject(), L"startTick");
                                everyStartAfter = everyStartAfter && (!start.has_value() || *start >= *base);
                            }
                        }
                    }

                    clock.BaseTick = everyStartAfter ? *base : 0;
                }
            }

            if (payload != nullptr)
            {
                paste.IgnoredEvents = CountEntries(payload);
            }

            std::vector<ReadKey> readKeys{};
            ReadKeys(keys, clock, paste, readKeys);
            ReadNotes(notes, clock, readKeys, paste);
            ReadChords(chords, clock, readKeys, paste);

            for (auto const& key : readKeys)
            {
                paste.Keys.push_back(KeyChange{ key.Tick, static_cast<uint8_t>(key.Tonic), key.Kind });
            }

            paste.Status = (paste.Notes.empty() && paste.Chords.empty()) ? HooktheoryStatus::NothingToPaste : HooktheoryStatus::Read;
            return paste;
        }
    }

    _Use_decl_annotations_
    HooktheoryPaste ReadHooktheoryText(std::wstring_view text)
    {
        try
        {
            return Read(text);
        }
        catch (...)
        {
            return HooktheoryPaste{};
        }
    }

    _Use_decl_annotations_
    void PasteKeys(HarmonyTrack& harmony, std::vector<KeyChange> const& keys, int64_t length, int64_t tick)
    {
        if (keys.empty())
        {
            return;
        }

        auto const from = std::clamp<int64_t>(tick, 0, MaximumTick);
        auto const to = std::clamp<int64_t>(from + std::max<int64_t>(0, length), from, MaximumTick);

        // The key in force where the paste ends, to start again there.
        std::optional<KeyChange> after{};

        if (to > from)
        {
            if (auto const key = KeyAt(harmony, to); key != nullptr && key->Tick <= to)
            {
                after = *key;
            }
        }

        std::erase_if(harmony.Keys, [&](KeyChange const& key) { return key.Tick >= from && key.Tick < to; });

        for (auto const& key : keys)
        {
            auto const at = from + std::max<int64_t>(0, key.Tick);

            if (at < to || (to == from && at == from))
            {
                harmony.Keys.push_back(KeyChange{ at, static_cast<uint8_t>(key.Root % 12), key.Scale });
            }
        }

        if (after.has_value() && std::none_of(harmony.Keys.begin(), harmony.Keys.end(), [&](KeyChange const& key) { return key.Tick == to; }))
        {
            after->Tick = to;
            harmony.Keys.push_back(*after);
        }

        std::stable_sort(harmony.Keys.begin(), harmony.Keys.end(), [](KeyChange const& a, KeyChange const& b) { return a.Tick < b.Tick; });

        // A pasted key that only repeats the one before it isn't a change.
        for (size_t i = 1; i < harmony.Keys.size();)
        {
            auto const& before = harmony.Keys[i - 1];
            auto const& key = harmony.Keys[i];

            if (key.Tick >= from && key.Tick <= to && key.Root == before.Root && key.Scale == before.Scale)
            {
                harmony.Keys.erase(harmony.Keys.begin() + static_cast<ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
    }
}
