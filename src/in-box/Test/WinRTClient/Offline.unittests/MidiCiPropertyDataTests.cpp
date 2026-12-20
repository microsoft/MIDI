// Copyright (c) Microsoft Corporation.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services App API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================


#include "stdafx.h"
#include "MidiCiPropertyDataTests.h"
#include "Feature_Servicing_MIDICIApiGapClosure.h"

#include <string>
#include <vector>

#include "MidiCiMessage.h"
#include "MidiCiPropertyData.h"

namespace ci = winrt::Windows::Devices::Midi2::CapabilityInquiry;
namespace json = winrt::Windows::Data::Json;
namespace native = ::WindowsMidiServicesCapabilityInquiry;

namespace
{
    std::string EscapeJson(_In_ std::u16string const& text)
    {
        size_t length{ 0 };

        VERIFY_IS_TRUE(native::EscapeJsonTextToSevenBit(text.data(), text.size(), nullptr, 0, length));

        std::string result(length, '\0');
        size_t written{ 0 };

        VERIFY_IS_TRUE(native::EscapeJsonTextToSevenBit(text.data(), text.size(), result.data(), result.size(), written));
        VERIFY_ARE_EQUAL(written, length);

        return result;
    }

    std::string EscapeAck(
        _In_ std::u16string const& text,
        _In_ size_t const maximumByteCount)
    {
        std::string result(maximumByteCount, '\0');

        auto const written = native::EscapeAcknowledgmentMessageText(
            text.data(), text.size(), result.data(), result.size());

        VERIFY_IS_TRUE(written <= maximumByteCount);
        result.resize(written);

        return result;
    }

    std::u16string DecodeAck(_In_ std::string const& bytes)
    {
        std::u16string result(bytes.size(), u'\0');

        auto const written = native::DecodeAcknowledgmentMessageText(
            reinterpret_cast<uint8_t const*>(bytes.data()), bytes.size(), result.data(), result.size());

        result.resize(written);

        return result;
    }

    bool SameText(_In_ std::u16string const& left, _In_ std::u16string const& right)
    {
        return left == right;
    }

    bool AllSevenBit(_In_ std::string const& text)
    {
        for (auto const value : text)
        {
            if (static_cast<uint8_t>(value) >= 0x80)
            {
                return false;
            }
        }

        return true;
    }

    std::vector<std::wstring> ToList(_In_ winrt::Windows::Foundation::Collections::IVector<winrt::hstring> const& values)
    {
        std::vector<std::wstring> result{};

        for (auto const& value : values)
        {
            result.emplace_back(value.c_str());
        }

        return result;
    }
}


void MidiCiPropertyDataTests::TestNativeMcoded7MatchesSpecExample()
{
    // M2-103-UM section 6.1.7.
    uint8_t const data[]{ 0x80, 0x01, 0xFF };
    uint8_t encoded[4]{};
    size_t written{ 0 };

    size_t needed{ 0 };
    VERIFY_IS_TRUE(native::Mcoded7EncodedByteCount(sizeof(data), needed));
    VERIFY_ARE_EQUAL(needed, sizeof(encoded));

    VERIFY_IS_TRUE(native::EncodeMcoded7(data, sizeof(data), encoded, sizeof(encoded), written));
    VERIFY_ARE_EQUAL(written, sizeof(encoded));
    VERIFY_ARE_EQUAL(encoded[0], (uint8_t)0x50);
    VERIFY_ARE_EQUAL(encoded[1], (uint8_t)0x00);
    VERIFY_ARE_EQUAL(encoded[2], (uint8_t)0x01);
    VERIFY_ARE_EQUAL(encoded[3], (uint8_t)0x7F);

    uint8_t decoded[3]{};
    VERIFY_IS_TRUE(native::DecodeMcoded7(encoded, sizeof(encoded), decoded, sizeof(decoded), written));
    VERIFY_ARE_EQUAL(written, sizeof(decoded));
    VERIFY_ARE_EQUAL(decoded[0], (uint8_t)0x80);
    VERIFY_ARE_EQUAL(decoded[1], (uint8_t)0x01);
    VERIFY_ARE_EQUAL(decoded[2], (uint8_t)0xFF);

    // Too small a buffer writes nothing.
    uint8_t tooSmall[3]{};
    VERIFY_IS_FALSE(native::EncodeMcoded7(data, sizeof(data), tooSmall, sizeof(tooSmall), written));
}

