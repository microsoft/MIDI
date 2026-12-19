// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include <MidiCiMessage.h>

#include "MidiCiCatalog.h"
#include "MidiCiFieldCodec.h"
#include "MidiCiConversation.h"
#include "CiPatchbayExport.h"
#include "MidiCiPropertyBody.h"
#include "Deflate.h"
#include "MidiCiPropertyEditor.h"
#include "MidiSysEx7Assembler.h"
#include "MidiSysExIdList.h"

#include "MidiCiCoreTests.h"

using namespace WEX::Logging;
using namespace WEX::TestExecution;

namespace ci = midiapp::ci;
namespace native = WindowsMidiServicesCapabilityInquiry;

namespace
{
    constexpr uint32_t ThisApp{ 0x0A3B5C1D };
    constexpr uint32_t SoundModule{ 0x05D21E74 };

    std::filesystem::path SourceRoot()
    {
        // ...\src\in-box\Test\Apps\Midi2.MidiExplorer.unittests\MidiCiCoreTests.cpp
        return std::filesystem::path{ __FILE__ }.parent_path().parent_path().parent_path().parent_path();
    }

    std::wstring ReadUtf8(std::filesystem::path const& path)
    {
        std::ifstream file{ path, std::ios::binary };
        std::stringstream buffer{};
        buffer << file.rdbuf();
        auto text = buffer.str();

        if (text.size() >= 3 && static_cast<uint8_t>(text[0]) == 0xEF && static_cast<uint8_t>(text[1]) == 0xBB && static_cast<uint8_t>(text[2]) == 0xBF)
        {
            text.erase(0, 3);
        }

        if (text.empty())
        {
            return {};
        }

        auto const count = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(static_cast<size_t>(count), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), count);
        return wide;
    }

    std::wstring const& BuiltInText()
    {
        static std::wstring const text = ReadUtf8(SourceRoot() / L"user-tools" / L"app-components" / L"midi-app-shared" / L"MidiCiCatalog.json");
        return text;
    }

    void LogProblems(ci::MidiCapabilityInquiryCatalog const& catalog)
    {
        for (auto const& problem : catalog.Problems())
        {
            Log::Comment(WEX::Common::String().Format(L"catalog problem %d at %s line %u: %s",
                static_cast<int>(problem.Kind), problem.Path.c_str(), problem.Line, problem.Detail.c_str()));
        }
    }

    ci::MidiCapabilityInquiryCatalog LoadBuiltIn()
    {
        ci::MidiCapabilityInquiryCatalog catalog{};
        VERIFY_IS_TRUE(catalog.Load(BuiltInText(), L"MidiCiCatalog.json", true));
        LogProblems(catalog);
        return catalog;
    }

    std::vector<uint8_t> Hex(std::wstring_view text)
    {
        std::vector<uint8_t> bytes{};
        std::wistringstream stream{ std::wstring{ text } };
        std::wstring token{};

        while (stream >> token)
        {
            bytes.push_back(static_cast<uint8_t>(std::stoul(token, nullptr, 16)));
        }

        if (!bytes.empty() && bytes.front() == 0xF0) bytes.erase(bytes.begin());
        if (!bytes.empty() && bytes.back() == 0xF7) bytes.pop_back();
        return bytes;
    }

    std::vector<uint8_t> Ascii(std::string_view text)
    {
        return std::vector<uint8_t>{ text.begin(), text.end() };
    }

    void VerifyText(std::wstring const& expected, std::wstring const& actual)
    {
        if (expected != actual)
        {
            Log::Error(WEX::Common::String().Format(L"expected \"%s\", got \"%s\"", expected.c_str(), actual.c_str()));
        }

        VERIFY_IS_TRUE(expected == actual);
    }

    bool HasProblem(ci::DecodedMessage const& message, ci::DecodeProblemKind kind, std::wstring_view fieldId = {})
    {
        return std::any_of(message.Problems.begin(), message.Problems.end(), [&](auto const& p)
        {
            return p.Kind == kind && (fieldId.empty() || p.FieldId == fieldId);
        });
    }

    void VerifyNoProblems(ci::DecodedMessage const& message)
    {
        for (auto const& problem : message.Problems)
        {
            Log::Comment(WEX::Common::String().Format(L"decode problem %d on %s at %u",
                static_cast<int>(problem.Kind), problem.FieldId.c_str(), problem.Offset));
        }

        VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(message.Problems.size()));
    }

    // Values for every field of a decoded message, so it can be built again from them.
    ci::FieldValues ValuesFrom(ci::DecodedMessage const& message)
    {
        ci::FieldValues values{};

        auto valueOf = [&](ci::DecodedField const& field)
        {
            ci::FieldValue value{};

            if (field.HasNumber && field.Definition->Type != ci::FieldType::List)
            {
                value.Number = field.Number;
            }
            else
            {
                auto const bytes = message.BytesOf(field);
                value.Bytes = std::vector<uint8_t>{ bytes.begin(), bytes.end() };
            }

            return value;
        };

        for (auto const& field : message.Fields)
        {
            if (!field.Present)
            {
                continue;
            }

            if (field.Definition->Type == ci::FieldType::List)
            {
                ci::FieldValue list{};
                list.IsList = true;

                for (auto const& item : field.Items)
                {
                    list.Items.push_back(valueOf(item));
                }

                values[field.Id()] = std::move(list);
            }
            else
            {
                values[field.Id()] = valueOf(field);
            }
        }

        return values;
    }

    // Reads what the native library built and builds it again from the catalog. The two must agree
    // byte for byte.
    void VerifyReEncodes(ci::MidiCapabilityInquiryCatalog const& catalog, uint8_t const* bytes, size_t size, wchar_t const* what)
    {
        Log::Comment(what);
        VERIFY_IS_GREATER_THAN(size, static_cast<size_t>(0));

        auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ bytes, size });
        VerifyNoProblems(decoded);
        VERIFY_IS_NOT_NULL(decoded.Definition);

        ci::EncodeHeader header{};
        header.DeviceId = decoded.DeviceId;
        header.Version = decoded.Version;
        header.SourceMuid = decoded.SourceMuid;
        header.DestinationMuid = decoded.DestinationMuid;

        std::vector<uint8_t> encoded{};
        std::vector<ci::EncodeProblem> problems{};
        VERIFY_IS_TRUE(ci::EncodeCapabilityInquiryMessage(catalog, *decoded.Definition, header, ValuesFrom(decoded), encoded, problems));
        VERIFY_IS_TRUE(encoded == std::vector<uint8_t>(bytes, bytes + size));
    }

    std::vector<uint8_t> Encode(
        ci::MidiCapabilityInquiryCatalog const& catalog,
        std::wstring_view id,
        ci::FieldValues const& values,
        uint32_t source,
        uint32_t destination,
        uint8_t deviceId = ci::DeviceIdFunctionBlock,
        uint8_t version = 2)
    {
        auto const definition = catalog.FindMessage(id);
        VERIFY_IS_NOT_NULL(definition);

        ci::EncodeHeader header{};
        header.DeviceId = deviceId;
        header.Version = version;
        header.SourceMuid = source;
        header.DestinationMuid = destination;

        std::vector<uint8_t> payload{};
        std::vector<ci::EncodeProblem> problems{};
        ci::EncodeCapabilityInquiryMessage(catalog, *definition, header, values, payload, problems);
        return payload;
    }

    ci::FieldValue Number(uint64_t value)
    {
        ci::FieldValue result{};
        result.Number = value;
        return result;
    }

    ci::FieldValue Bytes(std::vector<uint8_t> value)
    {
        ci::FieldValue result{};
        result.Bytes = std::move(value);
        return result;
    }

    ci::FieldValues PropertyValues(uint8_t requestId, std::string_view header, std::string_view body = {}, uint16_t chunkCount = 1, uint16_t chunkNumber = 1)
    {
        ci::FieldValues values{};
        values[L"requestId"] = Number(requestId);
        values[L"header"] = Bytes(Ascii(header));
        values[L"chunkCount"] = Number(chunkCount);
        values[L"chunkNumber"] = Number(chunkNumber);
        values[L"body"] = Bytes(Ascii(body));
        return values;
    }

    midiapp::AssembledSysEx7 SysEx(std::vector<uint8_t> payload, uint8_t group = 0)
    {
        midiapp::AssembledSysEx7 sysEx{};
        sysEx.Group = group;
        sysEx.Payload = std::move(payload);
        sysEx.Complete = true;
        return sysEx;
    }

    void CaptureProperty(
        _In_ ci::MidiCapabilityInquiryCatalog const& catalog,
        _Inout_ ci::MidiCapabilityInquiryConversation& conversation,
        _In_ uint8_t requestId,
        _In_ std::string_view request,
        _In_ std::string_view body,
        _In_ std::string_view reply = R"({"status":200})")
    {
        std::vector<uint32_t> changed{};
        auto const timestamp = conversation.Messages().size() + 1;
        conversation.Add(ci::MessageDirection::Sent, 0, timestamp,
            SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(requestId, request), ThisApp, SoundModule)), changed);
        conversation.Add(ci::MessageDirection::Received, 0, timestamp + 1,
            SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(requestId, reply, body), SoundModule, ThisApp)), changed);
    }

    void AddWords(midiapp::MidiSystemExclusive7Assembler& assembler, std::vector<uint32_t> words, uint64_t timestamp, std::vector<midiapp::AssembledSysEx7>& finished)
    {
        assembler.Add(words, timestamp, finished);
    }

    uint8_t constexpr Mpe[5]{ 0x7E, 0x31, 0x00, 0x01, 0x01 };
    uint8_t constexpr Gm2SingleChannel[5]{ 0x7E, 0x20, 0x02, 0x01, 0x01 };
    uint8_t constexpr PianoProfile[5]{ 0x7E, 0x20, 0x00, 0x01, 0x01 };

    // A profile message the way a device would build it with the native library, for channel 1.
    std::vector<uint8_t> ProfileData(native::MessageType type, uint8_t const (&profileId)[5], std::vector<uint8_t> const& data, uint8_t target = 0)
    {
        native::ProfileMessageFields fields{};
        fields.Type = type;
        fields.DeviceId = 0x00;
        fields.SourceMuid = SoundModule;
        fields.DestinationMuid = ThisApp;
        std::copy(std::begin(profileId), std::end(profileId), fields.ProfileId);
        fields.InquiryTarget = target;
        fields.Data = data.data();
        fields.DataByteCount = static_cast<uint32_t>(data.size());

        std::vector<uint8_t> buffer(data.size() + 64);
        buffer.resize(native::BuildProfileMessage(fields, buffer.data(), buffer.size()));
        VERIFY_IS_FALSE(buffer.empty());
        return buffer;
    }

    // M2-126-UM figure 12: a velocity curve point is 16 bits, sent in three bytes as 7, 7 and 2 bits, lowest first.
    void AddCurvePoint(std::vector<uint8_t>& data, uint32_t velocity)
    {
        data.push_back(static_cast<uint8_t>(velocity & 0x7F));
        data.push_back(static_cast<uint8_t>((velocity >> 7) & 0x7F));
        data.push_back(static_cast<uint8_t>((velocity >> 14) & 0x03));
    }

    // A curve the device declares for notes 21 to 108, in the memory that holds the curve in use now.
    std::vector<uint8_t> DeclaredCurve(uint8_t pointsCode, std::vector<uint32_t> const& velocities)
    {
        std::vector<uint8_t> data{ 0x02, pointsCode, 0x00, 21, 108 };

        for (auto const velocity : velocities)
        {
            AddCurvePoint(data, velocity);
        }

        return data;
    }
}

bool MidiCiCoreTests::ClassSetup()
{
    winrt::init_apartment();
    return !BuiltInText().empty();
}

// ------------------------------------------------------------------------------------- the catalog

void MidiCiCoreTests::BuiltInCatalogLoadsCleanly()
{
    auto const catalog = LoadBuiltIn();

    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(catalog.Problems().size()));
    VERIFY_ARE_EQUAL(7u, static_cast<uint32_t>(catalog.Header().size()));
    VERIFY_ARE_EQUAL(32u, static_cast<uint32_t>(catalog.Messages().size()));
    VERIFY_IS_NOT_NULL(catalog.FindResource(L"ProgramList"));
    VERIFY_IS_NOT_NULL(catalog.FindProfile(0x31, 0x00));
}

void MidiCiCoreTests::BuiltInCatalogCoversEveryMessageTypeInTheApi()
{
    auto const catalog = LoadBuiltIn();

    // every value of Windows.Devices.Midi2.CapabilityInquiry.MidiCapabilityInquiryMessageType
    uint8_t constexpr types[]
    {
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2F,
        0x30, 0x31, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3F,
        0x40, 0x41, 0x42, 0x43, 0x44,
        0x70, 0x71, 0x72, 0x73, 0x7D, 0x7E, 0x7F,
    };

    for (auto const type : types)
    {
        auto const message = catalog.FindMessage(type);

        if (message == nullptr)
        {
            Log::Error(WEX::Common::String().Format(L"no catalog entry for 0x%02X", type));
        }

        VERIFY_IS_NOT_NULL(message);

        // a reply has to say what it answers, or it can't be paired
        for (auto const& answers : message->Answers)
        {
            VERIFY_IS_TRUE(answers == L"*" || catalog.FindMessage(answers) != nullptr);
        }
    }
}

void MidiCiCoreTests::BuiltInCatalogTitlesAllHaveResources()
{
    auto const catalog = LoadBuiltIn();
    auto const resw = ReadUtf8(SourceRoot() / L"user-tools" / L"midi-explorer" / L"Strings" / L"en-US" / L"Resources.resw");
    VERIFY_IS_FALSE(resw.empty());

    uint32_t checked{ 0 };

    auto check = [&](std::wstring const& title, std::wstring const& key)
    {
        if (title.empty())
        {
            return;
        }

        checked++;
        bool const found = !key.empty() && resw.find(L"<data name=\"" + key + L"\"") != std::wstring::npos;

        if (!found)
        {
            Log::Error(WEX::Common::String().Format(L"no resource string for \"%s\" (%s)", title.c_str(), key.c_str()));
        }
    };

    auto checkValues = [&](ci::ValueSet const* set)
    {
        if (set == nullptr) return;
        for (auto const& entry : set->Entries) check(entry.Title, entry.TitleResource);
    };

    auto checkFields = [&](std::vector<ci::FieldDefinition> const& fields)
    {
        for (auto const& field : fields)
        {
            check(field.Title, field.TitleResource);
            if (field.InlineValues) checkValues(field.InlineValues.get());
        }
    };

    checkFields(catalog.Header());

    for (auto const& message : catalog.Messages())
    {
        check(message.Title, message.TitleResource);
        checkFields(message.Fields);

        for (auto const& field : message.Fields)
        {
            checkValues(catalog.ValuesFor(field));
        }
    }

    for (auto const& resource : catalog.Resources())
    {
        check(resource.Title, resource.TitleResource);
        for (auto const& column : resource.Columns) check(column.Title, column.TitleResource);
    }

    auto checkProfileFields = [&](std::vector<ci::FieldDefinition> const& fields)
    {
        checkFields(fields);

        for (auto const& field : fields)
        {
            checkValues(catalog.ValuesFor(field));

            if (field.Item)
            {
                check(field.Item->Title, field.Item->TitleResource);
                checkValues(catalog.ValuesFor(*field.Item));
            }
        }
    };

    for (auto const& profile : catalog.Profiles())
    {
        check(profile.Title, profile.TitleResource);

        for (auto const& details : profile.Details)
        {
            check(details.Title, details.TitleResource);
            checkProfileFields(details.Fields);
        }

        checkProfileFields(profile.SpecificData);

        for (auto const& request : profile.Requests)
        {
            check(request.Title, request.TitleResource);
            check(request.Description, request.DescriptionResource);
        }
    }

    Log::Comment(WEX::Common::String().Format(L"%u titles checked", checked));
    VERIFY_IS_GREATER_THAN(checked, 100u);
}

