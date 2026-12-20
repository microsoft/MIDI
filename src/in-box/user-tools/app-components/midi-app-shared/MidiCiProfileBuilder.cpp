// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>
#undef GetObject

#include <algorithm>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "MidiAppJson.h"
#include "MidiAppUtf8.h"
#include "MidiCiProfileBuilder.h"

namespace json = ::winrt::Windows::Data::Json;

namespace midiapp::ci::builder
{
    namespace
    {
        constexpr wchar_t KeyTitle[] = L"title";
        constexpr wchar_t KeyCtrlType[] = L"ctrlType";
        constexpr wchar_t KeyChannel[] = L"channel";
        constexpr wchar_t KeyCtrlIndex[] = L"ctrlIndex";
        constexpr wchar_t KeyDefault[] = L"default";
        constexpr wchar_t KeyTransmit[] = L"transmit";
        constexpr wchar_t KeyRecognize[] = L"recognize";

        constexpr wchar_t TypeCc[] = L"cc";
        constexpr wchar_t TypeRpn[] = L"rpn";
        constexpr wchar_t TypeNrpn[] = L"nrpn";
        constexpr wchar_t TypePerNoteRegistered[] = L"pnrc";
        constexpr wchar_t TypePerNoteAssignable[] = L"pnac";

        constexpr wchar_t UseAbsolute[] = L"absolute";
        constexpr wchar_t UseNone[] = L"none";

        // M2-113 Appendix A.
        constexpr uint8_t StandardNumbers[]{
            1, 2, 4, 5, 7, 8, 10, 11, 12, 13,
            64, 65, 66, 67, 68, 69,
            70, 71, 72, 73, 74, 75, 76, 77, 78,
            84,
            91, 92, 93, 94, 95 };

        constexpr uint8_t ProtocolNumbers[]{
            0, 6, 32, 38, 88,
            96, 97, 98, 99, 100, 101,
            120, 121, 122, 123, 124, 125, 126, 127 };

        constexpr uint8_t DoNotSetNumbers[]{
            0, 6, 7, 10, 32, 38, 39, 42,
            70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
            84, 88, 91, 92, 93, 94, 95, 96, 97,
            120, 121, 122, 123, 124, 125, 126, 127 };

        constexpr uint8_t ResetToZero[]{
            1, 2, 4, 5, 12, 13,
            33, 34, 36, 37, 44, 45,
            64, 65, 66, 67, 68, 69 };

        constexpr uint8_t ResetToCenter[]{ 8, 40 };
        constexpr uint8_t ResetToTop[]{ 11, 43, 98, 99, 100, 101 };

        // Numbers with a name of their own (the CiBuilderCcName keys).
        constexpr uint8_t NamedNumbers[]{
            0, 1, 2, 4, 5, 6, 7, 8, 10, 11, 12, 13,
            64, 65, 66, 67, 68, 69,
            70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
            84, 88, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101,
            120, 121, 122, 123, 124, 125, 126, 127 };

        constexpr bool Contains(_In_ std::span<uint8_t const> numbers, _In_ uint8_t number) noexcept
        {
            return std::find(numbers.begin(), numbers.end(), number) != numbers.end();
        }

        constexpr std::array<CcInfo, 128> MakeCatalog() noexcept
        {
            std::array<CcInfo, 128> catalog{};

            for (uint8_t number = 0; number < 128; number++)
            {
                auto& info = catalog[number];
                info.Number = number;

                if (Contains(StandardNumbers, number))
                {
                    info.Role = CcRole::Standard;
                }
                else if (Contains(ProtocolNumbers, number))
                {
                    info.Role = CcRole::Protocol;
                }
                else if (number >= 32 && number < 64 && Contains(StandardNumbers, static_cast<uint8_t>(number - 32)))
                {
                    info.Role = CcRole::Fine;
                }
                else
                {
                    info.Role = CcRole::Free;
                }

                if (Contains(DoNotSetNumbers, number))
                {
                    info.Reset = CcReset::DoNotSet;
                }
                else if (Contains(ResetToZero, number))
                {
                    info.Reset = CcReset::Value;
                    info.ResetValue = 0;
                }
                else if (Contains(ResetToCenter, number))
                {
                    info.Reset = CcReset::Value;
                    info.ResetValue = 64;
                }
                else if (Contains(ResetToTop, number))
                {
                    info.Reset = CcReset::Value;
                    info.ResetValue = 127;
                }
                else
                {
                    info.Reset = CcReset::DeviceSpecific;
                }
            }

            return catalog;
        }

        constexpr std::array<CcInfo, 128> Catalog = MakeCatalog();

        bool IsNamed(_In_ uint8_t number) noexcept
        {
            return Contains(NamedNumbers, number);
        }

        // 1 to 8 for a general purpose controller, otherwise 0.
        int GeneralPurposeNumber(_In_ uint8_t number) noexcept
        {
            if (number >= 16 && number <= 19) return number - 15;
            if (number >= 80 && number <= 83) return number - 75;
            return 0;
        }

        std::wstring ReadText(_In_ TextSource const& text, _In_ std::wstring_view key)
        {
            return text ? text(key) : std::wstring{ key };
        }

        std::wstring NameOf(_In_ uint8_t number, _In_ TextSource const& text)
        {
            if (IsNamed(number))
            {
                return ReadText(text, L"CiBuilderCcName" + std::to_wstring(number));
            }

            if (auto const purpose = GeneralPurposeNumber(number); purpose != 0)
            {
                return FillText(ReadText(text, L"CiBuilderCcGeneralPurpose"), std::to_wstring(purpose));
            }

            return {};
        }

        bool SameDirectionRows(_In_ ControlRow const& row, _In_ Direction way) noexcept
        {
            return row.Way == way && row.Source != RowSource::Captured;
        }

        bool IsCc(_In_ Controller const& controller) noexcept
        {
            return controller.Kind == ControllerKind::ControlChange;
        }

        CcRole RoleOf(_In_ Controller const& controller) noexcept
        {
            return CcCatalog(controller.Index).Role;
        }

