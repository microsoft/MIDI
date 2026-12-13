// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "VelocityValuesTests.h"
#include "VelocityValues.h"
#include "SequenceModel.h"

#include <format>
#include <limits>
#include <string>
#include <vector>

using namespace WEX::Common;
using namespace WEX::TestExecution;
using namespace midisequencer;
using midiapp::ValueDisplayScale;
using midiapp::valuedisplay::DisplayFormat;

namespace
{
    // A fixed region, so the answers don't depend on this PC's settings.
    constexpr wchar_t TestLocale[] = L"en-US";

    // Stands in for the shared setting and the registry. Each call is written down in order, and
    // no real setting is read or changed.
    struct FakeMove
    {
        std::vector<std::wstring> Calls{};
        HRESULT ScaleResult{ S_OK };
        HRESULT PlacesResult{ S_OK };
        HRESULT DeleteResult{ S_OK };

        OldValueFormatMove Move()
        {
            OldValueFormatMove move{};
            move.SetOverride = [this](ValueDisplayScale scale)
            {
                Calls.push_back(scale == ValueDisplayScale::Raw ? L"Raw values"
                    : scale == ValueDisplayScale::SevenBit ? L"0-127" : L"0-100%");
                return ScaleResult;
            };
            move.SetOverrideDecimalPlaces = [this](int32_t places)
            {
                Calls.push_back(std::format(L"{} places", places));
                return PlacesResult;
            };
            move.DeleteOld = [this]()
            {
                Calls.push_back(L"delete ValuesAs");
                return DeleteResult;
            };
            return move;
        }

        std::wstring Joined() const
        {
            std::wstring joined{};

            for (auto const& call : Calls)
            {
                joined += joined.empty() ? call : L", " + call;
            }

            return joined;
        }
    };

    // What moving a saved Value format does, call by call, when every save works.
    std::wstring Moved(_In_ std::optional<uint32_t> saved, _In_ bool hasOverride)
    {
        FakeMove fake{};
        VERIFY_SUCCEEDED(MoveOldValueFormat(saved, hasOverride, fake.Move()));
        return fake.Joined();
    }

    std::wstring Shown(_In_ uint32_t raw, _In_ uint32_t maximum, _In_ ValueDisplayScale scale, _In_ int32_t decimals)
    {
        return ShowHighResolutionValue(raw, maximum, DisplayFormat{ scale, decimals }, TestLocale).Number;
    }
}

void VelocityValuesTests::OldValueFormatMovesToTheSharedSetting()
{
    // MIDI 2.0 showed the count. MIDI 1.0 showed whole steps from 0 to 127, so it keeps no
    // decimal places. Percent follows the default's decimal places.
    VERIFY_ARE_EQUAL(std::wstring{ L"Raw values, delete ValuesAs" }, Moved(0u, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"0 places, 0-127, delete ValuesAs" }, Moved(1u, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"0-100%, delete ValuesAs" }, Moved(2u, false));
}

void VelocityValuesTests::ChoiceAlreadyMadeWinsOverOldValueFormat()
{
    // The old value still goes, or a later "Use default" would bring it back.
    VERIFY_ARE_EQUAL(std::wstring{ L"delete ValuesAs" }, Moved(0u, true));
    VERIFY_ARE_EQUAL(std::wstring{ L"delete ValuesAs" }, Moved(1u, true));
    VERIFY_ARE_EQUAL(std::wstring{ L"delete ValuesAs" }, Moved(2u, true));
}

void VelocityValuesTests::MissingOrUnknownOldValueFormatMovesNothing()
{
    // Without an old value the app follows the shared default, and nothing is written.
    VERIFY_ARE_EQUAL(std::wstring{}, Moved(std::nullopt, false));
    VERIFY_ARE_EQUAL(std::wstring{}, Moved(std::nullopt, true));

    // A number that was never a choice, or a value of another type, has nothing to keep.
    VERIFY_ARE_EQUAL(std::wstring{ L"delete ValuesAs" }, Moved(3u, false));
    VERIFY_ARE_EQUAL(std::wstring{ L"delete ValuesAs" }, Moved(UINT32_MAX, false));
}

void VelocityValuesTests::FailedMoveKeepsOldValueFormat()
{
    // The old value stays until everything it moves is saved, so the next start tries again.
    {
        FakeMove fake{};
        fake.ScaleResult = E_ACCESSDENIED;
        VERIFY_ARE_EQUAL(E_ACCESSDENIED, MoveOldValueFormat(2u, false, fake.Move()));
        VERIFY_ARE_EQUAL(std::wstring{ L"0-100%" }, fake.Joined());
    }

    // MIDI 1.0 saves its decimal places first. If the range then isn't saved, the next start
    // finds no choice made in this app and moves both again.
    {
        FakeMove fake{};
        fake.PlacesResult = E_ACCESSDENIED;
        VERIFY_ARE_EQUAL(E_ACCESSDENIED, MoveOldValueFormat(1u, false, fake.Move()));
        VERIFY_ARE_EQUAL(std::wstring{ L"0 places" }, fake.Joined());
    }
    {
        FakeMove fake{};
        fake.ScaleResult = E_ACCESSDENIED;
        VERIFY_ARE_EQUAL(E_ACCESSDENIED, MoveOldValueFormat(1u, false, fake.Move()));
        VERIFY_ARE_EQUAL(std::wstring{ L"0 places, 0-127" }, fake.Joined());
    }

    // A deletion that fails is reported. The next start finds the choice made and only deletes.
    {
        FakeMove fake{};
        fake.DeleteResult = E_ACCESSDENIED;
        VERIFY_ARE_EQUAL(E_ACCESSDENIED, MoveOldValueFormat(0u, false, fake.Move()));
        VERIFY_ARE_EQUAL(std::wstring{ L"Raw values, delete ValuesAs" }, fake.Joined());
    }

    VERIFY_ARE_EQUAL(E_INVALIDARG, MoveOldValueFormat(0u, false, OldValueFormatMove{}));
}