void MidiCiCoreTests::ExtraCatalogReportsMistakesWithTheirLine()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{\n"
        L"  \"catalogFormat\": 1,\n"
        L"  \"messages\": [\n"
        L"    {\n"
        L"      \"id\": \"ContosoHello\",\n"
        L"      \"subId2\": \"0x50\",\n"
        L"      \"category\": \"management\",\n"
        L"      \"title\": \"Hello\",\n"
        L"      \"fields\": [\n"
        L"        { \"id\": \"textLength\", \"type\": \"uint14\", \"lengthOf\": \"text\" },\n"
        L"        { \"id\": \"text\", \"type\": \"text\", \"lenght\": 5 },\n"
        L"        { \"id\": \"mood\", \"type\": \"uint9\" }\n"
        L"      ]\n"
        L"    }\n"
        L"  ]\n"
        L"}\n";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    LogProblems(catalog);

    auto const& problems = catalog.Problems();

    auto const misspelled = std::find_if(problems.begin(), problems.end(), [](auto const& p) { return p.Kind == ci::CatalogProblemKind::UnknownKey; });
    VERIFY_IS_TRUE(misspelled != problems.end());
    VerifyText(L"lenght", misspelled->Detail);
    VERIFY_ARE_EQUAL(11u, misspelled->Line);

    auto const badType = std::find_if(problems.begin(), problems.end(), [](auto const& p) { return p.Kind == ci::CatalogProblemKind::UnknownType; });
    VERIFY_IS_TRUE(badType != problems.end());
    VerifyText(L"uint9", badType->Detail);

    // the rest of the file still counts
    auto const message = catalog.FindMessage(0x50);
    VERIFY_IS_NOT_NULL(message);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(message->Fields.size()));
    VERIFY_IS_FALSE(message->BuiltIn);
}

void MidiCiCoreTests::ExtraCatalogStopsAtAListInsideAListItem()
{
    auto catalog = LoadBuiltIn();

    // items inside items, far deeper than the catalog allows: only the first is read
    std::wstring item{ L"{ \"type\": \"uint7\" }" };

    for (int i = 0; i < 100; i++)
    {
        item = L"{ \"type\": \"list\", \"countFrom\": \"count\", \"item\": " + item + L" }";
    }

    std::wstring const extra =
        L"{ \"catalogFormat\": 1, \"messages\": [ { \"id\": \"ContosoNested\", \"subId2\": \"0x51\", \"category\": \"management\", \"title\": \"Nested\","
        L"  \"fields\": [ { \"id\": \"count\", \"type\": \"uint7\", \"countOf\": \"items\" }, { \"id\": \"items\", \"type\": \"list\", \"countFrom\": \"count\", \"item\": " + item + L" } ] } ] }";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    LogProblems(catalog);

    auto const& problems = catalog.Problems();

    VERIFY_ARE_EQUAL(1, static_cast<int>(std::count_if(problems.begin(), problems.end(),
        [](auto const& p) { return p.Kind == ci::CatalogProblemKind::BadValue && p.Path.ends_with(L".item.type"); })));
}

void MidiCiCoreTests::ExtraCatalogCannotReplaceBuiltInEntries()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{ \"catalogFormat\": 1, \"header\": [],"
        L"  \"messages\": [ { \"id\": \"MyDiscovery\", \"subId2\": \"0x70\", \"category\": \"management\", \"title\": \"Mine\", \"fields\": [] } ],"
        L"  \"profiles\": [ { \"bank\": \"0x31\", \"number\": 0, \"title\": \"Not MPE\" } ] }";

    catalog.Load(extra, L"sneaky.midicatalog.json", false);

    auto const duplicates = std::count_if(catalog.Problems().begin(), catalog.Problems().end(), [](auto const& p) { return p.Kind == ci::CatalogProblemKind::DuplicateOfBuiltIn; });
    VERIFY_ARE_EQUAL(3, static_cast<int>(duplicates));

    VERIFY_IS_TRUE(catalog.FindMessage(0x70)->BuiltIn);
    VerifyText(L"Discovery", catalog.FindMessage(0x70)->Id);
    VerifyText(L"MPE", catalog.FindProfile(0x31, 0x00)->Title);
    VERIFY_ARE_EQUAL(7u, static_cast<uint32_t>(catalog.Header().size()));
}

void MidiCiCoreTests::ExtraCatalogAddsAMessage()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{ \"catalogFormat\": 1, \"messages\": [ { \"id\": \"ContosoHello\", \"subId2\": \"0x50\", \"category\": \"management\", \"title\": \"Hello\","
        L"  \"fields\": [ { \"id\": \"textLength\", \"type\": \"uint14\", \"lengthOf\": \"text\" }, { \"id\": \"text\", \"type\": \"text\", \"lengthFrom\": \"textLength\" } ] } ] }";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(catalog.Problems().size()));

    auto const payload = Hex(L"7E 7F 0D 50 02 0B 42 5F 1B 1D 38 6D 51 05 00 48 65 6C 6C 6F");
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VerifyNoProblems(decoded);
    VerifyText(L"Hello", decoded.Find(L"text")->Text);
    VERIFY_ARE_EQUAL(15u, decoded.Find(L"text")->Offset);
}

void MidiCiCoreTests::ExtraCatalogAddsAListThatRunsToTheEnd()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{ \"catalogFormat\": 1, \"messages\": [ { \"id\": \"ContosoCurve\", \"subId2\": \"0x52\", \"category\": \"management\", \"title\": \"Curve\","
        L"  \"fields\": [ { \"id\": \"base\", \"type\": \"uint21\" }, { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"item\": { \"type\": \"uint21\" } } ] } ] }";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    LogProblems(catalog);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(catalog.Problems().size()));

    ci::FieldValues values{};
    values[L"base"] = Number(0x1FFFFF);

    ci::FieldValue points{};
    points.IsList = true;
    points.Items.push_back(Number(1));
    points.Items.push_back(Number(0x12345));
    values[L"points"] = points;

    // three bytes a number, the lowest seven bits first
    auto const payload = Encode(catalog, L"ContosoCurve", values, ThisApp, SoundModule);
    VERIFY_IS_TRUE(std::vector<uint8_t>(payload.begin() + ci::CommonHeaderByteCount, payload.end()) == Hex(L"7F 7F 7F 01 00 00 45 46 04"));

    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);
    VerifyNoProblems(decoded);
    VERIFY_ARE_EQUAL(0x1FFFFFull, decoded.Number(L"base").value());
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(decoded.Find(L"points")->Items.size()));
    VERIFY_ARE_EQUAL(0x12345ull, decoded.Find(L"points")->Items[1].Number);

    // whole numbers only: a stray byte after the last one is reported, not made into a number
    auto stray = payload;
    stray.push_back(0x05);

    auto const strayDecoded = ci::DecodeCapabilityInquiryMessage(catalog, stray);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(strayDecoded.Find(L"points")->Items.size()));
    VERIFY_IS_TRUE(HasProblem(strayDecoded, ci::DecodeProblemKind::ExtraBytes));
    VERIFY_ARE_EQUAL(1u, strayDecoded.UndescribedLength);

    // 21 bits is the most a number can hold
    values[L"base"] = Number(0x200000);

    ci::EncodeHeader header{};
    header.SourceMuid = ThisApp;
    header.DestinationMuid = SoundModule;

    std::vector<uint8_t> tooBig{};
    std::vector<ci::EncodeProblem> problems{};
    VERIFY_IS_FALSE(ci::EncodeCapabilityInquiryMessage(catalog, *catalog.FindMessage(L"ContosoCurve"), header, values, tooBig, problems));
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(problems.size()));
    VERIFY_IS_TRUE(problems[0].Kind == ci::EncodeProblemKind::ValueTooLarge);
    VerifyText(L"base", problems[0].FieldId);
}

void MidiCiCoreTests::ExtraCatalogChecksProfileRequestsAndEndLists()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{\n"
        L"  \"catalogFormat\": 1,\n"
        L"  \"messages\": [\n"
        L"    { \"id\": \"ContosoBoth\", \"subId2\": \"0x53\", \"category\": \"management\", \"title\": \"Both\", \"fields\": [\n"
        L"        { \"id\": \"count\", \"type\": \"uint7\", \"countOf\": \"items\" },\n"
        L"        { \"id\": \"items\", \"type\": \"list\", \"countFrom\": \"count\", \"toEnd\": true, \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoNeither\", \"subId2\": \"0x54\", \"category\": \"management\", \"title\": \"Neither\", \"fields\": [\n"
        L"        { \"id\": \"items\", \"type\": \"list\", \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoNotAList\", \"subId2\": \"0x55\", \"category\": \"management\", \"title\": \"Not a list\", \"fields\": [\n"
        L"        { \"id\": \"value\", \"type\": \"uint7\", \"toEnd\": true } ] },\n"
        L"    { \"id\": \"ContosoTextItems\", \"subId2\": \"0x56\", \"category\": \"management\", \"title\": \"Text items\", \"fields\": [\n"
        L"        { \"id\": \"items\", \"type\": \"list\", \"toEnd\": true, \"item\": { \"type\": \"text\" } } ] }\n"
        L"  ],\n"
        L"  \"profiles\": [\n"
        L"    { \"bank\": \"0x50\", \"number\": \"0x01\", \"title\": \"Contoso\", \"requests\": [\n"
        L"        { \"id\": \"ask\", \"message\": \"ProfileDetailsInquiry\", \"values\": { \"profileId\": \"7E 50 01 01 01\", \"target\": 64, \"nothing\": 1 } },\n"
        L"        { \"id\": \"ask\", \"message\": \"ProfileDetailsInquiry\" },\n"
        L"        { \"id\": \"lost\", \"message\": \"NoSuchMessage\" },\n"
        L"        { \"id\": \"far\", \"message\": \"ProfileDetailsInquiry\", \"deviceId\": 200 },\n"
        L"        { \"id\": \"odd\", \"message\": \"ProfileDetailsInquiry\", \"values\": { \"target\": -1 } },\n"
        L"        { \"message\": \"ProfileDetailsInquiry\" }\n"
        L"    ] }\n"
        L"  ]\n"
        L"}\n";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    LogProblems(catalog);

    auto const problem = [&](ci::CatalogProblemKind kind, std::wstring_view path, std::wstring_view detail) -> ci::CatalogProblem const*
    {
        auto const found = std::find_if(catalog.Problems().begin(), catalog.Problems().end(),
            [&](auto const& p) { return p.Kind == kind && p.Path == path && p.Detail == detail; });

        return found == catalog.Problems().end() ? nullptr : &*found;
    };

    // a list says how many items it has one way: a count that came before it, or "to the end"
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"messages[0].fields[1]", L"toEnd"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::MissingKey, L"messages[1].fields[0]", L"countFrom"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"messages[2].fields[0].toEnd", L"toEnd"));

    // and its items are all one size, so each one's end is known
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"messages[3].fields[0].item", L"text"));

    // requests
    auto const unknownValue = problem(ci::CatalogProblemKind::UnknownFieldReference, L"profiles[0].requests.ask.values", L"nothing");
    VERIFY_IS_NOT_NULL(unknownValue);
    VERIFY_ARE_EQUAL(16u, unknownValue->Line);

    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"profiles[0].requests[1].id", L"ask"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"profiles[0].requests.lost.message", L"NoSuchMessage"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"profiles[0].requests[3].deviceId", L"deviceId"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::BadValue, L"profiles[0].requests[4].values.target", L"target"));
    VERIFY_IS_NOT_NULL(problem(ci::CatalogProblemKind::MissingKey, L"profiles[0].requests[5]", L"id"));

    // nothing else was said, and what was good in the file still counts
    VERIFY_ARE_EQUAL(10u, static_cast<uint32_t>(catalog.Problems().size()));
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(catalog.FindMessage(0x53)->Fields.size()));
    VERIFY_IS_FALSE(catalog.FindMessage(0x55)->Fields[0].ToEnd);

    auto const contoso = catalog.FindProfile(0x50, 0x01);
    VERIFY_IS_NOT_NULL(contoso);
    VERIFY_ARE_EQUAL(4u, static_cast<uint32_t>(contoso->Requests.size()));
    VERIFY_IS_FALSE(contoso->Requests[2].DeviceId.has_value());
}

void MidiCiCoreTests::ExtraCatalogChecksFieldPlots()
{
    auto catalog = LoadBuiltIn();

    std::wstring const extra =
        L"{\n"
        L"  \"catalogFormat\": 1,\n"
        L"  \"messages\": [\n"
        L"    { \"id\": \"ContosoGood\", \"subId2\": \"0x53\", \"category\": \"management\", \"title\": \"Good\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"curve\", \"plotMaximum\": \"0x3FFF\", \"item\": { \"type\": \"uint14\" } } ] },\n"
        L"    { \"id\": \"ContosoNotAList\", \"subId2\": \"0x54\", \"category\": \"management\", \"title\": \"Not a list\", \"fields\": [\n"
        L"        { \"id\": \"value\", \"type\": \"uint7\", \"plot\": \"curve\", \"plotMaximum\": 127 } ] },\n"
        L"    { \"id\": \"ContosoBars\", \"subId2\": \"0x55\", \"category\": \"management\", \"title\": \"Bars\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"bars\", \"plotMaximum\": 127, \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoNoTop\", \"subId2\": \"0x56\", \"category\": \"management\", \"title\": \"No top\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"curve\", \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoZeroTop\", \"subId2\": \"0x57\", \"category\": \"management\", \"title\": \"Zero top\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"curve\", \"plotMaximum\": 0, \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoNegativeTop\", \"subId2\": \"0x58\", \"category\": \"management\", \"title\": \"Negative top\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"curve\", \"plotMaximum\": -1, \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoTopOnly\", \"subId2\": \"0x59\", \"category\": \"management\", \"title\": \"Top only\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plotMaximum\": 127, \"item\": { \"type\": \"uint7\" } } ] },\n"
        L"    { \"id\": \"ContosoDevices\", \"subId2\": \"0x5A\", \"category\": \"management\", \"title\": \"Devices\", \"fields\": [\n"
        L"        { \"id\": \"points\", \"type\": \"list\", \"toEnd\": true, \"plot\": \"curve\", \"plotMaximum\": 100, \"item\": { \"type\": \"muid\" } } ] }\n"
        L"  ]\n"
        L"}\n";

    VERIFY_IS_TRUE(catalog.Load(extra, L"contoso.midicatalog.json", false));
    LogProblems(catalog);

    auto const problem = [&](ci::CatalogProblemKind kind, std::wstring_view path, std::wstring_view detail)
    {
        return std::any_of(catalog.Problems().begin(), catalog.Problems().end(),
            [&](auto const& p) { return p.Kind == kind && p.Path == path && p.Detail == detail; });
    };

    // a graph is a line through a list of numbers, and says where its top is
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[1].fields[0].plot", L"curve"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[2].fields[0].plot", L"bars"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::MissingKey, L"messages[3].fields[0]", L"plotMaximum"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[4].fields[0].plotMaximum", L"plotMaximum"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[5].fields[0].plotMaximum", L"plotMaximum"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[6].fields[0].plotMaximum", L"plotMaximum"));
    VERIFY_IS_TRUE(problem(ci::CatalogProblemKind::BadValue, L"messages[7].fields[0].plot", L"muid"));

    // one mistake is one problem: a top that can't be read isn't also reported as missing
    VERIFY_ARE_EQUAL(7u, static_cast<uint32_t>(catalog.Problems().size()));

    // and the lists are still read, just without a graph
    auto const good = catalog.FindMessage(0x53);
    VERIFY_IS_NOT_NULL(good);
    VERIFY_IS_TRUE(good->Fields[0].Plot == ci::FieldPlot::Curve);
    VERIFY_ARE_EQUAL(0x3FFFu, good->Fields[0].PlotMaximum);

    for (uint8_t subId2 = 0x54; subId2 <= 0x5A; subId2++)
    {
        auto const message = catalog.FindMessage(subId2);
        VERIFY_IS_NOT_NULL(message);
        VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(message->Fields.size()));
        VERIFY_IS_TRUE(message->Fields[0].Plot == ci::FieldPlot::None);
    }
}