        void Report(
            _Inout_ std::vector<Problem>& problems,
            _In_ ProblemKind kind,
            _In_ Direction way,
            _In_ uint32_t rowId,
            _In_ uint32_t otherRowId,
            _In_ Controller const& number)
        {
            auto const already = std::any_of(problems.begin(), problems.end(), [&](Problem const& existing)
            {
                return existing.Kind == kind && existing.Way == way && existing.Number == number &&
                    ((existing.RowId == rowId && existing.OtherRowId == otherRowId) ||
                     (existing.RowId == otherRowId && existing.OtherRowId == rowId));
            });

            if (!already)
            {
                problems.push_back(Problem{ kind, way, rowId, otherRowId, number });
            }
        }

        // The rows each direction uses, checked on their own.
        void CheckRow(_In_ ControlRow const& row, _Inout_ std::vector<Problem>& problems)
        {
            if (row.Standard && row.Answer == Response::NotAvailable)
            {
                return;
            }

            auto const& outer = row.Outer;
            auto const& inner = row.Inner;

            if (row.Standard && !IsCc(outer))
            {
                Report(problems, ProblemKind::StandardNotControlChange, row.Way, row.Id, 0, outer);
                return;
            }

            auto const bothCc = IsCc(outer) && IsCc(inner);
            auto const bothParameters = IsParameter(outer.Kind) && IsParameter(inner.Kind);
            auto const bothPerNote = IsPerNote(outer.Kind) && IsPerNote(inner.Kind);

            if (!bothCc && !bothParameters && !bothPerNote)
            {
                Report(problems, ProblemKind::MixedKinds, row.Way, row.Id, 0, outer);
                return;
            }

            if (bothPerNote && outer != inner)
            {
                Report(problems, ProblemKind::PerNoteChanged, row.Way, row.Id, 0, outer);
                return;
            }

            if (!bothCc)
            {
                return;
            }

            for (auto const& side : { outer, inner })
            {
                if (RoleOf(side) == CcRole::Protocol)
                {
                    Report(problems, ProblemKind::ProtocolNumber, row.Way, row.Id, 0, side);
                    return;
                }

                if (RoleOf(side) == CcRole::Fine)
                {
                    Report(problems, ProblemKind::FineNumber, row.Way, row.Id, 0, side);
                    return;
                }
            }

            if (row.Way == Direction::ToInstrument && !row.Standard && RoleOf(inner) == CcRole::Standard)
            {
                Report(problems, ProblemKind::StandardNumberTaken, row.Way, row.Id, 0, inner);
            }
        }

        // Where each app number goes on the way to the instrument. -1 is held back.
        struct ToRoutes
        {
            std::array<int16_t, 128> Destination{};
            std::array<uint32_t, 128> RowOf{};
            std::array<bool, 128> Listed{};
        };

        ToRoutes RouteTo(_In_ Draft const& draft)
        {
            ToRoutes routes{};
            routes.RowOf.fill(0);
            routes.Listed.fill(false);

            constexpr int16_t Unset = -2;
            routes.Destination.fill(Unset);

            for (auto const& row : draft.Rows)
            {
                if (!SameDirectionRows(row, Direction::ToInstrument) || !IsCc(row.Inner))
                {
                    continue;
                }

                auto const number = row.Inner.Index;

                // the first row for a number wins; the check reports the second
                if (routes.Listed[number])
                {
                    continue;
                }

                routes.Listed[number] = true;
                routes.RowOf[number] = row.Id;

                if (row.Standard && row.Answer == Response::NotAvailable)
                {
                    routes.Destination[number] = -1;
                }
                else if (IsCc(row.Outer))
                {
                    routes.Destination[number] = row.Outer.Index;
                }
            }

            // the low half of a standard function follows it
            for (uint8_t number = 32; number < 64; number++)
            {
                if (Catalog[number].Role != CcRole::Fine || routes.Listed[number])
                {
                    continue;
                }

                auto const coarse = static_cast<uint8_t>(number - 32);
                auto const target = routes.Destination[coarse];

                if (target == -1)
                {
                    routes.Destination[number] = -1;
                }
                else if (target == Unset || target == coarse)
                {
                    routes.Destination[number] = number;
                }
                else if (target < 32)
                {
                    routes.Destination[number] = static_cast<int16_t>(target + 32);
                }
                else
                {
                    routes.Destination[number] = -1;
                }
            }

            for (uint8_t number = 0; number < 128; number++)
            {
                if (routes.Destination[number] == Unset)
                {
                    routes.Destination[number] = number;
                }
            }

            // a free number that another control now lands on is held back, so only that
            // control reaches it
            for (uint8_t number = 0; number < 128; number++)
            {
                if (routes.Listed[number] || Catalog[number].Role != CcRole::Free || routes.Destination[number] != number)
                {
                    continue;
                }

                for (uint8_t other = 0; other < 128; other++)
                {
                    if (other != number && routes.Destination[other] == number)
                    {
                        routes.Destination[number] = -1;
                        break;
                    }
                }
            }

            return routes;
        }

        void CheckSharedTo(_In_ Draft const& draft, _Inout_ std::vector<Problem>& problems)
        {
            auto const routes = RouteTo(draft);

            for (uint8_t target = 0; target < 128; target++)
            {
                uint32_t firstRow{ 0 };
                int16_t firstNumber{ -1 };

                for (uint8_t number = 0; number < 128; number++)
                {
                    if (routes.Destination[number] != target)
                    {
                        continue;
                    }

                    if (firstNumber < 0)
                    {
                        firstNumber = number;
                        firstRow = routes.RowOf[number];
                        continue;
                    }

                    // name the row that moved a number here, when there is one
                    auto rowId = routes.RowOf[number];
                    auto otherRowId = firstRow;
                    if (rowId == 0)
                    {
                        std::swap(rowId, otherRowId);
                    }

                    Report(problems, ProblemKind::SharedInput, Direction::ToInstrument, rowId, otherRowId, ControlChange(target));
                }
            }
        }

