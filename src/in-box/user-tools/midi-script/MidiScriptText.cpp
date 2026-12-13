// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptText.h"

namespace midiscript
{
    _Use_decl_annotations_
    std::wstring_view TextIdName(TextId id) noexcept
    {
        switch (id)
        {
        case TextId::AtLine: return L"AtLine";
        case TextId::ScriptTooBig: return L"ScriptTooBig";
        case TextId::ScriptNotUtf8: return L"ScriptNotUtf8";
        case TextId::RefusedSyntax: return L"RefusedSyntax";
        case TextId::MissingOnMessage: return L"MissingOnMessage";
        case TextId::TopLevelTooLong: return L"TopLevelTooLong";
        case TextId::CallTooLong: return L"CallTooLong";
        case TextId::OutOfMemory: return L"OutOfMemory";
        case TextId::DeclareTwice: return L"DeclareTwice";
        case TextId::DeclareOutsideTopLevel: return L"DeclareOutsideTopLevel";
        case TextId::DeclareNotObject: return L"DeclareNotObject";
        case TextId::DeclareUnknownSetting: return L"DeclareUnknownSetting";
        case TextId::DeclareNotInThisHost: return L"DeclareNotInThisHost";
        case TextId::DeclareNotBoolean: return L"DeclareNotBoolean";
        case TextId::DeclareOutputsNotList: return L"DeclareOutputsNotList";
        case TextId::DeclareOutputsCount: return L"DeclareOutputsCount";
        case TextId::DeclareOutputName: return L"DeclareOutputName";
        case TextId::DeclareOutputDuplicate: return L"DeclareOutputDuplicate";
        case TextId::NameNotThere: return L"NameNotThere";
        case TextId::FieldNotOnMessage: return L"FieldNotOnMessage";
        case TextId::ReadOnly: return L"ReadOnly";
        case TextId::NotANumber: return L"NotANumber";
        case TextId::NoSuchOutput: return L"NoSuchOutput";
        case TextId::NotAMessage: return L"NotAMessage";
        case TextId::BadArguments: return L"BadArguments";
        case TextId::VelocityOnNoteOff: return L"VelocityOnNoteOff";
        case TextId::ResetFailed: return L"ResetFailed";
        case TextId::InternalError: return L"InternalError";
        }

        return L"Unknown";
    }

    _Use_decl_annotations_
    std::wstring FormatText(std::wstring_view format, std::initializer_list<std::wstring_view> arguments)
    {
        std::wstring text{};
        text.reserve(format.size());

        for (size_t index = 0; index < format.size(); index++)
        {
            wchar_t const c = format[index];

            if (c == L'{' && index + 2 < format.size() && format[index + 1] >= L'0' && format[index + 1] <= L'9' && format[index + 2] == L'}')
            {
                size_t const argument = static_cast<size_t>(format[index + 1] - L'0');

                // A placeholder with no argument stays as it is, so the mistake shows.
                if (argument < arguments.size())
                {
                    text.append(*(arguments.begin() + argument));
                    index += 2;
                    continue;
                }
            }

            text.push_back(c);
        }

        return text;
    }

    _Use_decl_annotations_
    std::wstring MakeText(ITextProvider* provider, TextId id, std::initializer_list<std::wstring_view> arguments)
    {
        std::wstring format{};

        if (provider != nullptr)
        {
            format = provider->Text(id);
        }

        if (format.empty())
        {
            format.assign(TextIdName(id));

            for (size_t index = 0; index < arguments.size(); index++)
            {
                format.append(index == 0 ? L": {" : L", {");
                format.push_back(static_cast<wchar_t>(L'0' + index));
                format.push_back(L'}');
            }
        }

        return FormatText(format, arguments);
    }
}