// ------------------------------------------------------------------------------- reading messages

void MidiCiCoreTests::DecodesDiscoveryReplyWithPositions()
{
    auto const catalog = LoadBuiltIn();

    // the Windows MIDI Sound Module's reply, format 2
    auto const payload = Hex(L"F0 7E 7F 0D 71 02 74 3C 48 2E 1D 38 6D 51 00 00 41 0B 00 03 00 01 00 00 00 18 00 08 00 00 00 00 F7");
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VerifyNoProblems(decoded);
    VERIFY_IS_TRUE(decoded.IsCapabilityInquiry);
    VerifyText(L"DiscoveryReply", decoded.Definition->Id);
    VERIFY_ARE_EQUAL(SoundModule, decoded.SourceMuid);
    VERIFY_ARE_EQUAL(ThisApp, decoded.DestinationMuid);
    VERIFY_ARE_EQUAL(2, static_cast<int>(decoded.Version));

    auto const source = decoded.Find(L"sourceMuid");
    VERIFY_ARE_EQUAL(5u, source->Offset);
    VERIFY_ARE_EQUAL(4u, source->Length);
    VerifyText(L"0x05D21E74", ci::DescribeFieldValue(catalog, decoded, *source).Value);

    auto const maxSysEx = decoded.Find(L"maxSysExSize");
    VERIFY_ARE_EQUAL(25u, maxSysEx->Offset);
    VERIFY_ARE_EQUAL(1024ull, maxSysEx->Number);

    auto const functionBlock = decoded.Find(L"functionBlock");
    VERIFY_IS_TRUE(functionBlock->Present);
    VERIFY_ARE_EQUAL(30u, functionBlock->Offset);
    VerifyText(L"0", ci::DescribeFieldValue(catalog, decoded, *functionBlock).Value);
    VerifyText(L"Block 1", ci::DescribeFieldValue(catalog, decoded, *functionBlock).Meaning);

    // a known version is named once, not again by the range for unknown ones
    auto const version = ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"version"));
    VerifyText(L"Version 2 (MIDI-CI 1.2)", version.Meaning);
    VerifyText(L"", version.RangeMeaning);

    VerifyText(L"Property Exchange, Process Inquiry", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"categories")).Meaning);
    VerifyText(L"The whole function block", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"deviceId")).Meaning);
    VerifyText(L"Version 2 (MIDI-CI 1.2)", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"version")).Meaning);
    VerifyText(L"00 00 41", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"manufacturer")).Value);
}

void MidiCiCoreTests::OlderFormatLeavesOutLaterFields()
{
    auto const catalog = LoadBuiltIn();

    auto const payload = Hex(L"7E 7F 0D 71 01 74 3C 48 2E 1D 38 6D 51 00 00 41 0B 00 03 00 01 00 00 00 08 00 04 00 00");
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VerifyNoProblems(decoded);
    VERIFY_IS_FALSE(decoded.Find(L"outputPathId")->Present);
    VERIFY_IS_FALSE(decoded.Find(L"functionBlock")->Present);
    VERIFY_ARE_EQUAL(512ull, decoded.Find(L"maxSysExSize")->Number);
    VerifyText(L"Version 1 (MIDI-CI 1.1)", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"version")).Meaning);
}

void MidiCiCoreTests::DecodesPropertyExchangeReply()
{
    auto const catalog = LoadBuiltIn();

    std::string const header{ R"({"status":200})" };
    std::string const body{ R"({"manufacturer":"Microsoft","model":"Windows MIDI Sound Module"})" };

    native::PropertyExchangeMessageFields fields{};
    fields.Type = native::MessageType::PropertyGetDataReply;
    fields.SourceMuid = SoundModule;
    fields.DestinationMuid = ThisApp;
    fields.RequestId = 2;
    fields.Header = reinterpret_cast<uint8_t const*>(header.data());
    fields.HeaderByteCount = static_cast<uint16_t>(header.size());
    fields.ChunkCount = 1;
    fields.ChunkNumber = 1;
    fields.Data = reinterpret_cast<uint8_t const*>(body.data());
    fields.DataByteCount = static_cast<uint16_t>(body.size());

    uint8_t buffer[512]{};
    auto const size = native::BuildPropertyExchangeMessage(fields, buffer, sizeof(buffer));

    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ buffer, size });

    VerifyNoProblems(decoded);
    VERIFY_ARE_EQUAL(2ull, decoded.Number(L"requestId").value());
    VerifyText(L"{\"status\":200}", decoded.Find(L"header")->Text);
    VERIFY_ARE_EQUAL(16u, decoded.Find(L"header")->Offset);
    VERIFY_ARE_EQUAL(static_cast<uint64_t>(body.size()), decoded.Number(L"bodyLength").value());
    VerifyText(std::wstring{ body.begin(), body.end() }, decoded.Find(L"body")->Text);
    VERIFY_IS_TRUE(decoded.Find(L"header")->Definition->Kind == ci::FieldKind::Json);
}

void MidiCiCoreTests::DecodesProfileInquiryReplyLists()
{
    auto const catalog = LoadBuiltIn();

    uint8_t buffer[64]{};
    auto const size = native::BuildProfileInquiryReply(0x00, 0x0377E10B, ThisApp, Mpe, 1, Gm2SingleChannel, 1, buffer, sizeof(buffer));
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ buffer, size });

    VerifyNoProblems(decoded);

    auto const enabled = decoded.Find(L"enabled");
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(enabled->Items.size()));
    VERIFY_ARE_EQUAL(15u, enabled->Items[0].Offset);
    VerifyText(L"MPE", ci::DescribeFieldValue(catalog, decoded, enabled->Items[0]).Meaning);
    VerifyText(L"7E 31 00 01 01", ci::DescribeFieldValue(catalog, decoded, enabled->Items[0]).Value);

    auto const disabled = decoded.Find(L"disabled");
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(disabled->Items.size()));
    VerifyText(L"GM2 Single Channel", ci::DescribeFieldValue(catalog, decoded, disabled->Items[0]).Meaning);
    VerifyText(L"Channel 1", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"deviceId")).Meaning);
}

void MidiCiCoreTests::DecodesDrumNoteMapProfileDetails()
{
    auto const catalog = LoadBuiltIn();

    // M2-125-UM table 11: per-note controllers, then notes 27 to 88 seven a byte, lowest in bit 0.
    // Notes 27 (byte 2 bit 0), 35 and 36 (byte 3 bits 1 and 2) and 88 (byte 10 bit 5).
    uint8_t const data[10]{ 0x01, 0x01, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20 };
    uint8_t const drumNoteMap[5]{ 0x7E, 0x20, 0x03, 0x01, 0x01 };

    native::ProfileMessageFields fields{};
    fields.Type = native::MessageType::ProfileDetailsInquiryReply;
    fields.DeviceId = 0x09;
    fields.SourceMuid = SoundModule;
    fields.DestinationMuid = ThisApp;
    std::copy(std::begin(drumNoteMap), std::end(drumNoteMap), fields.ProfileId);
    fields.InquiryTarget = 0x01;
    fields.Data = data;
    fields.DataByteCount = sizeof(data);

    uint8_t buffer[64]{};
    auto const size = native::BuildProfileMessage(fields, buffer, sizeof(buffer));
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ buffer, size });

    VerifyNoProblems(decoded);

    auto const body = decoded.Find(L"data");
    VERIFY_IS_NOT_NULL(body);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(body->Items.size()));

    auto const& features = body->Items[0];
    VERIFY_ARE_EQUAL(body->Offset, features.Offset);
    VerifyText(L"MIDI 2.0 per-note controllers", ci::DescribeFieldValue(catalog, decoded, features).Meaning);

    auto const& notes = body->Items[1];
    VERIFY_ARE_EQUAL(body->Offset + 1, notes.Offset);
    VERIFY_ARE_EQUAL(9u, notes.Length);
    VerifyText(L"4", ci::DescribeFieldValue(catalog, decoded, notes).Value);

    std::vector<std::pair<uint64_t, std::wstring>> const expected{
        { 27, L"High Q" }, { 35, L"Acoustic Bass Drum" }, { 36, L"Bass Drum 1" }, { 88, L"Applause" } };

    VERIFY_ARE_EQUAL(static_cast<uint32_t>(expected.size()), static_cast<uint32_t>(notes.Items.size()));

    for (size_t i = 0; i < expected.size(); i++)
    {
        VERIFY_ARE_EQUAL(expected[i].first, notes.Items[i].Number);
        VerifyText(expected[i].second, ci::DescribeFieldValue(catalog, decoded, notes.Items[i]).Meaning);
    }

    // each note points at the byte its bit is in
    VERIFY_ARE_EQUAL(body->Offset + 9, notes.Items[3].Offset);

    // a profile the catalog has no details layout for keeps its data as bytes
    uint8_t const mpe[5]{ 0x7E, 0x31, 0x00, 0x01, 0x01 };
    std::copy(std::begin(mpe), std::end(mpe), fields.ProfileId);

    auto const otherSize = native::BuildProfileMessage(fields, buffer, sizeof(buffer));
    auto const other = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ buffer, otherSize });

    VerifyNoProblems(other);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(other.Find(L"data")->Items.size()));
}

void MidiCiCoreTests::DecodesPianoProfileDetails()
{
    auto const catalog = LoadBuiltIn();

    // M2-126-UM tables 21 to 23: 31 bytes. Byte 1 says which parts the device has. Bytes 2 to 13 are what it
    // sends: nine bytes of features, seven a byte with the lowest in bit 0, the piano size, then the highest note
    // with a damper. Bytes 14 to 25 are the same for what it receives. Then come the lowest and highest notes it
    // plays, and the shortest and current rendering delays.
    std::vector<uint8_t> const data
    {
        0x03,
        0x47, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11,
        0x68, 0x07,
        0x00,
        0x7F, 0x7F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26,
        0x00, 0x00,
        102,
        21, 108,
        0x05, 0x00,
        0x14, 0x00,
    };

    auto const payload = ProfileData(native::MessageType::ProfileDetailsInquiryReply, PianoProfile, data, 0x40);
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VerifyNoProblems(decoded);
    VerifyText(L"Piano", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"profileId")).Meaning);

    auto const body = decoded.Find(L"data");
    VERIFY_IS_NOT_NULL(body);
    VERIFY_ARE_EQUAL(11u, static_cast<uint32_t>(body->Items.size()));

    auto const describe = [&](ci::DecodedField const& field) { return ci::DescribeFieldValue(catalog, decoded, field); };

    auto const item = [&](std::wstring_view id) -> ci::DecodedField const&
    {
        auto const found = std::find_if(body->Items.begin(), body->Items.end(), [&](auto const& i) { return i.Id() == id; });
        VERIFY_IS_TRUE(found != body->Items.end());
        return *found;
    };

    auto const features = [&](ci::DecodedField const& field, std::vector<std::pair<uint64_t, std::wstring>> const& expected)
    {
        VERIFY_ARE_EQUAL(static_cast<uint32_t>(expected.size()), static_cast<uint32_t>(field.Items.size()));

        for (size_t i = 0; i < expected.size(); i++)
        {
            VERIFY_ARE_EQUAL(expected[i].first, field.Items[i].Number);
            VerifyText(expected[i].second, describe(field.Items[i]).Meaning);

            // each feature points at the byte its bit is in
            VERIFY_ARE_EQUAL(field.Offset + static_cast<uint32_t>(expected[i].first / 7), field.Items[i].Offset);
        }
    };

    VerifyText(L"Sender, Tone generator", describe(item(L"roles")).Meaning);

    features(item(L"senderFeatures"),
        {
            { 0, L"Key velocity attribute on Note On" }, { 1, L"Note Off velocity" }, { 2, L"Sustain pedal with half pedal range (CC 64)" },
            { 6, L"Volume (CC 7)" }, { 7, L"Expression (CC 11)" }, { 14, L"Piano size (RC 0x41 0x00)" },
            { 56, L"Get the velocity curve, any number of points" }, { 60, L"Set the velocity curve with 9 points" },
        });

    // the features a device receives start 12 bytes after the ones it sends
    VERIFY_ARE_EQUAL(body->Offset + 13, item(L"receiverFeatures").Offset);

    auto const& received = item(L"receiverFeatures");
    VERIFY_ARE_EQUAL(17u, static_cast<uint32_t>(received.Items.size()));
    VerifyText(L"Reserved", describe(received.Items[13]).Meaning);
    VERIFY_ARE_EQUAL(57ull, received.Items[14].Number);
    VERIFY_ARE_EQUAL(58ull, received.Items[15].Number);
    VERIFY_ARE_EQUAL(61ull, received.Items[16].Number);
    VerifyText(L"Get the velocity curve with 129 points", describe(received.Items[15]).Meaning);

    VERIFY_ARE_EQUAL(1000ull, item(L"senderSize").Number);
    VerifyText(L"1000", describe(item(L"senderSize")).Value);
    VerifyText(L"", describe(item(L"senderSize")).Meaning);
    VerifyText(L"Can be changed", describe(item(L"senderDamperNote")).Meaning);

    VerifyText(L"Not fixed", describe(item(L"receiverSize")).Meaning);
    VerifyText(L"102", describe(item(L"receiverDamperNote")).Value);
    VerifyText(L"21", describe(item(L"lowestNote")).Value);
    VerifyText(L"108", describe(item(L"highestNote")).Value);
    VerifyText(L"5", describe(item(L"minimumDelay")).Value);
    VerifyText(L"20", describe(item(L"currentDelay")).Value);

    VERIFY_ARE_EQUAL(body->Offset + 25, item(L"lowestNote").Offset);
    VERIFY_ARE_EQUAL(body->Offset + 29, item(L"currentDelay").Offset);
    VERIFY_ARE_EQUAL(2u, item(L"currentDelay").Length);

    // a delay of 0 means as fast as it can
    auto fast = data;
    fast[27] = 0x00;
    auto const fastDecoded = ci::DecodeCapabilityInquiryMessage(catalog, ProfileData(native::MessageType::ProfileDetailsInquiryReply, PianoProfile, fast, 0x40));
    VerifyText(L"As fast as possible", ci::DescribeFieldValue(catalog, fastDecoded, fastDecoded.Find(L"data")->Items[9]).Meaning);

    // a device that sends less than the specification says is reported, not guessed at
    auto const shortDecoded = ci::DecodeCapabilityInquiryMessage(catalog,
        ProfileData(native::MessageType::ProfileDetailsInquiryReply, PianoProfile, std::vector<uint8_t>(data.begin(), data.begin() + 20), 0x40));
    VERIFY_IS_TRUE(HasProblem(shortDecoded, ci::DecodeProblemKind::FieldPastEnd, L"receiverFeatures"));

    // and one that sends more
    auto longer = data;
    longer.push_back(0x00);

    auto const longDecoded = ci::DecodeCapabilityInquiryMessage(catalog, ProfileData(native::MessageType::ProfileDetailsInquiryReply, PianoProfile, longer, 0x40));
    VERIFY_IS_TRUE(HasProblem(longDecoded, ci::DecodeProblemKind::ExtraBytes, L"data"));

    // another target is not laid out
    auto const otherDecoded = ci::DecodeCapabilityInquiryMessage(catalog, ProfileData(native::MessageType::ProfileDetailsInquiryReply, PianoProfile, data, 0x41));
    VerifyNoProblems(otherDecoded);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(otherDecoded.Find(L"data")->Items.size()));
}

