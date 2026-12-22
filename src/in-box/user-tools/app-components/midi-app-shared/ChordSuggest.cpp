// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Deliberately free of pch.h, WinRT and XAML, so the unit tests compile it unchanged.

#include "ChordSuggest.h"

#include <algorithm>
#include <array>

namespace midiapp
{
    namespace
    {
        // A chord by where its root sits above the key's root, in semitones.
        struct Degree
        {
            uint8_t Offset{ 0 };
            ChordType Type{ ChordType::Major };
        };

        constexpr size_t MaximumSuggestions = 5;
        constexpr size_t MaximumBold = 4;
        constexpr size_t MaximumVariations = 5;

        // Major keys.
        constexpr Degree MajorI{ 0, ChordType::Major };
        constexpr Degree MajorII{ 2, ChordType::Minor };
        constexpr Degree MajorIII{ 4, ChordType::Minor };
        constexpr Degree MajorIV{ 5, ChordType::Major };
        constexpr Degree MajorV{ 7, ChordType::Major };
        constexpr Degree MajorVI{ 9, ChordType::Minor };
        constexpr Degree MajorVII{ 11, ChordType::Diminished };

        // Minor keys, with the major V7 that minor keys borrow from harmonic minor.
        constexpr Degree MinorI{ 0, ChordType::Minor };
        constexpr Degree MinorII{ 2, ChordType::Diminished };
        constexpr Degree MinorIII{ 3, ChordType::Major };
        constexpr Degree MinorIV{ 5, ChordType::Minor };
        constexpr Degree MinorV{ 7, ChordType::Minor };
        constexpr Degree MinorV7{ 7, ChordType::Seventh };
        constexpr Degree MinorVI{ 8, ChordType::Major };
        constexpr Degree MinorVII{ 10, ChordType::Major };

        struct NextList
        {
            uint8_t After{ 0 };                 // the offset of the chord before
            std::array<Degree, 5> Next{};
            size_t Count{ 0 };
        };

        // After each chord in a major key: the next job along first.
        constexpr std::array<NextList, 7> MajorNext{ {
            { 0, { MajorIV, MajorV, MajorVI, MajorII }, 4 },
            { 2, { MajorV, MajorVII, MajorIV }, 3 },
            { 4, { MajorVI, MajorIV }, 2 },
            { 5, { MajorV, MajorI, MajorII }, 3 },
            { 7, { MajorI, MajorVI, MajorIV }, 3 },
            { 9, { MajorIV, MajorII, MajorV }, 3 },
            { 11, { MajorI, MajorVI }, 2 },
        } };

        constexpr std::array<NextList, 7> MinorNext{ {
            { 0, { MinorIV, MinorVI, MinorVII, MinorV7, MinorIII }, 5 },
            { 2, { MinorV7, MinorV, MinorI }, 3 },
            { 3, { MinorVI, MinorIV, MinorVII }, 3 },
            { 5, { MinorV7, MinorI, MinorVII }, 3 },
            { 7, { MinorI, MinorVI }, 2 },
            { 8, { MinorVII, MinorIV, MinorII, MinorIII }, 4 },
            { 10, { MinorIII, MinorI }, 2 },
        } };

        // Places to start, and what tops up a short list.
        constexpr std::array<Degree, 5> MajorStart{ MajorI, MajorIV, MajorV, MajorVI, MajorII };
        constexpr std::array<Degree, 5> MinorStart{ MinorI, MinorIV, MinorVI, MinorVII, MinorV7 };

        // The job of a chord on each of the twelve degrees, the same in major and minor keys:
        // I; ♭II; ii; ♭III or III; iii; IV; ♯iv°; V; ♭VI or VI; vi; ♭VII or VII; vii°.
        constexpr std::array<ChordRole, 12> DegreeRoles{ {
            { ChordFunction::Tonic, false },
            { ChordFunction::Predominant, false },
            { ChordFunction::Predominant, false },
            { ChordFunction::Predominant, true },
            { ChordFunction::Predominant, true },
            { ChordFunction::Predominant, false },
            { ChordFunction::Predominant, false },
            { ChordFunction::Dominant, false },
            { ChordFunction::Predominant, true },
            { ChordFunction::Predominant, true },
            { ChordFunction::Predominant, true },
            { ChordFunction::Dominant, false },
        } };

        bool IsMinorKey(MusicKey const& key) noexcept
        {
            return TonicChordType(key.Scale) == ChordType::Minor;
        }

        // Pentatonic and blues scales leave out notes that the chords around them still use, so a
        // chord is judged against the full scale they come from.
        MusicKey KeyForBorrowing(MusicKey key) noexcept
        {
            switch (key.Scale)
            {
            case ScaleKind::MajorPentatonic:
                key.Scale = ScaleKind::Major;
                break;
            case ScaleKind::MinorPentatonic:
            case ScaleKind::Blues:
                key.Scale = ScaleKind::NaturalMinor;
                break;
            default:
                break;
            }

            return key;
        }

        uint8_t OffsetOf(uint8_t root, MusicKey const& key) noexcept
        {
            return static_cast<uint8_t>(((root % 12) + 12 - (key.Root % 12)) % 12);
        }

