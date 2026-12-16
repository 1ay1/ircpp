// app/main.cpp — ircpp, the IRC client
//
//   ircpp                              the Network List, then whatever you connect to
//   ircpp --connect irc.libera.chat[:6697] [--nick me] [--join #chan] [--plain]
//   ircpp --demo                       a scripted network, nothing sent anywhere
//   ircpp --demo --png out.png [--dark] [--size W H] [--dpi S]
//   ircpp --headless                   scripted self-check (CI)
//
// The program is an Elm loop (mayag on jaal): Model is everything on screen
// plus the client; Msg is everything that can happen; update() is the only
// place either changes. Sockets run as jaal streams, one per connection,
// and report back as msg::Net; the client answers with core::Effects,
// which apply() carries out.

#include "demo_network.hpp"
#include "model.hpp"
#include "network_windows.hpp"
#include "view_sync.hpp"

#include <ircpp/core/client.hpp>
#include <ircpp/core/commands.hpp>
#include <ircpp/net/link.hpp>
#include <ircpp/ui.hpp>
#include <ircpp/ui/input_edit.hpp>
#include <ircpp/ui/menu_nav.hpp>

#include <mayag/backend/tiled.hpp>

#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// A Link is internally synchronized (a mutex around its queue, a self-pipe to
// wake its loop): the UI thread queues lines while the stream thread runs it.
template <>
inline constexpr bool jaal::sendable_opt_in<std::shared_ptr<ircpp::net::Link>> = true;

namespace ircpp::app {

using namespace std::chrono_literals;

/// std::visit with one lambda per alternative
template <class... F> struct overloaded : F... { using F::operator()...; };

namespace {
Vec2 g_pointer{};   ///< the last pointer position: where a right-click menu opens (input is single-threaded)

/// What the command line asked for; init() starts the model from it.
struct Startup {
    bool demo = false, dark = false;
    std::string theme;             ///< --theme
    bool persist = false;          ///< read and write ~/.config/ircpp/ircpp.conf
    std::optional<core::NetworkConfig> connect;
};
Startup g_startup;
}  // namespace

// ── the program ─────────────────────────────────────────────────────────

struct ClientApp {
    using Model = app::Model;
    using Msg   = app::Msg;
    using Cmd   = mayag::Cmd<Msg, set_title, write_clipboard, read_clipboard>;
    using Sub   = mayag::Sub<Msg>;

    static Cmd init(Model& m) {
        m.prefs.pane_left = 150;
        m.prefs.pane_right = 140;
        if (g_startup.persist) {
            m.settings_file = core::config_dir() / "ircpp.conf";
            if (auto s = core::load_settings(*m.settings_file)) networks::apply_settings(m, *s);
            else std::fprintf(stderr, "ircpp: %s\n", s.error().c_str());
        }
        m.dark = m.dark || g_startup.dark;
        if (!g_startup.theme.empty()) m.theme = g_startup.theme;
        m.netlist_open = !m.skip_network_list;
        Cmd c;
        if (g_startup.demo) {
            (void)play_demo(m.client, core::Clock::now());
            m.netlist_open = false;
        }
        if (g_startup.connect) c = connect_to(m, *g_startup.connect);
        else if (!g_startup.demo)
            for (std::size_t i = 0; i < m.networks.size(); ++i)
                if (m.networks[i].autoconnect) c = Cmd::batch(std::move(c), connect_network(m, i));
        return settle(m, std::move(c));
    }

    /// Every message: handle it, then bring the view up to date.
    template <class M>
    static Cmd update(Model& m, M x) { return settle(m, handle(m, std::move(x))); }

    // ── look ───────────────────────────────────────────────────────────
    static Look look_of(const Model& m) {
        Look L = Look::of(m.theme, m.dark);
        L.prefs = m.prefs;
        return L;
    }
    static Theme theme(const Model& m) { return look_of(m).theme(); }

    static Node view(const Model& m) {
        const Look L = look_of(m);
        Ui u{L, ctx()};
        return main_window(u, m.win);
    }

    static std::vector<WindowSpec> windows(const Model& m) {
        std::vector<WindowSpec> out;
        if (m.netlist_open)
            out.push_back({.id = network_list_window, .title = "Network List - ircpp", .size = window_size("network-list")});
        if (m.editing)
            out.push_back({.id = network_edit_window, .title = std::format("Edit {} - ircpp", m.netedit.name),
                           .size = window_size("network-edit")});
        return out;
    }
    static Node window_view(const Model& m, std::uint64_t id) {
        const Look L = look_of(m);
        Ui u{L, ctx()};
        if (id == network_edit_window) return network_edit(u, m.netedit);
        return network_list(u, m.netlist);
    }

    static Sub subscribe(const Model& m) {
        std::vector<Sub> subs;
        subs.push_back(Sub::every(1s, msg::Second{}));
        for (const Conn& c : m.conns)
            subs.push_back(Sub::stream(std::format("link:{}:{}", std::to_underlying(c.server), c.generation),
                                       &link_body, c.server, c.generation, c.link));
        return Sub::batch(std::move(subs));
    }

    // ── input → messages ───────────────────────────────────────────────
    static std::optional<Msg> on(const Model&, const MouseMove& mv) {
        g_pointer = mv.position;
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Clicked& c);
    static std::optional<Msg> on(const Model& m, const Pressed& p) {
        if (p.button != MouseButton::left) return std::nullopt;
        if (const int i = which(p.node, "pane", 2); i >= 0) return msg::PaneGrab{i};
        if (p.node == node_id("chat")) return msg::ChatPress{p.local.y + m.win.sess.chat.scroll.offset.y};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Dragged& d) {
        if (const int i = which(d.node, "pane", 2); i >= 0) return msg::PaneDrag{i, d.travel.x()};
        if (d.node == node_id("chat")) return msg::ChatDrag{d.local.y + m.win.sess.chat.scroll.offset.y};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Scrolled& s) {
        if (s.node == node_id("chat")) return msg::ScrollChat{s.delta.y};
        if (s.node == node_id("ulist-area") || which(s.node, "ulist", static_cast<int>(m.win.sess.users.size())) >= 0)
            return msg::ScrollUsers{s.delta.y};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const KeyEvent& k) { return msg::KeyDown{k.key, k.mods}; }
    static std::optional<Msg> on(const Model&, const TextEvent& t) {
        if (t.text.empty() || t.mods.ctrl || t.mods.super) return std::nullopt;
        return msg::Typed{t.text};
    }
    static std::optional<Msg> on(const Model&, const CloseRequest&) { return msg::Quit{}; }
    static std::optional<Msg> on(const Model&, const WindowEvent& e) {
        if (std::holds_alternative<CloseRequest>(e.event))
            return e.window == network_edit_window ? Msg{msg::EditClose{}} : Msg{msg::NetClose{}};
        if (const auto* k = std::get_if<KeyEvent>(&e.event)) return msg::WinKey{e.window, k->key, k->mods};
        if (const auto* t = std::get_if<TextEvent>(&e.event)) {
            if (t->text.empty() || t->mods.ctrl || t->mods.super) return std::nullopt;
            return msg::WinText{e.window, t->text};
        }
        return std::nullopt;
    }

private:
    [[nodiscard]] static int which(std::uint64_t node, std::string_view id, int n) {
        for (int i = 0; i < n; ++i)
            if (node == node_id(id, static_cast<std::size_t>(i))) return i;
        return -1;
    }

