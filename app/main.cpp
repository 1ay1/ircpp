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
#include "desktop.hpp"
#include "model.hpp"
#include "network_windows.hpp"
#include "tools.hpp"
#include "view_sync.hpp"

#include <ircpp/core/client.hpp>
#include <ircpp/core/commands.hpp>
#include <ircpp/core/emoji.hpp>
#include <ircpp/core/log.hpp>
#include <ircpp/net/link.hpp>
#include <ircpp/ui.hpp>
#include <ircpp/ui/input_edit.hpp>
#include <ircpp/ui/menu_nav.hpp>

#include <mayag/backend/tiled.hpp>

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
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
Vec2 g_child_pointer{};   ///< ... in the other windows: where a dropdown opens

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
    using Cmd   = mayag::Cmd<Msg, set_title, write_clipboard, read_clipboard, set_fullscreen, upload_image>;
    using Sub   = mayag::Sub<Msg>;

    static Cmd init(Model& m) {
        m.prefs.pane_left = 150;
        m.prefs.pane_right = 140;
        // the platform's spell checker, and its dictionaries for Settings
        m.spell = spell::make_native();
        spell_languages() = m.spell->languages();
        if (g_startup.persist) {
            m.settings_file = core::config_dir() / "ircpp.conf";
            if (auto s = core::load_settings(*m.settings_file)) networks::apply_settings(m, *s);
            else std::fprintf(stderr, "ircpp: %s\n", s.error().c_str());
            // logs: only for real use (not the demo, screenshots or the self-check)
            std::shared_ptr<Logger> lg = m.logger;
            m.client.on_log = [lg](const core::Server& srv, const core::Session& s, const core::Line& l) { lg->write(srv, s, l); };
            m.client.backlog = [lg](const core::Server& srv, const core::Session& s, const std::vector<core::EventFormat>& f) {
                return lg->tail(srv, s, f);
            };
        }
        tools::apply_prefs(m);
        m.dark = m.dark || g_startup.dark;
        if (!g_startup.theme.empty()) m.theme = g_startup.theme;
        m.netlist_open = !m.skip_network_list;
        Cmd c{logo_upload()};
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
    static Cmd update(Model& m, M x) {
        // anything typed or pressed in the input box wakes the caret
        if constexpr (std::is_same_v<M, msg::KeyDown> || std::is_same_v<M, msg::Typed> || std::is_same_v<M, msg::Pasted>
                      || std::is_same_v<M, msg::InputPress> || std::is_same_v<M, msg::InputDrag>) {
            wake_caret(m);
            (void)apply(m, m.client.user_active(now()));   // you're here: back from an automatic away
        }
        return settle(m, handle(m, std::move(x)));
    }

    // ── look ───────────────────────────────────────────────────────────
    static Look look_of(const Model& m) {
        Look L = Look::of(m.theme, m.dark, m.prefs.glow, m.prefs.glass);
        L.prefs = m.prefs;
        L.text_size = m.prefs.text_size;
        return L;
    }
    static Theme theme(const Model& m) { return look_of(m).theme(); }

    static Node view(const Model& m) {
        const Look L = look_of(m);
        Ui u{L, ctx()};
        u.scrolls = &m.scrolls;
        return main_window(u, m.win);
    }

    static std::vector<WindowSpec> windows(const Model& m) {
        std::vector<WindowSpec> out;
        if (m.netlist_open)
            out.push_back({.id = network_list_window, .title = "Network List - ircpp", .size = window_size("network-list"),
                           .min_size = window_min_size("network-list")});
        if (m.editing)
            out.push_back({.id = network_edit_window, .title = std::format("Edit {} - ircpp", m.netedit.name),
                           .size = window_size("network-edit"), .min_size = window_min_size("network-edit")});
        for (WindowSpec& s : tools::specs(m)) out.push_back(std::move(s));
        return out;
    }
    static Node window_view(const Model& m, std::uint64_t id) {
        const Look L = look_of(m);
        Ui u{L, ctx()};
        u.scrolls = &m.scrolls;
        if (std::getenv("IRCPP_TRACE") != nullptr)
            std::fprintf(stderr, "view %llu at %.0fx%.0f\n", static_cast<unsigned long long>(id), u.c.size.x, u.c.size.y);
        if (id == network_edit_window) return roomy(L, network_edit(u, m.netedit));
        if (const auto t = tool_of(id)) {
            if (*t == Tool::preferences || *t == Tool::about) return tools::view(u, m, *t);
            return roomy(L, tools::view(u, m, *t));
        }
        return roomy(L, network_list(u, m.netlist));
    }
    /// Modern windows keep their content off the edges.
    static Node roomy(const Look& L, Node n) {
        if (!L.modern()) return n;
        return (v(node(std::move(n)) | grow(1, 1) | min_size(0, 0)) | pad(8, 10) | fill_both() | bg(L.ui.bg)).build();
    }

    static Sub subscribe(const Model& m) {
        std::vector<Sub> subs;
        subs.push_back(Sub::every(1s, msg::Second{}));
        if (m.blinking) subs.push_back(Sub::every(600ms, msg::Blink{}));
        for (const Conn& c : m.conns)
            subs.push_back(Sub::stream(std::format("link:{}:{}", std::to_underlying(c.server), c.generation),
                                       &link_body, c.server, c.generation, c.link));
        // Stay online's check: its own connection, and a clock while the window is open
        if (m.tools.bnc.link)
            subs.push_back(Sub::stream(std::format("bnc:{}", m.tools.bnc.gen), &probe_body, m.tools.bnc.gen, m.tools.bnc.link));
        if (tools::is_open(m, Tool::bouncer)) subs.push_back(Sub::every(250ms, msg::BncTick{}));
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
        if (const auto part = scroll_part(p.node, "chat-sb")) return msg::BarPress{msg::Bar::chat, *part, p.local.y};
        if (const auto part = scroll_part(p.node, "ulist-sb")) return msg::BarPress{msg::Bar::users, *part, p.local.y};
        if (const auto part = scroll_part(p.node, "tree-row-sb")) return msg::BarPress{msg::Bar::tree, *part, p.local.y};
        if (const auto b = tools::bar_at(m, p.node)) return msg::BarPress{msg::Bar::list, b->first, p.local.y, b->second};
        if (p.node == node_id("input")) return msg::InputPress{p.local.x, p.count, p.mods.shift};
        if (const auto f = dialog_field(m, p.node)) return msg::FieldPress{*f, p.local.x, p.count, p.mods.shift};
        if (const auto f = tools::field_at(m, p.node)) return msg::FieldPress{f->first, p.local.x, p.count, p.mods.shift, f->second};
        if (const int i = which(p.node, "pane", 2); i >= 0) return msg::PaneGrab{i};
        if (p.node == node_id("chat"))
            return msg::ChatPress{p.local.x, p.local.y + std::clamp(m.win.sess.chat.scroll.offset.y, 0.0f, m.win.sess.chat.scroll.max_offset.y), p.count};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Dragged& d) {
        if (const auto part = scroll_part(d.node, "chat-sb")) return msg::BarDrag{msg::Bar::chat, *part, d.travel.y()};
        if (const auto part = scroll_part(d.node, "ulist-sb")) return msg::BarDrag{msg::Bar::users, *part, d.travel.y()};
        if (const auto part = scroll_part(d.node, "tree-row-sb")) return msg::BarDrag{msg::Bar::tree, *part, d.travel.y()};
        if (const auto b = tools::bar_at(m, d.node)) return msg::BarDrag{msg::Bar::list, b->first, d.travel.y(), b->second};
        if (d.node == node_id("input")) return msg::InputDrag{d.local.x};
        if (const auto f = dialog_field(m, d.node); f && *f == m.field) return msg::FieldDrag{d.local.x};
        if (const auto f = tools::field_at(m, d.node); f && f->first == m.field) return msg::FieldDrag{d.local.x};
        if (const int i = which(d.node, "pane", 2); i >= 0) return msg::PaneDrag{i, d.travel.x()};
        if (d.node == node_id("chat"))
            return msg::ChatDrag{d.local.x, d.local.y + std::clamp(m.win.sess.chat.scroll.offset.y, 0.0f, m.win.sess.chat.scroll.max_offset.y)};
        return std::nullopt;
    }
    /// The pointer over menus and links.
    static std::optional<Msg> on(const Model& m, const Entered& e) {
        if (const auto h = menu_area(m, e.node)) return msg::Hover{h->first, h->second};
        if (const int k = which(e.node, "chat-url", static_cast<int>(m.win.sess.chat.urls.size())); k >= 0)
            return msg::LinkHover{m.win.sess.chat.urls[static_cast<std::size_t>(k)].first};
        // the pointer over a Settings dropdown's choices (the Theme one previews)
        if (m.tools.prefs.open >= 0 && tools::is_open(m, Tool::preferences))
            if (const int i = which(e.node, "pref-dd", 512); i >= 0 && i != m.tools.prefs.hover)
                return msg::ToolHit{Tool::preferences, tools::on_preview, i, 1};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Left& l) {
        if (const auto h = menu_area(m, l.node)) return msg::Unhover{h->first, h->second};
        if (which(l.node, "chat-url", static_cast<int>(m.win.sess.chat.urls.size())) >= 0) return msg::LinkHover{-1};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const FocusEvent& f) { return msg::WindowFocus{f.focused}; }
    static std::optional<Msg> on(const Model& m, const Scrolled& s) {
        if (s.node == node_id("chat")) return msg::ScrollChat{s.delta.y};
        if (s.node == node_id("tree-row-area") || which(s.node, "tree-row", static_cast<int>(m.win.chans.size())) >= 0)
            return msg::ScrollTree{s.delta.y};
        if (s.node == node_id("tab-area") || which(s.node, "tab", static_cast<int>(m.win.chans.size())) >= 0)
            return msg::ScrollTree{s.delta.y, s.delta.x, true};
        if (s.node == node_id("ulist-area") || which(s.node, "ulist", static_cast<int>(m.win.sess.users.size())) >= 0)
            return msg::ScrollUsers{s.delta.y};
        // a tool window's list, the Network List, the network editor's lists
        if (tools::is_wheel_area(m, s.node)) return msg::ScrollList{s.node, s.delta.y};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const KeyEvent& k) { return msg::KeyDown{k.key, k.mods}; }
    static std::optional<Msg> on(const Model&, const TextEvent& t) {
        if (t.text.empty() || t.mods.ctrl || t.mods.super) return std::nullopt;
        return msg::Typed{t.text};
    }
    static std::optional<Msg> on(const Model&, const CloseRequest&) { return msg::Quit{}; }
    static std::optional<Msg> on(const Model&, const WindowEvent& e) {
        if (std::holds_alternative<CloseRequest>(e.event)) {
            if (const auto t = tool_of(e.window)) return msg::CloseTool{*t};
            return e.window == network_edit_window ? Msg{msg::EditClose{}} : Msg{msg::NetClose{}};
        }
        if (const auto* k = std::get_if<KeyEvent>(&e.event)) return msg::WinKey{e.window, k->key, k->mods};
        if (const auto* mv = std::get_if<MouseMove>(&e.event)) { g_child_pointer = mv->position; return std::nullopt; }
        if (const auto* md = std::get_if<MouseDown>(&e.event)) { g_child_pointer = md->position; return std::nullopt; }
        if (const auto* t = std::get_if<TextEvent>(&e.event)) {
            if (t->text.empty() || t->mods.ctrl || t->mods.super) return std::nullopt;
            return msg::WinText{e.window, t->text};
        }
        if (const auto* r = std::get_if<ResizeEvent>(&e.event); r && std::getenv("IRCPP_TRACE") != nullptr)
            std::fprintf(stderr, "window %llu: %.0fx%.0f @%.2f\n", static_cast<unsigned long long>(e.window), r->size.x, r->size.y, r->dpi_scale);
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const ResizeEvent& r) {
        if (std::getenv("IRCPP_TRACE") != nullptr) std::fprintf(stderr, "main: %.0fx%.0f @%.2f\n", r.size.x, r.size.y, r.dpi_scale);
        return std::nullopt;
    }

private:
    [[nodiscard]] static int which(std::uint64_t node, std::string_view id, int n) {
        for (int i = 0; i < n; ++i)
            if (node == node_id(id, static_cast<std::size_t>(i))) return i;
        return -1;
    }
    /// Which menu bar title or menu row a node is.
    /// Which dialog entry a node is.
    [[nodiscard]] static std::optional<Field> dialog_field(const Model& m, std::uint64_t node) {
        if (m.netlist_open) {
            if (const int i = which(node, "nl-user", 4); i >= 0) return static_cast<Field>(static_cast<int>(Field::nick1) + i);
            if (node == node_id("nl-find")) return Field::find;
            if (node == node_id("nl-net-edit")) return Field::rename;
        }
        if (m.editing) {
            if (const int i = which(node, "ne-entry", 5); i >= 0) return static_cast<Field>(static_cast<int>(Field::ne_nick) + i);
            if (node == node_id("ne-list-edit")) return Field::ne_cell;
        }
        return std::nullopt;
    }
    [[nodiscard]] static std::optional<std::pair<nav::Area, int>> menu_area(const Model& m, std::uint64_t node) {
        const MainWindowState& w = m.win;
        if (w.popup_at) {
            if (const int i = which(node, "popup", static_cast<int>(w.popup.size())); i >= 0) return std::pair{nav::Area::popup, i};
            if (const int i = which(node, "popup-sub", 64); i >= 0) return std::pair{nav::Area::popup_sub, i};
            if (const int i = which(node, "popup-sub2", 64); i >= 0) return std::pair{nav::Area::popup_sub2, i};
            return std::nullopt;
        }
        if (w.menu_open < 0) return std::nullopt;
        if (const int i = which(node, "menubar", 16); i >= 0) return std::pair{nav::Area::menubar, i};
        if (const int i = which(node, "menu", 64); i >= 0) return std::pair{nav::Area::menu, i};
        if (const int i = which(node, "submenu", 64); i >= 0) return std::pair{nav::Area::submenu, i};
        return std::nullopt;
    }

    static void link_body(mayag::Sink<Msg> out, std::stop_token stop, core::ServerId id, int gen,
                          std::shared_ptr<net::Link> link) {
        link->run(stop, [&](net::Event e) { (void)out.send(msg::Net{id, gen, std::move(e)}); });
    }
    static void probe_body(mayag::Sink<Msg> out, std::stop_token stop, int gen, std::shared_ptr<net::Link> link) {
        link->run(stop, [&](net::Event e) { (void)out.send(msg::BncProbe{gen, std::move(e)}); });
    }

    // ── carrying out the client's effects ──────────────────────────────
    static Conn* conn(Model& m, core::ServerId id) {
        const auto it = std::ranges::find(m.conns, id, &Conn::server);
        return it == m.conns.end() ? nullptr : &*it;
    }

    static Cmd apply(Model& m, core::Effects fx) {
        for (core::Effect& e : fx) {
            std::visit(overloaded{
                [&](core::fx::Send& s) {
                    if (Conn* c = conn(m, s.server)) {
                        tools::record_raw(m, s.server, true, s.line);
                        c->link->send(std::move(s.line));
                    }
                },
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
                [&](core::fx::Notify& n) {
                    // only while you're looking elsewhere: the line is already in front of you otherwise
                    if ((!m.window_focused || m.notify_when_focused) && m.notifications) (void)desktop::notify(n.title, n.body);
                    if (!m.window_focused || m.sound_when_focused) (void)desktop::play_sound(m.sound);
                },
                [&](core::fx::Beep&) { (void)desktop::play_sound(m.sound); },
            }, e);
        }
        return {};
    }

    /// After every update: mirror the client into the view, retitle.
    static Cmd settle(Model& m, Cmd c) {
        // typing: "active" while there's a message in the box (every 3 s at most), "done" when it's gone
        {
            const core::SessionId here = m.client.focused();
            const std::string& t = m.win.sess.input.text;
            const bool typing = !t.empty() && !t.starts_with('/');
            const core::Time at = now();
            if (typing && (m.typing_in != here || at - m.typing_sent > std::chrono::seconds{3})) {
                c = Cmd::batch(std::move(c), apply(m, m.client.typing(here, "active")));
                m.typing_in = here;
                m.typing_sent = at;
            } else if (!typing && m.typing_in != core::SessionId{}) {
                c = Cmd::batch(std::move(c), apply(m, m.client.typing(m.typing_in, "done")));
                m.typing_in = {};
            }
        }
        sync(m.client, m.win, m.rows, m.synced);
        check_spelling(m);
        if (m.win.current != m.shown_current) {
            reveal_current(m);
            m.shown_current = m.win.current;
        }
        if (m.netlist_open) networks::refresh_list(m);
        if (m.editing) networks::refresh_editor(m);
        tools::refresh(m);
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

    /// Underline the input's misspellings when its text or caret moved: the
    /// channel's nicks, its name and your nick never count, nor the word
    /// you are still typing.
    static void check_spelling(Model& m) {
        InputState& in = m.win.sess.input;
        const int caret = in.focused ? in.caret_at() : -1;
        if (in.text == m.spell_text && caret == m.spell_caret) return;
        m.spell_text = in.text;
        m.spell_caret = caret;
        in.misspelled.clear();
        if (!m.spell_on || in.text.empty()) return;
        std::vector<std::string> known = m.spell_ignored;
        if (const core::Session* s = m.client.session(m.client.focused())) {
            known.push_back(s->name);
            for (const core::Member& mb : s->members) known.push_back(mb.nick);
            if (const core::Server* srv = m.client.server(s->server)) known.push_back(srv->nick);
        }
        in.misspelled = spell::check_line(*m.spell, in.text, known, caret);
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
            [&](net::ev::Line& l) {
                tools::record_raw(m, n.server, false, l.text);
                return apply(m, m.client.on_line(n.server, l.text, now()));
            },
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
    static Cmd handle(Model& m, msg::Second) {
        // the computer in use (any app) counts as you being here: auto-away
        // waits for you to leave the computer, and coming back ends it
        if (m.client.away_after.count() > 0)
            if (const auto idle = desktop::idle_seconds()) {
                if (*idle < m.idle_reported || *idle < 2.0)
                    (void)apply(m, m.client.user_active(now() - std::chrono::milliseconds{static_cast<long long>(*idle * 1000)}));
                m.idle_reported = *idle;
            }
        return apply(m, m.client.tick(now()));
    }
    /// Stay online's check said something.
    static Cmd handle(Model& m, msg::BncProbe p) {
        BouncerSetup& b = m.tools.bnc;
        if (p.gen != b.gen || !b.link) return {};   // an old check
        const bool adding = b.goal == bnc::Goal::add;
        std::visit(overloaded{
            [&](net::ev::Opened&) { bnc::on_open(m); },
            [&](net::ev::Line& l) { bnc::on_line(m, l.text); },
            [&](net::ev::Closed& c) { bnc::on_close(m, c.reason); },
            [&](net::ev::Queued&) {},
        }, p.event);
        // the bouncer has added the networks: now their entries can log in
        if (adding && b.done && b.v.busy) {
            tools::Out out;
            tools::bnc_connect(m, out);
            return carry_out(m, std::move(out));
        }
        return {};
    }
    static Cmd handle(Model& m, msg::BncTick) {
        bnc::tick(m);
        return {};
    }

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
        for (const char* k : {"menu", "submenu", "submenu2"}) m.scrolls.erase(k);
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
    static Cmd handle(Model& m, msg::Hover h) {
        (void)nav::hover(m.win, h.area, h.i);
        return {};
    }
    static Cmd handle(Model& m, msg::Unhover h) {
        // leaving a plain row unlights it; a row whose submenu is open stays lit
        MainWindowState& w = m.win;
        switch (h.area) {
            case nav::Area::menu:      if (w.menu_hover == h.i && w.sub_open != h.i) w.menu_hover = -1; break;
            case nav::Area::submenu:   if (w.menu_sub_hover == h.i) w.menu_sub_hover = -1; break;
            case nav::Area::popup:     if (w.popup_hover == h.i && w.popup_sub != h.i) w.popup_hover = -1; break;
            case nav::Area::popup_sub: if (w.popup_sub_hover == h.i && w.popup_sub2 != h.i) w.popup_sub_hover = -1; break;
            default: break;
        }
        return {};
    }

    // ── the pointer elsewhere ──────────────────────────────────────────
    static ScrollState& bar_state(Model& m, msg::Bar b) {
        return b == msg::Bar::chat ? m.win.sess.chat.scroll : b == msg::Bar::tree ? m.win.tree_scroll : m.win.sess.user_scroll;
    }
    static float bar_line(const Model& m, msg::Bar b) {
        const Look L = look_of(m);
        return b == msg::Bar::chat ? 3 * (std::round(L.text_size * 1.15f) + 1) : 3 * list_row(m);
    }
    static float list_row(const Model& m) {
        const Look L = look_of(m);
        return std::round(L.list_font() * 1.25f) + (L.prefs.compact ? 3.0f : 7.0f);
    }
    static Cmd handle(Model& m, msg::ScrollTree s) {
        if (s.tabs) {
            // across the window the wheel moves the strip sideways
            const bool across = m.prefs.tab_pos == 5 || m.prefs.tab_pos == 6;
            m.win.tab_scroll.scroll_by(across ? Vec2{std::abs(s.dx) > std::abs(s.dy) ? s.dx : s.dy, 0} : Vec2{0, s.dy});
            return {};
        }
        m.win.tree_scroll.scroll_by({0, s.dy});
        return {};
    }
    static Cmd handle(Model& m, msg::ScrollList s) {
        if (ScrollState* st = tools::wheel_of(m, s.area)) st->scroll_by({0, s.dy});
        return {};
    }
    /// A click on the "/" list fills the command in, as Tab does.
    static Cmd handle(Model& m, msg::CmdPick p) {
        CmdPopupState& cp = m.win.sess.cmd;
        if (p.i < 0 || p.i >= static_cast<int>(cp.items.size())) return {};
        const std::string pick = cp.items[static_cast<std::size_t>(p.i)].name;
        InputState& in = m.win.sess.input;
        edit::clear(in);
        edit::insert(in, pick + " ");
        m.win.sess.input.focused = true;
        after_edit(m);
        return {};
    }
    /// Scroll the tree so the current row shows (after a keyboard switch).
    static void reveal_current(Model& m) {
        const auto vis = visible_tree_rows(m.win.chans);
        const auto it = std::ranges::find(vis, m.win.current);
        if (it == vis.end()) return;
        ScrollState& s = m.win.tree_scroll;
        const float h = list_row(m), y = static_cast<float>(it - vis.begin()) * h;
        if (s.viewport.y <= 0) return;
        if (y < s.offset.y) s.offset.y = y;
        else if (y + h > s.offset.y + s.viewport.y) s.offset.y = y + h - s.viewport.y;
    }
    static Cmd handle(Model& m, msg::BarPress b) {
        if (b.bar == msg::Bar::list) {
            if (ScrollState* s = tools::scroll_of(m, b.list)) scrollbar_press(look_of(m), *s, b.part, b.y, 3 * list_row(m));
            return {};
        }
        ScrollState& s = bar_state(m, b.bar);
        scrollbar_press(look_of(m), s, b.part, b.y, bar_line(m, b.bar));
        if (b.bar == msg::Bar::chat && s.at_bottom()) m.win.sess.chat.new_lines = 0;
        return {};
    }
    static Cmd handle(Model& m, msg::BarDrag b) {
        if (b.bar == msg::Bar::list) {
            if (ScrollState* s = tools::scroll_of(m, b.list)) scrollbar_drag(look_of(m), *s, b.part, b.travel);
            return {};
        }
        ScrollState& s = bar_state(m, b.bar);
        scrollbar_drag(look_of(m), s, b.part, b.travel);
        if (b.bar == msg::Bar::chat && s.at_bottom()) m.win.sess.chat.new_lines = 0;
        return {};
    }
    static Cmd handle(Model& m, msg::InputPress p) {
        nav::close_popup(m.win);
        nav::close_menus(m.win);
        m.win.sess.input.focused = true;
        edit::press(m.win.sess.input, p.x, p.count, p.extend);
        return {};
    }
    static Cmd handle(Model& m, msg::InputDrag d) {
        edit::drag(m.win.sess.input, d.x);
        return {};
    }
    static void wake_caret(Model& m) {
        m.win.sess.input.caret_on = true;
        m.blinking = m.prefs.caret_blink;
        m.blink_ticks = 16;   // ~10 s, as GTK stops blinking after a while
    }
    static Cmd handle(Model& m, msg::Blink) {
        if (!m.window_focused || --m.blink_ticks <= 0) {
            m.blinking = false;
            m.win.sess.input.caret_on = true;
            return {};
        }
        m.win.sess.input.caret_on = !m.win.sess.input.caret_on;
        return {};
    }
    static Cmd handle(Model& m, msg::WindowFocus f) {
        m.window_focused = f.focused;
        m.win.sess.input.focused = f.focused;
        if (f.focused) wake_caret(m);
        return {};
    }
    static Cmd handle(Model& m, msg::LinkHover h) {
        m.win.sess.chat.hover_url_line = h.line;
        return {};
    }
    static Cmd handle(Model& m, msg::OpenLink o) {
        const auto& urls = m.win.sess.chat.urls;
        if (o.k < 0 || o.k >= static_cast<int>(urls.size())) return {};
        return open_link(m, urls[static_cast<std::size_t>(o.k)].second);
    }
    static Cmd open_link(Model& m, const std::string& url) {
        if (url.starts_with("irc://") || url.starts_with("ircs://")) {
            // irc[s]://host[:port][/channel]
            const bool tls = url.starts_with("ircs://");
            std::string_view rest = std::string_view{url}.substr(tls ? 7 : 6);
            const auto slash = rest.find('/');
            std::string_view hostport = rest.substr(0, slash);
            std::string chan = slash == std::string_view::npos ? "" : std::string{rest.substr(slash + 1)};
            core::NetworkConfig cfg = core::with_identity(core::NetworkConfig{}, m.user);
            cfg.tls = tls;
            cfg.port = tls ? 6697 : 6667;
            if (const auto colon = hostport.find(':'); colon != std::string_view::npos) {
                std::uint16_t port = 0;
                const auto p = hostport.substr(colon + 1);
                if (std::from_chars(p.data(), p.data() + p.size(), port).ec == std::errc{} && port > 0) cfg.port = port;
                hostport = hostport.substr(0, colon);
            }
            if (hostport.empty()) return {};
            cfg.host = cfg.name = std::string{hostport};
            if (!chan.empty()) cfg.autojoin.push_back(chan.starts_with('#') ? chan : "#" + chan);
            return connect_to(m, std::move(cfg));
        }
        (void)desktop::open_url(url);
        return {};
    }
    static Cmd handle(Model& m, msg::LinkMenu l) {
        const auto& urls = m.win.sess.chat.urls;
        if (l.k < 0 || l.k >= static_cast<int>(urls.size())) return {};
        m.popup_url = urls[static_cast<std::size_t>(l.k)].second;
        nav::open_popup(m.win, url_menu(m.popup_url, {}), l.at);
        m.popup_for = Model::PopupFor::link;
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
        m.popup_for = Model::PopupFor::nick;
        return {};
    }
    static Cmd handle(Model& m, msg::TabMenu t) {
        const core::Session* s = m.client.session(m.rows.at(t.row));
        if (s == nullptr) return {};
        m.popup_session = s->id;
        const TabKind kind = s->kind == core::Kind::server ? TabKind::server
                           : s->kind == core::Kind::query  ? TabKind::dialog : TabKind::channel;
        TabOptions o;
        o.level = static_cast<int>(m.client.level(*s));
        o.log = m.logger->on && s->kind != core::Kind::server;
        if (const core::NetworkConfig* n = saved_network(m, s->server)) {
            o.autoconnect = n->autoconnect;
            o.autojoin = std::ranges::any_of(n->autojoin, [&](const std::string& a) {
                return networks::lower(a.substr(0, a.find(' '))) == networks::lower(s->name);
            });
        }
        nav::open_popup(m.win, tab_menu(m.win.chans[static_cast<std::size_t>(t.row)].name, kind, o), t.at);
        m.popup_for = Model::PopupFor::tab;
        return {};
    }
    /// The saved network a server was started from (by name).
    static core::NetworkConfig* saved_network(Model& m, core::ServerId id) {
        const core::Server* srv = m.client.server(id);
        if (srv == nullptr) return nullptr;
        for (core::NetworkConfig& n : m.networks) if (n.name == srv->cfg.name) return &n;
        return nullptr;
    }
    static Cmd handle(Model& m, msg::ChatMenu c) {
        const ChatState& ch = m.win.sess.chat;
        const bool on = c.line >= 0 && c.line < static_cast<int>(ch.lines.size()) && !ch.lines[static_cast<std::size_t>(c.line)].day;
        const ChatLine* l = on ? &ch.lines[static_cast<std::size_t>(c.line)] : nullptr;
        const core::SessionId here = m.client.focused();
        m.popup_line = on ? c.line : -1;
        nav::open_popup(m.win, message_menu(m.win.menu, ch.has_selection(), on, l != nullptr && !l->msgid.empty() && m.client.can_reply(here),
                                            l != nullptr && l->mine && !l->msgid.empty() && m.client.can_redact(here),
                                            l != nullptr && l->fold > 0 ? (l->fold_open ? 2 : 1) : 0,
                                            l != nullptr && !l->nick.empty() && !l->mine, !ch.follow.empty()), c.at);
        m.popup_for = Model::PopupFor::chat;
        return {};
    }
    static Cmd handle(Model& m, msg::InputMenu c) {
        InputState& in = m.win.sess.input;
        in.focused = true;
        // a misspelled word under the click: what it might be, and keeping it
        m.popup_word = {-1, -1};
        m.popup_suggestions.clear();
        std::string word;
        if (const spell::Range* r = spell::range_at(in.misspelled, c.byte); r != nullptr && c.byte >= 0) {
            m.popup_word = *r;
            word = in.text.substr(static_cast<std::size_t>(r->first), static_cast<std::size_t>(r->second - r->first));
            m.popup_suggestions = m.spell->suggest(in.text, *r);
        }
        nav::open_popup(m.win, input_menu(in.has_selection(), word, m.popup_suggestions), c.at);
        m.popup_for = Model::PopupFor::input;
        return {};
    }

    /// The main menu's rows, by label.
    static Cmd menu_action(Model& m, const MenuEntry& e) {
        const std::string l = mnemonic_strip(e.label);
        MenuState& ms = m.win.menu;
        const core::SessionId here = m.client.focused();
        const core::Session* s = m.client.session(here);
        const auto tool = [&](Tool t) { return handle(m, msg::OpenTool{t}); };
        const auto list = [&](std::string_view which) {
            commit_tool_cell(m);
            m.tools.el_which = std::string{which};
            return tool(Tool::edit_list);
        };
        // the Usermenu's own entries run their commands
        if (!ms.user_items.empty() && std::ranges::contains(ms.user_items, l))
            for (const auto& r : tools::list_rows(m, "usermenu"))
                if (r.size() >= 2 && r[0] == l && !r[1].empty()) {
                    const std::string c = tools::expand_codes(r[1], tools::codes_here(m));
                    return apply(m, m.client.input(here, c.starts_with('/') ? c : "/" + c, now()));
                }
        if (l == "Network List" || l.starts_with("Networks") || l == "Server Tab" || l == "Server Window") open_netlist(m);
        else if (l == "Quit") return quit(m);
        else if (l == "Close" || l == "Close Tab") return apply(m, m.client.close(here, now()));
        else if (l == "Disconnect" && s) return apply(m, m.client.disconnect(s->server, {}, now()));
        else if (l == "Reconnect" && s) return apply(m, m.client.connect(s->server, now()));
        else if (l.starts_with("Join a Channel") || l.starts_with("Join Channel") || l == "Channel Tab" || l == "Channel Window")
            tools::ask(m, Ask::join, "Join a Channel - ircpp", "Channel to join:", "#");
        else if (l == "Marked Away" && s) return apply(m, m.client.input(here, ms.away ? "/back" : "/away", now()));
        else if (l == "Clear Text") m.client.clear(here);
        else if (l == "Menu Bar") ms.menubar = !ms.menubar;
        else if (l == "Topic Bar") ms.topicbar = !ms.topicbar;
        else if (l == "User List") ms.userlist = !ms.userlist;
        else if (l == "User List Buttons" && e.kind == MenuEntry::check) ms.ulist_buttons = !ms.ulist_buttons;
        else if (l == "Mode Buttons") ms.mode_buttons = !ms.mode_buttons;
        else if (l == "Dark" || l == "Dark Mode") { m.dark = !m.dark; networks::save(m); }
        else if (l == "Classic Chat Layout") {
            tools::Out o;
            tools::set_pref_value(m, "Chat", "Message layout", ms.classic_chat ? "Modern" : "Classic", o);
            networks::save(m);
        }
        else if (const auto sk = std::ranges::find(skins(), std::string_view{l}, &Skin::name); sk != skins().end()) {
            m.theme = std::string{sk->id};
            networks::save(m);
        }
        else if (l == "Tabs") ms.tree = false;
        else if (l == "Tree") ms.tree = true;
        else if (l == "Channel Tabs") ms.tree = !ms.tree;
        else if (l == "Off") ms.meters = 0;
        else if (l == "Graph") ms.meters = 1;
        else if (l == "Text") ms.meters = 2;
        else if (l == "Both") ms.meters = 3;
        else if (l == "Copy Selection") return copy(m);
        else if (l == "Fullscreen") { ms.fullscreen = !ms.fullscreen; return Cmd{SetFullscreen{ms.fullscreen}}; }
        // the Server menu
        else if (l == "Channel List") return tool(Tool::channel_list);
        else if (l.starts_with("Bouncer") || l.starts_with("Stay Online")) return tool(Tool::bouncer);
        // the Usermenu's defaults
        else if (l == "Leave Channel" && s && s->kind == core::Kind::channel) return apply(m, m.client.input(here, "/part", now()));
        else if (l == "Server Links") return apply(m, m.client.input(here, "/quote LINKS", now()));
        else if (l == "Ping Server" && s) return apply(m, m.client.input(here, "/quote PING :ircpp", now()));
        else if (l == "Hide Version") ms.hide_version = !ms.hide_version;
        else if (l.starts_with("Edit This Menu")) return list("usermenu");
        // the Settings menu
        else if (l.starts_with("Preferences") || l.starts_with("Settings")) return tool(Tool::preferences);
        else if (l == "Auto Replace") return list("replace");
        else if (l == "CTCP Replies") return list("ctcpreply");
        else if (l == "Dialog Buttons") return list("dlgbuttons");
        else if (l == "Keyboard Shortcuts") return tool(Tool::keys);
        else if (l == "Text Events") return tool(Tool::text_events);
        else if (l == "URL Handlers") return list("urlhandlers");
        else if (l == "User Commands") return list("commands");
        else if (l == "User List Buttons" && e.kind == MenuEntry::item) return list("buttons");
        else if (l == "User List Popup") return list("popup");
        // the Window menu
        else if (l == "Ban List") return tool(Tool::ban_list);
        else if (l == "Character Chart") return tool(Tool::char_chart);
        else if (l == "Direct Chat") return tool(Tool::dcc_chat);
        else if (l == "File Transfers") return tool(Tool::transfers);
        else if (l == "Friends List") return tool(Tool::friends);
        else if (l == "Ignore List" || l == "Ignored Users") return tool(Tool::ignore_list);
        else if (l == "Mentions") return tool(Tool::mentions);
        else if (l == "Plugins and Scripts" || l.starts_with("Load Plugin")) return tool(Tool::plugins);
        else if (l == "Raw Log") return tool(Tool::raw_log);
        else if (l == "URL Grabber" || l == "Links") return tool(Tool::url_grabber);
        else if (l == "Reset Marker Line") m.client.mark_read(here);
        else if (l == "Move to Marker Line") move_to_marker(m);
        else if (l.starts_with("Save Text")) {
            const std::string name = s ? s->name : "ircpp";
            tools::ask(m, Ask::save_text, "Save Text - ircpp", "Save to:", std::format("~/{}.txt", name.empty() ? "ircpp" : name));
        }
        else if (l.starts_with("Search Text") || l.starts_with("Find"))
            tools::ask(m, Ask::search, "Find - ircpp", "Find:", m.tools.search);
        else if (l == "Search Next") search(m, -1);
        else if (l == "Search Previous") search(m, 1);
        else if (l.starts_with("Jump To")) return tool(Tool::jump_to);
        // Help
        else if (l == "Contents" || l == "Documentation") (void)desktop::open_url("https://github.com/1ay1/ircpp#readme");
        else if (l == "About" || l == "About ircpp") return tool(Tool::about);
        return {};
    }

    // ── the other windows ──────────────────────────────────────────────
    static void commit_tool_cell(Model& m) {
        if (m.field == Field::te_cell || m.field == Field::el_cell) tools::commit_cell(m);
    }
    static Cmd handle(Model& m, msg::OpenTool o) {
        nav::close_popup(m.win);
        nav::close_menus(m.win);
        tools::Out out;
        tools::open(m, o.tool, out);
        return carry_out(m, std::move(out));
    }
    static Cmd handle(Model& m, msg::CloseTool c) {
        tools::close(m, c.tool);
        if (c.tool == Tool::preferences || c.tool == Tool::text_events) networks::save(m);
        return {};
    }
    static Cmd handle(Model& m, msg::ToolHit h) {
        tools::Out out;
        // a click elsewhere in Preferences ends the edit of its entry
        if (h.tool == Tool::preferences && m.field == Field::pref) networks::focus_field(m, Field::none, false);
        tools::handle(m, h, out);
        return carry_out(m, std::move(out));
    }
    /// What a tool asked for.
    static Cmd carry_out(Model& m, tools::Out o) {
        Cmd c = apply(m, std::move(o.fx));
        for (const std::string& u : o.open_urls) c = Cmd::batch(std::move(c), open_link(m, u));
        if (!o.open_folder.empty()) (void)desktop::open_folder(o.open_folder);
        if (o.focus) focus(m, *o.focus);
        if (!o.insert.empty()) { edit::insert(m.win.sess.input, o.insert); after_edit(m); }
        if (o.save) networks::save(m);
        for (const std::size_t i : o.connect)
            if (i < m.networks.size()) { m.netlist_open = false; c = Cmd::batch(std::move(c), connect_network(m, i)); }
        if (!o.clipboard.empty()) c = Cmd::batch(std::move(c), Cmd{WriteClipboard{std::move(o.clipboard)}});
        if (m.tools.prompt.ask == Ask::search && !tools::is_open(m, Tool::prompt) && !m.tools.prompt.value.empty()) {
            // the prompt just answered a search
            m.tools.search = m.tools.prompt.value;
            m.tools.prompt.value.clear();
            m.tools.search_line = -1;
            search(m, -1);
        }
        return c;
    }
    /// Find the search text in the chat, from the last find towards the
    /// top (dir -1) or the bottom (+1); select that line and show it.
    static void search(Model& m, int dir) {
        ChatState& ch = m.win.sess.chat;
        const std::string want = networks::lower(m.tools.search);
        if (want.empty() || ch.lines.empty()) return;
        const int n = static_cast<int>(ch.lines.size());
        int i = m.tools.search_line < 0 || m.tools.search_line >= n ? (dir < 0 ? n : -1) : m.tools.search_line;
        for (int k = 0; k < n; ++k) {
            i += dir;
            if (i < 0 || i >= n) break;
            if (ch.lines[static_cast<std::size_t>(i)].day) continue;
            if (networks::lower(irc::strip_irc(ch.lines[static_cast<std::size_t>(i)].text)).contains(want)) {
                m.tools.search_line = i;
                chat_select::clear(ch);
                ch.sel_anchor = ch.sel_end = i;
                show_line(m, i);
                return;
            }
        }
        tools::say(m, std::format("\"{}\" isn't in this tab{}", m.tools.search, m.tools.search_line >= 0 ? " any further" : ""));
    }
    static void show_line(Model& m, int i) {
        ChatState& ch = m.win.sess.chat;
        ScrollState& sc = ch.scroll;
        if (i < 0 || static_cast<std::size_t>(i) >= ch.tops.size()) return;
        sc.offset.y = std::max(0.0f, ch.tops[static_cast<std::size_t>(i)] - sc.viewport.y / 3);
        if (sc.max_offset.y > 0) sc.offset.y = std::min(sc.offset.y, sc.max_offset.y);
    }
    static void move_to_marker(Model& m) {
        if (m.win.sess.chat.marker_after >= 0) show_line(m, m.win.sess.chat.marker_after);
    }

    /// The right-click menus' rows, by label.
    static Cmd popup_action(Model& m, const MenuEntry& e) {
        const std::string l = mnemonic_strip(e.label);
        const core::SessionId here = m.client.focused();
        const std::string& n = m.popup_nick;
        const auto run = [&](std::string line) { return apply(m, m.client.input(here, line, now())); };
        if (m.popup_for == Model::PopupFor::input) {
            InputState& in = m.win.sess.input;
            // spelling: a suggestion replaces the word; or keep the word
            const auto [w0, w1] = m.popup_word;
            const bool on_word = w0 >= 0 && w1 <= static_cast<int>(in.text.size());
            const std::string word = on_word ? in.text.substr(static_cast<std::size_t>(w0), static_cast<std::size_t>(w1 - w0)) : std::string{};
            if (on_word) {
                for (const std::string& s : m.popup_suggestions)
                    if (mnemonic_strip(s) == l) {
                        in.text.replace(static_cast<std::size_t>(w0), static_cast<std::size_t>(w1 - w0), s);
                        in.caret = w0 + static_cast<int>(s.size());
                        in.sel_anchor = -1;
                        after_edit(m);
                        return {};
                    }
                if (l.starts_with("Add \"") && l.ends_with("\" to Dictionary")) { m.spell->learn(word); m.spell_caret = -2; return {}; }
                if (l == "Ignore All") { m.spell->ignore(word); m.spell_ignored.push_back(word); m.spell_caret = -2; return {}; }
            }
            if (l == "Cut" || l == "Copy") {
                std::string t = edit::selected_text(in);
                if (l == "Cut") { edit::cut_selection(in); after_edit(m); }
                return t.empty() ? Cmd{} : Cmd{WriteClipboard{std::move(t)}};
            }
            if (l == "Paste") return Cmd{ReadClipboard<Msg>{[](std::string s) -> Msg { return msg::Pasted{std::move(s)}; }}};
            if (l == "Delete") { edit::cut_selection(in); after_edit(m); return {}; }
            if (l == "Select All") { edit::select_all(in); return {}; }
            if (l == "Bold" || l == "Underline" || l == "Italic" || l == "Strikethrough" || l == "Normal") {
                edit::insert(in, l == "Bold" ? "\x02" : l == "Underline" ? "\x1f" : l == "Italic" ? "\x1d" : l == "Strikethrough" ? "\x1e" : "\x0f");
                after_edit(m);
                return {};
            }
            if (e.swatch >= 0) { edit::insert(in, std::format("\x03{:02}", e.swatch)); after_edit(m); return {}; }
            return {};
        }
        if (m.popup_for == Model::PopupFor::link) {
            if (l == "Open Link in Browser" || l == "Connect") return open_link(m, m.popup_url);
            if (l == "Copy Selected Link") return Cmd{WriteClipboard{m.popup_url}};
            return {};
        }
        // a message's menu
        if (m.popup_for == Model::PopupFor::chat) {
            const ChatState& ch = m.win.sess.chat;
            const int i = m.popup_line;
            const bool ok = i >= 0 && i < static_cast<int>(ch.lines.size());
            if (l == "Reply" && ok) { start_reply(m, i); return {}; }
            if (l == "Stop Following") return handle(m, msg::Follow{});
            if (l == "Follow Conversation" && ok) {
                m.win.sess.chat.follow.clear();
                return handle(m, msg::Follow{ch.lines[static_cast<std::size_t>(i)].nick});
            }
            if (l == "Mention" && ok) {
                // IRC's answer: their name at the start of the line (the Tab suffix after it)
                InputState& in = m.win.sess.input;
                const std::string lead = ch.lines[static_cast<std::size_t>(i)].nick + m.nick_suffix;
                if (!in.text.starts_with(lead)) in.text.insert(0, lead);
                in.caret = -1;
                in.sel_anchor = -1;
                in.focused = true;
                return {};
            }
            if ((l == "Show Details" || l == "Fold Details") && ok) return handle(m, msg::ToggleFold{i});
            if (ok && std::ranges::contains(quick_reactions, std::string_view{l}))
                return apply(m, m.client.react(here, ch.lines[static_cast<std::size_t>(i)].line, l));
            if (l == "Copy Message" && ok) {
                const Split sp = split_tab(ch.lines[static_cast<std::size_t>(i)].text);
                return Cmd{WriteClipboard{irc::strip_irc(sp.right)}};
            }
            if (l == "Delete Message" && ok) return apply(m, m.client.redact(here, ch.lines[static_cast<std::size_t>(i)].line));
            if (l == "Find\u2026") { tools::ask(m, Ask::search, "Find - ircpp", "Find:", m.tools.search); return {}; }
        }
        // the tab menu
        if (m.popup_for == Model::PopupFor::tab && m.popup_session != core::SessionId{}) {
            const core::Session* s = m.client.session(m.popup_session);
            if (s == nullptr) return {};
            const auto tool_here = [&](Tool t) { focus(m, s->id); return handle(m, msg::OpenTool{t}); };
            if (l.starts_with("Ban List")) return tool_here(Tool::ban_list);
            if (l.starts_with("Channel List")) return tool_here(Tool::channel_list);
            if (l.starts_with("Friends")) return tool_here(Tool::friends);
            if (l.starts_with("Ignored Users")) return tool_here(Tool::ignore_list);
            if (l.starts_with("Raw Log")) return tool_here(Tool::raw_log);
            if (l == "Leave Channel" || l == "Close") return apply(m, m.client.close(s->id, now()));
            if (l == "Reconnect") return apply(m, m.client.connect(s->server, now()));
            if (l == "Disconnect") return apply(m, m.client.disconnect(s->server, {}, now()));
            if (l == "Clear Text") { m.client.clear(s->id); return {}; }
            if (l == "User Info (WhoIs)") return apply(m, m.client.input(s->id, "/whois " + s->name, now()));
            // how much this tab may ask for you: kept in the "levels" list
            if (const auto lv = std::ranges::find(level_labels, std::string_view{l}); lv != level_labels.end()) {
                const core::Server* srv = m.client.server(s->server);
                if (srv == nullptr) return {};
                const std::string key = core::Client::level_key(srv->cfg.name, s->name);
                constexpr std::array<std::string_view, 4> names{"usual", "all", "mentions", "mute"};
                auto& lists = m.tools.lists;
                auto it = std::ranges::find(lists, std::string{"levels"}, &std::pair<std::string, std::vector<std::vector<std::string>>>::first);
                if (it == lists.end()) { lists.emplace_back("levels", std::vector<std::vector<std::string>>{}); it = lists.end() - 1; }
                std::erase_if(it->second, [&](const auto& r) { return !r.empty() && r[0] == key; });
                if (lv != level_labels.begin()) it->second.push_back({key, std::string{names[static_cast<std::size_t>(lv - level_labels.begin())]}});
                tools::apply_prefs(m);
                networks::save(m);
                return {};
            }
            if (l == "Open Log") {
                if (const core::Server* srv = m.client.server(s->server)) {
                    const auto p = m.logger->path_of(*srv, *s);
                    if (std::filesystem::exists(p)) (void)desktop::open_folder(p.string());
                    else tools::message(m, "Log - ircpp", std::format("Nothing has been saved for {} yet. Its log will be {}", s->name, p.string()));
                }
                return {};
            }
            if (core::NetworkConfig* nc = saved_network(m, s->server)) {
                if (l == "Connect on Startup") { nc->autoconnect = !nc->autoconnect; networks::save(m); }
                if (l == "Join on Connect") {
                    const auto same = [&](const std::string& a) { return networks::lower(a.substr(0, a.find(' '))) == networks::lower(s->name); };
                    if (std::ranges::any_of(nc->autojoin, same)) std::erase_if(nc->autojoin, same);
                    else nc->autojoin.push_back(s->name);
                    networks::save(m);
                }
            }
            return {};
        }
        if (l == "Open Dialog Window") return run("/query " + n);
        if (l.starts_with("Add to Friends List")) return run("/notify " + n);
        if (l == "Ignore") {
            std::string mask = n + "!*@*";
            if (const core::Session* s = m.client.session(here))
                for (const core::Member& mb : s->members)
                    if (mb.nick == n && !mb.host.empty()) mask = "*!*@" + mb.host;
            Cmd c = run("/ignore " + mask);
            networks::save(m);
            return c;
        }
        if (l.starts_with("Send a File")) {
            tools::message(m, "Send a File - ircpp", "ircpp doesn't send files (DCC) yet.");
            return {};
        }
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
        std::string out = selected_chat_text(m.win.sess.chat);
        if (out.empty()) return {};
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
        std::erase_if(lines, [](const std::string& l) { return l.empty(); });
        // keep it in the box as one line, or ask first when it's long
        const auto as_one = [&] {
            std::string one;
            for (const std::string& l : lines) one += (one.empty() ? "" : " ") + l;
            edit::clear(m.win.sess.input);
            edit::insert(m.win.sess.input, one);
            after_edit(m);
        };
        if (m.paste_mode == 2) { as_one(); return {}; }
        if (m.paste_mode == 0 && static_cast<int>(lines.size()) > m.paste_max) {
            m.paste_lines = std::move(lines);
            m.paste_to = m.client.focused();
            edit::clear(m.win.sess.input);
            after_edit(m);
            const core::Session* s = m.client.session(m.paste_to);
            tools::message(m, "Paste - ircpp", std::format("Send these {} lines to {}, one message each?", m.paste_lines.size(),
                                                           s ? s->name : std::string{"this tab"}));
            return {};
        }
        edit::clear(m.win.sess.input);
        Cmd out;
        for (const std::string& l : lines)
            if (!l.empty()) out = Cmd::batch(std::move(out), apply(m, m.client.input(m.client.focused(), l, now())));
        return out;
    }

    static void after_edit(Model& m) {
        SessionView& sv = m.win.sess;
        const std::string& t = sv.input.text;
        sv.cmd_open = m.cmd_hints && !t.empty() && t[0] == '/' && t.find(' ') == std::string::npos;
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
        cp.scroll.offset.y = 0;
        cmd_reveal(cp, look_of(m).ui_size);
    }

    static Cmd submit(Model& m) {
        InputState& in = m.win.sess.input;
        if (in.text.empty()) return {};
        const std::string typed = in.text;
        m.history.push(typed);
        edit::clear(in);
        after_edit(m);
        m.win.sess.cmd_open = false;
        m.win.sess.chat.scroll.offset.y = 1.0e9f;
        // the reply bar: this message answers that one
        if (m.win.sess.reply_open && !typed.starts_with('/')) m.client.reply_to_next = m.reply_msgid;
        close_reply(m);
        // the user's own commands, then Auto Replace
        if (const auto lines = tools::user_command(m, typed)) {
            Cmd c;
            for (const std::string& l : *lines) c = Cmd::batch(std::move(c), apply(m, m.client.input(m.client.focused(), l, now())));
            return c;
        }
        return apply(m, m.client.input(m.client.focused(), tools::auto_replace(m, typed), now()));
    }

    static void complete(Model& m) {
        std::vector<std::string> names;
        const InputState& in = m.win.sess.input;
        const int at = in.caret_at();
        const std::string word = in.text.substr(static_cast<std::size_t>(edit::prev_word(in.text, at)),
                                                static_cast<std::size_t>(at - edit::prev_word(in.text, at)));
        // :sho -> :shortcodes: (when they're on)
        if (m.client.shortcodes && word.starts_with(':') && word.size() > 1 && !m.completion.active()) {
            names = core::shortcodes_starting(word.substr(1));
            edit::complete(m.win.sess.input, m.completion, names, m.nick_suffix);
            return;
        }
        if (const core::Session* s = m.client.session(m.client.focused())) {
            if (s->kind == core::Kind::query) names.push_back(s->name);
            // who talked last comes first: the one you're answering
            for (auto it = s->lines.rbegin(); it != s->lines.rend() && names.size() < 40; ++it)
                if ((core::is_talk(it->ev) || core::is_action(it->ev)) && !it->nick.empty() && !std::ranges::contains(names, it->nick) &&
                    std::ranges::any_of(s->members, [&](const core::Member& mb) { return mb.nick == it->nick; }))
                    names.push_back(it->nick);
            for (const core::Member& mb : s->members) if (!std::ranges::contains(names, mb.nick)) names.push_back(mb.nick);
        }
        for (const core::Session& s : m.client.sessions())
            if (s.kind == core::Kind::channel) names.push_back(s.name);
        if (in.text.starts_with('/')) {
            std::vector<std::string> cmds;
            for (const core::CommandInfo& c : core::commands) cmds.push_back("/" + std::string{c.name});
            for (const auto& r : tools::list_rows(m, "commands"))
                if (!r.empty() && !r[0].empty()) cmds.push_back("/" + networks::lower(r[0]));
            std::ranges::sort(cmds);
            names.insert(names.end(), cmds.begin(), cmds.end());
        }
        edit::complete(m.win.sess.input, m.completion, names, m.nick_suffix);
    }

    // ── scrolling, panes, selection ────────────────────────────────────
    static Cmd handle(Model& m, msg::ScrollChat s) {
        m.win.sess.chat.scroll.scroll_by({0, s.dy});
        if (m.win.sess.chat.scroll.at_bottom()) m.win.sess.chat.new_lines = 0;
        // at the top: the server keeps more (chathistory)
        if (s.dy > 0 && m.win.sess.chat.scroll.offset.y <= 0.5f) return apply(m, m.client.load_older(m.client.focused()));
        return {};
    }
    static void close_reply(Model& m) {
        m.win.sess.reply_open = false;
        m.reply_msgid.clear();
    }
    static Cmd handle(Model& m, msg::CloseReply) { close_reply(m); return {}; }
    /// Reply to view line `i`: the bar over the input, the caret in it.
    static void start_reply(Model& m, int i) {
        const ChatState& ch = m.win.sess.chat;
        if (i < 0 || i >= static_cast<int>(ch.lines.size()) || ch.lines[static_cast<std::size_t>(i)].msgid.empty()) return;
        const ChatLine& l = ch.lines[static_cast<std::size_t>(i)];
        const core::Line* cl = m.client.by_msgid(m.client.focused(), l.msgid);
        m.reply_msgid = l.msgid;
        m.win.sess.reply_open = true;
        m.win.sess.reply_nick = cl != nullptr ? cl->nick : std::string{};
        std::string q = irc::strip_irc(split_tab(l.text).right);
        if (q.size() > 120) q = q.substr(0, 120) + "\u2026";
        m.win.sess.reply_quote = std::move(q);
        m.win.sess.input.focused = true;
    }
    static Cmd handle(Model& m, msg::React r) {
        const ChatState& ch = m.win.sess.chat;
        if (r.line < 0 || r.line >= static_cast<int>(ch.lines.size())) return {};
        return apply(m, m.client.react(m.client.focused(), ch.lines[static_cast<std::size_t>(r.line)].line, r.emoji));
    }
    /// A folded run of joins and parts: open it, or fold it back.
    static Cmd handle(Model& m, msg::ToggleFold f) {
        const ChatState& ch = m.win.sess.chat;
        if (f.line < 0 || f.line >= static_cast<int>(ch.lines.size()) || ch.lines[static_cast<std::size_t>(f.line)].fold == 0) return {};
        m.synced.toggle(m.client.focused(), ch.lines[static_cast<std::size_t>(f.line)].line);
        return {};
    }
    /// A reply's quote: show the message it answers (selected, so it stands out).
    static Cmd handle(Model& m, msg::ShowLine s) {
        ChatState& ch = m.win.sess.chat;
        if (s.line < 0 || s.line >= static_cast<int>(ch.lines.size())) return {};
        const ChatLine& from = ch.lines[static_cast<std::size_t>(s.line)];
        const std::string want = from.reply_msgid;
        const std::size_t want_line = from.reply_line;   // "alice: ...": the line it answers
        for (int i = 0; i < static_cast<int>(ch.lines.size()); ++i)
            if ((!want.empty() && ch.lines[static_cast<std::size_t>(i)].msgid == want)
                || (want.empty() && want_line != 0 && ch.lines[static_cast<std::size_t>(i)].line == want_line && !ch.lines[static_cast<std::size_t>(i)].day)) {
                chat_select::clear(ch);
                ch.sel_anchor = ch.sel_end = i;
                show_line(m, i);
                return {};
            }
        if (want.empty()) return {};
        // not loaded: older history might have it
        return apply(m, m.client.load_older(m.client.focused()));
    }
    /// Follow someone's conversation through the channel (the same name again, or "", stops).
    static Cmd handle(Model& m, msg::Follow f) {
        ChatState& ch = m.win.sess.chat;
        ch.follow = f.nick.empty() || same_nick(f.nick, ch.follow) ? std::string{} : f.nick;
        if (ch.scroll.at_bottom() || !ch.scroll.scrollable_y()) ch.scroll.offset.y = 1.0e9f;   // hiding moves things: stay at the end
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
        nav::close_popup(m.win);
        nav::close_menus(m.win);
        chat_select::press(m.win.sess.chat, p.x, p.y, p.count);
        return {};
    }
    static Cmd handle(Model& m, msg::ChatDrag d) {
        ChatState& ch = m.win.sess.chat;
        // past the top or bottom edge, the view scrolls along with the pointer
        ScrollState& sc = ch.scroll;
        sc.offset.y = std::clamp(sc.offset.y, 0.0f, sc.max_offset.y);
        const float view_y = d.y - sc.offset.y;
        if (view_y < 0) sc.scroll_by({0, std::min(-view_y, 40.0f)});
        else if (sc.viewport.y > 0 && view_y > sc.viewport.y) sc.scroll_by({0, -std::min(view_y - sc.viewport.y, 40.0f)});
        chat_select::drag(ch, d.x, d.y);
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
        const auto& users = m.win.sess.users;
        const std::string nick = users[static_cast<std::size_t>(sel.front())].nick;
        std::string all;
        for (int i : sel)
            if (i >= 0 && i < static_cast<int>(users.size())) (all += all.empty() ? "" : " ") += users[static_cast<std::size_t>(i)].nick;
        // the button's command, from Settings > User List Buttons
        const std::string& what = m.win.ulist_buttons[static_cast<std::size_t>(b.i)];
        for (const auto& r : tools::list_rows(m, "buttons"))
            if (r.size() >= 2 && r[0] == what && !r[1].empty()) {
                tools::Codes codes = tools::codes_here(m, {}, nick);
                codes.nicks = all;
                const std::string c = tools::expand_codes(r[1], codes);
                return apply(m, m.client.input(m.client.focused(), c.starts_with('/') ? c : "/" + c, now()));
            }
        return {};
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
            case 5: return handle(m, msg::OpenTool{Tool::bouncer});   // Bouncer...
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
                networks::focus_field(m, Field::rename, true);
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
        if ((m.field == Field::te_cell || m.field == Field::el_cell) && f.field != m.field) tools::commit_cell(m);
        if (m.field != f.field) networks::focus_field(m, f.field, false);
        return {};
    }
    /// A press in a dialog entry: it takes the caret, which lands under the
    /// pointer (a double press takes the word, a triple all of it).
    static Cmd handle(Model& m, msg::FieldPress p) {
        if (p.field == Field::pref && m.tools.prefs.edit.row != p.row) {
            networks::focus_field(m, Field::none, false);   // another row: a fresh caret
            m.tools.prefs.edit.row = p.row;
        }
        if (p.field == Field::bnc && m.tools.bnc.row != p.row) {
            networks::focus_field(m, Field::none, false);
            m.tools.bnc.row = p.row;
        }
        (void)handle(m, msg::FocusField{p.field});
        if (p.field == Field::pref) m.tools.prefs.edit.row = p.row;
        if (p.field == Field::bnc) m.tools.bnc.row = p.row;
        const std::vector<float>* xs = field_xs(m, p.field);
        (void)networks::edit_field(m, false, [&](InputState& in) {
            if (xs != nullptr) in.xs = *xs;
            edit::press(in, p.x, p.count, p.extend);
        });
        return {};
    }
    static Cmd handle(Model& m, msg::FieldDrag d) {
        const std::vector<float>* xs = field_xs(m, m.field);
        (void)networks::edit_field(m, false, [&](InputState& in) {
            if (xs != nullptr) in.xs = *xs;
            edit::drag(in, d.x);
        });
        return {};
    }
    /// Where the view last put the caret positions of a dialog entry.
    static const std::vector<float>* field_xs(const Model& m, Field f) {
        switch (f) {
            case Field::nick1: case Field::nick2: case Field::nick3: case Field::user:
                return &m.netlist.xs[static_cast<std::size_t>(static_cast<int>(f) - static_cast<int>(Field::nick1))];
            case Field::find:   return &m.netlist.xs[4];
            case Field::rename: return &m.netlist.xs[5];
            case Field::ne_nick: case Field::ne_nick2: case Field::ne_real: case Field::ne_user: case Field::ne_password:
                return &m.netedit.xs[static_cast<std::size_t>(static_cast<int>(f) - static_cast<int>(Field::ne_nick))];
            case Field::ne_cell: return &m.netedit.xs[5];
            case Field::jump: case Field::prompt: case Field::cl_find: case Field::pref: case Field::te_cell: case Field::el_cell:
            case Field::bnc:
                return tools::xs_of(m, f);
            case Field::none: return nullptr;
        }
        return nullptr;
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
        if (const auto tool = tool_of(t.window)) {
            // typing in a tool window goes to its entry
            if (tools::tool_of_field(m.field) != tool) {
                const Field f = tools::default_field(*tool);
                if (f == Field::none) return {};
                networks::focus_field(m, f, false);
            }
        }
        networks::type(m, t.text);
        after_tool_edit(m);
        return {};
    }
    /// An edit in a tool's entry: what it changes, it changes as you type.
    static void after_tool_edit(Model& m) {
        if (m.field == Field::pref) tools::apply_prefs(m);
        if (m.field == Field::jump) m.tools.jump.selected = 0;
    }
    /// A key in a tool window: its own keys first, then its entry's editing.
    static Cmd tool_key(Model& m, Tool t, msg::WinKey k) {
        tools::Out out;
        const bool cmd = k.mods.ctrl || k.mods.super;
        if (cmd && k.key == Key::w) { tools::close(m, t); return {}; }
        if (cmd && k.key == Key::c && m.field == Field::none) {
            // copy the selected row of a list
            if (t == Tool::url_grabber) tools::handle(m, {t, tools::on_button, 1, 1}, out);
            return carry_out(m, std::move(out));
        }
        if (tools::key(m, t, k.key, k.mods, out)) return carry_out(m, std::move(out));
        if (tools::tool_of_field(m.field) != t) {
            // a key for an entry that isn't here: give the window's own entry the caret
            const Field f = tools::default_field(t);
            if (f == Field::none) return {};
            networks::focus_field(m, f, false);
        }
        if (k.key == Key::tab) return {};
        Cmd c = edit_key(m, k);
        after_tool_edit(m);
        return c;
    }
    static Cmd handle(Model& m, msg::WinKey k) {
        if (const auto tool = tool_of(k.window)) return tool_key(m, *tool, k);
        if (takes_edit_key(m, k)) return edit_key(m, k);
        return network_key(m, k);
    }
    /// Whether a key is one of the editing keys every dialog entry shares.
    static bool takes_edit_key(const Model& m, const msg::WinKey& k) {
        const bool cmd = k.mods.ctrl || k.mods.super;
        if (cmd && m.field != Field::none)
            switch (k.key) {
                case Key::a: case Key::c: case Key::x: case Key::v: case Key::backspace: case Key::left: case Key::right: return true;
                default: break;
            }
        switch (k.key) {
            case Key::backspace: case Key::del: case Key::left: case Key::right: case Key::home: case Key::end: return true;
            default: return false;
        }
    }
    static Cmd edit_key(Model& m, msg::WinKey k) {
        const bool cmd = k.mods.ctrl || k.mods.super;
        using edit::Move;
        const auto move = [&](Move how) {
            (void)networks::edit_field(m, false, [&](InputState& in) { edit::move(in, how, k.mods.shift); });
            return Cmd{};
        };
        if (cmd && m.field != Field::none) {
            switch (k.key) {
                case Key::a: (void)networks::edit_field(m, false, [](InputState& in) { edit::select_all(in); }); return {};
                case Key::c: case Key::x: {
                    std::string t;
                    const bool pw = m.field == Field::ne_password;   // a password never goes to the clipboard
                    (void)networks::edit_field(m, k.key == Key::x && !pw, [&](InputState& in) {
                        t = edit::selected_text(in);
                        if (k.key == Key::x && !pw) edit::cut_selection(in);
                    });
                    if (t.empty() || pw) return {};
                    return Cmd{WriteClipboard{std::move(t)}};
                }
                case Key::v: {
                    const std::uint64_t win = k.window;
                    return Cmd{ReadClipboard<Msg>{[win](std::string s) -> Msg {
                        std::erase_if(s, [](char c) { return c == '\n' || c == '\r'; });   // one line
                        return msg::WinText{win, std::move(s)};
                    }}};
                }
                case Key::backspace: networks::backspace(m, true); return {};
                case Key::left:  return move(Move::word_left);
                case Key::right: return move(Move::word_right);
                default: break;
            }
        }
        switch (k.key) {
            case Key::backspace: networks::backspace(m, k.mods.alt); return {};
            case Key::del: (void)networks::edit_field(m, true, [](InputState& in) { edit::delete_forward(in); }); return {};
            case Key::left:  return move(k.mods.alt ? Move::word_left : Move::left);
            case Key::right: return move(k.mods.alt ? Move::word_right : Move::right);
            case Key::home:  return move(Move::home);
            case Key::end:   return move(Move::end);
            default: break;
        }
        return {};
    }
    static Cmd network_key(Model& m, msg::WinKey k) {
        const bool list = k.window == network_list_window;
        switch (k.key) {
            case Key::escape:
                if (m.field == Field::rename) { m.netlist.edit_row = -1; networks::focus_field(m, Field::none, false); return {}; }
                if (m.field == Field::ne_cell) { m.netedit.edit_row = -1; networks::focus_field(m, Field::none, false); return {}; }
                return list ? handle(m, msg::NetClose{}) : handle(m, msg::EditClose{});
            case Key::enter:
                if (m.field == Field::rename) { finish_rename(m); return {}; }
                if (m.field == Field::ne_cell) { networks::commit_cell(m); return {}; }
                return list ? handle(m, msg::NetConnect{}) : handle(m, msg::EditClose{});
            case Key::tab: {
                // Tab walks the entries that take typing (a disabled one is skipped)
                constexpr Field list_order[] = {Field::nick1, Field::nick2, Field::nick3, Field::user, Field::find};
                constexpr Field edit_all[] = {Field::ne_nick, Field::ne_nick2, Field::ne_real, Field::ne_user, Field::ne_password};
                constexpr Field edit_global[] = {Field::ne_password};
                const bool global = m.netedit.global_info;
                const std::span<const Field> order = list ? std::span<const Field>{list_order}
                                                   : global ? std::span<const Field>{edit_global} : std::span<const Field>{edit_all};
                if (m.field == Field::rename) finish_rename(m);
                if (m.field == Field::ne_cell) networks::commit_cell(m);
                const auto it = std::ranges::find(order, m.field);
                const std::ptrdiff_t at = it == order.end() ? -1 : it - order.begin();
                const auto n = static_cast<std::ptrdiff_t>(order.size());
                const std::ptrdiff_t next = at < 0 && k.mods.shift ? n - 1 : ((at + (k.mods.shift ? -1 : 1)) % n + n) % n;
                networks::focus_field(m, order[static_cast<std::size_t>(next)], true);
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
        if (const int k = which(c.node, "chat-url", static_cast<int>(w.sess.chat.urls.size())); k >= 0) return msg::LinkMenu{k, g_pointer};
        if (c.node == node_id("input")) return msg::InputMenu{g_pointer, edit::caret_from_x(w.sess.input, c.local.x)};
        if (const int i = which(c.node, "ulist", nusers); i >= 0) return msg::NickMenu{i, g_pointer};
        if (const int i = which(c.node, "tree-row", nrows); i >= 0) return msg::TabMenu{i, g_pointer};
        if (const int i = which(c.node, "tab", nrows); i >= 0) return msg::TabMenu{i, g_pointer};
        if (c.node == node_id("chat") || which(c.node, "chat-reply", static_cast<int>(w.sess.chat.lines.size())) >= 0
            || which(c.node, "chat-nick", static_cast<int>(w.sess.chat.lines.size())) >= 0
            || which(c.node, "chat-fold", static_cast<int>(w.sess.chat.lines.size())) >= 0) {
            // the message under the pointer, for Reply / React / Delete
            const ChatState& ch = w.sess.chat;
            int line = which(c.node, "chat-reply", static_cast<int>(ch.lines.size()));
            if (line < 0) line = which(c.node, "chat-nick", static_cast<int>(ch.lines.size()));
            if (line < 0) line = which(c.node, "chat-fold", static_cast<int>(ch.lines.size()));
            if (line < 0) line = ch.line_at(c.local.y + std::clamp(ch.scroll.offset.y, 0.0f, ch.scroll.max_offset.y));
            return msg::ChatMenu{g_pointer, line};
        }
    }
    // a long menu's scroll arrows
    for (const auto& [sid, st] : m.scrolls) {
        if (c.node == node_id(sid + "-up")) return msg::ScrollList{node_id(sid + "-area"), 90};
        if (c.node == node_id(sid + "-down")) return msg::ScrollList{node_id(sid + "-area"), -90};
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
    if (c.node == node_id("reply")) return msg::CloseReply{};
    // a reaction chip toggles yours; a reply's quote shows what it answers
    if (const int k = which(c.node, "chat-react", static_cast<int>(w.sess.chat.reacts.size())); k >= 0)
        return msg::React{w.sess.chat.reacts[static_cast<std::size_t>(k)].first, w.sess.chat.reacts[static_cast<std::size_t>(k)].second};
    if (const int i = which(c.node, "chat-reply", static_cast<int>(w.sess.chat.lines.size())); i >= 0) return msg::ShowLine{i};
    // a name over a group follows that person's conversation; the banner's × stops
    if (const int i = which(c.node, "chat-nick", static_cast<int>(w.sess.chat.lines.size())); i >= 0) {
        const ChatLine& l = w.sess.chat.lines[static_cast<std::size_t>(i)];
        return msg::Follow{!l.nick.empty() ? l.nick : line_shape(l).nick};
    }
    if (c.node == node_id("chat-follow")) return msg::Follow{};
    if (const int i = which(c.node, "chat-fold", static_cast<int>(w.sess.chat.lines.size())); i >= 0) return msg::ToggleFold{i};
    if (w.sess.cmd_open)
        if (const int i = which(c.node, "cmd", static_cast<int>(w.sess.cmd.items.size())); i >= 0) return msg::CmdPick{i};
    if (c.node == node_id("chat", 1)) return msg::JumpBottom{};
    if (const int k = which(c.node, "chat-url", static_cast<int>(w.sess.chat.urls.size())); k >= 0) return msg::OpenLink{k};
    // the windows the menus open
    if (c.button == MouseButton::left)
        if (auto h = tools::hit(m, c.node, c.count)) {
            h->at = g_child_pointer - c.local;   // the control's top-left in its window
            return *h;
        }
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
            const CmdItem& sel = cp.items[static_cast<std::size_t>(cp.selected)];
            cp.hint = sel.name + " " + sel.middle;
            cp.details = sel.desc;
            cmd_reveal(cp, look_of(m).ui_size);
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
        // Ctrl+Shift: the Window menu's shortcuts
        if (k.mods.shift) {
            switch (k.key) {
                case Key::i: return handle(m, msg::OpenTool{Tool::mentions});
                case Key::m: move_to_marker(m); return {};
                case Key::c: return copy(m);
                case Key::g: search(m, 1); return {};
                default: break;
            }
        }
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
            case Key::j: return handle(m, msg::OpenTool{Tool::jump_to});
            case Key::m: m.client.mark_read(m.client.focused()); return {};
            case Key::f: tools::ask(m, Ask::search, "Search Text - ircpp", "Find:", m.tools.search); return {};
            case Key::g: search(m, -1); return {};
            case Key::comma: return handle(m, msg::OpenTool{Tool::preferences});
            default: return {};
        }
    }
    switch (k.key) {
        case Key::enter: return submit(m);
        case Key::f11: m.win.menu.fullscreen = !m.win.menu.fullscreen; return Cmd{SetFullscreen{m.win.menu.fullscreen}};
        case Key::f9: m.win.menu.menubar = !m.win.menu.menubar; return {};
        case Key::f7: m.win.menu.userlist = !m.win.menu.userlist; return {};
        case Key::f1: (void)desktop::open_url("https://github.com/1ay1/ircpp#readme"); return {};
        case Key::tab: complete(m); after_edit(m); return {};
        case Key::backspace: edit::backspace(in, k.mods.alt); after_edit(m); return {};
        case Key::del: edit::delete_forward(in); after_edit(m); return {};
        case Key::left: edit::move(in, k.mods.alt ? edit::Move::word_left : edit::Move::left, k.mods.shift); return {};
        case Key::right: edit::move(in, k.mods.alt ? edit::Move::word_right : edit::Move::right, k.mods.shift); return {};
        case Key::home: edit::move(in, edit::Move::home, k.mods.shift); return {};
        case Key::end: edit::move(in, edit::Move::end, k.mods.shift); return {};
        case Key::up: m.history.step(in, -1); after_edit(m); return {};
        case Key::down: m.history.step(in, 1); after_edit(m); return {};
        case Key::page_up: case Key::page_down: {
            // a page, less a line so the reader keeps their place
            const ScrollState& sc = m.win.sess.chat.scroll;
            const float page = std::max(sc.viewport.y - std::round(look_of(m).text_size * 1.15f) - 1, 40.0f);
            return handle(m, msg::ScrollChat{k.key == Key::page_up ? page : -page});
        }
        case Key::escape:
            if (m.win.sess.reply_open) { close_reply(m); return {}; }
            if (!m.win.sess.chat.follow.empty()) { m.win.sess.chat.follow.clear(); return {}; }
            if (in.has_selection()) in.sel_anchor = -1;
            return {};
        default: return {};
    }
}

// ── screenshots and the self-check ──────────────────────────────────────

namespace {

std::shared_ptr<typo::FontStack> fonts() { return app_fonts(); }

int render_png(Model m, Vec2 size, float dpi, const std::string& out) {
    (void)ClientApp::update(m, msg::Second{});   // settle the view
    const Theme t = ClientApp::theme(m);
    Ctx c{size, dpi, 0.0, t, nullptr};
    typo::StackMeasurer sm{*fonts()};
    c.text_measurer = &sm;
    Node root = settled_view<ClientApp>(m, c, size, sm);
    RenderOptions ro;
    ro.background = t.background.fade(t.window_opacity);   // a glass theme's shot keeps its alpha
    ro.theme = t;
    ro.dpi_scale = dpi;
    ro.fonts = fonts();
    ro.images.emplace_back(logo_texture, std::make_shared<const ImageData>(logo_pixels()));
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

        {
            // joins, parts, nick and mode changes fold to one line that opens
            const auto fold_at = [&] {
                const auto& ls = M().win.sess.chat.lines;
                for (std::size_t i = 0; i < ls.size(); ++i)
                    if (ls[i].fold > 1) return static_cast<int>(i);
                return -1;
            };
            const int f = fold_at();
            const std::string sum = f >= 0 ? strip_irc(M().win.sess.chat.lines[static_cast<std::size_t>(f)].text) : std::string{};
            ok(sum.contains("ivan joined") && sum.contains("erin left") && sum.contains("oscar joined and left")
               && sum.contains("frank is now frankie") && sum.contains("set +v carol"), "a run of joins and parts folds to one line");
            const std::size_t n = M().win.sess.chat.lines.size();
            app.send(msg::ToggleFold{f});
            ok(M().win.sess.chat.lines.size() == n + 6 && M().win.sess.chat.lines[static_cast<std::size_t>(fold_at())].fold_open,
               "opening it shows each line under it");
            app.send(msg::ToggleFold{fold_at()});
            ok(M().win.sess.chat.lines.size() == n, "and it folds back");
        }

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

        if (M().spell->available()) {
            // spelling, with the system's checker: words, not nicks, channels, links or the word being typed
            app.type("judy I think teh build is fine on #mayag https://exmaple.com teh");
            const auto& bad = M().win.sess.input.misspelled;
            ok(bad.size() == 1 && M().win.sess.input.text.substr(static_cast<std::size_t>(bad[0].first), 3) == "teh",
               std::format("{} flags a misspelling, not the nick, channel, link or the word being typed", M().spell->name()).c_str());
            app.send(msg::InputMenu{{100, 100}, bad.empty() ? -1 : bad[0].first + 1});
            ok(std::ranges::contains(M().popup_suggestions, std::string{"the"}), "and suggests the word it meant");
            app.send(msg::Dismiss{});
            app.press_key(Key::u, Mods{.ctrl = true});
            app.type("/join #chanel");
            ok(M().win.sess.input.misspelled.empty(), "commands aren't checked");
            app.press_key(Key::u, Mods{.ctrl = true});
        }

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
        app.window().move_to(app.center_of(node_id("menubar", 1)));
        app.tick();
        ok(M().win.menu_open == 1, "sliding along the menu bar switches menus");
        {
            const auto items = main_menu(M().win.menu)[1].items;
            int sub = -1;
            for (int i = 0; i < static_cast<int>(items.size()) && sub < 0; ++i)
                if (items[static_cast<std::size_t>(i)].kind == MenuEntry::submenu) sub = i;
            app.window().move_to(app.center_of(node_id("menu", static_cast<std::size_t>(sub))));
            app.tick();
            ok(sub >= 0 && M().win.sub_open == sub, "resting on a submenu row opens it");
        }
        app.press_key(Key::escape, Mods{});
        ok(M().win.menu_open < 0, "Escape closes the menus");

        // a long scrollback, then the scrollbar
        for (int i = 0; i < 80; ++i) {
            app.type(std::format("/echo line {}", i));
            app.press_key(Key::enter, Mods{});
        }
        app.tick();
        ok(M().win.sess.chat.scroll.scrollable_y(), "the chat scrolls");
        if (ClientApp::look_of(M()).gtk2()) app.click(node_id("chat-sb", 1));
        else if (const auto r = app.host().node_rect(node_id("chat"))) { app.window().scroll(r->center(), {0, 120}); app.tick(); }
        ok(!M().win.sess.chat.scroll.at_bottom(), "the up stepper (or the wheel) scrolls up");
        if (const auto r = app.host().node_rect(node_id("chat-sb", 0))) {
            app.window().press(r->center());
            app.tick();
            app.window().move_to(r->center() + Vec2{0, 2000});
            app.tick();
            app.window().release(r->center() + Vec2{0, 2000});
            app.tick();
        }
        ok(M().win.sess.chat.scroll.at_bottom(), "dragging the slider down reaches the bottom");

        // the input box, with the pointer
        app.type("hello world");
        if (const auto r = app.host().node_rect(node_id("input"))) {
            app.window().click({r->left() + 7, r->center().y});
            app.tick();
            ok(M().win.sess.input.caret_at() == 0, "a click at the left puts the caret first");
            app.window().double_click({r->left() + 6 + 2.5f * (M().win.sess.input.xs.size() > 1 ? M().win.sess.input.xs[1] : 8.0f), r->center().y});
            app.tick();
            ok(edit::selected_text(M().win.sess.input) == "hello", "a double click selects the word");
        }
        app.press_key(Key::u, Mods{.ctrl = true});

        // selecting part of a line in the chat
        if (const auto r = app.host().node_rect(node_id("chat"))) {
            const ChatState& ch = M().win.sess.chat;
            const float y = r->top() + r->height() - ch.line_h * 1.5f;
            const float x0 = r->left() + ch.text_x + ch.cell_w * 0.4f;
            app.window().press({x0, y});
            app.tick();
            app.window().move_to({x0 + ch.cell_w * 4, y});
            app.tick();
            app.window().release({x0 + ch.cell_w * 4, y});
            app.tick();
            const std::string got = selected_chat_text(M().win.sess.chat);
            ok(M().win.sess.chat.char_mode() && got.size() == 4, "a drag on the text selects characters");
        }

        app.press_key(Key::page_down, Mods{.ctrl = true});
        ok(M().win.current == 2, "Ctrl+PgDn goes to the next session");

        // the pane dividers show the resize cursor
        if (const auto r = app.host().node_rect(node_id("pane", 0))) {
            app.window().move_to(r->center());
            app.tick();
            ok(app.host().current_cursor() == CursorShape::col_resize, "the pane divider shows the resize cursor");
        } else ok(false, "the pane divider is there");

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
        {
            auto* nw = app.host().child_window(network_list_window);
            nw->press_key(Key::home, Mods{});
            app.tick();
            nw->type("_");
            app.tick();
            ok(M().user.nick1 == "_ircppx", "Home moves the caret, typing inserts there");
            nw->press_key(Key::tab, Mods{});
            app.tick();
            nw->type("me2");
            app.tick();
            ok(M().field == Field::nick2 && M().user.nick2 == "me2", "Tab moves on and selects, typing replaces");
            if (const auto r = app.host().child_node_rect(network_list_window, node_id("nl-user", 0))) {
                nw->click({r->left() + 7, r->center().y});
                app.tick();
                nw->type("A");
                app.tick();
                ok(M().field == Field::nick1 && M().user.nick1.starts_with("A_"), "a press at the left of an entry puts the caret first");
            }
        }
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

        // the windows the menus open
        app.press_key(Key::j, Mods{.ctrl = true});
        ok(tools::is_open(M(), Tool::jump_to) && M().field == Field::jump, "Ctrl+J opens Jump To with the caret in its entry");
        if (auto* jw = app.host().child_window(window_of(Tool::jump_to))) {
            jw->type("ircpp");
            app.tick();
            ok(M().tools.jump.query == "ircpp", "typing filters Jump To");
            const core::SessionId was = M().client.focused();
            jw->press_key(Key::enter, Mods{});
            app.tick();
            ok(!tools::is_open(M(), Tool::jump_to), "Enter jumps and closes it");
            const core::Session* s = M().client.session(M().client.focused());
            ok(s != nullptr && s->name == "#ircpp" && (was != M().client.focused() || s->name == "#ircpp"), "to the session it matched");
        }
        app.send(msg::OpenTool{Tool::url_grabber});
        ok(tools::is_open(M(), Tool::url_grabber) && !M().client.urls.empty(), "the URL Grabber has the demo's links");
        in(window_of(Tool::url_grabber), node_id("ug-list", 0));
        ok(M().tools.url_sel == 0, "a click picks a link");
        app.send(msg::CloseTool{Tool::url_grabber});

        app.send(msg::OpenTool{Tool::preferences});
        ok(tools::is_open(M(), Tool::preferences), "Settings opens");
        {
            const auto row_of = [&](std::string_view label) {
                const auto rows = pref_rows(M().tools.prefs);
                for (std::size_t r = 0; r < rows.size(); ++r) if (rows[r].label == label) return static_cast<int>(r);
                return -1;
            };
            const bool was = M().prefs.color_nicks;
            const int row = row_of("Colored nicknames");
            in(window_of(Tool::preferences), node_id("pref", static_cast<std::size_t>(row)));
            ok(M().prefs.color_nicks != was, "a Settings switch changes the look at once");
            in(window_of(Tool::preferences), node_id("pref", static_cast<std::size_t>(row)));
            ok(M().prefs.color_nicks == was, "and back");
            // the Theme dropdown: it opens, a pick applies, it closes
            in(window_of(Tool::preferences), node_id("pref", static_cast<std::size_t>(row_of("Theme"))));
            ok(M().tools.prefs.open == row_of("Theme"), "a dropdown opens its list");
            in(window_of(Tool::preferences), node_id("pref-dd", 1));
            ok(M().tools.prefs.open < 0 && M().theme == std::string{skins()[1].id}, "a pick in it applies the theme");
            in(window_of(Tool::preferences), node_id("pref", static_cast<std::size_t>(row_of("Theme"))));
            in(window_of(Tool::preferences), node_id("pref-dd", 0));
            ok(M().theme == std::string{skins()[0].id}, "and back");
            const float size_was = M().prefs.text_size;
            in(window_of(Tool::preferences), spin_arrow("pref", true, static_cast<std::size_t>(row_of("Text size"))));
            ok(M().prefs.text_size == size_was + 1, "the text size stepper grows the chat text");
            in(window_of(Tool::preferences), spin_arrow("pref", false, static_cast<std::size_t>(row_of("Text size"))));

            // every setting on every page changes what it says it does
            const auto state = [&] {
                const Model& mm = M();
                const auto has = [&](core::Ev e) { return std::ranges::contains(mm.client.muted, e); };
                return std::format("{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", mm.theme, mm.dark, mm.prefs.stamp,
                                   mm.prefs.color_nicks, mm.win.menu.userlist, mm.win.menu.topicbar, mm.prefs.compact,
                                   has(core::Ev::join), has(core::Ev::change_nick), mm.prefs.show_marker, mm.cmd_hints,
                                   mm.client.grab_urls, mm.notifications, mm.notify_when_focused, mm.win.menu.tree,
                                   mm.prefs.chat_style, mm.prefs.chat_font, mm.prefs.text_size, mm.client.scrollback,
                                   mm.client.highlight_words.size()) + std::format("|{}|{}|{}|{}", mm.client.send_typing, mm.client.fetch_history,
                                                                       mm.synced.fold_meta, mm.client.quiet_meta)
                     + std::format("|{}|{}|{}|{}|{}|{}|{}", mm.prefs.caret_shape, mm.prefs.caret_blink, mm.prefs.input_flush,
                                   mm.prefs.input_nick, mm.spell_on, mm.spell_lang, mm.prefs.group_gap)
                     + std::format("|{}|{}|{}|{}|{}", mm.prefs.glow, mm.prefs.glass, mm.prefs.tab_pos, mm.prefs.ulist_pos, mm.win.sess.chat.follow_hides)
                     + std::format("|{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", mm.prefs.stamp_format, mm.smart_minutes, mm.client.strip_colors,
                                   mm.client.shortcodes, mm.nick_suffix, mm.paste_mode, mm.paste_max, mm.sound, mm.sound_when_focused,
                                   mm.client.away_after.count())
                     + std::format("|{}|{}|{}|{}|{}|{}|{}|{}|{}", mm.client.away_reply, mm.client.rejoin_after, mm.client.join_on_invite,
                                   mm.client.regain_nick, mm.client.answer_ctcp, mm.logger->on, mm.logger->server_tabs,
                                   mm.logger->backlog, mm.client.smart_filter);
            };
            int cat = 0, dead = 0;
            for (const auto& [group, pages] : pref_categories())
                for (const auto& page : pages) {
                    app.send(msg::ToolHit{Tool::preferences, tools::on_cat, cat++, 1});
                    const auto rows = pref_rows(M().tools.prefs);
                    for (std::size_t r = 0; r < rows.size(); ++r) {
                        const Setting& row = rows[r];
                        const std::string before = state();
                        const int i = static_cast<int>(r);
                        switch (row.kind) {
                            case Setting::toggle:
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pref, i, 1});
                                if (state() == before) { ++dead; std::printf("  (no effect: %s/%s)\n", page.c_str(), row.label.c_str()); }
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pref, i, 1});
                                break;
                            case Setting::spin:
                                app.send(msg::ToolHit{Tool::preferences, tools::on_spin_up, i, 1});
                                if (state() == before) { ++dead; std::printf("  (no effect: %s/%s)\n", page.c_str(), row.label.c_str()); }
                                app.send(msg::ToolHit{Tool::preferences, tools::on_spin_down, i, 1});
                                break;
                            case Setting::combo_: {
                                const auto choices = pref_choices(row.label, M().tools.prefs.fonts);
                                if (choices.size() < 2) break;
                                const auto at = std::ranges::find(choices, row.value);
                                const int was = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pref, i, 1});
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pick, was == 0 ? 1 : 0, 1});
                                if (state() == before) { ++dead; std::printf("  (no effect: %s/%s)\n", page.c_str(), row.label.c_str()); }
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pref, i, 1});
                                app.send(msg::ToolHit{Tool::preferences, tools::on_pick, was, 1});
                                break;
                            }
                            default: break;
                        }
                    }
                }
            ok(dead == 0, "every switch, stepper and dropdown in Settings changes something");
            // the Theme dropdown previews as the keys move, and Esc puts it back
            app.send(msg::ToolHit{Tool::preferences, tools::on_cat, 0, 1});
            const std::string theme_was = M().theme;
            app.send(msg::ToolHit{Tool::preferences, tools::on_pref, row_of("Theme"), 1});
            if (auto* sw = app.host().child_window(window_of(Tool::preferences))) {
                sw->press_key(Key::down, Mods{});
                sw->press_key(Key::down, Mods{});
                app.tick();
                ok(M().theme != theme_was && M().tools.prefs.open >= 0, "moving through Theme shows each theme live");
                sw->press_key(Key::escape, Mods{});
                app.tick();
                ok(M().theme == theme_was && M().tools.prefs.open < 0, "Esc closes it and the theme goes back");
            }
        }
        in(window_of(Tool::preferences), node_id("pref-close"));
        ok(!tools::is_open(M(), Tool::preferences), "Done closes Settings");

        // IRCv3 in the chat: reactions, replies, typing
        {
            const auto find = [&](std::string_view id) {
                const auto& ch = M().win.sess.chat;
                for (std::size_t k = 0; k < ch.lines.size(); ++k) if (ch.lines[k].msgid == id) return static_cast<int>(k);
                return -1;
            };
            const int d2 = find("d2");
            ok(d2 >= 0 && M().win.sess.chat.lines[static_cast<std::size_t>(d2)].reactions.size() == 2, "reactions show under their message");
            app.send(msg::React{d2, "\U0001F389"});
            ok(M().win.sess.chat.lines[static_cast<std::size_t>(find("d2"))].reactions[0].count == 3, "a click on a reaction adds yours");
            const int d4 = find("d4");
            ok(d4 >= 0 && M().win.sess.chat.lines[static_cast<std::size_t>(d4)].reply_nick == "dave", "a reply shows what it answers");
            app.send(msg::ChatMenu{{200, 200}, d2});
            const auto& pop = M().win.popup;
            const auto reply = std::ranges::find(pop, std::string{"_Reply"}, &MenuEntry::label);
            ok(reply != pop.end(), "a message's menu offers Reply and React");
            if (reply != pop.end()) app.send(msg::PopupRow{0, static_cast<int>(reply - pop.begin())});
            ok(M().win.sess.reply_open && M().reply_msgid == "d2", "Reply opens the reply bar");
            app.type("thanks!");
            app.press_key(Key::enter, Mods{});
            app.tick();
            ok(!M().win.sess.reply_open && M().win.sess.chat.lines.back().reply_msgid == "d2", "the message sent answers it");

            // IRC's own replies: "dave: ..." quotes what dave said; a name follows a conversation
            {
                const auto& ls = M().win.sess.chat.lines;
                int answer = -1, head = -1;
                for (int i = 0; i < static_cast<int>(ls.size()); ++i) {
                    const ChatLine& l = ls[static_cast<std::size_t>(i)];
                    if (answer < 0 && l.nick == "bob" && l.to_nick == "dave" && l.reply_line != 0) answer = i;
                    if (l.nick == "dave" && app.host().node_rect(node_id("chat-nick", static_cast<std::size_t>(i)))) head = i;
                }
                ok(answer >= 0 && ls[static_cast<std::size_t>(answer)].reply_nick == "dave", "\"dave: ...\" shows what dave said");
                if (head >= 0) app.window().click(app.center_of(node_id("chat-nick", static_cast<std::size_t>(head))));
                else app.send(msg::Follow{"dave"});
                app.tick();
                ok(M().win.sess.chat.follow == "dave", "a click on a name follows that conversation");
                ok(app.host().node_rect(node_id("chat-follow")).has_value(), "a bar says whose, with a way out");
                app.press_key(Key::escape, Mods{});
                app.tick();
                ok(M().win.sess.chat.follow.empty(), "Esc stops following");
            }
        }

        // Stay online: the window, step by step
        app.send(msg::OpenTool{Tool::bouncer});
        ok(tools::is_open(M(), Tool::bouncer) && M().tools.bnc.v.step == 0, "Stay online opens on its choices");
        in(window_of(Tool::bouncer), node_id("so-choice", 0));
        ok(M().tools.bnc.v.step == 1 && M().field == Field::bnc && M().tools.bnc.row == 0, "I have a bouncer: the caret in Address");
        if (auto* bw = app.host().child_window(window_of(Tool::bouncer))) {
            bw->type("not an address");
            app.tick();
            ok(M().tools.bnc.v.status == ui::BncStatus::no, "a bad address says so as you type");
            for (int i = 0; i < 20; ++i) bw->press_key(Key::backspace, Mods{});
            bw->type("bnc.example.org");
            bw->press_key(Key::tab, Mods{});
            app.tick();
            ok(M().tools.bnc.row == 1 && M().tools.bnc.v.status_text.starts_with("Fill in"), "Tab to User name; it asks for the login");
            ok(!M().tools.bnc.v.can_next, "Next waits for a good check");
        }
        app.send(msg::ToolHit{Tool::bouncer, tools::on_button, 0, 1});
        app.send(msg::ToolHit{Tool::bouncer, tools::on_cat, 2, 1});
        ok(M().tools.bnc.v.step == 4, "What's a bouncer? explains");
        app.send(msg::ToolHit{Tool::bouncer, tools::on_button, 1, 1});
        ok(!tools::is_open(M(), Tool::bouncer), "Cancel closes it");
        {
            // the check, by its protocol: a soju that lets us in and lists its networks
            Model pm;
            pm.tools.bnc.v.host = "bnc.example.org";
            pm.tools.bnc.v.user = "me";
            pm.tools.bnc.v.password = "pw";
            bnc::start(pm, bnc::Goal::login, *bnc::parse_address("bnc.example.org"));
            bnc::on_open(pm);
            bnc::on_line(pm, ":soju CAP * LS :sasl soju.im/bouncer-networks batch");
            bnc::on_line(pm, ":soju CAP * ACK :soju.im/bouncer-networks batch");
            bnc::on_line(pm, ":soju 001 ircpp1001 :Welcome");
            ok(pm.tools.bnc.listing, "soju: in, it asks for the networks");
            bnc::on_line(pm, ":soju BATCH +n soju.im/bouncer-networks");
            bnc::on_line(pm, "@batch=n :soju BOUNCER NETWORK 1 name=Libera.Chat;host=irc.libera.chat;state=connected");
            bnc::on_line(pm, ":soju BATCH -n");
            ok(pm.tools.bnc.v.can_next && pm.tools.bnc.v.kind == "soju" && pm.tools.bnc.found == std::vector<std::string>{"Libera.Chat"},
               "soju found, password right, its networks listed");
            bnc::fill_networks(pm);
            ok(!pm.tools.bnc.v.nets.empty() && pm.tools.bnc.v.nets[0].on_bouncer && pm.tools.bnc.v.nets.size() > 1,
               "the networks page: what it's on, then popular ones to add");
            pm.tools.bnc.v.nets[1].chosen = true;   // OFTC
            std::vector<std::size_t> idx;
            ok(!bnc::apply_networks(pm, idx) && pm.tools.bnc.goal == bnc::Goal::add && pm.tools.bnc.todo.size() == 1
               && pm.tools.bnc.todo[0].starts_with("BOUNCER ADDNETWORK name=OFTC;host=irc.oftc.net"), "Connect asks soju to add OFTC first");
            bnc::on_open(pm);
            bnc::on_line(pm, ":soju CAP * LS :soju.im/bouncer-networks");
            bnc::on_line(pm, ":soju 001 ircpp :Welcome");
            bnc::on_line(pm, ":soju BOUNCER ADDNETWORK 2");
            ok(pm.tools.bnc.done && bnc::apply_networks(pm, idx) && idx.size() == 2, "added: an entry for each network");
            const core::NetworkConfig& e = pm.networks[idx[1]];
            ok(e.name == "OFTC (bouncer)" && e.sasl_user == "me/OFTC" && e.sasl_password == "pw" && e.bouncer == "bnc.example.org:6697",
               "each logs in as user/network, through the bouncer");
            // a wrong password, a plain server, ZNC
            bnc::start(pm, bnc::Goal::login, *bnc::parse_address("bnc.example.org"));
            bnc::on_line(pm, ":soju 464 * :Invalid password");
            ok(pm.tools.bnc.v.status == ui::BncStatus::no && pm.tools.bnc.v.status_text.contains("wrong"), "a wrong password says so");
            bnc::start(pm, bnc::Goal::login, *bnc::parse_address("irc.libera.chat"));
            bnc::on_line(pm, ":x CAP * LS :sasl multi-prefix");
            bnc::on_line(pm, ":x 001 me :hi");
            ok(pm.tools.bnc.v.status_text.contains("plain IRC server"), "a plain server isn't taken for a bouncer");
            bnc::start(pm, bnc::Goal::login, *bnc::parse_address("znc.example.org:6698"));
            bnc::on_line(pm, ":irc.znc.in CAP * LS :znc.in/playback");
            bnc::on_line(pm, ":irc.znc.in 001 me :hi");
            bnc::on_line(pm, ":*status!znc@znc.in PRIVMSG me :+---------+-------+");
            bnc::on_line(pm, ":*status!znc@znc.in PRIVMSG me :| Network | OnIRC |");
            bnc::on_line(pm, ":*status!znc@znc.in PRIVMSG me :+---------+-------+");
            bnc::on_line(pm, ":*status!znc@znc.in PRIVMSG me :| libera  | Yes   |");
            bnc::on_line(pm, ":*status!znc@znc.in PRIVMSG me :+---------+-------+");
            ok(pm.tools.bnc.v.kind == "znc" && pm.tools.bnc.found == std::vector<std::string>{"libera"}, "ZNC found, its networks listed");
            ok(bnc::entry_for(pm.tools.bnc, *bnc::parse_address("znc.example.org:6698"), "libera").password == "me/libera:pw",
               "ZNC logs in with PASS user/network:password");
            bnc::start(pm, bnc::Goal::login, *bnc::parse_address("bnc.example.org"));
            bnc::on_close(pm, "TLS: certificate rejected (self-signed certificate)");
            ok(pm.tools.bnc.v.cert_bad && pm.tools.bnc.v.status_text.contains("self-signed"), "a self-signed certificate can be trusted");
            ok(bnc::parse_address("irc://h.example:6667")->tls == false && bnc::parse_address("h.example")->port == 6697,
               "addresses: irc:// is plain, the default is TLS on 6697");
            bnc::stop(pm.tools.bnc);
        }

        app.send(msg::OpenTool{Tool::ignore_list});
        in(window_of(Tool::ignore_list), node_id("ig-btn", 0));
        ok(tools::is_open(M(), Tool::prompt) && M().field == Field::prompt, "Ignore list: Add asks for a mask");
        if (auto* pw = app.host().child_window(window_of(Tool::prompt))) {
            pw->type("troll");
            app.tick();
            pw->press_key(Key::enter, Mods{});
            app.tick();
        }
        ok(M().client.ignores.size() == 1 && M().client.ignores[0].mask == "troll!*@*", "and Enter adds it");
        in(window_of(Tool::ignore_list), node_id("ig-list-tog", 0 * 16 + 1));
        ok((M().client.ignores[0].what & core::Ignore::channel) == 0, "a toggle in the list flips what's ignored");
        in(window_of(Tool::ignore_list), node_id("ig-btn", 2));
        ok(M().client.ignores.empty(), "Clear empties it");
        app.send(msg::CloseTool{Tool::ignore_list});

        app.send(msg::OpenTool{Tool::char_chart});
        in(window_of(Tool::char_chart), node_id("chart", 0 * 32 + 1));
        ok(!M().win.sess.input.text.empty(), "a Character Chart click types the character");
        app.send(msg::CloseTool{Tool::char_chart});
        app.press_key(Key::u, Mods{.ctrl = true});

        app.send(msg::OpenTool{Tool::edit_list});
        ok(tools::is_open(M(), Tool::edit_list), "a Settings list opens");
        app.send(msg::CloseTool{Tool::edit_list});
        for (Tool t : {Tool::about, Tool::raw_log, Tool::mentions, Tool::friends, Tool::text_events, Tool::keys, Tool::plugins,
                       Tool::dcc_chat, Tool::transfers, Tool::channel_list})
            app.send(msg::OpenTool{t});
        app.tick();
        ok(M().tools.open.size() == 10, "every other window opens");
        // the wheel scrolls a tool window's list (Keyboard Shortcuts is long)
        if (const auto r = app.host().child_node_rect(window_of(Tool::keys), node_id("ks-list-area"))) {
            app.host().child_window(window_of(Tool::keys))->scroll(r->center(), {0, -240});
            app.tick();
            ok(M().tools.keys.scroll.offset.y > 0, "the wheel scrolls a tool window's list");
        } else ok(false, "the Keyboard Shortcuts list is there");
        for (Tool t : std::vector<Tool>{M().tools.open}) app.send(msg::CloseTool{t});
        ok(M().tools.open.empty(), "and closes");

        // the user's own commands, and their codes
        const auto uc = tools::user_command(M(), "/j #ircpp-test");
        ok(uc && uc->size() == 1 && uc->front() == "/join #ircpp-test", "a user command expands (J = join &2)");
        ok(tools::auto_replace(M(), "teh cat") == "the cat", "Auto Replace swaps typed words");

        // a long paste asks first; Cancel drops it, "As One Line" keeps it in the box
        {
            // the log on disk: written, then read back (in a folder of its own)
            const auto dir = std::filesystem::temp_directory_path() / std::format("ircpp-selfcheck-{}", ::getpid());
            Logger lg;
            lg.set_folder(dir.string());
            const core::Session* s = M().client.session(M().client.focused());
            const core::Server* srv = s ? M().client.server(s->server) : nullptr;
            if (s != nullptr && srv != nullptr) {
                core::Line l{.at = core::Clock::now(), .ev = core::Ev::chan_message,
                             .text = core::format_event(M().client.formats()[static_cast<std::size_t>(core::Ev::chan_message)].format, {"alice", "to disk", "@"})};
                lg.write(*srv, *s, l);
                lg.write(*srv, *s, l);
                const auto back = lg.tail(*srv, *s, M().client.formats());
                ok(back.size() == 2 && back[0].nick == "alice" && irc::strip_irc(back[0].text).ends_with("to disk"),
                   "a log is written to disk and read back");
            }
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
        app.send(msg::Pasted{"one\ntwo\nthree\nfour\nfive"});
        ok(M().paste_lines.size() == 5 && tools::is_open(M(), Tool::message), "a five-line paste asks before sending");
        app.send(msg::ToolHit{Tool::message, tools::on_button, 0, 1});
        ok(M().paste_lines.empty() && !tools::is_open(M(), Tool::message) && M().win.sess.input.text.empty(), "Cancel drops it");
        app.send(msg::Pasted{"one\ntwo\nthree\nfour"});
        app.send(msg::ToolHit{Tool::message, tools::on_button, 1, 1});
        ok(M().win.sess.input.text == "one two three four", "As One Line keeps it in the box");
        app.press_key(Key::u, Mods{.ctrl = true});
        // Tab completes :shortcodes:
        app.send(msg::Typed{":rock"});
        app.press_key(Key::tab, Mods{});
        ok(M().win.sess.input.text == ":rocket: ", "Tab completes a :shortcode:");
        app.press_key(Key::u, Mods{.ctrl = true});
        // the Your Commands page opens the lists that used to be scripts
        app.send(msg::OpenTool{Tool::preferences});
        {
            int cat = 0, page = -1;
            for (const auto& [group, pages] : pref_categories()) for (const auto& p : pages) { if (p == "Your Commands") page = cat; ++cat; }
            app.send(msg::ToolHit{Tool::preferences, tools::on_cat, page, 1});
            const auto rows = pref_rows(M().tools.prefs);
            int row = -1;
            for (std::size_t r = 0; r < rows.size(); ++r) if (rows[r].label == "CTCP answers") row = static_cast<int>(r);
            app.send(msg::ToolHit{Tool::preferences, tools::on_pref, row, 1});
            ok(tools::is_open(M(), Tool::edit_list) && M().tools.el_which == "ctcpreply", "a Settings button opens its list (CTCP answers)");
        }
        for (Tool t : std::vector<Tool>{M().tools.open}) app.send(msg::CloseTool{t});

        // the "/" list: more than nine commands scroll with the keys and the wheel
        app.press_key(Key::u, Mods{.ctrl = true});
        app.type("/");
        app.tick();
        ok(M().win.sess.cmd_open && M().win.sess.cmd.items.size() > 9, "typing / lists the commands");
        for (int i = 0; i < 12; ++i) app.press_key(Key::down);
        app.tick();
        ok(M().win.sess.cmd.scroll.offset.y > 0, "the command list follows the picked row");
        if (const auto r = app.host().node_rect(node_id("cmd-area"))) {
            const float before = M().win.sess.cmd.scroll.offset.y;
            app.window().scroll(r->center(), {0, 120});
            app.tick();
            ok(M().win.sess.cmd.scroll.offset.y < before, "the wheel scrolls the command list");
        } else ok(false, "the command list scrolls");
        app.send(msg::CmdPick{0});
        ok(M().win.sess.input.text.starts_with("/") && M().win.sess.input.text.ends_with(" "), "a click on a command fills it in");
        app.press_key(Key::u, Mods{.ctrl = true});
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

/// `ircpp --probe-bouncer host[:port] user password [network]`: the Stay
/// Online check against a real bouncer, then (with a network) the login
/// its Network List entry would make. No window.
int probe_bouncer(std::string addr, std::string user, std::string pass, std::string network) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    Model m;
    BouncerSetup& b = m.tools.bnc;
    b.v.host = addr;
    b.v.user = user;
    b.v.password = pass;
    b.v.trust = std::getenv("IRCPP_TRUST") != nullptr;   // trust a self-signed certificate
    const auto a = bnc::parse_address(addr);
    if (!a) { std::printf("not an address: %s\n", addr.c_str()); return 2; }
    bnc::start(m, bnc::Goal::login, *a);
    std::printf("-- %s\n", b.v.status_text.c_str());
    std::shared_ptr<net::Link> link = b.link;
    link->run(std::stop_token{}, [&](net::Event ev) {
        if (b.link != link) { link->close(); return; }
        std::visit(overloaded{
            [&](net::ev::Opened& o) { std::printf("-- connected to %s\n", o.address.c_str()); bnc::on_open(m); },
            [&](net::ev::Line& l) { std::printf("<< %s\n", l.text.c_str()); bnc::on_line(m, l.text); },
            [&](net::ev::Closed& c) { std::printf("-- closed: %s\n", c.reason.c_str()); bnc::on_close(m, c.reason); },
            [&](net::ev::Queued&) {},
        }, ev);
    });
    std::printf("== %s\n", b.v.status_text.c_str());
    if (b.v.status != BncStatus::ok) return 1;
    if (network.empty()) return 0;
    // the entry it would make, connected for real by the client
    core::NetworkConfig cfg = bnc::entry_for(b, *a, network);
    cfg.nick = user;
    return probe(cfg);
}

}  // namespace
}  // namespace ircpp::app