        // The chord a key has on a degree, with the major V in a minor key.
        std::optional<ChordType> DiatonicType(uint8_t offset, bool minor) noexcept
        {
            for (auto const degree : minor
                ? std::array<Degree, 7>{ MinorI, MinorII, MinorIII, MinorIV, Degree{ 7, ChordType::Major }, MinorVI, MinorVII }
                : std::array<Degree, 7>{ MajorI, MajorII, MajorIII, MajorIV, MajorV, MajorVI, MajorVII })
            {
                if (degree.Offset == offset)
                {
                    return degree.Type;
                }
            }

            return std::nullopt;
        }

        bool InScale(uint8_t pitchClass, MusicKey const& key)
        {
            auto const scale = ScalePitchClasses(key);
            return std::find(scale.begin(), scale.end(), static_cast<uint8_t>(pitchClass % 12)) != scale.end();
        }

        bool IsDominantSeventh(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::Seventh:
            case ChordType::Ninth:
            case ChordType::Eleventh:
            case ChordType::Thirteenth:
            case ChordType::SeventhSus4:
            case ChordType::SeventhSus2:
            case ChordType::SeventhFlat5:
            case ChordType::Augmented7:
                return true;
            default:
                return false;
            }
        }

        // A minor or half-diminished chord, the kinds a ii in a ii–V is.
        bool IsTwoChord(ChordType type) noexcept
        {
            return QualityOf(type) == ChordQuality::Minor || type == ChordType::HalfDiminished;
        }

        ChordSymbol Plain(uint8_t root, ChordType type) noexcept
        {
            return ChordSymbol{ static_cast<uint8_t>(root % 12), type, std::nullopt };
        }

        bool SameChord(ChordSymbol const& first, ChordSymbol const& second) noexcept
        {
            return first.Root % 12 == second.Root % 12 && first.Type == second.Type;
        }

        bool Same(ChordSuggestion const& suggestion, std::optional<ChordSymbol> const& chord) noexcept
        {
            return chord.has_value() && SameChord(suggestion.Chord, *chord);
        }

        ChordSuggestion MakeSuggestion(ChordSymbol const& chord, MusicKey const& key)
        {
            ChordSuggestion suggestion{};
            suggestion.Chord = chord;
            suggestion.Chord.Root = static_cast<uint8_t>(chord.Root % 12);
            suggestion.Borrowed = !ChordIsInKey(Plain(chord.Root, chord.Type), KeyForBorrowing(key));
            suggestion.Role = FunctionOf(suggestion.Chord, key);
            return suggestion;
        }

        ChordSuggestion MakeSuggestion(uint8_t root, ChordType type, MusicKey const& key, SuggestionReason reason = SuggestionReason::None)
        {
            auto suggestion = MakeSuggestion(Plain(root, type), key);
            suggestion.Reason = reason;
            return suggestion;
        }

        ChordSuggestion FromDegree(Degree degree, MusicKey const& key, SuggestionReason reason = SuggestionReason::None)
        {
            return MakeSuggestion(static_cast<uint8_t>(key.Root + degree.Offset), degree.Type, key, reason);
        }

        bool Contains(std::vector<ChordSuggestion> const& list, ChordSymbol const& chord) noexcept
        {
            return std::any_of(list.begin(), list.end(), [&](ChordSuggestion const& s)
            {
                return SameChord(s.Chord, chord) && s.Chord.Bass == chord.Bass;
            });
        }

        void AddUnique(std::vector<ChordSuggestion>& list, ChordSuggestion const& suggestion, std::optional<ChordSymbol> const& previous)
        {
            if (Same(suggestion, previous) || Contains(list, suggestion.Chord))
            {
                return;
            }

            list.push_back(suggestion);
        }

        // Puts a chord at the front, adding it when it isn't there.
        void MoveToFront(std::vector<ChordSuggestion>& list, ChordSuggestion const& suggestion, std::optional<ChordSymbol> const& previous)
        {
            if (Same(suggestion, previous))
            {
                return;
            }

            auto found = std::find_if(list.begin(), list.end(), [&](ChordSuggestion const& s) { return SameChord(s.Chord, suggestion.Chord); });

            if (found != list.end())
            {
                list.erase(found);
            }

            list.insert(list.begin(), suggestion);
        }

