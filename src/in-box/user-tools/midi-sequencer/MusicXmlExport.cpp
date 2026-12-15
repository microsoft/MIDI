// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlExport.h"

#include "Harmony.h"
#include "LyricStreams.h"
#include "SequenceRender.h"
#include "TrackSound.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <exception>
#include <format>
#include <initializer_list>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

// What goes out, and where (MusicXML 4.0, https://www.w3.org/2021/06/musicxml40/):
//
// Time. A quarter note is TicksPerQuarterNote ticks. The file's divisions are as coarse as every
// length in it allows, so a song in sixteenths has 4 divisions, and a note 7 ticks long makes them
// 960. Nothing is rounded.
//
// Notes. Notes that start and end together are one chord. Chords that overlap go in voices of
// their own, the longest first, so voice 1 holds what's left when the rest are taken away. A note
// over a barline is tied, and a length that isn't one note value is tied from the fewest that add
// up to it: plain, dotted, then triplets. A length none of them make goes out as a duration with
// no note value, which every reader plays and most draw as the nearest note.
//
// Voice 1 fills every measure, with rests where it has no notes, so a reader always knows where
// each measure ends. The other voices skip their gaps with forward.
//
// Directions (tempo, tags, chord symbols, loose lyrics) go just before the note or rest they
// fall in, with an offset when they fall after its start.

namespace midisequencer
{
    namespace
    {
        // ---------------------------------------------------------------- XML

        struct XmlAttribute
        {
            std::wstring_view Name{};
            std::wstring_view Value{};
        };

        using XmlAttributes = std::initializer_list<XmlAttribute>;

        // Writes indented XML, two spaces a level, with LF line ends. One that isn't writing does
        // nothing, so the first pass, which only measures lengths, walks the same code.
        class XmlWriter
        {
        public:
            explicit XmlWriter(_In_ bool writing) noexcept :
                m_writing{ writing }
            {
            }

            bool Writing() const noexcept
            {
                return m_writing;
            }

            std::wstring const& Text() const noexcept
            {
                return m_text;
            }

            size_t Dropped() const noexcept
            {
                return m_dropped;
            }

            void Line(_In_ std::wstring_view text)
            {
                if (m_writing)
                {
                    m_text += text;
                    m_text += L'\n';
                }
            }

            void Open(_In_ std::wstring_view name, _In_ XmlAttributes attributes = {})
            {
                if (m_writing)
                {
                    StartTag(name, attributes);
                    m_text += L">\n";
                    ++m_depth;
                }
            }

            void Close(_In_ std::wstring_view name)
            {
                if (m_writing)
                {
                    m_depth = m_depth > 0 ? m_depth - 1 : 0;
                    Indent();
                    m_text += L"</";
                    m_text += name;
                    m_text += L">\n";
                }
            }

            void Leaf(_In_ std::wstring_view name, _In_ std::wstring_view text, _In_ XmlAttributes attributes = {})
            {
                if (m_writing)
                {
                    StartTag(name, attributes);
                    m_text += L'>';
                    Escape(text);
                    m_text += L"</";
                    m_text += name;
                    m_text += L">\n";
                }
            }

            void Empty(_In_ std::wstring_view name, _In_ XmlAttributes attributes = {})
            {
                if (m_writing)
                {
                    StartTag(name, attributes);
                    m_text += L"/>\n";
                }
            }

        private:
            void Indent()
            {
                m_text.append(m_depth * 2, L' ');
            }

            void StartTag(_In_ std::wstring_view name, _In_ XmlAttributes attributes)
            {
                Indent();
                m_text += L'<';
                m_text += name;

                for (auto const& attribute : attributes)
                {
                    m_text += L' ';
                    m_text += attribute.Name;
                    m_text += L"=\"";
                    Escape(attribute.Value);
                    m_text += L'"';
                }
            }

            // XML 1.0 holds tab, line feed, carriage return and everything from space up, except
            // U+FFFE, U+FFFF and surrogates that aren't a pair. The rest is dropped and counted.
            void Escape(_In_ std::wstring_view text)
            {
                for (size_t i = 0; i < text.size(); ++i)
                {
                    auto const c = text[i];

                    switch (c)
                    {
                    case L'&': m_text += L"&amp;"; continue;
                    case L'<': m_text += L"&lt;"; continue;
                    case L'>': m_text += L"&gt;"; continue;
                    case L'"': m_text += L"&quot;"; continue;
                    case L'\'': m_text += L"&apos;"; continue;
                    case L'\t': m_text += L"&#9;"; continue;
                    case L'\n': m_text += L"&#10;"; continue;
                    case L'\r': m_text += L"&#13;"; continue;
                    default: break;
                    }

                    if (c < 0x20 || c == 0xFFFE || c == 0xFFFF)
                    {
                        ++m_dropped;
                    }
                    else if (c >= 0xD800 && c <= 0xDBFF)
                    {
                        if (i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
                        {
                            m_text += c;
                            m_text += text[i + 1];
                            ++i;
                        }
                        else
                        {
                            ++m_dropped;
                        }
                    }
                    else if (c >= 0xDC00 && c <= 0xDFFF)
                    {
                        ++m_dropped;
                    }
                    else
                    {
                        m_text += c;
                    }
                }
            }

            bool m_writing{ false };
            std::wstring m_text{};
            size_t m_depth{ 0 };
            size_t m_dropped{ 0 };
        };

        // Lengths in the file's divisions. The first pass folds every length it would write into
        // the step; the second writes each as a count of steps.
        class Units
        {
        public:
            Units() noexcept = default;

            explicit Units(_In_ int64_t step) noexcept :
                m_gathering{ false },
                m_step{ step }
            {
            }

            int64_t Step() const noexcept
            {
                return m_step;
            }

            std::wstring Of(_In_ int64_t ticks)
            {
                if (m_gathering)
                {
                    m_step = std::gcd(m_step, ticks);
                    return {};
                }

                return std::to_wstring(ticks / m_step);
            }

            std::wstring Divisions() const
            {
                return std::to_wstring(TicksPerQuarterNote / m_step);
            }

        private:
            bool m_gathering{ true };
            int64_t m_step{ TicksPerQuarterNote };
        };

        // A number with up to this many decimals and no trailing zeros.
        std::wstring Decimal(_In_ double value, _In_ int digits = 3)
        {
            auto text = std::format(L"{:.{}f}", std::isfinite(value) ? value : 0.0, digits);

            while (!text.empty() && text.back() == L'0')
            {
                text.pop_back();
            }

            if (!text.empty() && text.back() == L'.')
            {
                text.pop_back();
            }

            return text == L"-0" || text.empty() ? std::wstring{ L"0" } : text;
        }

        int Mod12(_In_ int value) noexcept
        {
            return ((value % 12) + 12) % 12;
        }

        int64_t FloorDivide(_In_ int64_t value, _In_ int64_t by) noexcept
        {
            auto const quotient = value / by;
            return (value % by != 0 && ((value < 0) != (by < 0))) ? quotient - 1 : quotient;
        }

        // ---------------------------------------------------------------- note values

        struct NoteValue
        {
            int64_t Ticks{ 0 };
            std::wstring_view Type{};
            uint8_t Dots{ 0 };
            bool Triplet{ false };
        };

        constexpr std::array<std::wstring_view, 13> NoteTypes
        {
            L"maxima", L"long", L"breve", L"whole", L"half", L"quarter", L"eighth",
            L"16th", L"32nd", L"64th", L"128th", L"256th", L"512th",
        };

        // Every note value a whole number of ticks long, longest first: plain from a maxima down to
        // a 256th, with up to three dots, and triplets from a maxima down to a 512th.
        std::vector<NoteValue> const& AllNoteValues()
        {
            static auto const values = []
            {
                std::vector<NoteValue> result{};

                // Twice each plain value, so a 512th (7.5 ticks) is a whole number too.
                int64_t doubled = TicksPerQuarterNote * 4 * 8 * 2;

                for (auto const type : NoteTypes)
                {
                    if (doubled % 2 == 0)
                    {
                        result.push_back(NoteValue{ doubled / 2, type, 0, false });

                        // A dot adds half of what came before it.
                        auto total = doubled;
                        auto add = doubled;

                        for (uint8_t dots = 1; dots <= 3 && add % 4 == 0; ++dots)
                        {
                            add /= 2;
                            total += add;
                            result.push_back(NoteValue{ total / 2, type, dots, false });
                        }
                    }

                    if (doubled % 3 == 0)
                    {
                        result.push_back(NoteValue{ doubled / 3, type, 0, true });
                    }

                    doubled /= 2;
                }

                std::stable_sort(result.begin(), result.end(), [](NoteValue const& a, NoteValue const& b)
                {
                    return a.Ticks > b.Ticks;
                });

                return result;
            }();

            return values;
        }

        constexpr int64_t SmallestPlainTicks = TicksPerQuarterNote / 64;
        constexpr int64_t SmallestTripletTicks = TicksPerQuarterNote / 192;

        // The note values that add up to a length, longest first, or nothing when none do.
        std::vector<NoteValue> NoteValuesFor(_In_ int64_t ticks)
        {
            std::vector<NoteValue> result{};
            auto const& values = AllNoteValues();

            for (auto const& value : values)
            {
                if (value.Ticks == ticks)
                {
                    result.push_back(value);
                    return result;
                }
            }

            bool const plain = ticks % SmallestPlainTicks == 0;

            if (!plain && ticks % SmallestTripletTicks != 0)
            {
                return result;
            }

            auto left = ticks;

            while (left > 0)
            {
                auto const fits = std::find_if(values.begin(), values.end(), [left, plain](NoteValue const& value)
                {
                    return value.Ticks <= left && (!plain || !value.Triplet);
                });

                if (fits == values.end())
                {
                    result.clear();
                    break;
                }

                result.push_back(*fits);
                left -= fits->Ticks;
            }

            return result;
        }

        // ---------------------------------------------------------------- pitch

        constexpr std::wstring_view Letters{ L"CDEFGAB" };
        constexpr std::array<int, 7> LetterPitchClasses{ 0, 2, 4, 5, 7, 9, 11 };
        constexpr std::wstring_view SharpOrder{ L"FCGDAEB" };
        constexpr std::wstring_view FlatOrder{ L"BEADGCF" };
        constexpr wchar_t SharpSign{ L'\u266F' };
        constexpr wchar_t FlatSign{ L'\u266D' };