    static void link_body(mayag::Sink<Msg> out, std::stop_token stop, core::ServerId id, int gen,
                          std::shared_ptr<net::Link> link) {
        link->run(stop, [&](net::Event e) { (void)out.send(msg::Net{id, gen, std::move(e)}); });
    }

    // ── carrying out the client's effects ──────────────────────────────
    static Conn* conn(Model& m, core::ServerId id) {
        const auto it = std::ranges::find(m.conns, id, &Conn::server);
        return it == m.conns.end() ? nullptr : &*it;
    }

    static Cmd apply(Model& m, core::Effects fx) {
        for (core::Effect& e : fx) {
            std::visit(overloaded{
                [&](core::fx::Send& s) { if (Conn* c = conn(m, s.server)) c->link->send(std::move(s.line)); },
                [&](core::fx::Connect& c) {
                    if (Conn* old = conn(m, c.server)) old->link->close();
                    std::erase_if(m.conns, [&](const Conn& x) { return x.server == c.server; });
                    m.conns.push_back({c.server, c.generation,
                                       std::make_shared<net::Link>(net::Endpoint{c.host, c.port, c.tls, c.verify})});
                },
                [&](core::fx::Disconnect& d) {
                    if (Conn* c = conn(m, d.server)) c->link->close();
                    std::erase_if(m.conns, [&](const Conn& x) { return x.server == d.server; });
                },
                [&](core::fx::Focus& f) { focus(m, f.session); },
                [&](core::fx::Notify&) {},
                [&](core::fx::Beep&) {},
            }, e);
        }
        return {};
    }

    /// After every update: mirror the client into the view, retitle.
    static Cmd settle(Model& m, Cmd c) {
        sync(m.client, m.win, m.rows, m.synced);
        if (m.netlist_open) networks::refresh_list(m);
        if (m.editing) networks::refresh_editor(m);
        m.win.sess.throttle = 0;
        m.win.menu.theme = m.theme;
        m.win.menu.dark = m.dark;
        std::string t = window_title(look_of(m), m.win);
        if (m.client.sessions().empty()) t = "ircpp";
        if (t != m.title) {
            m.title = t;
            return Cmd::batch(std::move(c), Cmd{SetTitle{std::move(t)}});
        }
        return c;
    }

    static void focus(Model& m, core::SessionId id) {
        if (id == core::SessionId{}) return;
        m.client.focus(id);
        m.completion.reset();
        nav::close_popup(m.win);
    }

    static core::Time now() { return core::Clock::now(); }

    // ── the network ────────────────────────────────────────────────────
    static Cmd handle(Model& m, msg::Net n) {
        const Conn* c = conn(m, n.server);
        if (c == nullptr || c->generation != n.generation) return {};   // a link we already dropped
        return std::visit(overloaded{
            [&](net::ev::Opened&) { return apply(m, m.client.on_open(n.server, now())); },
            [&](net::ev::Line& l) { return apply(m, m.client.on_line(n.server, l.text, now())); },
            [&](net::ev::Closed& cl) {
                auto fx = m.client.on_close(n.server, cl.reason, now());
                std::erase_if(m.conns, [&](const Conn& x) { return x.server == n.server; });
                return apply(m, std::move(fx));
            },
            [&](net::ev::Queued& q) {
                m.win.sess.throttle = std::min(static_cast<float>(q.waiting) / 10.0f, 1.0f);
                return Cmd{};
            },
        }, n.event);
    }
    static Cmd handle(Model& m, msg::Second) { return apply(m, m.client.tick(now())); }

    // ── the tree ───────────────────────────────────────────────────────
    static Cmd handle(Model& m, msg::FocusRow r) {
        focus(m, m.rows.at(r.row));
        return {};
    }
    static Cmd handle(Model& m, msg::FoldRow r) {
        const core::SessionId id = m.rows.at(r.row);
        if (std::erase(m.rows.collapsed, id) == 0) m.rows.collapsed.push_back(id);
        return {};
    }
    static void cycle(Model& m, int dir) {
        const int n = static_cast<int>(m.rows.sessions.size());
        if (n == 0) return;
        focus(m, m.rows.at(((m.win.current < 0 ? 0 : m.win.current) + dir + n) % n));
    }

    // ── menus ──────────────────────────────────────────────────────────
    static Cmd handle(Model& m, msg::MenuBar b) {
        const bool same = b.i == m.win.menu_open;
        nav::close_popup(m.win);
        nav::close_menus(m.win);
        if (!same) m.win.menu_open = b.i;
        return {};
    }
    static Cmd handle(Model& m, msg::MenuRow r) {
        if (auto e = nav::click_menu(m.win, r.level, r.i)) return menu_action(m, *e);
        return {};
    }
    static Cmd handle(Model& m, msg::PopupRow r) {
        if (auto e = nav::click_popup(m.win, r.level, r.i)) return popup_action(m, *e);
        return {};
    }
    static Cmd handle(Model& m, msg::Dismiss) {
        nav::close_popup(m.win);
        nav::close_menus(m.win);
        return {};
    }

    static Cmd handle(Model& m, msg::NickMenu n) {
        const auto& users = m.win.sess.users;
        if (n.user < 0 || n.user >= static_cast<int>(users.size())) return {};
        const std::string nick = users[static_cast<std::size_t>(n.user)].nick;
        m.win.sess.user_sel = {n.user};
        m.popup_nick = nick;
        NickInfo info{.nick = nick};
        if (const core::Session* s = m.client.session(m.client.focused()))
            for (const core::Member& mb : s->members)
                if (mb.nick == nick) {
                    info.userhost = mb.host.empty() ? "" : mb.user + "@" + mb.host;
                    info.account = mb.account;
                    info.realname = mb.realname;
                    if (const core::Server* srv = m.client.server(s->server)) info.server = srv->name;
                }
        nav::open_popup(m.win, nick_menu(info), n.at);
        return {};
    }
    static Cmd handle(Model& m, msg::TabMenu t) {
        const core::Session* s = m.client.session(m.rows.at(t.row));
        if (s == nullptr) return {};
        m.popup_session = s->id;
        const TabKind kind = s->kind == core::Kind::server ? TabKind::server
                           : s->kind == core::Kind::query  ? TabKind::dialog : TabKind::channel;
        nav::open_popup(m.win, tab_menu(m.win.chans[static_cast<std::size_t>(t.row)].name, kind), t.at);
        return {};
    }
    static Cmd handle(Model& m, msg::ChatMenu c) {
        nav::open_popup(m.win, text_menu(m.win.menu, m.win.sess.chat.sel_end >= 0), c.at);
        return {};
    }

