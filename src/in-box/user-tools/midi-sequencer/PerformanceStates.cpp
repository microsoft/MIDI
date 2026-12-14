// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "PerformanceStates.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// windows.h renames GetObject, which Windows.Data.Json uses.
#undef GetObject

#include <algorithm>
#include <cmath>
#include <format>
#include <set>

namespace midisequencer
{
    namespace
    {
        namespace json = winrt::Windows::Data::Json;

        constexpr wchar_t KeyId[] = L"id";
        constexpr wchar_t KeyName[] = L"name";
        constexpr wchar_t KeyLiveTranspose[] = L"liveTranspose";
        constexpr wchar_t KeyTranspose[] = L"transpose";
        constexpr wchar_t KeyIntensity[] = L"intensity";
        constexpr wchar_t KeyVariation[] = L"variation";
        constexpr wchar_t KeyTracks[] = L"tracks";
        constexpr wchar_t KeyTrack[] = L"track";
        constexpr wchar_t KeyMute[] = L"mute";
        constexpr wchar_t KeySolo[] = L"solo";
        constexpr wchar_t KeyFollowsIntensity[] = L"followsIntensity";
        constexpr wchar_t KeyEffects[] = L"effects";
        constexpr wchar_t KeyControllers[] = L"controllers";
        constexpr wchar_t KeyNumber[] = L"number";
        constexpr wchar_t KeyValue[] = L"value";

        // A state's tracks are at most as many as a sequence can have, and its unknown members
        // at most this much text.
        constexpr size_t MaximumStateTracks = 4096;
        constexpr size_t MaximumUnknownText = 16384;
        constexpr size_t MaximumIdLength = 128;

        // Live transpose amounts reach any note from any other.
        constexpr int32_t MaximumTransposeAmount = 127;

        bool IsControllerMessage(_In_ ClipEvent const& message, _In_ uint8_t controller) noexcept
        {
            auto const word0 = message.Words[0];
            auto const type = word0 >> 28;

            return (type == 0x2 || (type == 0x4 && message.WordCount >= 2)) && ((word0 >> 20) & 0x0F) == 0xB && ((word0 >> 8) & 0x7F) == controller;
        }

        bool IsStateController(_In_ uint8_t controller) noexcept
        {
            return std::find(PerformanceStateControllers.begin(), PerformanceStateControllers.end(), controller) != PerformanceStateControllers.end();
        }

        bool PlaysLaneFor(_In_ Track const& track, _In_ uint8_t controller) noexcept
        {
            return std::any_of(track.Lanes.begin(), track.Lanes.end(), [controller](AutomationLane const& lane)
            {
                return lane.Target == LaneTarget::Controller && lane.Number == controller && !lane.Points.empty();
            });
        }

        void CaptureTracks(_In_ std::vector<Track> const& tracks, _Inout_ std::vector<TrackState>& out)
        {
            for (auto const& track : tracks)
            {
                if (out.size() >= MaximumStateTracks)
                {
                    return;
                }

                TrackState kept{};
                kept.TrackId = track.Id;
                kept.Muted = track.Muted;
                kept.Soloed = track.Soloed;

                if (!track.IsFolder)
                {
                    kept.Transpose = track.Transpose;
                    kept.FollowsIntensity = track.FollowsIntensity;
                    kept.Effects = track.Effects;

                    for (auto const controller : PerformanceStateControllers)
                    {
                        if (auto const value = StartupControllerValue(track, controller); value.has_value())
                        {
                            kept.Controllers.push_back(StateController{ controller, *value });
                        }
                    }
                }

                out.push_back(std::move(kept));

                if (track.IsFolder)
                {
                    CaptureTracks(track.Children, out);
                }
            }
        }

        bool ApplyToTracks(
            _Inout_ std::vector<Track>& tracks,
            _In_ PerformanceState const& state,
            _Inout_ std::vector<StateSend>& sends)
        {
            auto changed = false;

            for (auto& track : tracks)
            {
                auto const kept = std::find_if(state.Tracks.begin(), state.Tracks.end(), [&track](TrackState const& candidate) { return candidate.TrackId == track.Id; });

                if (kept != state.Tracks.end())
                {
                    auto const set = [&changed](bool& value, bool wanted)
                    {
                        if (value != wanted)
                        {
                            value = wanted;
                            changed = true;
                        }
                    };

                    set(track.Muted, kept->Muted);
                    set(track.Soloed, kept->Soloed);

                    if (!track.IsFolder)
                    {
                        set(track.Transpose, kept->Transpose);
                        set(track.FollowsIntensity, kept->FollowsIntensity);
                        set(track.Effects, kept->Effects);

                        for (auto const& controller : kept->Controllers)
                        {
                            if (!IsStateController(controller.Number) || StartupControllerValue(track, controller.Number) == controller.Value)
                            {
                                continue;
                            }

                            SetStartupControllerValue(track, controller.Number, controller.Value);
                            changed = true;

                            if (!PlaysLaneFor(track, controller.Number))
                            {
                                sends.push_back(StateSend{ track.Id, controller.Number, controller.Value });
                            }
                        }
                    }
                }

                if (track.IsFolder && ApplyToTracks(track.Children, state, sends))
                {
                    changed = true;
                }
            }

            return changed;
        }

