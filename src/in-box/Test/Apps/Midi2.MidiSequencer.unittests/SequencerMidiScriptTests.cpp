// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License

#include <windows.h>
#include <objbase.h>
#define INLINE_TEST_METHOD_MARKUP
#include <WexTestClass.h>

#include "SequencerMidiScript.h"
#include "InputScriptShelf.h"
#include "MidiAppFileIo.h"
#include <winrt/base.h>

using namespace midisequencer;

namespace
{
    struct ReviewFolder
    {
        static std::filesystem::path NewPath()
        {
            GUID id{};
            winrt::check_hresult(::CoCreateGuid(&id));
            return std::filesystem::temp_directory_path() / winrt::to_hstring(winrt::guid{ id }).c_str();
        }
        std::filesystem::path Folder = NewPath();
        std::filesystem::path File = Folder / L"approvals.txt";
        MidiScriptApprovals Approvals{ File };
        ~ReviewFolder()
        {
            std::error_code ignored;
            std::filesystem::remove(Folder / L"Pedal.JS", ignored);
            std::filesystem::remove(File, ignored);
            std::filesystem::remove(Folder, ignored);
        }
    };

    struct Packet
    {
        uint32_t Word{};
        uint64_t Time{};
        ScriptValues Values{};
        midiscript::ForwardFrom From{};
    };

    struct Sink final : midiscript::IStepOutput
    {
        std::array<Packet, 12> Packets{};
        size_t Count{};
        void Deliver(_In_ midiscript::ForwardFrom from, _In_ uint32_t, _In_reads_(count) uint32_t const* words,
            _In_ uint8_t count, _In_ uint64_t time, _In_reads_opt_(n) midiscript::VariableValue const* run, _In_ size_t n) noexcept override
        {
            if (!count || Count == Packets.size()) { return; }
            auto& out = Packets[Count++];
            out.Word = words[0];
            out.Time = time;
            out.From = from;
            if (run && n == out.Values.size()) { std::copy_n(run, n, out.Values.begin()); }
        }
    };
}

class SequencerMidiScriptTests : public WEX::TestClass<SequencerMidiScriptTests>
{
public:
    BEGIN_TEST_CLASS(SequencerMidiScriptTests)
        TEST_CLASS_PROPERTY(L"TestClassification", L"Unit")
    END_TEST_CLASS()

    TEST_METHOD(OnlyReviewedBytesRunAndAnUnapprovedEditKeepsTheOldCopy)
    {
        ReviewFolder local;
        auto sink = std::make_shared<Sink>();
        SequencerMidiScript input{ ScriptPlacement::Input, std::make_shared<SongScriptValues>(), sink };
        auto good = MidiScriptSource::Read("function onMessage(m){m.note += 1; forward(m);}");
        auto changed = MidiScriptSource::Read("throw new Error('edited'); function onMessage(m){}");
        VERIFY_IS_TRUE(good.has_value() && changed.has_value());
        uint32_t note{ 0x20903C60 };
        VERIFY_IS_TRUE(input.Start(*good, local.Approvals) == ScriptStart::AwaitingApproval);
        input.Receive(&note, 1, 100);
        VERIFY_ARE_EQUAL(size_t{ 0 }, sink->Count);
        local.Approvals.Approve(*good);
        VERIFY_IS_TRUE(input.Start(*good, local.Approvals) == ScriptStart::Running);
        VERIFY_IS_TRUE(input.Start(*changed, local.Approvals) == ScriptStart::AwaitingApproval);
        input.Receive(&note, 1, 101);
        VERIFY_ARE_EQUAL(uint32_t{ 0x20903D60 }, sink->Packets[0].Word);
        VERIFY_ARE_EQUAL(uint64_t{ 101 }, sink->Packets[0].Time);
        local.Approvals.Approve(*changed);
        VERIFY_IS_TRUE(input.Start(*changed, local.Approvals) == ScriptStart::LoadFailed);
        VERIFY_ARE_EQUAL(size_t{ 2 }, sink->Count);
        VERIFY_IS_TRUE(sink->Packets[1].From == midiscript::ForwardFrom::Host);
        VERIFY_ARE_EQUAL(uint32_t{ 0x20803D40 }, sink->Packets[1].Word);
        local.Approvals.ForgetAll();
        VERIFY_IS_FALSE(local.Approvals.Allows(*good));
    }