        // The alteration a key signature gives a letter.
        int KeyAlteration(_In_ wchar_t letter, _In_ int fifths) noexcept
        {
            if (fifths > 0)
            {
                return SharpOrder.find(letter) < static_cast<size_t>(fifths) ? 1 : 0;
            }

            if (fifths < 0)
            {
                return FlatOrder.find(letter) < static_cast<size_t>(-fifths) ? -1 : 0;
            }

            return 0;
        }

        struct SpelledName
        {
            wchar_t Step{ L'C' };
            int Alter{ 0 };
        };

        // A name as the Key and chords row writes it: a letter, then sharps or flats.
        SpelledName ParseSpelledName(_In_ std::wstring_view name) noexcept
        {
            SpelledName result{};

            if (!name.empty() && Letters.find(name.front()) != std::wstring_view::npos)
            {
                result.Step = name.front();
            }

            for (size_t i = 1; i < name.size(); ++i)
            {
                result.Alter += name[i] == SharpSign ? 1 : name[i] == FlatSign ? -1 : 0;
            }

            return result;
        }

        int LetterPitchClass(_In_ wchar_t step) noexcept
        {
            auto const index = Letters.find(step);
            return index == std::wstring_view::npos ? 0 : LetterPitchClasses[index];
        }

        SpelledName SpellInKey(_In_ uint8_t pitchClass, _In_opt_ KeyChange const* key)
        {
            if (key == nullptr)
            {
                return ParseSpelledName(midiapp::NoteNameInKey(pitchClass, nullptr));
            }

            auto const musicKey = MusicKeyOf(*key);
            return ParseSpelledName(midiapp::NoteNameInKey(pitchClass, &musicKey));
        }

        // ---------------------------------------------------------------- keys

        struct KeyMark
        {
            int64_t Tick{ 0 };
            int Fifths{ 0 };
            std::wstring_view Mode{};
            bool Named{ true };
        };

        KeyMark KeyMarkOf(_In_ KeyChange const& key)
        {
            KeyMark mark{};
            mark.Tick = key.Tick;

            if (key.Scale == ScaleKind::Chromatic)
            {
                mark.Mode = L"none";
                return mark;
            }

            mark.Fifths = KeySignatureOf(key).Accidentals;

            switch (key.Scale)
            {
            case ScaleKind::Major: mark.Mode = L"major"; break;
            case ScaleKind::NaturalMinor: mark.Mode = L"minor"; break;
            case ScaleKind::Dorian: mark.Mode = L"dorian"; break;
            case ScaleKind::Phrygian: mark.Mode = L"phrygian"; break;
            case ScaleKind::Lydian: mark.Mode = L"lydian"; break;
            case ScaleKind::Mixolydian: mark.Mode = L"mixolydian"; break;
            case ScaleKind::MajorPentatonic: mark.Mode = L"major"; mark.Named = false; break;
            case ScaleKind::HarmonicMinor:
            case ScaleKind::MinorPentatonic:
            case ScaleKind::Blues:
            default: mark.Mode = L"minor"; mark.Named = false; break;
            }

            return mark;
        }

        // A language tag as xml:lang takes it: letters, then parts of letters and digits.
        bool IsLanguageTag(_In_ std::wstring_view tag) noexcept
        {
            if (tag.empty())
            {
                return false;
            }

            size_t partLength{ 0 };
            bool first{ true };

            for (auto const c : tag)
            {
                if (c == L'-')
                {
                    if (partLength == 0)
                    {
                        return false;
                    }

                    partLength = 0;
                    first = false;
                    continue;
                }

                bool const letter = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
                bool const digit = c >= L'0' && c <= L'9';

                if (!(letter || (!first && digit)) || ++partLength > 8)
                {
                    return false;
                }
            }

            return partLength > 0;
        }
    }

    _Use_decl_annotations_
    MusicXmlPitch SpellMusicXmlPitch(uint8_t number, KeyChange const* key)
    {
        auto const fifths = key != nullptr && key->Scale != ScaleKind::Chromatic ? KeySignatureOf(*key).Accidentals : 0;
        auto const pitchClass = static_cast<uint8_t>(number % 12);

        SpelledName spelled{};
        bool found{ false };

        // The key signature's letters first, so G♭ major spells B as C♭.
        for (size_t i = 0; i < Letters.size() && !found; ++i)
        {
            auto const alter = KeyAlteration(Letters[i], fifths);

            if (Mod12(LetterPitchClasses[i] + alter) == pitchClass)
            {
                spelled = SpelledName{ Letters[i], alter };
                found = true;
            }
        }

        if (!found)
        {
            spelled = SpellInKey(pitchClass, key);
        }

        MusicXmlPitch pitch{};
        pitch.Step = spelled.Step;
        pitch.Alter = static_cast<int8_t>(spelled.Alter);
        pitch.Octave = static_cast<int32_t>(FloorDivide(static_cast<int64_t>(number) - LetterPitchClass(spelled.Step) - spelled.Alter, 12) - 1);
        return pitch;
    }

    _Use_decl_annotations_
    MusicXmlChordKind MusicXmlChordKindOf(ChordType type)
    {
        using enum MusicXmlDegreeType;

        switch (type)
        {
        case ChordType::Major: return { L"major", {} };
        case ChordType::Minor: return { L"minor", {} };
        case ChordType::Seventh: return { L"dominant", {} };
        case ChordType::Major7: return { L"major-seventh", {} };
        case ChordType::Minor7: return { L"minor-seventh", {} };
        case ChordType::Diminished: return { L"diminished", {} };
        case ChordType::Sus4: return { L"suspended-fourth", {} };
        case ChordType::Sus2: return { L"suspended-second", {} };
        case ChordType::Sixth: return { L"major-sixth", {} };
        case ChordType::Minor6: return { L"minor-sixth", {} };
        case ChordType::Ninth: return { L"dominant-ninth", {} };
        case ChordType::Major9: return { L"major-ninth", {} };
        case ChordType::Minor9: return { L"minor-ninth", {} };
        case ChordType::Add9: return { L"major", { { 9, 0, Add } } };
        case ChordType::Augmented: return { L"augmented", {} };
        case ChordType::Diminished7: return { L"diminished-seventh", {} };
        case ChordType::HalfDiminished: return { L"half-diminished", {} };
        // Keep the seventh in the base kind; music21 10.5.2 reads an added unaltered seventh as major.
        case ChordType::SeventhSus4: return { L"dominant", { { 3, 0, Subtract }, { 4, 0, Add } } };
        case ChordType::Eleventh: return { L"dominant-11th", { { 3, 0, Subtract } } };
        case ChordType::Thirteenth: return { L"dominant-13th", { { 11, 0, Subtract } } };
        case ChordType::SeventhSus2: return { L"dominant", { { 3, 0, Subtract }, { 2, 0, Add } } };
        case ChordType::MinorAdd9: return { L"minor", { { 9, 0, Add } } };
        case ChordType::SeventhFlat5: return { L"dominant", { { 5, -1, Alter } } };
        case ChordType::MinorMajor7: return { L"major-minor", {} };
        case ChordType::MajorFlat5: return { L"major", { { 5, -1, Alter } } };
        case ChordType::DiminishedMajor7: return { L"diminished", { { 7, 1, Add } } };
        case ChordType::Major7Flat5: return { L"major-seventh", { { 5, -1, Alter } } };
        case ChordType::Augmented7: return { L"augmented-seventh", {} };
        case ChordType::AugmentedMajor7: return { L"augmented", { { 7, 1, Add } } };
        case ChordType::SixNine: return { L"major-sixth", { { 9, 0, Add } } };
        case ChordType::MinorSixNine: return { L"minor-sixth", { { 9, 0, Add } } };
        case ChordType::MinorMajor9: return { L"major-minor", { { 9, 0, Add } } };
        case ChordType::Major11: return { L"major-11th", {} };
        case ChordType::Major13: return { L"major-13th", { { 11, 0, Subtract } } };
        case ChordType::Minor11: return { L"minor-11th", {} };
        case ChordType::Minor13: return { L"minor-13th", { { 11, 0, Subtract } } };
        case ChordType::Power: return { L"power", {} };
        default: return { L"other", {} };
        }
    }

    namespace
    {
        // ---------------------------------------------------------------- the score

        constexpr uint8_t DrumChannel{ 9 };

        // Measures over all parts. A thousand tracks of ten thousand bars is past what a reader
        // opens.
        constexpr size_t MaximumScoreCells{ 2000000 };

        // A ramp steps no closer than a MIDI clock, and in no more than 4096 steps, as a Standard
        // MIDI File export steps it.
        constexpr int64_t RampStepTicks{ TicksPerQuarterNote / 24 };
        constexpr int64_t MaximumRampSteps{ 4096 };

        struct ScoreInstrument
        {
            std::wstring Name{};
            uint8_t Channel{ 0 };
            std::optional<uint8_t> Unpitched{};
            TrackSound Sound{};
            std::optional<uint8_t> Volume{};
            std::optional<uint8_t> Pan{};
        };

        struct ScoreNote
        {
            int64_t Start{ 0 };
            int64_t End{ 0 };
            uint8_t Channel{ 0 };
            uint8_t Number{ 0 };
            uint16_t Velocity{ 0 };
            uint16_t Release{ 0 };
            bool Attribute{ false };
            size_t Instrument{ 0 };

            // As written: the pitch, or a drum's place on the staff.
            MusicXmlPitch Pitch{};
        };

        enum class LyricExtend : uint8_t
        {
            None = 0,
            Start = 1,
            Continue = 2,
            Stop = 3,
        };

        struct ScoreLyric
        {
            bool HasText{ false };
            std::wstring_view Text{};
            std::wstring_view Syllabic{};
            LyricExtend Extend{ LyricExtend::None };
            LyricEnd End{ LyricEnd::None };

            // The lyric's number: 1 for the main words, then each other set of words in order.
            size_t Number{ 1 };

            // As xml:lang, when it's a tag xml:lang takes.
            std::wstring_view Language{};
        };

        // Notes that start and end together: one chord, in one voice.
        struct NoteGroup
        {
            int64_t Start{ 0 };
            int64_t End{ 0 };
            std::vector<size_t> Notes{};
            size_t Voice{ 1 };

            // At most one for each lyric number, lowest number first.
            std::vector<ScoreLyric> Lyrics{};
        };