int main(int argc, char** argv) {
    using namespace ircpp;
    using namespace ircpp::app;

    std::string png, connect, nick, join, probe_host, shot_type, shot_follow;
    std::vector<std::string> shot_prefs;
    bool demo = false, headless = false, dark = false, plain = false;
    Vec2 size = window_size("main");
    float dpi = 2.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const auto next = [&] { return i + 1 < argc ? std::string{argv[++i]} : std::string{}; };
        if (a == "--demo") demo = true;
        else if (a == "--headless") headless = demo = true;
        else if (a == "--dark") dark = true;
        else if (a == "--theme") g_startup.theme = next();
        else if (a == "--themes") {
            for (const Skin& s : skins()) std::printf("%-18s %s\n", std::string{s.id}.c_str(), std::string{s.name}.c_str());
            return 0;
        }
        else if (a == "--plain") plain = true;
        else if (a == "--png") png = next();
        else if (a == "--type") shot_type = next();
        else if (a == "--follow") shot_follow = next();
        else if (a == "--pref") shot_prefs.push_back(next());
        else if (a == "--connect") connect = next();
        else if (a == "--probe") probe_host = next();
        else if (a == "--spell") {
            // check a line with the native checker: what it flags, what it suggests
            const std::string text = next();
            auto sc = spell::make_native();
            if (i + 1 < argc && argv[i + 1][0] != '-') sc->set_language(next());
            std::printf("%s\n", std::format("checker: {} ({} languages)", sc->name(), sc->languages().size()).c_str());
            for (const spell::Range r : spell::check_line(*sc, text, {})) {
                std::string s;
                for (const std::string& g : sc->suggest(text, r)) s += (s.empty() ? "" : ", ") + g;
                std::printf("%s\n", std::format("  {:<16} -> {}", text.substr(static_cast<std::size_t>(r.first), static_cast<std::size_t>(r.second - r.first)), s).c_str());
            }
            return 0;
        }
        else if (a == "--probe-bouncer") {
            std::string addr = next(), user = next(), pass = next();
            std::string net = i + 1 < argc && argv[i + 1][0] != '-' ? next() : std::string{};
            return probe_bouncer(addr, user, pass, net);
        }
        else if (a == "--nick") nick = next();
        else if (a == "--join") join = next();
        else if (a == "--dpi") dpi = std::strtof(next().c_str(), nullptr);
        else if (a == "--size") { size.x = std::strtof(next().c_str(), nullptr); size.y = std::strtof(next().c_str(), nullptr); }
        else {
            std::fprintf(stderr,
                         "usage: %s [--connect host[:port] [--nick N] [--join #chan] [--plain]]\n"
                         "       %s --demo [--png OUT [--size W H] [--dpi S]] [--dark] [--theme ID]\n"
                         "       %s --themes       (the theme IDs)\n"
                         "       %s --headless\n", argv[0], argv[0], argv[0], argv[0]);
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
        // any setting, as Page/Label=value; then text typed into the input box
        for (const std::string& p : shot_prefs)
            if (const auto eq = p.find('='); eq != std::string::npos) m.tools.prefs.values.emplace_back(p.substr(0, eq), p.substr(eq + 1));
        if (!shot_prefs.empty()) tools::apply_prefs(m);
        if (!shot_type.empty()) (void)ClientApp::update(m, msg::Typed{shot_type});
        if (!shot_follow.empty()) (void)ClientApp::update(m, msg::Follow{shot_follow});
        return render_png(std::move(m), size, dpi, png);
    }

    AppConfig cfg;
    cfg.title = "ircpp";
    cfg.size = size;
    cfg.min_size = window_min_size("main");
    cfg.fonts = fonts();
    if (headless) return self_check(std::move(cfg));
    return mayag::run<ClientApp>(std::move(cfg));
}
