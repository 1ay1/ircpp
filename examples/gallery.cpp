// gallery.cpp — every ircpp window and widget, one scene each
//
//   ircpp-gallery                         a live window (click around)
//   ircpp-gallery --png out.png --scene main [--dark] [--size W H] [--dpi 2]
//   ircpp-gallery --all DIR               every scene, light and dark, to DIR
//   ircpp-gallery --headless              scripted self-check (CI)

#include "demo.hpp"
#include <ircpp/ui.hpp>

#include <mayag/backend/tiled.hpp>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

using namespace ircpp::ui;
using namespace demo_state;

namespace {
std::string g_scene = "main";   // what --scene asked for, for the live window
bool g_dark = false;
std::string g_theme;            // --theme: a skins() id ("" the default)
Vec2 g_size{960, 600};
Vec2 g_pointer{};               // the last pointer position: where a right-click menu opens
}  // namespace

struct Gallery {
    struct Model {
        std::string scene = "main";
        bool dark = false;
        State s = make();
    };
    struct Act { Action a; };
    struct Quit {};
    using Msg = std::variant<Act, Quit>;
    using Cmd = mayag::Cmd<Msg, upload_image>;

    static Cmd init(Model& m) {
        m.scene = g_scene;
        m.dark = g_dark;
        m.s = make_scene(g_scene, g_size);
        return Cmd{logo_upload()};
    }
    static Cmd update(Model& m, Act a) { apply_action(m.s, a.a); return {}; }
    static Cmd update(Model&, Quit) { return Cmd::quit(); }

    static Theme theme(const Model& m) { return look_of(m).theme(); }
    static Look look_of(const Model& m) {
        Look L = Look::of(g_theme, m.dark);
        L.prefs = m.s.prefs;
        return L;
    }

    static Node view(const Model& m) {
        const Look L = look_of(m);
        Ui u{L, ctx()};
        static Scrolls scrolls;
        u.scrolls = &scrolls;
        return scene_view(u, m.s, m.scene);
    }