void MidiCiCoreTests::DecodesPianoVelocityCurves()
{
    auto const catalog = LoadBuiltIn();

    auto decode = [&](std::vector<uint8_t> const& data, uint8_t const (&profileId)[5] = PianoProfile)
    {
        return ci::DecodeCapabilityInquiryMessage(catalog, ProfileData(native::MessageType::ProfileSpecificData, profileId, data));
    };

    // M2-126-UM section 9: a Get asks for the curve in use now, for notes 0 to 127, with any number of points
    auto const get = decode({ 0x01, 0x00, 0x00, 0x00, 0x7F });
    VerifyNoProblems(get);

    auto const getBody = get.Find(L"data");
    VERIFY_ARE_EQUAL(6u, static_cast<uint32_t>(getBody->Items.size()));
    VerifyText(L"Get the velocity curve", ci::DescribeFieldValue(catalog, get, getBody->Items[0]).Meaning);
    VerifyText(L"No preferred number", ci::DescribeFieldValue(catalog, get, getBody->Items[1]).Meaning);
    VerifyText(L"The curve in use now", ci::DescribeFieldValue(catalog, get, getBody->Items[2]).Meaning);
    VERIFY_ARE_EQUAL(127ull, getBody->Items[4].Number);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(getBody->Items[5].Items.size()));

    // a curve of nine points
    std::vector<uint32_t> const velocities{ 0x0000, 0x1000, 0x2400, 0x3800, 0x5000, 0x6800, 0x8800, 0xB000, 0xFFFF };
    auto const declared = decode(DeclaredCurve(0x01, velocities));
    VerifyNoProblems(declared);

    auto const declaredBody = declared.Find(L"data");
    VerifyText(L"Velocity curve (declared, or the reply to a Get)", ci::DescribeFieldValue(catalog, declared, declaredBody->Items[0]).Meaning);
    VerifyText(L"9 points", ci::DescribeFieldValue(catalog, declared, declaredBody->Items[1]).Meaning);
    VERIFY_ARE_EQUAL(21ull, declaredBody->Items[3].Number);
    VERIFY_ARE_EQUAL(108ull, declaredBody->Items[4].Number);

    auto const& points = declaredBody->Items[5];
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(velocities.size()), static_cast<uint32_t>(points.Items.size()));

    for (size_t i = 0; i < velocities.size(); i++)
    {
        VERIFY_ARE_EQUAL(static_cast<uint64_t>(velocities[i]), points.Items[i].Number);
        VERIFY_ARE_EQUAL(3u, points.Items[i].Length);
        VERIFY_ARE_EQUAL(declaredBody->Offset + 5 + static_cast<uint32_t>(i) * 3, points.Items[i].Offset);
    }

    VerifyText(L"0x1000", ci::DescribeFieldValue(catalog, declared, points.Items[1]).Value);
    VerifyText(L"0xFFFF", ci::DescribeFieldValue(catalog, declared, points.Items[8]).Value);

    // the same numbers as a graph: spread evenly from the left edge to the right, each a fraction of 0xFFFF
    VERIFY_IS_TRUE(points.Definition->Plot == ci::FieldPlot::Curve);
    VERIFY_ARE_EQUAL(0xFFFFu, points.Definition->PlotMaximum);

    auto const samples = ci::PlotSamplesOf(points);
    VERIFY_ARE_EQUAL(9u, static_cast<uint32_t>(samples.size()));
    VERIFY_ARE_EQUAL(0.0, samples.front().In);
    VERIFY_ARE_EQUAL(0.0, samples.front().Out);
    VERIFY_ARE_EQUAL(1.0, samples.back().In);
    VERIFY_ARE_EQUAL(1.0, samples.back().Out);
    VERIFY_ARE_EQUAL(3.0 / 8.0, samples[3].In);
    VERIFY_ARE_EQUAL(static_cast<double>(0x3800) / 65535.0, samples[3].Out);

    // a number past the top stays on the graph, and one point is a dot, not a line
    auto beyond = points;
    beyond.Items[3].Number = 0x20000;
    VERIFY_ARE_EQUAL(1.0, ci::PlotSamplesOf(beyond)[3].Out);

    auto single = points;
    single.Items.resize(1);
    VERIFY_IS_TRUE(ci::PlotSamplesOf(single).empty());

    // only a list the catalog says to draw is drawn, and a Get has no points to draw
    VERIFY_IS_TRUE(ci::PlotSamplesOf(declaredBody->Items[4]).empty());
    VERIFY_IS_TRUE(ci::PlotSamplesOf(getBody->Items[5]).empty());

    // the largest curve there is: 1025 points
    std::vector<uint32_t> many{};

    for (uint32_t i = 0; i <= 1024; i++)
    {
        many.push_back(i * 0xFFFF / 1024);
    }

    auto const large = decode(DeclaredCurve(0x03, many));
    VerifyNoProblems(large);

    auto const& largePoints = large.Find(L"data")->Items[5];
    VERIFY_ARE_EQUAL(1025u, static_cast<uint32_t>(largePoints.Items.size()));
    VERIFY_ARE_EQUAL(0ull, largePoints.Items.front().Number);
    VERIFY_ARE_EQUAL(0xFFFFull, largePoints.Items.back().Number);
    VERIFY_ARE_EQUAL(1025u, static_cast<uint32_t>(ci::PlotSamplesOf(largePoints).size()));
    VERIFY_ARE_EQUAL(1.0, ci::PlotSamplesOf(largePoints).back().In);

    // bytes that don't make up a whole point are reported
    auto stray = DeclaredCurve(0x01, velocities);
    stray.push_back(0x00);
    stray.push_back(0x00);

    auto const strayDecoded = decode(stray);
    VERIFY_IS_TRUE(HasProblem(strayDecoded, ci::DecodeProblemKind::ExtraBytes, L"data"));
    VERIFY_ARE_EQUAL(9u, static_cast<uint32_t>(strayDecoded.Find(L"data")->Items[5].Items.size()));

    // a profile with no layout for its data keeps it as bytes
    auto const other = decode(DeclaredCurve(0x01, velocities), Mpe);
    VerifyNoProblems(other);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(other.Find(L"data")->Items.size()));
}

void MidiCiCoreTests::DescribesNakStatusAndRange()
{
    auto const catalog = LoadBuiltIn();

    std::string const text{ "GM2 Single Channel works on one channel at a time. Send it to a channel." };

    native::AcknowledgmentFields fields{};
    fields.OriginalMessageType = static_cast<uint8_t>(native::MessageType::SetProfileOn);
    fields.StatusCode = 0x04;
    fields.StatusData = 0x00;
    std::copy(std::begin(Gm2SingleChannel), std::end(Gm2SingleChannel), fields.Details);

    uint8_t buffer[256]{};
    auto const size = native::BuildAcknowledgment(native::MessageType::Nak, 0x7E, 0x0377E10B, ThisApp, fields,
        reinterpret_cast<uint8_t const*>(text.data()), static_cast<uint16_t>(text.size()), buffer, sizeof(buffer));

    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, std::span<uint8_t const>{ buffer, size });
    VerifyNoProblems(decoded);

    auto const status = ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"statusCode"));
    VerifyText(L"Profile not supported on the requested channel, group or function block", status.Meaning);
    VerifyText(L"A failure. Don't retry.", status.RangeMeaning);

    VerifyText(L"Turn a profile on", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"originalSubId2")).Meaning);
    VerifyText(std::wstring{ text.begin(), text.end() }, decoded.Find(L"text")->Text);
    VERIFY_IS_TRUE(decoded.Find(L"text")->Definition->Prominent);
}

void MidiCiCoreTests::ReportsLengthThatRunsPastTheEnd()
{
    auto const catalog = LoadBuiltIn();

    // the header length says 40 bytes, and only 14 came
    auto const payload = Hex(L"7E 7F 0D 35 02 74 3C 48 2E 1D 38 6D 51 02 28 00 7B 22 73 74 61 74 75 73 22 3A 32 30 30 7D");
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VERIFY_IS_TRUE(HasProblem(decoded, ci::DecodeProblemKind::LengthPastEnd, L"header"));

    auto const header = decoded.Find(L"header");
    VERIFY_IS_TRUE(header->Truncated);
    VERIFY_ARE_EQUAL(14u, header->Length);

    // what's after is missing too, and says so
    VERIFY_IS_TRUE(HasProblem(decoded, ci::DecodeProblemKind::FieldPastEnd, L"chunkCount"));
}

void MidiCiCoreTests::UnknownMessageKeepsItsBytes()
{
    auto const catalog = LoadBuiltIn();

    auto const payload = Hex(L"7E 7F 0D 50 03 0B 42 5F 1B 1D 38 6D 51 01 00 02 7F 00 00 00 05 00 48 65 6C 6C 6F");
    auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

    VERIFY_IS_TRUE(decoded.IsCapabilityInquiry);
    VERIFY_IS_NULL(decoded.Definition);
    VERIFY_IS_TRUE(HasProblem(decoded, ci::DecodeProblemKind::UnknownMessage));
    VERIFY_ARE_EQUAL(13u, decoded.UndescribedOffset);
    VERIFY_ARE_EQUAL(14u, decoded.UndescribedLength);
    VERIFY_ARE_EQUAL(0x0377E10Bu, decoded.SourceMuid);
    VERIFY_ARE_EQUAL(7u, static_cast<uint32_t>(decoded.Header.size()));
}

void MidiCiCoreTests::NotCapabilityInquiryIsSaidSo()
{
    auto const catalog = LoadBuiltIn();

    auto const identity = ci::DecodeCapabilityInquiryMessage(catalog, Hex(L"F0 7E 7F 06 01 F7"));
    VERIFY_IS_FALSE(identity.IsCapabilityInquiry);
    VERIFY_IS_TRUE(HasProblem(identity, ci::DecodeProblemKind::NotCapabilityInquiry));

    auto const manufacturer = ci::DecodeCapabilityInquiryMessage(catalog, Hex(L"F0 41 10 42 12 F7"));
    VERIFY_IS_FALSE(manufacturer.IsCapabilityInquiry);
    VERIFY_IS_TRUE(HasProblem(manufacturer, ci::DecodeProblemKind::NotUniversalSysEx));
}

// ------------------------------------------------------------------------------ building messages

void MidiCiCoreTests::EncodingMatchesTheNativeBuilders()
{
    auto const catalog = LoadBuiltIn();
    uint8_t buffer[512]{};

    native::DiscoveryReplyFields identity{};
    identity.SourceMuid = ThisApp;
    identity.DestinationMuid = SoundModule;
    identity.ManufacturerSysExId[2] = 0x41;
    identity.DeviceFamily = 11;
    identity.DeviceFamilyModelNumber = 6;
    identity.SoftwareRevisionLevel[0] = 1;
    identity.CapabilityCategories = 0x1C;
    identity.ReceivableMaximumSysExSize = 4096;
    identity.OutputPathId = 3;
    identity.FunctionBlockNumber = 2;

    VerifyReEncodes(catalog, buffer, native::BuildDiscovery(identity, buffer, sizeof(buffer)), L"Discovery, format 2");
    VerifyReEncodes(catalog, buffer, native::BuildDiscoveryReply(identity, buffer, sizeof(buffer)), L"Reply to Discovery, format 2");

    identity.MessageVersion = 0x01;
    VerifyReEncodes(catalog, buffer, native::BuildDiscovery(identity, buffer, sizeof(buffer)), L"Discovery, format 1");
    VerifyReEncodes(catalog, buffer, native::BuildDiscoveryReply(identity, buffer, sizeof(buffer)), L"Reply to Discovery, format 1");

    VerifyReEncodes(catalog, buffer, native::BuildInvalidateMuid(ThisApp, 0x01234567, buffer, sizeof(buffer)), L"Invalidate MUID");
    VerifyReEncodes(catalog, buffer, native::BuildEndpointInquiry(ThisApp, SoundModule, 0x00, buffer, sizeof(buffer)), L"Inquiry: Endpoint");

    uint8_t const instance[]{ 'S', 'N', '1', '2', '3' };
    VerifyReEncodes(catalog, buffer, native::BuildEndpointReply(SoundModule, ThisApp, 0x00, instance, sizeof(instance), buffer, sizeof(buffer)), L"Reply to Inquiry: Endpoint");

    VerifyReEncodes(catalog, buffer, native::BuildProcessInquiryCapabilities(ThisApp, SoundModule, buffer, sizeof(buffer)), L"Process Inquiry capabilities");
    VerifyReEncodes(catalog, buffer, native::BuildProcessInquiryCapabilitiesReply(SoundModule, ThisApp, 0x01, buffer, sizeof(buffer)), L"Reply to Process Inquiry capabilities");

    native::MidiMessageReportFields report{};
    report.MessageDataControl = 0x7F;
    report.SystemMessages = 0x07;
    report.ChannelControllerMessages = 0x3F;
    report.NoteDataMessages = 0x1F;
    VerifyReEncodes(catalog, buffer, native::BuildMidiMessageReport(0x7F, ThisApp, SoundModule, report, buffer, sizeof(buffer)), L"MIDI Message Report");
    VerifyReEncodes(catalog, buffer, native::BuildMidiMessageReportReply(0x03, SoundModule, ThisApp, report, buffer, sizeof(buffer)), L"Reply to MIDI Message Report");
    VerifyReEncodes(catalog, buffer, native::BuildMidiMessageReportEnd(0x03, SoundModule, ThisApp, buffer, sizeof(buffer)), L"End of MIDI Message Report");

    native::ProfileMessageFields profile{};
    profile.SourceMuid = ThisApp;
    profile.DestinationMuid = 0x0377E10B;
    profile.DeviceId = 0x02;
    std::copy(std::begin(Mpe), std::end(Mpe), profile.ProfileId);
    profile.ChannelCount = 15;
    profile.InquiryTarget = 0x41;

    for (auto const type : { native::MessageType::ProfileInquiry, native::MessageType::SetProfileOn, native::MessageType::SetProfileOff,
                             native::MessageType::ProfileEnabledReport, native::MessageType::ProfileDisabledReport,
                             native::MessageType::ProfileAddedReport, native::MessageType::ProfileRemovedReport,
                             native::MessageType::ProfileDetailsInquiry })
    {
        profile.Type = type;
        VerifyReEncodes(catalog, buffer, native::BuildProfileMessage(profile, buffer, sizeof(buffer)),
            WEX::Common::String().Format(L"profile message 0x%02X", static_cast<int>(type)));
    }

    VerifyReEncodes(catalog, buffer, native::BuildProfileInquiryReply(0x7E, 0x0377E10B, ThisApp, Mpe, 1, Gm2SingleChannel, 1, buffer, sizeof(buffer)), L"Reply to Profile Inquiry");
    VerifyReEncodes(catalog, buffer, native::BuildPropertyExchangeCapabilitiesReply(SoundModule, ThisApp, 4, buffer, sizeof(buffer)), L"Reply to Property Exchange capabilities, format 2");
    VerifyReEncodes(catalog, buffer, native::BuildPropertyExchangeCapabilitiesReply(SoundModule, ThisApp, 4, buffer, sizeof(buffer), 0x01), L"Reply to Property Exchange capabilities, format 1");

    std::string const header{ R"({"resource":"ProgramList","offset":0,"limit":128})" };
    native::PropertyExchangeMessageFields property{};
    property.Type = native::MessageType::PropertyGetDataInquiry;
    property.SourceMuid = ThisApp;
    property.DestinationMuid = SoundModule;
    property.RequestId = 9;
    property.Header = reinterpret_cast<uint8_t const*>(header.data());
    property.HeaderByteCount = static_cast<uint16_t>(header.size());
    property.ChunkCount = 1;
    property.ChunkNumber = 1;
    VerifyReEncodes(catalog, buffer, native::BuildPropertyExchangeMessage(property, buffer, sizeof(buffer)), L"Get Property Data");

    std::string const text{ "Not here" };
    native::AcknowledgmentFields ack{};
    ack.OriginalMessageType = 0x34;
    ack.StatusCode = 0x10;
    ack.StatusData = 0x05;
    ack.Details[0] = 9;
    VerifyReEncodes(catalog, buffer, native::BuildAcknowledgment(native::MessageType::Ack, 0x7F, SoundModule, ThisApp, ack,
        reinterpret_cast<uint8_t const*>(text.data()), static_cast<uint16_t>(text.size()), buffer, sizeof(buffer)), L"ACK");
}