        enum class ItemKind : uint8_t
        {
            Rehearsal = 0,
            Tempo = 1,
            HiddenTempo = 2,
            Words = 3,
            Loose = 4,
            Chord = 5,
            NoChord = 6,
        };

        struct ScoreItem
        {
            int64_t Tick{ 0 };
            ItemKind Kind{ ItemKind::Words };
            std::wstring_view Text{};
            double BeatsPerMinute{ 0.0 };
            ChordEvent const* Chord{ nullptr };

            // A loose syllable's language, as xml:lang.
            std::wstring_view Language{};
        };

        int ItemOrder(_In_ ItemKind kind) noexcept
        {
            return kind == ItemKind::NoChord ? static_cast<int>(ItemKind::Chord) : static_cast<int>(kind);
        }

        // A hidden tempo step doesn't break a rest: it only changes the speed.
        bool SplitsRests(_In_ ItemKind kind) noexcept
        {
            return kind != ItemKind::HiddenTempo;
        }

        struct ScorePart
        {
            Track const* Source{ nullptr };
            bool Percussion{ false };
            std::vector<ScoreInstrument> Instruments{};
            std::vector<ScoreNote> Notes{};

            // Sorted by start, the longest first.
            std::vector<NoteGroup> Groups{};

            // The groups of each voice, voice 1 first, in order.
            std::vector<std::vector<size_t>> Voices{};

            bool OctaveUp{ false };
            bool BassClef{ false };

            // Sorted by tick, then kind.
            std::vector<ScoreItem> Items{};
        };

        struct ScoreMeasure
        {
            int64_t Start{ 0 };
            int64_t End{ 0 };
            MeterChange Meter{};
            bool TimeChange{ false };
        };

        struct Score
        {
            std::vector<ScorePart> Parts{};
            std::vector<ScoreMeasure> Measures{};

            // The keys pitched parts show, the first at tick 0. Empty without a Key and chords row.
            std::vector<KeyMark> Keys{};

            // Where the last measure ends.
            int64_t End{ 0 };

            // The lyrics' language, when it's a tag xml:lang takes.
            std::wstring_view LyricLanguage{};
        };

        // ---------------------------------------------------------------- reading the tracks

        void CollectTracks(
            _In_ std::vector<Track> const& tracks,
            _In_ std::vector<std::wstring> const& ids,
            _In_ bool all,
            _Inout_ std::vector<Track const*>& result)
        {
            for (auto const& track : tracks)
            {
                bool const listed = all || std::find(ids.begin(), ids.end(), track.Id) != ids.end();

                if (track.IsFolder)
                {
                    CollectTracks(track.Children, ids, listed, result);
                }
                else if (listed)
                {
                    result.push_back(&track);
                }
            }
        }

        struct RenderBudget
        {
            size_t PassesLeft{ MaximumRenderedPasses };
            size_t Rendered{ 0 };

            // Where the first render that stopped early stopped. The score ends before it.
            int64_t Cut{ std::numeric_limits<int64_t>::max() };
        };

        // Each placement on its own, so a render that stops early says where, and the score can end
        // there instead of leaving a hole.
        std::vector<RenderedMessage> RenderPlacements(_In_ Sequence const& sequence, _In_ Track const& track, _Inout_ RenderBudget& budget)
        {
            std::vector<RenderedMessage> messages{};

            auto alone = track;
            alone.Timeline.clear();
            alone.Lanes.clear();
            alone.Children.clear();

            RenderOptions options{};
            options.Lanes = false;
            options.PassesLeft = &budget.PassesLeft;

            for (auto const& placement : track.Timeline)
            {
                auto const clip = FindClip(sequence, placement.ClipId);

                if (clip == nullptr || clip->Length <= 0)
                {
                    continue;
                }

                if (budget.Rendered >= MaximumRenderedMessages)
                {
                    budget.Cut = std::min(budget.Cut, placement.Tick);
                    continue;
                }

                alone.Timeline.assign(1, placement);
                options.MaximumMessages = MaximumRenderedMessages - budget.Rendered;

                auto const before = messages.size();
                auto const passesBefore = budget.PassesLeft;

                RenderTrack(sequence, alone, 0, std::numeric_limits<int64_t>::max(), messages, options);

                auto const added = messages.size() - before;
                auto const passes = static_cast<int64_t>(passesBefore - budget.PassesLeft);
                budget.Rendered += added;

                // A placement before tick 0 renders from the first pass that reaches it.
                auto const firstStart = placement.Tick + (placement.Tick < 0 ? -placement.Tick / clip->Length : 0) * clip->Length;
                auto const end = placement.Tick + (placement.Length > 0 ? placement.Length : clip->Length);

                if (added >= options.MaximumMessages)
                {
                    budget.Cut = std::min(budget.Cut, clip->Loop && passes > 0 ? firstStart + (passes - 1) * clip->Length : placement.Tick);
                }
                else if (clip->Loop && budget.PassesLeft == 0 && firstStart + passes * clip->Length < end)
                {
                    budget.Cut = std::min(budget.Cut, firstStart + passes * clip->Length);
                }
            }

            return messages;
        }

        // The notes in the rendered messages, on the track's channels. A note off ends the oldest
        // note of its number still sounding.
        void ReadNotes(
            _Inout_ std::vector<RenderedMessage>& messages,
            _In_ Track const& track,
            _Inout_ std::vector<ScoreNote>& notes,
            _Inout_ MusicXmlLeftOut& leftOut)
        {
            struct NoteEvent
            {
                int64_t Tick{ 0 };
                bool On{ false };
                uint8_t Channel{ 0 };
                uint8_t Number{ 0 };
                uint16_t Velocity{ 0 };
                bool Attribute{ false };
            };

            std::vector<NoteEvent> events{};
            events.reserve(messages.size());

            for (auto& message : messages)
            {
                ApplyDestination(track.Destination, message.Words, message.WordCount);

                auto const word = message.Words[0];
                auto const type = word >> 28;
                auto const status = (word >> 20) & 0xF;

                if (message.WordCount == 0 || (type != 2 && type != 4) || (status != 8 && status != 9))
                {
                    ++leftOut.SkippedMessages;
                    continue;
                }

                NoteEvent event{};
                event.Tick = message.Tick;
                event.Channel = static_cast<uint8_t>((word >> 16) & 0xF);
                event.Number = static_cast<uint8_t>((word >> 8) & 0x7F);

                if (type == 4)
                {
                    event.On = status == 9;
                    event.Velocity = static_cast<uint16_t>(message.Words[1] >> 16);
                    event.Attribute = (word & 0xFF) != 0;
                }
                else
                {
                    auto const velocity = word & 0x7F;
                    event.On = status == 9 && velocity != 0;
                    event.Velocity = static_cast<uint16_t>(ScaleUp(velocity, 7, 16));
                }

                events.push_back(event);
            }

            std::stable_sort(events.begin(), events.end(), [](NoteEvent const& a, NoteEvent const& b)
            {
                return a.Tick != b.Tick ? a.Tick < b.Tick : (!a.On && b.On);
            });

            std::map<uint16_t, std::deque<size_t>> sounding{};
            int64_t last{ 0 };
            auto const first = notes.size();

            for (auto const& event : events)
            {
                last = std::max(last, event.Tick);
                auto& queue = sounding[static_cast<uint16_t>((event.Channel << 7) | event.Number)];

                if (event.On)
                {
                    ScoreNote note{};
                    note.Start = event.Tick;
                    note.End = event.Tick + 1;
                    note.Channel = event.Channel;
                    note.Number = event.Number;
                    note.Velocity = event.Velocity;
                    note.Attribute = event.Attribute;

                    queue.push_back(notes.size());
                    notes.push_back(note);
                }
                else if (!queue.empty())
                {
                    auto& note = notes[queue.front()];
                    queue.pop_front();

                    note.End = std::max(event.Tick, note.Start + 1);
                    note.Release = event.Velocity;
                }
            }

            for (auto const& [key, queue] : sounding)
            {
                for (auto const index : queue)
                {
                    notes[index].End = std::max(last, notes[index].Start + 1);
                }
            }

            // Before the score starts there's nowhere to write them.
            notes.erase(std::remove_if(notes.begin() + static_cast<ptrdiff_t>(first), notes.end(), [](ScoreNote const& note)
            {
                return note.Start < 0;
            }), notes.end());
        }

        bool IsPercussionPart(_In_ Track const& track, _In_ std::vector<ScoreNote> const& notes) noexcept
        {
            switch (track.Notation)
            {
            case TrackNotation::Pitched: return false;
            case TrackNotation::Percussion: return true;
            default: break;
            }

            if (!notes.empty())
            {
                return std::all_of(notes.begin(), notes.end(), [](ScoreNote const& note) { return note.Channel == DrumChannel; });
            }

            return track.Destination.Channel == static_cast<int8_t>(DrumChannel);
        }

        // What the start-up messages set on each channel: the sound, the volume and the pan.
        struct ChannelSetup
        {
            std::vector<ClipEvent> Sound{};
            std::optional<uint8_t> Volume{};
            std::optional<uint8_t> Pan{};

            size_t Count() const noexcept
            {
                return Sound.size() + (Volume ? 1 : 0) + (Pan ? 1 : 0);
            }
        };

        std::map<uint8_t, ChannelSetup> ReadStartup(_In_ Track const& track, _Inout_ MusicXmlLeftOut& leftOut)
        {
            std::map<uint8_t, ChannelSetup> setups{};

            for (auto message : track.Startup)
            {
                ApplyDestination(track.Destination, message.Words, message.WordCount);

                auto const word = message.Words[0];
                auto const type = word >> 28;

                if (message.WordCount == 0 || (type != 2 && type != 4))
                {
                    ++leftOut.SkippedStartupMessages;
                    continue;
                }

                auto const channel = static_cast<uint8_t>((word >> 16) & 0xF);

                if (IsSoundMessage(message))
                {
                    setups[channel].Sound.push_back(message);
                    continue;
                }

                auto const status = (word >> 20) & 0xF;
                auto const index = (word >> 8) & 0x7F;

                if (status == 0xB && (index == 7 || index == 10))
                {
                    auto const value = static_cast<uint8_t>(type == 2 ? (word & 0x7F) : ScaleDown(message.Words[1], 32, 7));
                    auto& setup = setups[channel];
                    (index == 7 ? setup.Volume : setup.Pan) = value;
                    continue;
                }

                ++leftOut.SkippedStartupMessages;
            }

            return setups;
        }

