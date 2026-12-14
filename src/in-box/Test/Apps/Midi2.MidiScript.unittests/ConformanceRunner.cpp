// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

#include <windows.h>

// wingdi.h makes GetObject a macro, which renames IJsonValue::GetObject. Undo it before the
// winrt headers, so the member keeps its own name.
#ifdef GetObject
#undef GetObject
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

#include "ConformanceRunner.h"

#include "MidiAppUtf8.h"
#include "MidiScriptMessage.h"
#include "MidiScriptStep.h"
#include "MidiScriptVariables.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace conformance
{
    namespace
    {
        namespace json = winrt::Windows::Data::Json;
        namespace message = ::midiscript::message;
        namespace variables = ::midiscript::variables;

        using ::midiscript::ForwardFrom;
        using ::midiscript::HostKind;
        using ::midiscript::HostNames;
        using ::midiscript::IClock;
        using ::midiscript::ISharedValues;
        using ::midiscript::IStepOutput;
        using ::midiscript::ITextProvider;
        using ::midiscript::Step;
        using ::midiscript::StepServices;
        using ::midiscript::StepSettings;
        using ::midiscript::TextId;
        using ::midiscript::ValueKind;
        using ::midiscript::VariableValue;

        // 2 to the 53rd, minus 1: the largest whole number a JSON number holds exactly.
        constexpr uint64_t MaxWhole{ 9'007'199'254'740'991 };
        constexpr uint64_t MaxValue{ 0xFFFFFFFF };

        // The file breaks the format's rules. The whole file fails.
        struct InvalidFile
        {
            std::wstring What;
        };

        // A case didn't give what it should have.
        struct CaseFailed
        {
            std::wstring What;
        };

        [[noreturn]] void Invalid(_In_ std::wstring_view where, _In_ std::wstring_view what)
        {
            throw InvalidFile{ std::wstring{ where } + L": " + std::wstring{ what } };
        }

        [[noreturn]] void Fail(_In_ std::wstring what)
        {
            throw CaseFailed{ std::move(what) };
        }

        // ---------------------------------------------------------------- the English text

        // The test runner always uses the English text (section 16), so a test file can look for
        // words a person reads. Hosts keep these in their own resource files, to be translated.
        std::wstring_view EnglishFormat(_In_ TextId id) noexcept
        {
            switch (id)
            {
            case TextId::AtLine: return L"{0} (line {1})";
            case TextId::ScriptTooBig: return L"The script is bigger than the size limit.";
            case TextId::ScriptNotUtf8: return L"The script isn't UTF-8 text.";
            case TextId::RefusedSyntax: return L"{0} isn't available in MIDI scripts.";
            case TextId::MissingOnMessage: return L"The script needs a function onMessage(m).";
            case TextId::TopLevelTooLong: return L"The script's top-level code ran past its time limit.";
            case TextId::CallTooLong: return L"The script ran past its time limit.";
            case TextId::OutOfMemory: return L"The script ran out of memory.";
            case TextId::DeclareTwice: return L"midi.declare can be called only once.";
            case TextId::DeclareOutsideTopLevel: return L"midi.declare works only in top-level code.";
            case TextId::DeclareNotObject: return L"midi.declare takes one object, like { outputs: [\"notes\"] }.";
            case TextId::DeclareUnknownSetting: return L"{0} isn't a midi.declare setting.";
            case TextId::DeclareNotInThisHost: return L"{0} isn't available in this app.";
            case TextId::DeclareNotBoolean: return L"{0} has to be true or false.";
            case TextId::DeclareOutputsNotList: return L"outputs has to be a list of names.";
            case TextId::DeclareOutputsCount: return L"outputs needs 1 to 64 names.";
            case TextId::DeclareOutputName: return L"\"{0}\" isn't a valid output name. Use up to 32 letters, digits and _, starting with a letter or _.";
            case TextId::DeclareOutputDuplicate: return L"The outputs {0} and {1} differ only in case.";
            case TextId::NameNotThere: return L"{0} isn't there.";
            case TextId::FieldNotOnMessage: return L"This message doesn't have {0}.";
            case TextId::ReadOnly: return L"{0} is read-only.";
            case TextId::NotANumber: return L"{0} has to be a number.";
            case TextId::NoSuchOutput: return L"forward: there's no output {0}.";
            case TextId::NotAMessage: return L"{0} needs a message.";
            case TextId::BadArguments: return L"{0}: an argument is out of range.";
            case TextId::VelocityOnNoteOff: return L"A note off's velocity can't be changed.";
            case TextId::ResetFailed: return L"reset can't make that kind of message.";
            case TextId::InternalError: return L"The MIDI Script engine failed. This isn't a problem with the script.";
            }

            return {};
        }

        class EnglishText final : public ITextProvider
        {
        public:
            std::wstring Text(_In_ TextId id) noexcept override
            {
                try
                {
                    return std::wstring{ EnglishFormat(id) };
                }
                catch (...)
                {
                    return {};
                }
            }
        };

        // ---------------------------------------------------------------- the test host

        // Starts at 0 and moves only when the test says so (section 16).
        class FakeClock final : public IClock
        {
        public:
            uint64_t NowMicroseconds() noexcept override
            {
                return m_now;
            }

            // A call's fake time passes as it returns.
            void CallEnded() noexcept override
            {
                m_now += m_pending;
                m_pending = 0;
            }

            // Fake time doesn't move during a call, so a script that never returns is stopped
            // after a few seconds of real time instead, as a timeout.
            bool PastDeadline(_In_ uint64_t) noexcept override
            {
                return std::chrono::steady_clock::now() - m_armed > SafetyStop;
            }

            // Before each call or load: how long it takes in fake time.
            void Arm(_In_ uint64_t elapsed) noexcept
            {
                m_pending = elapsed;
                m_armed = std::chrono::steady_clock::now();
            }

            void Disarm() noexcept
            {
                m_pending = 0;
            }

            void Wait(_In_ uint64_t microseconds) noexcept
            {
                m_now += microseconds;
            }

        private:
            static constexpr std::chrono::seconds SafetyStop{ 5 };

            uint64_t m_now{ 0 };
            uint64_t m_pending{ 0 };
            std::chrono::steady_clock::time_point m_armed{ std::chrono::steady_clock::now() };
        };

        struct Delivery
        {
            ForwardFrom From{ ForwardFrom::Script };
            uint32_t Output{ 0 };
            std::vector<uint32_t> Words{};
            uint64_t Timestamp{ 0 };
            std::vector<VariableValue> Run{};
        };

        class Recorder final : public IStepOutput
        {
        public:
            void Deliver(
                _In_ ForwardFrom from,
                _In_ uint32_t output,
                _In_reads_(wordCount) uint32_t const* words,
                _In_ uint8_t wordCount,
                _In_ uint64_t timestamp,
                _In_reads_opt_(runCount) VariableValue const* run,
                _In_ size_t runCount) noexcept override
            {
                try
                {
                    Delivery delivery{ from, output, std::vector<uint32_t>(words, words + wordCount), timestamp, {} };

                    if (run != nullptr)
                    {
                        delivery.Run.assign(run, run + runCount);
                    }

                    Deliveries.push_back(std::move(delivery));
                }
                catch (...)
                {
                    OutOfMemory = true;
                }
            }

            std::vector<Delivery> Deliveries{};
            bool OutOfMemory{ false };
        };

        class SharedValues final : public ISharedValues
        {
        public:
            explicit SharedValues(_In_ size_t count) :
                Values(count)
            {
            }

            VariableValue Get(_In_ size_t index) noexcept override
            {
                return index < Values.size() ? Values[index] : VariableValue{};
            }

            void Set(_In_ size_t index, _In_ VariableValue const& value) noexcept override
            {
                if (index < Values.size())
                {
                    Values[index] = value;
                }
            }

            std::vector<VariableValue> Values{};
        };

        // ---------------------------------------------------------------- reading JSON

        std::wstring Quoted(_In_ std::wstring_view text)
        {
            return L"\"" + std::wstring{ text } + L"\"";
        }

        void OnlyKeys(_In_ json::JsonObject const& object, _In_ std::initializer_list<std::wstring_view> keys, _In_ std::wstring_view where)
        {
            for (auto const& pair : object)
            {
                winrt::hstring const key = pair.Key();

                if (std::find(keys.begin(), keys.end(), std::wstring_view{ key }) == keys.end())
                {
                    Invalid(where, Quoted(key) + L" isn't a field here");
                }
            }
        }

        json::JsonObject ObjectOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            if (value.ValueType() != json::JsonValueType::Object)
            {
                Invalid(where, L"has to be an object");
            }

            return value.GetObject();
        }

        json::JsonArray ArrayOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            if (value.ValueType() != json::JsonValueType::Array)
            {
                Invalid(where, L"has to be a list");
            }

            return value.GetArray();
        }

        std::wstring StringOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            if (value.ValueType() != json::JsonValueType::String)
            {
                Invalid(where, L"has to be a string");
            }

            return std::wstring{ value.GetString() };
        }

        bool BoolOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            if (value.ValueType() != json::JsonValueType::Boolean)
            {
                Invalid(where, L"has to be true or false");
            }

            return value.GetBoolean();
        }

        uint64_t WholeOf(_In_ json::IJsonValue const& value, _In_ uint64_t max, _In_ std::wstring_view where)
        {
            if (value.ValueType() != json::JsonValueType::Number)
            {
                Invalid(where, L"has to be a number");
            }

            double const number = value.GetNumber();

            if (!(number >= 0) || number > static_cast<double>(max) || std::floor(number) != number)
            {
                Invalid(where, L"has to be a whole number from 0 to " + std::to_wstring(max));
            }

            return static_cast<uint64_t>(number);
        }

        std::string Utf8(_In_ std::wstring_view text)
        {
            return midiapp::WideToUtf8(text);
        }

        std::wstring Hex(_In_ uint32_t word)
        {
            wchar_t buffer[12]{};
            swprintf_s(buffer, L"%08X", word);

            return buffer;
        }

        // ---------------------------------------------------------------- words and values

        struct Ump
        {
            std::array<uint32_t, message::WordsPerMessage> Words{};
            uint8_t Count{ 0 };
        };

        bool IsHexDigit(_In_ wchar_t c) noexcept
        {
            return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
        }

        // Exactly 8 hex digits a word, and as many words as the type needs (section 16).
        Ump WordsOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            auto const array = ArrayOf(value, where);
            uint32_t const size = array.Size();

            if (size < 1 || size > message::WordsPerMessage)
            {
                Invalid(where, L"needs 1 to 4 words");
            }

            Ump ump{};

            for (uint32_t index = 0; index < size; index++)
            {
                auto const text = StringOf(array.GetAt(index), where);

                if (text.size() != 8 || !std::all_of(text.begin(), text.end(), IsHexDigit))
                {
                    Invalid(where, Quoted(text) + L" isn't exactly 8 hex digits");
                }

                ump.Words[index] = static_cast<uint32_t>(std::wcstoul(text.c_str(), nullptr, 16));
            }

            ump.Count = static_cast<uint8_t>(size);

            uint8_t const needed = message::WordCount(ump.Words[0]);

            if (needed != ump.Count)
            {
                Invalid(where, L"has " + std::to_wstring(ump.Count) + L" words, but its type needs " + std::to_wstring(needed));
            }

            return ump;
        }

        // A number is plain, null is unset, and { raw, range, kind } is a scaled value (section 16).
        VariableValue VariableOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            switch (value.ValueType())
            {
            case json::JsonValueType::Null:
                return variables::Cleared();

            case json::JsonValueType::Number:
                return variables::FromNumber(static_cast<double>(WholeOf(value, MaxValue, where)));

            case json::JsonValueType::Object:
            {
                auto const object = value.GetObject();
                OnlyKeys(object, { L"raw", L"range", L"kind" }, where);

                if (!object.HasKey(L"raw") || !object.HasKey(L"range") || !object.HasKey(L"kind"))
                {
                    Invalid(where, L"a scaled value needs raw, range and kind");
                }

                VariableValue stored{};
                stored.IsSet = true;
                stored.Raw = static_cast<uint32_t>(WholeOf(object.GetNamedValue(L"raw"), MaxValue, where));
                stored.Range = static_cast<uint32_t>(WholeOf(object.GetNamedValue(L"range"), MaxValue, where));

                if (stored.Range == 0 || stored.Raw > stored.Range)
                {
                    Invalid(where, L"raw has to be from 0 to range, and range more than 0");
                }

                auto const kind = StringOf(object.GetNamedValue(L"kind"), where);

                if (kind == L"velocity")
                {
                    stored.Kind = ValueKind::Velocity;
                }
                else if (kind == L"value")
                {
                    stored.Kind = ValueKind::Value;
                }
                else if (kind == L"percent")
                {
                    stored.Kind = ValueKind::Percent;
                }
                else
                {
                    Invalid(where, L"kind has to be \"velocity\", \"value\" or \"percent\"");
                }

                return stored;
            }

            default:
                Invalid(where, L"has to be a number, null or { raw, range, kind }");
            }
        }

        std::wstring Describe(_In_ VariableValue const& value)
        {
            if (!value.IsSet)
            {
                return L"unset";
            }

            if (value.Kind == ValueKind::Plain)
            {
                return std::to_wstring(value.Raw);
            }

            std::wstring_view const kind = value.Kind == ValueKind::Velocity ? L"velocity" : value.Kind == ValueKind::Value ? L"value" : L"percent";

            return L"{ raw " + std::to_wstring(value.Raw) + L", range " + std::to_wstring(value.Range) + L", " + std::wstring{ kind } + L" }";
        }

        std::optional<size_t> IndexOf(_In_ std::vector<std::string> const& names, _In_ std::wstring_view name)
        {
            auto const found = std::find(names.begin(), names.end(), Utf8(name));

            if (found == names.end())
            {
                return std::nullopt;
            }

            return static_cast<size_t>(found - names.begin());
        }

        std::wstring_view FromName(_In_ ForwardFrom from) noexcept
        {
            switch (from)
            {
            case ForwardFrom::Script: return L"script";
            case ForwardFrom::PassThrough: return L"passThrough";
            case ForwardFrom::Host: return L"host";
            }

            return L"?";
        }

        // ---------------------------------------------------------------- the file

        struct FileSpec
        {
            std::filesystem::path Folder{};
            std::string Script{};
            HostKind Host{ HostKind::Patchbay };
            bool Checking{ false };
            ::midiscript::OnError OnError{ ::midiscript::OnError::Drop };
            ::midiscript::Limits Limits{};
            std::optional<std::vector<std::string>> Outputs{};
            HostNames Names{};
        };

        std::string ReadBytes(_In_ std::filesystem::path const& path)
        {
            std::ifstream stream{ path, std::ios::binary };

            if (!stream)
            {
                Invalid(path.filename().wstring(), L"can't be read");
            }

            return std::string{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
        }

        // A script named by the test: a file in the same folder, never a path to somewhere else.
        std::string ReadScript(_In_ std::filesystem::path const& folder, _In_ std::wstring const& name, _In_ std::wstring_view where)
        {
            if (name.empty() || name.find_first_of(L"\\/:") != std::wstring::npos || name == L"." || name == L"..")
            {
                Invalid(where, Quoted(name) + L" has to be a file name in the test's folder");
            }

            return ReadBytes(folder / name);
        }

        ::midiscript::OnError OnErrorOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            auto const text = StringOf(value, where);

            if (text == L"drop")
            {
                return ::midiscript::OnError::Drop;
            }

            if (text == L"passThrough")
            {
                return ::midiscript::OnError::PassThrough;
            }

            Invalid(where, L"has to be \"drop\" or \"passThrough\"");
        }

        std::vector<std::string> NamesOf(_In_ json::IJsonValue const& value, _In_ std::wstring_view where)
        {
            std::vector<std::string> names{};

            for (auto const& item : ArrayOf(value, where))
            {
                names.push_back(Utf8(StringOf(item, where)));
            }

            return names;
        }

        FileSpec ReadSpec(_In_ std::filesystem::path const& path, _Out_ json::JsonArray& cases)
        {
            cases = nullptr;

            auto const bytes = ReadBytes(path);
            std::wstring text{};

            if (!midiapp::TryUtf8ToWide(midiapp::WithoutUtf8ByteOrderMark(bytes), text))
            {
                Invalid(L"the file", L"isn't UTF-8 text");
            }

            json::JsonObject root{ nullptr };

            if (!json::JsonObject::TryParse(text, root))
            {
                Invalid(L"the file", L"isn't valid JSON");
            }

            OnlyKeys(root, { L"script", L"host", L"checking", L"onError", L"timeoutUs", L"loadTimeoutUs", L"breaker", L"outputs", L"names", L"tables", L"controls", L"cases" }, L"the file");

            if (root.HasKey(L"tables") || root.HasKey(L"controls"))
            {
                Invalid(L"the file", L"tables and controls are v2, which this engine doesn't run yet");
            }

            if (!root.HasKey(L"script") || !root.HasKey(L"host") || !root.HasKey(L"cases"))
            {
                Invalid(L"the file", L"script, host and cases are required");
            }

            FileSpec file{};
            file.Folder = path.parent_path();
            file.Script = ReadScript(file.Folder, StringOf(root.GetNamedValue(L"script"), L"script"), L"script");

            auto const host = Utf8(StringOf(root.GetNamedValue(L"host"), L"host"));
            bool known{ false };

            for (auto const kind : { HostKind::Patchbay, HostKind::SequencerInput, HostKind::SequencerTrack, HostKind::SequencerOutput, HostKind::Glass })
            {
                if (::midiscript::HostKindId(kind) == host)
                {
                    file.Host = kind;
                    known = true;
                }
            }

            if (!known)
            {
                Invalid(L"host", Quoted(midiapp::Utf8ToWide(host)) + L" isn't a host");
            }

            // Patchbay's names ignore case (section 7).
            file.Names.IgnoreCase = file.Host == HostKind::Patchbay;

            if (root.HasKey(L"checking"))
            {
                file.Checking = BoolOf(root.GetNamedValue(L"checking"), L"checking");
            }

            if (root.HasKey(L"onError"))
            {
                file.OnError = OnErrorOf(root.GetNamedValue(L"onError"), L"onError");
            }

            // The defaults section 16 gives.
            file.Limits.TimeoutMicroseconds = 10'000;
            file.Limits.LoadTimeoutMicroseconds = 100'000;
            file.Limits.BreakerCount = 3;
            file.Limits.BreakerWindowMicroseconds = 1'000'000;

            if (root.HasKey(L"timeoutUs"))
            {
                file.Limits.TimeoutMicroseconds = WholeOf(root.GetNamedValue(L"timeoutUs"), MaxWhole, L"timeoutUs");
            }

            if (root.HasKey(L"loadTimeoutUs"))
            {
                file.Limits.LoadTimeoutMicroseconds = WholeOf(root.GetNamedValue(L"loadTimeoutUs"), MaxWhole, L"loadTimeoutUs");
            }

            if (root.HasKey(L"breaker"))
            {
                auto const breaker = ObjectOf(root.GetNamedValue(L"breaker"), L"breaker");
                OnlyKeys(breaker, { L"count", L"windowUs" }, L"breaker");

                if (breaker.HasKey(L"count"))
                {
                    file.Limits.BreakerCount = static_cast<uint32_t>(WholeOf(breaker.GetNamedValue(L"count"), 1000, L"breaker count"));
                }

                if (breaker.HasKey(L"windowUs"))
                {
                    file.Limits.BreakerWindowMicroseconds = WholeOf(breaker.GetNamedValue(L"windowUs"), MaxWhole, L"breaker windowUs");
                }
            }

            if (root.HasKey(L"outputs"))
            {
                file.Outputs = NamesOf(root.GetNamedValue(L"outputs"), L"outputs");
            }

            if (root.HasKey(L"names"))
            {
                auto const names = ObjectOf(root.GetNamedValue(L"names"), L"names");
                OnlyKeys(names, { L"run", L"shared" }, L"names");

                if (names.HasKey(L"run"))
                {
                    file.Names.Run = NamesOf(names.GetNamedValue(L"run"), L"names run");
                }

                if (names.HasKey(L"shared"))
                {
                    file.Names.Shared = NamesOf(names.GetNamedValue(L"shared"), L"names shared");
                }
            }

            cases = ArrayOf(root.GetNamedValue(L"cases"), L"cases");

            if (cases.Size() == 0)
            {
                Invalid(L"cases", L"needs at least one case");
            }

            return file;
        }

        // ---------------------------------------------------------------- a case

        struct Expected
        {
            ForwardFrom From{ ForwardFrom::Script };
            uint32_t Output{ 0 };
            Ump Message{};
            std::optional<uint64_t> Timestamp{};
            std::vector<std::pair<size_t, VariableValue>> Run{};
        };

        class CaseRunner
        {
        public:
            CaseRunner(_In_ FileSpec const& file, _In_ json::JsonObject const& kase) :
                m_file{ file },
                m_case{ kase },
                m_shared{ file.Names.Shared.size() }
            {
            }

            void Run()
            {
                OnlyKeys(m_case, { L"name", L"checking", L"onError", L"loadUs", L"loadError", L"shared", L"in", L"out", L"sharedAfter", L"counters", L"errors" }, L"the case");

                StepSettings settings{};
                settings.Host = m_file.Host;
                settings.Names = m_file.Names;
                settings.Limits = m_file.Limits;
                settings.Checking = m_case.HasKey(L"checking") ? BoolOf(m_case.GetNamedValue(L"checking"), L"checking") : m_file.Checking;
                settings.OnError = m_case.HasKey(L"onError") ? OnErrorOf(m_case.GetNamedValue(L"onError"), L"onError") : m_file.OnError;

                if (m_case.HasKey(L"shared"))
                {
                    for (auto const& pair : ObjectOf(m_case.GetNamedValue(L"shared"), L"shared"))
                    {
                        std::wstring const name{ pair.Key() };
                        auto const index = IndexOf(m_file.Names.Shared, name);

                        if (!index)
                        {
                            Invalid(L"shared", Quoted(name) + L" isn't in the file's shared names");
                        }

                        m_shared.Values[*index] = VariableOf(pair.Value(), L"shared " + name);
                    }
                }

                StepServices services{};
                services.Clock = &m_clock;
                services.Output = &m_output;
                services.Shared = &m_shared;
                services.Text = &m_text;

                m_step = std::make_unique<Step>(std::move(settings), services);

                uint64_t const loadUs = m_case.HasKey(L"loadUs") ? WholeOf(m_case.GetNamedValue(L"loadUs"), MaxWhole, L"loadUs") : 0;

                m_clock.Arm(loadUs);
                bool const loaded = m_step->Load(m_file.Script);
                m_clock.Disarm();

                if (m_case.HasKey(L"loadError"))
                {
                    for (auto const key : { L"in", L"out", L"sharedAfter", L"counters", L"errors" })
                    {
                        if (m_case.HasKey(key))
                        {
                            Invalid(L"the case", L"a case with loadError has no in, out or checks after");
                        }
                    }

                    auto const expected = StringOf(m_case.GetNamedValue(L"loadError"), L"loadError");

                    if (loaded)
                    {
                        Fail(L"the script loaded, but it should have failed with " + Quoted(expected));
                    }

                    if (m_step->LastError().find(expected) == std::wstring::npos)
                    {
                        Fail(L"the load error was " + Quoted(m_step->LastError()) + L", which doesn't have " + Quoted(expected));
                    }

                    return;
                }

                if (!loaded)
                {
                    Fail(L"the script didn't load: " + m_step->LastError());
                }

                if (m_file.Outputs && m_step->OutputNames() != *m_file.Outputs)
                {
                    Fail(L"the script declared " + NameList(m_step->OutputNames()) + L", not " + NameList(*m_file.Outputs));
                }

                if (m_case.HasKey(L"in"))
                {
                    RunEntries(ArrayOf(m_case.GetNamedValue(L"in"), L"in"));
                }

                if (m_case.HasKey(L"out"))
                {
                    CheckOut(ArrayOf(m_case.GetNamedValue(L"out"), L"out"));
                }

                if (m_case.HasKey(L"sharedAfter"))
                {
                    CheckShared(ObjectOf(m_case.GetNamedValue(L"sharedAfter"), L"sharedAfter"));
                }

                if (m_case.HasKey(L"counters"))
                {
                    CheckCounters(ObjectOf(m_case.GetNamedValue(L"counters"), L"counters"));
                }

                if (m_case.HasKey(L"errors"))
                {
                    CheckErrors(ObjectOf(m_case.GetNamedValue(L"errors"), L"errors"));
                }
            }

        private:
            static std::wstring NameList(_In_ std::vector<std::string> const& names)
            {
                std::wstring text{ L"[" };

                for (auto const& name : names)
                {
                    text.append(text.size() > 1 ? L", " : L"");
                    text.append(Quoted(midiapp::Utf8ToWide(name)));
                }

                return text + L"]";
            }

            // ------------------------------------------------------------ in

            void RunEntries(_In_ json::JsonArray const& entries)
            {
                bool stopped{ false };

                for (uint32_t index = 0; index < entries.Size(); index++)
                {
                    std::wstring const where = L"in[" + std::to_wstring(index) + L"]";
                    auto const entry = ObjectOf(entries.GetAt(index), where);

                    // After a stop, only a restart (section 16).
                    if (stopped && !entry.HasKey(L"restart"))
                    {
                        Invalid(where, L"only a restart can come after a stop");
                    }

                    if (entry.HasKey(L"words"))
                    {
                        OnlyKeys(entry, { L"words", L"run", L"timestamp", L"elapsedUs" }, where);
                        uint64_t const timestamp = entry.HasKey(L"timestamp") ? WholeOf(entry.GetNamedValue(L"timestamp"), MaxWhole, where + L" timestamp") : 0;
                        Send(entry, timestamp, where);
                    }
                    else if (entry.HasKey(L"block"))
                    {
                        OnlyKeys(entry, { L"block", L"timestamp" }, where);
                        uint64_t const timestamp = entry.HasKey(L"timestamp") ? WholeOf(entry.GetNamedValue(L"timestamp"), MaxWhole, where + L" timestamp") : 0;
                        auto const block = ArrayOf(entry.GetNamedValue(L"block"), where);

                        for (uint32_t item = 0; item < block.Size(); item++)
                        {
                            std::wstring const itemWhere = where + L" block[" + std::to_wstring(item) + L"]";
                            auto const message = ObjectOf(block.GetAt(item), itemWhere);

                            // Messages in a block share its timestamp.
                            OnlyKeys(message, { L"words", L"run", L"elapsedUs" }, itemWhere);

                            if (!message.HasKey(L"words"))
                            {
                                Invalid(itemWhere, L"needs words");
                            }

                            Send(message, timestamp, itemWhere);
                        }
                    }
                    else if (entry.HasKey(L"stop"))
                    {
                        OnlyKeys(entry, { L"stop" }, where);
                        Require(entry, L"stop", where);
                        m_step->Stop();
                        stopped = true;
                    }
                    else if (entry.HasKey(L"restart"))
                    {
                        OnlyKeys(entry, { L"restart" }, where);
                        Require(entry, L"restart", where);
                        Start([&] { return m_step->Restart(); });
                        stopped = false;
                    }
                    else if (entry.HasKey(L"turnOn"))
                    {
                        OnlyKeys(entry, { L"turnOn" }, where);
                        Require(entry, L"turnOn", where);
                        Start([&] { return m_step->Restart(); });
                    }
                    else if (entry.HasKey(L"edit"))
                    {
                        OnlyKeys(entry, { L"edit" }, where);
                        auto const text = ReadScript(m_file.Folder, StringOf(entry.GetNamedValue(L"edit"), where), where);
                        Start([&] { return m_step->Load(text); });
                    }
                    else if (entry.HasKey(L"wait"))
                    {
                        OnlyKeys(entry, { L"wait" }, where);
                        m_clock.Wait(WholeOf(entry.GetNamedValue(L"wait"), MaxWhole, where));
                    }
                    else if (entry.HasKey(L"tick") || entry.HasKey(L"transport") || entry.HasKey(L"control"))
                    {
                        Invalid(where, L"is a v2 entry, which this engine doesn't run yet");
                    }
                    else
                    {
                        Invalid(where, L"isn't an entry the format has");
                    }
                }
            }

            static void Require(_In_ json::JsonObject const& entry, _In_ wchar_t const* key, _In_ std::wstring_view where)
            {
                if (!BoolOf(entry.GetNamedValue(key), where))
                {
                    Invalid(where, std::wstring{ key } + L" has to be true");
                }
            }

            // A start that fails is part of what a case can test: the messages after it are
            // handled as for a failed start (section 15.1).
            template <typename Starter>
            void Start(_In_ Starter&& start)
            {
                m_clock.Arm(0);
                static_cast<void>(start());
                m_clock.Disarm();
            }

            void Send(_In_ json::JsonObject const& entry, _In_ uint64_t timestamp, _In_ std::wstring const& where)
            {
                auto const ump = WordsOf(entry.GetNamedValue(L"words"), where + L" words");
                std::vector<VariableValue> run(m_file.Names.Run.size());

                if (entry.HasKey(L"run"))
                {
                    for (auto const& pair : ObjectOf(entry.GetNamedValue(L"run"), where + L" run"))
                    {
                        std::wstring const name{ pair.Key() };
                        auto const index = IndexOf(m_file.Names.Run, name);

                        if (!index)
                        {
                            Invalid(where, Quoted(name) + L" isn't in the file's run names");
                        }

                        run[*index] = VariableOf(pair.Value(), where + L" run " + name);
                    }
                }

                uint64_t const elapsed = entry.HasKey(L"elapsedUs") ? WholeOf(entry.GetNamedValue(L"elapsedUs"), MaxWhole, where + L" elapsedUs") : 0;

                m_clock.Arm(elapsed);
                static_cast<void>(m_step->OnMessage(ump.Words.data(), ump.Count, timestamp, run.empty() ? nullptr : run.data(), run.size()));
                m_clock.Disarm();

                // A host reloads a script that ran out of memory, off the message path.
                if (m_step->ReloadPending())
                {
                    Start([&] { return m_step->Reload(); });
                }
            }

            // ------------------------------------------------------------ checks

            Expected ExpectedOf(_In_ json::JsonObject const& entry, _In_ std::wstring const& where)
            {
                OnlyKeys(entry, { L"output", L"words", L"from", L"run", L"timestamp" }, where);

                if (!entry.HasKey(L"output") || !entry.HasKey(L"words"))
                {
                    Invalid(where, L"needs output and words");
                }

                Expected expected{};
                auto const output = entry.GetNamedValue(L"output");

                if (output.ValueType() == json::JsonValueType::String)
                {
                    std::wstring const name{ output.GetString() };
                    auto const index = IndexOf(m_step->OutputNames(), name);

                    if (!index)
                    {
                        Fail(where + L": the script didn't declare an output named " + Quoted(name));
                    }

                    expected.Output = static_cast<uint32_t>(*index);
                }
                else
                {
                    expected.Output = static_cast<uint32_t>(WholeOf(output, 63, where + L" output"));
                }

                expected.Message = WordsOf(entry.GetNamedValue(L"words"), where + L" words");

                if (entry.HasKey(L"from"))
                {
                    auto const from = StringOf(entry.GetNamedValue(L"from"), where + L" from");

                    if (from == L"script")
                    {
                        expected.From = ForwardFrom::Script;
                    }
                    else if (from == L"passThrough")
                    {
                        expected.From = ForwardFrom::PassThrough;
                    }
                    else if (from == L"host")
                    {
                        expected.From = ForwardFrom::Host;
                    }
                    else
                    {
                        Invalid(where, L"from has to be \"script\", \"passThrough\" or \"host\"");
                    }
                }

                if (entry.HasKey(L"timestamp"))
                {
                    expected.Timestamp = WholeOf(entry.GetNamedValue(L"timestamp"), MaxWhole, where + L" timestamp");
                }

                if (entry.HasKey(L"run"))
                {
                    for (auto const& pair : ObjectOf(entry.GetNamedValue(L"run"), where + L" run"))
                    {
                        std::wstring const name{ pair.Key() };
                        auto const index = IndexOf(m_file.Names.Run, name);

                        if (!index)
                        {
                            Invalid(where, Quoted(name) + L" isn't in the file's run names");
                        }

                        expected.Run.emplace_back(*index, VariableOf(pair.Value(), where + L" run " + name));
                    }
                }

                return expected;
            }

            bool Matches(_In_ Expected const& expected, _In_ Delivery const& got) const
            {
                if (expected.From != got.From || expected.Output != got.Output || got.Words.size() != expected.Message.Count)
                {
                    return false;
                }

                if (!std::equal(got.Words.begin(), got.Words.end(), expected.Message.Words.begin()))
                {
                    return false;
                }

                if (expected.Timestamp && *expected.Timestamp != got.Timestamp)
                {
                    return false;
                }

                for (auto const& [index, value] : expected.Run)
                {
                    VariableValue const actual = index < got.Run.size() ? got.Run[index] : VariableValue{};

                    if (!(actual == value))
                    {
                        return false;
                    }
                }

                return true;
            }

            std::wstring Describe(_In_ Expected const& expected) const
            {
                std::wstring text = L"output " + std::to_wstring(expected.Output) + L", from " + std::wstring{ FromName(expected.From) } + L", words";

                for (uint8_t index = 0; index < expected.Message.Count; index++)
                {
                    text.append(L" " + Hex(expected.Message.Words[index]));
                }

                if (expected.Timestamp)
                {
                    text.append(L", timestamp " + std::to_wstring(*expected.Timestamp));
                }

                for (auto const& [index, value] : expected.Run)
                {
                    text.append(L", run." + midiapp::Utf8ToWide(m_file.Names.Run[index]) + L" " + conformance::Describe(value));
                }

                return text;
            }

            std::wstring Describe(_In_ Delivery const& got) const
            {
                std::wstring text = L"output " + std::to_wstring(got.Output) + L", from " + std::wstring{ FromName(got.From) } + L", words";

                for (auto const word : got.Words)
                {
                    text.append(L" " + Hex(word));
                }

                text.append(L", timestamp " + std::to_wstring(got.Timestamp));

                for (size_t index = 0; index < got.Run.size() && index < m_file.Names.Run.size(); index++)
                {
                    text.append(L", run." + midiapp::Utf8ToWide(m_file.Names.Run[index]) + L" " + conformance::Describe(got.Run[index]));
                }

                return text;
            }

            void CheckOut(_In_ json::JsonArray const& entries)
            {
                std::vector<Expected> expected{};

                for (uint32_t index = 0; index < entries.Size(); index++)
                {
                    std::wstring const where = L"out[" + std::to_wstring(index) + L"]";
                    expected.push_back(ExpectedOf(ObjectOf(entries.GetAt(index), where), where));
                }

                auto const& got = m_output.Deliveries;
                bool same = got.size() == expected.size();

                for (size_t index = 0; same && index < got.size(); index++)
                {
                    same = Matches(expected[index], got[index]);
                }

                if (same)
                {
                    return;
                }

                std::wstring what = L"expected " + std::to_wstring(expected.size()) + L" messages out, and got " + std::to_wstring(got.size()) + L":";

                for (size_t index = 0; index < (std::max)(got.size(), expected.size()); index++)
                {
                    bool const match = index < got.size() && index < expected.size() && Matches(expected[index], got[index]);

                    what.append(L"\n    [" + std::to_wstring(index) + L"]" + (match ? L" " : L" DIFFERS "));
                    what.append(L"\n      expected: " + (index < expected.size() ? Describe(expected[index]) : std::wstring{ L"nothing" }));
                    what.append(L"\n      got:      " + (index < got.size() ? Describe(got[index]) : std::wstring{ L"nothing" }));
                }

                Fail(what);
            }

            void CheckShared(_In_ json::JsonObject const& after)
            {
                for (auto const& pair : after)
                {
                    std::wstring const name{ pair.Key() };
                    auto const index = IndexOf(m_file.Names.Shared, name);

                    if (!index)
                    {
                        Invalid(L"sharedAfter", Quoted(name) + L" isn't in the file's shared names");
                    }

                    auto const expected = VariableOf(pair.Value(), L"sharedAfter " + name);
                    auto const actual = m_shared.Values[*index];

                    if (!(actual == expected))
                    {
                        Fail(L"shared." + name + L" is " + conformance::Describe(actual) + L", not " + conformance::Describe(expected));
                    }
                }
            }

            void CheckCounters(_In_ json::JsonObject const& counters)
            {
                OnlyKeys(counters, { L"ignored", L"refused", L"slow", L"turnedOff" }, L"counters");

                auto const actual = m_step->GetCounters();

                auto const check = [&](wchar_t const* name, uint64_t value)
                    {
                        if (counters.HasKey(name))
                        {
                            uint64_t const expected = WholeOf(counters.GetNamedValue(name), MaxWhole, std::wstring{ L"counters " } + name);

                            if (expected != value)
                            {
                                Fail(std::wstring{ name } + L" is " + std::to_wstring(value) + L", not " + std::to_wstring(expected));
                            }
                        }
                    };

                check(L"ignored", actual.Ignored);
                check(L"refused", actual.Refused);
                check(L"slow", actual.Slow);
                check(L"turnedOff", actual.TurnedOff);
            }

            void CheckErrors(_In_ json::JsonObject const& errors)
            {
                OnlyKeys(errors, { L"count", L"last" }, L"errors");

                auto const actual = m_step->GetCounters().Errors;

                if (errors.HasKey(L"count"))
                {
                    uint64_t const expected = WholeOf(errors.GetNamedValue(L"count"), MaxWhole, L"errors count");

                    if (expected != actual)
                    {
                        Fail(L"errors is " + std::to_wstring(actual) + L", not " + std::to_wstring(expected) + L". The last was " + Quoted(m_step->LastError()));
                    }
                }

                if (errors.HasKey(L"last"))
                {
                    auto const expected = StringOf(errors.GetNamedValue(L"last"), L"errors last");

                    if (m_step->LastError().find(expected) == std::wstring::npos)
                    {
                        Fail(L"the last error was " + Quoted(m_step->LastError()) + L", which doesn't have " + Quoted(expected));
                    }
                }
            }

            FileSpec const& m_file;
            json::JsonObject m_case;
            FakeClock m_clock{};
            Recorder m_output{};
            SharedValues m_shared;
            EnglishText m_text{};

            // Last, so it's destroyed first: it ends its notes into m_output.
            std::unique_ptr<Step> m_step{};
        };
    }

    _Use_decl_annotations_
    FileResult RunFile(std::wstring const& path) noexcept
    {
        FileResult result{};

        try
        {
            std::filesystem::path const file{ path };
            result.File = file.filename().wstring();

            json::JsonArray cases{ nullptr };
            FileSpec const spec = ReadSpec(file, cases);

            for (uint32_t index = 0; index < cases.Size(); index++)
            {
                std::wstring const where = L"case " + std::to_wstring(index + 1);
                auto const kase = ObjectOf(cases.GetAt(index), where);

                if (!kase.HasKey(L"name"))
                {
                    Invalid(where, L"needs a name");
                }

                std::wstring const name = StringOf(kase.GetNamedValue(L"name"), where);
                result.Cases++;

                try
                {
                    CaseRunner runner{ spec, kase };
                    runner.Run();
                    result.Passed++;
                }
                catch (CaseFailed const& failed)
                {
                    result.Failures.push_back(name + L": " + failed.What);
                }
            }
        }
        catch (InvalidFile const& invalid)
        {
            try
            {
                result.Failures.push_back(L"Not a valid test file. " + invalid.What);
            }
            catch (...)
            {
            }
        }
        catch (winrt::hresult_error const& error)
        {
            try
            {
                result.Failures.push_back(L"Failed: " + std::wstring{ error.message() });
            }
            catch (...)
            {
            }
        }
        catch (...)
        {
            try
            {
                result.Failures.push_back(L"Failed with an exception.");
            }
            catch (...)
            {
            }
        }

        return result;
    }

    _Use_decl_annotations_
    std::vector<std::wstring> FindFiles(std::wstring const& folder)
    {
        std::vector<std::wstring> files{};
        std::error_code error{};

        for (auto const& entry : std::filesystem::directory_iterator{ folder, error })
        {
            if (entry.is_regular_file() && entry.path().extension() == L".json")
            {
                files.push_back(entry.path().wstring());
            }
        }

        std::sort(files.begin(), files.end());

        return files;
    }
}