        void CheckPairs(_In_ Draft const& draft, _In_ Direction way, _Inout_ std::vector<Problem>& problems)
        {
            for (size_t i = 0; i < draft.Rows.size(); i++)
            {
                auto const& first = draft.Rows[i];
                if (!SameDirectionRows(first, way) || (first.Standard && first.Answer == Response::NotAvailable))
                {
                    continue;
                }

                for (size_t j = i + 1; j < draft.Rows.size(); j++)
                {
                    auto const& second = draft.Rows[j];
                    if (!SameDirectionRows(second, way) || (second.Standard && second.Answer == Response::NotAvailable))
                    {
                        continue;
                    }

                    // the side the message arrives on: the instrument's going to apps, the
                    // app's going to the instrument
                    auto const& firstStart = way == Direction::FromInstrument ? first.Outer : first.Inner;
                    auto const& secondStart = way == Direction::FromInstrument ? second.Outer : second.Inner;
                    auto const& firstEnd = way == Direction::FromInstrument ? first.Inner : first.Outer;
                    auto const& secondEnd = way == Direction::FromInstrument ? second.Inner : second.Outer;

                    if (firstStart == secondStart)
                    {
                        if (!(first.Standard || second.Standard) || !IsCc(firstStart) || RoleOf(firstStart) != CcRole::Standard)
                        {
                            Report(problems, ProblemKind::DuplicateInput, way, second.Id, first.Id, secondStart);
                        }
                    }
                    else if (firstEnd == secondEnd && (way == Direction::FromInstrument || !IsCc(firstEnd)))
                    {
                        Report(problems, ProblemKind::SharedInput, way, second.Id, first.Id, secondEnd);
                    }
                }
            }
        }

        size_t CountParameterSteps(_In_ Draft const& draft, _In_ Direction way) noexcept
        {
            return static_cast<size_t>(std::count_if(draft.Rows.begin(), draft.Rows.end(), [way](ControlRow const& row)
            {
                return SameDirectionRows(row, way) && IsParameter(row.Outer.Kind) && IsParameter(row.Inner.Kind) && row.Outer != row.Inner;
            }));
        }

        std::wstring_view TypeName(_In_ ControllerKind kind) noexcept
        {
            switch (kind)
            {
            case ControllerKind::Registered: return TypeRpn;
            case ControllerKind::Assignable: return TypeNrpn;
            case ControllerKind::PerNoteRegistered: return TypePerNoteRegistered;
            case ControllerKind::PerNoteAssignable: return TypePerNoteAssignable;
            default: return TypeCc;
            }
        }

        std::optional<ControllerKind> KindOf(_In_ std::wstring_view name) noexcept
        {
            if (name == TypeCc) return ControllerKind::ControlChange;
            if (name == TypeRpn) return ControllerKind::Registered;
            if (name == TypeNrpn) return ControllerKind::Assignable;
            if (name == TypePerNoteRegistered) return ControllerKind::PerNoteRegistered;
            if (name == TypePerNoteAssignable) return ControllerKind::PerNoteAssignable;
            return std::nullopt;
        }

        std::wstring ClipTitle(_In_ std::wstring title)
        {
            if (title.size() > MaximumTitleLength)
            {
                title.resize(MaximumTitleLength);

                // don't leave half of a surrogate pair
                if (!title.empty() && IS_HIGH_SURROGATE(title.back()))
                {
                    title.pop_back();
                }
            }

            return title;
        }

        std::wstring TitleOf(_In_ ControlRow const& row, _In_ TextSource const& text)
        {
            if (!row.Title.empty())
            {
                return ClipTitle(row.Title);
            }

            if (IsCc(row.Inner))
            {
                auto const number = row.Inner.Index;
                auto const coarse = static_cast<uint8_t>(number - 32);
                auto const named = IsNamed(number) || GeneralPurposeNumber(number) != 0 ||
                    (number >= 32 && number < 64 && (IsNamed(coarse) || GeneralPurposeNumber(coarse) != 0));

                if (named)
                {
                    return ClipTitle(CcName(number, text));
                }
            }

            return ClipTitle(ControllerLabel(row.Inner, text));
        }

        json::JsonObject MakeEntry(
            _In_ ControlRow const& row,
            _In_ uint16_t channelNumber,
            _In_ bool transmit,
            _In_ TextSource const& text)
        {
            json::JsonObject entry{};
            entry.SetNamedValue(KeyTitle, json::JsonValue::CreateStringValue(TitleOf(row, text)));
            entry.SetNamedValue(KeyCtrlType, json::JsonValue::CreateStringValue(TypeName(row.Inner.Kind)));
            entry.SetNamedValue(KeyChannel, json::JsonValue::CreateNumberValue(channelNumber));

            json::JsonArray index{};
            if (IsParameter(row.Inner.Kind))
            {
                index.Append(json::JsonValue::CreateNumberValue(row.Inner.Bank));
            }

            index.Append(json::JsonValue::CreateNumberValue(row.Inner.Index));
            entry.SetNamedValue(KeyCtrlIndex, index);

            if (!transmit && IsCc(row.Inner))
            {
                auto const& info = Catalog[row.Inner.Index];
                if (info.Reset == CcReset::Value)
                {
                    entry.SetNamedValue(KeyDefault, json::JsonValue::CreateNumberValue(WidenValue(info.ResetValue, 7, 32)));
                }
            }

            entry.SetNamedValue(KeyTransmit, json::JsonValue::CreateStringValue(transmit ? UseAbsolute : UseNone));
            entry.SetNamedValue(KeyRecognize, json::JsonValue::CreateStringValue(transmit ? UseNone : UseAbsolute));

            return entry;
        }

        bool IsProfileOnChannel(_In_ CiProfile const& profile, _In_ uint8_t channel) noexcept
        {
            return profile.Target == CiProfileTarget::Channel &&
                profile.Channel == channel &&
                std::equal(DefaultControlChangeMappingId.begin(), DefaultControlChangeMappingId.end(), profile.Id.begin());
        }

        CiResource* FindListResource(_In_ CiDocument& document) noexcept
        {
            for (auto& resource : document.Resources)
            {
                if (resource.Name == ControllerListResource && resource.ResourceId.empty())
                {
                    return &resource;
                }
            }

            return nullptr;
        }

        CiResource const* FindListResource(_In_ CiDocument const& document) noexcept
        {
            return FindListResource(const_cast<CiDocument&>(document));
        }

        json::JsonArray ReadList(_In_ CiResource const* resource)
        {
            if (resource == nullptr)
            {
                return json::JsonArray{};
            }

            json::JsonValue value{ nullptr };
            if (!TryParseJsonValue(Utf8ToWide(resource->Json), value) || value.ValueType() != json::JsonValueType::Array)
            {
                return json::JsonArray{};
            }

            return value.GetArray();
        }