    /// The main menu's rows, by label.
    static Cmd menu_action(Model& m, const MenuEntry& e) {
        const std::string l = mnemonic_strip(e.label);
        MenuState& ms = m.win.menu;
        const core::SessionId here = m.client.focused();
        const core::Session* s = m.client.session(here);
        if (l == "Network List") open_netlist(m);
        else if (l == "Quit") return quit(m);
        else if (l == "Close") return apply(m, m.client.close(here, now()));
        else if (l == "Disconnect" && s) return apply(m, m.client.disconnect(s->server, {}, now()));
        else if (l == "Reconnect" && s) return apply(m, m.client.connect(s->server, now()));
        else if (l.starts_with("Join a Channel")) { edit::clear(m.win.sess.input); edit::insert(m.win.sess.input, "/join #"); }
        else if (l == "Marked Away" && s) return apply(m, m.client.input(here, ms.away ? "/back" : "/away", now()));
        else if (l == "Clear Text") m.client.clear(here);
        else if (l == "Menu Bar") ms.menubar = !ms.menubar;
        else if (l == "Topic Bar") ms.topicbar = !ms.topicbar;
        else if (l == "User List") ms.userlist = !ms.userlist;
        else if (l == "User List Buttons") ms.ulist_buttons = !ms.ulist_buttons;
        else if (l == "Mode Buttons") ms.mode_buttons = !ms.mode_buttons;
        else if (l == "Dark") { m.dark = !m.dark; networks::save(m); }
        else if (const auto sk = std::ranges::find(skins(), std::string_view{l}, &Skin::name); sk != skins().end()) {
            m.theme = std::string{sk->id};
            networks::save(m);
        }
        else if (l == "Tabs") ms.tree = false;
        else if (l == "Tree") ms.tree = true;
        else if (l == "Off") ms.meters = 0;
        else if (l == "Graph") ms.meters = 1;
        else if (l == "Text") ms.meters = 2;
        else if (l == "Both") ms.meters = 3;
        else if (l == "Copy Selection") return copy(m);
        return {};
    }

    /// The right-click menus' rows, by label.
    static Cmd popup_action(Model& m, const MenuEntry& e) {
        const std::string l = mnemonic_strip(e.label);
        const core::SessionId here = m.client.focused();
        const std::string& n = m.popup_nick;
        const auto run = [&](std::string line) { return apply(m, m.client.input(here, line, now())); };
        if (l == "Open Dialog Window") return run("/query " + n);
        if (l == "User Info (WhoIs)") return run("/whois " + n);
        if (l == "Give Ops") return run("/op " + n);
        if (l == "Take Ops") return run("/deop " + n);
        if (l == "Give Voice") return run("/voice " + n);
        if (l == "Take Voice") return run("/devoice " + n);
        if (l == "Kick") return run("/kick " + n);
        if (l == "Ban") return run("/ban " + n);
        if (l.starts_with("KickBan")) return apply(m, [&] {
            auto fx = m.client.input(here, "/ban " + n, now());
            for (auto x : m.client.input(here, "/kick " + n, now())) fx.push_back(std::move(x));
            return fx;
        }());
        if (l == "Close" && m.popup_session != core::SessionId{}) return apply(m, m.client.close(m.popup_session, now()));
        if (l == "Copy" || l == "Copy Line") return copy(m);
        if (l == "Clear Text") m.client.clear(here);
        return {};
    }

    static Cmd copy(Model& m) {
        const ChatState& ch = m.win.sess.chat;
        if (ch.sel_anchor < 0) return {};
        const int a = std::min(ch.sel_anchor, ch.sel_end < 0 ? ch.sel_anchor : ch.sel_end);
        const int b = std::max(ch.sel_anchor, ch.sel_end < 0 ? ch.sel_anchor : ch.sel_end);
        std::string out;
        for (int i = a; i <= b && i < static_cast<int>(ch.lines.size()); ++i) {
            const ChatLine& l = ch.lines[static_cast<std::size_t>(i)];
            const Split sp = split_tab(l.text);
            out += l.stamp + strip_irc(sp.left) + (sp.left.empty() ? "" : " ") + strip_irc(sp.right) + "\n";
        }
        return Cmd{WriteClipboard{std::move(out)}};
    }

    static Cmd quit(Model& m) {
        networks::save(m);
        Cmd out;
        for (const core::Server& s : m.client.servers())
            if (s.state != core::LinkState::offline) out = Cmd::batch(std::move(out), apply(m, m.client.disconnect(s.id, {}, now())));
        return Cmd::batch(std::move(out), Cmd::quit());
    }
    static Cmd handle(Model& m, msg::Quit) { return quit(m); }

    // ── the keyboard ───────────────────────────────────────────────────
    static Cmd handle(Model& m, msg::KeyDown k);

    static Cmd handle(Model& m, msg::Typed t) {
        if (nav::any_open(m.win)) return {};
        m.completion.reset();
        edit::insert(m.win.sess.input, t.text);
        after_edit(m);
        return {};
    }
    static Cmd handle(Model& m, msg::Pasted p) {
        // a multi-line paste is sent line by line, like typing each one
        std::string_view rest = p.text;
        std::vector<std::string> lines;
        for (std::size_t nl; (nl = rest.find('\n')) != std::string_view::npos; rest.remove_prefix(nl + 1)) {
            std::string line{rest.substr(0, nl)};
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
        }
        if (lines.empty()) {
            edit::insert(m.win.sess.input, p.text);
            after_edit(m);
            return {};
        }
        if (!rest.empty()) lines.emplace_back(rest);
        lines.front().insert(0, m.win.sess.input.text);
        edit::clear(m.win.sess.input);
        Cmd out;
        for (const std::string& l : lines)
            if (!l.empty()) out = Cmd::batch(std::move(out), apply(m, m.client.input(m.client.focused(), l, now())));
        return out;
    }