    TEST_METHOD(CheckingRequiresSeparateConsentAndCatchesAnUnknownField)
    {
        ReviewFolder local;
        auto source = MidiScriptSource::Read("function onMessage(m){if(m.kind===Kind.NoteOn){forward(m);m.velcity=2;}}");
        VERIFY_IS_FALSE(CheckMidiScript(*source, ScriptPlacement::Input, false).has_value());
        auto check = CheckMidiScript(*source, ScriptPlacement::Input, true);
        VERIFY_IS_TRUE(check && !check->Passed && check->Error.find(L"velcity") != std::wstring::npos);
        VERIFY_IS_FALSE(local.Approvals.Allows(*source));
        auto throws = MidiScriptSource::Read("throw new Error('at load'); function onMessage(m){}");
        VERIFY_IS_FALSE(CheckMidiScript(*throws, ScriptPlacement::Track, false).has_value());
        check = CheckMidiScript(*throws, ScriptPlacement::Track, true);
        VERIFY_IS_TRUE(check && !check->Passed && check->Error.find(L"at load") != std::wstring::npos);
    }

    TEST_METHOD(CheckingRunsInAFreshSongWithoutTouchingTheLiveRoute)
    {
        ReviewFolder local;
        auto sink = std::make_shared<Sink>();
        auto song = std::make_shared<SongScriptValues>();
        SequencerMidiScript live{ ScriptPlacement::Track, song, sink };
        auto source = MidiScriptSource::Read("function onMessage(m){shared.value1=(shared.value1||0)+1;forward(m);}");
        local.Approvals.Approve(*source);
        VERIFY_IS_TRUE(live.Start(*source, local.Approvals) == ScriptStart::Running);
        uint32_t note{ 0x20903c60 };
        live.Receive(&note, 1, 123);
        auto result = CheckMidiScript(*source, ScriptPlacement::Track, true);
        VERIFY_IS_TRUE(result && result->Passed);
        VERIFY_ARE_EQUAL(size_t{ 1 }, sink->Count);
        VERIFY_ARE_EQUAL(uint32_t{ 1 }, song->Get(0).Raw);
        VERIFY_IS_TRUE(live.State() == midiscript::StepState::Running);
    }

    TEST_METHOD(InputPassThroughKeepsOriginalAndRevocationStopsTheOldCopy)
    {
        ReviewFolder local;
        MidiScriptApprovals otherWindow{ local.File };
        auto sink = std::make_shared<Sink>();
        SequencerMidiScript input{ ScriptPlacement::Input, std::make_shared<SongScriptValues>(), sink, midiscript::OnError::PassThrough };
        auto source = MidiScriptSource::Read("function onMessage(m){m.note=20;forward(m);throw new Error('test');}");
        uint32_t note{ 0x20903c60 };
        input.Receive(&note, 1, 200);
        VERIFY_ARE_EQUAL(size_t{ 0 }, sink->Count);
        otherWindow.Approve(*source);
        VERIFY_IS_TRUE(input.Start(*source, local.Approvals) == ScriptStart::Running);
        input.Receive(&note, 1, 202);
        VERIFY_ARE_EQUAL(size_t{ 1 }, sink->Count);
        VERIFY_IS_TRUE(sink->Packets[0].From == midiscript::ForwardFrom::PassThrough);
        VERIFY_ARE_EQUAL(note, sink->Packets[0].Word);
        VERIFY_ARE_EQUAL(uint64_t{ 202 }, sink->Packets[0].Time);
        otherWindow.ForgetAll();
        VERIFY_IS_TRUE(input.StopIfRevoked(local.Approvals.ApprovedHashes()));
        auto afterStop = sink->Count;
        input.Receive(&note, 1, 203);
        VERIFY_ARE_EQUAL(afterStop, sink->Count);
        VERIFY_IS_TRUE(input.State() == midiscript::StepState::Stopped);
    }