        std::wstring DrumNameOf(_In_ uint8_t number, _In_ std::vector<DrumName> const& names)
        {
            auto const found = std::find_if(names.begin(), names.end(), [number](DrumName const& name)
            {
                return name.Number == number && !name.Name.empty();
            });

            return found != names.end() ? found->Name : std::to_wstring(number);
        }

        // One instrument for each channel a pitched part plays, or for each drum on each channel a
        // percussion part plays, with the sound, volume and pan the channel starts with.
        void AddInstruments(
            _Inout_ ScorePart& part,
            _In_ std::map<uint8_t, ChannelSetup> const& setups,
            _In_ std::vector<DrumName> const& drumNames,
            _Inout_ MusicXmlLeftOut& leftOut)
        {
            auto const& track = *part.Source;
            std::map<uint16_t, size_t> index{};

            for (auto const& note : part.Notes)
            {
                index.emplace(static_cast<uint16_t>(part.Percussion ? ((note.Channel << 7) | note.Number) : (note.Channel << 7)), 0);
            }

            if (index.empty() && !part.Percussion)
            {
                for (auto const& [channel, setup] : setups)
                {
                    index.emplace(static_cast<uint16_t>(channel << 7), 0);
                }

                if (index.empty() && track.Destination.Channel >= 0)
                {
                    index.emplace(static_cast<uint16_t>((track.Destination.Channel & 0xF) << 7), 0);
                }
            }

            std::set<uint8_t> channels{};

            for (auto& [key, instrumentIndex] : index)
            {
                ScoreInstrument instrument{};
                instrument.Channel = static_cast<uint8_t>(key >> 7);

                if (part.Percussion)
                {
                    instrument.Unpitched = static_cast<uint8_t>(key & 0x7F);
                    instrument.Name = DrumNameOf(*instrument.Unpitched, drumNames);
                }
                else
                {
                    instrument.Name = track.Name;
                }

                if (auto const setup = setups.find(instrument.Channel); setup != setups.end())
                {
                    instrument.Sound = StartupSound(setup->second.Sound);
                    instrument.Volume = setup->second.Volume;
                    instrument.Pan = setup->second.Pan;
                }

                channels.insert(instrument.Channel);
                instrumentIndex = part.Instruments.size();
                part.Instruments.push_back(std::move(instrument));
            }

            for (auto const& [channel, setup] : setups)
            {
                if (!channels.contains(channel))
                {
                    leftOut.SkippedStartupMessages += setup.Count();
                }
            }

            for (auto& note : part.Notes)
            {
                note.Instrument = index[static_cast<uint16_t>(part.Percussion ? ((note.Channel << 7) | note.Number) : (note.Channel << 7))];
            }
        }

        // Spells a pitched part's notes in the key at each, and decides where the part is written.
        void SpellPart(_Inout_ ScorePart& part, _In_opt_ HarmonyTrack const* harmony, _Inout_ MusicXmlLeftOut& leftOut)
        {
            if (part.Percussion)
            {
                for (auto& note : part.Notes)
                {
                    note.Pitch = SpellMusicXmlPitch(note.Number, nullptr);
                }

                return;
            }

            int32_t lowest{ std::numeric_limits<int32_t>::max() };
            int32_t highest{ std::numeric_limits<int32_t>::min() };

            for (auto& note : part.Notes)
            {
                note.Pitch = SpellMusicXmlPitch(note.Number, harmony != nullptr ? KeyAt(*harmony, note.Start) : nullptr);
                lowest = std::min(lowest, note.Pitch.Octave);
                highest = std::max(highest, note.Pitch.Octave);
            }

            if (part.Notes.empty() || lowest >= 0)
            {
                return;
            }

            // A score's octaves run from 0 to 9. Written an octave up, the part reaches down to
            // octave -1 as long as nothing needs octave 9.
            int32_t floor{ 0 };

            if (highest <= 8)
            {
                part.OctaveUp = true;
                ++leftOut.PartsWrittenOctaveUp;
                floor = -1;
            }

            auto const before = part.Notes.size();

            part.Notes.erase(std::remove_if(part.Notes.begin(), part.Notes.end(), [floor](ScoreNote const& note)
            {
                return note.Pitch.Octave < floor;
            }), part.Notes.end());

            leftOut.NotesOutOfRange += before - part.Notes.size();
        }

        // Groups the notes into chords and the chords into voices. Voice 1 takes the longest chord
        // at each start, and every chord takes the lowest voice that's free when it starts.
        void GroupNotes(_Inout_ ScorePart& part, _Inout_ MusicXmlLeftOut& leftOut)
        {
            std::vector<size_t> order(part.Notes.size());
            std::iota(order.begin(), order.end(), size_t{ 0 });

            std::stable_sort(order.begin(), order.end(), [&notes = part.Notes](size_t a, size_t b)
            {
                auto const& x = notes[a];
                auto const& y = notes[b];

                if (x.Start != y.Start)
                {
                    return x.Start < y.Start;
                }

                if (x.End != y.End)
                {
                    return x.End > y.End;
                }

                return x.Number < y.Number;
            });

            for (auto const index : order)
            {
                auto const& note = part.Notes[index];

                if (part.Groups.empty() || part.Groups.back().Start != note.Start || part.Groups.back().End != note.End)
                {
                    NoteGroup group{};
                    group.Start = note.Start;
                    group.End = note.End;
                    part.Groups.push_back(std::move(group));
                }

                part.Groups.back().Notes.push_back(index);
            }

            std::vector<int64_t> voiceEnds{};

            for (size_t g = 0; g < part.Groups.size(); ++g)
            {
                auto& group = part.Groups[g];
                auto const freeVoice = std::find_if(voiceEnds.begin(), voiceEnds.end(), [&group](int64_t end) { return end <= group.Start; });
                auto const voice = static_cast<size_t>(freeVoice - voiceEnds.begin());

                if (freeVoice == voiceEnds.end())
                {
                    voiceEnds.push_back(group.End);
                    part.Voices.emplace_back();
                }
                else
                {
                    *freeVoice = group.End;
                }

                group.Voice = voice + 1;
                part.Voices[voice].push_back(g);
            }

            if (part.Voices.size() > MusicXmlReadableVoices)
            {
                ++leftOut.CrowdedParts;
            }

            int64_t total{ 0 };

            for (auto const& note : part.Notes)
            {
                total += note.Number + (part.OctaveUp ? 12 : 0);
            }

            part.BassClef = !part.Percussion && !part.Notes.empty() && total < 60 * static_cast<int64_t>(part.Notes.size());
        }

        bool LosesDetail(_In_ uint16_t velocity) noexcept
        {
            return ScaleUp(ScaleDown(velocity, 16, 7), 7, 16) != velocity;
        }

        // ---------------------------------------------------------------- lyrics

        // The chord starting at a tick in the lowest voice with no lyric of this number yet, or none.
        NoteGroup* FreeGroupAt(_Inout_ ScorePart& part, _In_ int64_t tick, _In_ size_t number)
        {
            auto group = std::lower_bound(part.Groups.begin(), part.Groups.end(), tick, [](NoteGroup const& g, int64_t at) { return g.Start < at; });
            NoteGroup* best{ nullptr };

            for (; group != part.Groups.end() && group->Start == tick; ++group)
            {
                bool const taken = std::any_of(group->Lyrics.begin(), group->Lyrics.end(),
                    [number](ScoreLyric const& lyric) { return lyric.Number == number; });

                if (!taken && (best == nullptr || group->Voice < best->Voice))
                {
                    best = &*group;
                }
            }

            return best;
        }

        // Each syllable on the chord that starts where it's sung, and each empty syllable after
        // one (a melisma) as the line that holds it.
        void PlaceLyrics(
            _In_ std::vector<Lyric> const& syllables,
            _In_ std::wstring_view language,
            _In_ size_t number,
            _Inout_ ScorePart& part,
            _In_ int64_t end,
            _Inout_ MusicXmlLeftOut& leftOut)
        {
            std::vector<Lyric const*> sung{};

            for (auto const& syllable : syllables)
            {
                if (syllable.Tick >= 0 && syllable.Tick < end)
                {
                    sung.push_back(&syllable);

                    if (!syllable.Ruby.empty())
                    {
                        ++leftOut.RubyLeftOut;
                    }
                }
            }

            bool previousEnded{ true };
            size_t i{ 0 };

            while (i < sung.size())
            {
                auto const& syllable = *sung[i];

                if (syllable.Text.empty())
                {
                    // A melisma with no syllable before it.
                    ++leftOut.LooseSyllables;
                    ++i;
                    continue;
                }

                auto lineEnd = syllable.End;
                auto next = i + 1;

                for (; next < sung.size() && sung[next]->Text.empty(); ++next)
                {
                    if (lineEnd == LyricEnd::None)
                    {
                        lineEnd = sung[next]->End;
                    }
                }

                bool const ends = lineEnd != LyricEnd::None || next == sung.size();

                std::wstring_view syllabic{};

                if (previousEnded)
                {
                    syllabic = ends ? L"single" : L"begin";
                }
                else
                {
                    syllabic = ends ? L"end" : L"middle";
                }

                previousEnded = ends;

                auto const add = [number, language](NoteGroup& group, ScoreLyric lyric) -> ScoreLyric*
                {
                    lyric.Number = number;
                    lyric.Language = language;
                    auto const at = std::upper_bound(group.Lyrics.begin(), group.Lyrics.end(), number,
                        [](size_t n, ScoreLyric const& other) { return n < other.Number; });
                    return &*group.Lyrics.insert(at, lyric);
                };

                auto const head = FreeGroupAt(part, syllable.Tick, number);
                ScoreLyric* headLyric{ nullptr };

                if (head == nullptr)
                {
                    ScoreItem loose{ syllable.Tick, ItemKind::Loose, syllable.Text };
                    loose.Language = language;
                    part.Items.push_back(loose);
                    ++leftOut.LooseSyllables;
                }
                else
                {
                    headLyric = add(*head, ScoreLyric{ true, syllable.Text, syllabic, LyricExtend::None, lineEnd });
                }

                ScoreLyric* lastHeld{ nullptr };

                for (auto held = i + 1; held < next; ++held)
                {
                    auto const group = head != nullptr ? FreeGroupAt(part, sung[held]->Tick, number) : nullptr;

                    if (group == nullptr)
                    {
                        ++leftOut.LooseSyllables;
                    }
                    else
                    {
                        lastHeld = add(*group, ScoreLyric{ false, {}, {}, LyricExtend::Continue, LyricEnd::None });
                    }
                }

                if (lastHeld != nullptr && headLyric != nullptr)
                {
                    lastHeld->Extend = LyricExtend::Stop;
                    headLyric->Extend = LyricExtend::Start;
                }

                i = next;
            }
        }