void MidiCiPropertyDataTests::TestJsonTextEscapesToSevenBit()
{
    // M2-103-UM section 7.6: characters outside ASCII travel as \u escapes.
    VERIFY_IS_TRUE(
        EscapeJson(u"{\"name\":\"Caf\u00E9 Synth \u00FCber\"}") == std::string{ "{\"name\":\"Caf\\u00E9 Synth \\u00FCber\"}" });

    // A supplementary character becomes both halves of its surrogate pair.
    VERIFY_IS_TRUE(EscapeJson(u"\U0001F3B9") == std::string{ "\\uD83C\\uDFB9" });

    // ASCII, including existing escapes, is untouched.
    VERIFY_IS_TRUE(EscapeJson(u"{\"a\":\"\\n\"}") == std::string{ "{\"a\":\"\\n\"}" });

    VERIFY_IS_TRUE(EscapeJson(u"").empty());

    // A buffer that's too small writes nothing.
    std::u16string const text{ u"\u00E9" };
    char buffer[5]{};
    size_t length{ 99 };
    VERIFY_IS_FALSE(native::EscapeJsonTextToSevenBit(text.data(), text.size(), buffer, sizeof(buffer), length));
    VERIFY_ARE_EQUAL(length, (size_t)0);
}

void MidiCiPropertyDataTests::TestJsonStringSevenBitByteCount()
{
    auto const count = [](std::u16string const& text)
    {
        size_t result{ 99 };
        VERIFY_IS_TRUE(native::JsonStringSevenBitByteCount(text.data(), text.size(), result));
        return result;
    };

    // What the SDK sends: the JSON serializer's string escaping, then seven bit escaping. The two
    // quotes around the value aren't part of the message.
    auto const sent = [](std::u16string const& text)
    {
        winrt::hstring const value{ reinterpret_cast<wchar_t const*>(text.data()), static_cast<winrt::hstring::size_type>(text.size()) };
        auto const stringified = json::JsonValue::CreateStringValue(value).Stringify();
        std::u16string const quoted{ reinterpret_cast<char16_t const*>(stringified.c_str()), stringified.size() };
        VERIFY_IS_TRUE(quoted.size() >= 2);
        return EscapeJson(quoted).size() - 2;
    };

    VERIFY_ARE_EQUAL(count(std::u16string(512, u'a')), (size_t)512);
    VERIFY_ARE_EQUAL(count(std::u16string(511, u'a') + u"\u00E9"), (size_t)517);
    VERIFY_ARE_EQUAL(count(std::u16string(300, u'"')), (size_t)600);
    VERIFY_ARE_EQUAL(count(u""), (size_t)0);

    std::u16string const samples[]
    {
        std::u16string(512, u'a'),
        std::u16string(511, u'a') + u"\u00E9",
        std::u16string(300, u'"'),
        u"\\/\b\f\n\r\t",
        std::u16string{ u'\x01', u'\x1F', u'\x7F' },
        u"Caf\u00E9 \U0001F3B9",
    };

    for (auto const& sample : samples)
    {
        VERIFY_ARE_EQUAL(count(sample), sent(sample));
    }

    size_t unused{ 99 };
    VERIFY_IS_FALSE(native::JsonStringSevenBitByteCount(nullptr, 1, unused));
    VERIFY_ARE_EQUAL(unused, (size_t)0);
}

void MidiCiPropertyDataTests::TestAcknowledgmentTextEscapes()
{
    // M2-101-UM section 5.10.4.
    auto const escaped = EscapeAck(u"Accepted Beat \u266A", 100);

    VERIFY_IS_TRUE(escaped == std::string{ "Accepted Beat \\u266A" });
    VERIFY_IS_TRUE(AllSevenBit(escaped));

    VERIFY_IS_TRUE(EscapeAck(u"a\\b", 100) == std::string{ "a\\\\b" });
    VERIFY_IS_TRUE(EscapeAck(u"\U0001F3B9", 100) == std::string{ "\\uD83C\\uDFB9" });

    // Line feed is kept and the other control characters are left out.
    VERIFY_IS_TRUE(EscapeAck(u"one\ntwo\tthree\r", 100) == std::string{ "one\ntwothree" });
}