    static void after_edit(Model& m) {
        SessionView& sv = m.win.sess;
        const std::string& t = sv.input.text;
        sv.cmd_open = !t.empty() && t[0] == '/' && t.find(' ') == std::string::npos;
        CmdPopupState& cp = sv.cmd;
        cp.items.clear();
        cp.hint.clear();
        cp.details.clear();
        if (!sv.cmd_open) return;
        std::string typed = t.substr(1);
        for (char& ch : typed) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        std::string_view group;
        for (const core::CommandInfo& c : core::commands) {
            if (!c.name.starts_with(typed)) continue;
            CmdItem it{"/" + std::string{c.name}, std::string{c.args}, std::string{c.about}, {}};
            if (c.group != group) it.heading = group = c.group;
            cp.items.push_back(std::move(it));
        }
        if (cp.items.empty()) { sv.cmd_open = false; return; }
        cp.selected = std::clamp(cp.selected, 0, static_cast<int>(cp.items.size()) - 1);
        if (typed.empty()) cp.selected = 0;
        const CmdItem& sel = cp.items[static_cast<std::size_t>(cp.selected)];
        cp.hint = sel.name + " " + sel.middle;
        cp.details = sel.desc;
    }

    static Cmd submit(Model& m) {
        InputState& in = m.win.sess.input;
        if (in.text.empty()) return {};
        const std::string line = in.text;
        m.history.push(line);
        edit::clear(in);
        after_edit(m);
        m.win.sess.cmd_open = false;
        m.win.sess.chat.scroll.offset.y = 1.0e9f;
        return apply(m, m.client.input(m.client.focused(), line, now()));
    }

    static void complete(Model& m) {
        std::vector<std::string> names;
        if (const core::Session* s = m.client.session(m.client.focused())) {
            if (s->kind == core::Kind::query) names.push_back(s->name);
            for (const core::Member& mb : s->members) names.push_back(mb.nick);
        }
        for (const core::Session& s : m.client.sessions())
            if (s.kind == core::Kind::channel) names.push_back(s.name);
        if (m.win.sess.input.text.starts_with('/'))
            for (const char* c : {"/away", "/back", "/ban", "/clear", "/close", "/ctcp", "/deop", "/devoice", "/echo", "/help",
                                  "/invite", "/join", "/kick", "/list", "/me", "/mode", "/msg", "/names", "/nick", "/notice",
                                  "/op", "/part", "/query", "/quit", "/quote", "/reconnect", "/server", "/topic", "/voice", "/whois"})
                names.emplace_back(c);
        edit::complete(m.win.sess.input, m.completion, names);
    }

    // ── scrolling, panes, selection ────────────────────────────────────
    static Cmd handle(Model& m, msg::ScrollChat s) {
        m.win.sess.chat.scroll.scroll_by({0, s.dy});
        if (m.win.sess.chat.scroll.at_bottom()) m.win.sess.chat.new_lines = 0;
        return {};
    }
    static Cmd handle(Model& m, msg::ScrollUsers s) {
        m.win.sess.user_scroll.scroll_by({0, s.dy});
        return {};
    }
    static Cmd handle(Model& m, msg::JumpBottom) {
        m.win.sess.chat.scroll.offset.y = 1.0e9f;
        m.win.sess.chat.new_lines = 0;
        return {};
    }
    static Cmd handle(Model& m, msg::PaneGrab g) {
        m.pane_at_press = g.i == 0 ? m.prefs.pane_left : m.prefs.pane_right;
        return {};
    }
    static Cmd handle(Model& m, msg::PaneDrag d) {
        if (d.i == 0) m.prefs.pane_left = std::clamp(m.pane_at_press + d.dx, 60.0f, 600.0f);
        else m.prefs.pane_right = std::clamp(m.pane_at_press - d.dx, 80.0f, 600.0f);
        return {};
    }
    static Cmd handle(Model& m, msg::ChatPress p) {
        ChatState& ch = m.win.sess.chat;
        ch.sel_anchor = ch.line_at(p.y);
        ch.sel_end = -1;
        return {};
    }
    static Cmd handle(Model& m, msg::ChatDrag d) {
        ChatState& ch = m.win.sess.chat;
        if (ch.sel_anchor >= 0) ch.sel_end = ch.line_at(d.y);
        return {};
    }
    static Cmd handle(Model& m, msg::PickUser p) {
        m.win.sess.user_sel = {p.i};
        if (p.open && p.i < static_cast<int>(m.win.sess.users.size()))
            return apply(m, m.client.input(m.client.focused(), "/query " + m.win.sess.users[static_cast<std::size_t>(p.i)].nick, now()));
        return {};
    }
    static Cmd handle(Model& m, msg::UserButton b) {
        const auto& sel = m.win.sess.user_sel;
        if (sel.empty() || b.i < 0 || b.i >= static_cast<int>(m.win.ulist_buttons.size())) return {};
        const std::string nick = m.win.sess.users[static_cast<std::size_t>(sel.front())].nick;
        const std::string& what = m.win.ulist_buttons[static_cast<std::size_t>(b.i)];
        const std::string cmd = what == "Op" ? "/op " : what == "DeOp" ? "/deop " : what == "Ban" ? "/ban "
                              : what == "Kick" ? "/kick " : what == "Dialog" ? "/query " : "";
        if (cmd.empty()) return {};
        return apply(m, m.client.input(m.client.focused(), cmd + nick, now()));
    }