        // ---------------------------------------------------------------- building the score

        void AddMeasures(_In_ Sequence const& sequence, _In_ int64_t end, _Inout_ Score& score, _Inout_ MusicXmlLeftOut& leftOut)
        {
            int64_t tick{ 0 };

            while (score.Measures.empty() || tick < end)
            {
                if (score.Measures.size() >= static_cast<size_t>(MaximumMusicXmlMeasures))
                {
                    leftOut.CutShort = true;
                    break;
                }

                ScoreMeasure measure{};
                measure.Start = tick;
                measure.Meter = MeterAtTick(sequence.Meter, tick);
                measure.End = tick + std::max<int64_t>(1, TicksPerBar(measure.Meter));

                // A meter change that isn't on a barline ends the bar early.
                for (auto const& change : sequence.Meter)
                {
                    if (change.Tick > tick)
                    {
                        measure.End = std::min(measure.End, change.Tick);
                        break;
                    }
                }

                measure.TimeChange = score.Measures.empty() ||
                    score.Measures.back().Meter.Numerator != measure.Meter.Numerator ||
                    score.Measures.back().Meter.Denominator != measure.Meter.Denominator;

                score.Measures.push_back(measure);
                tick = measure.End;
            }
        }

        // Ends the score at the last measure ending by a tick.
        void EndScoreBy(_Inout_ Score& score, _In_ int64_t tick, _Inout_ MusicXmlLeftOut& leftOut)
        {
            leftOut.CutShort = true;

            while (score.Measures.size() > 1 && score.Measures.back().End > tick)
            {
                score.Measures.pop_back();
            }
        }

        void AddTempo(_In_ Sequence const& sequence, _Inout_ Score& score, _Inout_ MusicXmlLeftOut& leftOut)
        {
            auto& items = score.Parts.front().Items;
            auto const& tempo = sequence.Tempo;
            TempoMap const map{ tempo };
            size_t stepsLeft{ MaximumMusicXmlTempoSteps };

            for (size_t i = 0; i < tempo.size(); ++i)
            {
                auto const& point = tempo[i];

                // Of points on the same tick, the last is the one that plays.
                if (point.Tick < 0 || point.Tick >= score.End || (i + 1 < tempo.size() && tempo[i + 1].Tick == point.Tick))
                {
                    continue;
                }

                items.push_back(ScoreItem{ point.Tick, ItemKind::Tempo, {}, point.BeatsPerMinute });

                if (!point.RampToNext || i + 1 >= tempo.size())
                {
                    continue;
                }

                auto const span = tempo[i + 1].Tick - point.Tick;
                auto const step = std::max(RampStepTicks, (span / MaximumRampSteps + RampStepTicks - 1) / RampStepTicks * RampStepTicks);
                auto const steps = static_cast<size_t>((span - 1) / step);

                if (steps > stepsLeft)
                {
                    ++leftOut.TempoRampsAsJumps;
                    continue;
                }

                ++leftOut.TempoRamps;
                stepsLeft -= steps;

                for (size_t k = 1; k <= steps; ++k)
                {
                    auto const at = point.Tick + static_cast<int64_t>(k) * step;

                    if (at >= score.End)
                    {
                        break;
                    }

                    items.push_back(ScoreItem{ at, ItemKind::HiddenTempo, {}, map.BeatsPerMinuteAtTick(at) });
                }
            }
        }

        void AddKeys(_In_ HarmonyTrack const& harmony, _Inout_ Score& score, _Inout_ MusicXmlLeftOut& leftOut)
        {
            if (harmony.Keys.empty())
            {
                return;
            }

            auto first = KeyMarkOf(*KeyAt(harmony, 0));
            first.Tick = 0;
            score.Keys.push_back(first);

            for (size_t i = 0; i < harmony.Keys.size(); ++i)
            {
                auto const& key = harmony.Keys[i];

                if (key.Tick <= 0 || key.Tick >= score.End || (i + 1 < harmony.Keys.size() && harmony.Keys[i + 1].Tick == key.Tick))
                {
                    continue;
                }

                auto const mark = KeyMarkOf(key);

                if (mark.Fifths != score.Keys.back().Fifths || mark.Mode != score.Keys.back().Mode)
                {
                    score.Keys.push_back(mark);
                }
            }

            if (std::any_of(score.Parts.begin(), score.Parts.end(), [](ScorePart const& part) { return !part.Percussion; }))
            {
                for (auto const& mark : score.Keys)
                {
                    leftOut.KeyScalesNotNamed += mark.Named ? 0 : 1;
                }
            }
        }

        void AddChords(_In_ HarmonyTrack const& harmony, _Inout_ ScorePart& part, _In_ int64_t end)
        {
            auto const& chords = harmony.Chords;

            for (size_t i = 0; i < chords.size(); ++i)
            {
                auto const& chord = chords[i];

                if (chord.Tick < 0 || chord.Tick >= end)
                {
                    continue;
                }

                part.Items.push_back(ScoreItem{ chord.Tick, ItemKind::Chord, {}, 0.0, &chord });

                auto const chordEnd = chord.Tick + chord.Length;

                if (chordEnd > chord.Tick && chordEnd < end && (i + 1 >= chords.size() || chords[i + 1].Tick != chordEnd))
                {
                    part.Items.push_back(ScoreItem{ chordEnd, ItemKind::NoChord });
                }
            }
        }

        void AddTags(_In_ std::vector<Tag> const& tags, _In_ ItemKind kind, _Inout_ ScorePart& part, _In_ int64_t end)
        {
            for (auto const& tag : tags)
            {
                if (tag.Tick >= 0 && tag.Tick < end)
                {
                    part.Items.push_back(ScoreItem{ tag.Tick, kind, tag.Text });
                }
            }
        }

        int64_t AfterTag(_In_ std::vector<Tag> const& tags) noexcept
        {
            int64_t end{ 0 };

            for (auto const& tag : tags)
            {
                end = std::max(end, tag.Tick + 1);
            }

            return end;
        }

        Score BuildScore(
            _In_ Sequence const& sequence,
            _In_ std::vector<Track const*> const& tracks,
            _In_ MusicXmlText const& text,
            _Inout_ MusicXmlLeftOut& leftOut)
        {
            Score score{};
            RenderBudget budget{};
            HarmonyTrack const* const harmony = sequence.Harmony ? &*sequence.Harmony : nullptr;
            std::set<std::wstring_view> clipsSeen{};
            int64_t end{ 0 };

            for (auto const track : tracks)
            {
                ScorePart part{};
                part.Source = track;

                auto messages = RenderPlacements(sequence, *track, budget);
                ReadNotes(messages, *track, part.Notes, leftOut);
                messages = {};

                leftOut.SkippedLanes += track->Lanes.size();

                for (auto const& placement : track->Timeline)
                {
                    if (auto const clip = FindClip(sequence, placement.ClipId); clip != nullptr && clipsSeen.insert(clip->Id).second)
                    {
                        leftOut.SkippedLanes += clip->Lanes.size();
                    }
                }

                part.Percussion = IsPercussionPart(*track, part.Notes);
                AddInstruments(part, ReadStartup(*track, leftOut), text.DrumNames, leftOut);

                for (auto const& note : part.Notes)
                {
                    end = std::max(end, note.End);
                }

                end = std::max({ end, TrackEndTick(sequence, *track), AfterTag(track->Tags) });

                SpellPart(part, harmony, leftOut);
                score.Parts.push_back(std::move(part));
            }

            if (score.Parts.empty())
            {
                score.Parts.emplace_back();
            }

            // The part that sings, and the part the chord symbols go on.
            std::optional<size_t> lyricPart{};

            // Each set of words written, by its number in LyricStreamSyllables, and the part that
            // sings it. Only the main words unless every set was asked for.
            std::vector<std::pair<size_t, size_t>> lyricParts{};

            if (sequence.Lyrics && !sequence.Lyrics->Syllables.empty())
            {
                auto const& lyrics = *sequence.Lyrics;
                auto const streams = text.AllLyricStreams ? LyricStreamCount(lyrics) : 1;

                for (size_t stream = 0; stream < streams; ++stream)
                {
                    auto const& syllables = LyricStreamSyllables(lyrics, stream);
                    auto const singerId = stream == 0 ? lyrics.TrackId : LyricSingerTrackId(sequence, lyrics, stream);

                    if (syllables.empty())
                    {
                        continue;
                    }

                    auto const singer = std::find_if(score.Parts.begin(), score.Parts.end(), [&singerId](ScorePart const& part)
                    {
                        return part.Source != nullptr && part.Source->Id == singerId;
                    });

                    std::optional<size_t> partIndex{};

                    if (singer != score.Parts.end())
                    {
                        partIndex = static_cast<size_t>(singer - score.Parts.begin());
                    }
                    else if (!singerId.empty() && FindTrack(sequence, singerId) != nullptr)
                    {
                        leftOut.LyricsNotExported += syllables.size();
                    }
                    else
                    {
                        partIndex = 0;
                    }

                    if (!partIndex)
                    {
                        continue;
                    }

                    if (stream == 0)
                    {
                        lyricPart = partIndex;

                        if (IsLanguageTag(lyrics.Language))
                        {
                            score.LyricLanguage = lyrics.Language;
                        }
                    }

                    lyricParts.emplace_back(stream, *partIndex);

                    for (auto const& syllable : syllables)
                    {
                        end = std::max(end, syllable.Tick + 1);
                    }
                }
            }

            auto const harmonyPart = lyricPart.value_or(0);

            for (auto const& point : sequence.Tempo)
            {
                end = std::max(end, point.Tick + 1);
            }

            for (auto const& change : sequence.Meter)
            {
                end = std::max(end, change.Tick + 1);
            }

            end = std::max(end, AfterTag(sequence.Tags));

            if (harmony != nullptr)
            {
                for (auto const& chord : harmony->Chords)
                {
                    end = std::max(end, chord.Tick + std::max<int64_t>(chord.Length, 1));
                }

                if (std::any_of(score.Parts.begin(), score.Parts.end(), [](ScorePart const& part) { return part.Source != nullptr && !part.Percussion; }))
                {
                    for (auto const& key : harmony->Keys)
                    {
                        end = std::max(end, key.Tick + 1);
                    }
                }
            }

            // ---- the measures, and where the score has to stop

            AddMeasures(sequence, end, score, leftOut);

            if (budget.Cut != std::numeric_limits<int64_t>::max())
            {
                EndScoreBy(score, budget.Cut, leftOut);
            }

            if (score.Measures.size() > MaximumScoreCells / score.Parts.size())
            {
                leftOut.CutShort = true;
                score.Measures.resize(std::max<size_t>(1, MaximumScoreCells / score.Parts.size()));
            }

            std::vector<int64_t> starts{};

            for (auto const& part : score.Parts)
            {
                for (auto const& note : part.Notes)
                {
                    starts.push_back(note.Start);
                }
            }

            // Notes from where the one past the limit starts are left out, even in a first measure
            // that holds them all.
            auto notesEnd = std::numeric_limits<int64_t>::max();

            if (starts.size() > MaximumMusicXmlNotes)
            {
                auto const limit = starts.begin() + static_cast<ptrdiff_t>(MaximumMusicXmlNotes);
                std::nth_element(starts.begin(), limit, starts.end());
                notesEnd = *limit;
                EndScoreBy(score, notesEnd, leftOut);
            }

            starts = {};
            score.End = score.Measures.back().End;
            notesEnd = std::min(notesEnd, score.End);

            // ---- what goes in each part

            for (auto& part : score.Parts)
            {
                part.Notes.erase(std::remove_if(part.Notes.begin(), part.Notes.end(), [notesEnd](ScoreNote const& note)
                {
                    return note.Start >= notesEnd;
                }), part.Notes.end());

                for (auto const& note : part.Notes)
                {
                    if (LosesDetail(note.Velocity) || LosesDetail(note.Release) || note.Attribute)
                    {
                        ++leftOut.NoteDetails;
                    }
                }

                GroupNotes(part, leftOut);

                if (part.Source != nullptr)
                {
                    AddTags(part.Source->Tags, ItemKind::Words, part, score.End);
                }
            }

            AddTags(sequence.Tags, ItemKind::Rehearsal, score.Parts.front(), score.End);
            AddTempo(sequence, score, leftOut);

            if (harmony != nullptr)
            {
                AddKeys(*harmony, score, leftOut);
                AddChords(*harmony, score.Parts[harmonyPart], score.End);
            }

            for (auto const& [stream, partIndex] : lyricParts)
            {
                auto const& lyrics = *sequence.Lyrics;
                auto const language = stream == 0 ? score.LyricLanguage : std::wstring_view{ LyricStreamLanguage(lyrics, stream) };
                PlaceLyrics(LyricStreamSyllables(lyrics, stream), IsLanguageTag(language) ? language : std::wstring_view{},
                    stream + 1, score.Parts[partIndex], score.End, leftOut);
            }

            for (auto& part : score.Parts)
            {
                std::stable_sort(part.Items.begin(), part.Items.end(), [](ScoreItem const& a, ScoreItem const& b)
                {
                    return a.Tick != b.Tick ? a.Tick < b.Tick : ItemOrder(a.Kind) < ItemOrder(b.Kind);
                });
            }

            return score;
        }