void MidiCiPropertyDataTests::TestAcknowledgmentTextTruncatesWholeCharacters()
{
    // An escape is never cut in half.
    VERIFY_IS_TRUE(EscapeAck(u"ab\u266A", 7) == std::string{ "ab" });
    VERIFY_IS_TRUE(EscapeAck(u"ab\u266A", 8) == std::string{ "ab\\u266A" });

    // Nor is a surrogate pair.
    VERIFY_IS_TRUE(EscapeAck(u"a\U0001F3B9", 12) == std::string{ "a" });
    VERIFY_IS_TRUE(EscapeAck(u"a\U0001F3B9", 13) == std::string{ "a\\uD83C\\uDFB9" });

    // Nor is an escaped backslash.
    VERIFY_IS_TRUE(EscapeAck(u"a\\", 2) == std::string{ "a" });

    VERIFY_IS_TRUE(EscapeAck(u"abc", 0).empty());
}

void MidiCiPropertyDataTests::TestAcknowledgmentTextDecodes()
{
    VERIFY_IS_TRUE(SameText(DecodeAck("Accepted Beat \\u266A"), u"Accepted Beat \u266A"));
    VERIFY_IS_TRUE(SameText(DecodeAck("Accepted Beat \\u266a"), u"Accepted Beat \u266A"));
    VERIFY_IS_TRUE(SameText(DecodeAck("\\uD83C\\uDFB9"), u"\U0001F3B9"));
    VERIFY_IS_TRUE(SameText(DecodeAck("a\\\\b\\/c\\\"d\\ne"), u"a\\b/c\"d\ne"));

    // A malformed escape is kept as it arrived.
    VERIFY_IS_TRUE(SameText(DecodeAck("\\u12G4"), u"\\u12G4"));
    VERIFY_IS_TRUE(SameText(DecodeAck("\\u12"), u"\\u12"));
    VERIFY_IS_TRUE(SameText(DecodeAck("\\q"), u"\\q"));

    // A high bit byte can't be read, and control characters other than line feed are left out.
    VERIFY_IS_TRUE(SameText(DecodeAck("a\xE9z"), u"a\uFFFDz"));
    VERIFY_IS_TRUE(SameText(DecodeAck("a\tb\\tc"), u"abc"));
}

void MidiCiPropertyDataTests::TestAcknowledgmentTextByteLimit()
{
    // F0 and F7 plus the fixed fields of an ACK or NAK.
    auto const overhead = native::AcknowledgmentFixedByteCount + 2;

    VERIFY_ARE_EQUAL(native::AcknowledgmentMessageTextByteLimit(0), (size_t)0);
    VERIFY_ARE_EQUAL(native::AcknowledgmentMessageTextByteLimit(overhead), (size_t)0);
    VERIFY_ARE_EQUAL(native::AcknowledgmentMessageTextByteLimit(overhead + 1), (size_t)1);

    // The minimum every Property Exchange device accepts.
    VERIFY_ARE_EQUAL(native::AcknowledgmentMessageTextByteLimit(512), (size_t)(512 - overhead));

    // The length field is fourteen bits.
    VERIFY_ARE_EQUAL(native::AcknowledgmentMessageTextByteLimit(SIZE_MAX), (size_t)0x3FFF);

    // A NAK with text of exactly the limit fits in the declared size.
    std::vector<uint8_t> text(native::AcknowledgmentMessageTextByteLimit(512), 'x');
    std::vector<uint8_t> buffer(1024);
    native::AcknowledgmentFields fields{};

    auto const size = native::BuildAcknowledgment(
        native::MessageType::Nak, 0x7F, 1, 2, fields, text.data(), (uint16_t)text.size(), buffer.data(), buffer.size());

    VERIFY_ARE_EQUAL(size + 2, (size_t)512);
}