void VelocityValuesTests::VelocityShowsInEachRange()
{
    // A velocity of 40,000 out of 65,535.
    auto const raw = ShowHighResolutionValue(40000, VelocityMaximum, DisplayFormat{ ValueDisplayScale::Raw, 2 }, TestLocale);
    VERIFY_ARE_EQUAL(std::wstring{ L"40,000" }, raw.Number);
    VERIFY_IS_FALSE(raw.PercentSign);

    auto const sevenBit = ShowHighResolutionValue(40000, VelocityMaximum, DisplayFormat{ ValueDisplayScale::SevenBit, 2 }, TestLocale);
    VERIFY_ARE_EQUAL(std::wstring{ L"77.52" }, sevenBit.Number);
    VERIFY_IS_FALSE(sevenBit.PercentSign);

    auto const percent = ShowHighResolutionValue(40000, VelocityMaximum, DisplayFormat{ ValueDisplayScale::Percent, 2 }, TestLocale);
    VERIFY_ARE_EQUAL(std::wstring{ L"61.04" }, percent.Number);
    VERIFY_IS_TRUE(percent.PercentSign);

    // The decimal places follow the choice. The old MIDI 1.0 choice moves to 0-127 with none.
    VERIFY_ARE_EQUAL(std::wstring{ L"78" }, Shown(40000, VelocityMaximum, ValueDisplayScale::SevenBit, 0));
    VERIFY_ARE_EQUAL(std::wstring{ L"61.0361" }, Shown(40000, VelocityMaximum, ValueDisplayScale::Percent, 4));

    // The loudest velocity, and a count past it, which shows as the loudest instead of failing.
    VERIFY_ARE_EQUAL(std::wstring{ L"65,535" }, Shown(65535, VelocityMaximum, ValueDisplayScale::Raw, 2));
    VERIFY_ARE_EQUAL(std::wstring{ L"100.00" }, Shown(70000, VelocityMaximum, ValueDisplayScale::Percent, 2));
}

void VelocityValuesTests::SevenBitValueIsAlwaysWhole()
{
    // A value only 7 bits wide is a whole number from 0 to 127 with no percent sign, whatever
    // range and decimal places are chosen.
    for (auto const scale : { ValueDisplayScale::SevenBit, ValueDisplayScale::Percent, ValueDisplayScale::Raw })
    {
        auto const shown = ShowHighResolutionValue(100, 127, DisplayFormat{ scale, 4 }, TestLocale);
        VERIFY_ARE_EQUAL(std::wstring{ L"100" }, shown.Number);
        VERIFY_IS_FALSE(shown.PercentSign);
    }
}

void VelocityValuesTests::VelocityBoxWorksInTheShownUnit()
{
    DisplayFormat const raw{ ValueDisplayScale::Raw, 2 };
    DisplayFormat const sevenBit{ ValueDisplayScale::SevenBit, 0 };
    DisplayFormat const percent{ ValueDisplayScale::Percent, 2 };

    auto const rawBox = VelocityBoxFor(raw);
    VERIFY_ARE_EQUAL(1.0, rawBox.Minimum);
    VERIFY_ARE_EQUAL(65535.0, rawBox.Maximum);
    VERIFY_ARE_EQUAL(0, rawBox.Decimals);

    auto const percentBox = VelocityBoxFor(percent);
    VERIFY_ARE_EQUAL(0.0, percentBox.Minimum);
    VERIFY_ARE_EQUAL(100.0, percentBox.Maximum);
    VERIFY_ARE_EQUAL(2, percentBox.Decimals);

    VERIFY_ARE_EQUAL(127.0, VelocityBoxFor(sevenBit).Maximum);
    VERIFY_ARE_EQUAL(4, VelocityBoxFor(DisplayFormat{ ValueDisplayScale::Percent, 9 }).Decimals);

    // The box shows what the note details show.
    VERIFY_ARE_EQUAL(40000.0, ShownVelocity(40000, raw));
    VERIFY_ARE_EQUAL(61.04, ShownVelocity(40000, percent));
    VERIFY_ARE_EQUAL(78.0, ShownVelocity(40000, sevenBit));

    // Only an edit converts. 61.04 typed back would be 40,003, so a velocity that's only shown
    // has to keep its count.
    VERIFY_ARE_EQUAL(uint16_t{ 40003 }, VelocityFromShown(61.04, percent));
    VERIFY_ARE_EQUAL(uint16_t{ 40000 }, VelocityFromShown(40000.0, raw));

    // Never below the quietest velocity, a count of 1, and never above the loudest.
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, VelocityFromShown(0.0, percent));
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, VelocityFromShown(0.0, raw));
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, VelocityFromShown(250.0, percent));
    VERIFY_ARE_EQUAL(uint16_t{ 65535 }, VelocityFromShown(70000.0, raw));
    VERIFY_ARE_EQUAL(uint16_t{ 1 }, VelocityFromShown(std::numeric_limits<double>::quiet_NaN(), percent));

    // A whole number typed in 0-127 plays as that MIDI 1.0 velocity, and shows as itself.
    for (uint32_t typed = 1; typed <= 127; ++typed)
    {
        auto const velocity = VelocityFromShown(static_cast<double>(typed), sevenBit);
        VERIFY_ARE_EQUAL(typed, ScaleDown(velocity, 16, 7));
        VERIFY_ARE_EQUAL(static_cast<double>(typed), ShownVelocity(velocity, sevenBit));
    }
}
