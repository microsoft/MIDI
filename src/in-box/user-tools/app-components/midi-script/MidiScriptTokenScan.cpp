// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include "MidiScriptTokenScan.h"

#include <array>

namespace midiscript
{
    namespace
    {
        constexpr uint32_t LineSeparator{ 0x2028 };
        constexpr uint32_t ParagraphSeparator{ 0x2029 };
        constexpr uint32_t NotACodePoint{ 0xFFFFFFFF };

        // What the token before this one was. It decides whether "function" starts a
        // declaration and whether "*" starts a generator method.
        enum class Previous : uint8_t
        {
            Start,
            Value,          // a name, number, string, template, ), ] or }
            Operator,       // something that has to be followed by a value
            Semicolon,
            OpenBrace,
            Comma,
            Static,
            Function,
        };

        bool IsAsciiIdentifierStart(_In_ char c) noexcept
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
        }

        bool IsAsciiIdentifierPart(_In_ char c) noexcept
        {
            return IsAsciiIdentifierStart(c) || (c >= '0' && c <= '9');
        }

        bool IsDigit(_In_ char c) noexcept
        {
            return c >= '0' && c <= '9';
        }

        bool IsHexDigit(_In_ char c) noexcept
        {
            return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        }

        uint32_t HexValue(_In_ char c) noexcept
        {
            if (IsDigit(c))
            {
                return static_cast<uint32_t>(c - '0');
            }

            return static_cast<uint32_t>((c | 0x20) - 'a' + 10);
        }

        // JavaScript's white space outside ASCII (the Zs category, plus BOM and NBSP).
        bool IsUnicodeSpace(_In_ uint32_t c) noexcept
        {
            return c == 0x00A0 || c == 0xFEFF || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
                c == 0x202F || c == 0x205F || c == 0x3000;
        }