        // ---------------------------------------------------------------- writing

        // Tempo keeps six decimals, so a long song doesn't drift from what it plays.
        constexpr int TempoDigits{ 6 };

        std::wstring PartId(_In_ size_t part)
        {
            return std::format(L"P{}", part + 1);
        }

        std::wstring InstrumentId(_In_ size_t part, _In_ size_t instrument)
        {
            return std::format(L"P{}-I{}", part + 1, instrument + 1);
        }

        // A velocity as MusicXML's dynamics: a percentage of forte, which is MIDI 1.0's 90.
        std::wstring DynamicsOf(_In_ uint16_t velocity)
        {
            return Decimal(static_cast<double>(ScaleDown(velocity, 16, 7)) * 100.0 / 90.0);
        }

        // MIDI pan, 0 hard left, 64 the middle and 127 hard right, as degrees from -90 to 90.
        std::wstring PanOf(_In_ uint8_t pan)
        {
            auto const offset = static_cast<double>(pan) - 64.0;
            return Decimal(offset <= 0.0 ? offset * 90.0 / 64.0 : offset * 90.0 / 63.0);
        }

        std::wstring StepText(_In_ wchar_t step)
        {
            return std::wstring(1, step);
        }

        // The first tick in a sorted list past a tick, or the largest tick there is.
        int64_t NextAfter(_In_ std::vector<int64_t> const& ticks, _In_ int64_t tick) noexcept
        {
            auto const next = std::upper_bound(ticks.begin(), ticks.end(), tick);
            return next == ticks.end() ? std::numeric_limits<int64_t>::max() : *next;
        }

        // A stretch of voice 1 in one measure: a chord, or a rest when there's no group.
        struct Piece
        {
            int64_t From{ 0 };
            int64_t To{ 0 };
            NoteGroup const* Group{ nullptr };
        };

        class ScoreWriter
        {
        public:
            ScoreWriter(
                _In_ Sequence const& sequence,
                _In_ Score const& score,
                _In_ MusicXmlText const& text,
                _Inout_ Units& units,
                _Inout_ XmlWriter& xml,
                _Inout_ MusicXmlLeftOut& leftOut) noexcept :
                m_sequence{ sequence },
                m_score{ score },
                m_text{ text },
                m_units{ units },
                m_xml{ xml },
                m_leftOut{ leftOut }
            {
            }