        std::wstring Quote(_In_ std::wstring_view text)
        {
            return std::wstring{ json::JsonValue::CreateStringValue(text).Stringify() };
        }

        std::optional<bool> BoolMember(_In_ json::JsonObject const& object, _In_ wchar_t const* key)
        {
            if (!object.HasKey(key))
            {
                return std::nullopt;
            }

            auto const value = object.Lookup(key);
            return value != nullptr && value.ValueType() == json::JsonValueType::Boolean ? std::optional<bool>{ value.GetBoolean() } : std::nullopt;
        }

        std::optional<double> NumberMember(_In_ json::JsonObject const& object, _In_ wchar_t const* key)
        {
            if (!object.HasKey(key))
            {
                return std::nullopt;
            }

            auto const value = object.Lookup(key);

            if (value == nullptr || value.ValueType() != json::JsonValueType::Number || !std::isfinite(value.GetNumber()))
            {
                return std::nullopt;
            }

            return value.GetNumber();
        }

        std::wstring TextMember(_In_ json::JsonObject const& object, _In_ wchar_t const* key, _In_ size_t maximum)
        {
            if (!object.HasKey(key))
            {
                return {};
            }

            auto const value = object.Lookup(key);

            if (value == nullptr || value.ValueType() != json::JsonValueType::String)
            {
                return {};
            }

            std::wstring text{ value.GetString() };
            return text.size() > maximum ? text.substr(0, maximum) : text;
        }

        int32_t Whole(_In_ std::optional<double> number, _In_ int32_t fallback, _In_ int32_t low, _In_ int32_t high) noexcept
        {
            return number.has_value() ? static_cast<int32_t>(std::clamp(std::round(*number), static_cast<double>(low), static_cast<double>(high))) : fallback;
        }

        // The members this version doesn't know, as "key": value text, sorted so it's written the
        // same way each time. Dropped when there's more than the cap.
        std::wstring UnknownText(_In_ json::JsonObject const& object, _In_ std::initializer_list<std::wstring_view> known)
        {
            std::vector<std::pair<std::wstring, std::wstring>> pairs{};

            for (auto const& pair : object)
            {
                std::wstring_view const key{ pair.Key() };

                if (std::find(known.begin(), known.end(), key) == known.end())
                {
                    pairs.emplace_back(Quote(key), std::wstring{ pair.Value().Stringify() });
                }
            }

            std::sort(pairs.begin(), pairs.end());

            std::wstring text{};

            for (auto const& [key, value] : pairs)
            {
                text += text.empty() ? L"" : L", ";
                text += key;
                text += L": ";
                text += value;
            }

            return text.size() > MaximumUnknownText ? std::wstring{} : text;
        }

        // Only text that parses as an object's members is written back, so a bad value can't
        // break the file.
        bool UnknownIsSafe(_In_ std::wstring const& text)
        {
            if (text.empty() || text.size() > MaximumUnknownText)
            {
                return false;
            }

            json::JsonObject parsed{ nullptr };
            return json::JsonObject::TryParse(L"{" + text + L"}", parsed);
        }

        void AppendTrack(_Inout_ std::wstring& out, _In_ TrackState const& track)
        {
            out += std::format(L"{{ {}: {}, {}: {}, {}: {}, {}: {}, {}: {}",
                Quote(KeyTrack), Quote(track.TrackId),
                Quote(KeyMute), track.Muted ? L"true" : L"false",
                Quote(KeySolo), track.Soloed ? L"true" : L"false",
                Quote(KeyTranspose), track.Transpose ? L"true" : L"false",
                Quote(KeyFollowsIntensity), track.FollowsIntensity ? L"true" : L"false");

            // Written only when off, so a state from before it existed reads the same.
            if (!track.Effects)
            {
                out += L", ";
                out += Quote(KeyEffects);
                out += L": false";
            }

            if (!track.Controllers.empty())
            {
                out += L", ";
                out += Quote(KeyControllers);
                out += L": [";

                for (size_t i = 0; i < track.Controllers.size(); ++i)
                {
                    out += i == 0 ? L" " : L", ";
                    out += std::format(L"{{ {}: {}, {}: {} }}", Quote(KeyNumber), track.Controllers[i].Number, Quote(KeyValue), track.Controllers[i].Value);
                }

                out += L" ]";
            }

            if (UnknownIsSafe(track.Unknown))
            {
                out += L", ";
                out += track.Unknown;
            }

            out += L" }";
        }

