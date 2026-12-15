// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "DawProject.h"

#include "NoteExpression.h"
#include "SequenceGenerator.h"
#include "SequenceHumanize.h"
#include "SequencePattern.h"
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
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <unordered_map>

#pragma comment(lib, "xmllite.lib")

namespace midisequencer
{
    namespace
    {
        // ---------------------------------------------------------------- limits

        // A file can come from anywhere. These are far above what a real project holds.
        constexpr size_t MaximumProjectBytes = 32u * 1024u * 1024u;
        constexpr size_t MaximumMetadataBytes = 1024u * 1024u;
        constexpr uint32_t MaximumZipEntries = 65536;
        constexpr LONG_PTR MaximumXmlDepth = 96;
        constexpr size_t MaximumXmlNodes = 1500000;
        constexpr size_t MaximumXmlAttributes = 6000000;
        constexpr size_t MaximumXmlText = 1024u * 1024u;

        // How far content is followed inside content: clips in clips, lanes in lanes.
        constexpr int MaximumNesting = 24;

        // Pieces of content gathered in one import, counting each time content is referred to.
        constexpr size_t MaximumGathered = 20000000;

        constexpr double FullScale = 4294967295.0;
        constexpr uint16_t DefaultVelocity = 51603;         // 100 of 127
        constexpr uint16_t DefaultReleaseVelocity = 0x8000;

        // The MIDI 2.0 messages a note's own expressions stand for (M2-104-UM v1.1.2: 7.4.3 Poly
        // Pressure, 7.4.4 Registered Per-Note Controller, 7.4.12 Per-Note Pitch Bend). Registered
        // Per-Note Controller 74 is Sound Controller 5, Brightness, the controller MPE uses for a
        // note's timbre. 10 is Pan.
        constexpr uint32_t PerNoteRegisteredStatus = 0x0;
        constexpr uint32_t PerNotePitchBendStatus = 0x6;
        constexpr uint32_t PolyPressureStatus = 0xA;
        constexpr uint32_t TimbreController = 74;
        constexpr uint32_t PanController = 10;
        constexpr uint32_t VolumeController = 7;

        // DAWproject gives a note's pitch in semitones, and the message's value depends on the
        // instrument's per-note bend range: the clip's own range when it sets one, or this, the
        // sequencer's default for glide.
        constexpr double DefaultPerNoteBendRange = 12.0;
        constexpr double MaximumPerNoteBendRange = 127.0;

        // A straight line between two points of a note's expression comes in as steps this far apart.
        constexpr int64_t RampStep = TicksPerQuarterNote / 32;

        // What a note's own expression changes.
        enum class NoteCurve : uint8_t
        {
            Transpose,      // its pitch, in semitones: Per-Note Pitch Bend
            PitchBend,      // the same, as a value from 0 to 1 (import only)
            Timbre,         // Registered Per-Note Controller 74
            Pan,            // Registered Per-Note Controller 10
            Gain,           // Registered Per-Note Controller 7
            Pressure,       // Poly Pressure on its key (import only)
        };

        ClipEvent PerNoteEvent(_In_ int64_t tick, _In_ uint32_t status, _In_ uint8_t channel, _In_ uint8_t key, _In_ uint32_t index, _In_ uint32_t value) noexcept
        {
            ClipEvent event{};
            event.Tick = tick;
            event.Words[0] = (0x4u << 28) | ((status & 0x0F) << 20) | (static_cast<uint32_t>(channel & 0x0F) << 16) | (static_cast<uint32_t>(key & 0x7F) << 8) | (index & 0xFF);
            event.Words[1] = value;
            event.WordCount = 2;
            return event;
        }

        // Semitones from a Per-Note Pitch Bend value: the inverse of BendValue, so a value comes back exactly.
        double BendSemitones(_In_ uint32_t value, _In_ double range) noexcept
        {
            return value >= PitchBendCenter
                ? static_cast<double>(value - PitchBendCenter) / 2147483647.0 * range
                : -static_cast<double>(PitchBendCenter - value) / 2147483648.0 * range;
        }

        // A pattern or generator goes out as the notes it plays, like Make notes in the editor.
        constexpr int64_t RenderedMaximumBars = 64;
        constexpr uint32_t RenderedGeneratorPasses = 4;

        SequenceLimits const Limits{};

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

        DawProjectStatus ParseXml(_In_ std::vector<uint8_t> const& bytes, _Out_ XmlNode& root)
        {
            root = XmlNode{};

            if (bytes.size() > ULONG_MAX)
            {
                return DawProjectStatus::TooLarge;
            }

            Microsoft::WRL::ComPtr<IStream> stream{};

            if (FAILED(::CreateStreamOnHGlobal(nullptr, TRUE, &stream)))
            {
                return DawProjectStatus::Damaged;
            }

            ULONG written{ 0 };
            LARGE_INTEGER const start{};

            if (FAILED(stream->Write(bytes.data(), static_cast<ULONG>(bytes.size()), &written)) || written != bytes.size() ||
                FAILED(stream->Seek(start, STREAM_SEEK_SET, nullptr)))
            {
                return DawProjectStatus::Damaged;
            }

            Microsoft::WRL::ComPtr<IXmlReader> reader{};

            if (FAILED(::CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(reader.GetAddressOf()), nullptr)))
            {
                return DawProjectStatus::Damaged;
            }

            // No DTD means no entities, so nothing in the file can expand.
            if (FAILED(reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) ||
                FAILED(reader->SetProperty(XmlReaderProperty_MaxElementDepth, MaximumXmlDepth)) ||
                FAILED(reader->SetInput(stream.Get())))
            {
                return DawProjectStatus::Damaged;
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
                        return DawProjectStatus::TooLarge;
                    }

                    XmlNode node{};
                    wchar_t const* name{ nullptr };
                    UINT length{ 0 };

                    if (FAILED(reader->GetLocalName(&name, &length)))
                    {
                        return DawProjectStatus::Damaged;
                    }

                    node.Name.assign(name, length);

                    // Asked before moving to the attributes, while the reader is on the element.
                    auto const empty = reader->IsEmptyElement() != FALSE;

                    for (hr = reader->MoveToFirstAttribute(); hr == S_OK; hr = reader->MoveToNextAttribute())
                    {
                        if (++attributes > MaximumXmlAttributes)
                        {
                            return DawProjectStatus::TooLarge;
                        }

                        wchar_t const* key{ nullptr };
                        UINT keyLength{ 0 };
                        wchar_t const* value{ nullptr };
                        UINT valueLength{ 0 };

                        if (FAILED(reader->GetLocalName(&key, &keyLength)) || FAILED(reader->GetValue(&value, &valueLength)))
                        {
                            return DawProjectStatus::Damaged;
                        }

                        node.Attributes.emplace_back(std::wstring{ key, keyLength }, std::wstring{ value, valueLength });
                    }

                    if (FAILED(hr))
                    {
                        return DawProjectStatus::Damaged;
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
                        return DawProjectStatus::Damaged;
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
                        return DawProjectStatus::Damaged;
                    }

                    text += length;

                    if (text > MaximumXmlText)
                    {
                        return DawProjectStatus::TooLarge;
                    }

                    open.back().Text.append(value, length);
                    break;
                }