        std::optional<uint32_t> ReadNumber(_In_ json::JsonObject const& object, _In_ wchar_t const* key)
        {
            auto const value = object.TryLookup(key);
            if (!value || value.ValueType() != json::JsonValueType::Number)
            {
                return std::nullopt;
            }

            auto const number = value.GetNumber();
            if (!(number >= 0.0 && number <= 4294967295.0) || number != static_cast<double>(static_cast<uint32_t>(number)))
            {
                return std::nullopt;
            }

            return static_cast<uint32_t>(number);
        }

        std::wstring ReadString(_In_ json::JsonObject const& object, _In_ wchar_t const* key, _In_ std::wstring_view fallback)
        {
            auto const value = object.TryLookup(key);
            if (!value || value.ValueType() != json::JsonValueType::String)
            {
                return std::wstring{ fallback };
            }

            return std::wstring{ value.GetString() };
        }

        std::optional<Controller> ReadController(_In_ json::JsonObject const& entry)
        {
            auto const kind = KindOf(ReadString(entry, KeyCtrlType, L""));
            if (!kind)
            {
                return std::nullopt;
            }

            auto const value = entry.TryLookup(KeyCtrlIndex);
            if (!value || value.ValueType() != json::JsonValueType::Array)
            {
                return std::nullopt;
            }

            std::vector<uint32_t> numbers{};
            for (auto const& item : value.GetArray())
            {
                if (item == nullptr || item.ValueType() != json::JsonValueType::Number)
                {
                    return std::nullopt;
                }

                auto const number = item.GetNumber();
                if (!(number >= 0.0 && number <= 255.0) || number != static_cast<double>(static_cast<uint32_t>(number)))
                {
                    return std::nullopt;
                }

                numbers.push_back(static_cast<uint32_t>(number));
                if (numbers.size() > 2)
                {
                    return std::nullopt;
                }
            }

            Controller controller{};
            controller.Kind = *kind;

            if (IsParameter(*kind))
            {
                if (numbers.size() != 2) return std::nullopt;
                controller.Bank = static_cast<uint8_t>(numbers[0]);
                controller.Index = static_cast<uint8_t>(numbers[1]);
            }
            else if (*kind == ControllerKind::ControlChange)
            {
                // [MSB, LSB] describes a 14-bit pair; the Builder keeps the MSB
                if (numbers.empty()) return std::nullopt;
                controller.Index = static_cast<uint8_t>(numbers[0]);
            }
            else
            {
                if (numbers.size() != 1) return std::nullopt;
                controller.Index = static_cast<uint8_t>(numbers[0]);
            }

            if (!IsValidController(controller))
            {
                return std::nullopt;
            }

            return controller;
        }

        // The instrument's number for a control apps receive, from the routes in place.
        Controller InstrumentSideOfFrom(_In_ Controller const& inner, _In_opt_ DirectionPlan const* plan) noexcept
        {
            if (plan == nullptr)
            {
                return inner;
            }

            if (IsCc(inner))
            {
                for (uint8_t number = 0; number < 128; number++)
                {
                    if (plan->ControlMap[number] == inner.Index)
                    {
                        return ControlChange(number);
                    }
                }

                return inner;
            }

            for (auto const& step : plan->Parameters)
            {
                if (step.To == inner)
                {
                    return step.From;
                }
            }

            return inner;
        }

        Controller InstrumentSideOfTo(_In_ Controller const& inner, _In_opt_ DirectionPlan const* plan) noexcept
        {
            if (plan == nullptr)
            {
                return inner;
            }

            if (IsCc(inner))
            {
                auto const target = plan->ControlMap[inner.Index];
                return target >= 0 && target < 128 ? ControlChange(static_cast<uint8_t>(target)) : inner;
            }

            for (auto const& step : plan->Parameters)
            {
                if (step.From == inner)
                {
                    return step.To;
                }
            }

            return inner;
        }

        Claim Lower(_In_ Claim first, _In_ Claim second) noexcept
        {
            return static_cast<uint8_t>(first) < static_cast<uint8_t>(second) ? first : second;
        }

        uint32_t MakeMidi1ControlChange(_In_ uint8_t group, _In_ uint8_t channel, _In_ uint8_t number, _In_ uint8_t value) noexcept
        {
            return 0x20000000u |
                (static_cast<uint32_t>(group & 0x0F) << 24) |
                (0xBu << 20) |
                (static_cast<uint32_t>(channel & 0x0F) << 16) |
                (static_cast<uint32_t>(number & 0x7F) << 8) |
                static_cast<uint32_t>(value & 0x7F);
        }
    }

    _Use_decl_annotations_
    CcInfo const& CcCatalog(uint8_t number) noexcept
    {
        return Catalog[number & 0x7F];
    }

    std::span<uint8_t const> StandardCcs() noexcept
    {
        return std::span<uint8_t const>{ StandardNumbers };
    }

    _Use_decl_annotations_
    std::wstring CcName(uint8_t number, TextSource const& text)
    {
        number &= 0x7F;

        if (auto name = NameOf(number, text); !name.empty())
        {
            return name;
        }

        if (number >= 32 && number < 64)
        {
            if (auto coarse = NameOf(static_cast<uint8_t>(number - 32), text); !coarse.empty())
            {
                return FillText(ReadText(text, L"CiBuilderCcFine"), coarse);
            }
        }

        return ReadText(text, L"CiBuilderCcUndefined");
    }

    _Use_decl_annotations_
    uint32_t WidenValue(uint32_t value, uint8_t fromBits, uint8_t toBits) noexcept
    {
        if (fromBits == 0 || fromBits >= toBits || toBits > 32)
        {
            return value;
        }

        auto const shift = static_cast<uint8_t>(toBits - fromBits);
        auto widened = static_cast<uint32_t>(static_cast<uint64_t>(value) << shift);
        auto const center = 1u << (fromBits - 1);

        if (value <= center)
        {
            return widened;
        }

        auto const repeatBits = static_cast<uint8_t>(fromBits - 1);
        if (repeatBits == 0)
        {
            return widened;
        }

        auto repeat = value & ((1u << repeatBits) - 1);

        if (shift > repeatBits)
        {
            repeat <<= shift - repeatBits;
        }
        else
        {
            repeat >>= repeatBits - shift;
        }

        while (repeat != 0)
        {
            widened |= repeat;
            repeat >>= repeatBits;
        }

        return widened;
    }