        std::optional<TrackState> ReadTrack(_In_ json::IJsonValue const& value, _Inout_ size_t& skipped)
        {
            if (value == nullptr || value.ValueType() != json::JsonValueType::Object)
            {
                return std::nullopt;
            }

            auto const object = value.GetObject();

            TrackState track{};
            track.TrackId = TextMember(object, KeyTrack, MaximumIdLength);

            if (track.TrackId.empty())
            {
                return std::nullopt;
            }

            track.Muted = BoolMember(object, KeyMute).value_or(false);
            track.Soloed = BoolMember(object, KeySolo).value_or(false);
            track.Transpose = BoolMember(object, KeyTranspose).value_or(false);
            track.FollowsIntensity = BoolMember(object, KeyFollowsIntensity).value_or(true);
            track.Effects = BoolMember(object, KeyEffects).value_or(true);

            if (object.HasKey(KeyControllers))
            {
                auto const list = object.Lookup(KeyControllers);

                if (list != nullptr && list.ValueType() == json::JsonValueType::Array)
                {
                    for (auto const& entry : list.GetArray())
                    {
                        if (entry == nullptr || entry.ValueType() != json::JsonValueType::Object)
                        {
                            ++skipped;
                            continue;
                        }

                        auto const fields = entry.GetObject();
                        auto const number = NumberMember(fields, KeyNumber);
                        auto const level = NumberMember(fields, KeyValue);

                        if (!number.has_value() || !level.has_value() || *number < 0 || *number > 127 || *level < 0 || *level > 4294967295.0 ||
                            !IsStateController(static_cast<uint8_t>(*number)))
                        {
                            ++skipped;
                            continue;
                        }

                        auto const controller = static_cast<uint8_t>(*number);

                        // One value for each controller.
                        if (std::any_of(track.Controllers.begin(), track.Controllers.end(), [controller](StateController const& kept) { return kept.Number == controller; }))
                        {
                            ++skipped;
                            continue;
                        }

                        track.Controllers.push_back(StateController{ controller, static_cast<uint32_t>(std::llround(*level)) });
                    }
                }
                else
                {
                    ++skipped;
                }
            }

            track.Unknown = UnknownText(object, { KeyTrack, KeyMute, KeySolo, KeyTranspose, KeyFollowsIntensity, KeyEffects, KeyControllers });
            return track;
        }
    }