                default:
                    break;
                }
            }

            return FAILED(hr) || !open.empty() || !haveRoot ? DawProjectStatus::Damaged : DawProjectStatus::Read;
        }

        // ---------------------------------------------------------------- values

        std::optional<double> Number(_In_opt_ std::wstring const* text) noexcept
        {
            if (text == nullptr || text->empty() || text->size() > 64)
            {
                return std::nullopt;
            }

            char narrow[65]{};
            size_t length{ 0 };

            for (auto const c : *text)
            {
                if (c > 0x7F)
                {
                    return std::nullopt;
                }

                if (!std::iswspace(c))
                {
                    narrow[length++] = static_cast<char>(c);
                }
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

        std::optional<int64_t> Integer(_In_opt_ std::wstring const* text) noexcept
        {
            auto const value = Number(text);

            if (!value.has_value() || std::floor(*value) != *value || std::abs(*value) > 1e15)
            {
                return std::nullopt;
            }

            return static_cast<int64_t>(*value);
        }

        bool IsTrue(_In_opt_ std::wstring const* text) noexcept
        {
            return text != nullptr && (*text == L"true" || *text == L"1");
        }

        std::optional<uint32_t> Color(_In_opt_ std::wstring const* text) noexcept
        {
            if (text == nullptr || (text->size() != 7 && text->size() != 9) || (*text)[0] != L'#')
            {
                return std::nullopt;
            }

            uint32_t value{ 0 };

            for (size_t i = 1; i < 7; ++i)
            {
                auto const c = (*text)[i];
                auto const digit = c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;

                if (digit < 0)
                {
                    return std::nullopt;
                }

                value = (value << 4) | static_cast<uint32_t>(digit);
            }

            return value;
        }

        std::wstring Capped(_In_opt_ std::wstring const* text)
        {
            if (text == nullptr)
            {
                return {};
            }

            return text->substr(0, Limits.MaximumTextLength);
        }

        // contentType is a list of words, such as "audio notes".
        bool HasWord(_In_opt_ std::wstring const* list, _In_ std::wstring_view word) noexcept
        {
            if (list == nullptr)
            {
                return false;
            }

            std::wstring_view rest{ *list };

            while (!rest.empty())
            {
                auto const space = rest.find(L' ');
                auto const item = rest.substr(0, space);

                if (item == word)
                {
                    return true;
                }

                if (space == std::wstring_view::npos)
                {
                    break;
                }

                rest.remove_prefix(space + 1);
            }

            return false;
        }

        enum class TimeUnit : uint8_t
        {
            Beats,
            Seconds,
        };

        TimeUnit UnitFrom(_In_opt_ std::wstring const* text, _In_ TimeUnit inherited) noexcept
        {
            if (text == nullptr)
            {
                return inherited;
            }

            return *text == L"seconds" ? TimeUnit::Seconds : *text == L"beats" ? TimeUnit::Beats : inherited;
        }

        TimeUnit UnitOf(_In_ XmlNode const& node, _In_ TimeUnit inherited) noexcept
        {
            return UnitFrom(node.Attribute(L"timeUnit"), inherited);
        }

        // A point holds its value up to the next one unless it says it moves on in a straight line.
        // The format makes hold the default, and only a real number can say linear.
        bool Holds(_In_ XmlNode const& point) noexcept
        {
            auto const interpolation = point.Attribute(L"interpolation");
            return interpolation == nullptr || *interpolation != L"linear";
        }

        uint32_t ToFullScale(_In_ double normalized) noexcept
        {
            return static_cast<uint32_t>(std::llround(std::clamp(normalized, 0.0, 1.0) * FullScale));
        }

        uint16_t ToVelocity(_In_ double normalized) noexcept
        {
            return static_cast<uint16_t>(std::lround(std::clamp(normalized, 0.0, 1.0) * 65535.0));
        }

        // ---------------------------------------------------------------- the import

        // A note's pitch in semitones, made into Per-Note Pitch Bend once the clip's range is known.
        struct GatheredBend
        {
            int64_t Tick{ 0 };
            uint8_t Channel{ 0 };
            uint8_t Key{ 0 };
            double Semitones{ 0 };
        };

        // What a clip's content holds, at ticks from the content's own start.
        struct Gathered
        {
            std::vector<Note> Notes{};
            std::vector<AutomationLane> Lanes{};

            // Per-note messages and poly pressure, from notes' own expressions and key lanes.
            std::vector<ClipEvent> Events{};
            std::vector<GatheredBend> Bends{};

            bool HasNotes{ false };
            bool HasAudio{ false };
        };

        class Importer
        {
        public:
            explicit Importer(_In_ ImportedDawProject& result) noexcept : m_result(result)
            {
            }

            void Read(_In_ XmlNode const& project)
            {
                IndexIds(project, 0);

                if (auto const application = project.Child(L"Application"); application != nullptr)
                {
                    m_result.Application = Capped(application->Attribute(L"name"));
                }

                auto const arrangement = project.Child(L"Arrangement");

                ReadTransport(project.Child(L"Transport"));
                ReadTempoAndMeter(arrangement);

                if (auto const structure = project.Child(L"Structure"); structure != nullptr)
                {
                    for (auto const& child : structure->Children)
                    {
                        if (child.Name == L"Track")
                        {
                            if (auto track = ReadTrack(child, 0); track.has_value())
                            {
                                m_work.Tracks.push_back(std::move(*track));
                            }
                        }
                    }
                }

                if (arrangement != nullptr)
                {
                    for (auto const& child : arrangement->Children)
                    {
                        if (child.Name == L"Lanes")
                        {
                            ReadLanes(child, std::wstring{}, TimeUnit::Beats, 0);
                        }
                        else if (child.Name == L"Markers")
                        {
                            ReadMarkers(child, TimeUnit::Beats, m_result.Tags);
                        }
                    }
                }

                ReadScenes(project.Child(L"Scenes"));

                if (m_work.Clips.size() > Limits.MaximumClips)
                {
                    m_tooLarge = true;
                }

                FinishTracks(m_work.Tracks);

                if (m_tooLarge)
                {
                    m_result.Status = DawProjectStatus::TooLarge;
                    return;
                }

                for (auto& clip : m_work.Clips)
                {
                    SortClip(clip);
                }

                m_result.Tracks = std::move(m_work.Tracks);
                m_result.Clips = std::move(m_work.Clips);
            }

        private:
            void IndexIds(_In_ XmlNode const& node, _In_ int depth)
            {
                if (depth > MaximumXmlDepth)
                {
                    return;
                }

                if (auto const id = node.Attribute(L"id"); id != nullptr)
                {
                    m_byId.try_emplace(*id, &node);
                }

                for (auto const& child : node.Children)
                {
                    IndexIds(child, depth + 1);
                }
            }

            // ---- time ----

            int64_t ToTick(_In_ double value, _In_ TimeUnit unit, _In_ int64_t origin) const
            {
                double tick{ 0 };

                if (unit == TimeUnit::Seconds)
                {
                    auto const seconds = std::max(0.0, m_tempoMap.SecondsAtTick(origin) + value);
                    tick = static_cast<double>(m_tempoMap.TickAtSeconds(std::min(seconds, 1.0e7)));
                }
                else
                {
                    tick = static_cast<double>(origin) + value * static_cast<double>(TicksPerQuarterNote);
                }

                return std::llround(std::clamp(tick, 0.0, static_cast<double>(Limits.MaximumTick)));
            }

            // A time inside content, from the content's start. Seconds use the tempo where the
            // content sits on the timeline.
            int64_t Relative(_In_ double value, _In_ TimeUnit unit, _In_ int64_t base) const
            {
                if (unit == TimeUnit::Beats)
                {
                    return std::llround(std::clamp(value * static_cast<double>(TicksPerQuarterNote), -static_cast<double>(Limits.MaximumTick), static_cast<double>(Limits.MaximumTick)));
                }

                return ToTick(value, unit, base) - base;
            }

            // ---- tempo and meter ----

            void ReadTransport(_In_opt_ XmlNode const* transport)
            {
                auto bpm{ 120.0 };
                uint8_t numerator{ 4 };
                uint8_t denominator{ 4 };

                if (transport != nullptr)
                {
                    if (auto const tempo = transport->Child(L"Tempo"); tempo != nullptr)
                    {
                        bpm = std::clamp(Number(tempo->Attribute(L"value")).value_or(120.0), MinimumBeatsPerMinute, MaximumBeatsPerMinute);
                    }

                    if (auto const meter = transport->Child(L"TimeSignature"); meter != nullptr)
                    {
                        ReadMeterValues(*meter, numerator, denominator);
                    }
                }

                m_result.Tempo = { TempoPoint{ 0, bpm, false } };
                m_result.Meter = { MeterChange{ 0, numerator, denominator } };
                m_tempoMap = TempoMap{ m_result.Tempo };
            }

            static void ReadMeterValues(_In_ XmlNode const& node, _Inout_ uint8_t& numerator, _Inout_ uint8_t& denominator) noexcept
            {
                auto const top = Integer(node.Attribute(L"numerator"));
                auto const bottom = Integer(node.Attribute(L"denominator"));

                if (top.has_value() && *top >= 1 && *top <= 32)
                {
                    numerator = static_cast<uint8_t>(*top);
                }

                if (bottom.has_value() && (*bottom == 1 || *bottom == 2 || *bottom == 4 || *bottom == 8 || *bottom == 16 || *bottom == 32))
                {
                    denominator = static_cast<uint8_t>(*bottom);
                }
            }

            void ReadTempoAndMeter(_In_opt_ XmlNode const* arrangement)
            {
                if (arrangement == nullptr)
                {
                    return;
                }

                if (auto const automation = arrangement->Child(L"TempoAutomation"); automation != nullptr)
                {
                    auto const unit = UnitOf(*automation, TimeUnit::Beats);
                    std::vector<TempoPoint> points{};

                    // Seconds become ticks a point at a time, at the tempo up to that point.
                    double lastSeconds{ 0 };
                    int64_t lastTick{ 0 };
                    auto lastBpm = m_result.Tempo.front().BeatsPerMinute;
                    auto lastRamp{ false };

                    for (auto const& point : automation->Children)
                    {
                        if (point.Name != L"RealPoint" || points.size() >= Limits.MaximumTempoPoints)
                        {
                            continue;
                        }

                        auto const time = Number(point.Attribute(L"time"));
                        auto const value = Number(point.Attribute(L"value"));

                        if (!time.has_value() || !value.has_value() || *time < 0)
                        {
                            continue;
                        }

                        auto const bpm = std::clamp(*value, MinimumBeatsPerMinute, MaximumBeatsPerMinute);
                        int64_t tick{ 0 };

                        if (unit == TimeUnit::Seconds)
                        {
                            auto const pace = lastRamp ? (lastBpm + bpm) / 2.0 : lastBpm;
                            auto const ticks = std::max(0.0, *time - lastSeconds) * pace / 60.0 * static_cast<double>(TicksPerQuarterNote);
                            tick = lastTick + std::llround(std::min(ticks, static_cast<double>(Limits.MaximumTick)));
                            lastSeconds = *time;
                        }
                        else
                        {
                            tick = ToTick(*time, TimeUnit::Beats, 0);
                        }

                        // A tempo usually jumps, so a point that doesn't say how it moves on holds.
                        auto const interpolation = point.Attribute(L"interpolation");
                        auto const ramp = interpolation != nullptr && *interpolation == L"linear";

                        points.push_back(TempoPoint{ std::min(tick, Limits.MaximumTick), bpm, ramp });
                        lastTick = points.back().Tick;
                        lastBpm = bpm;
                        lastRamp = ramp;
                    }

                    if (!points.empty())
                    {
                        std::stable_sort(points.begin(), points.end(), [](TempoPoint const& a, TempoPoint const& b) { return a.Tick < b.Tick; });

                        if (points.front().Tick > 0)
                        {
                            points.insert(points.begin(), TempoPoint{ 0, m_result.Tempo.front().BeatsPerMinute, false });
                        }

                        // Two points at one tick: the later one wins.
                        std::vector<TempoPoint> unique{};

                        for (auto const& point : points)
                        {
                            if (!unique.empty() && unique.back().Tick == point.Tick)
                            {
                                unique.back() = point;
                            }
                            else
                            {
                                unique.push_back(point);
                            }
                        }

                        unique.back().RampToNext = false;
                        m_result.Tempo = std::move(unique);
                        m_tempoMap = TempoMap{ m_result.Tempo };
                    }
                }

                if (auto const automation = arrangement->Child(L"TimeSignatureAutomation"); automation != nullptr)
                {
                    auto const unit = UnitOf(*automation, TimeUnit::Beats);
                    std::vector<MeterChange> changes{};

                    for (auto const& point : automation->Children)
                    {
                        if (point.Name != L"TimeSignaturePoint" || changes.size() >= Limits.MaximumTempoPoints)
                        {
                            continue;
                        }

                        auto const time = Number(point.Attribute(L"time"));

                        if (!time.has_value() || *time < 0)
                        {
                            continue;
                        }

                        MeterChange change{};
                        change.Tick = ToTick(*time, unit, 0);
                        ReadMeterValues(point, change.Numerator, change.Denominator);
                        changes.push_back(change);
                    }

                    if (!changes.empty())
                    {
                        std::stable_sort(changes.begin(), changes.end(), [](MeterChange const& a, MeterChange const& b) { return a.Tick < b.Tick; });

                        if (changes.front().Tick > 0)
                        {
                            changes.insert(changes.begin(), m_result.Meter.front());
                        }

                        m_result.Meter = std::move(changes);
                    }
                }
            }

            // ---- tracks ----

            std::optional<Track> ReadTrack(_In_ XmlNode const& node, _In_ size_t depth)
            {
                // Depths 0 to 15, as a sequence file keeps them.
                if (depth >= Limits.MaximumFolderDepth || ++m_trackCount > Limits.MaximumTracks)
                {
                    return std::nullopt;
                }

                auto const channel = node.Child(L"Channel");
                auto const role = channel != nullptr ? channel->Attribute(L"role") : nullptr;
                auto const hasChildren = node.Child(L"Track") != nullptr;
                std::wstring instrument{};

                if (channel != nullptr)
                {
                    if (auto const devices = channel->Child(L"Devices"); devices != nullptr)
                    {
                        for (auto const& device : devices->Children)
                        {
                            ++m_result.LeftOut.Plugins;

                            auto const deviceRole = device.Attribute(L"deviceRole");

                            if (instrument.empty() && deviceRole != nullptr && *deviceRole == L"instrument")
                            {
                                instrument = Capped(device.Attribute(L"deviceName"));

                                if (instrument.empty())
                                {
                                    instrument = Capped(device.Attribute(L"name"));
                                }
                            }
                        }
                    }
                }

                // The master, effect returns and VCAs are the mixer, not music.
                if (!hasChildren && role != nullptr && (*role == L"master" || *role == L"effect" || *role == L"vca"))
                {
                    return std::nullopt;
                }

                Track track{};
                track.Id = NewId(L"t");
                track.Name = Capped(node.Attribute(L"name"));
                track.Color = Color(node.Attribute(L"color")).value_or(0x9E9E9E);

                if (channel != nullptr)
                {
                    if (auto const mute = channel->Child(L"Mute"); mute != nullptr)
                    {
                        track.Muted = IsTrue(mute->Attribute(L"value"));
                    }

                    track.Soloed = IsTrue(channel->Attribute(L"solo"));
                }

                if (hasChildren)
                {
                    track.IsFolder = true;

                    for (auto const& child : node.Children)
                    {
                        if (child.Name == L"Track")
                        {
                            if (auto inner = ReadTrack(child, depth + 1); inner.has_value())
                            {
                                track.Children.push_back(std::move(*inner));
                            }
                        }
                    }

                    if (track.Children.empty())
                    {
                        return std::nullopt;
                    }
                }
                else if (auto const contentType = node.Attribute(L"contentType");
                    !HasWord(contentType, L"notes") && (contentType != nullptr || instrument.empty()))
                {
                    if (HasWord(contentType, L"audio"))
                    {
                        ++m_result.LeftOut.AudioTracks;
                    }

                    return std::nullopt;
                }
                else
                {
                    // Notes keep the channel the file gave them.
                    track.Destination.Channel = -1;

                    if (!instrument.empty())
                    {
                        m_result.Instruments.emplace_back(track.Id, instrument);
                    }
                }

                if (auto const id = node.Attribute(L"id"); id != nullptr)
                {
                    m_trackIds[*id] = track.Id;
                }

                if (channel != nullptr)
                {
                    if (auto const id = channel->Attribute(L"id"); id != nullptr)
                    {
                        m_trackIds.try_emplace(*id, track.Id);
                    }
                }

                return track;
            }

            void FinishTracks(_Inout_ std::vector<Track>& tracks)
            {
                for (auto& track : tracks)
                {
                    if (m_tooLarge)
                    {
                        return;
                    }

                    track.Slots.resize(m_result.Scenes.size());
                    FinishTracks(track.Children);

                    auto const found = m_trackEvents.find(track.Id);
                    if (found == m_trackEvents.end() || found->second.empty())
                    {
                        continue;
                    }

                    // Track messages follow the arrangement, not a note clip's loop or its linked
                    // copies. Place it once, from the first message through the last (inclusive).
                    auto& events = found->second;
                    auto const [first, last] = std::minmax_element(events.begin(), events.end(),
                        [](ClipEvent const& a, ClipEvent const& b) { return a.Tick < b.Tick; });
                    auto const start = first->Tick;
                    auto const length = last->Tick - start + 1;
                    if (length > Limits.MaximumTick || m_work.Clips.size() >= Limits.MaximumClips || track.Timeline.size() >= Limits.MaximumPlacementsPerTrack)
                    {
                        m_tooLarge = true;
                        return;
                    }

                    Clip clip{};
                    clip.Id = NewId(L"c");
                    clip.Name = track.Name;
                    clip.Length = length;
                    clip.Loop = false;
                    clip.Origin = ClipOrigin::Imported;
                    clip.OriginDetail = m_result.Application;
                    clip.Events = std::move(events);
                    for (auto& event : clip.Events)
                    {
                        event.Tick -= start;
                    }

                    auto const next = std::find_if(track.Timeline.begin(), track.Timeline.end(), [start](Placement const& placement) { return placement.Tick > start; });
                    track.Timeline.insert(next, Placement{ clip.Id, start, 0 });
                    m_work.Clips.push_back(std::move(clip));
                }
            }

            // The track a timeline element belongs to: its own, or the one it sits in.
            std::wstring OwnerOf(_In_ XmlNode const& node, _In_ std::wstring const& inherited) const
            {
                auto const reference = node.Attribute(L"track");

                if (reference == nullptr)
                {
                    return inherited;
                }

                auto const found = m_trackIds.find(*reference);
                return found != m_trackIds.end() ? found->second : std::wstring{};
            }

            // A group of three parallel, held bank-select and program lanes can play as one
            // MIDI 2.0 program change. Never join independent lanes on just a matching time.
            bool ReadBankedPrograms(_In_ XmlNode const& group, _In_ TimeUnit unit, _In_ int64_t offset, _In_ int64_t base,
                _Inout_ std::vector<ClipEvent>& events)
            {
                if (group.Children.size() != 3) { return false; }
                std::array<XmlNode const*, 3> lanes{};
                std::optional<int64_t> channel{};
                for (auto const& points : group.Children)
                {
                    if (points.Name != L"Points" || points.Attribute(L"track") != nullptr ||
                        points.Attribute(L"unit") == nullptr || *points.Attribute(L"unit") != L"normalized" ||
                        points.Children.size() < 2 || points.Children.front().Name != L"Target") { return false; }
                    auto const& target = points.Children.front();
                    auto const ch = Integer(target.Attribute(L"channel"));
                    auto const expr = target.Attribute(L"expression");
                    if (!ch || *ch < 0 || *ch > 15 || (channel && channel != ch) || !expr || target.Attribute(L"parameter") || target.Attribute(L"key")) { return false; }
                    channel = ch;
                    auto const cc = Integer(target.Attribute(L"controller"));
                    size_t index{};
                    if (*expr == L"programChange" && target.Attribute(L"controller") == nullptr) { index = 2; }
                    else if (*expr == L"channelController" && (cc == 0 || cc == 32)) { index = cc == 0 ? 0 : 1; }
                    else { return false; }
                    if (lanes[index] != nullptr) { return false; }
                    lanes[index] = &points;
                }
                auto const count = lanes[0]->Children.size() - 1;
                if (lanes[1]->Children.size() != count + 1 || lanes[2]->Children.size() != count + 1) { return false; }
                if (count > Limits.MaximumPointsPerLane || events.size() + count > Limits.MaximumEventsPerClip ||
                    count * 3 + m_points > Limits.MaximumLanePointsInSequence)
                {
                    m_tooLarge = true;
                    return true;
                }
                std::vector<ClipEvent> decoded{};
                for (size_t i = 1; i <= count; ++i)
                {
                    std::array<uint32_t, 3> values{};
                    int64_t tick{};
                    for (size_t j = 0; j < lanes.size(); ++j)
                    {
                        auto const& point = lanes[j]->Children[i];
                        auto const time = Number(point.Attribute(L"time"));
                        auto const value = Number(point.Attribute(L"value"));
                        if (point.Name != L"RealPoint" || !Holds(point) || !time || !value || *value < 0 || *value > 1) { return false; }
                        auto const at = offset + Relative(*time, UnitOf(*lanes[j], unit), base);
                        if (at < 0 || (j != 0 && tick != at)) { return false; }
                        tick = at;
                        auto const full = ToFullScale(*value);
                        values[j] = ScaleDown(full, 32, 7);
                        // Keep the original lanes if folding them would throw away precision.
                        if (ScaleUp(values[j], 7, 32) != full) { return false; }
                    }
                    decoded.push_back({ tick, { 0x40C00001u | (static_cast<uint32_t>(*channel) << 16),
                        (values[2] << 24) | (values[0] << 8) | values[1], 0, 0 }, 2 });
                }
                events.insert(events.end(), decoded.begin(), decoded.end());
                m_points += count * 3;
                return true;
            }

            // ---- the arrangement ----

            void ReadLanes(_In_ XmlNode const& lanes, _In_ std::wstring const& trackId, _In_ TimeUnit unit, _In_ int depth)
            {
                if (depth > MaximumNesting)
                {
                    return;
                }

                auto const unitHere = UnitOf(lanes, unit);
                auto const owner = OwnerOf(lanes, trackId);

                for (auto const& child : lanes.Children)
                {
                    if (m_tooLarge)
                    {
                        return;
                    }

                    auto const childOwner = OwnerOf(child, owner);

                    if (child.Name == L"Lanes")
                    {
                        auto const track = childOwner.empty() ? nullptr : FindTrack(m_work, childOwner);
                        if (track != nullptr && !track->IsFolder && ReadBankedPrograms(child, UnitOf(child, unitHere), 0, 0, m_trackEvents[track->Id])) { continue; }
                        ReadLanes(child, childOwner, unitHere, depth + 1);
                        continue;
                    }

                    auto const track = childOwner.empty() ? nullptr : FindTrack(m_work, childOwner);

                    if (child.Name == L"Clips")
                    {
                        ReadClips(child, track, unitHere);
                    }
                    else if (child.Name == L"Warps" || child.Name == L"Audio" || child.Name == L"Video")
                    {
                        ++m_result.LeftOut.AudioClips;
                    }
                    else if (track == nullptr || track->IsFolder)
                    {
                        if (child.Name == L"Points")
                        {
                            ++m_result.LeftOut.OtherAutomation;
                        }
                    }
                    else if (child.Name == L"Notes")
                    {
                        ReadLooseNotes(child, *track, unitHere);
                    }
                    else if (child.Name == L"Points")
                    {
                        std::vector<AutomationLane> lanesRead{};

                        ReadPoints(child, unitHere, 0, 0, lanesRead, m_trackEvents[track->Id], true);

                        for (auto& lane : lanesRead)
                        {
                            if (track->Lanes.size() < Limits.MaximumLanesPerOwner)
                            {
                                track->Lanes.push_back(std::move(lane));
                            }
                        }
                    }
                    else if (child.Name == L"markers" || child.Name == L"Markers")
                    {
                        ReadMarkers(child, unitHere, track->Tags);
                    }
                }
            }

            void ReadClips(_In_ XmlNode const& clips, _In_opt_ Track* track, _In_ TimeUnit unit)
            {
                auto const unitHere = UnitOf(clips, unit);

                for (auto const& clip : clips.Children)
                {
                    if (clip.Name != L"Clip")
                    {
                        continue;
                    }

                    if (track == nullptr || track->IsFolder)
                    {
                        if (HoldsAudio(clip, 0))
                        {
                            ++m_result.LeftOut.AudioClips;
                        }

                        continue;
                    }

                    if (auto const placement = ReadClip(clip, unitHere, 0); placement.has_value() &&
                        track->Timeline.size() < Limits.MaximumPlacementsPerTrack)
                    {
                        track->Timeline.push_back(*placement);
                    }
                }
            }

            static bool HoldsAudio(_In_ XmlNode const& node, _In_ int depth) noexcept
            {
                if (depth > MaximumNesting)
                {
                    return false;
                }

                for (auto const& child : node.Children)
                {
                    if (child.Name == L"Audio" || child.Name == L"Warps" || child.Name == L"Video" || HoldsAudio(child, depth + 1))
                    {
                        return true;
                    }
                }

                return false;
            }

            static XmlNode const* ContentOf(_In_ XmlNode const& clip) noexcept
            {
                for (auto const& child : clip.Children)
                {
                    if (child.Name == L"Notes" || child.Name == L"Lanes" || child.Name == L"Points" || child.Name == L"Clips" ||
                        child.Name == L"Warps" || child.Name == L"Audio" || child.Name == L"Video")
                    {
                        return &child;
                    }
                }

                return nullptr;
            }

            // A clip on the timeline or in a slot. Its content plays from playStart: a loop from
            // loopStart to loopEnd, or once, for as long as the clip lasts.
            std::optional<Placement> ReadClip(_In_ XmlNode const& node, _In_ TimeUnit unit, _In_ int64_t origin)
            {
                auto const time = Number(node.Attribute(L"time"));

                if (!time.has_value() || (node.Attribute(L"enable") != nullptr && !IsTrue(node.Attribute(L"enable"))))
                {
                    return std::nullopt;
                }

                auto const start = ToTick(*time, unit, origin);
                auto const duration = Number(node.Attribute(L"duration"));
                auto const end = duration.has_value() ? std::max(start, ToTick(*time + std::max(0.0, *duration), unit, origin)) : int64_t{ -1 };

                auto const contentUnit = UnitFrom(node.Attribute(L"contentTimeUnit"), unit);
                auto const playStart = Number(node.Attribute(L"playStart")).value_or(0.0);
                auto const playStop = Number(node.Attribute(L"playStop"));
                auto const loopStart = Number(node.Attribute(L"loopStart"));
                auto const loopEnd = Number(node.Attribute(L"loopEnd"));

                // Its own content, or the content another clip holds.
                auto content = ContentOf(node);
                std::wstring contentId{};

                if (content == nullptr)
                {
                    if (auto const reference = node.Attribute(L"reference"); reference != nullptr)
                    {
                        if (auto const found = m_byId.find(*reference); found != m_byId.end())
                        {
                            content = found->second;
                            contentId = *reference;
                        }
                    }
                }
                else if (auto const id = content->Attribute(L"id"); id != nullptr)
                {
                    contentId = *id;
                }

                if (content == nullptr)
                {
                    return std::nullopt;
                }

                auto const looping = loopStart.has_value() && loopEnd.has_value() && *loopEnd > *loopStart;

                // Clips that play the same content the same way are one clip, linked.
                std::wstring key{};

                if (!contentId.empty())
                {
                    key = std::format(L"{}|{}|{}|{}|{}|{}", contentId, playStart, playStop.value_or(-1.0), looping ? *loopStart : -1.0, looping ? *loopEnd : -1.0, looping ? int64_t{ -1 } : end - start);

                    if (auto const shared = m_shared.find(key); shared != m_shared.end())
                    {
                        return Placement{ shared->second, start, end >= 0 ? end - start : 0 };
                    }
                }

                Gathered gathered{};
                Gather(*content, contentUnit, 0, start, gathered, 0);
                auto const ranges = MakeBends(gathered);

                if (!gathered.HasNotes && gathered.Lanes.empty() && gathered.Events.empty())
                {
                    if (gathered.HasAudio)
                    {
                        ++m_result.LeftOut.AudioClips;
                    }

                    return std::nullopt;
                }

                Clip clip{};
                clip.Id = NewId(L"c");
                clip.Kind = ClipKind::Notes;
                clip.Name = Capped(node.Attribute(L"name"));
                clip.Color = Color(node.Attribute(L"color"));
                clip.Origin = ClipOrigin::Imported;
                clip.OriginDetail = m_result.Application;

                auto const from = Relative(playStart, contentUnit, start);

                if (looping)
                {
                    auto const a = Relative(*loopStart, contentUnit, start);
                    auto const b = std::max(a + 1, Relative(*loopEnd, contentUnit, start));
                    auto const length = b - a;

                    // Starting part way into the loop is the same loop turned round.
                    auto const turn = std::clamp(from, a, b) - a;
                    auto const place = [&](int64_t tick) { return ((tick - a - turn) % length + length) % length; };

                    for (auto const& note : gathered.Notes)
                    {
                        if (note.Tick >= a && note.Tick < b)
                        {
                            auto copy = note;
                            copy.Tick = place(note.Tick);
                            clip.Notes.push_back(copy);
                        }
                    }

                    for (auto const& event : gathered.Events)
                    {
                        if (event.Tick >= a && event.Tick < b)
                        {
                            auto copy = event;
                            copy.Tick = place(event.Tick);
                            clip.Events.push_back(copy);
                        }
                    }

                    for (auto& lane : gathered.Lanes)
                    {
                        AutomationLane kept = lane;
                        kept.Points.clear();

                        for (auto const& point : lane.Points)
                        {
                            if (point.Tick >= a && point.Tick < b)
                            {
                                auto copy = point;
                                copy.Tick = place(point.Tick);
                                kept.Points.push_back(copy);
                            }
                        }

                        std::stable_sort(kept.Points.begin(), kept.Points.end(), [](LanePoint const& x, LanePoint const& y) { return x.Tick < y.Tick; });

                        if (!kept.Points.empty())
                        {
                            clip.Lanes.push_back(std::move(kept));
                        }
                    }

                    clip.Length = length;
                    clip.Loop = true;
                }
                else
                {
                    auto to = playStop.has_value() ? Relative(*playStop, contentUnit, start) : end >= 0 ? from + (end - start) : from;

                    if (!playStop.has_value() && end < 0)
                    {
                        for (auto const& note : gathered.Notes)
                        {
                            to = std::max(to, note.Tick + note.Length);
                        }
                    }

                    to = std::max(to, from + 1);

                    for (auto const& note : gathered.Notes)
                    {
                        if (note.Tick >= from && note.Tick < to)
                        {
                            auto copy = note;
                            copy.Tick -= from;
                            clip.Notes.push_back(copy);
                        }
                    }

                    for (auto const& event : gathered.Events)
                    {
                        if (event.Tick >= from && event.Tick < to)
                        {
                            auto copy = event;
                            copy.Tick -= from;
                            clip.Events.push_back(copy);
                        }
                    }

                    for (auto& lane : gathered.Lanes)
                    {
                        AutomationLane kept = lane;
                        kept.Points.clear();

                        for (auto const& point : lane.Points)
                        {
                            if (point.Tick >= from && point.Tick <= to)
                            {
                                auto copy = point;
                                copy.Tick -= from;
                                kept.Points.push_back(copy);
                            }
                        }

                        if (!kept.Points.empty())
                        {
                            clip.Lanes.push_back(std::move(kept));
                        }
                    }

                    clip.Length = to - from;
                    clip.Loop = false;
                }

                if (clip.Lanes.size() > Limits.MaximumLanesPerOwner)
                {
                    clip.Lanes.resize(Limits.MaximumLanesPerOwner);
                }

                AddBendRanges(clip, ranges);

                if (clip.Events.size() > Limits.MaximumEventsPerClip)
                {
                    m_tooLarge = true;
                }

                Placement placement{ clip.Id, start, end >= 0 ? end - start : 0 };

                if (!key.empty())
                {
                    m_shared.emplace(key, clip.Id);
                }

                m_work.Clips.push_back(std::move(clip));
                return placement;
            }

            // Everything playable in some content, with ticks from offset. Base is where on the
            // timeline the content sits, for content timed in seconds.
            void Gather(_In_ XmlNode const& content, _In_ TimeUnit unit, _In_ int64_t offset, _In_ int64_t base, _Inout_ Gathered& out, _In_ int depth)
            {
                if (depth > MaximumNesting || m_tooLarge)
                {
                    return;
                }

                // Content can be referred to again and again, and is gathered each time: a file that
                // asks for far more than any project needs is too large, rather than a long wait.
                if (++m_gathered > MaximumGathered)
                {
                    m_tooLarge = true;
                    return;
                }

                auto const unitHere = UnitOf(content, unit);

                if (content.Name == L"Notes")
                {
                    out.HasNotes = true;

                    for (auto const& note : content.Children)
                    {
                        if (note.Name == L"Note")
                        {
                            ReadNote(note, unitHere, offset, base, out);
                        }
                    }
                }
                else if (content.Name == L"Lanes")
                {
                    if (ReadBankedPrograms(content, unitHere, offset, base, out.Events)) { return; }
                    for (auto const& child : content.Children)
                    {
                        Gather(child, unitHere, offset, base, out, depth + 1);
                    }
                }
                else if (content.Name == L"Points")
                {
                    ReadPoints(content, unitHere, offset, base, out.Lanes, out.Events, false);
                }
                else if (content.Name == L"Clips")
                {
                    // Clips inside a clip play as part of it, from where each one sits.
                    for (auto const& inner : content.Children)
                    {
                        auto const time = inner.Name == L"Clip" ? Number(inner.Attribute(L"time")) : std::nullopt;

                        if (!time.has_value())
                        {
                            continue;
                        }

                        auto const innerUnit = UnitFrom(inner.Attribute(L"contentTimeUnit"), unitHere);
                        auto const innerStart = offset + Relative(*time, unitHere, base);
                        auto const innerPlay = Relative(Number(inner.Attribute(L"playStart")).value_or(0.0), innerUnit, base);

                        if (auto const innerContent = ContentOf(inner); innerContent != nullptr)
                        {
                            Gather(*innerContent, innerUnit, innerStart - innerPlay, base, out, depth + 1);
                        }
                    }
                }
                else if (content.Name == L"Warps" || content.Name == L"Audio" || content.Name == L"Video")
                {
                    out.HasAudio = true;
                }
            }

            void ReadNote(_In_ XmlNode const& node, _In_ TimeUnit unit, _In_ int64_t offset, _In_ int64_t base, _Inout_ Gathered& out)
            {
                auto const time = Number(node.Attribute(L"time"));
                auto const duration = Number(node.Attribute(L"duration"));
                auto const key = Integer(node.Attribute(L"key"));

                if (!time.has_value() || !duration.has_value() || !key.has_value() || *key < 0 || *key > 127)
                {
                    return;
                }

                if (++m_notes > Limits.MaximumNotesInSequence)
                {
                    m_tooLarge = true;
                    return;
                }

                Note note{};
                note.Tick = offset + Relative(*time, unit, base);
                note.Length = std::max<int64_t>(1, offset + Relative(*time + std::max(0.0, *duration), unit, base) - note.Tick);
                note.Number = static_cast<uint8_t>(*key);
                note.Channel = static_cast<uint8_t>(std::clamp<int64_t>(Integer(node.Attribute(L"channel")).value_or(0), 0, 15));

                auto const velocity = Number(node.Attribute(L"vel"));
                auto const release = Number(node.Attribute(L"rel"));
                note.Velocity = velocity.has_value() ? ToVelocity(*velocity) : DefaultVelocity;
                note.ReleaseVelocity = release.has_value() ? ToVelocity(*release) : DefaultReleaseVelocity;

                // A note's own expressions, such as its pitch or pressure over time: one timeline, or
                // lanes of them, which can hold lanes of their own.
                std::vector<StoredNoteCurve> stored{};
                for (auto const& child : node.Children)
                {
                    if (child.Name == L"Points")
                    {
                        ReadNoteExpression(child, note, unit, base, out, stored);
                    }
                    else if (child.Name == L"Lanes")
                    {
                        ReadNoteLanes(child, note, unit, base, out, stored, 0);
                    }
                }

                if (!stored.empty()) { note.StoredCurves.Data = std::make_shared<std::vector<StoredNoteCurve> const>(std::move(stored)); }
                out.Notes.push_back(std::move(note));
            }

            // Lanes inside lanes are read as deep as other content nests. Anything deeper is left out.
            void ReadNoteLanes(_In_ XmlNode const& lanes, _In_ Note const& note, _In_ TimeUnit unit, _In_ int64_t base, _Inout_ Gathered& out,
                _Inout_ std::vector<StoredNoteCurve>& stored, _In_ int depth)
            {
                if (depth > MaximumNesting)
                {
                    LeaveOutExpression(lanes);
                    return;
                }

                auto const lanesUnit = UnitOf(lanes, unit);

                for (auto const& inner : lanes.Children)
                {
                    if (inner.Name == L"Points")
                    {
                        ReadNoteExpression(inner, note, lanesUnit, base, out, stored);
                    }
                    else if (inner.Name == L"Lanes")
                    {
                        ReadNoteLanes(inner, note, lanesUnit, base, out, stored, depth + 1);
                    }
                }
            }

            // Counted once, however many clips play the content it's in.
            void LeaveOutExpression(_In_ XmlNode const& timeline)
            {
                if (m_expressions.insert(&timeline).second)
                {
                    ++m_result.LeftOut.NoteExpressions;
                }
            }

            // A note's own expression, as the per-note messages that do the same. Times are from the
            // note's start. Keep a formant or a gain outside MIDI volume's range for re-export.
            void ReadNoteExpression(_In_ XmlNode const& points, _In_ Note const& note, _In_ TimeUnit unit, _In_ int64_t base, _Inout_ Gathered& out,
                _Inout_ std::vector<StoredNoteCurve>& stored)
            {
                auto const target = points.Child(L"Target");
                auto const expression = target != nullptr ? target->Attribute(L"expression") : nullptr;

                if (expression == nullptr || target->Attribute(L"parameter") != nullptr)
                {
                    LeaveOutExpression(points);
                    return;
                }

                std::optional<NoteCurve> curve{};

                auto const unitName = points.Attribute(L"unit");
                auto const units = unitName ? std::wstring_view{ *unitName } : std::wstring_view{};
                if (*expression == L"gain" || *expression == L"formant")
                {
                    if (!IsStoredCurveUnit(units)) { LeaveOutExpression(points); return; }
                    auto const gain = *expression == L"gain";
                    bool playable = gain && (units == L"normalized" || units == L"percent" || units == L"linear" || units == L"decibel");
                    StoredNoteCurve lane{ gain, std::wstring{ units }, {} };
                    for (auto const& p : points.Children)
                    {
                        if (p.Name == L"Target") { continue; }
                        auto const time = Number(p.Attribute(L"time"));
                        auto const value = Number(p.Attribute(L"value"));
                        if ((p.Name != L"RealPoint" && p.Name != L"IntegerPoint") || !time || !value) { LeaveOutExpression(points); return; }
                        if (lane.Points.size() >= Limits.MaximumPointsPerLane || lane.Points.size() + m_points >= Limits.MaximumLanePointsInSequence)
                        {
                            m_tooLarge = true;
                            return;
                        }
                        lane.Points.push_back({ Relative(*time, UnitOf(points, unit), std::max<int64_t>(0, base + note.Tick)), *value, Holds(p) });
                        playable = playable && (units == L"decibel" ? *value <= 0 : *value >= 0 && *value <= (units == L"percent" ? 100.0 : 1.0));
                    }
                    if (lane.Points.empty()) { LeaveOutExpression(points); return; }
                    if (!playable)
                    {
                        if (stored.size() >= Limits.MaximumLanesPerOwner) { m_tooLarge = true; return; }
                        m_points += lane.Points.size();
                        stored.push_back(std::move(lane));
                        if (m_expressions.insert(&points).second) { ++m_result.StoredSilentExpressions; }
                        return;
                    }
                    curve = NoteCurve::Gain;
                }
                else if (*expression == L"transpose")
                {
                    curve = NoteCurve::Transpose;
                }
                else if (*expression == L"pitchBend")
                {
                    curve = NoteCurve::PitchBend;
                }
                else if (*expression == L"timbre")
                {
                    curve = NoteCurve::Timbre;
                }
                else if (*expression == L"pan")
                {
                    curve = NoteCurve::Pan;
                }
                else if (*expression == L"pressure" || *expression == L"polyPressure")
                {
                    curve = NoteCurve::Pressure;
                }

                if (!curve.has_value())
                {
                    LeaveOutExpression(points);
                    return;
                }

                auto const percent = unitName != nullptr && *unitName == L"percent";
                auto const read = ReadCurve(points, UnitOf(points, unit), note.Tick, std::max<int64_t>(0, base + note.Tick));

                for (auto const& [tick, raw] : read)
                {
                    auto const value = ToFullScale(percent ? raw / 100.0 : raw);

                    switch (*curve)
                    {
                    case NoteCurve::Transpose:
                        out.Bends.push_back(GatheredBend{ tick, note.Channel, note.Number, raw });
                        break;
                    case NoteCurve::PitchBend:
                        out.Events.push_back(PerNoteEvent(tick, PerNotePitchBendStatus, note.Channel, note.Number, 0, value));
                        break;
                    case NoteCurve::Timbre:
                        out.Events.push_back(PerNoteEvent(tick, PerNoteRegisteredStatus, note.Channel, note.Number, TimbreController, value));
                        break;
                    case NoteCurve::Pan:
                        out.Events.push_back(PerNoteEvent(tick, PerNoteRegisteredStatus, note.Channel, note.Number, PanController, value));
                        break;
                    case NoteCurve::Gain:
                        out.Events.push_back(PerNoteEvent(tick, PerNoteRegisteredStatus, note.Channel, note.Number, VolumeController,
                            units == L"decibel" ? ToFullScale(std::pow(10.0, raw / 20.0)) : value));
                        break;
                    case NoteCurve::Pressure:
                        out.Events.push_back(PerNoteEvent(tick, PolyPressureStatus, note.Channel, note.Number, 0, value));
                        break;
                    }
                }
            }

            // A timeline of points as ticks and values, time 0 at origin. Base is where on the
            // timeline time 0 is, for points in seconds. A straight line between two points comes
            // in as steps, because messages don't glide.
            std::vector<std::pair<int64_t, double>> ReadCurve(_In_ XmlNode const& points, _In_ TimeUnit unit, _In_ int64_t origin, _In_ int64_t base, _In_ size_t maximum = Limits.MaximumLanePointsInSequence)
            {
                struct Read
                {
                    int64_t Tick{ 0 };
                    double Value{ 0 };
                    bool Hold{ false };
                };

                std::vector<Read> read{};

                for (auto const& point : points.Children)
                {
                    if (point.Name != L"RealPoint" && point.Name != L"IntegerPoint")
                    {
                        continue;
                    }

                    auto const time = Number(point.Attribute(L"time"));
                    auto const value = Number(point.Attribute(L"value"));

                    if (!time.has_value() || !value.has_value() || !std::isfinite(*time) || !std::isfinite(*value) || read.size() >= Limits.MaximumPointsPerLane)
                    {
                        continue;
                    }

                    read.push_back(Read{ origin + Relative(*time, unit, base), *value, Holds(point) });
                }

                std::stable_sort(read.begin(), read.end(), [](Read const& a, Read const& b) { return a.Tick < b.Tick; });

                std::vector<std::pair<int64_t, double>> curve{};

                auto const add = [&](int64_t tick, double value)
                {
                    if (++m_points > Limits.MaximumLanePointsInSequence || curve.size() >= maximum)
                    {
                        m_tooLarge = true;
                        return false;
                    }

                    curve.emplace_back(tick, value);
                    return true;
                };

                for (size_t i = 0; i < read.size(); ++i)
                {
                    auto const& here = read[i];

                    if (!add(here.Tick, here.Value))
                    {
                        break;
                    }

                    if (here.Hold || i + 1 == read.size() || read[i + 1].Value == here.Value)
                    {
                        continue;
                    }

                    auto const& next = read[i + 1];
                    auto const span = next.Tick - here.Tick;
                    auto stopped{ false };

                    for (auto tick = here.Tick + RampStep; tick < next.Tick; tick += RampStep)
                    {
                        auto const share = static_cast<double>(tick - here.Tick) / static_cast<double>(span);

                        if (!add(tick, here.Value + (next.Value - here.Value) * share))
                        {
                            stopped = true;
                            break;
                        }
                    }

                    if (stopped)
                    {
                        break;
                    }
                }

                return curve;
            }

            // A note's pitch in semitones becomes Per-Note Pitch Bend at the sequencer's default
            // range, or, on a channel that bends further than that, at a range wide enough. Gives the
            // wider ranges, by channel, and 0 for the rest.
            static std::array<double, 16> MakeBends(_Inout_ Gathered& gathered)
            {
                std::array<double, 16> widest{};

                for (auto const& bend : gathered.Bends)
                {
                    auto& channel = widest[bend.Channel & 0x0F];
                    channel = std::max(channel, std::abs(bend.Semitones));
                }

                std::array<double, 16> ranges{};

                for (size_t channel = 0; channel < ranges.size(); ++channel)
                {
                    if (widest[channel] > DefaultPerNoteBendRange)
                    {
                        ranges[channel] = std::min(std::ceil(widest[channel]), MaximumPerNoteBendRange);
                    }
                }

                for (auto const& bend : gathered.Bends)
                {
                    auto const range = ranges[bend.Channel & 0x0F] > 0 ? ranges[bend.Channel & 0x0F] : DefaultPerNoteBendRange;
                    gathered.Events.push_back(PerNoteEvent(bend.Tick, PerNotePitchBendStatus, bend.Channel, bend.Key, 0, BendValue(bend.Semitones, range)));
                }

                gathered.Bends.clear();
                return ranges;
            }

            // A wider range goes in the clip as the Registered Controller that sets it, at the start.
            static void AddBendRanges(_Inout_ Clip& clip, _In_ std::array<double, 16> const& ranges)
            {
                for (size_t channel = ranges.size(); channel-- > 0;)
                {
                    if (ranges[channel] > 0)
                    {
                        clip.Events.insert(clip.Events.begin(), PerNoteBendRange(0, static_cast<uint8_t>(channel), ranges[channel]));
                    }
                }
            }

            void ReadLooseNotes(_In_ XmlNode const& notes, _Inout_ Track& track, _In_ TimeUnit unit)
            {
                Gathered gathered{};
                Gather(notes, unit, 0, 0, gathered, 0);
                auto const ranges = MakeBends(gathered);

                std::erase_if(gathered.Notes, [](Note const& note) { return note.Tick < 0; });
                std::erase_if(gathered.Events, [](ClipEvent const& event) { return event.Tick < 0; });

                if (gathered.Notes.empty())
                {
                    return;
                }

                Clip clip{};
                clip.Id = NewId(L"c");
                clip.Kind = ClipKind::Notes;
                clip.Name = track.Name;
                clip.Loop = false;
                clip.Origin = ClipOrigin::Imported;
                clip.OriginDetail = m_result.Application;

                int64_t end{ 1 };

                for (auto const& note : gathered.Notes)
                {
                    end = std::max(end, note.Tick + note.Length);
                }

                clip.Length = end;
                clip.Notes = std::move(gathered.Notes);
                clip.Events = std::move(gathered.Events);
                AddBendRanges(clip, ranges);

                if (clip.Events.size() > Limits.MaximumEventsPerClip)
                {
                    m_tooLarge = true;
                }

                if (track.Timeline.size() < Limits.MaximumPlacementsPerTrack)
                {
                    track.Timeline.push_back(Placement{ clip.Id, 0, 0 });
                    m_work.Clips.push_back(std::move(clip));
                }
            }

            // Automation a sequence has a lane for: controllers, pitch bend, channel pressure and
            // program. Values become 32 bits. Poly pressure, which is for one key, becomes messages.
            void ReadPoints(_In_ XmlNode const& points, _In_ TimeUnit unit, _In_ int64_t offset, _In_ int64_t base, _Inout_ std::vector<AutomationLane>& lanes, _Inout_ std::vector<ClipEvent>& events, _In_ bool onTrack)
            {
                auto const target = points.Child(L"Target");
                auto const expression = target != nullptr ? target->Attribute(L"expression") : nullptr;

                if (expression == nullptr || target->Attribute(L"parameter") != nullptr)
                {
                    ++m_result.LeftOut.OtherAutomation;
                    return;
                }

                if (*expression == L"polyPressure")
                {
                    auto const key = Integer(target->Attribute(L"key"));
                    auto const channelNumber = Integer(target->Attribute(L"channel"));
                    auto const unitName = points.Attribute(L"unit");
                    auto const percent = unitName != nullptr && *unitName == L"percent";

                    // Without an explicit channel and pressure scale, don't guess what a track
                    // target means. Keep the existing defaults for files with pressure in a clip.
                    auto const knownChannel = channelNumber.has_value() && *channelNumber >= 0 && *channelNumber <= 15;
                    auto const knownScale = unitName != nullptr && (percent || *unitName == L"normalized");
                    if (!key.has_value() || *key < 0 || *key > 127 || (onTrack && (!knownChannel || !knownScale)))
                    {
                        ++m_result.LeftOut.OtherAutomation;
                        return;
                    }

                    auto const channel = static_cast<uint8_t>(std::clamp<int64_t>(channelNumber.value_or(0), 0, 15));
                    auto const before = events.size();
                    auto const maximum = onTrack ? Limits.MaximumEventsPerClip - before : Limits.MaximumLanePointsInSequence;

                    for (auto const& [tick, raw] : ReadCurve(points, UnitOf(points, unit), offset, base, maximum))
                    {
                        if (!onTrack || tick >= 0)
                        {
                            events.push_back(PerNoteEvent(tick, PolyPressureStatus, channel, static_cast<uint8_t>(*key), 0, ToFullScale(percent ? raw / 100.0 : raw)));
                        }
                    }

                    if (onTrack && events.size() == before)
                    {
                        ++m_result.LeftOut.OtherAutomation;
                    }

                    return;
                }

                AutomationLane lane{};
                lane.Id = NewId(L"a");

                if (*expression == L"channelController")
                {
                    auto const controller = Integer(target->Attribute(L"controller"));

                    if (!controller.has_value() || *controller < 0 || *controller > 127)
                    {
                        ++m_result.LeftOut.OtherAutomation;
                        return;
                    }

                    lane.Target = LaneTarget::Controller;
                    lane.Number = static_cast<uint16_t>(*controller);
                }
                else if (*expression == L"pitchBend")
                {
                    lane.Target = LaneTarget::PitchBend;
                }
                else if (*expression == L"channelPressure")
                {
                    lane.Target = LaneTarget::ChannelPressure;
                }
                else if (*expression == L"programChange")
                {
                    lane.Target = LaneTarget::Program;
                }
                else
                {
                    ++m_result.LeftOut.OtherAutomation;
                    return;
                }

                lane.Channel = static_cast<uint8_t>(std::clamp<int64_t>(Integer(target->Attribute(L"channel")).value_or(0), 0, 15));

                auto const unitName = points.Attribute(L"unit");
                auto const percent = unitName != nullptr && *unitName == L"percent";
                auto const unitHere = UnitOf(points, unit);

                for (auto const& point : points.Children)
                {
                    if (point.Name != L"RealPoint" && point.Name != L"IntegerPoint" && point.Name != L"EnumPoint")
                    {
                        continue;
                    }

                    auto const time = Number(point.Attribute(L"time"));
                    auto const value = Number(point.Attribute(L"value"));

                    if (!time.has_value() || !value.has_value() || lane.Points.size() >= Limits.MaximumPointsPerLane)
                    {
                        continue;
                    }

                    if (++m_points > Limits.MaximumLanePointsInSequence)
                    {
                        m_tooLarge = true;
                        return;
                    }

                    // A program is a number from 0 to 127 unless it's already from 0 to 1.
                    auto normalized = percent ? *value / 100.0 : *value;

                    if (lane.Target == LaneTarget::Program && (point.Name != L"RealPoint" || *value > 1.0))
                    {
                        normalized = *value / 127.0;
                    }

                    LanePoint read{};
                    read.Tick = std::max<int64_t>(0, offset + Relative(*time, unitHere, base));
                    read.Value = ToFullScale(normalized);
                    read.Hold = Holds(point);
                    lane.Points.push_back(read);
                }

                if (!lane.Points.empty())
                {
                    std::stable_sort(lane.Points.begin(), lane.Points.end(), [](LanePoint const& a, LanePoint const& b) { return a.Tick < b.Tick; });
                    lanes.push_back(std::move(lane));
                }
            }

            void ReadMarkers(_In_ XmlNode const& markers, _In_ TimeUnit unit, _Inout_ std::vector<Tag>& tags)
            {
                auto const unitHere = UnitOf(markers, unit);

                for (auto const& marker : markers.Children)
                {
                    if (marker.Name != L"Marker" || tags.size() >= Limits.MaximumTags)
                    {
                        continue;
                    }

                    auto const time = Number(marker.Attribute(L"time"));

                    if (!time.has_value())
                    {
                        continue;
                    }

                    Tag tag{};
                    tag.Tick = ToTick(*time, unitHere, 0);
                    tag.Text = Capped(marker.Attribute(L"name"));
                    tag.Color = Color(marker.Attribute(L"color"));
                    tags.push_back(std::move(tag));
                }
            }

            // ---- the launcher ----

            void ReadScenes(_In_opt_ XmlNode const* scenes)
            {
                if (scenes == nullptr)
                {
                    return;
                }

                for (auto const& node : scenes->Children)
                {
                    if (node.Name != L"Scene" || m_result.Scenes.size() >= Limits.MaximumScenes)
                    {
                        continue;
                    }

                    Scene scene{};
                    scene.Id = NewId(L"s");
                    scene.Name = Capped(node.Attribute(L"name"));

                    auto const index = m_result.Scenes.size();
                    m_result.Scenes.push_back(std::move(scene));

                    ReadSlots(node, index, TimeUnit::Beats, 0);
                }
            }

            void ReadSlots(_In_ XmlNode const& node, _In_ size_t scene, _In_ TimeUnit unit, _In_ int depth)
            {
                if (depth > MaximumNesting)
                {
                    return;
                }

                auto const unitHere = UnitOf(node, unit);

                for (auto const& child : node.Children)
                {
                    if (child.Name != L"ClipSlot")
                    {
                        ReadSlots(child, scene, unitHere, depth + 1);
                        continue;
                    }

                    auto const owner = OwnerOf(child, std::wstring{});
                    auto const track = owner.empty() ? nullptr : FindTrack(m_work, owner);
                    auto const clip = child.Child(L"Clip");

                    if (track == nullptr || track->IsFolder || clip == nullptr)
                    {
                        continue;
                    }

                    if (auto const placement = ReadClip(*clip, UnitOf(child, unitHere), 0); placement.has_value())
                    {
                        if (track->Slots.size() <= scene)
                        {
                            track->Slots.resize(scene + 1);
                        }

                        track->Slots[scene] = placement->ClipId;
                    }
                }
            }

            ImportedDawProject& m_result;
            Sequence m_work{};
            TempoMap m_tempoMap{};
            std::unordered_map<std::wstring, std::wstring> m_trackIds{};
            std::unordered_map<std::wstring, std::vector<ClipEvent>> m_trackEvents{};
            std::unordered_map<std::wstring, XmlNode const*> m_byId{};
            std::map<std::wstring, std::wstring> m_shared{};
            std::set<XmlNode const*> m_expressions{};
            size_t m_trackCount{ 0 };
            size_t m_notes{ 0 };
            size_t m_points{ 0 };
            size_t m_gathered{ 0 };
            bool m_tooLarge{ false };
        };

        void ReadMetadata(_In_ XmlNode const& metadata, _Inout_ ImportedDawProject& result)
        {
            auto const text = [&](wchar_t const* name)
            {
                auto const node = metadata.Child(name);
                return node != nullptr ? node->Text.substr(0, Limits.MaximumTextLength) : std::wstring{};
            };

            result.Title = text(L"Title");
            result.Artist = text(L"Artist");
            result.Copyright = text(L"Copyright");
        }

        DawProjectStatus FromZipStatus(_In_ midiapp::ZipStatus status) noexcept
        {
            switch (status)
            {
            case midiapp::ZipStatus::Read:
                return DawProjectStatus::Read;

            case midiapp::ZipStatus::NotAZip:
            case midiapp::ZipStatus::CannotOpen:
                return DawProjectStatus::NotAProject;

            case midiapp::ZipStatus::TooManyEntries:
            case midiapp::ZipStatus::TooLarge:
                return DawProjectStatus::TooLarge;

            default:
                return DawProjectStatus::Damaged;
            }
        }

        ImportedDawProject ImportFromZip(_In_ midiapp::ZipReader const& zip)
        {
            ImportedDawProject result{};
            midiapp::ZipItem const* project{ nullptr };
            midiapp::ZipItem const* metadata{ nullptr };

            for (auto const& item : zip.Items())
            {
                if (::_wcsicmp(item.Name.c_str(), L"project.xml") == 0)
                {
                    project = &item;
                }
                else if (::_wcsicmp(item.Name.c_str(), L"metadata.xml") == 0)
                {
                    metadata = &item;
                }
            }

            if (project == nullptr)
            {
                result.Status = DawProjectStatus::NotAProject;
                return result;
            }

            XmlNode root{};

            {
                std::vector<uint8_t> bytes{};

                if (auto const extracted = zip.Extract(*project, MaximumProjectBytes, bytes); extracted != midiapp::ZipStatus::Read)
                {
                    result.Status = FromZipStatus(extracted);
                    return result;
                }

                if (auto const parsed = ParseXml(bytes, root); parsed != DawProjectStatus::Read)
                {
                    result.Status = parsed;
                    return result;
                }
            }

            if (root.Name != L"Project")
            {
                result.Status = DawProjectStatus::NotAProject;
                return result;
            }

            Importer importer{ result };
            importer.Read(root);

            if (result.Status != DawProjectStatus::Read)
            {
                return ImportedDawProject{ result.Status };
            }

            // The metadata is a nice to have: a damaged one doesn't stop the import.
            if (metadata != nullptr)
            {
                std::vector<uint8_t> bytes{};
                XmlNode meta{};

                if (zip.Extract(*metadata, MaximumMetadataBytes, bytes) == midiapp::ZipStatus::Read &&
                    ParseXml(bytes, meta) == DawProjectStatus::Read && meta.Name == L"MetaData")
                {
                    ReadMetadata(meta, result);
                }
            }

            return result;
        }

        // ---------------------------------------------------------------- XML out

        std::string Escape(_In_ std::wstring_view text)
        {
            std::wstring escaped{};
            escaped.reserve(text.size());

            for (auto const c : text)
            {
                switch (c)
                {
                case L'&': escaped += L"&amp;"; break;
                case L'<': escaped += L"&lt;"; break;
                case L'>': escaped += L"&gt;"; break;
                case L'"': escaped += L"&quot;"; break;
                case L'\t': escaped += L"&#9;"; break;
                case L'\n': escaped += L"&#10;"; break;
                case L'\r': escaped += L"&#13;"; break;

                default:
                    // XML 1.0 has no way to write the other control characters.
                    if (c >= 0x20 && c != 0xFFFE && c != 0xFFFF)
                    {
                        escaped += c;
                    }

                    break;
                }
            }

            return ToUtf8(escaped);
        }

        std::string Beats(_In_ int64_t ticks)
        {
            return std::format("{:.6f}", static_cast<double>(ticks) / static_cast<double>(TicksPerQuarterNote));
        }

        std::string HexColor(_In_ uint32_t color)
        {
            return std::format("#{:06x}", color & 0xFFFFFF);
        }

        using Attributes = std::vector<std::pair<char const*, std::string>>;

        class XmlOut
        {
        public:
            void Begin(_In_ char const* name, _In_ Attributes const& attributes)
            {
                Start(name, attributes);
                m_text += ">\n";
                ++m_depth;
            }

            void Empty(_In_ char const* name, _In_ Attributes const& attributes)
            {
                Start(name, attributes);
                m_text += "/>\n";
            }

            void End(_In_ char const* name)
            {
                --m_depth;
                m_text.append(m_depth * 2, ' ');
                m_text += "</";
                m_text += name;
                m_text += ">\n";
            }

            void TextElement(_In_ char const* name, _In_ std::wstring const& text)
            {
                m_text.append(m_depth * 2, ' ');
                m_text += std::format("<{}>{}</{}>\n", name, Escape(text), name);
            }

            // Already escaped: for the many notes, written without building attribute lists.
            void Line(_In_ std::string const& line)
            {
                m_text.append(m_depth * 2, ' ');
                m_text += line;
                m_text += '\n';
            }

            // An already escaped start tag, closed later with End.
            void Open(_In_ std::string const& line)
            {
                Line(line);
                ++m_depth;
            }

            std::vector<uint8_t> Take()
            {
                return std::vector<uint8_t>{ m_text.begin(), m_text.end() };
            }

        private:
            void Start(_In_ char const* name, _In_ Attributes const& attributes)
            {
                m_text.append(m_depth * 2, ' ');
                m_text += '<';
                m_text += name;

                for (auto const& [key, value] : attributes)
                {
                    m_text += std::format(" {}=\"{}\"", key, value);
                }
            }

            std::string m_text{ "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n" };
            size_t m_depth{ 0 };
        };

        struct NoteLane
        {
            NoteCurve Curve{ NoteCurve::Transpose };

            // Ticks from the note's start, and the value: semitones for its pitch, 0 to 1 otherwise.
            std::vector<std::pair<int64_t, double>> Points{};
        };

        struct KeyLane
        {
            uint8_t Channel{ 0 };
            uint8_t Key{ 0 };
            std::vector<LanePoint> Points{};
        };

        struct FromEvents
        {
            std::vector<AutomationLane> Lanes{};
            // Bank MSB, bank LSB and program belong together, even beside ordinary program lanes.
            std::map<uint8_t, std::array<AutomationLane, 3>> BankedPrograms{};

            // Poly pressure, a lane for each key.
            std::vector<KeyLane> Pressure{};

            // A note's own expressions, by its place in the clip's notes.
            std::map<size_t, std::vector<NoteLane>> ByNote{};

            size_t Skipped{ 0 };
        };

        class Exporter
        {
        public:
            Exporter(_In_ Sequence const& sequence, _In_ DawProjectText const& text, _Inout_ DawProjectExport& result) noexcept :
                m_sequence(sequence), m_text(text), m_result(result)
            {
            }

            std::vector<uint8_t> Project()
            {
                XmlOut x{};
                x.Begin("Project", { { "version", "1.0" } });
                x.Empty("Application", { { "name", Escape(m_text.Application) }, { "version", Escape(m_text.Version.empty() ? std::wstring{ L"1.0" } : m_text.Version) } });

                auto const tempoId = NextId();
                auto const meterId = NextId();
                auto const firstMeter = m_sequence.Meter.empty() ? MeterChange{} : m_sequence.Meter.front();
                auto const firstTempo = m_sequence.Tempo.empty() ? 120.0 : m_sequence.Tempo.front().BeatsPerMinute;

                x.Begin("Transport", {});
                x.Empty("Tempo", { { "id", tempoId }, { "name", "Tempo" }, { "unit", "bpm" }, { "value", std::format("{:.6f}", firstTempo) },
                    { "min", std::format("{:.6f}", MinimumBeatsPerMinute) }, { "max", std::format("{:.6f}", MaximumBeatsPerMinute) } });
                x.Empty("TimeSignature", { { "id", meterId }, { "numerator", std::to_string(firstMeter.Numerator) }, { "denominator", std::to_string(firstMeter.Denominator) } });
                x.End("Transport");

                x.Begin("Structure", {});

                for (auto const& track : m_sequence.Tracks)
                {
                    WriteTrack(x, track);
                }

                x.End("Structure");

                x.Begin("Arrangement", { { "id", NextId() } });
                x.Begin("Lanes", { { "timeUnit", "beats" }, { "id", NextId() } });

                ForEachTrack(m_sequence, [&](Track const& track, size_t)
                {
                    if (!track.IsFolder)
                    {
                        WriteTrackLanes(x, track);
                    }

                    return true;
                });

                x.End("Lanes");

                if (!m_sequence.Tags.empty())
                {
                    x.Begin("Markers", { { "id", NextId() }, { "timeUnit", "beats" } });
                    WriteMarkers(x, m_sequence.Tags);
                    x.End("Markers");
                }

                if (m_sequence.Tempo.size() > 1 || (!m_sequence.Tempo.empty() && m_sequence.Tempo.front().RampToNext))
                {
                    x.Begin("TempoAutomation", { { "id", NextId() }, { "timeUnit", "beats" }, { "unit", "bpm" } });
                    x.Empty("Target", { { "parameter", tempoId } });

                    for (auto const& point : m_sequence.Tempo)
                    {
                        x.Empty("RealPoint", { { "time", Beats(point.Tick) }, { "value", std::format("{:.6f}", point.BeatsPerMinute) },
                            { "interpolation", point.RampToNext ? "linear" : "hold" } });
                    }

                    x.End("TempoAutomation");
                }

                if (m_sequence.Meter.size() > 1)
                {
                    x.Begin("TimeSignatureAutomation", { { "id", NextId() }, { "timeUnit", "beats" } });
                    x.Empty("Target", { { "parameter", meterId } });

                    for (auto const& change : m_sequence.Meter)
                    {
                        x.Empty("TimeSignaturePoint", { { "time", Beats(change.Tick) }, { "numerator", std::to_string(change.Numerator) },
                            { "denominator", std::to_string(change.Denominator) } });
                    }

                    x.End("TimeSignatureAutomation");
                }

                x.End("Arrangement");

                if (!m_sequence.Scenes.empty())
                {
                    x.Begin("Scenes", {});

                    for (size_t index = 0; index < m_sequence.Scenes.size(); ++index)
                    {
                        WriteScene(x, m_sequence.Scenes[index], index);
                    }

                    x.End("Scenes");
                }

                x.End("Project");
                return x.Take();
            }

            std::vector<uint8_t> Metadata()
            {
                XmlOut x{};
                x.Begin("MetaData", {});

                if (!m_text.Title.empty())
                {
                    x.TextElement("Title", m_text.Title);
                }

                if (!m_text.Artist.empty())
                {
                    x.TextElement("Artist", m_text.Artist);
                }

                if (!m_text.Copyright.empty())
                {
                    x.TextElement("Copyright", m_text.Copyright);
                }

                x.End("MetaData");
                return x.Take();
            }

        private:
            std::string NextId()
            {
                return std::format("id{}", m_nextId++);
            }

            void WriteTrack(_Inout_ XmlOut& x, _In_ Track const& track)
            {
                auto const id = NextId();
                m_trackIds[track.Id] = id;

                Attributes attributes{ { "id", id }, { "name", Escape(track.Name) }, { "color", HexColor(track.Color) },
                    { "contentType", track.IsFolder ? "tracks" : "notes" }, { "loaded", "true" } };

                if (!track.IsFolder && !track.Destination.Endpoint.IsEmpty() && m_text.PlayedOn)
                {
                    auto const& endpoint = track.Destination.Endpoint;
                    attributes.emplace_back("comment", Escape(m_text.PlayedOn(endpoint.Name.empty() ? endpoint.Id : endpoint.Name)));
                }

                if (track.IsFolder) { m_result.SkippedMessages += track.Startup.size(); }

                x.Begin("Track", attributes);
                x.Begin("Channel", { { "id", NextId() }, { "role", track.IsFolder ? "submix" : "regular" }, { "solo", track.Soloed ? "true" : "false" }, { "audioChannels", "2" } });
                x.Empty("Mute", { { "id", NextId() }, { "name", "Mute" }, { "value", track.Muted ? "true" : "false" } });
                x.End("Channel");

                for (auto const& child : track.Children)
                {
                    WriteTrack(x, child);
                }

                x.End("Track");
            }

            void WriteTrackLanes(_Inout_ XmlOut& x, _In_ Track const& track)
            {
                x.Begin("Lanes", { { "track", m_trackIds[track.Id] }, { "id", NextId() } });

                auto const channel = track.Destination.Channel;

                // DAWproject has no transport-start list. Use track automation at song start,
                // never a looped clip or a scene, for setup messages it can represent.
                std::vector<bool> written(track.Lanes.size());
                if (!track.Startup.empty())
                {
                    Clip setup{};
                    setup.Length = 1;
                    setup.Events = track.Startup;
                    for (auto& event : setup.Events) { event.Tick = 0; }
                    auto const events = ConvertEvents(setup, channel);
                    for (auto const& lane : events.Lanes)
                    {
                        // Keep setup and later automation for the same destination in one lane.
                        auto const next = std::find_if(track.Lanes.begin(), track.Lanes.end(), [&](AutomationLane const& other)
                        {
                            return other.Target == lane.Target && (lane.Target != LaneTarget::Controller || other.Number == lane.Number) &&
                                (channel >= 0 || lane.Channel == other.Channel);
                        });
                        if (next == track.Lanes.end()) { WritePoints(x, lane, channel); }
                        else
                        {
                            WritePoints(x, *next, channel, &lane.Points);
                            written[static_cast<size_t>(next - track.Lanes.begin())] = true;
                        }
                    }
                    for (auto const& lane : events.Pressure) { WritePressure(x, lane, channel); }
                    WriteBankedPrograms(x, events, channel);
                    m_result.SkippedMessages += events.Skipped;
                }

                if (!track.Timeline.empty())
                {
                    x.Begin("Clips", { { "id", NextId() } });

                    for (auto const& placement : track.Timeline)
                    {
                        if (auto const found = FindClip(m_sequence, placement.ClipId); found != nullptr)
                        {
                            auto const& clip = Playable(*found);
                            WriteClip(x, clip, placement.Tick, placement.Length > 0 ? placement.Length : clip.Length, channel);
                        }
                    }

                    x.End("Clips");
                }

                for (size_t i = 0; i < track.Lanes.size(); ++i)
                {
                    if (!written[i]) { WritePoints(x, track.Lanes[i], channel); }
                }

                m_result.SkippedLanes += Unwritable(track.Lanes);

                if (!track.Tags.empty())
                {
                    x.Begin("markers", { { "id", NextId() }, { "timeUnit", "beats" } });
                    WriteMarkers(x, track.Tags);
                    x.End("markers");
                }

                x.End("Lanes");
            }

            void WriteMarkers(_Inout_ XmlOut& x, _In_ std::vector<Tag> const& tags)
            {
                for (auto const& tag : tags)
                {
                    Attributes attributes{ { "time", Beats(tag.Tick) }, { "name", Escape(tag.Text) } };

                    if (tag.Color.has_value())
                    {
                        attributes.emplace_back("color", HexColor(*tag.Color));
                    }

                    x.Empty("Marker", attributes);
                }
            }

            Clip const& Playable(_In_ Clip const& clip)
            {
                auto const pattern = clip.Kind == ClipKind::Pattern && clip.Pattern.has_value();
                auto const generator = clip.Kind == ClipKind::Generator && clip.Generator.has_value();

                if (!pattern && !generator)
                {
                    return clip;
                }

                auto found = m_rendered.find(clip.Id);

                if (found == m_rendered.end())
                {
                    auto const meter = m_sequence.Meter.empty() ? MeterChange{} : m_sequence.Meter.front();
                    auto const ceiling = TicksPerBar(meter) * RenderedMaximumBars;
                    HumanizeContext const humanize{ &m_sequence, nullptr, nullptr };
                    auto notes = generator ? MakeNotesFromGenerator(clip, RenderedGeneratorPasses, ceiling, nullptr, &humanize) : MakeNotesFromPattern(clip, ceiling, &humanize);

                    // Counted once, under the clip's own id.
                    notes.Id = clip.Id;
                    found = m_rendered.emplace(clip.Id, std::move(notes)).first;

                    // A pattern's slides bend at its own range.
                    if (pattern)
                    {
                        m_bendRanges[clip.Id] = static_cast<double>(clip.Pattern->SlideBendRange);
                    }
                }

                return found->second;
            }

            // Every placement gets its own copy: other apps haven't been seen reading a reference.
            // A track with a fixed channel plays everything on it, so that's the channel written.
            void WriteClip(_Inout_ XmlOut& x, _In_ Clip const& clip, _In_ int64_t tick, _In_ int64_t length, _In_ int8_t channel)
            {
                auto const& fromEvents = LanesFromEvents(clip);

                if (m_counted.insert(clip.Id).second)
                {
                    m_result.SkippedMessages += fromEvents.Skipped;
                    m_result.SkippedNoteAttributes += static_cast<size_t>(std::count_if(clip.Notes.begin(), clip.Notes.end(), [&](Note const& note)
                    {
                        return note.Tick < clip.Length && note.AttributeType != 0;
                    }));
                    m_result.SkippedLanes += Unwritable(clip.Lanes);
                }

                Attributes attributes{ { "time", Beats(tick) }, { "duration", Beats(std::max<int64_t>(1, length)) }, { "playStart", Beats(0) } };

                if (clip.Loop)
                {
                    attributes.emplace_back("loopStart", Beats(0));
                    attributes.emplace_back("loopEnd", Beats(std::max<int64_t>(1, clip.Length)));
                }

                if (!clip.Name.empty())
                {
                    attributes.emplace_back("name", Escape(clip.Name));
                }

                if (clip.Color.has_value())
                {
                    attributes.emplace_back("color", HexColor(*clip.Color));
                }

                auto const lanes = clip.Lanes.size() - Unwritable(clip.Lanes) + fromEvents.Lanes.size() + fromEvents.Pressure.size() + fromEvents.BankedPrograms.size();

                x.Begin("Clip", attributes);

                if (lanes > 0)
                {
                    x.Begin("Lanes", { { "id", NextId() } });
                    WriteNotes(x, clip, channel, fromEvents.ByNote);

                    for (auto const& lane : clip.Lanes)
                    {
                        WritePoints(x, lane, channel);
                    }

                    for (auto const& lane : fromEvents.Lanes)
                    {
                        WritePoints(x, lane, channel);
                    }

                    for (auto const& lane : fromEvents.Pressure)
                    {
                        WritePressure(x, lane, channel);
                    }
                    WriteBankedPrograms(x, fromEvents, channel);

                    x.End("Lanes");
                }
                else
                {
                    WriteNotes(x, clip, channel, fromEvents.ByNote);
                }

                x.End("Clip");
            }

            void WriteNotes(_Inout_ XmlOut& x, _In_ Clip const& clip, _In_ int8_t channel, _In_ std::map<size_t, std::vector<NoteLane>> const& byNote)
            {
                x.Begin("Notes", { { "id", NextId() } });

                for (size_t index = 0; index < clip.Notes.size(); ++index)
                {
                    auto const& note = clip.Notes[index];

                    // What's past the clip's end never plays.
                    if (note.Tick >= clip.Length)
                    {
                        continue;
                    }

                    auto const noteChannel = (channel >= 0 ? channel : note.Channel) & 0x0F;
                    auto const attributes = std::format("time=\"{}\" duration=\"{}\" channel=\"{}\" key=\"{}\" vel=\"{:.6f}\" rel=\"{:.6f}\"",
                        Beats(note.Tick), Beats(std::max<int64_t>(1, note.Length)), noteChannel, note.Number & 0x7F,
                        static_cast<double>(note.Velocity) / 65535.0, static_cast<double>(note.ReleaseVelocity) / 65535.0);

                    auto const found = byNote.find(index);

                    size_t const playable = found == byNote.end() ? 0 : found->second.size();
                    auto const& stored = note.StoredCurves.Data;
                    auto const laneCount = playable + (stored ? stored->size() : 0);
                    if (!laneCount)
                    {
                        x.Line(std::format("<Note {}/>", attributes));
                        continue;
                    }

                    // A note holds one timeline: one expression goes straight in, more go in lanes.
                    auto const several = laneCount > 1;
                    x.Open(std::format("<Note {}>", attributes));

                    if (several)
                    {
                        x.Begin("Lanes", { { "id", NextId() } });
                    }

                    if (playable)
                    {
                        for (auto const& lane : found->second) { WriteNoteLane(x, lane, noteChannel, note.Number & 0x7F); }
                    }
                    if (stored)
                    {
                        for (auto const& lane : *stored)
                        {
                            Attributes attrs{ { "id", NextId() } };
                            if (!lane.Unit.empty()) { attrs.emplace_back("unit", Escape(lane.Unit)); }
                            x.Begin("Points", attrs);
                            x.Empty("Target", { { "expression", lane.Gain ? "gain" : "formant" }, { "channel", std::to_string(noteChannel) }, { "key", std::to_string(note.Number & 0x7F) } });
                            for (auto const& p : lane.Points)
                            {
                                x.Line(std::format("<RealPoint time=\"{}\" value=\"{}\" interpolation=\"{}\"/>", Beats(p.Tick), p.Value, p.Hold ? "hold" : "linear"));
                            }
                            x.End("Points");
                        }
                    }

                    if (several)
                    {
                        x.End("Lanes");
                    }

                    x.End("Note");
                }

                x.End("Notes");
            }

            // Times are from the note's start. Each value holds until the next, as the messages do.
            void WriteNoteLane(_Inout_ XmlOut& x, _In_ NoteLane const& lane, _In_ int noteChannel, _In_ int key)
            {
                auto const transpose = lane.Curve == NoteCurve::Transpose;
                auto const expression = transpose ? "transpose" : lane.Curve == NoteCurve::Timbre ? "timbre" : lane.Curve == NoteCurve::Gain ? "gain" : "pan";

                x.Begin("Points", { { "id", NextId() }, { "unit", transpose ? "semitones" : "normalized" } });
                x.Empty("Target", { { "expression", expression }, { "channel", std::to_string(noteChannel) }, { "key", std::to_string(key) } });

                for (auto const& [tick, value] : lane.Points)
                {
                    x.Line(std::format("<RealPoint time=\"{}\" value=\"{:.10f}\" interpolation=\"hold\"/>", Beats(tick), value));
                }

                x.End("Points");
            }

            void WritePressure(_Inout_ XmlOut& x, _In_ KeyLane const& lane, _In_ int8_t channel)
            {
                x.Begin("Points", { { "id", NextId() }, { "unit", "normalized" } });
                x.Empty("Target", { { "expression", "polyPressure" }, { "channel", std::to_string((channel >= 0 ? channel : lane.Channel) & 0x0F) },
                    { "key", std::to_string(lane.Key & 0x7F) } });

                for (auto const& point : lane.Points)
                {
                    x.Line(std::format("<RealPoint time=\"{}\" value=\"{:.10f}\" interpolation=\"hold\"/>", Beats(point.Tick), static_cast<double>(point.Value) / FullScale));
                }

                x.End("Points");
            }

            static char const* Expression(_In_ AutomationLane const& lane) noexcept
            {
                switch (lane.Target)
                {
                case LaneTarget::Controller: return "channelController";
                case LaneTarget::PitchBend: return "pitchBend";
                case LaneTarget::ChannelPressure: return "channelPressure";
                case LaneTarget::Program: return "programChange";
                default: return nullptr;
                }
            }

            // RPN and NRPN lanes: DAWproject has no target for them.
            static size_t Unwritable(_In_ std::vector<AutomationLane> const& lanes) noexcept
            {
                return static_cast<size_t>(std::count_if(lanes.begin(), lanes.end(), [](AutomationLane const& lane) { return Expression(lane) == nullptr; }));
            }

            // The note a per-note message is for: the latest on its channel and number that's
            // sounding then, counting from a tick before it starts, where glide puts its first bend.
            // Or else the latest that started before, whose release it changes.
            static std::optional<size_t> NoteFor(_In_ Clip const& clip, _In_ std::vector<size_t> const& candidates, _In_ int64_t tick)
            {
                auto at = std::upper_bound(candidates.begin(), candidates.end(), tick + 1, [&](int64_t when, size_t index) { return when < clip.Notes[index].Tick; });
                std::optional<size_t> before{};

                // Notes on one key rarely overlap, so a few are enough to look back through.
                for (size_t looked = 0; at != candidates.begin() && looked < 16; ++looked)
                {
                    --at;
                    auto const& note = clip.Notes[*at];

                    if (tick <= note.Tick + note.Length)
                    {
                        return *at;
                    }

                    if (!before.has_value() && note.Tick <= tick)
                    {
                        before = *at;
                    }
                }

                return before;
            }

            // A recorded clip keeps its controllers, pitch bend, pressure and program changes as
            // messages. They go out as points that hold, one lane for each thing they change. Poly
            // pressure goes out as a lane for its key, and per-note pitch bend and the per-note
            // controllers for timbre and pan as the note's own expressions. Anything else, such as
            // system exclusive or another per-note controller, has no place.
            FromEvents const& LanesFromEvents(_In_ Clip const& clip)
            {
                if (auto const found = m_fromEvents.find(clip.Id); found != m_fromEvents.end())
                {
                    return found->second;
                }

                return m_fromEvents.emplace(clip.Id, ConvertEvents(clip)).first->second;
            }

            FromEvents ConvertEvents(_In_ Clip const& clip, _In_ int8_t setupChannel = -1) const
            {
                FromEvents result{};
                std::map<uint32_t, size_t> laneFor{};
                std::map<uint32_t, size_t> pressureFor{};
                auto const addPoint = [&](LaneTarget target, uint8_t channel, uint16_t number, int64_t tick, uint32_t value)
                {
                    auto const laneKey = (static_cast<uint32_t>(target) << 16) | (static_cast<uint32_t>(channel) << 8) | number;
                    auto const [at, added] = laneFor.try_emplace(laneKey, result.Lanes.size());
                    if (added)
                    {
                        AutomationLane lane{};
                        lane.Target = target;
                        lane.Number = number;
                        lane.Channel = channel;
                        result.Lanes.push_back(std::move(lane));
                    }
                    result.Lanes[at->second].Points.push_back(LanePoint{ tick, value, true });
                };

                // The written notes on each channel and number, in time order.
                std::unordered_map<uint32_t, std::vector<size_t>> notesFor{};

                for (size_t index = 0; index < clip.Notes.size(); ++index)
                {
                    if (clip.Notes[index].Tick < clip.Length)
                    {
                        notesFor[(static_cast<uint32_t>(clip.Notes[index].Channel & 0x0F) << 7) | (clip.Notes[index].Number & 0x7F)].push_back(index);
                    }
                }

                // Each channel's per-note bend range, as the clip sets it.
                std::array<double, 16> range{};
                auto const ownRange = m_bendRanges.find(clip.Id);
                range.fill(ownRange != m_bendRanges.end() && ownRange->second > 0 ? ownRange->second : DefaultPerNoteBendRange);

                for (auto const& event : clip.Events)
                {
                    // What's past the clip's end never plays.
                    if (event.Tick < 0 || event.Tick >= clip.Length)
                    {
                        continue;
                    }

                    auto const word0 = event.Words[0];
                    auto const type = word0 >> 28;
                    auto const status = (word0 >> 20) & 0x0F;
                    auto const channel = static_cast<uint8_t>(setupChannel >= 0 ? setupChannel & 0x0F : (word0 >> 16) & 0x0F);
                    auto const key = static_cast<uint8_t>((word0 >> 8) & 0x7F);
                    auto const wide = type == 0x4 && event.WordCount >= 2;

                    if (wide && status == 0x2 && ((word0 >> 8) & 0x7F) == 0 && (word0 & 0x7F) == 7)
                    {
                        // The per-note bend range: Registered Controller bank 0, index 7, in 7.25
                        // fixed point (see NoteExpression.h). It has no place of its own.
                        if (auto const semitones = static_cast<double>(event.Words[1]) / 33554432.0; semitones > 0)
                        {
                            range[channel] = semitones;
                        }
                    }
                    else if (status == PolyPressureStatus && (type == 0x2 || wide))
                    {
                        auto const value = type == 0x2 ? ScaleUp(word0 & 0x7F, 7, 32) : event.Words[1];
                        auto const [at, added] = pressureFor.try_emplace((static_cast<uint32_t>(channel) << 7) | key, result.Pressure.size());

                        if (added)
                        {
                            result.Pressure.push_back(KeyLane{ channel, key, {} });
                        }

                        result.Pressure[at->second].Points.push_back(LanePoint{ event.Tick, value, true });
                        continue;
                    }
                    else if (wide && (status == PerNotePitchBendStatus || (status == PerNoteRegisteredStatus &&
                        ((word0 & 0xFF) == TimbreController || (word0 & 0xFF) == PanController || (word0 & 0xFF) == VolumeController))))
                    {
                        auto const candidates = notesFor.find((static_cast<uint32_t>(channel) << 7) | key);
                        auto const owner = candidates != notesFor.end() ? NoteFor(clip, candidates->second, event.Tick) : std::nullopt;

                        if (owner.has_value())
                        {
                            auto const curve = status == PerNotePitchBendStatus ? NoteCurve::Transpose : (word0 & 0xFF) == TimbreController ? NoteCurve::Timbre :
                                (word0 & 0xFF) == VolumeController ? NoteCurve::Gain : NoteCurve::Pan;
                            auto const value = curve == NoteCurve::Transpose ? BendSemitones(event.Words[1], range[channel]) : static_cast<double>(event.Words[1]) / FullScale;

                            auto& lanes = result.ByNote[*owner];
                            auto lane = std::find_if(lanes.begin(), lanes.end(), [&](NoteLane const& existing) { return existing.Curve == curve; });

                            if (lane == lanes.end())
                            {
                                lanes.push_back(NoteLane{ curve, {} });
                                lane = lanes.end() - 1;
                            }

                            lane->Points.emplace_back(event.Tick - clip.Notes[*owner].Tick, value);
                            continue;
                        }
                    }

                    std::optional<LaneTarget> target{};
                    uint16_t number{ 0 };
                    uint32_t value{ 0 };

                    if (type == 0x2)
                    {
                        auto const data1 = (word0 >> 8) & 0x7F;
                        auto const data2 = word0 & 0x7F;

                        switch (status)
                        {
                        case 0xB: target = LaneTarget::Controller; number = static_cast<uint16_t>(data1); value = ScaleUp(data2, 7, 32); break;
                        case 0xE: target = LaneTarget::PitchBend; value = ScaleUp(data1 | (data2 << 7), 14, 32); break;
                        case 0xD: target = LaneTarget::ChannelPressure; value = ScaleUp(data1, 7, 32); break;
                        case 0xC: target = LaneTarget::Program; value = ScaleUp(data1, 7, 32); break;
                        default: break;
                        }
                    }
                    else if (type == 0x4 && event.WordCount >= 2)
                    {
                        auto const word1 = event.Words[1];

                        switch (status)
                        {
                        case 0xB: target = LaneTarget::Controller; number = static_cast<uint16_t>((word0 >> 8) & 0x7F); value = word1; break;
                        case 0xE: target = LaneTarget::PitchBend; value = word1; break;
                        case 0xD: target = LaneTarget::ChannelPressure; value = word1; break;
                        case 0xC:
                            if ((word0 & 1u) != 0)
                            {
                                auto& bank = result.BankedPrograms[channel];
                                bank[1].Number = 32;
                                bank[2].Target = LaneTarget::Program;
                                for (size_t i = 0; i < bank.size(); ++i)
                                {
                                    bank[i].Channel = channel;
                                    auto const shift = i == 0 ? 8 : i == 1 ? 0 : 24;
                                    bank[i].Points.push_back({ event.Tick, ScaleUp((word1 >> shift) & 0x7F, 7, 32), true });
                                }
                                continue;
                            }
                            target = LaneTarget::Program;
                            value = ScaleUp((word1 >> 24) & 0x7F, 7, 32);
                            break;
                        default: break;
                        }
                    }

                    if (!target.has_value())
                    {
                        ++result.Skipped;
                        continue;
                    }

                    addPoint(*target, channel, number, event.Tick, value);
                }

                return result;
            }

            void WriteBankedPrograms(_Inout_ XmlOut& x, _In_ FromEvents const& events, _In_ int8_t channel)
            {
                for (auto const& entry : events.BankedPrograms)
                {
                    x.Begin("Lanes", { { "id", NextId() } });
                    for (auto const& lane : entry.second) { WritePoints(x, lane, channel); }
                    x.End("Lanes");
                }
            }

            void WritePoints(_Inout_ XmlOut& x, _In_ AutomationLane const& lane, _In_ int8_t channel,
                _In_opt_ std::vector<LanePoint> const* setup = nullptr)
            {
                auto const expression = Expression(lane);

                if (expression == nullptr)
                {
                    return;
                }

                x.Begin("Points", { { "id", NextId() }, { "unit", "normalized" } });

                Attributes target{ { "expression", expression }, { "channel", std::to_string((channel >= 0 ? channel : lane.Channel) & 0x0F) } };

                if (lane.Target == LaneTarget::Controller)
                {
                    target.emplace_back("controller", std::to_string(lane.Number & 0x7F));
                }

                x.Empty("Target", target);

                // Ten places, so 32-bit values come back exactly.
                auto const write = [&](LanePoint const& point)
                {
                    x.Line(std::format("<RealPoint time=\"{}\" value=\"{:.10f}\" interpolation=\"{}\"/>",
                        Beats(point.Tick), static_cast<double>(point.Value) / FullScale, point.Hold ? "hold" : "linear"));
                };
                if (setup) { for (auto const& point : *setup) { write(point); } }
                for (auto const& point : lane.Points) { write(point); }

                x.End("Points");
            }

            void WriteScene(_Inout_ XmlOut& x, _In_ Scene const& scene, _In_ size_t index)
            {
                Attributes attributes{ { "id", NextId() } };

                if (!scene.Name.empty())
                {
                    attributes.emplace_back("name", Escape(scene.Name));
                }

                x.Begin("Scene", attributes);
                x.Begin("Lanes", { { "timeUnit", "beats" }, { "id", NextId() } });

                ForEachTrack(m_sequence, [&](Track const& track, size_t)
                {
                    if (track.IsFolder || index >= track.Slots.size() || track.Slots[index].empty())
                    {
                        return true;
                    }

                    if (auto const found = FindClip(m_sequence, track.Slots[index]); found != nullptr)
                    {
                        auto const& clip = Playable(*found);
                        x.Begin("ClipSlot", { { "track", m_trackIds[track.Id] }, { "hasStop", "true" }, { "id", NextId() } });
                        WriteClip(x, clip, 0, clip.Length, track.Destination.Channel);
                        x.End("ClipSlot");
                    }

                    return true;
                });

                x.End("Lanes");
                x.End("Scene");
            }

            Sequence const& m_sequence;
            DawProjectText const& m_text;
            DawProjectExport& m_result;
            uint64_t m_nextId{ 0 };
            std::unordered_map<std::wstring, std::string> m_trackIds{};
            std::set<std::wstring> m_counted{};
            std::unordered_map<std::wstring, Clip> m_rendered{};
            std::unordered_map<std::wstring, FromEvents> m_fromEvents{};

            // The per-note bend range of a pattern's slides, by clip id.
            std::unordered_map<std::wstring, double> m_bendRanges{};
        };
    }

    _Use_decl_annotations_
    ImportedDawProject ImportDawProject(std::span<uint8_t const> file)
    {
        try
        {
            midiapp::ZipReader zip{};

            if (auto const opened = zip.Open(file, MaximumZipEntries); opened != midiapp::ZipStatus::Read)
            {
                return ImportedDawProject{ FromZipStatus(opened) };
            }

            return ImportFromZip(zip);
        }
        catch (std::bad_alloc const&)
        {
            return ImportedDawProject{ DawProjectStatus::TooLarge };
        }
        catch (...)
        {
            return ImportedDawProject{ DawProjectStatus::Damaged };
        }
    }

    _Use_decl_annotations_
    ImportedDawProject ImportDawProjectFile(std::filesystem::path const& path)
    {
        try
        {
            midiapp::ZipReader zip{};

            if (auto const opened = zip.OpenFile(path, MaximumZipEntries); opened != midiapp::ZipStatus::Read)
            {
                return ImportedDawProject{ FromZipStatus(opened) };
            }

            return ImportFromZip(zip);
        }
        catch (std::bad_alloc const&)
        {
            return ImportedDawProject{ DawProjectStatus::TooLarge };
        }
        catch (...)
        {
            return ImportedDawProject{ DawProjectStatus::Damaged };
        }
    }

    _Use_decl_annotations_
    DawProjectExport ExportDawProject(Sequence const& sequence, DawProjectText const& text)
    {
        DawProjectExport result{};

        try
        {
            Exporter exporter{ sequence, text, result };

            std::vector<midiapp::ZipEntry> entries{};
            entries.push_back(midiapp::ZipEntry{ L"project.xml", exporter.Project() });
            entries.push_back(midiapp::ZipEntry{ L"metadata.xml", exporter.Metadata() });

            result.Bytes = midiapp::BuildZip(entries, midiapp::ZipCompression::Deflate);
            result.Succeeded = !result.Bytes.empty();
        }
        catch (...)
        {
            result = DawProjectExport{};
        }

        return result;
    }
}