void MidiCiCoreTests::EveryRequestRoundTripsWithDefaults()
{
    auto const catalog = LoadBuiltIn();

    for (auto const& message : catalog.Messages())
    {
        Log::Comment(message.Id.c_str());

        ci::FieldValues values{};

        for (auto const& field : message.Fields)
        {
            uint32_t number{ 0 };

            if (field.Type == ci::FieldType::ManufacturerId) values[field.Id] = Bytes({ 0x00, 0x00, 0x41 });
            else if (field.Type == ci::FieldType::ProfileId) values[field.Id] = Bytes({ Mpe[0], Mpe[1], Mpe[2], Mpe[3], Mpe[4] });
            else if (field.Type == ci::FieldType::Bytes && field.Length > 0) values[field.Id] = Bytes(std::vector<uint8_t>(field.Length, 0x01));
            else if (field.Type == ci::FieldType::Json) values[field.Id] = Bytes(Ascii(R"({"resource":"DeviceInfo"})"));
            else if (field.Type == ci::FieldType::Text || field.Type == ci::FieldType::Bytes || field.Type == ci::FieldType::PropertyBody) values[field.Id] = Bytes(Ascii("abc"));
            else if (field.Type == ci::FieldType::List) { ci::FieldValue list{}; list.IsList = true; list.Items.push_back(Bytes({ Mpe[0], Mpe[1], Mpe[2], Mpe[3], Mpe[4] })); values[field.Id] = list; }
            else if (!ci::ParseCatalogNumber(field.Default, number)) values[field.Id] = Number(field.Type == ci::FieldType::MessageRef ? 0x34 : 1);
        }

        uint8_t const deviceId = message.AllowsFunctionBlock ? 0x7F : (message.AllowsGroup ? 0x7E : 0x00);
        auto const payload = Encode(catalog, message.Id, values, ThisApp, SoundModule, deviceId);
        auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);

        VerifyNoProblems(decoded);
        VERIFY_ARE_EQUAL(message.SubId2, decoded.SubId2);
        VERIFY_IS_TRUE(decoded.Definition == &message);

        for (auto const& field : decoded.Fields)
        {
            VERIFY_IS_TRUE(field.Present);
        }
    }
}

void MidiCiCoreTests::EncoderFillsInLengthsAndCounts()
{
    auto const catalog = LoadBuiltIn();

    auto const get = Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(5, R"({"resource":"DeviceInfo"})"), ThisApp, SoundModule);
    auto const decodedGet = ci::DecodeCapabilityInquiryMessage(catalog, get);
    VerifyNoProblems(decodedGet);
    VERIFY_ARE_EQUAL(25ull, decodedGet.Number(L"headerLength").value());
    VERIFY_ARE_EQUAL(0ull, decodedGet.Number(L"bodyLength").value());

    ci::FieldValues values{};
    ci::FieldValue enabled{};
    enabled.IsList = true;
    enabled.Items.push_back(Bytes({ Mpe[0], Mpe[1], Mpe[2], Mpe[3], Mpe[4] }));
    enabled.Items.push_back(Bytes({ Gm2SingleChannel[0], Gm2SingleChannel[1], Gm2SingleChannel[2], Gm2SingleChannel[3], Gm2SingleChannel[4] }));
    values[L"enabled"] = enabled;

    auto const reply = Encode(catalog, L"ProfileInquiryReply", values, SoundModule, ThisApp, 0x00);
    auto const decodedReply = ci::DecodeCapabilityInquiryMessage(catalog, reply);
    VerifyNoProblems(decodedReply);
    VERIFY_ARE_EQUAL(2ull, decodedReply.Number(L"enabledCount").value());
    VERIFY_ARE_EQUAL(0ull, decodedReply.Number(L"disabledCount").value());
}

void MidiCiCoreTests::EncoderReportsBadValues()
{
    auto const catalog = LoadBuiltIn();

    auto problemsFor = [&](std::wstring_view id, ci::FieldValues const& values, uint8_t deviceId)
    {
        ci::EncodeHeader header{};
        header.DeviceId = deviceId;
        header.SourceMuid = ThisApp;
        header.DestinationMuid = SoundModule;

        std::vector<uint8_t> payload{};
        std::vector<ci::EncodeProblem> problems{};
        VERIFY_IS_FALSE(ci::EncodeCapabilityInquiryMessage(catalog, *catalog.FindMessage(id), header, values, payload, problems));
        VERIFY_IS_FALSE(payload.empty());
        return problems;
    };

    ci::FieldValues tooBig{};
    tooBig[L"status"] = Number(200);
    VERIFY_IS_TRUE(problemsFor(L"EndpointInquiry", tooBig, 0x7F)[0].Kind == ci::EncodeProblemKind::ValueTooLarge);

    ci::FieldValues shortProfile{};
    shortProfile[L"profileId"] = Bytes({ 0x7E, 0x31, 0x00, 0x01 });
    shortProfile[L"channelCount"] = Number(1);
    VERIFY_IS_TRUE(problemsFor(L"SetProfileOn", shortProfile, 0x00)[0].Kind == ci::EncodeProblemKind::WrongLength);

    VERIFY_IS_TRUE(problemsFor(L"ProcessInquiryCapabilities", {}, 0x03)[0].Kind == ci::EncodeProblemKind::DeviceIdNotAllowed);

    auto eightBit = PropertyValues(1, R"({"resource":"DeviceInfo"})");
    eightBit[L"body"] = Bytes({ 0x80 });
    VERIFY_IS_TRUE(problemsFor(L"PropertySetDataInquiry", eightBit, 0x7F)[0].Kind == ci::EncodeProblemKind::NotSevenBit);
}

void MidiCiCoreTests::PianoRequestsBuildTheBytesTheSpecShows()
{
    auto const catalog = LoadBuiltIn();

    auto const piano = catalog.FindProfile(0x20, 0x00);
    VERIFY_IS_NOT_NULL(piano);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(piano->Requests.size()));

    // What follows the 13 byte header. Both ask channel 1 about the profile at level 1: the first for its details
    // (inquiry target 0x40), the second for the velocity curve in use now, with any number of points.
    std::map<std::wstring, std::vector<uint8_t>> const expected
    {
        { L"details", Hex(L"7E 20 00 01 01 40") },
        { L"velocityCurve", Hex(L"7E 20 00 01 01 05 00 00 00 01 00 00 00 7F") },
    };

    for (auto const& request : piano->Requests)
    {
        Log::Comment(request.Id.c_str());

        auto const message = catalog.FindMessage(request.Message);
        VERIFY_IS_NOT_NULL(message);

        // the way the form fills itself in from a request
        ci::FieldValues values{};

        for (auto const& field : message->Fields)
        {
            auto const given = request.Values.find(field.Id);

            if (given == request.Values.end())
            {
                continue;
            }

            uint32_t number{ 0 };

            if (field.Type == ci::FieldType::ProfileId || field.Type == ci::FieldType::Bytes)
            {
                values[field.Id] = Bytes(Hex(given->second));
            }
            else
            {
                VERIFY_IS_TRUE(ci::ParseCatalogNumber(given->second, number));
                values[field.Id] = Number(number);
            }
        }

        VERIFY_IS_TRUE(request.DeviceId.has_value());
        VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(*request.DeviceId));

        auto const payload = Encode(catalog, request.Message, values, ThisApp, SoundModule, *request.DeviceId);
        VERIFY_IS_GREATER_THAN(payload.size(), ci::CommonHeaderByteCount);

        auto const found = expected.find(request.Id);
        VERIFY_IS_TRUE(found != expected.end());
        VERIFY_IS_TRUE(std::vector<uint8_t>(payload.begin() + ci::CommonHeaderByteCount, payload.end()) == found->second);

        auto const decoded = ci::DecodeCapabilityInquiryMessage(catalog, payload);
        VerifyNoProblems(decoded);
        VERIFY_IS_TRUE(decoded.Definition == message);
        VerifyText(L"Piano", ci::DescribeFieldValue(catalog, decoded, *decoded.Find(L"profileId")).Meaning);
    }
}

// ---------------------------------------------------------------------------------- SysEx7 packets

void MidiCiCoreTests::AssemblerJoinsPackets()
{
    midiapp::MidiSystemExclusive7Assembler assembler{};
    std::vector<midiapp::AssembledSysEx7> finished{};

    // the Sound Module's reply to Discovery, as the service delivers it
    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 100, finished);
    AddWords(assembler, { 0x30263C48, 0x2E1D386D }, 101, finished);
    AddWords(assembler, { 0x30265100, 0x00410B00 }, 102, finished);
    AddWords(assembler, { 0x30260300, 0x01000000 }, 103, finished);
    AddWords(assembler, { 0x30261800, 0x08000000 }, 104, finished);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(finished.size()));
    AddWords(assembler, { 0x30310000, 0x00000000 }, 105, finished);

    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_TRUE(finished[0].Complete);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(finished[0].Problems.size()));
    VERIFY_ARE_EQUAL(6u, static_cast<uint32_t>(finished[0].Packets.size()));
    VERIFY_IS_TRUE(finished[0].Payload == Hex(L"7E 7F 0D 71 02 74 3C 48 2E 1D 38 6D 51 00 00 41 0B 00 03 00 01 00 00 00 18 00 08 00 00 00 00"));
    VERIFY_ARE_EQUAL(105ull, finished[0].Packets.back().Timestamp);

    // one packet that holds a whole message
    AddWords(assembler, { 0x31047E7F, 0x06010000 }, 200, finished);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(finished.size()));
    VERIFY_ARE_EQUAL(1, static_cast<int>(finished[1].Group));
    VERIFY_IS_TRUE(finished[1].Payload == Hex(L"7E 7F 06 01"));
}

void MidiCiCoreTests::AssemblerAllowsRealTimeInsideSysEx()
{
    midiapp::MidiSystemExclusive7Assembler assembler{};
    std::vector<midiapp::AssembledSysEx7> finished{};

    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 1, finished);
    AddWords(assembler, { 0x10F80000 }, 2, finished);   // timing clock, same group
    AddWords(assembler, { 0x30320102, 0x00000000 }, 3, finished);

    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_TRUE(finished[0].Complete);
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(finished[0].Problems.size()));
    VERIFY_ARE_EQUAL(8u, static_cast<uint32_t>(finished[0].Payload.size()));
}

void MidiCiCoreTests::AssemblerReportsInterruptions()
{
    midiapp::MidiSystemExclusive7Assembler assembler{};
    std::vector<midiapp::AssembledSysEx7> finished{};

    // a note on the same group ends the SysEx
    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 1, finished);
    AddWords(assembler, { 0x20903C40 }, 2, finished);

    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_FALSE(finished[0].Complete);
    VERIFY_IS_TRUE(finished[0].Problems[0].Kind == midiapp::SysEx7ProblemKind::Interrupted);

    // an end with no start
    AddWords(assembler, { 0x30320102, 0x00000000 }, 3, finished);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_TRUE(finished[1].Problems[0].Kind == midiapp::SysEx7ProblemKind::NoStart);

    // a start before the last one ended
    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 4, finished);
    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 5, finished);
    VERIFY_ARE_EQUAL(3u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_TRUE(finished[2].Problems[0].Kind == midiapp::SysEx7ProblemKind::StartedAgain);

    // flush hands back the one still open
    assembler.Flush(finished);
    VERIFY_ARE_EQUAL(4u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_FALSE(finished[3].Complete);
}

void MidiCiCoreTests::AssemblerKeepsGroupsApart()
{
    midiapp::MidiSystemExclusive7Assembler assembler{};
    std::vector<midiapp::AssembledSysEx7> finished{};

    AddWords(assembler, { 0x30167E7F, 0x0D710274 }, 1, finished);   // group 1 starts
    AddWords(assembler, { 0x32167E7F, 0x0D700201 }, 2, finished);   // group 3 starts
    AddWords(assembler, { 0x21903C40 }, 3, finished);               // a note on group 2
    AddWords(assembler, { 0xF0000000, 0, 0, 0 }, 4, finished);       // a stream message
    AddWords(assembler, { 0x32310500, 0x00000000 }, 5, finished);   // group 3 ends
    AddWords(assembler, { 0x30310600, 0x00000000 }, 6, finished);   // group 1 ends

    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(finished.size()));
    VERIFY_ARE_EQUAL(2, static_cast<int>(finished[0].Group));
    VERIFY_ARE_EQUAL(0, static_cast<int>(finished[1].Group));
    VERIFY_IS_TRUE(finished[0].Complete && finished[1].Complete);
    VERIFY_IS_TRUE(finished[0].Problems.empty() && finished[1].Problems.empty());
    VERIFY_ARE_EQUAL(0x05, static_cast<int>(finished[0].Payload.back()));
    VERIFY_ARE_EQUAL(0x06, static_cast<int>(finished[1].Payload.back()));
}