            void Write()
            {
                m_xml.Line(L"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>");
                m_xml.Line(L"<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">");
                m_xml.Open(L"score-partwise", { { L"version", L"4.0" } });

                WriteHeader();
                WritePartList();

                for (size_t p = 0; p < m_score.Parts.size(); ++p)
                {
                    WritePart(p);
                }

                m_xml.Close(L"score-partwise");
            }

        private:
            void WriteHeader()
            {
                if (!m_text.Title.empty())
                {
                    m_xml.Open(L"work");
                    m_xml.Leaf(L"work-title", m_text.Title);
                    m_xml.Close(L"work");
                }

                m_xml.Open(L"identification");

                if (!m_text.Composer.empty())
                {
                    m_xml.Leaf(L"creator", m_text.Composer, { { L"type", L"composer" } });
                }

                if (!m_text.Copyright.empty())
                {
                    m_xml.Leaf(L"rights", m_text.Copyright);
                }

                m_xml.Open(L"encoding");

                if (!m_text.Software.empty())
                {
                    m_xml.Leaf(L"software", m_text.Software);
                }

                // Readers work out accidentals, beams and stems themselves.
                for (auto const element : { L"accidental", L"beam", L"stem" })
                {
                    m_xml.Empty(L"supports", { { L"element", element }, { L"type", L"no" } });
                }

                m_xml.Close(L"encoding");
                m_xml.Close(L"identification");
            }

            void WritePartList()
            {
                m_xml.Open(L"part-list");

                for (size_t p = 0; p < m_score.Parts.size(); ++p)
                {
                    auto const& part = m_score.Parts[p];

                    m_xml.Open(L"score-part", { { L"id", PartId(p) } });
                    m_xml.Leaf(L"part-name", part.Source != nullptr ? std::wstring_view{ part.Source->Name } : std::wstring_view{});

                    for (size_t i = 0; i < part.Instruments.size(); ++i)
                    {
                        m_xml.Open(L"score-instrument", { { L"id", InstrumentId(p, i) } });
                        m_xml.Leaf(L"instrument-name", part.Instruments[i].Name);
                        m_xml.Close(L"score-instrument");
                    }

                    for (size_t i = 0; i < part.Instruments.size(); ++i)
                    {
                        auto const& instrument = part.Instruments[i];

                        m_xml.Open(L"midi-instrument", { { L"id", InstrumentId(p, i) } });
                        m_xml.Leaf(L"midi-channel", std::to_wstring(instrument.Channel + 1));

                        if (instrument.Sound.HasBank)
                        {
                            m_xml.Leaf(L"midi-bank", std::to_wstring(instrument.Sound.BankMsb * 128 + instrument.Sound.BankLsb + 1));
                        }

                        if (instrument.Sound.Set)
                        {
                            m_xml.Leaf(L"midi-program", std::to_wstring(instrument.Sound.Program + 1));
                        }

                        if (instrument.Unpitched)
                        {
                            m_xml.Leaf(L"midi-unpitched", std::to_wstring(*instrument.Unpitched + 1));
                        }

                        if (instrument.Volume)
                        {
                            m_xml.Leaf(L"volume", Decimal(*instrument.Volume * 100.0 / 127.0));
                        }

                        if (instrument.Pan)
                        {
                            m_xml.Leaf(L"pan", PanOf(*instrument.Pan));
                        }

                        m_xml.Close(L"midi-instrument");
                    }

                    m_xml.Close(L"score-part");
                }

                m_xml.Close(L"part-list");
            }

            void WritePart(_In_ size_t p)
            {
                auto const& part = m_score.Parts[p];

                m_xml.Open(L"part", { { L"id", PartId(p) } });

                m_cursors.assign(part.Voices.size(), 0);
                m_nextItem = 0;
                m_nextKey = 0;

                for (size_t m = 0; m < m_score.Measures.size(); ++m)
                {
                    WriteMeasure(p, part, m);
                }

                m_xml.Close(L"part");
            }

            void WriteMeasure(_In_ size_t p, _In_ ScorePart const& part, _In_ size_t m)
            {
                auto const& measure = m_score.Measures[m];
                auto const start = measure.Start;
                auto const end = measure.End;

                m_xml.Open(L"measure", { { L"number", std::to_wstring(m + 1) } });

                // The key marks in the measure. Drums have no key.
                std::vector<KeyMark const*> keys{};

                if (!part.Percussion)
                {
                    for (; m_nextKey < m_score.Keys.size() && m_score.Keys[m_nextKey].Tick < end; ++m_nextKey)
                    {
                        keys.push_back(&m_score.Keys[m_nextKey]);
                    }
                }

                auto const firstItem = m_nextItem;

                while (m_nextItem < part.Items.size() && part.Items[m_nextItem].Tick < end)
                {
                    ++m_nextItem;
                }

                auto const endItem = m_nextItem;
                auto const startKey = !keys.empty() && keys.front()->Tick == start ? keys.front() : nullptr;

                if (m == 0 || measure.TimeChange || startKey != nullptr)
                {
                    m_xml.Open(L"attributes");

                    if (m == 0)
                    {
                        m_xml.Leaf(L"divisions", m_units.Divisions());
                    }

                    if (startKey != nullptr)
                    {
                        WriteKey(*startKey);
                    }

                    if (measure.TimeChange)
                    {
                        m_xml.Open(L"time");
                        m_xml.Leaf(L"beats", std::to_wstring(measure.Meter.Numerator));
                        m_xml.Leaf(L"beat-type", std::to_wstring(measure.Meter.Denominator));
                        m_xml.Close(L"time");
                    }

                    if (m == 0 && part.Instruments.size() > 1)
                    {
                        m_xml.Leaf(L"instruments", std::to_wstring(part.Instruments.size()));
                    }

                    if (m == 0)
                    {
                        WriteClef(part);
                    }

                    if (m == 0 && part.OctaveUp)
                    {
                        // Written an octave above where it sounds. The optional diatonic step is
                        // written too, because some readers can't take an octave change without it.
                        m_xml.Open(L"transpose");
                        m_xml.Leaf(L"diatonic", L"0");
                        m_xml.Leaf(L"chromatic", L"0");
                        m_xml.Leaf(L"octave-change", L"-1");
                        m_xml.Close(L"transpose");
                    }

                    m_xml.Close(L"attributes");
                }

                // ---- voice 1: notes split at key changes, and rests split at anything shown

                std::vector<int64_t> noteSplits{};
                std::vector<int64_t> restSplits{};

                for (auto const key : keys)
                {
                    if (key->Tick > start)
                    {
                        noteSplits.push_back(key->Tick);
                        restSplits.push_back(key->Tick);
                    }
                }

                for (auto i = firstItem; i < endItem; ++i)
                {
                    if (SplitsRests(part.Items[i].Kind) && part.Items[i].Tick > start)
                    {
                        restSplits.push_back(part.Items[i].Tick);
                    }
                }

                std::sort(restSplits.begin(), restSplits.end());
                restSplits.erase(std::unique(restSplits.begin(), restSplits.end()), restSplits.end());

                std::vector<Piece> pieces{};

                if (part.Voices.empty())
                {
                    for (auto from = start; from < end;)
                    {
                        auto const to = std::min(end, NextAfter(restSplits, from));
                        pieces.push_back(Piece{ from, to, nullptr });
                        from = to;
                    }
                }
                else
                {
                    auto const& voice = part.Voices.front();
                    auto& cursor = m_cursors.front();

                    for (; cursor < voice.size() && part.Groups[voice[cursor]].End <= start; ++cursor)
                    {
                    }

                    for (auto from = start; from < end;)
                    {
                        auto const group = cursor < voice.size() ? &part.Groups[voice[cursor]] : nullptr;

                        if (group != nullptr && group->Start <= from)
                        {
                            auto const to = std::min({ group->End, end, NextAfter(noteSplits, from) });
                            pieces.push_back(Piece{ from, to, group });

                            if (to == group->End)
                            {
                                ++cursor;
                            }

                            from = to;
                        }
                        else
                        {
                            auto const to = std::min({ group != nullptr ? group->Start : end, end, NextAfter(restSplits, from) });
                            pieces.push_back(Piece{ from, to, nullptr });
                            from = to;
                        }
                    }
                }

                bool const measureRest = pieces.size() == 1 && pieces.front().Group == nullptr;
                auto nextItem = firstItem;

                for (auto const& piece : pieces)
                {
                    for (auto const key : keys)
                    {
                        if (key->Tick == piece.From && piece.From > start)
                        {
                            m_xml.Open(L"attributes");
                            WriteKey(*key);
                            m_xml.Close(L"attributes");
                        }
                    }

                    for (; nextItem < endItem && part.Items[nextItem].Tick < piece.To; ++nextItem)
                    {
                        WriteItem(part.Items[nextItem], part.Items[nextItem].Tick - piece.From);
                    }

                    if (measureRest)
                    {
                        m_xml.Open(L"note");
                        m_xml.Empty(L"rest", { { L"measure", L"yes" } });
                        m_xml.Leaf(L"duration", m_units.Of(end - start));
                        m_xml.Leaf(L"voice", L"1");
                        m_xml.Close(L"note");
                    }
                    else if (piece.Group != nullptr)
                    {
                        WriteNotes(p, part, *piece.Group, piece.From, piece.To, 1);
                    }
                    else
                    {
                        WriteRests(piece.From, piece.To);
                    }
                }

                // ---- the other voices, from the start of the measure, skipping their gaps

                auto position = end;

                for (size_t v = 1; v < part.Voices.size(); ++v)
                {
                    auto const& voice = part.Voices[v];
                    auto& cursor = m_cursors[v];

                    for (; cursor < voice.size() && part.Groups[voice[cursor]].End <= start; ++cursor)
                    {
                    }

                    if (cursor >= voice.size() || part.Groups[voice[cursor]].Start >= end)
                    {
                        continue;
                    }

                    m_xml.Open(L"backup");
                    m_xml.Leaf(L"duration", m_units.Of(position - start));
                    m_xml.Close(L"backup");
                    position = start;

                    for (auto i = cursor; i < voice.size() && part.Groups[voice[i]].Start < end; ++i)
                    {
                        auto const& group = part.Groups[voice[i]];
                        auto const from = std::max(group.Start, start);
                        auto const to = std::min(group.End, end);

                        if (from > position)
                        {
                            m_xml.Open(L"forward");
                            m_xml.Leaf(L"duration", m_units.Of(from - position));
                            m_xml.Leaf(L"voice", std::to_wstring(v + 1));
                            m_xml.Close(L"forward");
                        }

                        WriteNotes(p, part, group, from, to, v + 1);
                        position = to;

                        if (group.End <= end)
                        {
                            cursor = i + 1;
                        }
                    }
                }

                if (m + 1 == m_score.Measures.size())
                {
                    m_xml.Open(L"barline", { { L"location", L"right" } });
                    m_xml.Leaf(L"bar-style", L"light-heavy");
                    m_xml.Close(L"barline");
                }

                m_xml.Close(L"measure");
            }

            void WriteKey(_In_ KeyMark const& mark)
            {
                m_xml.Open(L"key");
                m_xml.Leaf(L"fifths", std::to_wstring(mark.Fifths));
                m_xml.Leaf(L"mode", mark.Mode);
                m_xml.Close(L"key");
            }

            void WriteClef(_In_ ScorePart const& part)
            {
                m_xml.Open(L"clef");

                if (part.Percussion)
                {
                    m_xml.Leaf(L"sign", L"percussion");
                }
                else if (part.BassClef)
                {
                    m_xml.Leaf(L"sign", L"F");
                    m_xml.Leaf(L"line", L"4");
                }
                else
                {
                    m_xml.Leaf(L"sign", L"G");
                    m_xml.Leaf(L"line", L"2");
                }

                m_xml.Close(L"clef");
            }

            // The note values for a length, or one with no note value when none add up to it. The
            // notes or rest that get no note value are counted.
            std::vector<NoteValue> ValuesFor(_In_ int64_t ticks, _In_ size_t count, _Out_ bool& typed)
            {
                auto values = NoteValuesFor(ticks);
                typed = !values.empty();

                if (!typed)
                {
                    values.push_back(NoteValue{ ticks });
                    m_leftOut.UnwrittenLengths += count;
                }

                return values;
            }

            void WriteValue(_In_ NoteValue const& value)
            {
                m_xml.Leaf(L"type", value.Type);

                for (uint8_t dot = 0; dot < value.Dots; ++dot)
                {
                    m_xml.Empty(L"dot");
                }

                if (value.Triplet)
                {
                    m_xml.Open(L"time-modification");
                    m_xml.Leaf(L"actual-notes", L"3");
                    m_xml.Leaf(L"normal-notes", L"2");
                    m_xml.Close(L"time-modification");
                }
            }

            void WriteRests(_In_ int64_t from, _In_ int64_t to)
            {
                bool typed{ false };

                for (auto const& value : ValuesFor(to - from, 1, typed))
                {
                    m_xml.Open(L"note");
                    m_xml.Empty(L"rest");
                    m_xml.Leaf(L"duration", m_units.Of(value.Ticks));
                    m_xml.Leaf(L"voice", L"1");

                    if (typed)
                    {
                        WriteValue(value);
                    }

                    m_xml.Close(L"note");
                }
            }

            // The part of a chord in [from, to), tied to what comes before and after it.
            void WriteNotes(
                _In_ size_t p,
                _In_ ScorePart const& part,
                _In_ NoteGroup const& group,
                _In_ int64_t from,
                _In_ int64_t to,
                _In_ size_t voice)
            {
                bool typed{ false };
                auto const values = ValuesFor(to - from, group.Notes.size(), typed);
                bool const continues = to < group.End && to < m_score.End;
                auto const voiceText = std::to_wstring(voice);
                bool const instruments = part.Percussion || part.Instruments.size() > 1;
                auto at = from;

                for (size_t e = 0; e < values.size(); ++e)
                {
                    auto const& value = values[e];
                    auto const duration = m_units.Of(value.Ticks);
                    bool const tieStop = at > group.Start;
                    bool const tieStart = e + 1 < values.size() || continues;
                    bool const last = e + 1 == values.size();

                    for (size_t n = 0; n < group.Notes.size() && m_xml.Writing(); ++n)
                    {
                        auto const& note = part.Notes[group.Notes[n]];
                        auto const dynamics = DynamicsOf(note.Velocity);

                        if (last && to == group.End && note.Release != 0)
                        {
                            m_xml.Open(L"note", { { L"dynamics", dynamics }, { L"end-dynamics", DynamicsOf(note.Release) } });
                        }
                        else
                        {
                            m_xml.Open(L"note", { { L"dynamics", dynamics } });
                        }

                        if (n > 0)
                        {
                            m_xml.Empty(L"chord");
                        }

                        WritePitch(part, note);
                        m_xml.Leaf(L"duration", duration);

                        if (tieStop)
                        {
                            m_xml.Empty(L"tie", { { L"type", L"stop" } });
                        }

                        if (tieStart)
                        {
                            m_xml.Empty(L"tie", { { L"type", L"start" } });
                        }

                        if (instruments)
                        {
                            m_xml.Empty(L"instrument", { { L"id", InstrumentId(p, note.Instrument) } });
                        }

                        m_xml.Leaf(L"voice", voiceText);

                        if (typed)
                        {
                            WriteValue(value);
                        }

                        if (tieStop || tieStart)
                        {
                            m_xml.Open(L"notations");

                            if (tieStop)
                            {
                                m_xml.Empty(L"tied", { { L"type", L"stop" } });
                            }

                            if (tieStart)
                            {
                                m_xml.Empty(L"tied", { { L"type", L"start" } });
                            }

                            m_xml.Close(L"notations");
                        }

                        if (n == 0 && at == group.Start)
                        {
                            for (auto const& lyric : group.Lyrics)
                            {
                                WriteLyric(lyric);
                            }
                        }

                        m_xml.Close(L"note");
                    }

                    at += value.Ticks;
                }
            }

            void WritePitch(_In_ ScorePart const& part, _In_ ScoreNote const& note)
            {
                if (part.Percussion)
                {
                    // Where the drum sits on the staff. The instrument says which drum it is.
                    if (note.Pitch.Octave >= 0 && note.Pitch.Octave <= 9)
                    {
                        m_xml.Open(L"unpitched");
                        m_xml.Leaf(L"display-step", StepText(note.Pitch.Step));
                        m_xml.Leaf(L"display-octave", std::to_wstring(note.Pitch.Octave));
                        m_xml.Close(L"unpitched");
                    }
                    else
                    {
                        m_xml.Empty(L"unpitched");
                    }

                    return;
                }

                m_xml.Open(L"pitch");
                m_xml.Leaf(L"step", StepText(note.Pitch.Step));

                if (note.Pitch.Alter != 0)
                {
                    m_xml.Leaf(L"alter", std::to_wstring(note.Pitch.Alter));
                }

                m_xml.Leaf(L"octave", std::to_wstring(note.Pitch.Octave + (part.OctaveUp ? 1 : 0)));
                m_xml.Close(L"pitch");
            }

            void WriteLyric(_In_ ScoreLyric const& lyric)
            {
                auto const number = std::to_wstring(lyric.Number);
                m_xml.Open(L"lyric", { { L"number", number } });

                if (lyric.HasText)
                {
                    m_xml.Leaf(L"syllabic", lyric.Syllabic);

                    if (lyric.Language.empty())
                    {
                        m_xml.Leaf(L"text", lyric.Text);
                    }
                    else
                    {
                        m_xml.Leaf(L"text", lyric.Text, { { L"xml:lang", lyric.Language } });
                    }

                    if (lyric.Extend == LyricExtend::Start)
                    {
                        m_xml.Empty(L"extend", { { L"type", L"start" } });
                    }
                }
                else
                {
                    m_xml.Empty(L"extend", { { L"type", lyric.Extend == LyricExtend::Stop ? std::wstring_view{ L"stop" } : std::wstring_view{ L"continue" } } });
                }

                if (lyric.End == LyricEnd::Line)
                {
                    m_xml.Empty(L"end-line");
                }
                else if (lyric.End == LyricEnd::Paragraph)
                {
                    m_xml.Empty(L"end-paragraph");
                }

                m_xml.Close(L"lyric");
            }

            // How far into the note or rest a direction goes. A tempo's sound goes there too.
            void WriteOffset(_In_ int64_t offset, _In_ bool sound)
            {
                if (offset <= 0)
                {
                    return;
                }

                auto const text = m_units.Of(offset);

                if (sound)
                {
                    m_xml.Leaf(L"offset", text, { { L"sound", L"yes" } });
                }
                else
                {
                    m_xml.Leaf(L"offset", text);
                }
            }

            void WriteItem(_In_ ScoreItem const& item, _In_ int64_t offset)
            {
                switch (item.Kind)
                {
                case ItemKind::Rehearsal:
                case ItemKind::Words:
                case ItemKind::Loose:
                {
                    bool const loose = item.Kind == ItemKind::Loose;

                    m_xml.Open(L"direction", { { L"placement", loose ? std::wstring_view{ L"below" } : std::wstring_view{ L"above" } } });
                    m_xml.Open(L"direction-type");

                    if (item.Kind == ItemKind::Rehearsal)
                    {
                        m_xml.Leaf(L"rehearsal", item.Text);
                    }
                    else if (loose && !item.Language.empty())
                    {
                        m_xml.Leaf(L"words", item.Text, { { L"xml:lang", item.Language } });
                    }
                    else
                    {
                        m_xml.Leaf(L"words", item.Text);
                    }

                    m_xml.Close(L"direction-type");
                    WriteOffset(offset, false);
                    m_xml.Close(L"direction");
                    break;
                }

                case ItemKind::Tempo:
                case ItemKind::HiddenTempo:
                {
                    bool const shown = item.Kind == ItemKind::Tempo;
                    auto const beatsPerMinute = Decimal(item.BeatsPerMinute, TempoDigits);

                    if (shown)
                    {
                        m_xml.Open(L"direction", { { L"placement", L"above" } });
                    }
                    else
                    {
                        m_xml.Open(L"direction");
                    }

                    m_xml.Open(L"direction-type");

                    if (shown)
                    {
                        m_xml.Open(L"metronome");
                    }
                    else
                    {
                        m_xml.Open(L"metronome", { { L"print-object", L"no" } });
                    }

                    m_xml.Leaf(L"beat-unit", L"quarter");
                    m_xml.Leaf(L"per-minute", beatsPerMinute);
                    m_xml.Close(L"metronome");
                    m_xml.Close(L"direction-type");
                    WriteOffset(offset, true);
                    m_xml.Empty(L"sound", { { L"tempo", beatsPerMinute } });
                    m_xml.Close(L"direction");
                    break;
                }

                case ItemKind::Chord:
                    WriteChord(*item.Chord, offset);
                    break;

                case ItemKind::NoChord:
                    // MusicXML's no-chord symbol: kind none, with a root that isn't shown.
                    m_xml.Open(L"harmony");
                    m_xml.Open(L"root");
                    m_xml.Leaf(L"root-step", L"C", { { L"text", L"" } });
                    m_xml.Close(L"root");
                    m_xml.Leaf(L"kind", L"none", { { L"text", L"N.C." } });
                    WriteOffset(offset, false);
                    m_xml.Close(L"harmony");
                    break;
                }
            }

            // A chord symbol as the Key and chords row names it: the root spelled in the key, and
            // the row's suffix shown for the kind. Degrees that make the kind this chord aren't
            // shown, since the suffix already says it.
            void WriteChord(_In_ ChordEvent const& chord, _In_ int64_t offset)
            {
                auto const key = m_sequence.Harmony ? KeyAt(*m_sequence.Harmony, chord.Tick) : nullptr;
                auto const root = SpellInKey(static_cast<uint8_t>(chord.Root % 12), key);
                auto const kind = MusicXmlChordKindOf(chord.Type);

                m_xml.Open(L"harmony");
                m_xml.Open(L"root");
                m_xml.Leaf(L"root-step", StepText(root.Step));

                if (root.Alter != 0)
                {
                    m_xml.Leaf(L"root-alter", std::to_wstring(root.Alter));
                }

                m_xml.Close(L"root");
                m_xml.Leaf(L"kind", kind.Kind, { { L"text", midiapp::ChordTypeSuffix(chord.Type) } });

                if (chord.Bass && *chord.Bass % 12 != chord.Root % 12)
                {
                    auto const bass = SpellInKey(static_cast<uint8_t>(*chord.Bass % 12), key);

                    m_xml.Open(L"bass");
                    m_xml.Leaf(L"bass-step", StepText(bass.Step));

                    if (bass.Alter != 0)
                    {
                        m_xml.Leaf(L"bass-alter", std::to_wstring(bass.Alter));
                    }

                    m_xml.Close(L"bass");
                }

                for (auto const& degree : kind.Degrees)
                {
                    std::wstring_view type{ L"add" };

                    if (degree.Type == MusicXmlDegreeType::Alter)
                    {
                        type = L"alter";
                    }
                    else if (degree.Type == MusicXmlDegreeType::Subtract)
                    {
                        type = L"subtract";
                    }

                    m_xml.Open(L"degree", { { L"print-object", L"no" } });
                    m_xml.Leaf(L"degree-value", std::to_wstring(degree.Value));
                    m_xml.Leaf(L"degree-alter", std::to_wstring(degree.Alter));
                    m_xml.Leaf(L"degree-type", type);
                    m_xml.Close(L"degree");
                }

                WriteOffset(offset, false);
                m_xml.Close(L"harmony");
            }

            Sequence const& m_sequence;
            Score const& m_score;
            MusicXmlText const& m_text;
            Units& m_units;
            XmlWriter& m_xml;
            MusicXmlLeftOut& m_leftOut;

            // Per voice of the part being written, the first of its groups not yet over.
            std::vector<size_t> m_cursors{};
            size_t m_nextItem{ 0 };
            size_t m_nextKey{ 0 };
        };
    }

    _Use_decl_annotations_
    MusicXmlExport ExportMusicXml(Sequence const& sequence, std::vector<std::wstring> const& trackIds, MusicXmlText const& text)
    {
        MusicXmlExport result{};

        try
        {
            std::vector<Track const*> tracks{};
            CollectTracks(sequence.Tracks, trackIds, trackIds.empty(), tracks);

            MusicXmlLeftOut leftOut{};
            auto const score = BuildScore(sequence, tracks, text, leftOut);

            // The first pass only finds the divisions every length fits.
            Units gathered{};

            {
                XmlWriter measuring{ false };
                MusicXmlLeftOut uncounted{};
                ScoreWriter{ sequence, score, text, gathered, measuring, uncounted }.Write();
            }

            Units units{ gathered.Step() };
            XmlWriter xml{ true };
            ScoreWriter{ sequence, score, text, units, xml, leftOut }.Write();

            leftOut.UnwritableCharacters = xml.Dropped();

            auto const utf8 = ToUtf8(xml.Text());
            result.Bytes.assign(utf8.begin(), utf8.end());
            result.LeftOut = leftOut;
            result.Succeeded = true;
        }
        catch (...)
        {
            result = MusicXmlExport{};
        }

        return result;
    }
}