    // ── the Network List ───────────────────────────────────────────────
    static void open_netlist(Model& m) {
        m.netlist_open = true;
        m.field = Field::none;
    }
    static Cmd handle(Model& m, msg::NetPick p) {
        if (m.field == Field::rename) finish_rename(m);
        m.netlist.selected = p.row;
        if (p.open) return handle(m, msg::NetConnect{});
        return {};
    }
    static Cmd handle(Model& m, msg::NetClose) {
        if (m.field == Field::rename) finish_rename(m);
        m.netlist_open = false;
        m.field = Field::none;
        networks::save(m);
        return {};
    }
    static Cmd handle(Model& m, msg::NetConnect) {
        const auto i = networks::network_at(m, m.netlist.selected);
        if (!i) return {};
        m.netlist_open = false;
        m.field = Field::none;
        networks::save(m);
        return connect_network(m, *i);
    }
    static Cmd connect_network(Model& m, std::size_t i) {
        core::NetworkConfig cfg = core::with_identity(m.networks[i], m.user);
        if (!cfg.sasl_password.empty() && cfg.sasl_user.empty()) cfg.sasl_user = cfg.nick;
        // one tab per network: connecting again reuses it
        for (const core::Server& s : m.client.servers())
            if (s.cfg.name == cfg.name) {
                if (core::Server* srv = m.client.server(s.id)) srv->cfg = cfg;
                focus(m, s.tab);
                return apply(m, m.client.connect(s.id, now()));
            }
        const core::ServerId id = m.client.add_network(std::move(cfg));
        focus(m, m.client.server(id)->tab);
        return apply(m, m.client.connect(id, now()));
    }
    static void finish_rename(Model& m) {
        if (const auto i = networks::network_at(m, m.netlist.edit_row); i && !m.netlist.edit_text.empty())
            m.networks[*i].name = m.netlist.edit_text;
        m.netlist.edit_row = -1;
        m.field = Field::none;
    }
    static Cmd handle(Model& m, msg::NetButton b) {
        if (m.field == Field::rename) finish_rename(m);
        const auto sel = networks::network_at(m, m.netlist.selected);
        switch (b.i) {
            case 0: {   // Add: a new network, named in place
                core::NetworkConfig n;
                n.name = "New Network";
                n.host = "irc.example.net";
                m.networks.push_back(std::move(n));
                m.netlist.filter.clear();
                networks::refresh_list(m);
                m.netlist.selected = static_cast<int>(m.netlist.networks.size()) - 1;
                m.netlist.edit_row = m.netlist.selected;
                m.netlist.edit_text = "New Network";
                m.field = Field::rename;
                break;
            }
            case 1:     // Remove
                if (sel) m.networks.erase(m.networks.begin() + static_cast<std::ptrdiff_t>(*sel));
                m.editing.reset();
                break;
            case 2:     // Edit...
                if (sel) networks::open_editor(m, *sel);
                break;
            case 3:     // Sort, favourites first
                std::ranges::stable_sort(m.networks, [](const core::NetworkConfig& a, const core::NetworkConfig& b) {
                    if (a.favourite != b.favourite) return a.favourite;
                    return networks::lower(a.name) < networks::lower(b.name);
                });
                m.editing.reset();
                break;
            case 4:     // Favor
                if (sel) m.networks[*sel].favourite = !m.networks[*sel].favourite;
                break;
            default: break;
        }
        return {};
    }
    static Cmd handle(Model& m, msg::NetCheck c) {
        if (c.i == 0) m.skip_network_list = !m.skip_network_list;
        else m.netlist.favourites_only = !m.netlist.favourites_only;
        return {};
    }
    static Cmd handle(Model& m, msg::FocusField f) {
        if (m.field == Field::rename && f.field != Field::rename) finish_rename(m);
        if (m.field == Field::ne_cell && f.field != Field::ne_cell) networks::commit_cell(m);
        m.field = f.field;
        return {};
    }

    // ── Edit Network ───────────────────────────────────────────────────
    static Cmd handle(Model& m, msg::EditTab t) {
        if (m.field == Field::ne_cell) networks::commit_cell(m);
        m.netedit.tab = std::clamp(t.i, 0, 2);
        m.netedit.selected = 0;
        return {};
    }
    static Cmd handle(Model& m, msg::EditRow r) {
        if (m.field == Field::ne_cell) networks::commit_cell(m);
        m.netedit.selected = r.i;
        if (r.open && m.editing) networks::edit_cell(m, r.i, 0);
        return {};
    }
    static Cmd handle(Model& m, msg::EditButton b) {
        if (!m.editing) return {};
        if (m.field == Field::ne_cell) networks::commit_cell(m);
        core::NetworkConfig& n = m.networks[*m.editing];
        NetworkEditState& e = m.netedit;
        const auto row = static_cast<std::size_t>(std::max(e.selected, 0));
        switch (b.i) {
            case 0:   // Add a row and edit it
                if (e.tab == 1) { n.autojoin.emplace_back("#"); networks::refresh_editor(m); networks::edit_cell(m, static_cast<int>(n.autojoin.size()) - 1, 0); }
                else if (e.tab == 2) { n.commands.emplace_back(""); networks::refresh_editor(m); networks::edit_cell(m, static_cast<int>(n.commands.size()) - 1, 0); }
                else networks::edit_cell(m, 0, 0);   // one server per network: Add edits it
                break;
            case 1:   // Remove
                if (e.tab == 1 && row < n.autojoin.size()) n.autojoin.erase(n.autojoin.begin() + static_cast<std::ptrdiff_t>(row));
                else if (e.tab == 2 && row < n.commands.size()) n.commands.erase(n.commands.begin() + static_cast<std::ptrdiff_t>(row));
                break;
            case 2:   // Edit
                networks::edit_cell(m, e.selected, 0);
                break;
            default: break;
        }
        return {};
    }
    static Cmd handle(Model& m, msg::EditCheck c) {
        if (!m.editing) return {};
        core::NetworkConfig& n = m.networks[*m.editing];
        switch (c.i) {
            case 1: n.autoconnect = !n.autoconnect; break;
            case 3:
                n.tls = !n.tls;
                if (n.tls && n.port == 6667) n.port = 6697;
                else if (!n.tls && n.port == 6697) n.port = 6667;
                break;
            case 4: n.verify_tls = !n.verify_tls; break;
            case 5:
                n.use_global_identity = !n.use_global_identity;
                if (!n.use_global_identity && n.nick == core::NetworkConfig{}.nick) {
                    n.nick = m.user.nick1;
                    n.nick2 = m.user.nick2;
                    n.user = m.user.user;
                    n.realname = m.user.realname;
                }
                break;
            default: break;   // selected-server-only and the proxy don't apply: one server, no proxy
        }
        return {};
    }
    static Cmd handle(Model& m, msg::EditClose) {
        if (m.field == Field::ne_cell) networks::commit_cell(m);
        m.editing.reset();
        m.field = Field::none;
        networks::save(m);
        return {};
    }