void MidiCiCoreTests::AssemblerStopsEndlessEmptyPackets()
{
    constexpr size_t maximumBytes{ 4 };
    auto const maximumPackets = midiapp::MidiSystemExclusive7Assembler::MaximumPacketsFor(maximumBytes);

    midiapp::MidiSystemExclusive7Assembler assembler{ maximumBytes };
    std::vector<midiapp::AssembledSysEx7> finished{};

    // a start, then continue packets that carry no bytes
    AddWords(assembler, { 0x30100000, 0x00000000 }, 1, finished);

    for (size_t i = 1; i < maximumPackets; i++)
    {
        AddWords(assembler, { 0x30200000, 0x00000000 }, 1 + i, finished);
    }

    // right up to the limit, still open
    VERIFY_ARE_EQUAL(0u, static_cast<uint32_t>(finished.size()));

    AddWords(assembler, { 0x30200000, 0x00000000 }, 100, finished);

    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(finished.size()));
    VERIFY_IS_FALSE(finished[0].Complete);
    VERIFY_ARE_EQUAL(static_cast<uint32_t>(maximumPackets), static_cast<uint32_t>(finished[0].Packets.size()));
    VERIFY_IS_TRUE(finished[0].Problems.back().Kind == midiapp::SysEx7ProblemKind::TooLong);
}

// -------------------------------------------------------------------------------- the conversation

void MidiCiCoreTests::ConversationPairsByRequestId()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    auto const first = conversation.Add(ci::MessageDirection::Sent, 0, 10,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(1, R"({"resource":"DeviceInfo"})"), ThisApp, SoundModule)), changed);
    auto const second = conversation.Add(ci::MessageDirection::Sent, 0, 11,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(2, R"({"resource":"ChannelList"})"), ThisApp, SoundModule)), changed);

    // replies come back the other way round
    auto const replyToSecond = conversation.Add(ci::MessageDirection::Received, 0, 12,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(2, R"({"status":200})", "[]"), SoundModule, ThisApp)), changed);
    auto const replyToFirst = conversation.Add(ci::MessageDirection::Received, 0, 13,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(1, R"({"status":200})", "{}"), SoundModule, ThisApp)), changed);

    VERIFY_IS_TRUE(conversation.Row(first)->Kind == ci::RowKind::Request);
    VERIFY_ARE_EQUAL(second, conversation.Row(replyToSecond)->Answers);
    VERIFY_ARE_EQUAL(first, conversation.Row(replyToFirst)->Answers);
    VERIFY_IS_TRUE(conversation.Row(first)->State == ci::RowState::Answered);
    VERIFY_IS_TRUE(conversation.Row(replyToFirst)->State == ci::RowState::Done);

    // a reply to another app's request isn't ours to pair
    auto const stray = conversation.Add(ci::MessageDirection::Received, 0, 14,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(1, R"({"status":200})"), SoundModule, 0x01F4A2C9)), changed);
    VERIFY_IS_TRUE(conversation.Row(stray)->Kind == ci::RowKind::Unasked);

    // not MIDI-CI at all
    VERIFY_ARE_EQUAL(0u, conversation.Add(ci::MessageDirection::Received, 0, 15, SysEx(Hex(L"7E 7F 06 02 7D 01 00 02 00 01 00 00 00")), changed));
}

void MidiCiCoreTests::ConversationJoinsChunksAndFindsGaps()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    auto const request = conversation.Add(ci::MessageDirection::Sent, 0, 10,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(3, R"({"resource":"ProgramList"})"), ThisApp, SoundModule)), changed);

    auto const reply = conversation.Add(ci::MessageDirection::Received, 0, 11,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(3, R"({"status":200})", "[{\"title\":", 3, 1), SoundModule, ThisApp)), changed);
    VERIFY_IS_TRUE(conversation.Row(reply)->State == ci::RowState::Waiting);

    VERIFY_ARE_EQUAL(reply, conversation.Add(ci::MessageDirection::Received, 0, 12,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(3, "", "\"Piano\"", 3, 2), SoundModule, ThisApp)), changed));
    VERIFY_ARE_EQUAL(reply, conversation.Add(ci::MessageDirection::Received, 0, 13,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(3, "", "}]", 3, 3), SoundModule, ThisApp)), changed));

    auto const& row = *conversation.Row(reply);
    VERIFY_IS_TRUE(row.State == ci::RowState::Done);
    VERIFY_ARE_EQUAL(3u, static_cast<uint32_t>(row.Messages.size()));
    VERIFY_IS_TRUE(row.MissingChunks.empty());
    VERIFY_IS_TRUE(conversation.JoinedBody(row) == Ascii(R"([{"title":"Piano"}])"));
    VerifyText(L"{\"status\":200}", conversation.HeaderText(row));
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(conversation.Row(request)->Replies.size()));

    // a reply that skips chunk 2
    conversation.Add(ci::MessageDirection::Sent, 0, 20,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(4, R"({"resource":"ProgramList"})"), ThisApp, SoundModule)), changed);
    auto const gappy = conversation.Add(ci::MessageDirection::Received, 0, 21,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(4, R"({"status":200})", "[", 3, 1), SoundModule, ThisApp)), changed);
    VERIFY_ARE_EQUAL(gappy, conversation.Add(ci::MessageDirection::Received, 0, 22,
        SysEx(Encode(catalog, L"PropertyGetDataInquiryReply", PropertyValues(4, "", "]", 3, 3), SoundModule, ThisApp)), changed));

    auto const& gap = *conversation.Row(gappy);
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(gap.MissingChunks.size()));
    VERIFY_ARE_EQUAL(2, static_cast<int>(gap.MissingChunks[0]));
    VERIFY_IS_TRUE(gap.State == ci::RowState::Waiting);

    changed.clear();
    conversation.Expire(1000, 100, changed);
    VERIFY_IS_TRUE(conversation.Row(gappy)->State == ci::RowState::Incomplete);
}

void MidiCiCoreTests::ConversationCollectsBroadcastReplies()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    ci::FieldValues identity{};
    identity[L"manufacturer"] = Bytes({ 0x00, 0x00, 0x41 });
    identity[L"family"] = Number(11);
    identity[L"model"] = Number(6);
    identity[L"softwareRevision"] = Bytes({ 1, 0, 0, 0 });
    identity[L"maxSysExSize"] = Number(4096);

    auto const discovery = conversation.Add(ci::MessageDirection::Sent, 0, 10, SysEx(Encode(catalog, L"Discovery", identity, ThisApp, ci::BroadcastMuid)), changed);

    auto const one = conversation.Add(ci::MessageDirection::Received, 0, 11, SysEx(Encode(catalog, L"DiscoveryReply", identity, SoundModule, ThisApp)), changed);
    auto const two = conversation.Add(ci::MessageDirection::Received, 0, 12, SysEx(Encode(catalog, L"DiscoveryReply", identity, 0x01F4A2C9, ThisApp)), changed);

    VERIFY_ARE_EQUAL(discovery, conversation.Row(one)->Answers);
    VERIFY_ARE_EQUAL(discovery, conversation.Row(two)->Answers);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(conversation.Row(discovery)->Replies.size()));

    // another app's Discovery, which nothing here sent
    auto const theirs = conversation.Add(ci::MessageDirection::Received, 0, 13, SysEx(Encode(catalog, L"Discovery", identity, 0x01F4A2C9, ci::BroadcastMuid)), changed);
    VERIFY_IS_TRUE(conversation.Row(theirs)->Kind == ci::RowKind::Request);
    VERIFY_IS_TRUE(conversation.Row(theirs)->Direction == ci::MessageDirection::Received);
}

void MidiCiCoreTests::ConversationTimesOutUnansweredRequests()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    auto const silent = conversation.Add(ci::MessageDirection::Sent, 0, 1000, SysEx(Encode(catalog, L"ProcessInquiryCapabilities", {}, ThisApp, SoundModule)), changed);
    auto const answered = conversation.Add(ci::MessageDirection::Sent, 0, 1000, SysEx(Encode(catalog, L"EndpointInquiry", {}, ThisApp, SoundModule)), changed);

    ci::FieldValues information{};
    information[L"status"] = Number(0);
    information[L"information"] = Bytes(Ascii("SN123"));
    conversation.Add(ci::MessageDirection::Received, 0, 1001, SysEx(Encode(catalog, L"EndpointInquiryReply", information, SoundModule, ThisApp)), changed);

    changed.clear();
    conversation.Expire(1050, 100, changed);
    VERIFY_IS_TRUE(changed.empty());

    conversation.Expire(1200, 100, changed);
    VERIFY_IS_TRUE(conversation.Row(silent)->State == ci::RowState::NoReply);
    VERIFY_IS_TRUE(conversation.Row(answered)->State == ci::RowState::Done);
    VERIFY_ARE_EQUAL(2u, static_cast<uint32_t>(changed.size()));
}

void MidiCiCoreTests::ConversationGuessesForOldNak()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    auto const request = conversation.Add(ci::MessageDirection::Sent, 0, 10,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(7, R"({"resource":"X-Waveforms"})"), ThisApp, SoundModule, 0x7F, 1)), changed);

    // a format 1 NAK is just the header
    auto const nak = conversation.Add(ci::MessageDirection::Received, 0, 11, SysEx(Encode(catalog, L"Nak", {}, SoundModule, ThisApp, 0x7F, 1)), changed);

    VERIFY_ARE_EQUAL(request, conversation.Row(nak)->Answers);
    VERIFY_IS_TRUE(conversation.Row(nak)->Guessed);

    // a format 2 NAK names what it answers, so it isn't a guess, and a wrong name doesn't match
    ci::FieldValues wrong{};
    wrong[L"originalSubId2"] = Number(0x36);
    wrong[L"statusCode"] = Number(0x01);
    wrong[L"statusData"] = Number(0);
    wrong[L"details"] = Bytes({ 7, 0, 0, 0, 0 });
    wrong[L"text"] = Bytes({});

    auto const request2 = conversation.Add(ci::MessageDirection::Sent, 0, 20,
        SysEx(Encode(catalog, L"PropertyGetDataInquiry", PropertyValues(8, R"({"resource":"X-Waveforms"})"), ThisApp, SoundModule)), changed);
    auto const mismatched = conversation.Add(ci::MessageDirection::Received, 0, 21, SysEx(Encode(catalog, L"Nak", wrong, SoundModule, ThisApp)), changed);
    VERIFY_IS_TRUE(conversation.Row(mismatched)->Kind == ci::RowKind::Unasked);

    wrong[L"originalSubId2"] = Number(0x34);
    wrong[L"details"] = Bytes({ 8, 0, 0, 0, 0 });
    auto const matched = conversation.Add(ci::MessageDirection::Received, 0, 22, SysEx(Encode(catalog, L"Nak", wrong, SoundModule, ThisApp)), changed);
    VERIFY_ARE_EQUAL(request2, conversation.Row(matched)->Answers);
    VERIFY_IS_FALSE(conversation.Row(matched)->Guessed);
}

void MidiCiCoreTests::ConversationPairsProfileSpecificDataWithItself()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};

    // Profile Specific Data is one message for both directions. A Piano Get goes out, and the curve comes back in it.
    ci::FieldValues get{};
    get[L"profileId"] = Bytes(std::vector<uint8_t>(std::begin(PianoProfile), std::end(PianoProfile)));
    get[L"data"] = Bytes({ 0x01, 0x00, 0x00, 0x00, 0x7F });

    auto ask = [&](uint64_t timestamp)
    {
        return conversation.Add(ci::MessageDirection::Sent, 0, timestamp, SysEx(Encode(catalog, L"ProfileSpecificData", get, ThisApp, SoundModule, 0x00)), changed);
    };

    auto answer = [&](uint64_t timestamp)
    {
        return conversation.Add(ci::MessageDirection::Received, 0, timestamp,
            SysEx(ProfileData(native::MessageType::ProfileSpecificData, PianoProfile, DeclaredCurve(0x01, { 0x0000, 0xFFFF }))), changed);
    };

    // data from the device before anything was asked isn't a request this app could answer
    auto const unprompted = answer(10);
    VERIFY_IS_TRUE(conversation.Row(unprompted)->Kind == ci::RowKind::Unasked);
    VERIFY_IS_TRUE(conversation.Row(unprompted)->State == ci::RowState::Done);

    // what this app sends is a request, and it isn't an answer to that
    auto const request = ask(20);
    VERIFY_IS_TRUE(conversation.Row(request)->Kind == ci::RowKind::Request);
    VERIFY_IS_TRUE(conversation.Row(request)->State == ci::RowState::Waiting);
    VERIFY_ARE_EQUAL(0u, conversation.Row(request)->Answers);

    // another device's data isn't ours to pair
    auto const stranger = conversation.Add(ci::MessageDirection::Received, 0, 21,
        SysEx(Encode(catalog, L"ProfileSpecificData", get, 0x01F4A2C9, ThisApp, 0x00)), changed);
    VERIFY_IS_TRUE(conversation.Row(stranger)->Kind == ci::RowKind::Unasked);

    // the device's data that follows is the answer, the first time
    auto const reply = answer(22);
    VERIFY_IS_TRUE(conversation.Row(reply)->Kind == ci::RowKind::Reply);
    VERIFY_ARE_EQUAL(request, conversation.Row(reply)->Answers);
    VERIFY_IS_TRUE(conversation.Row(reply)->State == ci::RowState::Done);
    VERIFY_IS_TRUE(conversation.Row(request)->State == ci::RowState::Answered);

    // a second one is something nobody asked for
    auto const extra = answer(23);
    VERIFY_IS_TRUE(conversation.Row(extra)->Kind == ci::RowKind::Unasked);
    VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(conversation.Row(request)->Replies.size()));

    // and a Get nobody answers still runs out of time
    auto const silent = ask(30);
    changed.clear();
    conversation.Expire(1000, 100, changed);
    VERIFY_IS_TRUE(conversation.Row(silent)->State == ci::RowState::NoReply);
    VERIFY_IS_TRUE(conversation.Row(request)->State == ci::RowState::Done);
    VERIFY_IS_TRUE(conversation.Row(unprompted)->State == ci::RowState::Done);
}

// --------------------------------------------------------------------------- Save for MIDI Patchbay