    _Use_decl_annotations_
    std::optional<uint32_t> StartupControllerValue(Track const& track, uint8_t controller) noexcept
    {
        for (auto const& message : track.Startup)
        {
            if (!IsControllerMessage(message, controller))
            {
                continue;
            }

            if ((message.Words[0] >> 28) == 0x2)
            {
                return ScaleUp(message.Words[0] & 0x7F, 7, 32);
            }

            return message.Words[1];
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    void SetStartupControllerValue(Track& track, uint8_t controller, uint32_t value)
    {
        auto const make = [controller, value](uint8_t channel)
        {
            ClipEvent message{};
            message.Words[0] = 0x40000000u | (0xBu << 20) | (static_cast<uint32_t>(channel & 0x0F) << 16) | (static_cast<uint32_t>(controller & 0x7F) << 8);
            message.Words[1] = value;
            message.WordCount = 2;
            return message;
        };

        for (auto& message : track.Startup)
        {
            if (IsControllerMessage(message, controller))
            {
                message = make(static_cast<uint8_t>((message.Words[0] >> 16) & 0x0F));
                return;
            }
        }

        track.Startup.push_back(make(static_cast<uint8_t>(std::max<int8_t>(0, track.Destination.Channel))));
    }

    _Use_decl_annotations_
    PerformanceState CapturePerformanceState(Sequence const& sequence, int32_t transposeAmount, std::wstring const& id, std::wstring const& name)
    {
        PerformanceState state{};
        state.Id = id;
        state.Name = name.size() > MaximumPerformanceStateName ? name.substr(0, MaximumPerformanceStateName) : name;
        state.LiveTranspose = sequence.LiveTranspose;
        state.TransposeAmount = std::clamp(transposeAmount, -MaximumTransposeAmount, MaximumTransposeAmount);
        state.Intensity = sequence.Intensity;
        state.Variation = sequence.Variation;
        CaptureTracks(sequence.Tracks, state.Tracks);
        return state;
    }

    _Use_decl_annotations_
    bool ApplyPerformanceStateTracks(std::vector<Track>& tracks, PerformanceState const& state, std::vector<StateSend>& sends)
    {
        return ApplyToTracks(tracks, state, sends);
    }

    _Use_decl_annotations_
    PerformanceState const* FindPerformanceState(Sequence const& sequence, std::wstring_view id) noexcept
    {
        if (id.empty())
        {
            return nullptr;
        }

        auto const found = std::find_if(sequence.States.begin(), sequence.States.end(), [id](PerformanceState const& state) { return state.Id == id; });
        return found != sequence.States.end() ? &*found : nullptr;
    }

    _Use_decl_annotations_
    PerformanceState const* SceneRecallsState(Sequence const& sequence, int32_t scene) noexcept
    {
        if (scene < 0 || static_cast<size_t>(scene) >= sequence.Scenes.size())
        {
            return nullptr;
        }

        return FindPerformanceState(sequence, sequence.Scenes[static_cast<size_t>(scene)].State);
    }

    _Use_decl_annotations_
    void NormalizePerformanceStates(Sequence& sequence)
    {
        std::set<std::wstring> ids{};
        std::vector<PerformanceState> kept{};

        for (auto& state : sequence.States)
        {
            if (kept.size() >= MaximumPerformanceStates || state.Id.empty() || state.Id.size() > MaximumIdLength || !ids.insert(state.Id).second)
            {
                continue;
            }

            if (state.Name.size() > MaximumPerformanceStateName)
            {
                state.Name.resize(MaximumPerformanceStateName);
            }

            state.TransposeAmount = std::clamp(state.TransposeAmount, -MaximumTransposeAmount, MaximumTransposeAmount);
            state.Intensity = static_cast<uint8_t>(std::clamp<int32_t>(state.Intensity, MinimumIntensity, MaximumIntensity));
            state.Variation = static_cast<uint8_t>(std::clamp<int32_t>(state.Variation, MinimumVariation, MaximumVariation));

            if (state.Tracks.size() > MaximumStateTracks)
            {
                state.Tracks.resize(MaximumStateTracks);
            }

            kept.push_back(std::move(state));
        }

        sequence.States = std::move(kept);

        for (auto& scene : sequence.Scenes)
        {
            if (!scene.State.empty() && !ids.contains(scene.State))
            {
                scene.State.clear();
            }
        }
    }

    _Use_decl_annotations_
    std::wstring PerformanceStatesToJsonText(std::vector<PerformanceState> const& states)
    {
        std::wstring out{ L"[" };

        for (size_t i = 0; i < states.size(); ++i)
        {
            auto const& state = states[i];

            out += i == 0 ? L"\n    { " : L",\n    { ";
            out += std::format(L"{}: {}, {}: {}, {}: {}, {}: {}, {}: {}, {}: {}, {}: [",
                Quote(KeyId), Quote(state.Id),
                Quote(KeyName), Quote(state.Name),
                Quote(KeyLiveTranspose), state.LiveTranspose ? L"true" : L"false",
                Quote(KeyTranspose), state.TransposeAmount,
                Quote(KeyIntensity), state.Intensity,
                Quote(KeyVariation), state.Variation,
                Quote(KeyTracks));

            for (size_t t = 0; t < state.Tracks.size(); ++t)
            {
                out += t == 0 ? L"\n      " : L",\n      ";
                AppendTrack(out, state.Tracks[t]);
            }

            out += state.Tracks.empty() ? L"]" : L"\n    ]";

            if (UnknownIsSafe(state.Unknown))
            {
                out += L", ";
                out += state.Unknown;
            }

            out += L" }";
        }

        out += states.empty() ? L"]" : L"\n  ]";
        return out;
    }

    _Use_decl_annotations_
    std::vector<PerformanceState> ReadPerformanceStatesJson(json::JsonArray const& array, size_t& skipped)
    {
        std::vector<PerformanceState> states{};

        if (array == nullptr)
        {
            return states;
        }

        for (auto const& value : array)
        {
            if (states.size() >= MaximumPerformanceStates || value == nullptr || value.ValueType() != json::JsonValueType::Object)
            {
                ++skipped;
                continue;
            }

            auto const object = value.GetObject();

            PerformanceState state{};
            state.Id = TextMember(object, KeyId, MaximumIdLength);
            state.Name = TextMember(object, KeyName, MaximumPerformanceStateName);

            if (state.Id.empty())
            {
                ++skipped;
                continue;
            }

            state.LiveTranspose = BoolMember(object, KeyLiveTranspose).value_or(true);
            state.TransposeAmount = Whole(NumberMember(object, KeyTranspose), 0, -MaximumTransposeAmount, MaximumTransposeAmount);
            state.Intensity = static_cast<uint8_t>(Whole(NumberMember(object, KeyIntensity), DefaultIntensity, MinimumIntensity, MaximumIntensity));
            state.Variation = static_cast<uint8_t>(Whole(NumberMember(object, KeyVariation), DefaultVariation, MinimumVariation, MaximumVariation));

            if (object.HasKey(KeyTracks))
            {
                auto const tracks = object.Lookup(KeyTracks);

                if (tracks != nullptr && tracks.ValueType() == json::JsonValueType::Array)
                {
                    for (auto const& entry : tracks.GetArray())
                    {
                        auto track = state.Tracks.size() < MaximumStateTracks ? ReadTrack(entry, skipped) : std::nullopt;

                        if (!track.has_value() || std::any_of(state.Tracks.begin(), state.Tracks.end(), [&track](TrackState const& kept) { return kept.TrackId == track->TrackId; }))
                        {
                            ++skipped;
                            continue;
                        }

                        state.Tracks.push_back(std::move(*track));
                    }
                }
                else
                {
                    ++skipped;
                }
            }

            state.Unknown = UnknownText(object, { KeyId, KeyName, KeyLiveTranspose, KeyTranspose, KeyIntensity, KeyVariation, KeyTracks });

            // A second state with the same id is left out.
            if (std::any_of(states.begin(), states.end(), [&state](PerformanceState const& kept) { return kept.Id == state.Id; }))
            {
                ++skipped;
                continue;
            }

            states.push_back(std::move(state));
        }

        return states;
    }

    _Use_decl_annotations_
    bool StateRecallDue(PendingStateRecall const& pending, int64_t unwrappedPosition, int64_t lead) noexcept
    {
        return unwrappedPosition + std::max<int64_t>(0, lead) >= pending.AtUnwrapped;
    }

    _Use_decl_annotations_
    SceneStateWatcher::Step SceneStateWatcher::Watch(Sequence const& sequence, SceneThenView const& view)
    {
        Step step{};

        if (!m_seen)
        {
            m_seen = true;
            m_launches = view.Launches;
        }
        else if (view.Launches != m_launches)
        {
            m_launches = view.Launches;

            // The Then planned for this launch already put its state in.
            auto const planned = m_planned && view.ByThen && view.Scene == m_plannedScene;

            if (m_planned && !planned)
            {
                step.CancelThen = true;
            }

            m_planned = false;

            if (!planned)
            {
                if (auto const state = SceneRecallsState(sequence, view.Scene); state != nullptr)
                {
                    SceneStateRecall recall{};
                    recall.StateId = state->Id;

                    if (view.Started)
                    {
                        recall.AtUnwrapped = view.StartsAt;
                    }

                    step.Recalls.push_back(std::move(recall));
                }
            }
        }

        // A Then counting toward a scene with a state: put in ahead of time.
        auto const next = view.Counting && view.NextScene >= 0 ? SceneRecallsState(sequence, view.NextScene) : nullptr;

        if (next == nullptr)
        {
            if (m_planned)
            {
                step.CancelThen = true;
                m_planned = false;
            }

            return step;
        }

        if (m_planned && m_plannedScene == view.NextScene && m_plannedAt == view.NextAt && m_plannedState == next->Id)
        {
            return step;
        }

        if (m_planned)
        {
            step.CancelThen = true;
        }

        m_planned = true;
        m_plannedScene = view.NextScene;
        m_plannedAt = view.NextAt;
        m_plannedState = next->Id;

        SceneStateRecall recall{};
        recall.StateId = next->Id;
        recall.AtUnwrapped = view.NextAt;
        recall.ForThen = true;
        step.Recalls.push_back(std::move(recall));
        return step;
    }

    void SceneStateWatcher::Reset() noexcept
    {
        m_seen = false;
        m_launches = 0;
        m_planned = false;
        m_plannedScene = -1;
        m_plannedAt = 0;
        m_plannedState.clear();
    }
}