void MidiCiPropertyDataTests::TestResourceMediaDefaults()
{
    auto const json = native::ResourceMediaDefaultsFor("DeviceInfo");
    VERIFY_IS_TRUE(std::string{ json.MediaType } == std::string{ "application/json" });
    VERIFY_IS_TRUE(std::string{ json.Encoding } == std::string{ "ASCII" });

    // M2-111-UM section 3.4.
    auto const state = native::ResourceMediaDefaultsFor("State");
    VERIFY_IS_TRUE(std::string{ state.MediaType } == std::string{ "application/octet-stream" });
    VERIFY_IS_TRUE(std::string{ state.Encoding } == std::string{ "Mcoded7" });

    // Only an exact match.
    VERIFY_IS_TRUE(std::string{ native::ResourceMediaDefaultsFor("StateList").MediaType } == std::string{ "application/json" });
    VERIFY_IS_TRUE(std::string{ native::ResourceMediaDefaultsFor("Stat").MediaType } == std::string{ "application/json" });
    VERIFY_IS_TRUE(std::string{ native::ResourceMediaDefaultsFor("state").MediaType } == std::string{ "application/json" });
    VERIFY_IS_TRUE(std::string{ native::ResourceMediaDefaultsFor(nullptr).MediaType } == std::string{ "application/json" });
}

void MidiCiPropertyDataTests::TestReplyStatusClasses()
{
    VERIFY_IS_TRUE(native::IsSuccessfulPropertyExchangeReplyStatus(200));
    VERIFY_IS_TRUE(native::IsSuccessfulPropertyExchangeReplyStatus(201));

    // Defined, but not success.
    VERIFY_IS_TRUE(native::IsDefinedPropertyExchangeReplyStatus(341));
    VERIFY_IS_FALSE(native::IsSuccessfulPropertyExchangeReplyStatus(341));
    VERIFY_IS_TRUE(native::IsDefinedPropertyExchangeReplyStatus(404));
    VERIFY_IS_FALSE(native::IsSuccessfulPropertyExchangeReplyStatus(404));

    // In the 200 range but not defined.
    VERIFY_IS_FALSE(native::IsDefinedPropertyExchangeReplyStatus(202));
    VERIFY_IS_FALSE(native::IsSuccessfulPropertyExchangeReplyStatus(202));
    VERIFY_IS_FALSE(native::IsDefinedPropertyExchangeReplyStatus(0));
    VERIFY_IS_FALSE(native::IsDefinedPropertyExchangeReplyStatus(-200));
}

void MidiCiPropertyDataTests::TestNakTextRoundTripsThroughEscapes()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    for (auto const& text : { winrt::hstring{ L"Accepted Beat \u266A" }, winrt::hstring{ L"Ressource indisponible\u00E9" }, winrt::hstring{ L"C:\\path \U0001F3B9" } })
    {
        auto const messages = ci::MidiCapabilityInquiryMessageBuilder::BuildNak(
            0,
            MidiGroup((uint8_t)0),
            0x7F,
            ci::MidiUniqueId(1000),
            ci::MidiUniqueId(2000),
            ci::MidiCapabilityInquiryMessageType::PropertyGetDataInquiry,
            0x01,
            0x00,
            nullptr,
            text);

        VERIFY_IS_TRUE(messages.Size() > 0);

        auto const decoded = ci::MidiCapabilityInquiryMessage::FromUmpMessages(messages);

        VERIFY_IS_NOT_NULL(decoded);
        VERIFY_IS_TRUE(decoded.IsValid());
        VERIFY_ARE_EQUAL(decoded.StatusMessage(), text);
    }
}

void MidiCiPropertyDataTests::TestResourceListEntryDefaults()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    ci::MidiResourceListEntry entry{ L"DeviceInfo" };

    VERIFY_IS_TRUE(ToList(entry.MediaTypes()) == std::vector<std::wstring>{ L"application/json" });
    VERIFY_IS_TRUE(ToList(entry.Encodings()) == std::vector<std::wstring>{ L"ASCII" });

    ci::MidiResourceListEntry state{ L"State" };

    VERIFY_IS_TRUE(ToList(state.MediaTypes()) == std::vector<std::wstring>{ L"application/octet-stream" });
    VERIFY_IS_TRUE(ToList(state.Encodings()) == std::vector<std::wstring>{ L"Mcoded7" });
}

