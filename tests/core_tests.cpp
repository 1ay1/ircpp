// tests/core_tests.cpp — the protocol and the client, without a window or a socket
//
// Each check names what it proves; a failure prints where it is.

#include <ircpp/core/client.hpp>
#include <ircpp/core/settings.hpp>
#include <ircpp/irc/casemap.hpp>
#include <ircpp/irc/ctcp.hpp>
#include <ircpp/irc/format.hpp>
#include <ircpp/irc/isupport.hpp>
#include <ircpp/irc/message.hpp>

#include <algorithm>
#include <cstdio>
#include <source_location>
#include <string>
#include <string_view>
#include <variant>

using namespace ircpp;

namespace {

int g_failures = 0, g_checks = 0;

void check(bool ok, std::string_view what, std::source_location at = std::source_location::current()) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("  FAIL  %.*s  (%s:%u)\n", static_cast<int>(what.size()), what.data(), at.file_name(), at.line());
}

void section(std::string_view name) { std::printf("%.*s\n", static_cast<int>(name.size()), name.data()); }

// ── a scripted server ───────────────────────────────────────────────────

/// A client connected to a pretend network: feed it server lines, read what it sent.
struct Harness {
    core::Client c;
    core::ServerId id;
    core::Time now{std::chrono::sys_days{std::chrono::year{2026} / 10 / 14}};
    std::vector<std::string> sent;
    std::vector<core::SessionId> focused;

    Harness() {
        id = c.add_network({.name = "Test", .host = "irc.test", .nick = "me", .autojoin = {"#ircpp"}});
        take(c.connect(id, now));
        take(c.on_open(id, now));
    }
    void take(const core::Effects& fx) {
        for (const auto& e : fx) {
            if (const auto* s = std::get_if<core::fx::Send>(&e)) sent.push_back(s->line);
            if (const auto* f = std::get_if<core::fx::Focus>(&e)) { focused.push_back(f->session); c.focus(f->session); }
        }
    }
    void line(std::string_view l) { take(c.on_line(id, l, now)); }
    void type(core::SessionId s, std::string_view t) { take(c.input(s, t, now)); }
    [[nodiscard]] bool sent_line(std::string_view l) const { return std::ranges::find(sent, l) != sent.end(); }
    [[nodiscard]] const core::Session* chan(std::string_view n) const { return c.find(id, n); }
    [[nodiscard]] std::string last(const core::Session* s) const {
        return s && !s->lines.empty() ? irc::strip_irc(s->lines.back().text) : std::string{};
    }
    void welcome() {
        line(":irc.test CAP * LS :multi-prefix server-time away-notify");
        line(":irc.test CAP * ACK :multi-prefix server-time away-notify");
        line(":irc.test 001 me :Welcome to the Test network, me");
        line(":irc.test 005 me CHANTYPES=# PREFIX=(ov)@+ NETWORK=Test CASEMAPPING=rfc1459 :are supported");
    }
};

void test_messages() {
    section("messages");
    auto m = irc::parse("@time=2026-10-14T10:02:11.000Z;msgid=a\\sb :alice!~a@host PRIVMSG #ircpp :hello there\r\n");
    check(m.has_value(), "a tagged PRIVMSG parses");
    check(m->command == "PRIVMSG" && m->param(0) == "#ircpp" && m->trailing() == "hello there", "command and params");
    check(m->source.nick == "alice" && m->source.user == "~a" && m->source.host == "host", "the source splits");
    check(m->tag("msgid") == "a b", "tag values are unescaped");
    check(m->tag("time").has_value() && !m->tag("nope").has_value(), "tags are looked up by key");

    const auto n = irc::parse(":irc.test 353 me = #ircpp :@alice +bob carol");
    check(n && n->numeric() == 353 && n->params.size() == 4, "numerics keep every param");
    check(!irc::parse("   ").has_value() && irc::parse("   ").error() == irc::ParseError::empty, "blank lines are an error");
    check(!irc::parse(":src").has_value(), "a source alone is an error");
    check(irc::parse("privmsg #a b")->command == "PRIVMSG", "commands are upper-cased");

    irc::Message out{"PRIVMSG", {"#ircpp", "hi there"}};
    check(out.str() == "PRIVMSG #ircpp :hi there", "a trailing param with a space gets a colon");
    check(irc::Message{"JOIN", {"#a"}}.str() == "JOIN #a", "a plain last param doesn't");
    out.tags.push_back({"+draft/reply", "a;b c"});
    check(out.str().starts_with("@+draft/reply=a\\:b\\sc "), "tag values are escaped");
    check(irc::parse(out.str())->tag("+draft/reply") == "a;b c", "and round-trip");
}