        void AppendUtf8(_Inout_ std::string& text, _In_ uint32_t c)
        {
            if (c < 0x80)
            {
                text.push_back(static_cast<char>(c));
            }
            else if (c < 0x800)
            {
                text.push_back(static_cast<char>(0xC0 | (c >> 6)));
                text.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
            else if (c < 0x10000)
            {
                text.push_back(static_cast<char>(0xE0 | (c >> 12)));
                text.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
            else
            {
                text.push_back(static_cast<char>(0xF0 | (c >> 18)));
                text.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }

        class Scanner
        {
        public:
            explicit Scanner(_In_ std::string_view text) noexcept : m_text(text) {}

            TokenScanResult Run()
            {
                SkipShebang();

                while (m_position < m_text.size() && m_result.Refused.empty())
                {
                    Next();
                }

                return std::move(m_result);
            }

        private:
            std::string_view m_text;
            size_t m_position{ 0 };
            uint32_t m_line{ 1 };
            bool m_lineBreak{ false };
            Previous m_previous{ Previous::Start };
            bool m_afterDot{ false };
            bool m_functionStartsDeclaration{ false };
            uint32_t m_depth{ 0 };

            // The depth each open ${ in a template literal started at.
            std::vector<uint32_t> m_templates{};

            TokenScanResult m_result{};

            char At(_In_ size_t offset) const noexcept
            {
                size_t const index = m_position + offset;
                return index < m_text.size() ? m_text[index] : '\0';
            }

            // The code point at the current position, and how many bytes it takes.
            uint32_t DecodeAt(_In_ size_t position, _Out_ size_t& length) const noexcept
            {
                length = 1;

                auto const byte = [&](size_t offset) noexcept -> uint32_t
                {
                    return position + offset < m_text.size() ? static_cast<uint8_t>(m_text[position + offset]) : 0u;
                };

                uint32_t const first = byte(0);

                if (first < 0x80)
                {
                    return first;
                }

                size_t count = 0;
                uint32_t value = 0;

                if ((first & 0xE0) == 0xC0)
                {
                    count = 2;
                    value = first & 0x1F;
                }
                else if ((first & 0xF0) == 0xE0)
                {
                    count = 3;
                    value = first & 0x0F;
                }
                else if ((first & 0xF8) == 0xF0)
                {
                    count = 4;
                    value = first & 0x07;
                }
                else
                {
                    return NotACodePoint;
                }

                for (size_t index = 1; index < count; index++)
                {
                    uint32_t const next = byte(index);

                    if ((next & 0xC0) != 0x80)
                    {
                        return NotACodePoint;
                    }

                    value = (value << 6) | (next & 0x3F);
                }

                length = count;
                return value;
            }

            void Refuse(_In_ std::string_view token, _In_ uint32_t line)
            {
                m_result.Refused.assign(token);
                m_result.Line = line;
            }

            void SetPrevious(_In_ Previous previous) noexcept
            {
                m_previous = previous;
                m_afterDot = false;
                m_lineBreak = false;
            }

            void SkipShebang() noexcept
            {
                if (At(0) == '#' && At(1) == '!')
                {
                    SkipLineComment();
                }
            }

            void SkipLineComment() noexcept
            {
                while (m_position < m_text.size())
                {
                    char const c = m_text[m_position];

                    if (c == '\n' || c == '\r')
                    {
                        return;
                    }

                    size_t length = 1;
                    uint32_t const code = DecodeAt(m_position, length);

                    if (code == LineSeparator || code == ParagraphSeparator)
                    {
                        return;
                    }

                    m_position += length;
                }
            }

            void SkipBlockComment() noexcept
            {
                m_position += 2;

                while (m_position < m_text.size())
                {
                    char const c = m_text[m_position];

                    if (c == '*' && At(1) == '/')
                    {
                        m_position += 2;
                        return;
                    }

                    if (c == '\n')
                    {
                        m_line++;
                        m_lineBreak = true;
                        m_position++;
                        continue;
                    }

                    if (c == '\r')
                    {
                        m_lineBreak = true;
                        m_position++;
                        continue;
                    }

                    size_t length = 1;
                    uint32_t const code = DecodeAt(m_position, length);

                    if (code == LineSeparator || code == ParagraphSeparator)
                    {
                        m_lineBreak = true;
                    }

                    m_position += length;
                }
            }

            // After the opening quote. Strings can't hold a raw line break, except after a \.
            void SkipString(_In_ char quote) noexcept
            {
                while (m_position < m_text.size())
                {
                    char const c = m_text[m_position++];

                    if (c == quote)
                    {
                        return;
                    }

                    if (c == '\\' && m_position < m_text.size())
                    {
                        if (m_text[m_position] == '\n')
                        {
                            m_line++;
                        }

                        m_position++;
                    }
                    else if (c == '\n')
                    {
                        m_line++;
                    }
                }
            }

            // After the opening ` or the } that closes a ${. Stops after the closing ` or ${.
            void ScanTemplate()
            {
                while (m_position < m_text.size())
                {
                    char const c = m_text[m_position++];

                    if (c == '`')
                    {
                        SetPrevious(Previous::Value);
                        return;
                    }

                    if (c == '\\' && m_position < m_text.size())
                    {
                        if (m_text[m_position] == '\n')
                        {
                            m_line++;
                        }

                        m_position++;
                    }
                    else if (c == '\n')
                    {
                        m_line++;
                    }
                    else if (c == '$' && At(0) == '{')
                    {
                        m_position++;
                        m_templates.push_back(m_depth);
                        m_depth++;
                        SetPrevious(Previous::Operator);
                        return;
                    }
                }
            }

            // A \u escape in a name: \uXXXX or \u{X...}. NotACodePoint when it isn't one.
            uint32_t ReadEscape() noexcept
            {
                if (At(0) != '\\' || At(1) != 'u')
                {
                    return NotACodePoint;
                }

                if (At(2) == '{')
                {
                    size_t offset = 3;
                    uint32_t value = 0;

                    while (IsHexDigit(At(offset)) && value <= 0x10FFFF)
                    {
                        value = (value << 4) | HexValue(At(offset));
                        offset++;
                    }

                    if (At(offset) != '}' || offset == 3)
                    {
                        return NotACodePoint;
                    }

                    m_position += offset + 1;
                    return value;
                }

                uint32_t value = 0;

                for (size_t offset = 2; offset < 6; offset++)
                {
                    if (!IsHexDigit(At(offset)))
                    {
                        return NotACodePoint;
                    }

                    value = (value << 4) | HexValue(At(offset));
                }

                m_position += 6;
                return value;
            }

            // A name, with any \u escapes turned into the characters they stand for.
            std::string ReadName()
            {
                std::string name{};

                while (m_position < m_text.size())
                {
                    char const c = m_text[m_position];

                    if (IsAsciiIdentifierPart(c))
                    {
                        name.push_back(c);
                        m_position++;
                        continue;
                    }

                    if (c == '\\')
                    {
                        uint32_t const escaped = ReadEscape();

                        if (escaped == NotACodePoint)
                        {
                            m_position++;
                            continue;
                        }

                        AppendUtf8(name, escaped);
                        continue;
                    }

                    if (static_cast<uint8_t>(c) >= 0x80)
                    {
                        size_t length = 1;
                        uint32_t const code = DecodeAt(m_position, length);

                        if (code == LineSeparator || code == ParagraphSeparator || IsUnicodeSpace(code))
                        {
                            break;
                        }

                        name.append(m_text.substr(m_position, length));
                        m_position += length;
                        continue;
                    }

                    break;
                }

                return name;
            }

            void ScanNumber(_In_ uint32_t line)
            {
                size_t const start = m_position;

                auto const skipDigits = [&](bool hex) noexcept
                {
                    while (m_position < m_text.size() &&
                        (m_text[m_position] == '_' || (hex ? IsHexDigit(m_text[m_position]) : IsDigit(m_text[m_position]))))
                    {
                        m_position++;
                    }
                };

                char const prefix = static_cast<char>(At(1) | 0x20);

                if (At(0) == '0' && (prefix == 'x' || prefix == 'o' || prefix == 'b'))
                {
                    m_position += 2;
                    skipDigits(true);
                }
                else
                {
                    skipDigits(false);

                    if (At(0) == '.')
                    {
                        m_position++;
                        skipDigits(false);
                    }

                    if ((At(0) | 0x20) == 'e' && (IsDigit(At(1)) || ((At(1) == '+' || At(1) == '-') && IsDigit(At(2)))))
                    {
                        m_position += 2;
                        skipDigits(false);
                    }
                }

                if (At(0) == 'n')
                {
                    m_position++;
                    Refuse(m_text.substr(start, m_position - start), line);
                    return;
                }

                SetPrevious(Previous::Value);
            }

            void ScanName(_In_ uint32_t line)
            {
                size_t const start = m_position;
                std::string const name = ReadName();

                if (m_afterDot)
                {
                    SetPrevious(Previous::Value);
                    return;
                }

                if (name == "async" || name == "await" || name == "yield" || name == "import")
                {
                    Refuse(m_text.substr(start, m_position - start), line);
                    return;
                }

                if (m_previous == Previous::Function)
                {
                    if (m_functionStartsDeclaration)
                    {
                        m_result.TopLevelFunctions.push_back(name);
                    }

                    SetPrevious(Previous::Value);
                    return;
                }

                if (name == "function")
                {
                    // The script compiled, so "function" after a value at the top level is on
                    // a new line, where a semicolon goes in automatically: a declaration.
                    m_functionStartsDeclaration = m_depth == 0 && m_previous != Previous::Operator &&
                        m_previous != Previous::Comma && m_previous != Previous::Static;
                    SetPrevious(Previous::Function);
                    return;
                }

                if (name == "static")
                {
                    SetPrevious(Previous::Static);
                    return;
                }

                static constexpr std::array<std::string_view, 8> takesValue
                {
                    "typeof", "void", "delete", "new", "in", "instanceof", "throw", "extends",
                };

                for (auto const& word : takesValue)
                {
                    if (name == word)
                    {
                        SetPrevious(Previous::Operator);
                        return;
                    }
                }

                SetPrevious(Previous::Value);
            }

            void Next()
            {
                char const c = m_text[m_position];
                uint32_t const line = m_line;

                switch (c)
                {
                case '\n':
                    m_line++;
                    m_lineBreak = true;
                    m_position++;
                    return;
                case '\r':
                    m_lineBreak = true;
                    m_position++;
                    return;
                case ' ':
                case '\t':
                case '\v':
                case '\f':
                    m_position++;
                    return;
                case '/':
                    if (At(1) == '/')
                    {
                        SkipLineComment();
                        return;
                    }

                    if (At(1) == '*')
                    {
                        SkipBlockComment();
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    return;
                case '<':
                    if (At(1) == '!' && At(2) == '-' && At(3) == '-')
                    {
                        SkipLineComment();
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    return;
                case '-':
                    if (At(1) == '-' && At(2) == '>' && (m_lineBreak || m_previous == Previous::Start))
                    {
                        SkipLineComment();
                        return;
                    }

                    [[fallthrough]];
                case '+':
                    if (At(1) == c)
                    {
                        // ++ and -- after a value leave a value.
                        m_position += 2;
                        SetPrevious(m_previous == Previous::Value ? Previous::Value : Previous::Operator);
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    return;
                case '\'':
                case '"':
                    m_position++;
                    SkipString(c);
                    SetPrevious(Previous::Value);
                    return;
                case '`':
                    m_position++;
                    ScanTemplate();
                    return;
                case '#':
                    // A private name, such as #count. It's never one of the refused words.
                    m_position++;
                    (void)ReadName();
                    SetPrevious(Previous::Value);
                    return;
                case '{':
                case '(':
                case '[':
                    m_position++;
                    m_depth++;
                    SetPrevious(c == '{' ? Previous::OpenBrace : Previous::Operator);
                    return;
                case '}':
                    m_position++;

                    if (m_depth > 0)
                    {
                        m_depth--;
                    }

                    if (!m_templates.empty() && m_templates.back() == m_depth)
                    {
                        m_templates.pop_back();
                        ScanTemplate();
                        return;
                    }

                    SetPrevious(Previous::Value);
                    return;
                case ')':
                case ']':
                    m_position++;

                    if (m_depth > 0)
                    {
                        m_depth--;
                    }

                    SetPrevious(Previous::Value);
                    return;
                case ';':
                    m_position++;
                    SetPrevious(Previous::Semicolon);
                    return;
                case ',':
                    m_position++;
                    SetPrevious(Previous::Comma);
                    return;
                case '.':
                    if (IsDigit(At(1)))
                    {
                        ScanNumber(line);
                        return;
                    }

                    if (At(1) == '.' && At(2) == '.')
                    {
                        m_position += 3;
                        SetPrevious(Previous::Operator);
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    m_afterDot = true;
                    return;
                case '?':
                    if (At(1) == '.' && !IsDigit(At(2)))
                    {
                        m_position += 2;
                        SetPrevious(Previous::Operator);
                        m_afterDot = true;
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    return;
                case '*':
                    // "function*", and a generator method in a class or an object: "*" can't
                    // follow {, ; or , any other way.
                    if (m_previous == Previous::Function)
                    {
                        Refuse("function*", line);
                        return;
                    }

                    if (m_previous == Previous::OpenBrace || m_previous == Previous::Semicolon ||
                        m_previous == Previous::Comma || m_previous == Previous::Static)
                    {
                        Refuse("*", line);
                        return;
                    }

                    m_position++;
                    SetPrevious(Previous::Operator);
                    return;
                default:
                    break;
                }

                if (IsDigit(c))
                {
                    ScanNumber(line);
                    return;
                }

                if (IsAsciiIdentifierStart(c) || c == '\\')
                {
                    ScanName(line);
                    return;
                }

                if (static_cast<uint8_t>(c) >= 0x80)
                {
                    size_t length = 1;
                    uint32_t const code = DecodeAt(m_position, length);

                    if (code == LineSeparator || code == ParagraphSeparator)
                    {
                        m_lineBreak = true;
                        m_position += length;
                        return;
                    }

                    if (IsUnicodeSpace(code) || code == NotACodePoint)
                    {
                        m_position += length;
                        return;
                    }

                    ScanName(line);
                    return;
                }

                // Every other operator.
                m_position++;
                SetPrevious(Previous::Operator);
            }
        };
    }

    _Use_decl_annotations_
    TokenScanResult ScanTokens(std::string_view text)
    {
        Scanner scanner{ text };

        return scanner.Run();
    }
}