void MidiCiPropertyDataTests::TestResourceListEntryReadsDefaultsWhenAbsent()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    auto const absent = ci::MidiResourceListEntry::FromJson(json::JsonObject::Parse(L"{\"resource\":\"X-Patch\"}"));

    VERIFY_IS_NOT_NULL(absent);
    VERIFY_IS_TRUE(ToList(absent.MediaTypes()) == std::vector<std::wstring>{ L"application/json" });
    VERIFY_IS_TRUE(ToList(absent.Encodings()) == std::vector<std::wstring>{ L"ASCII" });

    auto const state = ci::MidiResourceListEntry::FromJson(json::JsonObject::Parse(L"{\"resource\":\"State\"}"));

    VERIFY_IS_NOT_NULL(state);
    VERIFY_IS_TRUE(ToList(state.MediaTypes()) == std::vector<std::wstring>{ L"application/octet-stream" });
    VERIFY_IS_TRUE(ToList(state.Encodings()) == std::vector<std::wstring>{ L"Mcoded7" });

    // A value that is there is read as it is. A wrong type isn't the same as leaving it out.
    auto const wrongType = ci::MidiResourceListEntry::FromJson(
        json::JsonObject::Parse(L"{\"resource\":\"X-Patch\",\"mediaTypes\":\"application/json\",\"encodings\":[]}"));

    VERIFY_IS_NOT_NULL(wrongType);
    VERIFY_ARE_EQUAL(wrongType.MediaTypes().Size(), 0u);
    VERIFY_ARE_EQUAL(wrongType.Encodings().Size(), 0u);

    auto const declared = ci::MidiResourceListEntry::FromJson(
        json::JsonObject::Parse(L"{\"resource\":\"X-Patch\",\"encodings\":[\"ASCII\",\"Mcoded7\"]}"));

    VERIFY_IS_TRUE(ToList(declared.Encodings()) == (std::vector<std::wstring>{ L"ASCII", L"Mcoded7" }));
}

void MidiCiPropertyDataTests::TestResourceListEntryOmitsDefaultOnlyArrays()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    ci::MidiResourceListEntry entry{ L"X-Patch" };

    auto const plain = entry.GetJson();
    VERIFY_IS_FALSE(plain.HasKey(L"mediaTypes"));
    VERIFY_IS_FALSE(plain.HasKey(L"encodings"));

    entry.Encodings().Append(L"Mcoded7");

    auto const withMcoded7 = entry.GetJson();
    VERIFY_IS_FALSE(withMcoded7.HasKey(L"mediaTypes"));
    VERIFY_IS_TRUE(withMcoded7.HasKey(L"encodings"));
    VERIFY_ARE_EQUAL(withMcoded7.GetNamedArray(L"encodings").Size(), 2u);

    // State's default is different, so a JSON default has to be written for it.
    ci::MidiResourceListEntry state{ L"State" };
    state.MediaTypes().Clear();
    state.MediaTypes().Append(L"application/json");

    auto const stateJson = state.GetJson();
    VERIFY_IS_TRUE(stateJson.HasKey(L"mediaTypes"));
    VERIFY_IS_FALSE(stateJson.HasKey(L"encodings"));

    // An empty list isn't written, so it reads back as the default.
    entry.MediaTypes().Clear();
    auto const reread = ci::MidiResourceListEntry::FromJson(entry.GetJson());
    VERIFY_IS_TRUE(ToList(reread.MediaTypes()) == (std::vector<std::wstring>{ L"application/json" }));
}