    // ── typing in the network windows ───────────────────────────────────
    static Cmd handle(Model& m, msg::WinText t) {
        if (t.text.empty()) return {};
        networks::type(m, t.text);
        return {};
    }
    static Cmd handle(Model& m, msg::WinKey k) {
        const bool list = k.window == network_list_window;
        switch (k.key) {
            case Key::backspace: networks::backspace(m); return {};
            case Key::escape:
                if (m.field == Field::rename) { m.netlist.edit_row = -1; m.field = Field::none; return {}; }
                if (m.field == Field::ne_cell) { m.netedit.edit_row = -1; m.field = Field::none; return {}; }
                return list ? handle(m, msg::NetClose{}) : handle(m, msg::EditClose{});
            case Key::enter:
                if (m.field == Field::rename) { finish_rename(m); return {}; }
                if (m.field == Field::ne_cell) { networks::commit_cell(m); return {}; }
                return list ? handle(m, msg::NetConnect{}) : handle(m, msg::EditClose{});
            case Key::tab: {
                // Tab walks the entries
                constexpr Field list_order[] = {Field::nick1, Field::nick2, Field::nick3, Field::user, Field::find};
                constexpr Field edit_order[] = {Field::ne_nick, Field::ne_nick2, Field::ne_real, Field::ne_user, Field::ne_password};
                const std::span<const Field> order = list ? std::span<const Field>{list_order} : std::span<const Field>{edit_order};
                const auto it = std::ranges::find(order, m.field);
                const std::ptrdiff_t at = it == order.end() ? -1 : it - order.begin();
                const auto n = static_cast<std::ptrdiff_t>(order.size());
                m.field = order[static_cast<std::size_t>(((at + (k.mods.shift ? -1 : 1)) % n + n) % n)];
                return {};
            }
            case Key::up: case Key::down:
                if (list && m.field != Field::rename) {
                    const int n = static_cast<int>(m.netlist.networks.size());
                    if (n > 0) m.netlist.selected = std::clamp(m.netlist.selected + (k.key == Key::down ? 1 : -1), 0, n - 1);
                }
                return {};
            default: return {};
        }
    }

public:
    // used by init() for --connect
    static Cmd connect_to(Model& m, core::NetworkConfig cfg) {
        m.netlist_open = false;
        const core::ServerId id = m.client.add_network(std::move(cfg));
        focus(m, m.client.server(id)->tab);
        return apply(m, m.client.connect(id, now()));
    }
};

// ── clicks ──────────────────────────────────────────────────────────────

std::optional<Msg> ClientApp::on(const Model& m, const Clicked& c) {
    const MainWindowState& w = m.win;
    const int nrows = static_cast<int>(w.chans.size());
    const int nusers = static_cast<int>(w.sess.users.size());
    if (c.button == MouseButton::right) {
        if (const int i = which(c.node, "ulist", nusers); i >= 0) return msg::NickMenu{i, g_pointer};
        if (const int i = which(c.node, "tree-row", nrows); i >= 0) return msg::TabMenu{i, g_pointer};
        if (const int i = which(c.node, "tab", nrows); i >= 0) return msg::TabMenu{i, g_pointer};
        if (c.node == node_id("chat")) return msg::ChatMenu{g_pointer};
    }
    if (w.popup_at) {
        if (const int i = which(c.node, "popup", static_cast<int>(w.popup.size())); i >= 0) return msg::PopupRow{0, i};
        if (const int i = which(c.node, "popup-sub", 64); i >= 0) return msg::PopupRow{1, i};
        if (const int i = which(c.node, "popup-sub2", 64); i >= 0) return msg::PopupRow{2, i};
        return msg::Dismiss{};
    }
    const int nmenus = static_cast<int>(main_menu(w.menu).size());
    if (const int i = which(c.node, "menubar", nmenus); i >= 0) return msg::MenuBar{i};
    if (w.menu_open >= 0) {
        if (const int i = which(c.node, "menu", 64); i >= 0) return msg::MenuRow{0, i};
        if (const int i = which(c.node, "submenu", 64); i >= 0) return msg::MenuRow{1, i};
        return msg::Dismiss{};
    }
    if (const int i = which(c.node, "tree-exp", nrows); i >= 0) return msg::FoldRow{i};
    if (const int i = which(c.node, "tree-row", nrows); i >= 0) return msg::FocusRow{i};
    if (const int i = which(c.node, "tab", nrows); i >= 0) return msg::FocusRow{i};
    if (const int i = which(c.node, "ulist", nusers); i >= 0) return msg::PickUser{i, c.count >= 2};
    if (const int i = which(c.node, "ulbtn", static_cast<int>(w.ulist_buttons.size())); i >= 0) return msg::UserButton{i};
    if (c.node == node_id("chat", 1)) return msg::JumpBottom{};
    // the Network List window
    if (const int i = which(c.node, "nl-net", static_cast<int>(m.netlist.networks.size())); i >= 0) return msg::NetPick{i, c.count >= 2};
    if (const int i = which(c.node, "nl-user", 4); i >= 0) return msg::FocusField{static_cast<Field>(static_cast<int>(Field::nick1) + i)};
    if (c.node == node_id("nl-find")) return msg::FocusField{Field::find};
    if (const int i = which(c.node, "nl-btn", 6); i >= 0) return msg::NetButton{i};
    if (c.node == node_id("nl-skip")) return msg::NetCheck{0};
    if (c.node == node_id("nl-fav")) return msg::NetCheck{1};
    if (c.node == node_id("nl-connect")) return msg::NetConnect{};
    if (c.node == node_id("nl-close")) return msg::NetClose{};
    // the Edit Network window
    if (const int i = which(c.node, "ne-tab", 3); i >= 0) return msg::EditTab{i};
    if (const int i = which(c.node, "ne-list", 256); i >= 0) return msg::EditRow{i, c.count >= 2};
    if (const int i = which(c.node, "ne-btn", 3); i >= 0) return msg::EditButton{i};
    if (const int i = which(c.node, "ne-check", 6); i >= 0) return msg::EditCheck{i};
    if (const int i = which(c.node, "ne-entry", 5); i >= 0) return msg::FocusField{static_cast<Field>(static_cast<int>(Field::ne_nick) + i)};
    if (c.node == node_id("ne-close")) return msg::EditClose{};
    return std::nullopt;
}

// ── keys ────────────────────────────────────────────────────────────────

ClientApp::Cmd ClientApp::handle(Model& m, msg::KeyDown k) {
    MainWindowState& w = m.win;
    InputState& in = w.sess.input;
    const bool cmd = k.mods.ctrl || k.mods.super;

    if (nav::any_open(w) || k.key == Key::f10) {
        if (auto e = nav::key(w, k.key)) return w.popup_at ? popup_action(m, *e) : menu_action(m, *e);
        return {};
    }
    if (k.key != Key::tab) m.completion.reset();

    // the "/" command list: Up/Down pick, Tab or Enter fill in, Esc hides it
    if (w.sess.cmd_open && !w.sess.cmd.items.empty()) {
        CmdPopupState& cp = w.sess.cmd;
        const int n = static_cast<int>(cp.items.size());
        if (k.key == Key::up || k.key == Key::down) {
            cp.selected = (cp.selected + (k.key == Key::down ? 1 : -1) + n) % n;
            return {};
        }
        if (k.key == Key::escape) { w.sess.cmd_open = false; return {}; }
        if (k.key == Key::tab || k.key == Key::enter) {
            const std::string pick = cp.items[static_cast<std::size_t>(cp.selected)].name;
            if (k.key == Key::enter && in.text == pick) return submit(m);
            edit::clear(in);
            edit::insert(in, pick + " ");
            after_edit(m);
            return {};
        }
    }

    // switching sessions: Ctrl+PgUp/PgDn, Alt+Left/Right, Alt+1..9
    if ((cmd && k.key == Key::page_up) || (k.mods.alt && k.key == Key::left)) { cycle(m, -1); return {}; }
    if ((cmd && k.key == Key::page_down) || (k.mods.alt && k.key == Key::right)) { cycle(m, 1); return {}; }
    if (k.mods.alt) {
        constexpr Key digits[] = {Key::n1, Key::n2, Key::n3, Key::n4, Key::n5, Key::n6, Key::n7, Key::n8, Key::n9};
        for (int i = 0; i < 9; ++i)
            if (k.key == digits[i]) { focus(m, m.rows.at(i)); return {}; }
    }
    if (cmd) {
        switch (k.key) {
            case Key::a: edit::select_all(in); return {};
            case Key::c: if (in.has_selection()) return Cmd{WriteClipboard{edit::selected_text(in)}}; return copy(m);
            case Key::x: {
                if (!in.has_selection()) return {};
                std::string t = edit::selected_text(in);
                edit::cut_selection(in);
                after_edit(m);
                return Cmd{WriteClipboard{std::move(t)}};
            }
            case Key::v: return Cmd{ReadClipboard<Msg>{[](std::string s) -> Msg { return msg::Pasted{std::move(s)}; }}};
            case Key::w: return apply(m, m.client.close(m.client.focused(), now()));
            case Key::q: return quit(m);
            case Key::s: open_netlist(m); return {};
            case Key::l: m.client.clear(m.client.focused()); return {};
            case Key::u: edit::clear(in); after_edit(m); return {};
            case Key::backspace: edit::backspace(in, true); after_edit(m); return {};
            case Key::left: edit::move(in, edit::Move::word_left, k.mods.shift); return {};
            case Key::right: edit::move(in, edit::Move::word_right, k.mods.shift); return {};
            case Key::home: m.win.sess.chat.scroll.offset.y = 0; return {};
            case Key::end: return handle(m, msg::JumpBottom{});
            default: return {};
        }
    }
    switch (k.key) {
        case Key::enter: return submit(m);
        case Key::tab: complete(m); after_edit(m); return {};
        case Key::backspace: edit::backspace(in, k.mods.alt); after_edit(m); return {};
        case Key::del: edit::delete_forward(in); after_edit(m); return {};
        case Key::left: edit::move(in, k.mods.alt ? edit::Move::word_left : edit::Move::left, k.mods.shift); return {};
        case Key::right: edit::move(in, k.mods.alt ? edit::Move::word_right : edit::Move::right, k.mods.shift); return {};
        case Key::home: edit::move(in, edit::Move::home, k.mods.shift); return {};
        case Key::end: edit::move(in, edit::Move::end, k.mods.shift); return {};
        case Key::up: m.history.step(in, -1); after_edit(m); return {};
        case Key::down: m.history.step(in, 1); after_edit(m); return {};
        case Key::page_up: return handle(m, msg::ScrollChat{300});
        case Key::page_down: return handle(m, msg::ScrollChat{-300});
        case Key::escape:
            if (in.has_selection()) in.sel_anchor = -1;
            return {};
        default: return {};
    }
}

// ── screenshots and the self-check ──────────────────────────────────────

namespace {

std::shared_ptr<typo::FontStack> fonts() {
    static auto f = [] {
        auto s = typo::system::default_stack(typo::FontConfig{.mode = typo::RenderMode::hybrid, .atlas_size = 1024});
        (void)typo::system::attach_family(*s, FontFamily::mono);   // the chat font
        return s;
    }();
    return f;
}

int render_png(Model m, Vec2 size, float dpi, const std::string& out) {
    (void)ClientApp::update(m, msg::Second{});   // settle the view
    const Theme t = ClientApp::theme(m);
    Ctx c{size, dpi, 0.0, t, nullptr};
    typo::StackMeasurer sm{*fonts()};
    c.text_measurer = &sm;
    Node root = settled_view<ClientApp>(m, c, size, sm);
    RenderOptions ro;
    ro.background = t.background;
    ro.theme = t;
    ro.dpi_scale = dpi;
    ro.fonts = fonts();
    if (!render_to_png(root, size, out, ro)) {
        std::fprintf(stderr, "ircpp: can't write %s\n", out.c_str());
        return 1;
    }
    std::printf("%s  %gx%g\n", out.c_str(), size.x, size.y);
    return 0;
}

int self_check(AppConfig cfg) {
    return run_headless<ClientApp>(std::move(cfg), [](auto& app) {
        int fails = 0;
        const auto ok = [&](bool c, const char* what) {
            std::printf("  %s  %s\n", c ? "ok  " : "FAIL", what);
            if (!c) ++fails;
        };
        const auto M = [&]() -> const Model& { return app.model(); };
        for (int i = 0; i < 3; ++i) app.tick();
        ok(app.window().frames_presented() >= 1, "the main window rendered");
        ok(M().win.chans.size() >= 4 && M().win.chans[0].kind == ChanKind::server, "the tree lists the network and its sessions");
        ok(M().win.sess.type == SessionView::channel && M().win.sess.users.size() > 10, "#ircpp is in front with its users");
        ok(M().win.sess.chat.marker_after >= 0, "the marker line shows where you left off");

        app.type("hello from the self-check");
        app.press_key(Key::enter, Mods{});
        const auto& lines = M().win.sess.chat.lines;
        ok(!lines.empty() && strip_irc(lines.back().text).contains("hello from the self-check"), "Enter sends and prints the line");
        ok(M().win.sess.input.text.empty(), "and empties the box");
        app.press_key(Key::up, Mods{});
        ok(M().win.sess.input.text == "hello from the self-check", "Up recalls it");
        app.press_key(Key::u, Mods{.ctrl = true});

        app.type("ju");
        app.press_key(Key::tab, Mods{});
        ok(M().win.sess.input.text == "judy: ", "Tab completes a nick at the start of the line");
        app.press_key(Key::u, Mods{.ctrl = true});

        app.type("/me waves");
        app.press_key(Key::enter, Mods{});
        ok(strip_irc(M().win.sess.chat.lines.back().text).contains("waves"), "/me prints an action");

        const int before = M().win.current;
        app.click(node_id("tree-row", 3));
        ok(M().win.current == 3 && M().win.current != before, "clicking a tree row switches session");
        app.click(node_id("tree-row", 1));

        app.window().click(app.center_of(node_id("ulist", 2)), MouseButton::right);
        app.tick();
        ok(M().win.popup_at.has_value() && !M().win.popup.empty(), "right-click on a nick opens its menu");
        app.press_key(Key::escape, Mods{});
        ok(!M().win.popup_at.has_value(), "Escape closes it");

        app.press_key(Key::f10, Mods{});
        ok(M().win.menu_open == 0, "F10 opens the first menu");
        app.press_key(Key::escape, Mods{});

        app.press_key(Key::page_down, Mods{.ctrl = true});
        ok(M().win.current == 2, "Ctrl+PgDn goes to the next session");

        // the Network List and Edit Network: child windows, clicked where their nodes are
        const auto in = [&](std::uint64_t win, std::uint64_t node) {
            const auto r = app.host().child_node_rect(win, node);
            auto* w = app.host().child_window(win);
            if (!r || w == nullptr) { std::printf("  (no node %llu in window %llu)\n", static_cast<unsigned long long>(node), static_cast<unsigned long long>(win)); return; }
            w->click(r->center());
            app.tick();
        };
        app.press_key(Key::s, Mods{.ctrl = true});
        ok(M().netlist_open && !M().netlist.networks.empty(), "Ctrl+S opens the Network List");
        const std::size_t nets = M().networks.size();
        in(network_list_window, node_id("nl-btn", 0));
        ok(M().networks.size() == nets + 1 && M().field == Field::rename, "Add makes a network and names it in place");
        in(network_list_window, node_id("nl-user", 0));
        ok(M().field == Field::nick1 && M().networks.back().name == "New Network", "clicking a nick field takes the caret");
        app.host().child_window(network_list_window)->type("x");
        app.tick();
        ok(M().user.nick1 == "ircppx", "typing goes into it");
        in(network_list_window, node_id("nl-btn", 2));
        ok(M().editing.has_value() && M().netedit.name == "New Network", "Edit opens Edit Network");
        const bool tls = M().networks.back().tls;
        in(network_edit_window, node_id("ne-check", 3));
        ok(M().networks.back().tls != tls && M().networks.back().port == (tls ? 6667 : 6697), "the TLS box flips TLS and the port");
        in(network_edit_window, node_id("ne-tab", 1));
        in(network_edit_window, node_id("ne-btn", 0));
        ok(M().field == Field::ne_cell && M().networks.back().autojoin.size() == 1, "Add on Autojoin starts a row");
        in(network_edit_window, node_id("ne-close"));
        ok(!M().editing.has_value(), "Close closes it");
        in(network_list_window, node_id("nl-btn", 1));
        ok(M().networks.size() == nets, "Remove removes it");
        in(network_list_window, node_id("nl-close"));
        ok(!M().netlist_open, "Close closes the Network List");
        std::printf("%s\n", fails == 0 ? "PASS" : "FAIL");
        return fails;
    });
}

}  // namespace
}  // namespace ircpp::app

