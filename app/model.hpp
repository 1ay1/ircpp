#pragma once
// app/model.hpp — everything the program knows, and everything that can happen
//
// Model is the client (core::Client), the live links, and the view state of
// every window. Msg is one alternative per thing that can happen; the
// program's update() is the only place a Model changes.

#include "logger.hpp"
#include "networks.hpp"
#include "tool_state.hpp"
#include "view_sync.hpp"

#include <ircpp/core/client.hpp>
#include <ircpp/core/settings.hpp>
#include <ircpp/net/link.hpp>
#include <ircpp/spell/spell.hpp>
#include <ircpp/ui.hpp>
#include <ircpp/ui/menu_nav.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace ircpp::app {

using namespace ircpp::ui;

// ── messages ────────────────────────────────────────────────────────────

/// The text fields outside the input box that take typing.
enum class Field : std::uint8_t {
    none,
    nick1, nick2, nick3, user, find,           ///< the Network List
    rename,                                    ///< a network's name, edited in the list
    ne_nick, ne_nick2, ne_real, ne_user, ne_password,   ///< Edit Network's entries
    ne_cell,                                   ///< a cell of Edit Network's list
    jump,                                      ///< Jump To's search
    prompt,                                    ///< the one-line prompt
    cl_find,                                   ///< the Channel List's Find
    pref,                                      ///< a Preferences entry (ToolsState::prefs.edit.row)
    te_cell,                                   ///< a text event's format, edited in place
    el_cell,                                   ///< a cell of a Settings list, edited in place
    bnc,                                       ///< Connect to a Bouncer's entries (ToolsState::bnc.row)
};

namespace msg {
struct Net        { core::ServerId server; int generation; net::Event event; };
struct Second     {};
struct FocusRow   { int row; };
struct FoldRow    { int row; };
struct MenuBar    { int i; };
struct MenuRow    { int level; int i; };
struct PopupRow   { int level; int i; };
struct Dismiss    {};
struct NickMenu   { int user; Vec2 at; };
struct TabMenu    { int row; Vec2 at; };
struct ChatMenu   { Vec2 at; int line = -1; };          ///< line: the view line under the pointer
struct React      { int line; std::string emoji; };     ///< a reaction chip under view line `line`
struct ShowLine   { int line; };                        ///< bring view line `line` into sight (a reply's quote)
struct Follow     { std::string nick; };                ///< follow this person's conversation (again: stop; "": stop)
struct CloseReply {};                                   ///< the reply bar's ×
struct ToggleFold { int line; };                        ///< open or fold back view line `line`'s run of joins and parts
struct KeyDown    { Key key; Mods mods; };
struct Typed      { std::string text; };
struct Pasted     { std::string text; };
struct ScrollChat { float dy; };
struct ScrollUsers{ float dy; };
struct JumpBottom {};
struct PaneGrab   { int i; };
struct PaneDrag   { int i; float dx; };
struct ChatPress  { float x, y; int count; };   ///< y in content space
struct ChatDrag   { float x, y; };
struct PickUser   { int i; bool open; };     ///< open: a double-click opens a query
struct UserButton { int i; };
struct Quit       {};
// the Network List and Edit Network windows
struct WinKey     { std::uint64_t window; Key key; Mods mods; };
struct WinText    { std::uint64_t window; std::string text; };
struct FocusField { Field field; };
struct NetPick    { int row; bool open; };   ///< open: double-click connects
struct NetButton  { int i; };                ///< Add, Remove, Edit, Sort, Favor, Bouncer
struct NetCheck   { int i; };                ///< 0 skip on startup, 1 favourites only
struct NetConnect {};
struct NetClose   {};
struct EditTab    { int i; };
struct EditRow    { int i; bool open; };
struct EditButton { int i; };                ///< Add, Remove, Edit
struct EditCheck  { int i; };
struct EditClose  {};
// the pointer, the way a toolkit tracks it
struct Hover      { nav::Area area; int i; };       ///< entered a menu bar title or a menu row
struct Unhover    { nav::Area area; int i; };       ///< left it
enum class Bar : std::uint8_t { chat, users, tree, list };
struct ScrollTree { float dy; float dx = 0; bool tabs = false; };
struct ScrollList { std::uint64_t area; float dy; };   ///< the wheel over a tool window's list
struct BncProbe   { int gen; net::Event event; };       ///< Stay online's check, talking
struct BncTick    {};                                  ///< Stay online's clock
struct CmdPick    { int i; };                          ///< a click on the "/" command list
struct BarPress   { Bar bar; ScrollPart part; float y; std::uint64_t list = 0; };   ///< list: a tool list's id (Bar::list)
struct BarDrag    { Bar bar; ScrollPart part; float travel; std::uint64_t list = 0; };
struct InputPress { float x; int count; bool extend; };
struct InputDrag  { float x; };
struct Blink      {};                               ///< the caret's blink
struct LinkHover  { int line; };                    ///< -1: off every link
struct OpenLink   { int k; };                       ///< ChatState::urls[k]
struct LinkMenu   { int k; Vec2 at; };
struct InputMenu  { Vec2 at; int byte = -1; };      ///< byte: where in the text the click was
struct FieldPress { Field field; float x; int count; bool extend; int row = -1; };   ///< a press in a dialog entry (row: a Preferences row)
struct FieldDrag  { float x; };
struct WindowFocus{ bool focused; };
// the windows the menus open
struct OpenTool   { Tool tool; };
struct CloseTool  { Tool tool; };
/// A click in a tool window: which control (`part`), which of them (`i`),
/// and where that control's top-left is in its window (for a dropdown).
struct ToolHit    { Tool tool; int part; int i; int count; Vec2 at{}; };
}  // namespace msg