    _Use_decl_annotations_
    bool IsParameter(ControllerKind kind) noexcept
    {
        return kind == ControllerKind::Registered || kind == ControllerKind::Assignable;
    }

    _Use_decl_annotations_
    bool IsPerNote(ControllerKind kind) noexcept
    {
        return kind == ControllerKind::PerNoteRegistered || kind == ControllerKind::PerNoteAssignable;
    }

    _Use_decl_annotations_
    bool IsValidController(Controller const& controller) noexcept
    {
        switch (controller.Kind)
        {
        case ControllerKind::ControlChange:
            return controller.Bank == 0 && controller.Index < 128;
        case ControllerKind::Registered:
        case ControllerKind::Assignable:
            return controller.Bank < 128 && controller.Index < 128;
        case ControllerKind::PerNoteRegistered:
        case ControllerKind::PerNoteAssignable:
            return controller.Bank == 0;
        default:
            return false;
        }
    }

    _Use_decl_annotations_
    std::wstring FillText(std::wstring_view format, std::wstring_view first, std::wstring_view second)
    {
        std::wstring result{ format };

        auto const replace = [&result](std::wstring_view marker, std::wstring_view value)
        {
            for (auto at = result.find(marker); at != std::wstring::npos; at = result.find(marker, at + value.size()))
            {
                result.replace(at, marker.size(), value);
            }
        };

        replace(L"{0}", first);
        replace(L"{1}", second);

        return result;
    }

    _Use_decl_annotations_
    std::wstring ControllerLabel(Controller const& controller, TextSource const& text)
    {
        auto const index = std::to_wstring(controller.Index);
        auto const bank = std::to_wstring(controller.Bank);

        switch (controller.Kind)
        {
        case ControllerKind::Registered:
            return FillText(ReadText(text, L"CiBuilderLabelRpn"), bank, index);
        case ControllerKind::Assignable:
            return FillText(ReadText(text, L"CiBuilderLabelNrpn"), bank, index);
        case ControllerKind::PerNoteRegistered:
            return FillText(ReadText(text, L"CiBuilderLabelPerNoteRegistered"), index);
        case ControllerKind::PerNoteAssignable:
            return FillText(ReadText(text, L"CiBuilderLabelPerNoteAssignable"), index);
        default:
            return FillText(ReadText(text, L"CiBuilderLabelCc"), index);
        }
    }

    _Use_decl_annotations_
    Draft NewDraft(std::wstring_view instrumentName, uint8_t group, uint8_t channel)
    {
        Draft draft{};
        draft.InstrumentName = instrumentName;
        draft.Group = static_cast<uint8_t>(group & 0x0F);
        draft.Channel = static_cast<uint8_t>(channel & 0x0F);

        for (auto const number : StandardNumbers)
        {
            ControlRow row{};
            row.Id = draft.NextId++;
            row.Way = Direction::ToInstrument;
            row.Standard = true;
            row.Outer = ControlChange(number);
            row.Inner = ControlChange(number);
            draft.Rows.push_back(std::move(row));
        }

        return draft;
    }

    _Use_decl_annotations_
    ControlRow* FindRow(Draft& draft, uint32_t id) noexcept
    {
        for (auto& row : draft.Rows)
        {
            if (row.Id == id)
            {
                return &row;
            }
        }

        return nullptr;
    }

    _Use_decl_annotations_
    ControlRow const* FindRow(Draft const& draft, uint32_t id) noexcept
    {
        return FindRow(const_cast<Draft&>(draft), id);
    }

    _Use_decl_annotations_
    ControlRow* AddRow(Draft& draft, Direction way, Controller const& controller)
    {
        if (draft.Rows.size() >= MaximumRows || !IsValidController(controller))
        {
            return nullptr;
        }

        ControlRow row{};
        row.Id = draft.NextId++;
        row.Way = way;
        row.Outer = controller;
        row.Inner = controller;

        draft.Rows.push_back(std::move(row));
        return &draft.Rows.back();
    }

    _Use_decl_annotations_
    bool RemoveRow(Draft& draft, uint32_t id) noexcept
    {
        auto const found = std::find_if(draft.Rows.begin(), draft.Rows.end(), [id](ControlRow const& row)
        {
            return row.Id == id;
        });

        if (found == draft.Rows.end() || found->Standard)
        {
            return false;
        }

        draft.Rows.erase(found);
        return true;
    }

    _Use_decl_annotations_
    void Observe(ObservedValues& seen, uint32_t value, uint8_t bits) noexcept
    {
        if (!seen.Any || seen.Bits != bits)
        {
            seen.Any = true;
            seen.Bits = bits;
            seen.Last = value;
            seen.Lowest = value;
            seen.Highest = value;
            return;
        }

        seen.Last = value;
        seen.Lowest = (std::min)(seen.Lowest, value);
        seen.Highest = (std::max)(seen.Highest, value);
    }

    _Use_decl_annotations_
    std::wstring RowTitle(ControlRow const& row, TextSource const& text)
    {
        return TitleOf(row, text);
    }

    bool DirectionPlan::HasControlMap() const noexcept
    {
        return std::any_of(ControlMap.begin(), ControlMap.end(), [](int16_t target) { return target >= 0; });
    }

    bool DirectionPlan::HasKeepOut() const noexcept
    {
        return std::any_of(KeepOut.begin(), KeepOut.end(), [](bool held) { return held; });
    }