void MidiCiPropertyDataTests::TestDeviceInfoAlwaysWritesStrings()
{
    if (!Feature_Servicing_MIDICIApiGapClosure::IsEnabled())
    {
        LOG_OUTPUT(L"Feature_Servicing_MIDICIApiGapClosure is disabled. Skipping.");
        return;
    }

    // M2-105-UM: manufacturer, family, model and version are required.
    ci::MidiDeviceInfo info{};

    auto const empty = info.GetJson();

    for (auto const key : { L"manufacturer", L"family", L"model", L"version" })
    {
        VERIFY_IS_TRUE(empty.HasKey(key));
        VERIFY_ARE_EQUAL((int)empty.Lookup(key).ValueType(), (int)json::JsonValueType::String);
        VERIFY_ARE_EQUAL(empty.GetNamedString(key), winrt::hstring{});
    }

    info.Manufacturer(L"Contoso \u00C9");
    info.Version(L"1.0");

    auto const filled = info.GetJson();
    VERIFY_ARE_EQUAL(filled.GetNamedString(L"manufacturer"), winrt::hstring{ L"Contoso \u00C9" });
    VERIFY_ARE_EQUAL(filled.GetNamedString(L"family"), winrt::hstring{});
    VERIFY_ARE_EQUAL(filled.GetNamedString(L"version"), winrt::hstring{ L"1.0" });
}

void MidiCiPropertyDataTests::TestMediaTypesMatchIgnoresCase()
{
    auto const match = [](std::wstring const& first, std::wstring const& second)
    {
        return native::MediaTypesMatch(first.c_str(), first.size(), second.c_str(), second.size());
    };

    VERIFY_IS_TRUE(match(L"application/json", L"application/json"));
    VERIFY_IS_TRUE(match(L"Application/JSON", L"application/json"));
    VERIFY_IS_TRUE(match(L"application/json", L"APPLICATION/JSON"));
    VERIFY_IS_FALSE(match(L"application/json", L"application/jsonx"));
    VERIFY_IS_FALSE(match(L"application/json", L"application/octet-stream"));
    VERIFY_IS_FALSE(match(L"", L"application/json"));
    VERIFY_IS_TRUE(match(L"", L""));
}

void MidiCiPropertyDataTests::TestJsonPointerTokens()
{
    auto const decode = [](std::wstring const& token, std::wstring& decoded)
    {
        decoded.assign(token.size() + 1, L'\0');
        size_t written{ 0 };

        if (!native::DecodeJsonPointerToken(token.c_str(), token.size(), decoded.data(), decoded.size(), &written))
        {
            return false;
        }

        decoded.resize(written);
        return true;
    };

    std::wstring decoded{};

    VERIFY_IS_TRUE(decode(L"volume", decoded));
    VERIFY_ARE_EQUAL(decoded, std::wstring{ L"volume" });
    VERIFY_IS_TRUE(decode(L"a~1b", decoded));
    VERIFY_ARE_EQUAL(decoded, std::wstring{ L"a/b" });
    VERIFY_IS_TRUE(decode(L"m~0n", decoded));
    VERIFY_ARE_EQUAL(decoded, std::wstring{ L"m~n" });

    // ~01 is ~ then 1, not /.
    VERIFY_IS_TRUE(decode(L"~01", decoded));
    VERIFY_ARE_EQUAL(decoded, std::wstring{ L"~1" });

    VERIFY_IS_TRUE(decode(L"", decoded));
    VERIFY_ARE_EQUAL(decoded, std::wstring{});

    VERIFY_IS_FALSE(decode(L"a~", decoded));
    VERIFY_IS_FALSE(decode(L"a~2", decoded));

    auto const index = [](std::wstring const& token, uint32_t& value)
    {
        return native::TryParseJsonPointerArrayIndex(token.c_str(), token.size(), &value);
    };

    uint32_t value{ 0 };

    VERIFY_IS_TRUE(index(L"0", value));
    VERIFY_ARE_EQUAL(value, 0u);
    VERIFY_IS_TRUE(index(L"12", value));
    VERIFY_ARE_EQUAL(value, 12u);
    VERIFY_IS_FALSE(index(L"01", value));
    VERIFY_IS_FALSE(index(L"-", value));
    VERIFY_IS_FALSE(index(L"", value));
    VERIFY_IS_FALSE(index(L"1a", value));
    VERIFY_IS_FALSE(index(L"1234567890", value));
}