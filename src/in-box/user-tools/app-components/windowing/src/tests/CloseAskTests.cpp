// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// Tests for asking panes whether they may close (CloseAsk.h).

#include "pch.h"

#include "CloseAsk.h"

using namespace docking;

namespace
{
    // A pane that answers when the test says so, and remembers that it was asked.
    struct LaterPane
    {
        int asked = 0;
        CloseAnswer answer;

        CloseQuestion Question()
        {
            return [this](PaneId const&, CloseAnswer a) { asked++; answer = std::move(a); };
        }
    };

    CloseQuestion Says(_In_ bool yes, _In_opt_ int* asked = nullptr)
    {
        return [yes, asked](PaneId const&, CloseAnswer a) { if (asked) { (*asked)++; } a(yes); };
    }
}

class CloseAskTests : public WEX::TestClass<CloseAskTests>
{
public:
    TEST_CLASS(CloseAskTests);

    TEST_METHOD(NoQuestionsMeansYesAtOnce)
    {
        CloseAsker asker;
        std::optional<bool> result;
        VERIFY_IS_TRUE(asker.Ask({ { L"a", nullptr }, { L"b", nullptr } }, [&](bool yes) { result = yes; }));
        VERIFY_IS_TRUE(result.has_value() && *result);
        VERIFY_IS_FALSE(asker.Asking(L"a"));
    }

    TEST_METHOD(AsksInOrderAndStopsAtTheFirstNo)
    {
        CloseAsker asker;
        int first = 0;
        int second = 0;
        int third = 0;
        std::optional<bool> result;
        VERIFY_IS_TRUE(asker.Ask({ { L"a", Says(true, &first) }, { L"b", Says(false, &second) }, { L"c", Says(true, &third) } }, [&](bool yes) { result = yes; }));
        VERIFY_ARE_EQUAL(1, first);
        VERIFY_ARE_EQUAL(1, second);
        VERIFY_ARE_EQUAL(0, third);
        VERIFY_IS_TRUE(result.has_value() && !*result);
        VERIFY_IS_FALSE(asker.Asking(L"a"));
    }

    TEST_METHOD(WaitsForALaterAnswer)
    {
        CloseAsker asker;
        LaterPane a;
        LaterPane b;
        std::optional<bool> result;
        VERIFY_IS_TRUE(asker.Ask({ { L"a", a.Question() }, { L"b", b.Question() } }, [&](bool yes) { result = yes; }));
        VERIFY_ARE_EQUAL(1, a.asked);
        VERIFY_ARE_EQUAL(0, b.asked);
        VERIFY_IS_TRUE(asker.Asking(L"a"));
        VERIFY_IS_TRUE(asker.Asking(L"b"));
        VERIFY_IS_FALSE(result.has_value());

        a.answer(true);
        VERIFY_ARE_EQUAL(1, b.asked);
        VERIFY_IS_FALSE(result.has_value());

        b.answer(true);
        VERIFY_IS_TRUE(result.has_value() && *result);
        VERIFY_IS_FALSE(asker.Asking(L"a"));
        VERIFY_IS_FALSE(asker.Asking(L"b"));
    }

    TEST_METHOD(ASecondCloseWhileAskingIsIgnored)
    {
        CloseAsker asker;
        LaterPane a;
        int results = 0;
        VERIFY_IS_TRUE(asker.Ask({ { L"a", a.Question() } }, [&](bool) { results++; }));
        VERIFY_IS_FALSE(asker.Ask({ { L"a", a.Question() } }, [&](bool) { results++; }));
        VERIFY_IS_FALSE(asker.Ask({ { L"x", Says(true) }, { L"a", a.Question() } }, [&](bool) { results++; }));
        VERIFY_ARE_EQUAL(1, a.asked);

        a.answer(false);
        VERIFY_ARE_EQUAL(1, results);

        // Asked again after the answer.
        VERIFY_IS_TRUE(asker.Ask({ { L"a", a.Question() } }, [&](bool) { results++; }));
        VERIFY_ARE_EQUAL(2, a.asked);
    }

    TEST_METHOD(OnlyTheFirstAnswerCounts)
    {
        CloseAsker asker;
        LaterPane a;
        std::vector<bool> results;
        asker.Ask({ { L"a", a.Question() } }, [&](bool yes) { results.push_back(yes); });
        auto answer = a.answer;
        answer(false);
        answer(true);
        VERIFY_ARE_EQUAL(size_t(1), results.size());
        VERIFY_IS_FALSE(results[0]);
    }

    TEST_METHOD(AnswersAfterTheAskerIsGoneDoNothing)
    {
        LaterPane a;
        bool called = false;
        {
            CloseAsker asker;
            asker.Ask({ { L"a", a.Question() } }, [&](bool) { called = true; });
        }
        a.answer(true);
        VERIFY_IS_FALSE(called);
    }
};
