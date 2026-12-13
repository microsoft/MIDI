// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "ThirdPartyNoticesTests.h"

#include "ThirdPartyNotices.h"

#include <string>

using namespace WEX::Common;
using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace midisequencer;

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace
{
    void VerifyFails(_In_ std::string_view bytes, _In_ HRESULT expected)
    {
        auto const notices = DecodeThirdPartyNotices(bytes);
        VERIFY_ARE_EQUAL(expected, notices.Error);
        VERIFY_IS_TRUE(notices.Text.empty());
    }
}

void ThirdPartyNoticesTests::Utf8TextIsKeptWhole()
{
    // Copyright lines carry names and symbols from outside ASCII.
    auto const notices = DecodeThirdPartyNotices("Copyright \xC2\xA9 Bj\xC3\xB6rn \xE2\x9C\x93");
    VERIFY_ARE_EQUAL(S_OK, notices.Error);
    VERIFY_ARE_EQUAL(std::wstring{ L"Copyright \u00A9 Bj\u00F6rn \u2713" }, notices.Text);
}

void ThirdPartyNoticesTests::AByteOrderMarkIsSkipped()
{
    auto const notices = DecodeThirdPartyNotices("\xEF\xBB\xBFMIT License");
    VERIFY_ARE_EQUAL(S_OK, notices.Error);
    VERIFY_ARE_EQUAL(std::wstring{ L"MIT License" }, notices.Text);
}

void ThirdPartyNoticesTests::EveryLineBreakBecomesANewline()
{
    // Git can check the file out with either line ending, and a license file can mix them.
    auto const notices = DecodeThirdPartyNotices("a\r\nb\rc\nd\r\n\r\ne\r");
    VERIFY_ARE_EQUAL(S_OK, notices.Error);
    VERIFY_ARE_EQUAL(std::wstring{ L"a\nb\nc\nd\n\ne\n" }, notices.Text);
}

void ThirdPartyNoticesTests::BadInputIsAnErrorWithNoText()
{
    VerifyFails({}, HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    VerifyFails("\xEF\xBB\xBF", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    VerifyFails(std::string_view{ "MIT\0License", 11 }, HRESULT_FROM_WIN32(ERROR_INVALID_DATA));

    // A broken sequence anywhere fails the whole text rather than showing part of it.
    VerifyFails("Copyright \xC3\x28 2026", HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));
    VerifyFails("Truncated at the end \xE2\x9C", HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION));

    std::string const largest(MaximumThirdPartyNoticesBytes, 'a');
    auto const notices = DecodeThirdPartyNotices(largest);
    VERIFY_ARE_EQUAL(S_OK, notices.Error);
    VERIFY_ARE_EQUAL(MaximumThirdPartyNoticesBytes, notices.Text.size());

    VerifyFails(largest + "a", HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE));
}

void ThirdPartyNoticesTests::AMissingResourceIsAnError()
{
    // This test module carries no notices, so asking it for them has to fail, not return nothing.
    auto const notices = LoadThirdPartyNotices(reinterpret_cast<HMODULE>(&__ImageBase), 301);
    VERIFY_IS_TRUE(FAILED(notices.Error));
    VERIFY_IS_TRUE(notices.Text.empty());
    Log::Comment(String().Format(L"Error: 0x%08X", static_cast<unsigned int>(notices.Error)));
}