    _Use_decl_annotations_
    CheckResult Check(Draft const& draft, bool canPauseClaim)
    {
        CheckResult result{};

        std::array<bool, 128> standardSeen{};

        for (auto const& row : draft.Rows)
        {
            if (row.Source == RowSource::Captured)
            {
                result.Captured++;
                continue;
            }

            result.Controls++;

            if (row.Standard)
            {
                standardSeen[row.Inner.Index & 0x7F] = true;

                switch (row.Answer)
                {
                case Response::Confirmed: result.StandardConfirmed++; break;
                case Response::NotAvailable: result.StandardNotAvailable++; break;
                default: result.StandardNotChecked++; break;
                }

                if (row.Answer != Response::NotAvailable && row.Outer != row.Inner)
                {
                    result.StandardMoved++;
                }
            }

            CheckRow(row, result.Problems);
        }

        for (auto const number : StandardNumbers)
        {
            if (!standardSeen[number])
            {
                result.StandardNotChecked++;
            }
        }

        CheckPairs(draft, Direction::FromInstrument, result.Problems);
        CheckPairs(draft, Direction::ToInstrument, result.Problems);

        if (std::none_of(result.Problems.begin(), result.Problems.end(), [](Problem const& problem)
            {
                return problem.Way == Direction::ToInstrument;
            }))
        {
            CheckSharedTo(draft, result.Problems);
        }

        for (auto const way : { Direction::FromInstrument, Direction::ToInstrument })
        {
            if (CountParameterSteps(draft, way) > MaximumParameterSteps)
            {
                Report(result.Problems, ProblemKind::TooManyParameters, way, 0, 0, Controller{});
            }
        }

        auto const to = PlanDirection(draft, Direction::ToInstrument);
        for (uint8_t number = 0; number < 128; number++)
        {
            if (to.KeepOut[number])
            {
                result.HeldBack.push_back(number);
            }
        }

        if (!result.Problems.empty() || result.StandardNotChecked > 0)
        {
            result.Allowed = Claim::None;
        }
        else if (draft.OtherProgramsDiffer && !canPauseClaim)
        {
            result.Allowed = Claim::None;
            result.ProgramBlocksClaim = true;
        }
        else if (result.StandardNotAvailable > 0)
        {
            result.Allowed = Claim::Partial;
        }
        else
        {
            result.Allowed = Claim::Full;
        }

        result.Effective = Lower(draft.Wanted, result.Allowed);
        return result;
    }

    _Use_decl_annotations_
    DirectionPlan PlanDirection(Draft const& draft, Direction way)
    {
        DirectionPlan plan{};

        if (way == Direction::ToInstrument)
        {
            auto const routes = RouteTo(draft);
            for (uint8_t number = 0; number < 128; number++)
            {
                auto const target = routes.Destination[number];
                if (target < 0)
                {
                    plan.KeepOut[number] = true;
                }
                else if (target != number)
                {
                    plan.ControlMap[number] = target;
                }
            }
        }

        for (auto const& row : draft.Rows)
        {
            if (!SameDirectionRows(row, way) || row.Outer == row.Inner)
            {
                continue;
            }

            if (way == Direction::FromInstrument && IsCc(row.Outer) && IsCc(row.Inner) && plan.ControlMap[row.Outer.Index] < 0)
            {
                plan.ControlMap[row.Outer.Index] = row.Inner.Index;
            }

            if (IsParameter(row.Outer.Kind) && IsParameter(row.Inner.Kind))
            {
                ParameterStep step{};
                step.From = way == Direction::FromInstrument ? row.Outer : row.Inner;
                step.To = way == Direction::FromInstrument ? row.Inner : row.Outer;

                auto const already = std::any_of(plan.Parameters.begin(), plan.Parameters.end(), [&step](ParameterStep const& existing)
                {
                    return existing.From == step.From;
                });

                if (!already)
                {
                    plan.Parameters.push_back(step);
                }
            }
        }

        return plan;
    }

    _Use_decl_annotations_
    std::optional<CiProfile> FindProfile(CiDocument const& document, uint8_t channel) noexcept
    {
        for (auto const& profile : document.Profiles)
        {
            if (IsProfileOnChannel(profile, channel))
            {
                return profile;
            }
        }

        return std::nullopt;
    }

    _Use_decl_annotations_
    CiDocument ToCiDocument(
        Draft const& draft,
        CheckResult const& check,
        CiDocument const& existing,
        std::wstring_view profileName,
        TextSource const& text)
    {
        auto document = existing;

        document.Profiles.erase(
            std::remove_if(document.Profiles.begin(), document.Profiles.end(), [&draft](CiProfile const& profile)
            {
                return IsProfileOnChannel(profile, draft.Channel);
            }),
            document.Profiles.end());

        if (check.Effective != Claim::None)
        {
            CiProfile profile{};
            std::copy(DefaultControlChangeMappingId.begin(), DefaultControlChangeMappingId.end(), profile.Id.begin());
            profile.Id[4] = check.Effective == Claim::Full ? LevelFull : LevelPartial;
            if (!profileName.empty())
            {
                profile.Name = ClipTitle(std::wstring{ profileName });
            }

            profile.Target = CiProfileTarget::Channel;
            profile.Channel = draft.Channel;
            profile.ChannelCount = 1;
            profile.Enabled = true;
            document.Profiles.push_back(std::move(profile));
        }

        // M2-117 counts channels from 1. The Builder describes one group, so its channels are
        // 1 to 16.
        auto const channelNumber = static_cast<uint16_t>(draft.Channel + 1);

        json::JsonArray list{};
        for (auto const& item : ReadList(FindListResource(existing)))
        {
            auto const keep = item == nullptr || item.ValueType() != json::JsonValueType::Object ||
                ReadNumber(item.GetObject(), KeyChannel) != std::optional<uint32_t>{ channelNumber };

            if (keep)
            {
                list.Append(item);
            }
        }

        for (auto const& row : draft.Rows)
        {
            if (row.Source == RowSource::Captured)
            {
                continue;
            }

            if (row.Way == Direction::FromInstrument)
            {
                list.Append(MakeEntry(row, channelNumber, true, text));
            }
            else if (!row.Standard || row.Answer == Response::Confirmed)
            {
                list.Append(MakeEntry(row, channelNumber, false, text));
            }
        }

        auto* resource = FindListResource(document);
        if (list.Size() == 0)
        {
            if (resource != nullptr)
            {
                document.Resources.erase(document.Resources.begin() + (resource - document.Resources.data()));
            }
        }
        else
        {
            if (resource == nullptr)
            {
                CiResource added{};
                added.Name = ControllerListResource;
                document.Resources.push_back(std::move(added));
                resource = &document.Resources.back();
            }

            resource->Json = WideToUtf8(list.Stringify());
        }

        return document;
    }