void test_protocol_bits() {
    section("casemap, isupport, ctcp");
    irc::CaseMap rfc{irc::CaseMapping::rfc1459}, ascii{irc::CaseMapping::ascii};
    check(rfc.equal("Nick[a]", "nick{A}"), "rfc1459 folds brackets");
    check(!ascii.equal("Nick[a]", "nick{A}") && ascii.equal("NICK", "nick"), "ascii folds letters only");

    irc::ISupport is;
    is.apply(*irc::parse(":s 005 me PREFIX=(qaohv)~&@%+ CHANTYPES=#& CHANMODES=beI,k,l,imnpst NETWORK=Libera :ok"));
    check(is.network == "Libera" && is.prefix_symbols == "~&@%+", "005 tokens fold in");
    check(is.rank_of_symbol('@') == 2 && !is.rank_of_symbol('x'), "prefix ranks");
    check(is.is_channel("&local") && !is.is_channel("alice"), "channel types");
    const std::vector<std::string> args{"alice", "key"};
    const auto changes = irc::parse_modes(is, "+o-k+n", args);
    check(changes.size() == 3 && changes[0].arg == "alice" && changes[1].arg == "key" && changes[2].arg.empty(),
          "mode args are matched to the modes that take them");
    const auto [syms, nick] = is.split_prefixes("@+bob");
    check(syms == "@+" && nick == "bob", "NAMES prefixes split off");

    const auto c = irc::parse_ctcp("\x01" "ACTION waves\x01");
    check(c && c->command == "ACTION" && c->args == "waves", "an ACTION parses");
    check(irc::make_ctcp("VERSION") == "\x01VERSION\x01", "a CTCP is built");
    check(!irc::parse_ctcp("hello"), "plain text isn't CTCP");

    const auto t = core::parse_server_time("2026-10-14T10:02:11.250Z");
    check(t && std::chrono::duration_cast<std::chrono::milliseconds>(t->time_since_epoch()).count() % 1000 == 250,
          "server-time keeps milliseconds");
    const auto parts = core::split_message(std::string(900, 'a') + " tail", 400);
    check(parts.size() == 3 && std::ranges::all_of(parts, [](const std::string& p) { return p.size() <= 400; }),
          "long messages split under the limit");
}

void test_registration() {
    section("registration");
    Harness h;
    check(h.sent_line("CAP LS 302") && h.sent_line("NICK me") && h.sent_line("USER ircpp 0 * :ircpp user"),
          "opening sends CAP LS, NICK and USER");
    h.line(":irc.test CAP * LS :multi-prefix server-time sasl foo");
    check(h.sent_line("CAP REQ :multi-prefix server-time"), "only wanted caps are requested (no sasl without an account)");
    h.line(":irc.test CAP * ACK :multi-prefix server-time");
    check(h.sent_line("CAP END"), "CAP END after the ACK");
    h.line(":irc.test 433 * me :Nickname is already in use");
    check(h.sent_line("NICK me_"), "a taken nick gets an underscore");
    h.line(":irc.test 001 me_ :Welcome");
    const core::Server* s = h.c.server(h.id);
    check(s->online() && s->nick == "me_", "001 means online, with the nick it gave us");
    check(h.sent_line("JOIN #ircpp"), "autojoin");
    h.line("PING :abc");
    check(h.sent_line("PONG :abc"), "PING is answered");
}