void MidiCiCoreTests::PatchbayExportUsesTheNewestRepliesAndJoinsPages()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};
    auto const profile = [&](uint8_t address, bool enabled)
    {
        ci::FieldValues values{};
        auto& list = values[enabled ? L"enabled" : L"disabled"];
        list.IsList = true;
        list.Items.push_back(Bytes({ 0x7E, 0x21, 0x00, 0x01, 0x01 }));
        conversation.Add(ci::MessageDirection::Received, 0, conversation.Messages().size() + 1,
            SysEx(Encode(catalog, L"ProfileInquiryReply", values, SoundModule, ThisApp, address)), changed);
    };
    profile(15, true);
    profile(ci::DeviceIdGroup, true);
    profile(15, false);

    CaptureProperty(catalog, conversation, 1, R"({"resource":"ResourceList"})", "[]");
    CaptureProperty(catalog, conversation, 2, R"({"resource":"DeviceInfo"})", R"({"model":"Caf\u00e9","modelId":[1,2]})");
    CaptureProperty(catalog, conversation, 3, R"({"resource":"X-List","resId":"a","offset":0,"limit":1})", "[0]");
    CaptureProperty(catalog, conversation, 4, R"({"resource":"X-List","resId":"a","offset":1,"limit":1})", "[2]");
    CaptureProperty(catalog, conversation, 5, R"({"resource":"X-List","resId":"a","offset":0,"limit":1})", "[1]");
    CaptureProperty(catalog, conversation, 6, R"({"resource":"X-List","resId":"a","offset":0,"limit":1})", "", R"({"status":404})");

    std::vector<ci::CiFileProblem> problems{};
    std::string bytes{};
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    auto const document = ci::ReadCiDocument(bytes, problems);
    VERIFY_IS_TRUE(document.has_value());
    VERIFY_IS_TRUE(problems.empty());
    VERIFY_ARE_EQUAL(size_t{ 2 }, document->Profiles.size());
    auto const& channel = document->Profiles[0];
    VERIFY_IS_TRUE(channel.Target == ci::CiProfileTarget::Channel && channel.Channel == 15 && !channel.Enabled);
    VERIFY_IS_TRUE(channel.Name == L"Default Control Change Mapping");
    VERIFY_IS_TRUE(document->Profiles[1].Target == ci::CiProfileTarget::Group && document->Profiles[1].Enabled);
    VERIFY_IS_TRUE(document->DeviceInfo.has_value() && document->DeviceInfo->Model == "Caf\xC3\xA9");
    VERIFY_ARE_EQUAL(size_t{ 1 }, document->Resources.size());
    auto const& resource = document->Resources.front();
    VERIFY_IS_TRUE(resource.Name == "X-List" && resource.ResourceId == "a" && resource.Json == "[1,2]");

    CaptureProperty(catalog, conversation, 7, R"({"resource":"X-Data"})", "not JSON");
    VERIFY_IS_FALSE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_IS_TRUE(bytes.empty());
    VERIFY_IS_TRUE(!problems.empty() && problems.front().Kind == ci::CiFileProblemKind::BadResource);
}

void MidiCiCoreTests::PatchbayExportFollowsProfileChanges()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};
    auto const receive = [&](std::wstring_view message, ci::FieldValues const& values, uint32_t destination)
    {
        auto const payload = Encode(catalog, message, values, SoundModule, destination, 3);
        VerifyNoProblems(ci::DecodeCapabilityInquiryMessage(catalog, payload));
        conversation.Add(ci::MessageDirection::Received, 0, conversation.Messages().size() + 1, SysEx(payload), changed);
    };

    // A new list replaces the previous one at this address, including entries no longer offered.
    auto const profile = Bytes({ 125, 1, 2, 3, 4 });
    ci::FieldValue list{};
    list.IsList = true;
    list.Items = { profile, Bytes({ 125, 1, 2, 3, 5 }) };
    receive(L"ProfileInquiryReply", { { L"enabled", list } }, ThisApp);
    list.Items = { profile };
    receive(L"ProfileInquiryReply", { { L"disabled", list } }, ThisApp);
    receive(L"ProfileEnabledReport", { { L"profileId", profile }, { L"channelCount", Number(3) } }, ci::BroadcastMuid);
    for (uint8_t value = 1; value <= 2; ++value)
    {
        receive(L"ProfileDetailsInquiryReply",
            { { L"profileId", profile }, { L"target", Number(64) }, { L"data", Bytes({ value, 127 }) } }, ThisApp);
    }

    std::vector<ci::CiFileProblem> problems{};
    std::string bytes{};
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    auto document = ci::ReadCiDocument(bytes, problems);
    VERIFY_IS_TRUE(document && problems.empty());
    VERIFY_ARE_EQUAL(size_t{ 1 }, document->Profiles.size());
    auto const& captured = document->Profiles.front();
    VERIFY_IS_TRUE(captured.Enabled && captured.Channel == 3 && captured.ChannelCount == 3);
    VERIFY_ARE_EQUAL(size_t{ 1 }, captured.Details.size());
    VERIFY_IS_TRUE(captured.Details[0].Target == 64 && captured.Details[0].Data == std::vector<uint8_t>({ 2, 127 }));

    receive(L"ProfileDisabledReport", { { L"profileId", profile }, { L"channelCount", Number(3) } }, ci::BroadcastMuid);
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    document = ci::ReadCiDocument(bytes, problems);
    VERIFY_IS_TRUE(document && document->Profiles.size() == 1 && !document->Profiles[0].Enabled);
    VERIFY_IS_TRUE(document->Profiles[0].ChannelCount == 3 && document->Profiles[0].Details.size() == 1);

    receive(L"ProfileRemovedReport", { { L"profileId", profile } }, ci::BroadcastMuid);
    receive(L"ProfileDetailsInquiryReply",
        { { L"profileId", profile }, { L"target", Number(64) }, { L"data", Bytes({ 3 }) } }, ThisApp);
    VERIFY_IS_FALSE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Kind == ci::CiFileProblemKind::Empty);
    receive(L"ProfileAddedReport", { { L"profileId", profile } }, ci::BroadcastMuid);
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    document = ci::ReadCiDocument(bytes, problems);
    VERIFY_IS_TRUE(document && document->Profiles.size() == 1);
    VERIFY_IS_TRUE(!document->Profiles[0].Enabled && document->Profiles[0].Details.empty());
}

void MidiCiCoreTests::PatchbayExportDoesNotShiftOrRepeatListItems()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<ci::CiFileProblem> problems{};
    std::string bytes{};
    auto const save = [&]() { return midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems); };
    constexpr char reply[] = R"({"status":200,"totalCount":3})";
    CaptureProperty(catalog, conversation, 1, R"({"resource":"X-List","offset":0,"limit":1})", "[1]", reply);
    CaptureProperty(catalog, conversation, 2, R"({"resource":"X-List","offset":2,"limit":1})", "[3]", reply);
    VERIFY_IS_FALSE(save());
    VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Kind == ci::CiFileProblemKind::BadResource);

    CaptureProperty(catalog, conversation, 3, R"({"resource":"X-List","offset":1,"limit":1})", "[2]", reply);
    VERIFY_IS_TRUE(save());
    VERIFY_IS_TRUE(ci::ReadCiDocument(bytes, problems)->Resources.at(0).Json == "[1,2,3]");

    // After a complete reply, no page of the old list belongs in the file.
    CaptureProperty(catalog, conversation, 4, R"({"resource":"X-List"})", "[4]");
    VERIFY_IS_TRUE(save());
    VERIFY_IS_TRUE(ci::ReadCiDocument(bytes, problems)->Resources.at(0).Json == "[4]");
    CaptureProperty(catalog, conversation, 5, R"({"resource":"X-List","offset":0,"limit":1})", "[5]", reply);
    VERIFY_IS_FALSE(save());
    VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Kind == ci::CiFileProblemKind::BadResource);

    // A device that didn't give a total still can't give two items the same position.
    conversation.Clear();
    CaptureProperty(catalog, conversation, 1, R"({"resource":"X-List","offset":0,"limit":2})", "[1,2]");
    CaptureProperty(catalog, conversation, 2, R"({"resource":"X-List","offset":1,"limit":2})", "[2,3]");
    VERIFY_IS_FALSE(save());
    VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Key == L"offset");
}

void MidiCiCoreTests::PatchbayExportDoesNotTruncateLists()
{
    auto const catalog = LoadBuiltIn();
    ci::MidiCapabilityInquiryConversation conversation{ catalog };
    std::vector<uint32_t> changed{};
    std::vector<ci::CiFileProblem> problems{};
    std::string bytes{};
    ci::FieldValues values{};
    auto& list = values[L"enabled"];
    list.IsList = true;
    for (uint8_t i = 0; i < 64; ++i) list.Items.push_back(Bytes({ 125, 0, 0, 0, i }));
    conversation.Add(ci::MessageDirection::Received, 0, 1,
        SysEx(Encode(catalog, L"ProfileInquiryReply", values, SoundModule, ThisApp)), changed);
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_ARE_EQUAL(size_t{ 64 }, ci::ReadCiDocument(bytes, problems)->Profiles.size());

    list.Items.push_back(Bytes({ 125, 0, 0, 0, 64 }));
    conversation.Add(ci::MessageDirection::Received, 0, 2,
        SysEx(Encode(catalog, L"ProfileInquiryReply", values, SoundModule, ThisApp)), changed);
    VERIFY_IS_FALSE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_IS_TRUE(bytes.empty());
    VERIFY_IS_TRUE(!problems.empty() && problems.front().Kind == ci::CiFileProblemKind::TooMany &&
        problems.front().Section == ci::CiFileSection::Profiles);

    // Unlike two replies to repeated inquiries, a duplicate in one reply is a mistake.
    conversation.Clear();
    list.Items = { Bytes({ 125, 0, 0, 0, 1 }), Bytes({ 125, 0, 0, 0, 1 }) };
    conversation.Add(ci::MessageDirection::Received, 0, 1,
        SysEx(Encode(catalog, L"ProfileInquiryReply", values, SoundModule, ThisApp)), changed);
    VERIFY_IS_FALSE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Kind == ci::CiFileProblemKind::DuplicateProfile);

    conversation.Clear();
    for (uint8_t i = 1; i <= 64; ++i)
    {
        CaptureProperty(catalog, conversation, i, R"({"resource":"X-List","resId":")" + std::to_string(i) + R"("})", "[]");
    }
    VERIFY_IS_TRUE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_ARE_EQUAL(size_t{ 64 }, ci::ReadCiDocument(bytes, problems)->Resources.size());
    CaptureProperty(catalog, conversation, 65, R"({"resource":"ProgramList"})", "[]");
    VERIFY_IS_FALSE(midiexplorer::BuildPatchbayFile(conversation, catalog, SoundModule, bytes, problems));
    VERIFY_IS_TRUE(bytes.empty());
    VERIFY_IS_TRUE(!problems.empty() && problems.front().Kind == ci::CiFileProblemKind::TooMany &&
        problems.front().Section == ci::CiFileSection::Resources);
}

void MidiCiCoreTests::PatchbayEditorRejectsWhatTheReaderWouldSkip()
{
    std::vector<ci::CiFileProblem> problems{};
    std::string bytes{};
    VERIFY_IS_TRUE(ci::ValidateCiDocument(LR"({ "profiles": [ {"id":"7e00000000"} ] })", bytes, problems));
    VERIFY_IS_TRUE(bytes == R"({ "profiles": [ {"id":"7e00000000"} ] })");
    VERIFY_IS_TRUE(ci::ValidateCiDocument(LR"({"resources":[{"resource":"X-Value","data":null}]})", bytes, problems));
    VERIFY_IS_TRUE(ci::ReadCiDocument(bytes, problems)->Resources.at(0).Json == "null");

    // Each has another usable profile. A partial read is not permission to save.
    for (auto const* bad : {
        LR"({"id":[128,0,0,0,0]})",
        LR"({"id":"80 00 00 00 00"})",
        LR"({"id":[1,2,3,4,5.5]})",
        LR"({"id":"7E 00 00 00 00","enabled":false})",
        LR"({"id":"0102030405","name":123})",
        LR"({"id":"0102030405","target":"channel"})",
        LR"({"id":"0102030405","target":"group","channel":1})",
        LR"({"id":"0102030405","channel":16})",
        LR"({"id":"0102030405","channel":1,"channels":0})",
        LR"({"id":"0102030405","channel":1,"channels":17})",
        LR"({"id":"0102030405","enabled":1})",
        LR"({"id":"0102030405","enabled":null})",
        LR"({"id":"0102030405","details":[{"target":0,"data":[128]}]})",
        LR"({"id":"0102030405","details":[{"target":0,"data":[]},{"target":0,"data":[1]}]})",
        LR"({"id":"0102030405","extra":true})" })
    {
        auto const text = std::wstring{ LR"({"profiles":[{"id":[126,0,0,0,0]},)" } + bad + L"]}";
        VERIFY_IS_FALSE(ci::ValidateCiDocument(text, bytes, problems));
        VERIFY_IS_TRUE(bytes.empty() && !problems.empty());
        VERIFY_IS_TRUE(problems.front().Section == ci::CiFileSection::Profiles && problems.front().Index == 1);
    }

    for (auto const* text : {
        LR"({"profiles":[],"resources":[]})",
        LR"({"deviceInfo":{"model":1,"manufacturer":"Contoso"}})",
        LR"({"deviceInfo":[]})",
        LR"({"resources":[{"resource":"DeviceInfo","data":{}}]})",
        LR"({"resources":[{"resource":"X-List","resId":"\u00E9","data":[]}]})",
        LR"({"resources":[{"resource":"X-List","resId":3,"data":[]}]})",
        LR"({"resources":[{"resource":"X-List","data":[]},{"resource":"X-List","resId":"","data":[1]}]})",
        LR"({"profiles":{},"deviceInfo":{}})",
        LR"({"resources":{},"deviceInfo":{}})",
        LR"({"deviceInfo":{},"unknown":0})" })
    {
        VERIFY_IS_FALSE(ci::ValidateCiDocument(text, bytes, problems));
        VERIFY_IS_TRUE(bytes.empty() && !problems.empty());
    }
}

void MidiCiCoreTests::PatchbayWriterChecksEditsAtTheLimits()
{
    ci::CiDocument document{};
    auto& profile = document.Profiles.emplace_back();
    profile.Id = { 127, 1, 0, 0, 0 };
    for (uint8_t i = 0; i < 16; ++i) profile.Details.push_back({ i, {} });
    auto& data = profile.Details[0].Data;
    data.assign(512, 127);
    auto& info = document.DeviceInfo.emplace();
    info.Model.assign(128, 'a');
    auto& resource = document.Resources.emplace_back();
    resource.Name.assign(64, 'R');
    resource.ResourceId.assign(64, 'I');
    resource.Json = R"({"text":"\u00e9"})";

    std::string bytes{};
    std::vector<ci::CiFileProblem> problems{};
    VERIFY_IS_TRUE(ci::WriteCiDocument(document, bytes, problems));
    auto const reject = [&](ci::CiFileProblemKind kind)
    {
        VERIFY_IS_FALSE(ci::WriteCiDocument(document, bytes, problems));
        VERIFY_IS_TRUE(bytes.empty() && !problems.empty() && problems.front().Kind == kind);
    };
    profile.Id[0] = 128;
    reject(ci::CiFileProblemKind::BadProfile);
    profile.Id[0] = 127;
    data.push_back(1);
    reject(ci::CiFileProblemKind::BadProfile);
    data.pop_back();
    profile.Details.push_back({ 16, {} });
    reject(ci::CiFileProblemKind::BadProfile);
    profile.Details.pop_back();
    info.Model.push_back('a');
    reject(ci::CiFileProblemKind::BadDeviceInfo);
    info.Model.pop_back();
    resource.ResourceId.push_back('I');
    reject(ci::CiFileProblemKind::BadResource);
    resource.ResourceId.pop_back();
    resource.Json = "not JSON";
    reject(ci::CiFileProblemKind::BadResource);
    resource.Json = "\"\xFF\"";
    reject(ci::CiFileProblemKind::BadResource);
    resource.Json = "\"" + std::string(ci::MaximumCiResourceBytes - 7, 'a') + "\xC3\xA9\"";
    reject(ci::CiFileProblemKind::TooLarge);
}