    static std::optional<Msg> on(const Model& m, const Clicked& c) {
        if (auto r = route_click(m.s, c, g_pointer)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const MouseMove& mv) {
        g_pointer = mv.position;
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Pressed& p) {
        if (auto r = route_press(m.s, p)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Dragged& d) {
        if (auto r = route_drag(m.s, d)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const Scrolled& s) {
        if (auto r = route_scroll(m.s, s)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const KeyEvent& k) {
        if (k.key == Key::escape && m.s.win.menu_open < 0 && !m.s.win.popup_at) return Quit{};
        if (auto r = route_key(m.s, k)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model& m, const TextEvent& t) {
        if (auto r = route_text(m.s, t)) return Act{*r};
        return std::nullopt;
    }
    static std::optional<Msg> on(const Model&, const CloseRequest&) { return Quit{}; }
};

namespace {

std::shared_ptr<typo::FontStack> fonts() {
    static auto f = [] {
        auto s = typo::system::default_stack(typo::FontConfig{.mode = typo::RenderMode::hybrid, .atlas_size = 1024});
        // the chat font: the platform's monospace (Menlo on macOS), as gui_text_font
        (void)typo::system::attach_family(*s, FontFamily::mono);
        return s;
    }();
    return f;
}

int render_png(const std::string& scene, bool dark, Vec2 size, float dpi, const std::string& out) {
    Gallery::Model m;
    m.scene = scene;
    m.dark = dark;
    m.s = make_scene(scene, size);
    const Theme t = Gallery::theme(m);
    Ctx c{size, dpi, 0.0, t, nullptr};
    typo::StackMeasurer sm{*fonts()};
    c.text_measurer = &sm;
    Node root = settled_view<Gallery>(m, c, size, sm);
    RenderOptions ro;
    // the main window's scenes of a glass theme keep their alpha (dialogs are solid windows)
    const bool main_window = scene.starts_with("main") || scene == "menu" || scene == "nick-menu" || scene == "cmd-popup"
                          || scene == "bars" || scene == "scrolled";
    ro.background = main_window ? t.background.fade(t.window_opacity) : t.background;
    ro.theme = t;
    ro.dpi_scale = dpi;
    ro.fonts = fonts();
    ro.images.emplace_back(logo_texture, std::make_shared<const ImageData>(logo_pixels()));
    if (!render_to_png(root, size, out, ro)) {
        std::fprintf(stderr, "ircpp-gallery: can't write %s\n", out.c_str());
        return 1;
    }
    std::printf("%s  %s  %gx%g\n", out.c_str(), scene.c_str(), size.x, size.y);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string png, all_dir, scene = "main";
    bool dark = false, headless = false;
    Vec2 size{0, 0};
    float dpi = 2.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--png" && i + 1 < argc) png = argv[++i];
        else if (a == "--all" && i + 1 < argc) all_dir = argv[++i];
        else if (a == "--scene" && i + 1 < argc) scene = argv[++i];
        else if (a == "--dark") dark = true;
        else if (a == "--theme" && i + 1 < argc) g_theme = argv[++i];
        else if (a == "--headless") headless = true;
        else if (a == "--dpi" && i + 1 < argc) dpi = std::strtof(argv[++i], nullptr);
        else if (a == "--size" && i + 2 < argc) {
            size.x = std::strtof(argv[++i], nullptr);
            size.y = std::strtof(argv[++i], nullptr);
        } else if (a == "--list") {
            for (const auto& s : scenes()) std::printf("%-14s %gx%g  %s\n", s.name, s.size.x, s.size.y, s.what);
            return 0;
        } else {
            std::fprintf(stderr, "usage: %s [--png OUT --scene NAME [--dark] [--theme clearlooks|adwaita] [--size W H] [--dpi S]] "
                                 "[--all DIR] [--list] [--headless]\n", argv[0]);
            return 2;
        }
    }
    const auto size_of = [&](const std::string& name) {
        if (size.x > 0) return size;
        for (const auto& s : scenes()) if (name == s.name) return s.size;
        return Vec2{900, 600};
    };
    if (!all_dir.empty()) {
        std::filesystem::create_directories(all_dir);
        int rc = 0;
        for (const auto& s : scenes())
            for (bool d : {false, true})
                rc |= render_png(s.name, d, size_of(s.name), dpi,
                                 all_dir + "/" + s.name + (d ? "-dark" : "") + ".png");
        return rc;
    }
    if (!png.empty()) return render_png(scene, dark, size_of(scene), dpi, png);

    AppConfig cfg;
    cfg.title = "ircpp";
    cfg.size = size_of(scene);
    cfg.fonts = fonts();
    g_scene = scene;
    g_dark = dark;
    g_size = cfg.size;
    if (headless) {
        return run_headless<Gallery>(std::move(cfg), [](auto& app) {
            for (int i = 0; i < 3; ++i) app.tick();
            int fails = 0;
            const auto ok = [&](bool c, const char* what) {
                std::printf("  %s  %s\n", c ? "ok  " : "FAIL", what);
                if (!c) ++fails;
            };
            ok(app.window().frames_presented() >= 1, "the main window rendered");
            app.click(node_id("tree-row", 3));
            app.tick();
            ok(app.model().s.win.current == 3, "clicking a tree row selects that channel");
            app.click(node_id("menubar", 1));
            app.tick();
            ok(app.model().s.win.menu_open == 1, "clicking View opens its menu");
            app.press_key(Key::escape, Mods{});
            app.tick();
            ok(app.model().s.win.menu_open < 0, "Escape closes the menu");

            // menus by keyboard: F10 opens the first, Right moves along, Down walks the rows
            app.press_key(Key::f10, Mods{});
            app.press_key(Key::right, Mods{});
            ok(app.model().s.win.menu_open == 1 && app.model().s.win.menu_hover == 0, "F10 then Right: View, first row");
            app.press_key(Key::down, Mods{});
            ok(app.model().s.win.menu_hover == 1, "Down moves to the next row");
            for (int i = 0; i < 3; ++i) app.press_key(Key::down, Mods{});
            ok(app.model().s.win.menu_hover == 5, "Down skips the separator");
            app.press_key(Key::right, Mods{});
            ok(app.model().s.win.sub_open == 5 && app.model().s.win.menu_sub_hover == 0, "Right opens the Theme submenu");
            app.press_key(Key::enter, Mods{});
            ok(app.model().s.win.menu_open < 0, "Enter picks a theme and closes the menu");

            // dragging the left pane divider
            const float before = app.model().s.prefs.pane_left;
            const Vec2 at = app.center_of(node_id("pane", 0));
            app.window().press(at);
            app.tick();
            app.window().move_to({at.x + 30, at.y});
            app.tick();
            app.window().move_to({at.x + 60, at.y});
            app.tick();
            app.window().release({at.x + 60, at.y});
            app.tick();
            ok(std::abs(app.model().s.prefs.pane_left - (before + 60)) < 1.0f, "dragging the divider resizes the left pane");

            // the input box: type, move the caret, select, replace
            app.type("hello world");
            app.press_key(Key::home, Mods{});
            app.press_key(Key::right, Mods{});
            Mods shift{};
            shift.shift = true;
            for (int i = 0; i < 4; ++i) app.press_key(Key::right, shift);
            ok(app.model().s.win.sess.input.has_selection(), "Shift+Right selects");
            app.type("ELLO");
            ok(app.model().s.win.sess.input.text == "hELLO world", "typing replaces the selection");
            app.press_key(Key::end, Mods{});
            app.press_key(Key::backspace, Mods{});
            ok(app.model().s.win.sess.input.text == "hELLO worl", "Backspace at the end deletes one");
            app.type(" teh");
            ok(app.model().s.win.sess.input.misspelled.size() == 1, "a misspelled word is marked");

            // right-click a nick: its menu, two submenus deep
            app.window().click(app.center_of(node_id("ulist", 2)), MouseButton::right);
            app.tick();
            ok(app.model().s.win.popup_at.has_value() && app.model().s.win.popup.size() == 8, "right-click on a nick opens its menu");
            app.click(node_id("popup", 7));
            ok(app.model().s.win.popup_sub == 7, "clicking Operator Actions opens it");
            app.press_key(Key::escape, Mods{});
            ok(!app.model().s.win.popup_at.has_value(), "Escape closes the popup");

            // a drag in the chat selects lines
            const auto r = app.node_rect(node_id("chat"));
            if (r) {
                app.window().press({r->left() + 200, r->top() + 30});
                app.tick();
                app.window().move_to({r->left() + 200, r->top() + 80});
                app.tick();
                app.window().move_to({r->left() + 200, r->top() + 120});
                app.tick();
                app.window().release({r->left() + 200, r->top() + 120});
                app.tick();
                const ChatState& ch = app.model().s.win.sess.chat;
                ok(ch.sel_anchor >= 0 && ch.sel_end > ch.sel_anchor, "dragging in the chat selects lines");
            } else ok(false, "the chat box is on screen");

            // the user list scrolls
            app.window().scroll(app.center_of(node_id("ulist", 2)), {0, -200});
            app.tick();
            ok(app.model().s.win.sess.user_scroll.offset.y > 0, "the user list scrolls");
            std::printf("%s\n", fails == 0 ? "PASS" : "FAIL");
            return fails;
        });
    }
    return mayag::run<Gallery>(std::move(cfg));
}
