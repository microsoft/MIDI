// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#pragma once

#include "UmpMessageFacts.h"

#include <span>

namespace midisequencer
{
    // A raw receive callback can carry several complete packets at the same timestamp.
    template<typename Receiver>
    bool VisitSourcePackets(_In_ std::span<uint32_t const> words, _In_ Receiver&& receive)
    {
        while (!words.empty())
        {
            auto const count = midiapp::UmpMessageFacts::WordCount(words.front());
            if (count == 0 || count > words.size())
            {
                return false;
            }
            receive(words.data(), count);
            words = words.subspan(count);
        }
        return true;
    }
}