// --------------------------------------------------------------------------- Property Exchange bodies

void MidiCiCoreTests::Mcoded7RoundTrips()
{
    std::vector<uint8_t> const data{ 0x81, 0x02, 0x83, 0x04, 0x05, 0x86, 0x07, 0xFF, 0x00, 0x80 };
    auto const encoded = ci::EncodeMcoded7(data);

    // a full group of seven, then a short group of three
    VERIFY_ARE_EQUAL(12u, static_cast<uint32_t>(encoded.size()));
    VERIFY_ARE_EQUAL(0x52, static_cast<int>(encoded[0]));   // 0 1 0 1 0 0 1 0: bytes 1, 3 and 6
    VERIFY_ARE_EQUAL(0x50, static_cast<int>(encoded[8]));   // 0 1 0 1 0 0 0 0: bytes 1 and 3 of the short group
    VERIFY_IS_TRUE(std::all_of(encoded.begin(), encoded.end(), [](uint8_t b) { return b < 0x80; }));

    std::vector<uint8_t> decoded{};
    VERIFY_IS_TRUE(ci::DecodeMcoded7(encoded, decoded));
    VERIFY_IS_TRUE(decoded == data);
}

void MidiCiCoreTests::AsciiJsonEscapesEverythingElse()
{
    auto const bytes = ci::ToAsciiJson(L"{\"title\":\"Caf\u00e9 \U0001F3B9\"}");
    std::string const text{ bytes.begin(), bytes.end() };

    VERIFY_IS_TRUE(text == "{\"title\":\"Caf\\u00e9 \\ud83c\\udfb9\"}");
}

void MidiCiCoreTests::PrettyJsonIndentStaysSmallWhenDeep()
{
    // a header can hold 16383 bytes; all of them [ must not format to hundreds of megabytes
    std::wstring const deep(16383, L'[');
    auto const pretty = ci::PrettyJson(deep);

    VERIFY_IS_LESS_THAN(pretty.size(), static_cast<size_t>(16383 * 40));
    VERIFY_IS_TRUE(pretty.find(std::wstring(34, L' ')) == std::wstring::npos);
}

void MidiCiCoreTests::PrettyJsonKeepsOrder()
{
    auto const pretty = ci::PrettyJson(L"{\"z\":1,\"a\":[1,2],\"m\":{},\"s\":\"x, {y}: \\\"q\\\"\"}");

    VerifyText(L"{\n  \"z\": 1,\n  \"a\": [1, 2],\n  \"m\": {},\n  \"s\": \"x, {y}: \\\"q\\\"\"\n}", pretty);

    // something nested, or too long for one line, still opens up
    auto const nested = ci::PrettyJson(L"[{\"x\":[1]},\"" + std::wstring(120, L'a') + L"\"]");
    VerifyText(L"[\n  {\n    \"x\": [1]\n  },\n  \"" + std::wstring(120, L'a') + L"\"\n]", nested);
}

void MidiCiCoreTests::PropertyEditModelRoundTrip()
{
    auto const catalog = LoadBuiltIn();
    auto const channels = catalog.FindResource(L"ChannelList");
    VERIFY_IS_NOT_NULL(channels);

    // the catalog's columns first, then a key only this body has
    winrt::Windows::Data::Json::JsonValue body{ nullptr };
    VERIFY_IS_TRUE(winrt::Windows::Data::Json::JsonValue::TryParse(LR"([{"title":"Lead","channel":1,"bankPC":[0,0,5],"muted":false,"note":"x"}])", body));

    ci::PropertyEditModel model{};
    VERIFY_IS_TRUE(ci::MakePropertyEditModel(channels, body, model));
    VERIFY_IS_TRUE(model.IsTable);
    VERIFY_ARE_EQUAL(1u, model.Rows.size());
    VerifyText(L"title", model.Columns[0].Path);
    VerifyText(L"muted", model.Columns[4].Path);
    VERIFY_IS_TRUE(model.Columns[4].Title.empty());

    // unchanged, it writes back what it read; programTitle was never there, so it stays out
    VerifyText(LR"([{"title":"Lead","channel":1,"bankPC":[0,0,5],"muted":false,"note":"x"}])", ci::PropertyEditModelJson(model));

    // a number that isn't one is kept as text; a new row reads what it's given
    model.Rows[0][1].Text = L"two";
    ci::AddPropertyEditRow(model);
    model.Rows[1][0].Text = L"Bass";
    model.Rows[1][1].Text = L"2";
    model.Rows[1][4].Text = L"true";
    VerifyText(LR"([{"title":"Lead","channel":"two","bankPC":[0,0,5],"muted":false,"note":"x"},{"title":"Bass","channel":2,"muted":true}])", ci::PropertyEditModelJson(model));

    // one object is one row
    VERIFY_IS_TRUE(winrt::Windows::Data::Json::JsonValue::TryParse(LR"({"serialNumber":"A1"})", body));
    VERIFY_IS_TRUE(ci::MakePropertyEditModel(catalog.FindResource(L"DeviceInfo"), body, model));
    VERIFY_IS_FALSE(model.IsTable);
    VerifyText(LR"({"serialNumber":"A1"})", ci::PropertyEditModelJson(model));

    // anything else is JSON only
    VERIFY_IS_TRUE(winrt::Windows::Data::Json::JsonValue::TryParse(LR"([1,2])", body));
    VERIFY_IS_FALSE(ci::MakePropertyEditModel(nullptr, body, model));
}

void MidiCiCoreTests::SubscriptionUpdateGetsReply()
{
    auto const catalog = LoadBuiltIn();
    constexpr uint32_t device{ 0x0123456 };
    constexpr uint32_t thisApp{ 0x0654321 };

    auto update = [&](std::string_view header, uint64_t count, uint64_t number, uint32_t to)
    {
        ci::FieldValues values{};
        values[L"requestId"] = Number(9);
        values[L"header"].Bytes = Ascii(header);
        values[L"chunkCount"] = Number(count);
        values[L"chunkNumber"] = Number(number);
        values[L"body"].Bytes = Ascii(R"({"x":1})");
        auto const payload = Encode(catalog, L"PropertySubscriptionInquiry", values, device, to);
        return ci::DecodeCapabilityInquiryMessage(catalog, payload);
    };

    // the last chunk of a change sent to this app gets status 200, with the same request ID
    auto const full = update(R"({"command":"full","subscribeId":"s1"})", 1, 1, thisApp);
    VERIFY_IS_TRUE(ci::NeedsSubscriptionReply(full, thisApp));

    std::vector<uint8_t> payload{};
    VERIFY_IS_TRUE(ci::BuildSubscriptionReply(catalog, full, thisApp, payload));

    auto const reply = ci::DecodeCapabilityInquiryMessage(catalog, payload);
    VerifyNoProblems(reply);
    VerifyText(L"PropertySubscriptionInquiryReply", reply.Definition->Id);
    VERIFY_ARE_EQUAL(thisApp, reply.SourceMuid);
    VERIFY_ARE_EQUAL(device, reply.DestinationMuid);
    VERIFY_ARE_EQUAL(9ull, reply.Number(L"requestId").value_or(0));
    VerifyText(L"{\"status\":200}", reply.Find(L"header")->Text);

    // a start sent to this app is refused, since it has nothing to subscribe to
    VERIFY_IS_TRUE(ci::BuildSubscriptionReply(catalog, update(R"({"command":"start","resource":"X"})", 1, 1, thisApp), thisApp, payload));
    VERIFY_IS_TRUE(ci::DecodeCapabilityInquiryMessage(catalog, payload).Find(L"header")->Text.starts_with(L"{\"status\":404"));

    // not yet: an earlier chunk, a chunk count of 0, another app, or a broadcast
    VERIFY_IS_FALSE(ci::NeedsSubscriptionReply(update(R"({"command":"full"})", 2, 1, thisApp), thisApp));
    VERIFY_IS_FALSE(ci::NeedsSubscriptionReply(update(R"({"command":"full"})", 0, 1, thisApp), thisApp));
    VERIFY_IS_FALSE(ci::NeedsSubscriptionReply(update(R"({"command":"full"})", 1, 1, 0x0111111), thisApp));
    VERIFY_IS_FALSE(ci::NeedsSubscriptionReply(update(R"({"command":"full"})", 1, 1, ci::BroadcastMuid), thisApp));
    VERIFY_IS_FALSE(ci::BuildSubscriptionReply(catalog, update(R"({"command":"full"})", 2, 1, thisApp), thisApp, payload));
}

void MidiCiCoreTests::BodyDecodesZlibMcoded7()
{
    // a zlib stream made the way a device would: header 78 9C, deflate data, Adler-32 high byte first
    auto const json = Ascii(R"({"title":"Piano 1","bankPC":[0,0,0],"title2":"Piano 1 again, Piano 1 again"})");

    std::vector<uint8_t> deflated{};
    midiapp::DeflateEncoder encoder{};
    VERIFY_IS_TRUE(encoder.Write(json.data(), json.size(), true, deflated));

    uint32_t a{ 1 };
    uint32_t b{ 0 };
    for (auto const value : json) { a = (a + value) % 65521; b = (b + a) % 65521; }
    uint32_t const adler{ (b << 16) | a };

    std::vector<uint8_t> zlib{ 0x78, 0x9C };
    zlib.insert(zlib.end(), deflated.begin(), deflated.end());
    for (int shift = 24; shift >= 0; shift -= 8) { zlib.push_back(static_cast<uint8_t>(adler >> shift)); }

    winrt::Windows::Data::Json::JsonObject header{ nullptr };
    VERIFY_IS_TRUE(winrt::Windows::Data::Json::JsonObject::TryParse(L"{\"status\":200,\"mutualEncoding\":\"zlib+Mcoded7\"}", header));

    auto const body = ci::DecodePropertyBody(header, ci::EncodeMcoded7(zlib));
    VERIFY_IS_TRUE(body.Encoding == ci::PropertyBodyEncoding::ZlibMcoded7);
    VERIFY_IS_TRUE(body.Decoded);
    VERIFY_IS_NOT_NULL(body.Json);
    VerifyText(LR"({"title":"Piano 1","bankPC":[0,0,0],"title2":"Piano 1 again, Piano 1 again"})", body.Text);

    // a wrong check value is refused, and the body is shown as it was sent
    zlib.back() ^= 0x01;
    auto const damaged = ci::DecodePropertyBody(header, ci::EncodeMcoded7(zlib));
    VERIFY_IS_FALSE(damaged.Decoded);
    VERIFY_IS_NULL(damaged.Json);
}

void MidiCiCoreTests::BodyDecodesNamedEncoding()
{
    winrt::Windows::Data::Json::JsonObject header{ nullptr };
    VERIFY_IS_TRUE(winrt::Windows::Data::Json::JsonObject::TryParse(L"{\"status\":200,\"mutualEncoding\":\"Mcoded7\"}", header));

    auto const encoded = ci::EncodeMcoded7(Ascii(R"({"x":1})"));
    auto const body = ci::DecodePropertyBody(header, encoded);

    VERIFY_IS_TRUE(body.Encoding == ci::PropertyBodyEncoding::Mcoded7);
    VERIFY_IS_TRUE(body.Decoded);
    VerifyText(L"{\"x\":1}", body.Text);
    VERIFY_IS_NOT_NULL(body.Json);

    auto const plain = ci::DecodePropertyBody(nullptr, Ascii("not json"));
    VERIFY_IS_TRUE(plain.Encoding == ci::PropertyBodyEncoding::Ascii);
    VERIFY_IS_NULL(plain.Json);
    VerifyText(L"not json", plain.Text);
}

// --------------------------------------------------------------------------------- manufacturer names

void MidiCiCoreTests::SysExIdListReadsShippedCopy()
{
    midiapp::MidiSysExIdList list{};
    VERIFY_IS_TRUE(list.Load(ReadUtf8(SourceRoot() / L"user-tools" / L"app-components" / L"midi-app-shared" / L"MidiSysExIds.json")));
    VERIFY_IS_GREATER_THAN(list.Count(), static_cast<size_t>(500));
    VERIFY_ARE_EQUAL(static_cast<size_t>(10), list.Retrieved().size());

    // MIDI-CI sends three bytes either way
    uint8_t const microsoft[]{ 0x00, 0x00, 0x41 };
    uint8_t const roland[]{ 0x41, 0x00, 0x00 };
    uint8_t const unassigned[]{ 0x00, 0x7F, 0x7F };

    VerifyText(L"Microsoft", list.NameFor(microsoft));
    VerifyText(L"Roland Corporation", list.NameFor(roland));
    VerifyText(L"", list.NameFor(unassigned));
    VERIFY_IS_FALSE(list.Load(L"{\"listFormat\":2,\"manufacturers\":[]}"));
    VERIFY_IS_TRUE(list.NameFor(microsoft) == L"Microsoft");
}

void MidiCiCoreTests::SysExIdTableParsesPageRows()
{
    std::wstring html{ L"<table><tbody><tr><td><strong>SysEx ID Number</strong></td><td><strong>Company Name</strong></td></tr>"
        L"<tr><td>00H</td><td>[Used for ID Extensions]</td></tr>"
        L"<tr>\n<td>01H</td>\n<td>Sequential Circuits</td>\n</tr>"
        L"<tr><td>40H to 5FH</td><td>[Assigned by AMEI]</td></tr>"
        L"<tr><td>00H 00H 1AH</td><td>Allen &amp; Heath  Brenell</td></tr>"
        L"<tr><td>00H 00H 2CH</td><td>Reserved</td></tr>"
        L"<tr><td>01H</td><td>A repeat is ignored</td></tr>" };

    for (int i = 0; i < 120; i++)
    {
        html += std::format(L"<tr><td>00H 21H {:02X}H</td><td>Company {}</td></tr>", i, i);
    }

    std::vector<midiapp::SysExIdEntry> entries{};
    VERIFY_IS_TRUE(midiapp::ParseSysExIdTable(html, entries));
    VERIFY_ARE_EQUAL(122u, static_cast<uint32_t>(entries.size()));
    VerifyText(L"01", entries[0].Id);
    VerifyText(L"Sequential Circuits", entries[0].Name);
    VerifyText(L"00 00 1A", entries[1].Id);
    VerifyText(L"Allen & Heath Brenell", entries[1].Name);

    // what the app writes, it can read back
    midiapp::MidiSysExIdList list{};
    VERIFY_IS_TRUE(list.Load(midiapp::SysExIdListToJson(entries, L"https://midi.org/sysexidtable", L"2026-12-06")));
    uint8_t const company5[]{ 0x00, 0x21, 0x05 };
    VerifyText(L"Company 5", list.NameFor(company5));

    // a page that has lost its table doesn't replace a good list
    VERIFY_IS_FALSE(midiapp::ParseSysExIdTable(L"<html><body>Sorry</body></html>", entries));
    VERIFY_IS_TRUE(entries.empty());
}
