// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of Windows MIDI Services
// Further information: https://aka.ms/midi
// ============================================================================

// The command registry: every command in the app (window management and the app's own), its
// default shortcuts, the user's overrides on top of them, conflict checks, and turning key
// presses into commands.
//
// Plain C++ with no WinUI in it. The keyboard settings window lists Commands() and Groups(),
// shows Effective() and FindConflicts(), and calls ConflictsFor() before it keeps new keys. The
// app's windows send each key press to HandleKey().
//
// Commands also run from the command line, macros, and scripts: Start() runs one with arguments
// and a source, and asks what it wasn't given through the prompt host (CommandRun.h). Every run,
// however it started, reaches the run listeners when it ends; that's the history.

#pragma once

#include "CommandRun.h"
#include "Params.h"
#include "Shortcuts.h"
#include "Value.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace commandkit
{
    // The id of the run CommandRegistry::Ask makes, so a view can tell a question apart from a command.
    inline constexpr wchar_t AskCommandId[] = L"commandkit.ask";

    struct CommandInfo
    {
        std::wstring id;          // stable, never shown, like "window.nextPane"
        std::wstring name;        // "Next pane"
        std::wstring group;       // a path like "Window > Panes"
        std::wstring description;
        std::vector<Shortcut> defaults;
        std::wstring scope;       // empty: everywhere; otherwise only there, like "pane:tracks"
        bool standard = false;    // the command IS a standard Windows key's usual job (F6 next
                                  // pane, Ctrl+C copy), so the "expected keys" check skips it

        // For the command line, scripts, and the node editor.
        std::wstring lineName;           // one word, like "NextPane"; empty makes one from name. Always English
        std::wstring translatedLineName; // the line name in the app's language, like "NächsterBereich"; empty when the app isn't translated
        std::vector<ParamInfo> params;   // what it asks for, in the order it asks
        std::optional<ParamInfo> result; // what it gives back, if anything
        bool changesProject = false;     // one undo step per run
        bool hasDialog = false;          // shows a dialog box unless run with noDialog
        bool insideOther = false;        // may run while another command is asking (zoom, scroll)
        bool recordable = true;          // written to the history
        bool hidden = false;             // for scripts and other programs only: never in the command
                                         // palette, the menus, or the keyboard shortcuts list
    };

    struct Conflict
    {
        enum class Kind
        {
            App,      // another command in this app uses the same keys where both apply
            Windows,  // Windows keeps these keys for itself
            Expected, // every Windows app is expected to use these keys for a certain job
        } kind;

        std::wstring commandId;
        Shortcut shortcut;
        std::wstring otherCommandId; // for App only
        std::wstring reason;         // plain words, for the screen and screen readers
    };

    enum class KeyResult
    {
        NotHandled,
        Handled,
        Waiting, // the first chord of a two-chord shortcut; waiting for the second
    };

    class CommandRegistry
    {
    public:
        // False if a command with this id is already registered. A command with no run function
        // is listed and checked like any other, but key presses never pick it.
        bool Register(_In_ CommandInfo info, _In_ std::function<void()> run = {}, _In_ std::function<bool()> canRun = {});

        // A command that takes arguments, asks, and gives back a result. whyNot returns why it can't
        // run right now, in plain words ("No track is selected"), or nothing when it can. False if
        // the id, or a lineName set in info, is already taken. A line name made from the name that
        // another command already has falls back to the id.
        bool Register(_In_ CommandInfo info, _In_ CommandBody body, _In_ std::function<std::wstring()> whyNot = {});

        // Takes a command out of the registry (a toolbar button that was removed or renamed). Its
        // shortcut overrides stay, so a command registered again with the same id keeps its keys.
        // A run that's still going keeps working: the command's info stays alive until the
        // registry goes. False if no command has this id.
        bool Unregister(_In_ std::wstring const& id);

        // Called after a command is registered or unregistered, so lists of commands can update.
        // The number removes the listener (RemoveListener).
        int AddCommandsListener(_In_ std::function<void()> listener);

        // Why the command can't run now, or nothing when it can.
        std::wstring WhyNot(_In_ std::wstring const& id) const;

        // Runs a command. The run may finish before this returns, or wait at a prompt. Null only for
        // an id nobody registered.
        std::shared_ptr<CommandRun> Start(_In_ std::wstring const& id, _In_ RunOptions options = {});

        // Records something the app already did without running a command (a pane dragged out with
        // the mouse) as the command that does the same, so the history and macros have it.
        std::shared_ptr<CommandRun> Report(_In_ std::wstring const& id, _In_ Record args, _In_ Source source, _In_ std::wstring message = {});

        // Asks one question with no command around it, as a script's ask does. The run's result is
        // the answer. It isn't written to the history.
        std::shared_ptr<CommandRun> Ask(_In_ ParamInfo question, _In_ RunOptions options = {});

        // The command a command line names: its id, line name (English or translated), or name,
        // ignoring case. englishOnly is the command line's _ prefix: only ids and English line names.
        CommandInfo const* FindByName(_In_ std::wstring_view text, _In_ bool englishOnly = false) const;

        void SetUndo(_In_opt_ IUndo* undo) { m_undo = undo; }
        IUndo* Undo() const { return m_undo; }
        void SetPromptHost(_In_opt_ IPromptHost* host) { m_host = host; }
        IPromptHost* PromptHost() const { return m_host; }

        // Called when any run ends, and when overrides change. The number removes the listener.
        int AddRunListener(_In_ std::function<void(CommandRun const&)> listener);
        int AddOverridesListener(_In_ std::function<void()> listener);
        void RemoveListener(_In_ int token);

        CommandInfo const* Find(_In_ std::wstring const& id) const;
        std::vector<CommandInfo const*> Commands() const; // in the order they were registered

        // Every group path in use, sorted, with the groups above them: a command in
        // "Window > Panes" gives "Window" and "Window > Panes". Parents always come before their
        // children. Commands with no group aren't in any.
        std::vector<std::wstring> Groups() const;

        // An override replaces all of a command's default shortcuts. An empty list means "no
        // shortcut at all", which isn't the same as having no override. Overrides can be set for
        // ids that aren't registered (yet); they apply once a command with that id registers.
        void SetOverride(_In_ std::wstring const& id, _In_ std::vector<Shortcut> shortcuts);
        void ClearOverride(_In_ std::wstring const& id);
        void ClearAllOverrides();
        bool IsOverridden(_In_ std::wstring const& id) const;
        std::vector<Shortcut> Effective(_In_ std::wstring const& id) const;

        // {"format": 1, "overrides": {"window.nextPane": ["F6"], "app.save": []}}
        // Overrides for ids that aren't registered are written back as they were read, and so are
        // overrides whose keys this version can't read, so a newer version's settings survive.
        // LoadOverrides replaces every override, or changes nothing and returns false.
        std::wstring OverridesToJson() const;
        bool LoadOverrides(_In_ std::wstring_view json, _Out_opt_ std::wstring* error = nullptr);

        // The same, to and from a UTF-8 file. Loading a file that isn't there clears nothing and
        // returns true (nobody has changed a shortcut yet). A file that can't be checked or read
        // changes nothing and returns false.
        bool SaveOverridesFile(_In_ std::filesystem::path const& path, _Out_opt_ std::wstring* error = nullptr) const;
        bool LoadOverridesFile(_In_ std::filesystem::path const& path, _Out_opt_ std::wstring* error = nullptr);

        // Every conflict of every registered command's effective shortcuts. A clash between two
        // commands is listed once for each of them.
        std::vector<Conflict> FindConflicts() const;

        // Conflicts a shortcut would have if a command with this scope used it. ignoreCommandId
        // is the command being changed: it isn't compared with itself, and if it's marked
        // standard the expected-keys check is skipped.
        std::vector<Conflict> ConflictsFor(_In_ Shortcut const& shortcut, _In_ std::wstring const& scope, _In_ std::wstring const& ignoreCommandId = {}) const;

        // activeScopes is innermost first, like { L"pane:tracks" }; commands for everywhere are
        // tried last. Presses of Shift, Ctrl, Alt or Win on their own are ignored (they come
        // before the second chord) and return Waiting if a first chord is pending.
        KeyResult HandleKey(_In_ KeyChord chord, _In_ std::vector<std::wstring> const& activeScopes);

        // While scope is active, alias is too, right after it: commands one name scopes can work in
        // several panes ("pane:graphs" and "pane:patterns" both reach "graph:editor", the shared node
        // editor's commands). Conflicts count a command in alias as in each of its scopes.
        void AddScopeAlias(_In_ std::wstring const& scope, _In_ std::wstring const& alias);
        void RemoveScopeAlias(_In_ std::wstring const& scope, _In_ std::wstring const& alias);

        // "Ctrl+K was pressed. Waiting for the second key." while waiting, otherwise empty.
        std::wstring PendingText() const;
        void CancelPending();

        // While a capture is set, every key press HandleKey gets (but Shift, Ctrl, Alt, or Win on
        // their own) goes to it instead of running a command, and HandleKey says Handled. The
        // Commands window uses this while you press the keys for a new shortcut. An empty
        // function ends the capture.
        void SetKeyCapture(_In_ std::function<void(KeyChord)> capture);
        bool Capturing() const { return static_cast<bool>(m_capture); }

        // True while HandleKey is picking a command for a key press, so a whyNot can tell a key press from a run
        // that came another way (the command line, a menu, a script): Space can go to a focused text box when it's
        // pressed, and the same command still run from the command line.
        bool HandlingKey() const { return m_handlingKey; }

    private:
        friend class CommandRun;

        struct Entry
        {
            CommandInfo info;
            std::function<void()> run;
            std::function<bool()> canRun;
            CommandBody body;
            std::function<std::wstring()> whyNot;
        };

        bool Add(_In_ std::unique_ptr<Entry> entry, _In_ bool lineNameGiven);
        std::wstring WhyNotOf(_In_ Entry const& entry) const;
        std::shared_ptr<CommandRun> StartEntry(_In_ Entry const& entry, _In_ RunOptions options);
        void RunFinished(_In_ CommandRun& run);
        void NotifyOverrides();

        Entry const* FindEntry(_In_ std::wstring const& id) const;
        std::vector<Shortcut> const& EffectiveOf(_In_ Entry const& entry) const;
        bool CanRun(_In_ Entry const& entry) const;
        bool CanRunForKey(_In_ Entry const& entry);     // CanRun with HandlingKey() true
        void Check(_In_ Shortcut const& shortcut, _In_ std::wstring const& scope, _In_ std::wstring const& commandId, _In_ bool standard, _Inout_ std::vector<Conflict>& out) const;
        bool ScopesMeet(_In_ std::wstring const& a, _In_ std::wstring const& b) const;
        std::vector<std::pair<std::wstring, std::wstring>> m_scopeAliases; // scope, alias

        std::vector<std::unique_ptr<Entry>> m_entries; // pointers stay valid as more register
        std::vector<std::unique_ptr<Entry>> m_removed; // unregistered, kept for runs that still point at them
        std::vector<std::pair<int, std::function<void()>>> m_commandsListeners;
        void NotifyCommands();
        std::map<std::wstring, std::vector<Shortcut>> m_overrides;
        std::map<std::wstring, std::vector<std::wstring>> m_unreadable; // as text, kept for writing back
        std::optional<KeyChord> m_pending;
        std::function<void(KeyChord)> m_capture;
        bool m_handlingKey = false;

        IUndo* m_undo = nullptr;
        IPromptHost* m_host = nullptr;
        int m_nextToken = 1;
        std::vector<std::pair<int, std::function<void(CommandRun const&)>>> m_runListeners;
        std::vector<std::pair<int, std::function<void()>>> m_overridesListeners;
    };
}