namespace ircpp::app {
namespace {

/// `ircpp --probe host[:port]`: connect, register, print what the server
/// says, quit. No window: the client and the link, wired by hand.
int probe(core::NetworkConfig cfg) {
    core::Client client;
    const core::ServerId id = client.add_network(cfg);
    net::Link link{{cfg.host, cfg.port, cfg.tls, cfg.verify_tls}};
    std::size_t printed = 0;
    const auto show = [&] {
        for (const core::Session& s : client.sessions()) {
            if (s.kind != core::Kind::server) continue;
            for (; printed < s.line_count(); ++printed) {
                const Split sp = split_tab(s.lines[printed - s.first_line].text);
                std::printf("%s %s\n", strip_irc(sp.left).c_str(), strip_irc(sp.right).c_str());
            }
        }
    };
    const auto carry = [&](const core::Effects& fx) {
        for (const core::Effect& e : fx)
            if (const auto* s = std::get_if<core::fx::Send>(&e)) link.send(s->line);
            else if (std::holds_alternative<core::fx::Disconnect>(e)) link.close();
    };
    carry(client.connect(id, core::Clock::now()));
    show();
    int welcomed = 0;
    link.run(std::stop_token{}, [&](net::Event ev) {
        std::visit(overloaded{
            [&](net::ev::Opened& o) { std::printf("-- connected to %s\n", o.address.c_str()); carry(client.on_open(id, core::Clock::now())); },
            [&](net::ev::Line& l) {
                carry(client.on_line(id, l.text, core::Clock::now()));
                // a few lines after 001 (the MOTD), then leave
                if (client.server(id)->online() && ++welcomed == 12)
                    carry(client.disconnect(id, "ircpp --probe", core::Clock::now()));
            },
            [&](net::ev::Closed& c) { (void)client.on_close(id, c.reason, core::Clock::now()); },
            [&](net::ev::Queued&) {},
        }, ev);
        show();
    });
    return welcomed > 0 ? 0 : 1;
}

}  // namespace
}  // namespace ircpp::app