    _Use_decl_annotations_
    std::wstring ControllerListForChannel(CiDocument const& document, uint8_t channel)
    {
        json::JsonArray list{};
        for (auto const& item : ReadList(FindListResource(document)))
        {
            if (item != nullptr && item.ValueType() == json::JsonValueType::Object &&
                ReadNumber(item.GetObject(), KeyChannel) == channel + 1u)
            {
                list.Append(item);
            }
        }

        return list.Size() == 0 ? std::wstring{} : std::wstring{ list.Stringify() };
    }

    _Use_decl_annotations_
    std::optional<ApplyPlan> MakeApplyPlan(
        Draft const& draft,
        CiDocument const& existing,
        bool canPauseClaim,
        std::wstring_view profileName,
        TextSource const& text)
    {
        auto const check = Check(draft, canPauseClaim);
        if (!check.CanApply())
        {
            return std::nullopt;
        }

        ApplyPlan plan{};
        plan.Group = draft.Group;
        plan.Channel = draft.Channel;
        plan.InstrumentName = draft.InstrumentName;
        plan.FromInstrument = PlanDirection(draft, Direction::FromInstrument);
        plan.ToInstrument = PlanDirection(draft, Direction::ToInstrument);
        plan.Effective = check.Effective;
        plan.Level = check.Effective == Claim::Full ? LevelFull : LevelPartial;
        plan.PauseOnOtherPrograms = check.Effective != Claim::None && draft.OtherProgramsDiffer && canPauseClaim;
        plan.CheckedProgram = draft.CheckedProgram;
        plan.Document = ToCiDocument(draft, check, existing, profileName, text);

        return plan;
    }

    _Use_decl_annotations_
    Draft FromCiDocument(
        CiDocument const& document,
        std::wstring_view instrumentName,
        uint8_t group,
        uint8_t channel,
        DirectionPlan const* fromInstrument,
        DirectionPlan const* toInstrument)
    {
        auto draft = NewDraft(instrumentName, group, channel);
        auto const channelNumber = static_cast<uint32_t>(draft.Channel + 1);
        auto const profile = FindProfile(document, draft.Channel);

        bool anyRecognized{ false };

        for (auto const& item : ReadList(FindListResource(document)))
        {
            if (item == nullptr || item.ValueType() != json::JsonValueType::Object)
            {
                continue;
            }

            auto const entry = item.GetObject();
            if (ReadNumber(entry, KeyChannel) != std::optional<uint32_t>{ channelNumber })
            {
                continue;
            }

            auto const controller = ReadController(entry);
            if (!controller || draft.Rows.size() >= MaximumRows)
            {
                continue;
            }

            auto const title = ClipTitle(ReadString(entry, KeyTitle, L""));
            auto const transmit = ReadString(entry, KeyTransmit, UseAbsolute) != UseNone;
            auto const recognize = ReadString(entry, KeyRecognize, UseAbsolute) != UseNone;

            if (transmit)
            {
                if (auto* row = AddRow(draft, Direction::FromInstrument, *controller))
                {
                    row->Title = title;
                    row->Outer = InstrumentSideOfFrom(*controller, fromInstrument);
                }
            }

            if (!recognize)
            {
                continue;
            }

            anyRecognized = true;

            auto standard = std::find_if(draft.Rows.begin(), draft.Rows.end(), [&controller](ControlRow const& row)
            {
                return row.Standard && row.Inner == *controller;
            });

            ControlRow* row{};
            if (standard != draft.Rows.end())
            {
                row = &*standard;
                row->Answer = Response::Confirmed;
            }
            else
            {
                row = AddRow(draft, Direction::ToInstrument, *controller);
            }

            if (row != nullptr)
            {
                row->Title = title;
                row->Outer = InstrumentSideOfTo(*controller, toInstrument);
            }
        }

        for (auto& row : draft.Rows)
        {
            if (!row.Standard || row.Answer != Response::NotChecked)
            {
                continue;
            }

            row.Outer = InstrumentSideOfTo(row.Inner, toInstrument);

            if (toInstrument != nullptr && toInstrument->KeepOut[row.Inner.Index & 0x7F])
            {
                row.Answer = Response::NotAvailable;
            }
            else if (profile && profile->Id[4] == LevelPartial && anyRecognized)
            {
                row.Answer = Response::NotAvailable;
            }
            else if (profile && profile->Id[4] != LevelPartial)
            {
                row.Answer = Response::Confirmed;
            }
        }

        if (!profile)
        {
            draft.Wanted = anyRecognized ? Claim::None : Claim::Full;
        }
        else
        {
            draft.Wanted = profile->Id[4] == LevelPartial ? Claim::Partial : Claim::Full;
        }

        return draft;
    }

    _Use_decl_annotations_
    void LearnMatcher::Arm(uint8_t group, uint8_t channel) noexcept
    {
        m_group = static_cast<uint8_t>(group & 0x0F);
        m_channel = static_cast<uint8_t>(channel & 0x0F);
        m_selections.fill(Selection{});
    }

    _Use_decl_annotations_
    LearnResult LearnMatcher::FromMidi1ControlChange(uint8_t group, uint8_t channel, uint8_t number, uint8_t value) noexcept
    {
        LearnResult result{};
        result.Group = group;
        result.Channel = channel;

        auto& selection = m_selections[static_cast<size_t>(group) * 16 + channel];

        auto const selected = [&selection](Controller& controller) noexcept
        {
            auto const bank = selection.AssignableSelected ? selection.AssignableBank : selection.RegisteredBank;
            auto const index = selection.AssignableSelected ? selection.AssignableIndex : selection.RegisteredIndex;

            // 127, 127 is the null parameter: nothing is selected
            if (!selection.Any || bank < 0 || index < 0 || (bank == 127 && index == 127))
            {
                return false;
            }

            controller.Kind = selection.AssignableSelected ? ControllerKind::Assignable : ControllerKind::Registered;
            controller.Bank = static_cast<uint8_t>(bank);
            controller.Index = static_cast<uint8_t>(index);
            return true;
        };

        switch (number)
        {
        case 101:
            selection.RegisteredBank = value;
            selection.AssignableSelected = false;
            selection.Any = true;
            return result;
        case 100:
            selection.RegisteredIndex = value;
            selection.AssignableSelected = false;
            selection.Any = true;
            return result;
        case 99:
            selection.AssignableBank = value;
            selection.AssignableSelected = true;
            selection.Any = true;
            return result;
        case 98:
            selection.AssignableIndex = value;
            selection.AssignableSelected = true;
            selection.Any = true;
            return result;
        case 6:
            if (selected(result.Number))
            {
                selection.DataMsb = value;
                result.Outcome = LearnOutcome::Control;
                result.Value = static_cast<uint32_t>(value) << 7;
                result.Bits = 14;
            }
            return result;
        case 38:
            if (selected(result.Number))
            {
                result.Outcome = LearnOutcome::Control;
                result.Value = (static_cast<uint32_t>(selection.DataMsb) << 7) | value;
                result.Bits = 14;
            }
            return result;
        default:
            break;
        }

        if (Catalog[number].Role == CcRole::Protocol)
        {
            return result;
        }

        result.Outcome = LearnOutcome::Control;
        result.Number = ControlChange(number);
        result.Value = value;
        result.Bits = 7;
        return result;
    }

