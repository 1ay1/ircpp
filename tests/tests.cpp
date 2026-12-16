// tests.cpp — the widget kit's headless checks
//
// Pure parts (mIRC parsing, labels, nick colours) are checked by value; the
// widgets are built and laid out to make sure they name the nodes update()
// matches on and stay inside their frames.

#include <ircpp/ui.hpp>

#include <cstdio>

using namespace ircpp::ui;

namespace {

int fails = 0;
void ok(bool c, const char* what) {
    std::printf("  %s  %s\n", c ? "ok  " : "FAIL", what);
    if (!c) ++fails;
}

bool has_id(const Node& n, std::uint64_t id) {
    if (n.style().id == id) return true;
    for (const auto& k : n.children())
        if (has_id(k, id)) return true;
    return false;
}

}  // namespace

int main() {
    std::printf("ircfmt\n");
    {
        auto r = parse_irc("\0034red\003 plain \002bold\002 \037u\037");
        ok(r.size() == 5, "colour, plain, bold, space, underline: five runs");
        ok(r[0].text == "red" && r[0].fg == 4, "^C4 colours the run red");
        ok(r[1].fg == -1, "a bare ^C ends the colour");
        ok(r[2].bold && r[2].text == "bold", "^B toggles bold");
        ok(r[4].underline, "^_ toggles underline");
        auto h = parse_irc("\0034,2x\017y");
        ok(h[0].fg == 4 && h[0].bg == 2, "^C4,2 sets both colours");
        ok(h[1].fg == -1 && h[1].bg == -1, "^O resets them");
        auto x = parse_irc("\004ff8800,000000z");
        ok(x[0].has_fg_rgb && x[0].fg_rgb == 0xff8800 && x[0].has_bg_rgb, "^D takes hex colours");
        ok(strip_irc("\00318\010<\010nick\00318\010>\010") == "nick", "hidden text (^H) is left out");
        auto sp = split_tab("left\tright\tmore");
        ok(sp.left == "left" && sp.right == "right\tmore", "a line splits at its first tab");
        ok(utf8_len("h\u00e9llo") == 5, "lengths count characters, not bytes");
    }

    std::printf("palette\n");
    {
        bool in_range = true;
        for (const char* n : {"alice", "bob", "carol", "x", "a-much-longer-nick"}) {
            const int c = nick_color_index(n);
            in_range = in_range && c >= 19 && c <= 29 && c != 21 && c != 23;
        }
        ok(in_range, "nick colours come from the nine readable local slots");
        ok(nick_color_index("alice") == nick_color_index("alice"), "a nick always gets the same colour");
        ok(Palette::light().bg() != Palette::dark().bg(), "light and dark boxes differ");
    }

    std::printf("labels\n");
    {
        Look L = Look::light();
        ChanItem c{"#a-really-long-channel-name", ChanKind::channel, 0, Activity::message, 12, 2};
        const std::string s = chan_label(L, c);
        ok(s == "#a-really-long-chann.. (12, 2!)", "names shorten to 20 letters, then the unread count");
        L.prefs.tab_unread = false;
        ok(chan_label(L, {"#x"}) == "#x", "no count when there's nothing unread");
        ok(mnemonic_strip("C_onnect") == "Connect" && mnemonic_strip("a__b") == "a_b", "mnemonics are dropped, __ is _");
        std::vector<User> us{{"zed"}, {"Bob", Prefix::op}, {"amy"}, {"al", Prefix::voice}};
        std::sort(us.begin(), us.end(), user_before);
        ok(us[0].nick == "Bob" && us[1].nick == "al" && us[2].nick == "amy", "ops first, then A-Z ignoring case");
    }

    std::printf("widgets\n");
    {
        const Look L = Look::light();
        Ctx c{{960, 600}, 1.0f, 0.0, L.theme(), nullptr};
        Ui u{L, c};
        ok(has_id(button(u, "ok", "_OK", {.is_default = true}), node_id("ok")), "a button is named by its id");
        ok(!has_id(button(u, "ok", "_OK", {.sensitive = false}), node_id("ok")), "an insensitive button can't be clicked");
        ok(has_id(check(u, "opt", true, "x", true, 3), node_id("opt", 3)), "an indexed check names id_of(id, i)");
        const auto menus = main_menu({});
        ok(menus.size() == 5 && mnemonic_strip(menus[1].title) == "View", "five menus, View second (Usermenu off)");
        ok(has_id(menubar(u, "mb", menus, -1), node_id("mb", 4)), "every menu title is clickable");
        ok(main_menu({.usermenu = true}).size() == 6, "gui_usermenu adds the Usermenu");

        std::vector<ChanItem> chans{{"Libera", ChanKind::server}, {"#ircpp", ChanKind::channel, 0},
                                    {"OFTC", ChanKind::server, -1, Activity::none, 0, 0, true}, {"#hidden", ChanKind::channel, 2}};
        Node tree = chan_tree(u, "row", "exp", chans, 1);
        ok(has_id(tree, node_id("row", 1)) && has_id(tree, node_id("exp", 0)), "tree rows and expanders are named");
        ok(!has_id(tree, node_id("row", 3)), "a collapsed server hides its channels");

        static MainWindowState w;   // static: the chat box scrolls w's state in place
        w.chans = chans;
        w.current = 1;
        w.sess.chat.lines.push_back({"12:31 ", "\00318alice\t\002hi\002 there https://x.org"});
        w.sess.users = {{"alice", Prefix::op}, {"bob"}};
        Node root = main_window(u, w);
        layout::layout_tree(root, {960, 600}, c.measurer());
        ok(root.frame().width() == 960 && root.frame().height() == 600, "the main window fills its frame");
        ok(has_id(root, node_id("chat")) && has_id(root, node_id("ulist", 1)) && has_id(root, node_id("input")),
           "chat, user list and input box are all there");
        bool inside = true;
        for (const auto& k : root.children())
            inside = inside && k.frame().left() >= 0 && k.frame().top() >= 0 && k.frame().right() <= 960.5f && k.frame().bottom() <= 600.5f;
        ok(inside, "nothing spills out of the window");
        ok(window_title(L, w) == "ircpp @ Libera.Chat / #ircpp (+nt) - ircpp", "the title names nick, network and channel");
        ok(has_id(root, node_id("pane", 0)) && has_id(root, node_id("pane", 1)), "both pane dividers can be grabbed");
    }

    std::printf("menus\n");
    {
        const auto um = url_menu("https://example.org/a-very-long-path/that-goes-on-and-on-and-on/index.html");
        ok(!um[0].sensitive && um[0].label.size() == 51, "a long URL heads its menu, cut to 48 + ...");
        ok(url_menu("ircs://irc.libera.chat")[2].label == "Connect", "irc:// links get Connect");
        const auto cm = chan_menu("#x", true, false, true);
        ok(cm[2].label == "Focus Channel" && cm.back().on, "a joined channel: Focus, Part, Cycle, Autojoin ticked");
        ok(chan_menu("#x", false, false, false)[2].label == "Join Channel", "not joined: Join Channel");
        const auto tm = tab_menu("#x", TabKind::channel);
        ok(tm[0].markup == MenuEntry::heading && tm[2].label.starts_with("Ban List") && tm.back().label == "Leave Channel",
           "tab menu: heading, Ban List, Leave Channel last");
        ok(tab_menu("net", TabKind::server)[2].label.starts_with("Channel List"), "a server's tab menu starts with Channel List");
        const auto im = input_menu(false, "teh", {"the"});
        ok(im[0].label == "Spelling Suggestions" && !im[2].sensitive, "input menu: suggestions, Cut greyed without a selection");
        ok(im.back().sub[5].sub[3].swatch == 3, "Colors 0-7 are swatches");
        ok(nick_menu("a")[7].sub[6].sub.size() == 12, "Operator Actions > Kick/Ban: twelve");
        ok(text_menu({}, false)[8].kind == MenuEntry::submenu, "the chat menu carries the main menu");
    }

    std::printf("windows\n");
    {
        const Look L = Look::light();
        Ctx c{{700, 500}, 1.0f, 0.0, L.theme(), nullptr};
        Ui u{L, c};
        const auto lays = [&](Node n, const char* what) {
            layout::layout_tree(n, {700, 500}, c.measurer());
            ok(n.frame().width() == 700 && n.frame().height() == 500, what);
            return n;
        };
        FriendsState fs;
        fs.friends = {{"alice", "Libera.Chat", true}, {"bob", "OFTC", false}};
        fs.selected = 1;
        Node fr = lays(friends_list(u, fs), "Friends List fills its window");
        ok(has_id(fr, node_id("fr-btn", 0)) && !has_id(fr, node_id("fr-btn", 2)), "Open Dialog is off for an offline friend");
        Node ig = lays(ignore_list(u, {{"*!*@x"}}, -1), "Ignore list fills its window");
        ok(!has_id(ig, node_id("ig-btn", 1)), "Delete needs a selection");
        static EditListState es;
        es.rows = editlist_preset("commands").rows;
        ok(es.rows.size() == 12 && es.rows[0][0] == "BANS", "User Commands come with their defaults");
        ok(editlist_preset("replace").col2 == "Replace with", "Auto Replace names its columns");
        lays(edit_list(u, editlist_preset("commands"), es), "the list editor fills its window");
        static TextEventsState te;
        lays(text_events(u, te), "Text Events fills its window");
        ok(format_event("%C18*$t%B$1%O $2", {"a", "waves"}) == "\00318*\t\002a\017 waves", "formats turn into mIRC codes");
        static KeysState ks;
        ok(ks.keys.size() > 30 && ks.keys[0].action == "Change Page", "the default key bindings");
        lays(keyboard_shortcuts(u, ks), "Keyboard Shortcuts fills its window");
        JumpToState j;
        j.rows = {{"#debian", "OFTC"}, {"#linux", "L"}, {"Libera.Chat", ""}, {"dave", "L"}};
        j.query = "de";
        const auto m = jump_matches(j);
        ok(m.size() == 2 && m[0].first == "#debian", "Jump To: a prefix (past the #) ranks first");
        lays(char_chart(u), "the Character Chart lays out");
        static BouncerWizardState bw;
        for (auto p : {BouncerWizardState::choose, BouncerWizardState::bouncer, BouncerWizardState::networks,
                       BouncerWizardState::persist, BouncerWizardState::explain}) {
            bw.page = p;
            Node n = bouncer_wizard(u, bw);
            layout::layout_tree(n, {560, 500}, c.measurer());
            ok(has_id(n, node_id("bw-btn", 1)), "every wizard page has Cancel");
        }
        static BouncerWindowState bn;
        lays(bouncer_window(u, bn), "the Bouncer window fills its window");
        static FileChooserState fc;
        lays(file_chooser(u, fc), "the file chooser fills its window");
        Node e = entry(u, "e", "teh cat", {.focused = true, .sel_from = 4, .sel_to = 7, .misspelled = {{0, 3}}});
        layout::layout_tree(e, {300, 30}, c.measurer());
        ok(e.children().size() >= 1, "an entry with a selection and a misspelling builds");
    }

    std::printf("%s\n", fails == 0 ? "PASS" : "FAIL");
    return fails == 0 ? 0 : 1;
}