void test_channels() {
    section("channels");
    Harness h;
    h.welcome();
    h.line(":me!~me@host JOIN #ircpp");
    const core::Session* ch = h.chan("#ircpp");
    check(ch && ch->joined && ch->kind == core::Kind::channel, "our JOIN opens the channel");
    check(!h.focused.empty() && h.focused.back() == ch->id, "and brings it to the front");
    h.line(":irc.test 332 me #ircpp :the topic");
    h.line(":irc.test 353 me = #ircpp :me +bob @alice carol");
    h.line(":irc.test 366 me #ircpp :End of /NAMES list.");
    ch = h.chan("#ircpp");
    check(ch->topic == "the topic", "the topic is kept");
    check(ch->members.size() == 4 && ch->members[0].nick == "alice" && ch->members[1].nick == "bob",
          "members sort by rank, then name");
    check(h.sent_line("WHO #ircpp"), "a WHO fills in hosts and away");
    h.line(":irc.test 352 me #ircpp ~c host.c irc.test carol G :0 Carol C");
    h.line(":irc.test 315 me #ircpp :End of WHO");
    ch = h.chan("#ircpp");
    const auto carol = std::ranges::find(ch->members, "carol", &core::Member::nick);
    check(carol != ch->members.end() && carol->away && carol->host == "host.c", "WHO marks carol away");
    check(h.last(ch).find("End of WHO") == std::string::npos, "the WHO is silent");

    h.line(":dave!~d@h JOIN #ircpp");
    check(h.chan("#ircpp")->members.size() == 5, "a JOIN adds a member");
    h.line(":irc.test MODE #ircpp +o dave");
    check(h.chan("#ircpp")->members[1].nick == "dave", "+o moves dave up among the ops");
    h.line(":dave!~d@h NICK dan");
    check(std::ranges::find(h.chan("#ircpp")->members, "dan", &core::Member::nick) != h.chan("#ircpp")->members.end(),
          "NICK renames the member");
    h.line(":dan!~d@h PART #ircpp :bye");
    check(h.chan("#ircpp")->members.size() == 4, "PART removes the member");
    h.line(":bob!~b@h QUIT :gone");
    check(h.chan("#ircpp")->members.size() == 3, "QUIT removes the member");
    h.line(":alice!~a@h AWAY :lunch");
    check(h.chan("#ircpp")->members[0].away, "away-notify marks alice away");
    h.line(":alice!~a@h TOPIC #ircpp :new topic");
    check(h.chan("#ircpp")->topic == "new topic", "TOPIC changes the topic");
    h.line(":alice!~a@h MODE #ircpp +s");
    check(h.chan("#ircpp")->modes.contains('s'), "flag modes are tracked");
}

