// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MusicXmlImport.h"

#include "Harmony.h"
#include "Lyrics.h"
#include "MusicXmlLyricChoice.h"
#include "TrackSound.h"
#include "ZipArchive.h"

#include <windows.h>
#include <objbase.h>
#include <xmllite.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <map>
#include <string_view>
#include <unordered_set>

#pragma comment(lib, "xmllite.lib")

namespace midisequencer
{
    namespace
    {
        // ---------------------------------------------------------------- limits

        // A file can come from anywhere. These are far above what a real score holds.
        constexpr uint32_t MaximumZipEntries = 4096;
        constexpr size_t MaximumContainerBytes = 1024u * 1024u;
        constexpr LONG_PTR MaximumXmlDepth = 64;
        constexpr size_t MaximumXmlNodes = 2000000;
        constexpr size_t MaximumXmlAttributes = 4000000;
        constexpr size_t MaximumXmlText = 16u * 1024u * 1024u;

        constexpr size_t MaximumParts = 256;
        constexpr size_t MaximumWrittenMeasures = 20000;
        constexpr size_t MaximumPlayedMeasures = 100000;
        constexpr size_t MaximumNotes = 1000000;
        constexpr int MaximumRepeatTimes = 16;
        constexpr size_t MaximumNameLength = 256;

        // A duration in ticks past this is damage, not music.
        constexpr double MaximumItemTicks = 1.0e9;

        // Two pieces of a tied note meet within this many ticks; rounding can part them by one.
        constexpr int64_t TieSlack = 4;

        // MusicXML's dynamics are a percent of forte, which is velocity 90.
        constexpr double ForteVelocity = 90.0;

        SequenceLimits const Limits{};

        int Mod12(_In_ int value) noexcept
        {
            return ((value % 12) + 12) % 12;
        }

        // ---------------------------------------------------------------- XML in

        struct XmlNode
        {
            std::wstring Name{};
            std::vector<std::pair<std::wstring, std::wstring>> Attributes{};
            std::vector<XmlNode> Children{};
            std::wstring Text{};

            std::wstring const* Attribute(_In_ std::wstring_view name) const noexcept
            {
                for (auto const& [key, value] : Attributes)
                {
                    if (key == name)
                    {
                        return &value;
                    }
                }

                return nullptr;
            }

            XmlNode const* Child(_In_ std::wstring_view name) const noexcept
            {
                for (auto const& child : Children)
                {
                    if (child.Name == name)
                    {
                        return &child;
                    }
                }

                return nullptr;
            }
        };