int main(int argc, char** argv) {
    using namespace ircpp;
    using namespace ircpp::app;

    std::string png, connect, nick, join, probe_host;
    bool demo = false, headless = false, dark = false, plain = false;
    Vec2 size{900, 600};
    float dpi = 2.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto next = [&] { return i + 1 < argc ? std::string{argv[++i]} : std::string{}; };
        if (a == "--demo") demo = true;
        else if (a == "--headless") headless = demo = true;
        else if (a == "--dark") dark = true;
        else if (a == "--theme") g_startup.theme = next();
        else if (a == "--plain") plain = true;
        else if (a == "--png") png = next();
        else if (a == "--connect") connect = next();
        else if (a == "--probe") probe_host = next();
        else if (a == "--nick") nick = next();
        else if (a == "--join") join = next();
        else if (a == "--dpi") dpi = std::strtof(next().c_str(), nullptr);
        else if (a == "--size") { size.x = std::strtof(next().c_str(), nullptr); size.y = std::strtof(next().c_str(), nullptr); }
        else {
            std::fprintf(stderr,
                         "usage: %s [--connect host[:port] [--nick N] [--join #chan] [--plain]]\n"
                         "       %s --demo [--png OUT [--size W H] [--dpi S]] [--dark] [--theme clearlooks|adwaita]\n"
                         "       %s --headless\n", argv[0], argv[0], argv[0]);
            return 2;
        }
    }

    g_startup.demo = demo;
    g_startup.dark = dark;
    g_startup.persist = !demo && png.empty() && probe_host.empty();
    if (!probe_host.empty()) connect = probe_host;
    if (!connect.empty()) {
        core::NetworkConfig cfg;
        const auto colon = connect.rfind(':');
        cfg.host = connect.substr(0, colon);
        cfg.name = cfg.host;
        cfg.tls = !plain;
        cfg.port = colon == std::string::npos ? (plain ? 6667 : 6697) : static_cast<std::uint16_t>(std::stoi(connect.substr(colon + 1)));
        if (!nick.empty()) cfg.nick = nick;
        if (!join.empty()) cfg.autojoin = {join};
        g_startup.connect = std::move(cfg);
    }
    if (!probe_host.empty()) return probe(*g_startup.connect);
    if (!png.empty()) {
        Model m;
        (void)ClientApp::init(m);
        return render_png(std::move(m), size, dpi, png);
    }

    AppConfig cfg;
    cfg.title = "ircpp";
    cfg.size = size;
    cfg.fonts = fonts();
    if (headless) return self_check(std::move(cfg));
    return mayag::run<ClientApp>(std::move(cfg));
}