void test_messages_and_input() {
    section("messages, highlights, input");
    Harness h;
    h.welcome();
    h.line(":me!~me@host JOIN #ircpp");
    const core::SessionId cid = h.chan("#ircpp")->id;
    h.c.focus(h.c.server(h.id)->tab);   // look somewhere else
    h.line(":alice!~a@h PRIVMSG #ircpp :hello world");
    check(h.chan("#ircpp")->activity == core::Activity::message && h.chan("#ircpp")->unread == 1, "a message in the background is unread");
    h.line(":alice!~a@h PRIVMSG #ircpp :hey me, look");
    check(h.chan("#ircpp")->activity == core::Activity::highlight && h.chan("#ircpp")->mentions == 1, "saying my nick highlights");
    check(h.chan("#ircpp")->lines.back().ev == core::Ev::chan_msg_hilight, "with the highlight event");
    h.line(":alice!~a@h PRIVMSG #ircpp :memes are fine");
    check(h.chan("#ircpp")->lines.back().ev == core::Ev::chan_message, "but not as part of another word");
    h.line(":alice!~a@h PRIVMSG #ircpp :\x01" "ACTION waves\x01");
    check(h.chan("#ircpp")->lines.back().ev == core::Ev::chan_action, "CTCP ACTION prints as an action");
    h.line(":bob!~b@h PRIVMSG me :psst");
    const core::Session* q = h.chan("bob");
    check(q && q->kind == core::Kind::query && q->mentions == 1, "a private message opens a query");
    h.line(":bob!~b@h PRIVMSG me :\x01VERSION\x01");
    check(std::ranges::any_of(h.sent, [](const std::string& s) { return s.starts_with("NOTICE bob :\x01VERSION ircpp"); }),
          "VERSION is answered");

    h.c.focus(cid);
    check(h.chan("#ircpp")->unread == 0 && h.chan("#ircpp")->activity == core::Activity::none, "focusing clears activity");
    h.type(cid, "hi all");
    check(h.sent_line("PRIVMSG #ircpp :hi all") && h.chan("#ircpp")->lines.back().ev == core::Ev::your_message,
          "typed text is sent and shown");
    h.type(cid, "/me dances");
    check(h.sent_line("PRIVMSG #ircpp :\x01" "ACTION dances\x01"), "/me");
    h.type(cid, "/join rust");
    check(h.sent_line("JOIN #rust"), "/join adds the #");
    h.type(cid, "/op alice bob");
    check(h.sent_line("MODE #ircpp +oo alice bob"), "/op batches nicks");
    h.type(cid, "/msg carol yo");
    check(h.sent_line("PRIVMSG carol :yo"), "/msg");
    h.type(cid, "/query dave");
    check(h.chan("dave") != nullptr && h.focused.back() == h.chan("dave")->id, "/query opens and focuses");
    h.type(cid, "//not a command");
    check(h.sent_line("PRIVMSG #ircpp :/not a command"), "// sends a literal slash");
    h.type(cid, "/stats u");
    check(h.sent_line("STATS u"), "unknown commands go to the server");
    h.type(cid, "/part bye now");
    check(h.sent_line("PART #ircpp :bye now"), "/part with a reason");
    h.line(":me!~me@host KICK #ircpp me :out");
    h.line(":alice!~a@h KICK #ircpp me :out");
    check(!h.chan("#ircpp")->joined, "being kicked leaves the channel");

    const auto before = h.sent.size();
    h.take(h.c.disconnect(h.id, "later", h.now));
    check(h.sent.size() == before + 1 && h.sent.back() == "QUIT :later", "disconnect sends QUIT");
    check(!h.c.server(h.id)->online(), "and goes offline");
}

void test_settings() {
    section("settings");
    core::Settings s;
    s.user.nick1 = "ayush";
    s.dark = true;
    s.pane_left = 222;
    core::NetworkConfig n;
    n.name = "Libera.Chat";
    n.host = "irc.libera.chat";
    n.autojoin = {"#ircpp", "#secret hunter2"};
    n.commands = {"msg NickServ IDENTIFY x"};
    n.use_global_identity = false;
    n.nick = "other";
    n.sasl_password = "pw";
    s.networks.push_back(n);
    s.formats = core::default_text_events();
    s.formats[static_cast<std::size_t>(core::Ev::join)].format = "$1 is here";
    const std::string text = core::to_text(s);
    check(text.contains("autojoin = #secret hunter2") && text.contains("[event]"), "lists repeat their key; changed formats are saved");
    check(!text.contains("Channel Message"), "unchanged formats are not");
    const core::Settings back = core::from_text(text);
    check(back == s, "settings round-trip through text");
    check(core::from_text("[network]\nname = X\nbogus = 1\n").networks.size() == 1, "unknown keys are ignored");
    const core::NetworkConfig id = core::with_identity(back.networks[0], back.user);
    check(id.nick == "other", "a network's own identity wins when set");
    core::NetworkConfig g;
    check(core::with_identity(g, back.user).nick == "ayush", "else the global one");
}

}  // namespace