    TEST_METHOD(TrackBranchesGetIndependentRunValuesAndShareOnlyThisSong)
    {
        ReviewFolder local;
        auto song = std::make_shared<SongScriptValues>();
        auto sink = std::make_shared<Sink>();
        SequencerMidiScript input{ ScriptPlacement::Input, song, sink };
        auto track = std::make_shared<SequencerMidiScript>(ScriptPlacement::Track, song, sink);
        auto source = MidiScriptSource::Read("function onMessage(m){if(m.note===undefined)return; run.value1=3;shared.value1=1;forward(m);}");
        auto branch = MidiScriptSource::Read("function onMessage(m){m.note+=run.value1+shared.value1;run.value1=9;shared.value1+=1;forward(m);}");
        local.Approvals.Approve(*source);
        local.Approvals.Approve(*branch);
        VERIFY_IS_TRUE(input.Start(*source, local.Approvals) == ScriptStart::Running);
        VERIFY_IS_TRUE(track->Start(*branch, local.Approvals) == ScriptStart::Running);
        uint32_t clock{ 0x10F80000 }, note{ 0x20903C60 };
        input.Receive(&clock, 1, 65);
        input.Receive(&note, 1, 66);
        VERIFY_ARE_EQUAL(size_t{ 1 }, sink->Count);
        auto const incoming = sink->Packets[0];
        auto sibling = std::make_shared<SequencerMidiScript>(ScriptPlacement::Track, song, sink);
        VERIFY_IS_TRUE(sibling->Start(*branch, local.Approvals) == ScriptStart::Running);
        MidiScriptRoutes routes{};
        routes.Tracks = { { L"A", track }, { L"B", sibling }, { L"idle", sibling } };
        struct Route { std::wstring TrackId, SourceId; bool NeedsScript; };
        std::vector<Route> echo{ { L"A", L"keys", true }, { L"no script", L"keys", false }, { L"idle", L"pedal", true } };
        std::vector<Route> arp{ { L"A", L"keys", true }, { L"B", L"keys", true } };
        int ordinary{};
        DispatchTrackScripts(&routes, &incoming.Word, 1, incoming.Time, incoming.Values, true,
            [&](auto const& id) { return ListensToScriptInput(id, L"keys", echo, arp, std::equal_to<>{}); }, [&](ScriptTrackSelection selection)
        {
            VERIFY_IS_FALSE(selection.Includes(L"A", true));
            VERIFY_IS_FALSE(selection.Includes(L"B", true));
            VERIFY_IS_FALSE(selection.Includes(L"new slot not installed yet", true));
            VERIFY_IS_TRUE(selection.Includes(L"no script", false));
            ++ordinary;
        });
        VERIFY_ARE_EQUAL(1, ordinary);
        VERIFY_ARE_EQUAL(size_t{ 3 }, sink->Count);
        VERIFY_ARE_EQUAL(uint32_t{ 0x20904060 }, sink->Packets[1].Word);
        VERIFY_ARE_EQUAL(uint32_t{ 0x20904160 }, sink->Packets[2].Word);
        VERIFY_ARE_EQUAL(uint64_t{ 66 }, sink->Packets[2].Time);
        VERIFY_ARE_EQUAL(uint32_t{ 3 }, song->Get(0).Raw);
        VERIFY_IS_FALSE(SongScriptValues{}.Get(0).IsSet);
    }

    TEST_METHOD(ReviewShowsHiddenTextAndNeverTrustsAPartlyDamagedList)
    {
        ReviewFolder local;
        auto script = MidiScriptSource::Read("\xEF\xBB\xBFlet x = '\xE2\x80\xAE';");
        VERIFY_IS_TRUE(script && script->HasHiddenCharacters());
        VERIFY_IS_TRUE(script->ReviewText() == L"let x = '<U+202E>';");
        VERIFY_IS_FALSE(MidiScriptSource::Read(std::string(256 * 1024 + 1, ' ')).has_value());
        VERIFY_IS_FALSE(MidiScriptSource::Read("\xC0\x80").has_value());
        local.Approvals.Approve(*script);
        auto other = MidiScriptSource::Read(script->Bytes().substr(3));
        VERIFY_IS_FALSE(local.Approvals.Allows(*other));
        auto file = midiapp::ReadFileBytes(local.File.c_str(), 1024);
        file.Bytes.push_back('X');
        VERIFY_IS_TRUE(midiapp::WriteFileBytes(local.File.c_str(), file.Bytes).Succeeded());
        VERIFY_IS_FALSE(local.Approvals.Allows(*script));
    }

    TEST_METHOD(InputShelfListsOnlyLocalScriptsAndLoadsTheReviewedSnapshot)
    {
        ReviewFolder local;
        std::filesystem::create_directories(local.Folder);
        auto file = local.Folder / L"Pedal.JS";
        VERIFY_IS_TRUE(midiapp::WriteFileBytes(file.c_str(), std::string_view{ "first" }).Succeeded());
        VERIFY_IS_TRUE((ListInputScripts(local.Folder) == std::vector<std::wstring>{ L"Pedal.JS" }));
        auto original = ReadInputScript(local.Folder, L"Pedal.JS");
        VERIFY_IS_TRUE(midiapp::WriteFileBytes(file.c_str(), std::string_view{ "second" }).Succeeded());
        local.Approvals.Approve(original);
        VERIFY_IS_FALSE(local.Approvals.Allows(ReadInputScript(local.Folder, L"Pedal.JS")));
        for (auto name : { L"..\\outside.js", L"D:relative.js", L"NUL.js", L"file:stream.js", L"folder/x.js" })
        {
            VERIFY_IS_FALSE(IsInputScriptName(name));
        }
    }
};