        MusicXmlStatus ParseXml(_In_ std::vector<uint8_t> const& bytes, _Out_ XmlNode& root)
        {
            root = XmlNode{};

            if (bytes.size() > ULONG_MAX)
            {
                return MusicXmlStatus::TooLarge;
            }

            Microsoft::WRL::ComPtr<IStream> stream{};

            if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, &stream)))
            {
                return MusicXmlStatus::Damaged;
            }

            ULONG written{ 0 };
            LARGE_INTEGER const start{};

            if (FAILED(stream->Write(bytes.data(), static_cast<ULONG>(bytes.size()), &written)) || written != bytes.size() ||
                FAILED(stream->Seek(start, STREAM_SEEK_SET, nullptr)))
            {
                return MusicXmlStatus::Damaged;
            }

            Microsoft::WRL::ComPtr<IXmlReader> reader{};

            if (FAILED(::CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(reader.GetAddressOf()), nullptr)))
            {
                return MusicXmlStatus::Damaged;
            }

            // No DTD means no entities, so nothing in the file can expand or be fetched.
            if (FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
                FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, MaximumXmlDepth)) ||
                FAILED(reader->SetInput(stream.Get())))
            {
                return MusicXmlStatus::Damaged;
            }

            std::vector<XmlNode> open{};
            size_t nodes{ 0 };
            size_t attributes{ 0 };
            size_t text{ 0 };
            auto haveRoot{ false };

            auto const finish = [&](XmlNode&& node)
            {
                if (open.empty())
                {
                    root = std::move(node);
                    haveRoot = true;
                }
                else
                {
                    open.back().Children.push_back(std::move(node));
                }
            };

            XmlNodeType type{ XmlNodeType_None };
            HRESULT hr{ S_OK };

            while ((hr = reader->Read(&type)) == S_OK)
            {
                switch (type)
                {
                case XmlNodeType_Element:
                {
                    if (++nodes > MaximumXmlNodes)
                    {
                        return MusicXmlStatus::TooLarge;
                    }

                    XmlNode node{};
                    wchar_t const* name{ nullptr };
                    UINT length{ 0 };

                    if (FAILED(reader->GetLocalName(&name, &length)))
                    {
                        return MusicXmlStatus::Damaged;
                    }

                    node.Name.assign(name, length);

                    // Asked before moving to the attributes, while the reader is on the element.
                    auto const empty = reader->IsEmptyElement() != FALSE;

                    for (hr = reader->MoveToFirstAttribute(); hr == S_OK; hr = reader->MoveToNextAttribute())
                    {
                        if (++attributes > MaximumXmlAttributes)
                        {
                            return MusicXmlStatus::TooLarge;
                        }

                        wchar_t const* key{ nullptr };
                        UINT keyLength{ 0 };
                        wchar_t const* value{ nullptr };
                        UINT valueLength{ 0 };

                        if (FAILED(reader->GetLocalName(&key, &keyLength)) || FAILED(reader->GetValue(&value, &valueLength)))
                        {
                            return MusicXmlStatus::Damaged;
                        }

                        node.Attributes.emplace_back(std::wstring{ key, keyLength }, std::wstring{ value, valueLength });
                    }

                    if (FAILED(hr))
                    {
                        return MusicXmlStatus::Damaged;
                    }

                    if (empty)
                    {
                        finish(std::move(node));
                    }
                    else
                    {
                        open.push_back(std::move(node));
                    }

                    break;
                }

                case XmlNodeType_EndElement:
                {
                    if (open.empty())
                    {
                        return MusicXmlStatus::Damaged;
                    }

                    auto node = std::move(open.back());
                    open.pop_back();
                    finish(std::move(node));
                    break;
                }

                case XmlNodeType_Text:
                case XmlNodeType_CDATA:
                {
                    if (open.empty())
                    {
                        break;
                    }

                    wchar_t const* value{ nullptr };
                    UINT length{ 0 };

                    if (FAILED(reader->GetValue(&value, &length)))
                    {
                        return MusicXmlStatus::Damaged;
                    }

                    text += length;

                    if (text > MaximumXmlText)
                    {
                        return MusicXmlStatus::TooLarge;
                    }

                    open.back().Text.append(value, length);
                    break;
                }

                default:
                    break;
                }
            }

            return FAILED(hr) || !open.empty() || !haveRoot ? MusicXmlStatus::Damaged : MusicXmlStatus::Read;
        }

        // Blanks the DOCTYPE, then parses.
        MusicXmlStatus ParseMusicXml(_Inout_ std::vector<uint8_t>& bytes, _Out_ XmlNode& root, _Out_ bool& hadDoctype)
        {
            root = XmlNode{};

            if (!BlankDoctype(bytes, hadDoctype))
            {
                return MusicXmlStatus::Damaged;
            }

            return ParseXml(bytes, root);
        }

        // ---------------------------------------------------------------- values

        std::wstring_view Trimmed(_In_ std::wstring_view text) noexcept
        {
            while (!text.empty() && std::iswspace(text.front()))
            {
                text.remove_prefix(1);
            }

            while (!text.empty() && std::iswspace(text.back()))
            {
                text.remove_suffix(1);
            }

            return text;
        }

        std::wstring_view TextOf(_In_opt_ XmlNode const* node) noexcept
        {
            return node == nullptr ? std::wstring_view{} : Trimmed(node->Text);
        }

        std::optional<double> Number(_In_ std::wstring_view text) noexcept
        {
            text = Trimmed(text);

            if (text.empty() || text.size() > 64)
            {
                return std::nullopt;
            }

            char narrow[65]{};
            size_t length{ 0 };

            for (auto const c : text)
            {
                if (c > 0x7F)
                {
                    return std::nullopt;
                }

                narrow[length++] = static_cast<char>(c);
            }

            auto begin = narrow;

            // from_chars doesn't take a leading plus.
            if (length > 0 && *begin == '+')
            {
                ++begin;
            }

            double value{ 0 };
            auto const [end, error] = std::from_chars(begin, narrow + length, value);

            if (error != std::errc{} || end != narrow + length || !std::isfinite(value))
            {
                return std::nullopt;
            }

            return value;
        }

        std::optional<double> NumberOf(_In_opt_ XmlNode const* node) noexcept
        {
            return node == nullptr ? std::nullopt : Number(node->Text);
        }

        std::optional<double> AttributeNumber(_In_ XmlNode const& node, _In_ std::wstring_view name) noexcept
        {
            auto const value = node.Attribute(name);
            return value == nullptr ? std::nullopt : Number(*value);
        }

        std::optional<int> WholeNumber(_In_ std::optional<double> value, _In_ int lowest, _In_ int highest) noexcept
        {
            if (!value.has_value() || std::floor(*value) != *value || *value < lowest || *value > highest)
            {
                return std::nullopt;
            }

            return static_cast<int>(*value);
        }

        std::wstring CleanText(_In_ std::wstring_view text, _In_ size_t maximum)
        {
            text = Trimmed(text);
            std::wstring result{};

            for (auto const c : text)
            {
                if (result.size() >= maximum)
                {
                    break;
                }

                // Line breaks and tabs in a name become spaces; other control characters go.
                if (c == L'\n' || c == L'\r' || c == L'\t')
                {
                    if (!result.empty() && result.back() != L' ')
                    {
                        result.push_back(L' ');
                    }
                }
                else if (c >= 0x20 && c != 0x7F)
                {
                    result.push_back(c);
                }
            }

            return result;
        }

        bool IsYes(_In_opt_ std::wstring const* value) noexcept
        {
            return value != nullptr && Trimmed(*value) == L"yes";
        }

        // C is 0. Nothing for a letter that isn't one.
        std::optional<int> StepPitchClass(_In_ std::wstring_view step) noexcept
        {
            step = Trimmed(step);

            if (step.size() != 1)
            {
                return std::nullopt;
            }

            switch (std::towupper(step[0]))
            {
            case L'C': return 0;
            case L'D': return 2;
            case L'E': return 4;
            case L'F': return 5;
            case L'G': return 7;
            case L'A': return 9;
            case L'B': return 11;
            default: return std::nullopt;
            }
        }

        // ---------------------------------------------------------------- the score

        struct Instrument
        {
            std::wstring Id{};
            std::optional<uint8_t> Channel{};       // 0 to 15
            std::optional<uint8_t> Program{};       // 0 to 127
            std::optional<uint16_t> Bank{};         // 0 to 16383
            std::optional<uint8_t> Unpitched{};     // the note a drum plays
            std::optional<double> Volume{};         // percent
            std::optional<double> Pan{};            // degrees, -90 left to 90 right
        };

        struct PartInfo
        {
            std::wstring Id{};
            std::wstring Name{};
            std::vector<Instrument> Instruments{};
        };

        Instrument ReadMidiInstrument(_In_ XmlNode const& node)
        {
            Instrument instrument{};

            if (auto const id = node.Attribute(L"id"); id != nullptr)
            {
                instrument.Id = std::wstring{ Trimmed(*id) };
            }

            if (auto const channel = WholeNumber(NumberOf(node.Child(L"midi-channel")), 1, 16); channel.has_value())
            {
                instrument.Channel = static_cast<uint8_t>(*channel - 1);
            }

            if (auto const program = WholeNumber(NumberOf(node.Child(L"midi-program")), 1, 128); program.has_value())
            {
                instrument.Program = static_cast<uint8_t>(*program - 1);
            }

            if (auto const bank = WholeNumber(NumberOf(node.Child(L"midi-bank")), 1, 16384); bank.has_value())
            {
                instrument.Bank = static_cast<uint16_t>(*bank - 1);
            }

            if (auto const unpitched = WholeNumber(NumberOf(node.Child(L"midi-unpitched")), 1, 128); unpitched.has_value())
            {
                instrument.Unpitched = static_cast<uint8_t>(*unpitched - 1);
            }

            if (auto const volume = NumberOf(node.Child(L"volume")); volume.has_value())
            {
                instrument.Volume = std::clamp(*volume, 0.0, 100.0);
            }

            if (auto pan = NumberOf(node.Child(L"pan")); pan.has_value())
            {
                // Past 90 is behind the listener: the same side, folded forward.
                auto value = std::clamp(*pan, -180.0, 180.0);

                if (value > 90.0)
                {
                    value = 180.0 - value;
                }
                else if (value < -90.0)
                {
                    value = -180.0 - value;
                }

                instrument.Pan = value;
            }

            return instrument;
        }

        std::vector<PartInfo> ReadPartList(_In_opt_ XmlNode const* list)
        {
            std::vector<PartInfo> parts{};

            if (list == nullptr)
            {
                return parts;
            }

            for (auto const& entry : list->Children)
            {
                if (entry.Name != L"score-part")
                {
                    continue;
                }

                PartInfo part{};

                if (auto const id = entry.Attribute(L"id"); id != nullptr)
                {
                    part.Id = std::wstring{ Trimmed(*id) };
                }

                part.Name = CleanText(TextOf(entry.Child(L"part-name")), MaximumNameLength);

                if (part.Name.empty())
                {
                    part.Name = CleanText(TextOf(entry.Child(L"part-abbreviation")), MaximumNameLength);
                }

                for (auto const& child : entry.Children)
                {
                    if (child.Name == L"midi-instrument" && part.Instruments.size() < 128)
                    {
                        part.Instruments.push_back(ReadMidiInstrument(child));
                    }
                }

                // A score-instrument with no midi-instrument still names an instrument notes use.
                for (auto const& child : entry.Children)
                {
                    if (child.Name != L"score-instrument" || part.Instruments.size() >= 128)
                    {
                        continue;
                    }

                    auto const id = child.Attribute(L"id");

                    if (id != nullptr && std::none_of(part.Instruments.begin(), part.Instruments.end(),
                        [&](Instrument const& known) { return known.Id == Trimmed(*id); }))
                    {
                        Instrument instrument{};
                        instrument.Id = std::wstring{ Trimmed(*id) };
                        part.Instruments.push_back(std::move(instrument));
                    }
                }

                parts.push_back(std::move(part));
            }

            return parts;
        }

        // A score-timewise score, turned into a score-partwise one: each measure's part
        // becomes that part's measure.
        void TimewiseToPartwise(_Inout_ XmlNode& root)
        {
            XmlNode partwise{};
            partwise.Name = L"score-partwise";
            std::map<std::wstring, size_t> partIndex{};

            for (auto& child : root.Children)
            {
                if (child.Name != L"measure")
                {
                    partwise.Children.push_back(std::move(child));
                    continue;
                }

                for (auto& part : child.Children)
                {
                    if (part.Name != L"part")
                    {
                        continue;
                    }

                    auto const id = part.Attribute(L"id");
                    auto const key = id == nullptr ? std::wstring{} : std::wstring{ Trimmed(*id) };
                    auto found = partIndex.find(key);

                    if (found == partIndex.end())
                    {
                        XmlNode node{};
                        node.Name = L"part";
                        node.Attributes.emplace_back(L"id", key);
                        partwise.Children.push_back(std::move(node));
                        found = partIndex.emplace(key, partwise.Children.size() - 1).first;
                    }

                    XmlNode measure{};
                    measure.Name = L"measure";
                    measure.Attributes = child.Attributes;
                    measure.Children = std::move(part.Children);
                    partwise.Children[found->second].Children.push_back(std::move(measure));
                }
            }

            root = std::move(partwise);
        }

        // ---------------------------------------------------------------- the first pass

        struct Meter
        {
            uint8_t Numerator{ 4 };
            uint8_t Denominator{ 4 };
        };

        // Where a measure starts, as the parts were written: the state that flows from measure to
        // measure in written order, whatever order they play in.
        struct WrittenState
        {
            double Divisions{ 1.0 };
            int Transpose{ 0 };
        };

        struct WrittenMeasure
        {
            WrittenState Start{};
            double Length{ 0 };
        };

        // Repeats, endings and jumps, gathered from every part.
        struct Flow
        {
            bool Forward{ false };
            int Backward{ 0 };                  // times played; 0 for no backward repeat
            bool EndingStart{ false };
            bool EndingEnd{ false };
            std::vector<int> Endings{};
            bool DaCapo{ false };
            bool Fine{ false };
            std::optional<std::wstring> Segno{};
            std::optional<std::wstring> Coda{};
            std::optional<std::wstring> DalSegno{};
            std::optional<std::wstring> ToCoda{};
            bool Implicit{ false };
        };

        double TicksOf(_In_ std::optional<double> duration, _In_ double divisions) noexcept
        {
            if (!duration.has_value() || *duration <= 0 || divisions <= 0)
            {
                return 0;
            }

            return std::min(*duration * static_cast<double>(TicksPerQuarterNote) / divisions, MaximumItemTicks);
        }

        // Divisions and transposition, which carry on from measure to measure as written.
        void ReadWrittenState(_In_ XmlNode const& attributes, _Inout_ WrittenState& state) noexcept
        {
            if (auto const divisions = NumberOf(attributes.Child(L"divisions")); divisions.has_value() && *divisions > 0 && *divisions < 1e7)
            {
                state.Divisions = *divisions;
            }

            if (auto const transpose = attributes.Child(L"transpose"); transpose != nullptr)
            {
                auto const chromatic = WholeNumber(NumberOf(transpose->Child(L"chromatic")), -48, 48).value_or(0);
                auto const octaves = WholeNumber(NumberOf(transpose->Child(L"octave-change")), -4, 4).value_or(0);
                state.Transpose = chromatic + 12 * octaves;
            }
        }

        // Reads a time signature. Nothing for one the app can't show.
        std::optional<Meter> ReadTime(_In_ XmlNode const& time)
        {
            if (time.Child(L"senza-misura") != nullptr)
            {
                return std::nullopt;
            }

            // Several beats and beat-type pairs, or beats like "3+2", add up.
            double whole{ 0 };
            int largest{ 0 };
            std::optional<double> beats{};

            for (auto const& child : time.Children)
            {
                if (child.Name == L"beats")
                {
                    double sum{ 0 };
                    auto text = Trimmed(child.Text);

                    while (!text.empty())
                    {
                        auto const plus = text.find(L'+');
                        auto const part = Number(text.substr(0, plus));

                        if (!part.has_value())
                        {
                            return std::nullopt;
                        }

                        sum += *part;
                        text = plus == std::wstring_view::npos ? std::wstring_view{} : text.substr(plus + 1);
                    }

                    beats = sum;
                }
                else if (child.Name == L"beat-type" && beats.has_value())
                {
                    auto const type = WholeNumber(Number(child.Text), 1, 64);

                    if (!type.has_value())
                    {
                        return std::nullopt;
                    }

                    whole += *beats / *type;
                    largest = std::max(largest, *type);
                    beats.reset();
                }
            }

            if (largest == 0 || whole <= 0 || (largest & (largest - 1)) != 0 || largest > 32)
            {
                return std::nullopt;
            }

            auto const numerator = whole * largest;

            if (std::abs(numerator - std::round(numerator)) > 1e-9 || numerator < 1 || numerator > 32)
            {
                return std::nullopt;
            }

            return Meter{ static_cast<uint8_t>(std::lround(numerator)), static_cast<uint8_t>(largest) };
        }

        std::vector<int> EndingNumbers(_In_ std::wstring_view text)
        {
            std::vector<int> numbers{};
            int value{ 0 };
            auto inNumber{ false };

            for (auto const c : text)
            {
                if (c >= L'0' && c <= L'9')
                {
                    value = std::min(value * 10 + (c - L'0'), 1000);
                    inNumber = true;
                }
                else if (inNumber)
                {
                    numbers.push_back(value);
                    value = 0;
                    inNumber = false;
                }
            }

            if (inNumber)
            {
                numbers.push_back(value);
            }

            return numbers;
        }

        void ReadFlowSound(_In_ XmlNode const& sound, _Inout_ Flow& flow)
        {
            auto const name = [&](std::wstring_view attribute) -> std::optional<std::wstring>
            {
                auto const value = sound.Attribute(attribute);
                return value == nullptr ? std::nullopt : std::optional<std::wstring>{ std::wstring{ Trimmed(*value) } };
            };

            flow.DaCapo = flow.DaCapo || IsYes(sound.Attribute(L"dacapo"));

            if (auto const fine = sound.Attribute(L"fine"); fine != nullptr && Trimmed(*fine) != L"no")
            {
                flow.Fine = true;
            }

            if (!flow.Segno) flow.Segno = name(L"segno");
            if (!flow.Coda) flow.Coda = name(L"coda");
            if (!flow.DalSegno) flow.DalSegno = name(L"dalsegno");
            if (!flow.ToCoda) flow.ToCoda = name(L"tocoda");
        }

        void ReadFlow(_In_ XmlNode const& measure, _Inout_ Flow& flow)
        {
            flow.Implicit = flow.Implicit || IsYes(measure.Attribute(L"implicit"));

            for (auto const& child : measure.Children)
            {
                if (child.Name == L"barline")
                {
                    if (auto const repeat = child.Child(L"repeat"); repeat != nullptr)
                    {
                        auto const direction = repeat->Attribute(L"direction");

                        if (direction != nullptr && Trimmed(*direction) == L"forward")
                        {
                            flow.Forward = true;
                        }
                        else if (direction != nullptr && Trimmed(*direction) == L"backward")
                        {
                            auto const times = WholeNumber(AttributeNumber(*repeat, L"times"), 1, 1000000000).value_or(2);
                            flow.Backward = std::max(flow.Backward, std::min(times, MaximumRepeatTimes));
                        }
                    }

                    if (auto const ending = child.Child(L"ending"); ending != nullptr)
                    {
                        auto const type = ending->Attribute(L"type");
                        auto const kind = type == nullptr ? std::wstring_view{} : Trimmed(*type);

                        if (kind == L"start")
                        {
                            flow.EndingStart = true;

                            if (flow.Endings.empty())
                            {
                                if (auto const number = ending->Attribute(L"number"); number != nullptr)
                                {
                                    flow.Endings = EndingNumbers(*number);
                                }
                            }
                        }
                        else if (kind == L"stop" || kind == L"discontinue")
                        {
                            flow.EndingEnd = true;
                        }
                    }
                }
                else if (child.Name == L"sound")
                {
                    ReadFlowSound(child, flow);
                }
                else if (child.Name == L"direction")
                {
                    if (auto const sound = child.Child(L"sound"); sound != nullptr)
                    {
                        ReadFlowSound(*sound, flow);
                    }
                }
            }
        }

        struct Played
        {
            size_t Measure{ 0 };
            int Pass{ 1 };
        };

        // The order the measures play in: repeats and endings written out, and one da capo or
        // dal segno jump followed (then repeats are played once, as is usual, and only the last
        // ending of each set).
        std::vector<Played> Unroll(_In_ std::vector<Flow> const& flows, _Inout_ MusicXmlChanges& changes)
        {
            std::vector<Played> played{};
            auto const count = flows.size();
            std::vector<int> taken(count, 0);

            auto const startsEnding = [&](size_t index) { return index < count && flows[index].EndingStart; };

            // The last measure of the ending that starts here.
            auto const endingEnd = [&](size_t from)
            {
                for (auto index = from; index < count; ++index)
                {
                    if (flows[index].EndingEnd || (index > from && flows[index].EndingStart))
                    {
                        return flows[index].EndingEnd ? index : index - 1;
                    }
                }

                return count - 1;
            };

            auto const find = [&](size_t after, std::optional<std::wstring> Flow::* mark, std::wstring const& name) -> std::optional<size_t>
            {
                std::optional<size_t> any{};

                for (size_t index = 0; index < count; ++index)
                {
                    auto const& value = flows[index].*mark;

                    if (!value.has_value() || (mark == &Flow::Coda && index <= after))
                    {
                        continue;
                    }

                    if (*value == name)
                    {
                        return index;
                    }

                    any = any.value_or(index);
                }

                return any;
            };

            size_t index{ 0 };
            size_t repeatStart{ 0 };
            int pass{ 1 };
            auto jumped{ false };
            auto viaRepeat{ false };
            size_t jumpedFrom{ SIZE_MAX };
            size_t steps{ 0 };
            auto const maximumSteps = count * static_cast<size_t>(MaximumRepeatTimes + 2) * 3 + 16;

            while (index < count)
            {
                if (++steps > maximumSteps || played.size() >= MaximumPlayedMeasures)
                {
                    changes.CutShort = true;
                    break;
                }

                auto const& flow = flows[index];

                if (flow.Forward && !viaRepeat)
                {
                    repeatStart = index;
                    pass = 1;
                }

                viaRepeat = false;

                if (flow.EndingStart && !flow.Endings.empty())
                {
                    auto const last = endingEnd(index);
                    auto const play = jumped ?
                        !startsEnding(last + 1) :
                        std::find(flow.Endings.begin(), flow.Endings.end(), pass) != flow.Endings.end();

                    if (!play)
                    {
                        index = last + 1;
                        continue;
                    }
                }

                played.push_back(Played{ index, pass });

                if (jumped && flow.Fine)
                {
                    break;
                }

                if (jumped && flow.ToCoda.has_value())
                {
                    if (auto const coda = find(index, &Flow::Coda, *flow.ToCoda); coda.has_value())
                    {
                        index = *coda;
                        continue;
                    }
                }

                if (flow.Backward > 0 && !jumped)
                {
                    if (taken[index] + 1 < flow.Backward)
                    {
                        ++taken[index];
                        ++pass;
                        ++changes.RepeatsPlayed;
                        index = repeatStart;
                        viaRepeat = true;
                        continue;
                    }

                    taken[index] = 0;
                    repeatStart = index + 1;

                    if (!startsEnding(index + 1))
                    {
                        pass = 1;
                    }
                }
                else if (flow.EndingEnd && !startsEnding(index + 1))
                {
                    pass = 1;
                }

                if (flow.DaCapo || flow.DalSegno.has_value())
                {
                    if (!jumped)
                    {
                        std::optional<size_t> target{};

                        if (flow.DaCapo)
                        {
                            target = 0;
                        }
                        else
                        {
                            target = find(index, &Flow::Segno, *flow.DalSegno);
                        }

                        if (target.has_value())
                        {
                            jumped = true;
                            jumpedFrom = index;
                            pass = 1;
                            repeatStart = *target;
                            ++changes.JumpsFollowed;
                            index = *target;
                            viaRepeat = true;
                            continue;
                        }
                    }

                    if (index != jumpedFrom)
                    {
                        ++changes.JumpsSkipped;
                    }
                }

                ++index;
            }

            return played;
        }

        // ---------------------------------------------------------------- harmony

        struct KindEntry
        {
            std::wstring_view Name;
            ChordType Type;
            bool Approximated;
        };

        constexpr KindEntry Kinds[]
        {
            { L"major", ChordType::Major, false },
            { L"minor", ChordType::Minor, false },
            { L"augmented", ChordType::Augmented, false },
            { L"diminished", ChordType::Diminished, false },
            { L"dominant", ChordType::Seventh, false },
            { L"major-seventh", ChordType::Major7, false },
            { L"minor-seventh", ChordType::Minor7, false },
            { L"diminished-seventh", ChordType::Diminished7, false },
            { L"augmented-seventh", ChordType::Augmented7, false },
            { L"half-diminished", ChordType::HalfDiminished, false },
            { L"major-minor", ChordType::MinorMajor7, false },
            { L"major-sixth", ChordType::Sixth, false },
            { L"minor-sixth", ChordType::Minor6, false },
            { L"dominant-ninth", ChordType::Ninth, false },
            { L"major-ninth", ChordType::Major9, false },
            { L"minor-ninth", ChordType::Minor9, false },
            { L"dominant-11th", ChordType::Eleventh, false },
            { L"major-11th", ChordType::Major11, false },
            { L"minor-11th", ChordType::Minor11, false },
            { L"dominant-13th", ChordType::Thirteenth, false },
            { L"major-13th", ChordType::Major13, false },
            { L"minor-13th", ChordType::Minor13, false },
            { L"suspended-second", ChordType::Sus2, false },
            { L"suspended-fourth", ChordType::Sus4, false },
            { L"power", ChordType::Power, false },
            { L"Neapolitan", ChordType::Major, false },
            { L"French", ChordType::SeventhFlat5, false },
            { L"German", ChordType::Seventh, false },
            { L"Tristan", ChordType::HalfDiminished, false },

            // An Italian sixth has no fifth; it sounds like a dominant seventh without one.
            { L"Italian", ChordType::Seventh, true },
        };

        // The chord type whose notes are these, or the nearest, with approximated set.
        ChordType MatchChordType(_In_ std::vector<int> const& semitones, _In_ ChordType fallback, _Inout_ bool& approximated)
        {
            std::array<bool, 12> wanted{};

            for (auto const s : semitones)
            {
                wanted[static_cast<size_t>(Mod12(s))] = true;
            }

            auto best = fallback;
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

        // Semitones above the root of each degree a chord symbol names.
        std::optional<int> DegreeSemitones(_In_ int degree) noexcept
        {
            switch (degree)
            {
            case 1: return 0;
            case 2: return 2;
            case 3: return 4;
            case 4: return 5;
            case 5: return 7;
            case 6: return 9;
            case 7: return 10;      // a chord symbol's 7 is the dominant seventh
            case 9: return 14;
            case 11: return 17;
            case 13: return 21;
            default: return std::nullopt;
            }
        }

        // The degree a note of a chord plays, from its semitones above the root: 3 for a minor or
        // major third, 5 for a flat, plain or sharp fifth, and so on.
        int DegreeOf(_In_ int semitones, _In_ ChordType type) noexcept
        {
            if (semitones == 9 && type == ChordType::Diminished7)
            {
                return 7;
            }

            if (semitones <= 0) return 1;
            if (semitones == 1 || semitones == 2) return 2;
            if (semitones <= 4) return 3;
            if (semitones == 5) return 4;
            if (semitones <= 8) return 5;
            if (semitones == 9) return 6;
            if (semitones <= 11) return 7;
            if (semitones <= 16) return 9;
            if (semitones <= 19) return 11;
            return 13;
        }

        // Applies degree elements (add, alter, subtract) to the type's notes. Approximated when
        // the result isn't one of the app's chord types.
        ChordType ApplyDegrees(_In_ XmlNode const& harmony, _In_ ChordType type, _Inout_ bool& approximated)
        {
            struct Tone
            {
                int Degree;
                int Semitones;
            };

            std::vector<Tone> tones{};
            auto any{ false };

            for (auto const interval : midiapp::ChordIntervals(type))
            {
                tones.push_back(Tone{ DegreeOf(interval, type), interval });
            }

            for (auto const& degree : harmony.Children)
            {
                if (degree.Name != L"degree")
                {
                    continue;
                }

                any = true;
                auto const value = WholeNumber(NumberOf(degree.Child(L"degree-value")), 1, 13);
                auto const alter = WholeNumber(NumberOf(degree.Child(L"degree-alter")), -2, 2).value_or(0);
                auto const kind = TextOf(degree.Child(L"degree-type"));
                auto const natural = value.has_value() ? DegreeSemitones(*value) : std::nullopt;

                if (!natural.has_value())
                {
                    approximated = true;
                    continue;
                }

                auto const existing = std::find_if(tones.begin(), tones.end(), [&](Tone const& tone) { return tone.Degree == *value; });

                if (kind == L"add" || (kind == L"alter" && existing == tones.end()))
                {
                    tones.push_back(Tone{ *value, *natural + alter });
                }
                else if (kind == L"alter")
                {
                    existing->Semitones = *natural + alter;
                }
                else if (kind == L"subtract")
                {
                    if (existing != tones.end())
                    {
                        tones.erase(existing);
                    }
                }
                else
                {
                    approximated = true;
                }
            }

            if (!any)
            {
                return type;
            }

            std::vector<int> notes{};

            for (auto const& tone : tones)
            {
                notes.push_back(tone.Semitones);
            }

            return MatchChordType(notes, type, approximated);
        }

        // ---------------------------------------------------------------- keys

        struct ModeEntry
        {
            std::wstring_view Name;
            int FromMajor;              // semitones from the major key with the same signature
            ScaleKind Scale;
            bool Approximated;
        };

        constexpr ModeEntry Modes[]
        {
            { L"major", 0, ScaleKind::Major, false },
            { L"ionian", 0, ScaleKind::Major, false },
            { L"none", 0, ScaleKind::Major, false },
            { L"minor", 9, ScaleKind::NaturalMinor, false },
            { L"aeolian", 9, ScaleKind::NaturalMinor, false },
            { L"dorian", 2, ScaleKind::Dorian, false },
            { L"phrygian", 4, ScaleKind::Phrygian, false },
            { L"lydian", 5, ScaleKind::Lydian, false },
            { L"mixolydian", 7, ScaleKind::Mixolydian, false },

            // The app has no Locrian. Phrygian shares all but one note with it.
            { L"locrian", 11, ScaleKind::Phrygian, true },
        };

        // ---------------------------------------------------------------- a part, played

        struct TempoMark
        {
            int64_t Tick{ 0 };
            double BeatsPerMinute{ 120 };
        };

        struct HarmonyMark
        {
            int64_t Tick{ 0 };
            bool NoChord{ false };
            ChordEvent Chord{};
        };

        struct Shared
        {
            MusicXmlChanges& Changes;
            std::vector<Tag>& SongTags;
            std::vector<TempoMark> Tempo{};
            std::vector<HarmonyMark> Chords{};
            std::vector<KeyChange> Keys{};
            // Text views point into the score's XML tree, which lives until every part is read.
            std::map<std::pair<int64_t, std::wstring_view>, PartInfo const*> RehearsalParts{};
            size_t TagCount{ 0 };
            size_t Notes{ 0 };

            // The score's <lyric-language> list, read once.
            MusicXmlLyricLanguages const* LyricLanguages{ nullptr };
        };

        // A language the main words were chosen in, and how often.
        struct LanguageCount
        {
            // Lowercase, to compare.
            std::wstring Key{};

            // As the file first writes it.
            std::wstring Language{};
            size_t Count{ 0 };
        };

        // Words in one language other than the main words', from one part.
        struct OtherLanguageLyrics
        {
            std::wstring Key{};
            std::wstring Language{};
            std::vector<Lyric> Syllables{};
            std::unordered_set<XmlNode const*> Used{};
        };

        bool EarlierTag(_In_ Tag const& a, _In_ Tag const& b) noexcept
        {
            return a.Tick < b.Tick;
        }

        struct PendingGrace
        {
            uint8_t Number{ 0 };
            uint8_t Channel{ 0 };
            uint16_t Velocity{ 0 };
            bool Chord{ false };
        };

        uint16_t Velocity16(_In_ double velocity) noexcept
        {
            auto const seven = static_cast<uint32_t>(std::clamp(std::lround(velocity), 1L, 127L));
            return static_cast<uint16_t>(ScaleUp(seven, 7, 16));
        }

        std::optional<double> MarkVelocity(_In_ XmlNode const& dynamics) noexcept
        {
            constexpr std::pair<std::wstring_view, double> Marks[]
            {
                { L"pppppp", 5 }, { L"ppppp", 8 }, { L"pppp", 12 }, { L"ppp", 20 }, { L"pp", 33 }, { L"p", 49 },
                { L"mp", 64 }, { L"mf", 80 }, { L"f", 96 }, { L"ff", 112 }, { L"fff", 124 },
                { L"ffff", 127 }, { L"fffff", 127 }, { L"ffffff", 127 },
            };

            for (auto const& child : dynamics.Children)
            {
                for (auto const& [name, velocity] : Marks)
                {
                    if (child.Name == name)
                    {
                        return velocity;
                    }
                }
            }

            return std::nullopt;
        }

        class PartReader
        {
        public:
            PartReader(
                _In_ PartInfo const& info,
                _In_ std::vector<XmlNode const*> const& measures,
                _In_ std::vector<WrittenMeasure> const& written,
                _In_ bool readsKeys,
                _Inout_ Shared& shared,
                _Inout_ std::vector<Tag>& trackTags,
                _Inout_ Clip& clip) noexcept :
                m_info(info), m_measures(measures), m_written(written), m_readsKeys(readsKeys), m_shared(shared), m_trackTags(trackTags), m_clip(clip)
            {
            }

            void Play(_In_ Played const& played, _In_ int64_t start)
            {
                if (played.Measure >= m_measures.size() || played.Measure >= m_written.size())
                {
                    return;
                }

                auto const& measure = *m_measures[played.Measure];
                m_state = m_written[played.Measure].Start;
                m_start = start;
                m_cursor = 0;
                m_lastStart = 0;

                for (auto const& child : measure.Children)
                {
                    if (child.Name == L"note")
                    {
                        ReadNote(child, played.Pass);
                    }
                    else if (child.Name == L"backup")
                    {
                        m_cursor = std::max(0.0, m_cursor - TicksOf(NumberOf(child.Child(L"duration")), m_state.Divisions));
                    }
                    else if (child.Name == L"forward")
                    {
                        m_cursor += TicksOf(NumberOf(child.Child(L"duration")), m_state.Divisions);
                    }
                    else if (child.Name == L"attributes")
                    {
                        ReadAttributes(child);
                    }
                    else if (child.Name == L"direction")
                    {
                        ReadDirection(child);
                    }
                    else if (child.Name == L"sound")
                    {
                        ReadSound(child, Tick(m_cursor));
                    }
                    else if (child.Name == L"harmony")
                    {
                        ReadHarmony(child);
                    }
                }
            }

            std::vector<Lyric>& Lyrics() noexcept { return m_lyrics; }
            std::unordered_set<XmlNode const*> const& UsedLyricNodes() const noexcept { return m_usedLyrics; }
            std::vector<OtherLanguageLyrics>& OtherLanguages() noexcept { return m_otherLanguages; }
            std::vector<LanguageCount> const& ChosenLanguages() const noexcept { return m_chosenLanguages; }

        private:
            int64_t Tick(_In_ double position) const noexcept
            {
                return m_start + static_cast<int64_t>(std::llround(std::max(0.0, position)));
            }

            Instrument const* FindInstrument(_In_opt_ XmlNode const* note) const noexcept
            {
                if (note != nullptr)
                {
                    if (auto const chosen = note->Child(L"instrument"); chosen != nullptr)
                    {
                        if (auto const id = chosen->Attribute(L"id"); id != nullptr)
                        {
                            for (auto const& instrument : m_info.Instruments)
                            {
                                if (instrument.Id == Trimmed(*id))
                                {
                                    return &instrument;
                                }
                            }
                        }
                    }
                }

                return m_info.Instruments.empty() ? nullptr : &m_info.Instruments.front();
            }

            void ReadAttributes(_In_ XmlNode const& attributes)
            {
                ReadWrittenState(attributes, m_state);

                if (!m_readsKeys)
                {
                    return;
                }

                auto const key = attributes.Child(L"key");

                if (key == nullptr)
                {
                    return;
                }

                auto const fifths = WholeNumber(NumberOf(key->Child(L"fifths")), -11, 11);

                if (!fifths.has_value())
                {
                    // Written note by note (key-step and key-alter), which the app has no key for.
                    ++m_shared.Changes.ChangedKeys;
                    return;
                }

                auto const modeText = TextOf(key->Child(L"mode"));
                auto const* mode = &Modes[0];
                auto known = modeText.empty();

                for (auto const& entry : Modes)
                {
                    if (entry.Name == modeText)
                    {
                        mode = &entry;
                        known = true;
                    }
                }

                if (!known || mode->Approximated)
                {
                    ++m_shared.Changes.ChangedKeys;
                }

                // A transposing part's key is written, so it moves to sound with the notes.
                KeyChange change{};
                change.Tick = Tick(m_cursor);
                change.Root = static_cast<uint8_t>(Mod12(*fifths * 7 + mode->FromMajor + m_state.Transpose));
                change.Scale = mode->Scale;

                if (m_shared.Keys.size() < MaximumHarmonyEvents)
                {
                    m_shared.Keys.push_back(change);
                }
            }

            void ReadSound(_In_ XmlNode const& sound, _In_ int64_t tick)
            {
                if (auto const dynamics = AttributeNumber(sound, L"dynamics"); dynamics.has_value() && *dynamics >= 0)
                {
                    m_velocity = std::clamp(ForteVelocity * *dynamics / 100.0, 1.0, 127.0);
                }

                if (auto const tempo = AttributeNumber(sound, L"tempo"); tempo.has_value() && *tempo > 0)
                {
                    AddTempo(tick, *tempo);
                }

                // A change of sound partway through the part.
                for (auto const& child : sound.Children)
                {
                    if (child.Name != L"midi-instrument")
                    {
                        continue;
                    }

                    auto const change = ReadMidiInstrument(child);
                    auto const known = FindById(change.Id);
                    auto const& program = change.Program;

                    if (!program.has_value() || m_clip.Events.size() >= Limits.MaximumEventsPerClip)
                    {
                        continue;
                    }

                    TrackSound chosen{};
                    chosen.Set = true;
                    chosen.Program = *program;

                    if (auto const bank = change.Bank.has_value() ? change.Bank : (known != nullptr ? known->Bank : std::nullopt); bank.has_value())
                    {
                        chosen.HasBank = true;
                        chosen.BankMsb = static_cast<uint8_t>((*bank >> 7) & 0x7F);
                        chosen.BankLsb = static_cast<uint8_t>(*bank & 0x7F);
                    }

                    auto const channel = change.Channel.has_value() ? *change.Channel :
                        (known != nullptr && known->Channel.has_value() ? *known->Channel : uint8_t{ 0 });

                    auto message = SoundMessage(chosen, channel);
                    message.Tick = tick;
                    m_clip.Events.push_back(message);
                }
            }

            Instrument const* FindById(_In_ std::wstring const& id) const noexcept
            {
                for (auto const& instrument : m_info.Instruments)
                {
                    if (!id.empty() && instrument.Id == id)
                    {
                        return &instrument;
                    }
                }

                return m_info.Instruments.empty() ? nullptr : &m_info.Instruments.front();
            }

            void AddTempo(_In_ int64_t tick, _In_ double beatsPerMinute)
            {
                if (m_shared.Tempo.size() < Limits.MaximumTempoPoints)
                {
                    m_shared.Tempo.push_back(TempoMark{ tick, std::clamp(beatsPerMinute, MinimumBeatsPerMinute, MaximumBeatsPerMinute) });
                }
            }

            // An offset moves a direction or chord symbol from where it's written, in divisions.
            double Offset(_In_ XmlNode const& node) const noexcept
            {
                auto const value = NumberOf(node.Child(L"offset")).value_or(0);
                return TicksOf(std::abs(value), m_state.Divisions) * (value < 0 ? -1.0 : 1.0);
            }

            void ReadTag(_In_ XmlNode const& mark, _In_ int64_t tick)
            {
                auto text = std::wstring_view{ mark.Text }.substr(0, Limits.MaximumTextLength);
                if (!text.empty() && text.back() >= 0xD800 && text.back() <= 0xDBFF)
                {
                    text.remove_suffix(1); // The length limit split a surrogate pair.
                }
                if (Trimmed(text).empty())
                {
                    return;
                }

                bool const rehearsal = mark.Name == L"rehearsal";
                bool const fits = m_shared.TagCount < Limits.MaximumTags && tick <= Limits.MaximumTick;
                if (rehearsal)
                {
                    // A rehearsal printed on several parts is one song tag. Keep all the marks
                    // from the first part that has this text at this played tick.
                    auto const key = std::pair{ tick, text };
                    auto& owners = m_shared.RehearsalParts;
                    auto const first = fits ? owners.try_emplace(key, &m_info).first : owners.find(key);
                    if (first != owners.end() && first->second != &m_info)
                    {
                        return;
                    }
                }

                if (!fits)
                {
                    ++m_shared.Changes.TagsOverLimit;
                    return;
                }

                (rehearsal ? m_shared.SongTags : m_trackTags).push_back(Tag{ tick, std::wstring{ text } });
                ++m_shared.TagCount;
            }

            void ReadDirection(_In_ XmlNode const& direction)
            {
                auto const tick = Tick(m_cursor + Offset(direction));
                auto const sound = direction.Child(L"sound");

                if (sound != nullptr)
                {
                    ReadSound(*sound, tick);
                }

                auto const saysDynamics = sound != nullptr && sound->Attribute(L"dynamics") != nullptr;
                auto const saysTempo = sound != nullptr && sound->Attribute(L"tempo") != nullptr;
                auto const placement = direction.Attribute(L"placement");
                auto const above = placement != nullptr && Trimmed(*placement) == L"above";

                for (auto const& type : direction.Children)
                {
                    if (type.Name != L"direction-type")
                    {
                        continue;
                    }

                    for (auto const& mark : type.Children)
                    {
                        if (mark.Name == L"dynamics" && !saysDynamics)
                        {
                            if (auto const velocity = MarkVelocity(mark); velocity.has_value())
                            {
                                m_velocity = *velocity;
                            }
                        }
                        else if (mark.Name == L"metronome" && !saysTempo)
                        {
                            ReadMetronome(mark, tick);
                        }
                        else if (mark.Name == L"rehearsal" || (mark.Name == L"words" && above))
                        {
                            // Below-staff words can be loose lyrics. Words never cause a jump;
                            // playback follows the sound element, not its printed instruction.
                            ReadTag(mark, tick);
                        }
                    }
                }
            }

            void ReadMetronome(_In_ XmlNode const& metronome, _In_ int64_t tick)
            {
                constexpr std::pair<std::wstring_view, double> Units[]
                {
                    { L"breve", 8 }, { L"whole", 4 }, { L"half", 2 }, { L"quarter", 1 }, { L"eighth", 0.5 },
                    { L"16th", 0.25 }, { L"32nd", 0.125 },
                };

                auto const unit = TextOf(metronome.Child(L"beat-unit"));
                auto const perMinute = NumberOf(metronome.Child(L"per-minute"));

                if (!perMinute.has_value() || *perMinute <= 0)
                {
                    return;
                }

                for (auto const& [name, quarters] : Units)
                {
                    if (name == unit)
                    {
                        auto const dotted = metronome.Child(L"beat-unit-dot") != nullptr ? 1.5 : 1.0;
                        AddTempo(tick, *perMinute * quarters * dotted);
                        return;
                    }
                }
            }

            void ReadHarmony(_In_ XmlNode const& harmony)
            {
                HarmonyMark mark{};
                mark.Tick = Tick(m_cursor + Offset(harmony));

                auto const kind = TextOf(harmony.Child(L"kind"));

                if (kind == L"none")
                {
                    mark.NoChord = true;
                    m_shared.Chords.push_back(mark);
                    return;
                }

                auto const root = harmony.Child(L"root");
                auto const rootStep = root == nullptr ? std::nullopt : StepPitchClass(TextOf(root->Child(L"root-step")));

                if (!rootStep.has_value() || kind == L"pedal")
                {
                    // A Roman numeral or function with no root, or a pedal note.
                    ++m_shared.Changes.SkippedChords;
                    return;
                }

                auto approximated{ false };
                auto type = ChordType::Major;
                auto known{ false };

                for (auto const& entry : Kinds)
                {
                    if (entry.Name == kind)
                    {
                        type = entry.Type;
                        approximated = entry.Approximated;
                        known = true;
                    }
                }

                if (!known && kind != L"other")
                {
                    approximated = true;
                }

                type = ApplyDegrees(harmony, type, approximated);

                auto const rootAlter = std::lround(NumberOf(root->Child(L"root-alter")).value_or(0));
                auto const rootClass = Mod12(*rootStep + static_cast<int>(std::clamp(rootAlter, -2L, 2L)) + m_state.Transpose);

                mark.Chord.Root = static_cast<uint8_t>(rootClass);
                mark.Chord.Type = type;

                if (auto const bass = harmony.Child(L"bass"); bass != nullptr)
                {
                    if (auto const step = StepPitchClass(TextOf(bass->Child(L"bass-step"))); step.has_value())
                    {
                        auto const alter = std::lround(NumberOf(bass->Child(L"bass-alter")).value_or(0));
                        auto const bassClass = Mod12(*step + static_cast<int>(std::clamp(alter, -2L, 2L)) + m_state.Transpose);

                        if (bassClass != rootClass)
                        {
                            mark.Chord.Bass = static_cast<uint8_t>(bassClass);
                        }
                    }
                }
                else if (auto const inversion = WholeNumber(NumberOf(harmony.Child(L"inversion")), 1, 6); inversion.has_value())
                {
                    auto const intervals = midiapp::ChordIntervals(type);

                    if (static_cast<size_t>(*inversion) < intervals.size())
                    {
                        mark.Chord.Bass = static_cast<uint8_t>(Mod12(rootClass + intervals[static_cast<size_t>(*inversion)]));
                    }
                    else
                    {
                        approximated = true;
                    }
                }

                if (approximated)
                {
                    ++m_shared.Changes.ApproximatedChords;
                }

                m_shared.Chords.push_back(mark);
            }

            void ReadNote(_In_ XmlNode const& note, _In_ int pass)
            {
                auto const grace = note.Child(L"grace") != nullptr;
                auto const chord = note.Child(L"chord") != nullptr;
                auto const duration = grace ? 0.0 : TicksOf(NumberOf(note.Child(L"duration")), m_state.Divisions);

                double start{ 0 };

                if (grace)
                {
                    start = m_cursor;
                }
                else if (chord)
                {
                    start = m_lastStart;
                }
                else
                {
                    start = m_cursor;
                    m_lastStart = m_cursor;
                    m_cursor += duration;
                }

                if (note.Child(L"rest") != nullptr)
                {
                    return;
                }

                if (note.Child(L"cue") != nullptr)
                {
                    ++m_shared.Changes.CueNotes;
                    return;
                }

                auto const instrument = FindInstrument(&note);
                auto const channel = instrument != nullptr && instrument->Channel.has_value() ? *instrument->Channel : uint8_t{ 0 };

                std::optional<int> number{};

                if (auto const pitch = note.Child(L"pitch"); pitch != nullptr)
                {
                    auto const step = StepPitchClass(TextOf(pitch->Child(L"step")));
                    auto const octave = WholeNumber(NumberOf(pitch->Child(L"octave")), 0, 9);
                    auto const alter = NumberOf(pitch->Child(L"alter")).value_or(0);

                    if (step.has_value() && octave.has_value() && std::abs(alter) <= 4)
                    {
                        if (alter != std::round(alter))
                        {
                            ++m_shared.Changes.RoundedMicrotones;
                        }

                        number = (*octave + 1) * 12 + *step + static_cast<int>(std::lround(alter)) + m_state.Transpose;
                    }
                }
                else if (auto const unpitched = note.Child(L"unpitched"); unpitched != nullptr)
                {
                    if (instrument != nullptr && instrument->Unpitched.has_value())
                    {
                        number = *instrument->Unpitched;
                    }
                    else
                    {
                        auto const step = StepPitchClass(TextOf(unpitched->Child(L"display-step")));
                        auto const octave = WholeNumber(NumberOf(unpitched->Child(L"display-octave")), 0, 9);

                        if (step.has_value() && octave.has_value())
                        {
                            number = (*octave + 1) * 12 + *step;
                        }
                    }
                }

                if (!number.has_value())
                {
                    return;
                }

                if (*number < 0 || *number > 127)
                {
                    ++m_shared.Changes.NotesOutOfRange;
                    return;
                }

                auto velocity = m_velocity;

                if (auto const percent = AttributeNumber(note, L"dynamics"); percent.has_value() && *percent >= 0)
                {
                    velocity = std::clamp(ForteVelocity * *percent / 100.0, 1.0, 127.0);
                }

                auto const voiceText = TextOf(note.Child(L"voice"));
                std::wstring const voice{ voiceText.empty() ? std::wstring_view{ L"1" } : voiceText };

                if (grace)
                {
                    ++m_shared.Changes.GraceNotes;

                    auto& pending = m_graces[voice];

                    if (pending.size() < 64)
                    {
                        pending.push_back(PendingGrace{ static_cast<uint8_t>(*number), channel, Velocity16(velocity), chord });
                    }

                    return;
                }

                auto const tick = Tick(start);
                auto const length = Tick(start + duration) - tick;

                if (length <= 0)
                {
                    return;
                }

                if (!chord)
                {
                    PlaceGraces(voice, tick);
                }

                auto tieStart{ false };
                auto tieStop{ false };
                auto ties{ false };

                for (auto const& child : note.Children)
                {
                    if (child.Name == L"tie")
                    {
                        ties = true;
                        auto const type = child.Attribute(L"type");
                        tieStart = tieStart || (type != nullptr && Trimmed(*type) == L"start");
                        tieStop = tieStop || (type != nullptr && Trimmed(*type) == L"stop");
                    }
                }

                // Only the drawn tie: used when the file has no tie elements.
                if (!ties)
                {
                    if (auto const notations = note.Child(L"notations"); notations != nullptr)
                    {
                        for (auto const& child : notations->Children)
                        {
                            if (child.Name == L"tied")
                            {
                                auto const type = child.Attribute(L"type");
                                tieStart = tieStart || (type != nullptr && Trimmed(*type) == L"start");
                                tieStop = tieStop || (type != nullptr && Trimmed(*type) == L"stop");
                            }
                        }
                    }
                }

                AddNote(static_cast<uint8_t>(*number), channel, Velocity16(velocity), tick, length, tieStart, tieStop);
                ReadLyric(note, tick, pass);
            }

            void PlaceGraces(_In_ std::wstring const& voice, _In_ int64_t tick)
            {
                auto const found = m_graces.find(voice);

                if (found == m_graces.end() || found->second.empty())
                {
                    return;
                }

                auto const& pending = found->second;
                size_t groups{ 0 };

                for (auto const& grace : pending)
                {
                    groups += grace.Chord ? 0 : 1;
                }

                groups = std::max<size_t>(groups, 1);
                size_t group{ 0 };

                for (size_t i = 0; i < pending.size(); ++i)
                {
                    if (i > 0 && !pending[i].Chord)
                    {
                        ++group;
                    }

                    auto const back = static_cast<int64_t>(groups - std::min(group, groups - 1)) * MusicXmlGraceTicks;
                    auto const at = std::max<int64_t>(0, tick - back);
                    auto const length = std::max<int64_t>(1, std::min(MusicXmlGraceTicks, tick - at));
                    AddNote(pending[i].Number, pending[i].Channel, pending[i].Velocity, at, length, false, false);
                }

                m_graces.erase(found);
            }

            void AddNote(
                _In_ uint8_t number,
                _In_ uint8_t channel,
                _In_ uint16_t velocity,
                _In_ int64_t tick,
                _In_ int64_t length,
                _In_ bool tieStart,
                _In_ bool tieStop)
            {
                auto const key = static_cast<uint16_t>((channel << 8) | number);

                // The second half of a tie lengthens the note it's tied to.
                if (tieStop)
                {
                    if (auto const open = m_openTies.find(key); open != m_openTies.end() && open->second < m_clip.Notes.size())
                    {
                        auto& tied = m_clip.Notes[open->second];

                        if (std::abs(tied.Tick + tied.Length - tick) <= TieSlack)
                        {
                            tied.Length = std::max<int64_t>(1, tick + length - tied.Tick);

                            if (!tieStart)
                            {
                                m_openTies.erase(open);
                            }

                            return;
                        }
                    }
                }

                m_openTies.erase(key);

                if (m_shared.Notes >= MaximumNotes || m_clip.Notes.size() >= Limits.MaximumNotesPerClip)
                {
                    ++m_shared.Changes.NotesOverLimit;
                    return;
                }

                ++m_shared.Notes;

                Note added{};
                added.Tick = tick;
                added.Length = length;
                added.Channel = static_cast<uint8_t>(channel & 0x0F);
                added.Number = static_cast<uint8_t>(number & 0x7F);
                added.Velocity = velocity;
                added.ReleaseVelocity = 0x8000;
                m_clip.Notes.push_back(added);

                if (tieStart)
                {
                    m_openTies[key] = m_clip.Notes.size() - 1;
                }
            }

            // The verse for this time through: verse 2 on the second time through a repeat, when
            // there is one, otherwise the first.
            void ReadLyric(_In_ XmlNode const& note, _In_ int64_t tick, _In_ int pass)
            {
                XmlNode const* chosen{ nullptr };
                XmlNode const* first{ nullptr };
                XmlNode const* verseOne{ nullptr };
                auto const wanted = std::to_wstring(pass);

                for (auto const& child : note.Children)
                {
                    if (child.Name != L"lyric")
                    {
                        continue;
                    }

                    auto const number = child.Attribute(L"number");
                    auto const numbered = number == nullptr ? std::wstring_view{} : Trimmed(*number);

                    if (numbered == wanted)
                    {
                        chosen = &child;
                        break;
                    }

                    first = first == nullptr && numbered.empty() ? &child : first;
                    verseOne = verseOne == nullptr && numbered == L"1" ? &child : verseOne;
                }

                // Verse 1, or a lyric with no verse number.
                chosen = chosen != nullptr ? chosen : verseOne != nullptr ? verseOne : first;

                ReadOtherLanguages(note, chosen, tick, pass);

                if (chosen == nullptr || m_lyrics.size() >= Limits.MaximumLyrics)
                {
                    return;
                }

                Lyric syllable{};

                if (!ReadSyllable(*chosen, tick, syllable))
                {
                    return;
                }

                m_usedLyrics.insert(chosen);
                m_lyrics.push_back(std::move(syllable));
            }

            // What one lyric sings on a note. False when it has no words and doesn't hold one on.
            static bool ReadSyllable(_In_ XmlNode const& lyric, _In_ int64_t tick, _Out_ Lyric& syllable)
            {
                syllable = Lyric{};
                syllable.Tick = tick;

                auto const chosen = &lyric;
                auto elision{ false };

                for (auto const& child : chosen->Children)
                {
                    if (child.Name == L"elision")
                    {
                        elision = true;
                    }
                    else if (child.Name == L"text")
                    {
                        if (!syllable.Text.empty() && elision)
                        {
                            // An elision joins two syllables sung on one note, as the undertie shows.
                            syllable.Text.push_back(L'\u203F');
                        }

                        syllable.Text += CleanText(child.Text, MaximumNameLength);
                        elision = false;
                    }
                }

                if (syllable.Text.size() > MaximumNameLength)
                {
                    syllable.Text.resize(MaximumNameLength);
                }

                if (syllable.Text.empty() && chosen->Child(L"extend") == nullptr)
                {
                    return false;
                }

                auto const syllabic = TextOf(chosen->Child(L"syllabic"));
                auto const endsWord = syllabic.empty() || syllabic == L"single" || syllabic == L"end";

                if (!syllable.Text.empty())
                {
                    syllable.End = endsWord ? LyricEnd::Word : LyricEnd::None;
                }

                if (chosen->Child(L"end-paragraph") != nullptr)
                {
                    syllable.End = LyricEnd::Paragraph;
                }
                else if (chosen->Child(L"end-line") != nullptr)
                {
                    syllable.End = LyricEnd::Line;
                }

                return true;
            }

            // Lines in a language other than the main words' each become their own words, read on
            // the same path through the repeats. The main words are chosen just as before; this
            // only reads the lines next to them. A line counts when every part of its text has
            // one known language. Names mean nothing here.
            void ReadOtherLanguages(_In_ XmlNode const& note, _In_opt_ XmlNode const* chosen, _In_ int64_t tick, _In_ int pass)
            {
                std::vector<XmlNode const*> nodes{};
                std::vector<MusicXmlLyricSource> sources{};
                std::optional<size_t> chosenAt{};

                for (auto const& child : note.Children)
                {
                    if (child.Name != L"lyric")
                    {
                        continue;
                    }

                    chosenAt = &child == chosen ? std::optional<size_t>{ nodes.size() } : chosenAt;

                    MusicXmlLyricSource source{};
                    if (auto const value = child.Attribute(L"number"); value != nullptr) { source.Number = *value; }
                    if (auto const value = child.Attribute(L"name"); value != nullptr) { source.Name = *value; }
                    if (auto const value = child.Attribute(L"time-only"); value != nullptr) { source.TimeOnly = *value; }

                    for (auto const& run : child.Children)
                    {
                        if (run.Name == L"text")
                        {
                            MusicXmlLyricTextRun text{};

                            // xml:lang, as the reader names it without its prefix.
                            if (auto const value = run.Attribute(L"lang"); value != nullptr) { text.Language = *value; }
                            source.Runs.push_back(std::move(text));
                        }
                    }

                    nodes.push_back(&child);
                    sources.push_back(std::move(source));
                }

                if (nodes.empty() || m_shared.LyricLanguages == nullptr)
                {
                    return;
                }

                auto const read = ReadMusicXmlNoteLyrics(std::move(sources), *m_shared.LyricLanguages);

                auto const single = [&](size_t at) -> std::wstring const*
                {
                    auto const& line = read.Lyrics[at];
                    return line.Known.size() == 1 && !line.Conflict ? &line.Known.front() : nullptr;
                };

                auto const spelling = [&](size_t at) -> std::wstring
                {
                    for (auto const& run : read.Lyrics[at].Languages)
                    {
                        if (!run.Language.empty())
                        {
                            return run.Language;
                        }
                    }

                    return {};
                };

                std::vector<std::wstring> const* chosenKnown{ nullptr };

                if (chosenAt)
                {
                    chosenKnown = &read.Lyrics[*chosenAt].Known;

                    if (auto const key = single(*chosenAt); key != nullptr)
                    {
                        auto found = std::find_if(m_chosenLanguages.begin(), m_chosenLanguages.end(), [&](LanguageCount const& c) { return c.Key == *key; });

                        if (found == m_chosenLanguages.end() && m_chosenLanguages.size() < MaximumLyricStreams)
                        {
                            m_chosenLanguages.push_back(LanguageCount{ *key, spelling(*chosenAt), 0 });
                            found = std::prev(m_chosenLanguages.end());
                        }

                        if (found != m_chosenLanguages.end())
                        {
                            ++found->Count;
                        }
                    }
                }

                std::vector<std::wstring_view> done{};

                for (size_t i = 0; i < nodes.size(); ++i)
                {
                    auto const key = single(i);

                    if (chosenAt == i || key == nullptr ||
                        std::find(done.begin(), done.end(), std::wstring_view{ *key }) != done.end() ||
                        (chosenKnown != nullptr && std::find(chosenKnown->begin(), chosenKnown->end(), *key) != chosenKnown->end()))
                    {
                        continue;
                    }

                    done.push_back(*key);

                    // The lines in this language. One whose time-only lists this time through comes
                    // first; otherwise the one in the place this time through counts to, else the
                    // first, as the main words fall back to line 1.
                    std::optional<size_t> pick{};
                    std::vector<size_t> plain{};

                    for (size_t j = i; j < nodes.size(); ++j)
                    {
                        auto const other = single(j);

                        if (chosenAt == j || other == nullptr || *other != *key)
                        {
                            continue;
                        }

                        auto const& timeOnly = read.Lyrics[j].TimeOnly;

                        if (timeOnly.State == MusicXmlTimeOnlyState::Valid && timeOnly.Includes(pass))
                        {
                            pick = j;
                            break;
                        }

                        if (timeOnly.State == MusicXmlTimeOnlyState::Absent)
                        {
                            plain.push_back(j);
                        }
                    }

                    if (!pick && !plain.empty())
                    {
                        auto const place = static_cast<size_t>(std::max(pass, 1) - 1);
                        pick = place < plain.size() ? plain[place] : plain.front();
                    }

                    if (!pick)
                    {
                        continue;
                    }

                    auto found = std::find_if(m_otherLanguages.begin(), m_otherLanguages.end(), [&](OtherLanguageLyrics const& o) { return o.Key == *key; });

                    if (found == m_otherLanguages.end())
                    {
                        if (m_otherLanguages.size() >= MaximumLyricStreams)
                        {
                            continue;
                        }

                        m_otherLanguages.push_back(OtherLanguageLyrics{ *key, spelling(*pick) });
                        found = std::prev(m_otherLanguages.end());
                    }

                    Lyric syllable{};

                    if (found->Syllables.size() < Limits.MaximumLyrics && ReadSyllable(*nodes[*pick], tick, syllable))
                    {
                        found->Used.insert(nodes[*pick]);
                        found->Syllables.push_back(std::move(syllable));
                    }
                }
            }

            PartInfo const& m_info;
            std::vector<XmlNode const*> const& m_measures;
            std::vector<WrittenMeasure> const& m_written;
            bool const m_readsKeys;
            Shared& m_shared;
            std::vector<Tag>& m_trackTags;
            Clip& m_clip;

            WrittenState m_state{};
            int64_t m_start{ 0 };
            double m_cursor{ 0 };
            double m_lastStart{ 0 };
            double m_velocity{ MusicXmlDefaultVelocity };

            std::map<uint16_t, size_t> m_openTies{};
            std::map<std::wstring, std::vector<PendingGrace>> m_graces{};
            std::vector<Lyric> m_lyrics{};
            std::unordered_set<XmlNode const*> m_usedLyrics{};
            std::vector<OtherLanguageLyrics> m_otherLanguages{};
            std::vector<LanguageCount> m_chosenLanguages{};
        };

        // ---------------------------------------------------------------- the whole score

        ClipEvent ControllerMessage(_In_ uint8_t channel, _In_ uint8_t controller, _In_ uint8_t value) noexcept
        {
            ClipEvent message{};
            message.Words[0] = 0x40000000u | (0xBu << 20) | (static_cast<uint32_t>(channel & 0x0F) << 16) | (static_cast<uint32_t>(controller & 0x7F) << 8);
            message.Words[1] = ScaleUp(value & 0x7Fu, 7, 32);
            message.WordCount = 2;
            return message;
        }

        // Gives every instrument a channel: its own, 10 for drums, or the next one no part asked
        // for, so parts played on one synth don't take each other's sounds.
        void AssignChannels(_Inout_ std::vector<PartInfo>& parts)
        {
            std::array<bool, 16> used{};

            for (auto const& part : parts)
            {
                for (auto const& instrument : part.Instruments)
                {
                    if (instrument.Channel.has_value())
                    {
                        used[*instrument.Channel] = true;
                    }
                }
            }

            size_t next{ 0 };

            auto const freeChannel = [&]() -> uint8_t
            {
                for (size_t tries = 0; tries < 32; ++tries)
                {
                    auto const channel = static_cast<uint8_t>(next % 16);
                    ++next;

                    if (channel != 9 && (!used[channel] || tries >= 16))
                    {
                        used[channel] = true;
                        return channel;
                    }
                }

                return 0;
            };

            for (auto& part : parts)
            {
                if (part.Instruments.empty())
                {
                    part.Instruments.push_back(Instrument{});
                }

                std::optional<uint8_t> partChannel{};

                for (auto const& instrument : part.Instruments)
                {
                    if (instrument.Channel.has_value())
                    {
                        partChannel = instrument.Channel;
                        break;
                    }
                }

                auto const drums = std::any_of(part.Instruments.begin(), part.Instruments.end(),
                    [](Instrument const& instrument) { return instrument.Unpitched.has_value(); });

                for (auto& instrument : part.Instruments)
                {
                    if (!instrument.Channel.has_value())
                    {
                        if (!partChannel.has_value())
                        {
                            partChannel = drums ? uint8_t{ 9 } : freeChannel();
                        }

                        instrument.Channel = partChannel;
                    }
                }
            }
        }

        void SetUpTrack(_In_ PartInfo const& part, _Inout_ Track& track, _Inout_ Clip& clip)
        {
            std::vector<uint8_t> channels{};

            for (auto const& instrument : part.Instruments)
            {
                if (instrument.Channel.has_value() && std::find(channels.begin(), channels.end(), *instrument.Channel) == channels.end())
                {
                    channels.push_back(*instrument.Channel);
                }
            }

            // One channel: the track plays on it. Several: each note keeps its own.
            track.Destination.Channel = channels.size() == 1 ? static_cast<int8_t>(channels.front()) : static_cast<int8_t>(-1);

            bool first{ true };

            for (auto const& instrument : part.Instruments)
            {
                auto const channel = instrument.Channel.value_or(0);

                TrackSound sound{};

                if (instrument.Program.has_value())
                {
                    sound.Set = true;
                    sound.Program = *instrument.Program;

                    if (instrument.Bank.has_value())
                    {
                        sound.HasBank = true;
                        sound.BankMsb = static_cast<uint8_t>((*instrument.Bank >> 7) & 0x7F);
                        sound.BankLsb = static_cast<uint8_t>(*instrument.Bank & 0x7F);
                    }
                }

                if (first)
                {
                    // The part's first instrument is the track's sound, and its volume and pan
                    // are where the mixer reads them.
                    SetStartupSound(track.Startup, sound, channel);

                    if (instrument.Volume.has_value())
                    {
                        track.Startup.push_back(ControllerMessage(channel, 7, static_cast<uint8_t>(std::lround(*instrument.Volume * 127.0 / 100.0))));
                    }

                    if (instrument.Pan.has_value())
                    {
                        track.Startup.push_back(ControllerMessage(channel, 10,
                            static_cast<uint8_t>(std::clamp(std::lround(64.0 + *instrument.Pan * 63.5 / 90.0), 0L, 127L))));
                    }

                    first = false;
                }
                else if (sound.Set && channels.size() > 1)
                {
                    // Another instrument of the part, on a channel of its own: its sound goes
                    // at the start of the clip.
                    auto message = SoundMessage(sound, channel);
                    message.Tick = 0;
                    clip.Events.push_back(message);
                }
            }
        }

        ImportedMusicXml ImportScore(_Inout_ XmlNode& root, _In_ std::wstring const& fileName)
        {
            ImportedMusicXml result{};

            if (root.Name == L"score-timewise")
            {
                TimewiseToPartwise(root);
            }

            if (root.Name != L"score-partwise")
            {
                result.Status = MusicXmlStatus::NotMusicXml;
                return result;
            }

            // ---- names ----

            result.Title = CleanText(TextOf(root.Child(L"movement-title")), Limits.MaximumTextLength);

            if (result.Title.empty())
            {
                if (auto const work = root.Child(L"work"); work != nullptr)
                {
                    result.Title = CleanText(TextOf(work->Child(L"work-title")), Limits.MaximumTextLength);
                }
            }

            if (auto const identification = root.Child(L"identification"); identification != nullptr)
            {
                result.Copyright = CleanText(TextOf(identification->Child(L"rights")), Limits.MaximumTextLength);
            }

            // ---- parts ----

            std::vector<MusicXmlLyricLanguageDefault> lyricDefaults{};

            if (auto const defaults = root.Child(L"defaults"); defaults != nullptr)
            {
                for (auto const& child : defaults->Children)
                {
                    if (child.Name == L"lyric-language" && lyricDefaults.size() < MaximumParts)
                    {
                        MusicXmlLyricLanguageDefault entry{};
                        if (auto const value = child.Attribute(L"number"); value != nullptr) { entry.Number = *value; }
                        if (auto const value = child.Attribute(L"name"); value != nullptr) { entry.Name = *value; }
                        if (auto const value = child.Attribute(L"lang"); value != nullptr) { entry.Language = *value; }
                        lyricDefaults.push_back(std::move(entry));
                    }
                }
            }

            auto const lyricLanguages = ReadMusicXmlLyricLanguages(std::move(lyricDefaults));

            auto partInfos = ReadPartList(root.Child(L"part-list"));
            std::vector<PartInfo> infos{};
            std::vector<std::vector<XmlNode const*>> measures{};

            for (auto const& child : root.Children)
            {
                if (child.Name != L"part")
                {
                    continue;
                }

                if (infos.size() >= MaximumParts)
                {
                    ++result.Changes.PartsOverLimit;
                    continue;
                }

                auto const id = child.Attribute(L"id");
                auto const match = std::find_if(partInfos.begin(), partInfos.end(),
                    [&](PartInfo const& info) { return id != nullptr && info.Id == Trimmed(*id); });

                infos.push_back(match != partInfos.end() ? *match : PartInfo{});

                std::vector<XmlNode const*> list{};

                for (auto const& measure : child.Children)
                {
                    if (measure.Name == L"measure")
                    {
                        if (list.size() >= MaximumWrittenMeasures)
                        {
                            result.Changes.CutShort = true;
                            break;
                        }

                        list.push_back(&measure);
                    }
                }

                measures.push_back(std::move(list));
            }

            AssignChannels(infos);

            // ---- the first pass: lengths, divisions and transposition as written ----

            size_t measureCount{ 0 };

            for (auto const& list : measures)
            {
                measureCount = std::max(measureCount, list.size());
            }

            std::vector<std::vector<WrittenMeasure>> written(measures.size());
            std::vector<Flow> flows(measureCount);
            std::vector<std::optional<Meter>> meters(measureCount);
            std::optional<size_t> meterPart{};
            std::optional<size_t> keyPart{};

            for (size_t part = 0; part < measures.size(); ++part)
            {
                WrittenState state{};
                std::optional<Meter> meter{};

                for (size_t index = 0; index < measures[part].size(); ++index)
                {
                    auto const& measure = *measures[part][index];
                    WrittenMeasure entry{};
                    entry.Start = state;

                    double cursor{ 0 };
                    double longest{ 0 };

                    for (auto const& child : measure.Children)
                    {
                        if (child.Name == L"attributes")
                        {
                            ReadWrittenState(child, state);

                            if (auto const time = child.Child(L"time"); time != nullptr)
                            {
                                if (!meterPart.has_value() || *meterPart == part)
                                {
                                    meterPart = part;
                                    meter = ReadTime(*time);

                                    if (!meter.has_value())
                                    {
                                        ++result.Changes.SkippedMeters;
                                    }
                                }
                            }

                            if (!keyPart.has_value() && child.Child(L"key") != nullptr)
                            {
                                keyPart = part;
                            }
                        }
                        else if (child.Name == L"note")
                        {
                            if (child.Child(L"grace") == nullptr && child.Child(L"chord") == nullptr)
                            {
                                cursor += TicksOf(NumberOf(child.Child(L"duration")), state.Divisions);
                            }
                        }
                        else if (child.Name == L"backup")
                        {
                            cursor = std::max(0.0, cursor - TicksOf(NumberOf(child.Child(L"duration")), state.Divisions));
                        }
                        else if (child.Name == L"forward")
                        {
                            cursor += TicksOf(NumberOf(child.Child(L"duration")), state.Divisions);
                        }

                        longest = std::max(longest, cursor);
                    }

                    entry.Length = longest;
                    written[part].push_back(entry);

                    ReadFlow(measure, flows[index]);

                    if (meterPart.has_value() && *meterPart == part)
                    {
                        meters[index] = meter;
                    }
                }
            }

            // The meter each measure is written in; 4/4 until a score says.
            std::vector<Meter> nominal(measureCount);
            {
                Meter current{};

                for (size_t index = 0; index < measureCount; ++index)
                {
                    if (meters[index].has_value())
                    {
                        current = *meters[index];
                    }

                    nominal[index] = current;
                }
            }

            auto const barTicks = [](Meter const& meter) { return static_cast<int64_t>(meter.Numerator) * TicksPerQuarterNote * 4 / meter.Denominator; };

            // A measure lasts as long as its longest part. An empty one lasts a bar.
            std::vector<int64_t> lengths(measureCount);

            for (size_t index = 0; index < measureCount; ++index)
            {
                double longest{ 0 };

                for (auto const& part : written)
                {
                    if (index < part.size())
                    {
                        longest = std::max(longest, part[index].Length);
                    }
                }

                auto const length = static_cast<int64_t>(std::llround(longest));
                lengths[index] = length > 0 ? length : barTicks(nominal[index]);
            }

            // ---- the order the measures play in ----

            auto played = Unroll(flows, result.Changes);

            // A pickup measure: the song starts partway into the first bar, so the notes after it
            // land on the beats.
            int64_t offset{ 0 };

            if (!played.empty() && played.front().Measure == 0)
            {
                auto const bar = barTicks(nominal[0]);

                if (lengths[0] < bar)
                {
                    offset = bar - lengths[0];
                }
            }

            std::vector<int64_t> starts{};
            starts.reserve(played.size());
            auto tick = offset;

            for (size_t i = 0; i < played.size(); ++i)
            {
                auto const length = lengths[played[i].Measure];

                if (tick + length > Limits.MaximumTick)
                {
                    result.Changes.CutShort = true;
                    played.resize(i);
                    break;
                }

                starts.push_back(tick);
                tick += length;
            }

            auto const songEnd = tick;

            // ---- meter: each played measure in its own meter, so bars stay on the grid ----

            for (size_t i = 0; i < played.size(); ++i)
            {
                auto const index = played[i].Measure;
                auto meter = nominal[index];
                auto const length = lengths[index];
                auto const pickup = i == 0 && offset > 0;

                if (!pickup && length != barTicks(meter))
                {
                    // A short or long measure: the same beat in a count that fits, or a smaller beat.
                    auto fitted{ false };

                    for (int denominator = meter.Denominator; denominator <= 32 && !fitted; denominator *= 2)
                    {
                        auto const beat = TicksPerQuarterNote * 4 / denominator;

                        if (length % beat == 0 && length / beat >= 1 && length / beat <= 32)
                        {
                            meter = Meter{ static_cast<uint8_t>(length / beat), static_cast<uint8_t>(denominator) };
                            fitted = true;
                        }
                    }

                    if (!fitted)
                    {
                        ++result.Changes.SkippedMeters;
                    }
                }

                auto const at = i == 0 ? 0 : starts[i];

                if (result.Meter.empty() || result.Meter.back().Numerator != meter.Numerator || result.Meter.back().Denominator != meter.Denominator)
                {
                    if (result.Meter.size() < Limits.MaximumTempoPoints)
                    {
                        result.Meter.push_back(MeterChange{ at, meter.Numerator, meter.Denominator });
                    }
                }
            }

            if (result.Meter.empty())
            {
                result.Meter.push_back(MeterChange{});
            }

            // ---- each part, played ----

            Shared shared{ result.Changes, result.Tags };
            shared.LyricLanguages = &lyricLanguages;
            std::vector<Track> tracks(infos.size());
            std::vector<Clip> clips(infos.size());
            std::vector<std::vector<Lyric>> lyrics(infos.size());
            size_t lyricsTotal{ 0 };
            std::vector<std::unordered_set<XmlNode const*>> lyricNodesUsed(infos.size());
            std::vector<std::vector<OtherLanguageLyrics>> otherLanguages(infos.size());
            std::vector<std::vector<LanguageCount>> chosenLanguages(infos.size());

            for (auto const& list : measures)
            {
                for (auto const measure : list)
                {
                    for (auto const& child : measure->Children)
                    {
                        if (child.Name == L"note")
                        {
                            for (auto const& lyric : child.Children)
                            {
                                lyricsTotal += lyric.Name == L"lyric" ? 1 : 0;
                            }
                        }
                    }
                }
            }

            for (size_t part = 0; part < infos.size(); ++part)
            {
                auto& track = tracks[part];
                auto& clip = clips[part];

                track.Id = NewId(L"t");
                track.Name = infos[part].Name;

                clip.Id = NewId(L"c");
                clip.Name = track.Name;
                clip.Loop = false;
                clip.Origin = ClipOrigin::Imported;
                clip.OriginDetail = fileName;

                SetUpTrack(infos[part], track, clip);

                PartReader reader{ infos[part], measures[part], written[part], keyPart.has_value() && *keyPart == part, shared, track.Tags, clip };

                for (size_t i = 0; i < played.size(); ++i)
                {
                    reader.Play(played[i], starts[i]);
                }

                lyrics[part] = std::move(reader.Lyrics());
                lyricNodesUsed[part] = reader.UsedLyricNodes();
                otherLanguages[part] = std::move(reader.OtherLanguages());
                chosenLanguages[part] = reader.ChosenLanguages();
                std::stable_sort(track.Tags.begin(), track.Tags.end(), EarlierTag);
            }

            std::stable_sort(result.Tags.begin(), result.Tags.end(), EarlierTag);

            // ---- tracks that play ----

            std::vector<std::wstring> trackIds(infos.size());
            std::vector<bool> kept(infos.size(), false);

            for (size_t part = 0; part < infos.size(); ++part)
            {
                auto& clip = clips[part];

                if (clip.Notes.empty())
                {
                    if (!tracks[part].Tags.empty())
                    {
                        result.Tracks.push_back(std::move(tracks[part]));
                    }
                    continue;
                }

                SortClip(clip);
                clip.Length = std::max<int64_t>(songEnd, TicksPerBar(result.Meter.front()));

                Placement placement{};
                placement.ClipId = clip.Id;
                placement.Tick = 0;
                tracks[part].Timeline.push_back(placement);

                trackIds[part] = tracks[part].Id;
                kept[part] = true;

                result.Clips.push_back(std::move(clip));
                result.Tracks.push_back(std::move(tracks[part]));
            }

            // ---- lyrics: the part with the most ----

            size_t singer{ SIZE_MAX };
            size_t most{ 0 };

            for (size_t part = 0; part < infos.size(); ++part)
            {
                auto const words = static_cast<size_t>(std::count_if(lyrics[part].begin(), lyrics[part].end(), [](Lyric const& l) { return !l.Text.empty(); }));

                if (words > most && kept[part])
                {
                    most = words;
                    singer = part;
                }
            }

            size_t lyricsKept{ 0 };

            if (singer != SIZE_MAX)
            {
                LyricsTrack track{};
                track.TrackId = trackIds[singer];
                track.Syllables = std::move(lyrics[singer]);

                // The language the main words are most often in. None when it isn't known, and then
                // every line in a known language is another language.
                LanguageCount const* mainLanguage{ nullptr };

                for (auto const& count : chosenLanguages[singer])
                {
                    mainLanguage = mainLanguage == nullptr || count.Count > mainLanguage->Count ? &count : mainLanguage;
                }

                // Other languages: the singing part's first, then each other part's in order, each
                // sung by its own part. One that doesn't fit is left out whole. Another part's own
                // words count too when every line of them has one known language that isn't the
                // main words', as a score with each language on its own staff has them.
                std::vector<std::pair<size_t, OtherLanguageLyrics*>> others{};
                std::vector<OtherLanguageLyrics> partWords(infos.size());

                auto const addFrom = [&](size_t part)
                {
                    if (!kept[part])
                    {
                        return;
                    }

                    auto const texted = static_cast<size_t>(std::count_if(lyrics[part].begin(), lyrics[part].end(), [](Lyric const& l) { return !l.Text.empty(); }));

                    if (part != singer && mainLanguage != nullptr && chosenLanguages[part].size() == 1 &&
                        chosenLanguages[part].front().Key != mainLanguage->Key && chosenLanguages[part].front().Count >= texted)
                    {
                        auto& words = partWords[part];
                        words.Key = chosenLanguages[part].front().Key;
                        words.Language = chosenLanguages[part].front().Language;
                        words.Syllables = std::move(lyrics[part]);
                        words.Used = lyricNodesUsed[part];
                        others.emplace_back(part, &words);
                    }

                    for (auto& other : otherLanguages[part])
                    {
                        if (mainLanguage == nullptr || other.Key != mainLanguage->Key)
                        {
                            others.emplace_back(part, &other);
                        }
                    }
                };

                addFrom(singer);

                for (size_t part = 0; part < infos.size(); ++part)
                {
                    if (part != singer)
                    {
                        addFrom(part);
                    }
                }

                std::unordered_set<XmlNode const*> used{ lyricNodesUsed[singer] };
                auto words = std::min(track.Syllables.size(), Limits.MaximumLyrics);

                for (auto const& [part, other] : others)
                {
                    auto const sung = std::any_of(other->Syllables.begin(), other->Syllables.end(), [](Lyric const& l) { return !l.Text.empty(); });

                    if (!sung || track.Streams.size() + 1 >= MaximumLyricStreams || other->Syllables.size() > Limits.MaximumLyrics - words)
                    {
                        continue;
                    }

                    LyricStream stream{};
                    stream.Id = NewId(L"ly");
                    stream.Language = other->Language;
                    stream.TrackId = part == singer ? std::wstring{} : trackIds[part];
                    stream.Syllables = std::move(other->Syllables);
                    words += stream.Syllables.size();
                    used.insert(other->Used.begin(), other->Used.end());
                    track.Streams.push_back(std::move(stream));
                }

                if (!track.Streams.empty() && mainLanguage != nullptr)
                {
                    track.Language = mainLanguage->Language;
                }

                NormalizeLyrics(track, Limits);

                if (!track.Syllables.empty())
                {
                    lyricsKept = used.size();
                    result.Lyrics = std::move(track);
                }
            }

            result.Changes.LyricsLeftOut = lyricsTotal > lyricsKept ? lyricsTotal - lyricsKept : 0;

            // ---- tempo ----

            if (!shared.Tempo.empty())
            {
                std::stable_sort(shared.Tempo.begin(), shared.Tempo.end(), [](TempoMark const& a, TempoMark const& b) { return a.Tick < b.Tick; });

                for (auto const& mark : shared.Tempo)
                {
                    // A tempo at the very start of the first measure is the song's.
                    auto const at = mark.Tick <= offset ? 0 : mark.Tick;

                    if (!result.Tempo.empty() && result.Tempo.back().Tick == at)
                    {
                        continue;
                    }

                    result.Tempo.push_back(TempoPoint{ at, mark.BeatsPerMinute, false });
                }

                if (result.Tempo.front().Tick > 0)
                {
                    result.Tempo.insert(result.Tempo.begin(), TempoPoint{});
                }
            }

            // ---- keys and chords ----

            HarmonyTrack harmony{};

            for (auto const& key : shared.Keys)
            {
                auto change = key;

                if (harmony.Keys.empty())
                {
                    change.Tick = 0;
                }

                if (!harmony.Keys.empty() && harmony.Keys.back().Root == change.Root && harmony.Keys.back().Scale == change.Scale)
                {
                    continue;
                }

                harmony.Keys.push_back(change);
            }

            std::stable_sort(harmony.Keys.begin(), harmony.Keys.end(), [](KeyChange const& a, KeyChange const& b) { return a.Tick < b.Tick; });

            auto& marks = shared.Chords;
            std::stable_sort(marks.begin(), marks.end(), [](HarmonyMark const& a, HarmonyMark const& b) { return a.Tick < b.Tick; });

            // Two parts with the same chord symbols: the first part's.
            marks.erase(std::unique(marks.begin(), marks.end(), [](HarmonyMark const& a, HarmonyMark const& b) { return a.Tick == b.Tick; }), marks.end());

            for (size_t i = 0; i < marks.size() && harmony.Chords.size() < MaximumHarmonyEvents; ++i)
            {
                if (marks[i].NoChord)
                {
                    continue;
                }

                auto chord = marks[i].Chord;
                chord.Tick = marks[i].Tick;
                chord.Length = (i + 1 < marks.size() ? marks[i + 1].Tick : songEnd) - chord.Tick;

                if (chord.Length > 0)
                {
                    harmony.Chords.push_back(chord);
                }
            }

            if (!harmony.Keys.empty() || !harmony.Chords.empty())
            {
                NormalizeHarmony(harmony);
                result.Harmony = std::move(harmony);
            }

            // ---- tempo and meter as a sequence keeps them ----

            Sequence bounds{};
            auto const hadTempo = !result.Tempo.empty();
            bounds.Tempo = std::move(result.Tempo);
            bounds.Meter = std::move(result.Meter);
            NormalizeSequence(bounds);
            result.Tempo = hadTempo ? std::move(bounds.Tempo) : std::vector<TempoPoint>{};
            result.Meter = std::move(bounds.Meter);

            return result;
        }

        MusicXmlStatus FromZipStatus(_In_ midiapp::ZipStatus status) noexcept
        {
            switch (status)
            {
            case midiapp::ZipStatus::Read:
                return MusicXmlStatus::Read;

            case midiapp::ZipStatus::NotAZip:
            case midiapp::ZipStatus::CannotOpen:
                return MusicXmlStatus::NotMusicXml;

            case midiapp::ZipStatus::TooManyEntries:
            case midiapp::ZipStatus::TooLarge:
                return MusicXmlStatus::TooLarge;

            default:
                return MusicXmlStatus::Damaged;
            }
        }

        bool IsZip(_In_ std::span<uint8_t const> file) noexcept
        {
            return file.size() >= 4 && file[0] == 'P' && file[1] == 'K' &&
                ((file[2] == 3 && file[3] == 4) || (file[2] == 5 && file[3] == 6));
        }

        bool EndsWith(_In_ std::wstring_view text, _In_ std::wstring_view ending) noexcept
        {
            return text.size() >= ending.size() && ::_wcsnicmp(text.data() + text.size() - ending.size(), ending.data(), ending.size()) == 0;
        }

        // ---- DOCTYPE ----

        // Reads a unit of the text at an index, as UTF-8 bytes or as UTF-16 either way round.
        struct Units
        {
            std::vector<uint8_t>& Bytes;
            size_t First{ 0 };
            size_t Width{ 1 };
            bool BigEndian{ false };

            size_t Count() const noexcept { return (Bytes.size() - First) / Width; }

            uint32_t At(_In_ size_t index) const noexcept
            {
                auto const at = First + index * Width;

                if (Width == 1)
                {
                    return Bytes[at];
                }

                return BigEndian ? (static_cast<uint32_t>(Bytes[at]) << 8) | Bytes[at + 1] : (static_cast<uint32_t>(Bytes[at + 1]) << 8) | Bytes[at];
            }

            void Blank(_In_ size_t index) noexcept
            {
                auto const at = First + index * Width;

                if (Width == 1)
                {
                    Bytes[at] = ' ';
                }
                else
                {
                    Bytes[at] = BigEndian ? 0 : ' ';
                    Bytes[at + 1] = BigEndian ? ' ' : 0;
                }
            }

            bool Matches(_In_ size_t index, _In_ std::string_view text) const noexcept
            {
                if (index + text.size() > Count())
                {
                    return false;
                }

                for (size_t i = 0; i < text.size(); ++i)
                {
                    if (At(index + i) != static_cast<uint8_t>(text[i]))
                    {
                        return false;
                    }
                }

                return true;
            }

            std::optional<size_t> Find(_In_ size_t from, _In_ std::string_view text) const noexcept
            {
                for (auto index = from; index + text.size() <= Count(); ++index)
                {
                    if (Matches(index, text))
                    {
                        return index;
                    }
                }

                return std::nullopt;
            }
        };

        bool IsXmlSpace(_In_ uint32_t c) noexcept
        {
            return c == ' ' || c == '\t' || c == '\r' || c == '\n';
        }
    }

    _Use_decl_annotations_
    bool BlankDoctype(std::vector<uint8_t>& bytes, bool& found) noexcept
    {
        found = false;
        Units units{ bytes };

        if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF)
        {
            units.First = 3;
        }
        else if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE)
        {
            units.First = 2;
            units.Width = 2;
        }
        else if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF)
        {
            units.First = 2;
            units.Width = 2;
            units.BigEndian = true;
        }
        else if (bytes.size() >= 2 && bytes[0] == '<' && bytes[1] == 0)
        {
            units.Width = 2;
        }
        else if (bytes.size() >= 2 && bytes[0] == 0 && bytes[1] == '<')
        {
            units.Width = 2;
            units.BigEndian = true;
        }

        auto const count = units.Count();
        size_t index{ 0 };

        while (true)
        {
            while (index < count && IsXmlSpace(units.At(index)))
            {
                ++index;
            }

            if (index >= count || units.At(index) != '<')
            {
                return true;
            }

            if (units.Matches(index, "<?"))
            {
                auto const end = units.Find(index + 2, "?>");

                if (!end.has_value())
                {
                    return true;
                }

                index = *end + 2;
            }
            else if (units.Matches(index, "<!--"))
            {
                auto const end = units.Find(index + 4, "-->");

                if (!end.has_value())
                {
                    return true;
                }

                index = *end + 3;
            }
            else if (units.Matches(index, "<!DOCTYPE"))
            {
                uint32_t quote{ 0 };
                size_t depth{ 0 };
                auto at = index + 9;

                while (at < count)
                {
                    auto const c = units.At(at);

                    if (quote != 0)
                    {
                        quote = c == quote ? 0 : quote;
                    }
                    else if (c == '"' || c == '\'')
                    {
                        quote = c;
                    }
                    else if (c == '<' && units.Matches(at, "<!--"))
                    {
                        auto const end = units.Find(at + 4, "-->");

                        if (!end.has_value())
                        {
                            return false;
                        }

                        at = *end + 3;
                        continue;
                    }
                    else if (c == '[')
                    {
                        ++depth;
                    }
                    else if (c == ']')
                    {
                        depth = depth > 0 ? depth - 1 : 0;
                    }
                    else if (c == '>' && depth == 0)
                    {
                        for (auto blank = index; blank <= at; ++blank)
                        {
                            units.Blank(blank);
                        }

                        found = true;
                        return true;
                    }

                    ++at;
                }

                return false;
            }
            else
            {
                // The root element: a DOCTYPE can't come after it.
                return true;
            }
        }
    }

    _Use_decl_annotations_
    MusicXmlContainer ReadMusicXmlContainer(std::span<uint8_t const> file)
    {
        MusicXmlContainer result{};

        try
        {
            midiapp::ZipReader zip{};

            if (auto const opened = zip.Open(file, MaximumZipEntries); opened != midiapp::ZipStatus::Read)
            {
                result.Status = FromZipStatus(opened);
                return result;
            }

            midiapp::ZipItem const* score{ nullptr };

            auto const findItem = [&](std::wstring_view name) -> midiapp::ZipItem const*
            {
                for (auto const& item : zip.Items())
                {
                    if (item.Name.size() == name.size() && ::_wcsnicmp(item.Name.c_str(), name.data(), name.size()) == 0)
                    {
                        return &item;
                    }
                }

                return nullptr;
            };

            if (auto const container = findItem(L"META-INF/container.xml"); container != nullptr)
            {
                std::vector<uint8_t> bytes{};
                XmlNode root{};
                bool doctype{ false };

                if (zip.Extract(*container, MaximumContainerBytes, bytes) == midiapp::ZipStatus::Read &&
                    ParseMusicXml(bytes, root, doctype) == MusicXmlStatus::Read)
                {
                    if (auto const rootfiles = root.Child(L"rootfiles"); rootfiles != nullptr)
                    {
                        for (auto const& entry : rootfiles->Children)
                        {
                            auto const path = entry.Attribute(L"full-path");
                            auto const media = entry.Attribute(L"media-type");

                            // The first score listed; other files (a PDF of it, say) are skipped.
                            if (entry.Name != L"rootfile" || path == nullptr ||
                                (media != nullptr && !Trimmed(*media).empty() && Trimmed(*media).find(L"musicxml") == std::wstring_view::npos))
                            {
                                continue;
                            }

                            score = findItem(Trimmed(*path));

                            if (score != nullptr)
                            {
                                break;
                            }
                        }
                    }
                }
            }

            if (score == nullptr)
            {
                for (auto const& item : zip.Items())
                {
                    if (!item.Name.starts_with(L"META-INF/") && (EndsWith(item.Name, L".musicxml") || EndsWith(item.Name, L".xml")))
                    {
                        if (score != nullptr)
                        {
                            // More than one, and nothing says which.
                            score = nullptr;
                            break;
                        }

                        score = &item;
                    }
                }
            }

            if (score == nullptr)
            {
                result.Status = MusicXmlStatus::NotMusicXml;
                return result;
            }

            result.RootFile = score->Name;

            if (auto const extracted = zip.Extract(*score, MaximumMusicXmlBytes, result.Score); extracted != midiapp::ZipStatus::Read)
            {
                result.Status = FromZipStatus(extracted);
                result.Score = {};
            }
        }
        catch (std::bad_alloc const&)
        {
            result = MusicXmlContainer{ MusicXmlStatus::TooLarge };
        }
        catch (...)
        {
            result = MusicXmlContainer{ MusicXmlStatus::Damaged };
        }

        return result;
    }

    _Use_decl_annotations_
    ImportedMusicXml ImportMusicXml(std::span<uint8_t const> file, std::wstring const& fileName)
    {
        try
        {
            auto const compressed = IsZip(file);
            std::vector<uint8_t> bytes{};

            if (compressed)
            {
                auto container = ReadMusicXmlContainer(file);

                if (container.Status != MusicXmlStatus::Read)
                {
                    return ImportedMusicXml{ container.Status };
                }

                bytes = std::move(container.Score);
            }
            else
            {
                if (file.size() > MaximumMusicXmlBytes)
                {
                    return ImportedMusicXml{ MusicXmlStatus::TooLarge };
                }

                bytes.assign(file.begin(), file.end());
            }

            XmlNode root{};
            bool doctype{ false };

            if (auto const parsed = ParseMusicXml(bytes, root, doctype); parsed != MusicXmlStatus::Read)
            {
                return ImportedMusicXml{ parsed };
            }

            bytes = {};

            auto result = ImportScore(root, CleanText(fileName, Limits.MaximumTextLength));
            result.Compressed = compressed;
            result.HadDoctype = doctype;

            if (result.Status != MusicXmlStatus::Read)
            {
                return ImportedMusicXml{ result.Status };
            }

            return result;
        }
        catch (std::bad_alloc const&)
        {
            return ImportedMusicXml{ MusicXmlStatus::TooLarge };
        }
        catch (...)
        {
            return ImportedMusicXml{ MusicXmlStatus::Damaged };
        }
    }

    _Use_decl_annotations_
    ImportedMusicXml ImportMusicXmlFile(std::filesystem::path const& path)
    {
        try
        {
            std::ifstream stream{ path, std::ios::binary | std::ios::ate };

            if (!stream)
            {
                return ImportedMusicXml{ MusicXmlStatus::NotMusicXml };
            }

            auto const size = static_cast<std::streamoff>(stream.tellg());

            if (size < 0)
            {
                return ImportedMusicXml{ MusicXmlStatus::Damaged };
            }

            if (static_cast<uint64_t>(size) > MaximumMusicXmlBytes)
            {
                return ImportedMusicXml{ MusicXmlStatus::TooLarge };
            }

            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            stream.seekg(0);

            if (!bytes.empty() && !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
            {
                return ImportedMusicXml{ MusicXmlStatus::Damaged };
            }

            return ImportMusicXml(bytes, path.filename().wstring());
        }
        catch (std::bad_alloc const&)
        {
            return ImportedMusicXml{ MusicXmlStatus::TooLarge };
        }
        catch (...)
        {
            return ImportedMusicXml{ MusicXmlStatus::Damaged };
        }
    }

    _Use_decl_annotations_
    void AppendMusicXmlParts(Sequence& song, ImportedMusicXml& score, ChangeList& changes)
    {
        // The sequence file has one tag budget for the song and all its tracks. Give existing
        // tags room first, including any in folders, so reopening the song can't lose them.
        size_t room = Limits.MaximumTags - std::min(Limits.MaximumTags, song.Tags.size());
        ForEachTrack(song, [&](Track const& track, size_t)
        {
            room -= std::min(room, track.Tags.size());
            return room != 0;
        });
        auto const fit = [&](std::vector<Tag>& tags)
        {
            auto const count = std::min(room, tags.size());
            score.Changes.TagsOverLimit += tags.size() - count;
            tags.resize(count);
            room -= count;
        };
        fit(score.Tags);

        for (auto& clip : score.Clips)
        {
            changes.push_back(MakeClipPresenceChange(clip, true));
            song.Clips.push_back(std::move(clip));
        }

        for (auto& track : score.Tracks)
        {
            fit(track.Tags);
            song.Tracks.push_back(std::move(track));
        }

        if (!score.Tags.empty())
        {
            auto tags = song.Tags;
            tags.insert(tags.end(), std::make_move_iterator(score.Tags.begin()), std::make_move_iterator(score.Tags.end()));
            std::stable_sort(tags.begin(), tags.end(), EarlierTag);
            changes.push_back(MakeSequenceTagsChange(song.Tags, tags));
            song.Tags = std::move(tags);
        }
    }
}