namespace {

void test_windows_data() {
    section("what the windows show");
    Harness h;
    h.welcome();
    h.line(":me!~me@host JOIN #ircpp");
    const core::SessionId cid = h.chan("#ircpp")->id;

    // the Channel List
    h.take(h.c.request_listing(h.id));
    check(h.sent_line("LIST"), "the Channel List asks with LIST");
    const std::size_t lines_before = h.c.server(h.id)->tab == core::SessionId{} ? 0 : h.c.session(h.c.server(h.id)->tab)->lines.size();
    h.line(":irc.test 321 me Channel :Users  Name");
    h.line(":irc.test 322 me #ircpp 42 :[+nt] the ircpp channel");
    h.line(":irc.test 322 me #other 7 :elsewhere");
    h.line(":irc.test 323 me :End of /LIST");
    const core::Server* srv = h.c.server(h.id);
    check(srv->listing.size() == 2 && srv->listing[0].users == 42 && srv->listing[0].topic == "the ircpp channel",
          "LIST replies fill the listing, modes stripped from the topic");
    check(!srv->listing_open, "323 ends it");
    check(h.c.session(srv->tab)->lines.size() == lines_before, "a listing the window asked for isn't printed");

    // the Ban List
    h.take(h.c.request_masks(cid, 'b'));
    check(h.sent_line("MODE #ircpp +b"), "the Ban List asks with MODE +b");
    h.line(":irc.test 367 me #ircpp *!*@bad.host op!~o@h 1760000000");
    h.line(":irc.test 368 me #ircpp :End of Channel Ban List");
    const core::Session* ch = h.chan("#ircpp");
    check(ch->masks.size() == 1 && ch->masks[0].mask == "*!*@bad.host" && ch->masks[0].by == "op", "367 fills the ban list");
    h.take(h.c.request_masks(cid, 'b'));
    h.line(":irc.test 368 me #ircpp :End of Channel Ban List");
    check(h.chan("#ircpp")->masks.empty(), "an empty reply empties it");

    // ignores
    h.type(cid, "/ignore troll");
    check(h.c.ignores.size() == 1 && h.c.ignores[0].mask == "troll!*@*", "/ignore takes a nick as a mask");
    const auto n = h.chan("#ircpp")->lines.size();
    h.line(":troll!~t@x PRIVMSG #ircpp :spam");
    check(h.chan("#ircpp")->lines.size() == n && h.c.ignored.channel == 1, "an ignored nick's messages are dropped and counted");
    h.type(cid, "/unignore troll");
    h.line(":troll!~t@x PRIVMSG #ircpp :hello again");
    check(h.chan("#ircpp")->lines.size() > n, "/unignore lets them through");

    // URLs and mentions
    h.line(":alice!~a@h PRIVMSG #ircpp :see https://example.org/page, and (www.example.com)");
    check(h.c.urls.size() == 2 && h.c.urls[0] == "https://example.org/page" && h.c.urls[1] == "www.example.com",
          "the URL grabber takes links, without trailing punctuation");
    h.line(":alice!~a@h PRIVMSG #ircpp :me: are you there?");
    check(!h.c.mention_log.empty() && h.c.mention_log.back().who == "alice" && h.c.mention_log.back().where == "#ircpp",
          "a highlight goes to the Mentions window");

    // friends
    h.take(h.c.add_friend("bob"));
    check(h.sent_line("ISON bob"), "a friend is polled with ISON where MONITOR is missing");
    h.line(":irc.test 303 me :bob");
    const auto seen = std::ranges::find(h.c.friends_seen, std::string{"bob"}, &core::FriendSeen::nick);
    check(seen != h.c.friends_seen.end() && seen->online, "ISON says who is online");
    h.line(":irc.test 303 me :");
    check(!seen->online, "and who went away");

    // settings keep them
    core::Settings s;
    s.ignores = {{"*!*@bad", core::Ignore::all}};
    s.friends = {"bob", "carol"};
    s.prefs = {{"General/Hide join and part messages", "1"}};
    s.lists = {{"replace", {"teh\tthe"}}};
    s.formats = core::default_text_events();
    check(core::from_text(core::to_text(s)) == s, "ignores, friends, prefs and lists round-trip");
}

}  // namespace

int main() {
    test_messages();
    test_protocol_bits();
    test_registration();
    test_channels();
    test_messages_and_input();
    test_settings();
    test_windows_data();
    std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