    _Use_decl_annotations_
    LearnResult LearnMatcher::Feed(std::span<uint32_t const> words) noexcept
    {
        LearnResult result{};

        if (words.empty())
        {
            return result;
        }

        auto const first = words[0];
        auto const type = static_cast<uint8_t>(first >> 28);
        auto const group = static_cast<uint8_t>((first >> 24) & 0x0F);
        auto const status = static_cast<uint8_t>((first >> 20) & 0x0F);
        auto const channel = static_cast<uint8_t>((first >> 16) & 0x0F);

        result.Group = group;
        result.Channel = channel;

        if (type == 0x2)
        {
            if (status == 0xB)
            {
                result = FromMidi1ControlChange(group, channel, static_cast<uint8_t>((first >> 8) & 0x7F), static_cast<uint8_t>(first & 0x7F));
            }
            else if (status == 0xC)
            {
                result.Outcome = LearnOutcome::ProgramChange;
            }
        }
        else if (type == 0x4 && words.size() >= 2)
        {
            auto const value = words[1];
            auto const middle = static_cast<uint8_t>((first >> 8) & 0x7F);
            auto const low = static_cast<uint8_t>(first & 0x7F);

            switch (status)
            {
            case 0x0:
            case 0x1:
                // per-note: the index is the whole low byte, and the note isn't part of the
                // control
                result.Outcome = LearnOutcome::Control;
                result.Number.Kind = status == 0x0 ? ControllerKind::PerNoteRegistered : ControllerKind::PerNoteAssignable;
                result.Number.Index = static_cast<uint8_t>(first & 0xFF);
                result.Value = value;
                result.Bits = 32;
                break;
            case 0x2:
            case 0x3:
            case 0x4:
            case 0x5:
                result.Outcome = LearnOutcome::Control;
                result.Number.Kind = (status == 0x2 || status == 0x4) ? ControllerKind::Registered : ControllerKind::Assignable;
                result.Number.Bank = middle;
                result.Number.Index = low;
                result.Value = value;
                result.Bits = 32;
                result.Relative = status >= 0x4;
                break;
            case 0xB:
                if (Catalog[middle].Role != CcRole::Protocol)
                {
                    result.Outcome = LearnOutcome::Control;
                    result.Number = ControlChange(middle);
                    result.Value = value;
                    result.Bits = 32;
                }
                break;
            case 0xC:
                result.Outcome = LearnOutcome::ProgramChange;
                break;
            default:
                break;
            }
        }

        if (result.Outcome == LearnOutcome::None)
        {
            return result;
        }

        if (result.Group != m_group || result.Channel != m_channel)
        {
            if (result.Outcome == LearnOutcome::Control)
            {
                result.Outcome = LearnOutcome::OtherChannel;
            }
            else
            {
                result.Outcome = LearnOutcome::None;
            }
        }

        return result;
    }

    _Use_decl_annotations_
    std::vector<uint32_t> TestMessage(
        Controller const& controller,
        uint8_t group,
        uint8_t channel,
        uint32_t value,
        bool midi2)
    {
        std::vector<uint32_t> words{};

        if (!IsValidController(controller) || IsPerNote(controller.Kind))
        {
            return words;
        }

        group &= 0x0F;
        channel &= 0x0F;

        if (midi2)
        {
            uint32_t opcode{ 0xB };
            uint32_t middle = controller.Index;
            uint32_t low{ 0 };

            if (controller.Kind == ControllerKind::Registered || controller.Kind == ControllerKind::Assignable)
            {
                opcode = controller.Kind == ControllerKind::Registered ? 0x2 : 0x3;
                middle = controller.Bank;
                low = controller.Index;
            }

            words.push_back(0x40000000u |
                (static_cast<uint32_t>(group) << 24) |
                (opcode << 20) |
                (static_cast<uint32_t>(channel) << 16) |
                ((middle & 0x7F) << 8) |
                (low & 0x7F));
            words.push_back(value);
            return words;
        }

        if (controller.Kind == ControllerKind::ControlChange)
        {
            words.push_back(MakeMidi1ControlChange(group, channel, controller.Index, static_cast<uint8_t>((std::min)(value, 127u))));
            return words;
        }

        auto const registered = controller.Kind == ControllerKind::Registered;
        auto const clipped = (std::min)(value, 16383u);

        words.push_back(MakeMidi1ControlChange(group, channel, registered ? 101 : 99, controller.Bank));
        words.push_back(MakeMidi1ControlChange(group, channel, registered ? 100 : 98, controller.Index));
        words.push_back(MakeMidi1ControlChange(group, channel, 6, static_cast<uint8_t>(clipped >> 7)));
        words.push_back(MakeMidi1ControlChange(group, channel, 38, static_cast<uint8_t>(clipped & 0x7F)));

        // select the null parameter, so a stray data entry later changes nothing
        words.push_back(MakeMidi1ControlChange(group, channel, 101, 127));
        words.push_back(MakeMidi1ControlChange(group, channel, 100, 127));

        return words;
    }

    _Use_decl_annotations_
    uint32_t TestValueMaximum(Controller const& controller, bool midi2) noexcept
    {
        if (IsPerNote(controller.Kind))
        {
            return 0;
        }

        if (midi2)
        {
            return 0xFFFFFFFFu;
        }

        return controller.Kind == ControllerKind::ControlChange ? 127u : 16383u;
    }
}