using Msg = std::variant<msg::Net, msg::Second, msg::FocusRow, msg::FoldRow, msg::MenuBar, msg::MenuRow, msg::PopupRow,
                         msg::Dismiss, msg::NickMenu, msg::TabMenu, msg::ChatMenu, msg::KeyDown, msg::Typed, msg::Pasted,
                         msg::ScrollChat, msg::ScrollUsers, msg::JumpBottom, msg::PaneGrab, msg::PaneDrag, msg::ChatPress,
                         msg::ChatDrag, msg::PickUser, msg::UserButton, msg::Quit, msg::WinKey, msg::WinText,
                         msg::FocusField, msg::NetPick, msg::NetButton, msg::NetCheck, msg::NetConnect, msg::NetClose,
                         msg::EditTab, msg::EditRow, msg::EditButton, msg::EditCheck, msg::EditClose, msg::Hover,
                         msg::Unhover, msg::BarPress, msg::BarDrag, msg::InputPress, msg::InputDrag, msg::Blink,
                         msg::LinkHover, msg::OpenLink, msg::LinkMenu, msg::InputMenu, msg::WindowFocus, msg::ScrollTree,
                         msg::FieldPress, msg::FieldDrag, msg::OpenTool, msg::CloseTool, msg::ToolHit, msg::ScrollList,
                         msg::CmdPick, msg::BncProbe, msg::BncTick, msg::React, msg::ShowLine, msg::CloseReply, msg::ToggleFold,
                         msg::Follow>;

// ── the model ───────────────────────────────────────────────────────────

/// One live connection: the link and which connect() made it.
struct Conn {
    core::ServerId             server{};
    int                        generation = 0;
    std::shared_ptr<net::Link> link;
};

inline constexpr std::uint64_t network_list_window = 1;
inline constexpr std::uint64_t network_edit_window = 2;

struct Model {
    core::Client client;
    std::vector<Conn> conns;

    // what's drawn
    MainWindowState win;
    Prefs           prefs;
    bool            dark = false;
    std::string     theme;          ///< ui::skins() id; empty: the default
    Rows            rows;
    ViewSync        synced;
    std::string     title;

    // the input box's memory
    edit::History    history;
    edit::Completion completion;

    // gestures in progress
    float           pane_at_press = 0;
    std::string     popup_nick;          ///< whose nick menu is open
    core::SessionId popup_session{};     ///< whose tab menu is open
    std::string     popup_url;           ///< whose link menu is open
    int             popup_line = -1;     ///< the chat line the chat menu is about (a view line)
    std::string     reply_msgid;         ///< the message the reply bar answers
    core::SessionId typing_in{};         ///< where we last said we were typing
    core::Time      typing_sent{};       ///< ... and when
    enum class PopupFor : std::uint8_t { none, nick, tab, chat, link, input };
    PopupFor        popup_for = PopupFor::none;   ///< what the open right-click menu is about

    // the caret blinks for a while after the last keystroke, then rests on
    bool            blinking = false;
    int             blink_ticks = 0;     ///< blinks left before it rests
    bool            window_focused = true;
    bool            notifications = true;   ///< desktop notifications for highlights and private messages
    bool            notify_when_focused = false;   ///< ... even while the window has focus
    bool            cmd_hints = true;       ///< the "/" command list while typing a command
    std::string     sound = "None";         ///< played for what notifies you
    bool            sound_when_focused = false;
    std::string     nick_suffix = ": ";     ///< what Tab puts after a nick at the start of a line
    int             paste_mode = 0;         ///< 0 ask first, 1 send each line, 2 keep as one line
    int             paste_max = 3;          ///< ... ask for pastes over this many lines
    int             smart_minutes = 30;     ///< the smart filter's window (used when it's on)
    std::vector<std::string> paste_lines;   ///< a paste waiting for "Send"
    core::SessionId paste_to{};
    std::shared_ptr<Logger> logger = std::make_shared<Logger>();   ///< shared: screenshots copy the model
    double          idle_reported = 0;      ///< the computer's idle time last tick (auto-away)
    /// scroll positions of the lists that keep none of their own (views
    /// make them on first use, so the model's copy is mutable)
    mutable ui::Scrolls scrolls;
    int             shown_current = -1;     ///< the tree row last scrolled into view

    // what's saved: who you are, the networks
    core::UserInfo                   user;
    std::vector<core::NetworkConfig> networks = builtin_networks();
    bool                             skip_network_list = false;
    std::optional<std::filesystem::path> settings_file;   ///< none: nothing is saved (--demo, tests)

    // the Network List and Edit Network
    bool                       netlist_open = true;
    NetworkListState           netlist;
    std::vector<int>           netlist_rows;   ///< shown row -> index in `networks`
    std::optional<std::size_t> editing;        ///< the network Edit Network shows
    NetworkEditState           netedit;
    Field                      field = Field::none;
    int                        field_caret = -1;    ///< the focused field's caret (bytes; -1: the end)
    int                        field_anchor = -1;   ///< its selection's other end (-1: none)

    // the other windows
    ToolsState                 tools;

    // spelling: the platform's checker (shared: screenshots copy the model)
    std::shared_ptr<spell::Checker> spell = std::make_shared<spell::Off>();
    bool                       spell_on = true;
    std::string                spell_lang = "Automatic";   ///< a dictionary's code, or Automatic
    std::vector<std::string>   spell_ignored;       ///< "Ignore All" this session
    std::string                spell_text;          ///< the input last checked ...
    int                        spell_caret = -2;    ///< ... and where its caret was (-2: check again)
    spell::Range               popup_word{-1, -1};  ///< the misspelled word the input menu is about
    std::vector<std::string>   popup_suggestions;
};

}  // namespace ircpp::app