        // Today's next-chord rules, before any reasons: the phrase rules mark what they move to
        // the front as a cadence.
        std::vector<ChordSuggestion> ExpectedInOrder(std::optional<ChordSymbol> const& previous, MusicKey const& key, int64_t phraseBar)
        {
            auto const minor = IsMinorKey(key);
            auto const& lists = minor ? MinorNext : MajorNext;
            auto const& start = minor ? MinorStart : MajorStart;

            std::vector<ChordSuggestion> result{};

            if (previous.has_value())
            {
                // A dominant chord (V7, or a secondary dominant like A7 in C) pulls to the chord a
                // fifth below it, as the key has it on that degree. That goes first, whatever
                // degree the dominant itself is on.
                if (previous->Type == ChordType::Seventh || previous->Type == ChordType::Ninth || previous->Type == ChordType::Thirteenth || previous->Type == ChordType::SeventhSus4)
                {
                    auto const target = static_cast<uint8_t>((previous->Root + 5) % 12);

                    if (auto const type = DiatonicType(OffsetOf(target, key), minor); type.has_value())
                    {
                        AddUnique(result, MakeSuggestion(target, *type, key), previous);
                    }
                }

                auto const offset = OffsetOf(previous->Root, key);
                auto const found = std::find_if(lists.begin(), lists.end(), [offset](NextList const& list) { return list.After == offset; });

                if (found != lists.end())
                {
                    for (size_t i = 0; i < found->Count; ++i)
                    {
                        AddUnique(result, FromDegree(found->Next[i], key), previous);
                    }
                }
            }

            for (auto const& degree : start)
            {
                if (result.size() >= MaximumSuggestions)
                {
                    break;
                }

                AddUnique(result, FromDegree(degree, key), previous);
            }

            if (phraseBar >= 0)
            {
                auto const tonic = FromDegree(minor ? MinorI : MajorI, key, SuggestionReason::Cadence);
                auto const dominant = FromDegree(minor ? MinorV7 : MajorV, key, SuggestionReason::Cadence);

                if (phraseBar % 8 == 7)
                {
                    MoveToFront(result, dominant, previous);
                    MoveToFront(result, tonic, previous);
                }
                else if (phraseBar % 4 == 3)
                {
                    MoveToFront(result, tonic, previous);
                    MoveToFront(result, dominant, previous);
                }
            }

            if (result.size() > MaximumSuggestions)
            {
                result.resize(MaximumSuggestions);
            }

            return result;
        }

        // Why a chord is a likely next one, the first that applies.
        SuggestionReason WhyNext(
            ChordSuggestion& suggestion,
            std::optional<ChordSymbol> const& previous,
            std::optional<ChordSymbol> const& next,
            MusicKey const& key)
        {
            auto const& chord = suggestion.Chord;
            auto const role = suggestion.Role;

            if (next.has_value())
            {
                if (SameChord(chord, *next))
                {
                    suggestion.Related = *next;
                    return SuggestionReason::Prolongation;
                }

                if (FunctionOf(*next, key).Function == ChordFunction::Dominant && IsTwoChord(chord.Type) &&
                    chord.Root == (next->Root + 7) % 12)
                {
                    suggestion.Related = *next;
                    return SuggestionReason::TwoFiveInto;
                }
            }

            if (!previous.has_value())
            {
                return SuggestionReason::Opening;
            }

            auto const before = FunctionOf(*previous, key);

            if ((before.Function == ChordFunction::Dominant || IsDominantSeventh(previous->Type)) &&
                (chord.Root == (previous->Root + 5) % 12 || role.Function == ChordFunction::Tonic))
            {
                suggestion.Related = Plain(chord.Root, chord.Type);
                return SuggestionReason::Resolves;
            }

            if (role.Function == ChordFunction::Tonic)
            {
                return SuggestionReason::BackToTonic;
            }

            if (role.Function == ChordFunction::Dominant && IsTwoChord(previous->Type) && previous->Root % 12 == (chord.Root + 7) % 12)
            {
                return SuggestionReason::TwoFive;
            }

            if (role.Function == ChordFunction::Dominant && QualityOf(chord.Type) == ChordQuality::Diminished)
            {
                return SuggestionReason::LeadingTone;
            }

            if (suggestion.CommonTones >= 3)
            {
                return SuggestionReason::CommonTones;
            }

            if (before.Function == role.Function)
            {
                return !before.Weak && role.Weak ? SuggestionReason::Retrogression : SuggestionReason::SameFunction;
            }

            if (before.Function == ChordFunction::Dominant && role.Function == ChordFunction::Predominant)
            {
                return SuggestionReason::Retrogression;
            }

            return SuggestionReason::MovesOn;
        }

        // Fills in the notes each shares with the chord before, and why it's there when the rule
        // that added it didn't say.
        void Explain(
            std::vector<ChordSuggestion>& list,
            std::optional<ChordSymbol> const& previous,
            std::optional<ChordSymbol> const& next,
            MusicKey const& key)
        {
            for (auto& suggestion : list)
            {
                suggestion.CommonTones = previous.has_value() ? CommonTones(suggestion.Chord, *previous) : uint8_t{ 0 };

                if (suggestion.Reason == SuggestionReason::None)
                {
                    suggestion.Reason = WhyNext(suggestion, previous, next, key);
                }
            }
        }

        // The key's seventh chord on the same degree as a triad of the key (Dm7 for Dm in C), the
        // V7 for the major V of a minor key, or the chord as it is.
        ChordSymbol WithSeventh(ChordSymbol const& chord, MusicKey const& key)
        {
            auto const triads = ChordsInKey(key, false);
            auto const sevenths = ChordsInKey(key, true);

            for (size_t i = 0; i < triads.size() && i < sevenths.size(); ++i)
            {
                if (SameChord(triads[i], chord))
                {
                    auto seventh = sevenths[i];
                    seventh.Bass = chord.Bass;
                    return seventh;
                }
            }

            if (chord.Type == ChordType::Major && IsMinorKey(key) && OffsetOf(chord.Root, key) == 7)
            {
                return ChordSymbol{ chord.Root, ChordType::Seventh, chord.Bass };
            }

            return chord;
        }

        // ---- variations ----

        std::optional<ChordType> ExtensionOf(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::Major: return ChordType::Add9;
            case ChordType::Minor: return ChordType::MinorAdd9;
            case ChordType::Seventh: return ChordType::Ninth;
            case ChordType::Major7: return ChordType::Major9;
            case ChordType::Minor7: return ChordType::Minor9;
            case ChordType::Sixth: return ChordType::SixNine;
            case ChordType::Minor6: return ChordType::MinorSixNine;
            case ChordType::Ninth: return ChordType::Thirteenth;
            case ChordType::Major9: return ChordType::Major13;
            case ChordType::Minor9: return ChordType::Minor11;
            case ChordType::Minor11: return ChordType::Minor13;
            case ChordType::Add9: return ChordType::SixNine;
            case ChordType::MinorAdd9: return ChordType::MinorSixNine;
            case ChordType::Diminished: return ChordType::Diminished7;
            case ChordType::Augmented: return ChordType::Augmented7;
            case ChordType::MinorMajor7: return ChordType::MinorMajor9;
            case ChordType::Eleventh: return ChordType::Thirteenth;
            case ChordType::Major11: return ChordType::Major13;
            default: return std::nullopt;
            }
        }

        bool IsTriadType(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::Major:
            case ChordType::Minor:
            case ChordType::Diminished:
            case ChordType::Augmented:
            case ChordType::Sus4:
            case ChordType::Sus2:
                return true;
            default:
                return false;
            }
        }

        // A triad's seventh chord: the key's own when it's a chord of the key, otherwise the
        // usual one for its sound (D7 for D in C).
        std::optional<ChordType> SeventhOf(ChordSymbol const& chord, MusicKey const& key)
        {
            auto const fromKey = WithSeventh(Plain(chord.Root, chord.Type), key);

            if (fromKey.Type != chord.Type)
            {
                return fromKey.Type;
            }

            switch (chord.Type)
            {
            case ChordType::Major: return ChordType::Seventh;
            case ChordType::Minor: return ChordType::Minor7;
            case ChordType::Diminished: return ChordType::Diminished7;
            case ChordType::Augmented: return ChordType::Augmented7;
            case ChordType::Sus4: return ChordType::SeventhSus4;
            case ChordType::Sus2: return ChordType::SeventhSus2;
            default: return std::nullopt;
            }
        }

        std::optional<ChordType> TriadOf(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::SeventhSus4: return ChordType::Sus4;
            case ChordType::SeventhSus2: return ChordType::Sus2;
            default:
                break;
            }

            switch (QualityOf(type))
            {
            case ChordQuality::Major: return ChordType::Major;
            case ChordQuality::Minor: return ChordType::Minor;
            case ChordQuality::Diminished: return ChordType::Diminished;
            case ChordQuality::Augmented: return ChordType::Augmented;
            default: return std::nullopt;
            }
        }

        std::optional<ChordType> SuspendedOf(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::Sus4: return ChordType::Sus2;
            case ChordType::Sus2: return ChordType::Sus4;
            case ChordType::SeventhSus4: return ChordType::SeventhSus2;
            case ChordType::SeventhSus2: return ChordType::SeventhSus4;
            default:
                break;
            }

            if (IsDominantSeventh(type))
            {
                return ChordType::SeventhSus4;
            }

            switch (QualityOf(type))
            {
            case ChordQuality::Major: return ChordType::Sus4;
            case ChordQuality::Minor: return ChordType::Sus2;
            default: return std::nullopt;
            }
        }

        std::optional<ChordType> OtherQualityOf(ChordType type) noexcept
        {
            switch (type)
            {
            case ChordType::Major: return ChordType::Minor;
            case ChordType::Minor: return ChordType::Major;
            case ChordType::Seventh: return ChordType::Minor7;
            case ChordType::Major7: return ChordType::Minor7;
            case ChordType::Minor7: return ChordType::HalfDiminished;
            case ChordType::HalfDiminished: return ChordType::Minor7;
            case ChordType::Diminished: return ChordType::Minor;
            case ChordType::Diminished7: return ChordType::HalfDiminished;
            case ChordType::Augmented: return ChordType::Major;
            case ChordType::Augmented7: return ChordType::Seventh;
            case ChordType::Sixth: return ChordType::Minor6;
            case ChordType::Minor6: return ChordType::Sixth;
            case ChordType::Ninth: return ChordType::Minor9;
            case ChordType::Major9: return ChordType::Minor9;
            case ChordType::Minor9: return ChordType::Major9;
            case ChordType::Add9: return ChordType::MinorAdd9;
            case ChordType::MinorAdd9: return ChordType::Add9;
            case ChordType::MinorMajor7: return ChordType::Minor7;
            case ChordType::SixNine: return ChordType::MinorSixNine;
            case ChordType::MinorSixNine: return ChordType::SixNine;
            case ChordType::Eleventh: return ChordType::Minor11;
            case ChordType::Major11: return ChordType::Minor11;
            case ChordType::Minor11: return ChordType::Major11;
            case ChordType::Thirteenth: return ChordType::Minor13;
            case ChordType::Major13: return ChordType::Minor13;
            case ChordType::Minor13: return ChordType::Major13;
            default: return std::nullopt;
            }
        }

        std::vector<ChordSuggestion> Variations(ChordSymbol const& current, std::optional<ChordSymbol> const& previous, MusicKey const& key)
        {
            std::vector<ChordSuggestion> result{};
            auto const root = static_cast<uint8_t>(current.Root % 12);

            auto const add = [&](ChordSymbol const& chord, SuggestionReason reason)
            {
                if ((SameChord(chord, current) && chord.Bass == current.Bass) || Contains(result, chord))
                {
                    return;
                }

                auto suggestion = MakeSuggestion(chord, key);
                suggestion.Reason = reason;
                suggestion.CommonTones = previous.has_value() ? CommonTones(chord, *previous) : uint8_t{ 0 };
                result.push_back(suggestion);
            };

            if (auto const type = ExtensionOf(current.Type))
            {
                add(Plain(root, *type), SuggestionReason::Extension);
            }

            if (IsTriadType(current.Type))
            {
                if (auto const type = SeventhOf(current, key))
                {
                    add(Plain(root, *type), SuggestionReason::Seventh);
                }
            }
            else if (auto const type = TriadOf(current.Type))
            {
                add(Plain(root, *type), SuggestionReason::Triad);
            }

            if (auto const type = SuspendedOf(current.Type))
            {
                add(Plain(root, *type), SuggestionReason::Suspension);
            }

            // Over its own 3rd, or back to root position.
            auto const quality = QualityOf(current.Type);

            if (current.Bass.has_value())
            {
                add(Plain(root, current.Type), SuggestionReason::Inversion);
            }
            else if (quality != ChordQuality::Suspended && quality != ChordQuality::Power)
            {
                auto const notes = ChordPitchClasses(Plain(root, current.Type));

                if (notes.size() >= 3)
                {
                    add(ChordSymbol{ root, current.Type, notes[1] }, SuggestionReason::Inversion);
                }
            }

            if (auto const type = OtherQualityOf(current.Type))
            {
                add(Plain(root, *type), SuggestionReason::OtherQuality);
            }

            if (result.size() > MaximumVariations)
            {
                result.resize(MaximumVariations);
            }

            return result;
        }

        // ---- progressions ----

        struct Progression
        {
            std::array<Degree, 12> Major{};
            std::array<Degree, 12> Minor{};
            size_t Count{ 0 };
        };

        constexpr ChordType Maj = ChordType::Major;
        constexpr ChordType Min = ChordType::Minor;
        constexpr ChordType Dom7 = ChordType::Seventh;
        constexpr ChordType Maj7 = ChordType::Major7;
        constexpr ChordType Min7 = ChordType::Minor7;
        constexpr ChordType Dim = ChordType::Diminished;
        constexpr ChordType HalfDim = ChordType::HalfDiminished;

        // Each progression as it goes in a major key and in a minor key. Most are the same in both:
        // a progression that's written for one kind of key keeps its sound in the other, with the
        // borrowed chords marked. Jazz and the circle of fifths have a minor form of their own.
        constexpr std::array<Progression, ProgressionCount> Progressions{ {
            // I–V–vi–IV
            { { { { 0, Maj }, { 7, Maj }, { 9, Min }, { 5, Maj } } },
              { { { 0, Maj }, { 7, Maj }, { 9, Min }, { 5, Maj } } }, 4 },
            // vi–IV–I–V
            { { { { 9, Min }, { 5, Maj }, { 0, Maj }, { 7, Maj } } },
              { { { 9, Min }, { 5, Maj }, { 0, Maj }, { 7, Maj } } }, 4 },
            // I–vi–IV–V
            { { { { 0, Maj }, { 9, Min }, { 5, Maj }, { 7, Maj } } },
              { { { 0, Maj }, { 9, Min }, { 5, Maj }, { 7, Maj } } }, 4 },
            // ii7–V7–Imaj7, and iiø7–V7–im7
            { { { { 2, Min7 }, { 7, Dom7 }, { 0, Maj7 } } },
              { { { 2, HalfDim }, { 7, Dom7 }, { 0, Min7 } } }, 3 },
            // Imaj7–vi7–ii7–V7, and im7–VImaj7–iiø7–V7
            { { { { 0, Maj7 }, { 9, Min7 }, { 2, Min7 }, { 7, Dom7 } } },
              { { { 0, Min7 }, { 8, Maj7 }, { 2, HalfDim }, { 7, Dom7 } } }, 4 },
            // 12-bar blues
            { { { { 0, Maj }, { 0, Maj }, { 0, Maj }, { 0, Maj }, { 5, Maj }, { 5, Maj }, { 0, Maj }, { 0, Maj }, { 7, Maj }, { 5, Maj }, { 0, Maj }, { 7, Maj } } },
              { { { 0, Min }, { 0, Min }, { 0, Min }, { 0, Min }, { 5, Min }, { 5, Min }, { 0, Min }, { 0, Min }, { 7, Dom7 }, { 5, Min }, { 0, Min }, { 7, Dom7 } } }, 12 },
            // 12-bar blues, all 7ths
            { { { { 0, Dom7 }, { 0, Dom7 }, { 0, Dom7 }, { 0, Dom7 }, { 5, Dom7 }, { 5, Dom7 }, { 0, Dom7 }, { 0, Dom7 }, { 7, Dom7 }, { 5, Dom7 }, { 0, Dom7 }, { 7, Dom7 } } },
              { { { 0, Min7 }, { 0, Min7 }, { 0, Min7 }, { 0, Min7 }, { 5, Min7 }, { 5, Min7 }, { 0, Min7 }, { 0, Min7 }, { 7, Dom7 }, { 5, Min7 }, { 0, Min7 }, { 7, Dom7 } } }, 12 },
            // i–VI–III–VII
            { { { { 0, Min }, { 8, Maj }, { 3, Maj }, { 10, Maj } } },
              { { { 0, Min }, { 8, Maj }, { 3, Maj }, { 10, Maj } } }, 4 },
            // i–iv–v
            { { { { 0, Min }, { 5, Min }, { 7, Min } } },
              { { { 0, Min }, { 5, Min }, { 7, Min } } }, 3 },
            // Andalusian: i–VII–VI–V
            { { { { 0, Min }, { 10, Maj }, { 8, Maj }, { 7, Maj } } },
              { { { 0, Min }, { 10, Maj }, { 8, Maj }, { 7, Maj } } }, 4 },
            // Canon: I–V–vi–iii–IV–I–IV–V
            { { { { 0, Maj }, { 7, Maj }, { 9, Min }, { 4, Min }, { 5, Maj }, { 0, Maj }, { 5, Maj }, { 7, Maj } } },
              { { { 0, Maj }, { 7, Maj }, { 9, Min }, { 4, Min }, { 5, Maj }, { 0, Maj }, { 5, Maj }, { 7, Maj } } }, 8 },
            // Circle of fifths: I–IV–vii°–iii–vi–ii–V–I, and i–iv–VII–III–VI–ii°–V–i
            { { { { 0, Maj }, { 5, Maj }, { 11, Dim }, { 4, Min }, { 9, Min }, { 2, Min }, { 7, Maj }, { 0, Maj } } },
              { { { 0, Min }, { 5, Min }, { 10, Maj }, { 3, Maj }, { 8, Maj }, { 2, Dim }, { 7, Maj }, { 0, Min } } }, 8 },
        } };
    }

    _Use_decl_annotations_
    ChordQuality QualityOf(ChordType type) noexcept
    {
        switch (type)
        {
        case ChordType::Minor:
        case ChordType::Minor7:
        case ChordType::Minor6:
        case ChordType::Minor9:
        case ChordType::MinorAdd9:
        case ChordType::MinorMajor7:
        case ChordType::MinorSixNine:
        case ChordType::MinorMajor9:
        case ChordType::Minor11:
        case ChordType::Minor13:
            return ChordQuality::Minor;
        case ChordType::Diminished:
        case ChordType::Diminished7:
        case ChordType::HalfDiminished:
        case ChordType::DiminishedMajor7:
            return ChordQuality::Diminished;
        case ChordType::Augmented:
        case ChordType::Augmented7:
        case ChordType::AugmentedMajor7:
            return ChordQuality::Augmented;
        case ChordType::Sus4:
        case ChordType::Sus2:
        case ChordType::SeventhSus4:
        case ChordType::SeventhSus2:
            return ChordQuality::Suspended;
        case ChordType::Power:
            return ChordQuality::Power;
        default:
            return ChordQuality::Major;
        }
    }

    _Use_decl_annotations_
    ChordRole FunctionOf(ChordSymbol const& chord, MusicKey const& key)
    {
        auto const root = static_cast<uint8_t>(chord.Root % 12);
        auto const offset = OffsetOf(root, key);
        auto const scaleKey = KeyForBorrowing(key);

        if (!ChordIsInKey(Plain(root, chord.Type), scaleKey))
        {
            auto const seventh = IsDominantSeventh(chord.Type);

            // Whether the chord a step away is in the scale, and isn't this one's degree.
            auto const leadsTo = [&](int step)
            {
                auto const target = static_cast<uint8_t>((root + step) % 12);
                return InScale(target, scaleKey) && OffsetOf(target, key) != offset;
            };

            // A secondary dominant (D or D7 in C) leads a fifth down. A major chord on the tonic is
            // still the tonic, and a major IV in a minor key is borrowed, not V of VII.
            auto const plainMajor = chord.Type == ChordType::Major && offset != 0 && !(IsMinorKey(key) && offset == 5);

            if ((seventh || plainMajor) && leadsTo(5))
            {
                return { ChordFunction::Dominant, false };
            }

            // A tritone substitute (A♭7 into G) leads a half step down.
            if (seventh && leadsTo(11))
            {
                return { ChordFunction::Dominant, false };
            }

            // A leading-tone chord (C♯°7 into D) leads a half step up.
            if (QualityOf(chord.Type) == ChordQuality::Diminished && leadsTo(1))
            {
                return { ChordFunction::Dominant, false };
            }
        }

        return DegreeRoles[offset];
    }

    _Use_decl_annotations_
    std::vector<uint8_t> CommonToneNotes(ChordSymbol const& first, ChordSymbol const& second)
    {
        auto const notesOf = [](ChordSymbol const& chord)
        {
            auto notes = ChordPitchClasses(chord);

            if (chord.Bass.has_value())
            {
                auto const bass = static_cast<uint8_t>(*chord.Bass % 12);

                if (std::find(notes.begin(), notes.end(), bass) == notes.end())
                {
                    notes.push_back(bass);
                }
            }

            return notes;
        };

        auto a = notesOf(first);
        auto const b = notesOf(second);
        std::erase_if(a, [&b](uint8_t note)
        {
            return std::find(b.begin(), b.end(), note) == b.end();
        });
        return a;
    }

    _Use_decl_annotations_
    uint8_t CommonTones(ChordSymbol const& first, ChordSymbol const& second)
    {
        return static_cast<uint8_t>(CommonToneNotes(first, second).size());
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> ExpectedChords(std::optional<ChordSymbol> const& previous, MusicKey const& key, int64_t phraseBar)
    {
        auto result = ExpectedInOrder(previous, key, phraseBar);
        Explain(result, previous, std::nullopt, key);
        return result;
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> ColorfulChords(std::optional<ChordSymbol> const& previous, MusicKey const& key, int64_t phraseBar)
    {
        auto const next = ExpectedInOrder(previous, key, phraseBar);

        std::vector<ChordSuggestion> result{};

        if (IsMinorKey(key))
        {
            AddUnique(result, FromDegree(Degree{ 5, ChordType::Major }, key, SuggestionReason::ModalMixture), previous);
            AddUnique(result, FromDegree(Degree{ 1, ChordType::Major }, key, SuggestionReason::ModalMixture), previous);
        }
        else
        {
            AddUnique(result, FromDegree(Degree{ 5, ChordType::Minor }, key, SuggestionReason::ModalMixture), previous);
            AddUnique(result, FromDegree(Degree{ 10, ChordType::Major }, key, SuggestionReason::ModalMixture), previous);
        }

        // V7 of the first suggestion, when that isn't already the key's V7.
        if (!next.empty() && OffsetOf(next.front().Chord.Root, key) != 0)
        {
            auto secondary = MakeSuggestion(static_cast<uint8_t>(next.front().Chord.Root + 7), ChordType::Seventh, key, SuggestionReason::SecondaryDominant);
            secondary.Related = Plain(next.front().Chord.Root, next.front().Chord.Type);
            AddUnique(result, secondary, previous);
        }

        AddUnique(result, FromDegree(Degree{ 7, ChordType::Sus4 }, key, SuggestionReason::Suspension), previous);
        Explain(result, previous, std::nullopt, key);
        return result;
    }

    _Use_decl_annotations_
    ChordSuggestions SuggestChords(ChordPlace const& place)
    {
        auto const& key = place.Key;
        auto const& previous = place.Previous;
        ChordSuggestions result{};

        // Expected, as the key's seventh chords when asked for.
        for (auto suggestion : ExpectedInOrder(previous, key, place.PhraseBar))
        {
            if (place.Sevenths)
            {
                auto const reason = suggestion.Reason;
                suggestion = MakeSuggestion(WithSeventh(suggestion.Chord, key), key);
                suggestion.Reason = reason;
            }

            AddUnique(result.Expected, suggestion, previous);
        }

        Explain(result.Expected, previous, place.Next, key);
        result.Colorful = ColorfulChords(previous, key, place.PhraseBar);

        // Bold: what isn't in the rows above.
        auto const bold = [&](ChordSuggestion suggestion)
        {
            if (result.Bold.size() >= MaximumBold || Contains(result.Expected, suggestion.Chord) || Contains(result.Colorful, suggestion.Chord))
            {
                return;
            }

            AddUnique(result.Bold, suggestion, previous);
        };

        auto const minor = IsMinorKey(key);

        // More from the parallel key: ♭VI in a major key, and the major tonic in a minor one.
        bold(FromDegree(minor ? Degree{ 0, ChordType::Major } : Degree{ 8, ChordType::Major }, key, SuggestionReason::ModalMixture));

        // Into the chord after: its secondary dominant when that's outside the key, then its
        // tritone substitute. With no chord after, the tritone substitute into the tonic.
        auto const target = place.Next.value_or(Plain(key.Root, TonicChordType(key.Scale)));

        if (place.Next.has_value())
        {
            auto secondary = MakeSuggestion(static_cast<uint8_t>(target.Root + 7), ChordType::Seventh, key, SuggestionReason::SecondaryDominant);
            secondary.Related = target;

            if (secondary.Borrowed)
            {
                bold(secondary);
            }
        }

        auto tritone = MakeSuggestion(static_cast<uint8_t>(target.Root + 1), ChordType::Seventh, key, SuggestionReason::TritoneSubstitute);
        tritone.Related = target;
        bold(tritone);

        // Chromatic mediants of the tonic: its own kind of chord a third away, from outside the key.
        auto const tonicType = minor ? ChordType::Minor : ChordType::Major;

        for (uint8_t const offset : { uint8_t{ 3 }, uint8_t{ 8 }, uint8_t{ 4 }, uint8_t{ 9 } })
        {
            auto const mediant = FromDegree(Degree{ offset, tonicType }, key, SuggestionReason::ChromaticMediant);

            if (mediant.Borrowed)
            {
                bold(mediant);
            }
        }

        for (auto& suggestion : result.Bold)
        {
            suggestion.CommonTones = previous.has_value() ? CommonTones(suggestion.Chord, *previous) : uint8_t{ 0 };
        }

        if (place.Current.has_value())
        {
            result.Variations = Variations(*place.Current, previous, key);
        }

        return result;
    }

    _Use_decl_annotations_
    ProgressionGroup ProgressionGroupOf(ProgressionId id) noexcept
    {
        switch (id)
        {
        case ProgressionId::JazzTwoFiveOne:
        case ProgressionId::JazzTurnaround:
            return ProgressionGroup::Jazz;
        case ProgressionId::TwelveBarBlues:
        case ProgressionId::TwelveBarBluesSevenths:
            return ProgressionGroup::Blues;
        case ProgressionId::MinorFall:
        case ProgressionId::MinorOneFourFive:
        case ProgressionId::Andalusian:
            return ProgressionGroup::Minor;
        case ProgressionId::Canon:
        case ProgressionId::CircleOfFifths:
            return ProgressionGroup::Classical;
        default:
            return ProgressionGroup::Pop;
        }
    }

    _Use_decl_annotations_
    std::vector<ChordSuggestion> ProgressionChords(ProgressionId id, MusicKey const& key)
    {
        auto const index = static_cast<size_t>(id);

        if (index >= Progressions.size())
        {
            return {};
        }

        auto const& progression = Progressions[index];
        auto const& degrees = IsMinorKey(key) ? progression.Minor : progression.Major;

        std::vector<ChordSuggestion> result{};
        result.reserve(progression.Count);

        for (size_t i = 0; i < progression.Count; ++i)
        {
            result.push_back(FromDegree(degrees[i], key));
        }

        return result;
    }

    _Use_decl_annotations_
    std::wstring ProgressionText(ProgressionId id, MusicKey const& key)
    {
        std::wstring text{};

        for (auto const& chord : ProgressionChords(id, key))
        {
            if (!text.empty())
            {
                text += L" | ";
            }

            text += ChordName(chord.Chord, &key);
        }

        return text;
    }

    _Use_decl_annotations_
    std::vector<ProgressionFit> ProgressionsThatFit(std::span<ChordSymbol const> soFar, MusicKey const& key)
    {
        auto const matches = [](ChordSymbol const& played, ChordSymbol const& expected)
        {
            return played.Root % 12 == expected.Root % 12 && QualityOf(played.Type) == QualityOf(expected.Type);
        };

        std::vector<ProgressionFit> result{};

        for (size_t index = 0; index < ProgressionCount; ++index)
        {
            auto const id = static_cast<ProgressionId>(index);
            auto const chords = ProgressionChords(id, key);
            size_t const least = chords.size() <= 3 ? 2 : 3;

            for (auto length = std::min(soFar.size(), chords.size() - 1); length >= least; --length)
            {
                auto const tail = soFar.subspan(soFar.size() - length);
                auto fits = true;

                for (size_t i = 0; i < length && fits; ++i)
                {
                    fits = matches(tail[i], chords[i].Chord);
                }

                if (fits)
                {
                    result.push_back(ProgressionFit{ id, length, chords[length] });
                    break;
                }
            }
        }

        std::stable_sort(result.begin(), result.end(), [](ProgressionFit const& a, ProgressionFit const& b) { return a.Matched > b.Matched; });
        return result;
    }

    _Use_decl_annotations_
    ChordSymbol ChordAtPlace(CirclePlace const& place) noexcept
    {
        auto const position = ((place.Position % 12) + 12) % 12;
        auto const major = static_cast<uint8_t>((position * 7) % 12);

        switch (place.Ring)
        {
        case CircleRing::Minor:
            return Plain(static_cast<uint8_t>(major + 9), ChordType::Minor);
        case CircleRing::Diminished:
            return Plain(static_cast<uint8_t>(major + 11), ChordType::Diminished);
        default:
            return Plain(major, ChordType::Major);
        }
    }

    // A fifth up is 7 semitones, and 7 × 7 is 49, one more than 48, so multiplying by 7 also
    // turns a root back into its place.
    _Use_decl_annotations_
    CirclePlace PlaceOfChord(ChordSymbol const& chord) noexcept
    {
        int32_t const root = chord.Root % 12;

        switch (QualityOf(chord.Type))
        {
        case ChordQuality::Minor:
            return { ((root + 3) * 7) % 12, CircleRing::Minor };
        case ChordQuality::Diminished:
            return { ((root + 1) * 7) % 12, CircleRing::Diminished };
        default:
            return { (root * 7) % 12, CircleRing::Major };
        }
    }
}
