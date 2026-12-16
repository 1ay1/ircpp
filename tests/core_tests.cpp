// tests/core_tests.cpp — the protocol and the client, without a window or a socket
//
// Each check names what it proves; a failure prints where it is.

#include <ircpp/core/client.hpp>
#include <ircpp/core/emoji.hpp>
#include <ircpp/core/log.hpp>
#include <ircpp/core/settings.hpp>
#include <ircpp/core/thread.hpp>
#include <ircpp/irc/casemap.hpp>
#include <ircpp/irc/ctcp.hpp>
#include <ircpp/irc/format.hpp>
#include <ircpp/irc/isupport.hpp>
#include <ircpp/irc/message.hpp>
#include <ircpp/spell/spell.hpp>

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

void test_quiet_meta() {
    section("quiet metadata");
    Harness h;
    h.welcome();
    h.line(":me!~me@host JOIN #ircpp");
    h.line(":me!~me@host JOIN #other");   // #ircpp is now in the back
    h.c.quiet_meta = true;
    h.line(":erin!~e@h JOIN #ircpp");
    h.line(":erin!~e@h NICK erin_");
    const core::Session* ch = h.chan("#ircpp");
    check(ch->activity == core::Activity::none, "quiet joins and nick changes don't light up a tab");
    check(ch->lines.back().ev == core::Ev::change_nick && ch->lines.back().nick == "erin" && ch->lines.back().arg == "erin_",
          "a nick change keeps the old and new nick for a fold");
    h.c.quiet_meta = false;
    h.line(":frank!~f@h JOIN #ircpp");
    check(h.chan("#ircpp")->activity == core::Activity::data, "loud ones do");
}

/// What people used to write scripts for: each is a setting on the client.
void test_automation() {
    section("automation");
    using namespace std::chrono_literals;
    // shortcodes
    check(core::expand_shortcodes("ship it :rocket: :+1:") == "ship it \U0001F680 \U0001F44D", "shortcodes become emoji");
    check(core::expand_shortcodes("at 12:30:45 see C:\\x: and :nope: and a:smile:") == "at 12:30:45 see C:\\x: and :nope: and a:smile:",
          "times, paths, unknown names and words before a colon stay");
    check(!core::shortcodes_starting("roc").empty() && core::shortcodes_starting("roc")[0] == ":rocket:", "shortcodes complete");

    // the nick back: in as me_, MONITOR after the MOTD, NICK when it frees up
    {
        Harness h;
        h.line(":irc.test 433 * me :Nickname is already in use");
        h.line(":irc.test 001 me_ :Welcome");
        h.line(":irc.test 005 me_ CHANTYPES=# PREFIX=(ov)@+ MONITOR=100 :are supported");
        h.line(":irc.test 376 me_ :End of MOTD");
        check(h.sent_line("MONITOR + me"), "the nick you couldn't have is watched");
        h.line(":irc.test 731 me_ :me");
        check(h.sent_line("NICK me"), "and taken when it goes offline");
        h.line(":me_!~u@h NICK me");
        check(h.c.server(h.id)->want_nick.empty() && h.sent_line("MONITOR - me"), "then no longer watched");
    }

    Harness h;
    h.welcome();
    h.line(":irc.test 376 me :End of MOTD");
    h.line(":me!~me@host JOIN #ircpp");
    h.line(":me!~me@host JOIN #other");
    const core::SessionId cid = h.chan("#ircpp")->id;

    // shortcodes on send, and the fun commands
    h.type(cid, "done :tada:");
    check(h.sent_line("PRIVMSG #ircpp :done \U0001F389"), "what you send has its shortcodes swapped");
    h.type(cid, "/shrug ok");
    check(h.sent_line("PRIVMSG #ircpp :ok ¯\\_(ツ)_/¯"), "/shrug");
    h.c.shortcodes = false;
    h.type(cid, "raw :tada:");
    check(h.sent_line("PRIVMSG #ircpp :raw :tada:"), "and not when it's off");

    // the filters
    h.c.hide_containing = {"buy now", "/^!\\w+/"};
    auto n = h.chan("#ircpp")->lines.size();
    h.line(":spam!~s@h PRIVMSG #ircpp :BUY NOW cheap");
    h.line(":bot!~b@h PRIVMSG #ircpp :!roll 2d6");
    check(h.chan("#ircpp")->lines.size() == n, "messages with a hidden word or matching a /regex/ aren't shown");
    h.line(":alice!~a@h PRIVMSG #ircpp :buying now? no");
    check(h.chan("#ircpp")->lines.size() == n + 1, "others are");
    h.c.no_highlight_from = {"Bot"};
    h.line(":bot!~b@h PRIVMSG #ircpp :hey me, roll done");
    check(!h.chan("#ircpp")->lines.back().highlight, "a nick that never highlights doesn't");
    h.c.strip_colors = true;
    h.line(":alice!~a@h PRIVMSG #ircpp :\x03" "04red\x0f text");
    check(h.chan("#ircpp")->lines.back().text.find("\x03" "04red") == std::string::npos, "colours can be dropped");
    h.c.strip_colors = false;

    // the smart filter: comings and goings of people who talked lately only
    h.c.smart_filter = 10;
    n = h.chan("#ircpp")->lines.size();
    h.line(":idler!~i@h JOIN #ircpp");
    h.line(":idler!~i@h PART #ircpp");
    check(h.chan("#ircpp")->lines.size() == n, "an idler's join and part are hidden");
    h.line(":alice!~a@h NICK alicia");
    h.line(":alicia!~a@h PART #ircpp :bye");
    check(h.chan("#ircpp")->lines.size() == n + 1 && h.chan("#ircpp")->lines.back().ev == core::Ev::part_reason,
          "someone who talked is shown leaving, even under a new nick");
    h.c.smart_filter = 0;

    // /seen
    h.type(cid, "/seen alicia");
    check(h.last(h.chan("#ircpp")).find("leaving #ircpp") != std::string::npos, "/seen says what they did last");

    // levels: a muted channel never lights up, "every message" notifies
    h.c.levels = {{core::Client::level_key("Test", "#ircpp"), core::Level::mute}};
    h.c.focus(cid);   // read: its activity starts over
    h.c.focus(h.chan("#other")->id);
    h.line(":carol!~c@h PRIVMSG #ircpp :me: look");
    check(h.chan("#ircpp")->activity == core::Activity::none && h.chan("#ircpp")->mentions == 0, "a muted channel stays dark");
    h.c.levels = {{core::Client::level_key("Test", "#ircpp"), core::Level::all}};
    const auto fx = h.c.on_line(h.id, ":carol!~c@h PRIVMSG #ircpp :anything", h.now);
    check(std::ranges::any_of(fx, [](const core::Effect& e) { return std::holds_alternative<core::fx::Notify>(e); }),
          "\"every message\" notifies for every message");
    h.c.levels.clear();

    // kicked: back in; invited: in
    h.c.rejoin_after = 5;
    h.line(":op!~o@h KICK #ircpp me :out");
    h.sent.clear();
    h.take(h.c.tick(h.now + 6s));
    check(h.sent_line("JOIN #ircpp"), "a kick rejoins after the pause");
    h.c.join_on_invite = true;
    h.line(":carol!~c@h INVITE me :#secret");
    check(h.sent_line("JOIN #secret"), "an invite joins");

    // CTCP: your own answers, your VERSION, or nothing
    h.sent.clear();
    h.c.version_text = "mine 1.0";
    h.line(":carol!~c@h PRIVMSG me :\x01VERSION\x01");
    check(h.sent_line("NOTICE carol :\x01VERSION mine 1.0\x01"), "the VERSION answer is yours to set");
    h.c.ctcp_replies = {{"FINGER", "nctcp %s FINGER no fingers here"}};
    h.line(":carol!~c@h PRIVMSG me :\x01" "FINGER\x01");
    check(h.sent_line("NOTICE carol :\x01" "FINGER no fingers here\x01"), "CTCP Replies answer");
    h.c.answer_ctcp = false;
    h.sent.clear();
    h.line(":carol!~c@h PRIVMSG me :\x01TIME\x01");
    check(h.sent.empty(), "and with answers off, nothing goes out");

    // away: idle goes away, you come back; private messages hear it once
    h.c.away_after = 10min;
    h.c.away_reply = true;
    h.c.lag_interval = 24h;   // no ping timeout while the clock jumps
    h.take(h.c.user_active(h.now));
    h.sent.clear();
    h.take(h.c.tick(h.now + 11min));
    check(h.sent_line("AWAY :I'm away from the keyboard"), "idle long enough: away");
    h.line(":irc.test 306 me :You have been marked as being away");
    h.line(":dave!~d@h PRIVMSG me :you there?");
    h.line(":dave!~d@h PRIVMSG me :hello?");
    check(std::ranges::count_if(h.sent, [](const std::string& l) { return l.starts_with("NOTICE dave :I'm away"); }) == 1,
          "a private message is answered once");
    h.sent.clear();
    h.take(h.c.user_active(h.now + 12min));
    check(h.sent_line("AWAY"), "and activity brings you back");
    h.line(":irc.test 305 me :You are no longer marked as being away");

    // the log, and reading it back
    std::vector<std::string> logged;
    h.c.on_log = [&](const core::Server&, const core::Session&, const core::Line& l) { logged.push_back(core::log_line(l)); };
    h.line(":alice!~a@h PRIVMSG #ircpp :to the log");
    h.line(":alice!~a@h PRIVMSG #ircpp :\x01" "ACTION waves\x01");
    check(logged.size() == 2 && logged[0].ends_with("\t<alice>\tto the log") && logged[1].ends_with("\t*\talice waves"),
          "lines go to the log as plain text");
    const auto back = core::parse_log_line(logged[0], h.c.formats());
    check(back && back->ev == core::Ev::chan_message && back->nick == "alice" && back->history &&
          irc::strip_irc(back->text).ends_with("to the log"), "and read back as messages");
    h.c.backlog = [&](const core::Server&, const core::Session&, const std::vector<core::EventFormat>& f) {
        std::vector<core::Line> v;
        for (const auto& l : logged) if (auto x = core::parse_log_line(l, f)) v.push_back(*x);
        return v;
    };
    h.line(":zed!~z@h PRIVMSG me :new query");
    const core::Session* q = h.chan("zed");
    check(q && q->lines.size() == 3 && q->lines.front().history, "a conversation opened again starts with its log");
}

void test_spelling() {
    section("spelling");
    spell::WordList wl({"the", "build", "is", "fine", "on", "I", "think", "it's", "dogs"});
    const std::vector<std::string> nicks{"judy", "ChanServ"};
    const auto bad = [&](std::string_view t, int caret = -1) {
        std::vector<std::string> out;
        for (const auto [a, b] : spell::check_line(wl, t, nicks, caret)) out.emplace_back(t.substr(static_cast<std::size_t>(a), static_cast<std::size_t>(b - a)));
        return out;
    };
    check(bad("I think teh build is fine") == std::vector<std::string>{"teh"}, "a misspelled word is found");
    check(bad("judy: the build is fine on #ircpp").empty(), "nicks and channels aren't words");
    check(bad("see https://exmaple.com/pth and foo@bar.baz") == std::vector<std::string>{"see", "and"}, "links and addresses are skipped");
    check(bad("the TLS and CAP in GitHub and mayag2 and some_var") == std::vector<std::string>{"and", "in", "and", "and"},
          "acronyms, camelCase, digits and underscores are skipped");
    check(bad("/join #chanel").empty() && bad("/mode #x +o judy").empty(), "commands with arguments only aren't checked");
    check(bad("/me thnks") == std::vector<std::string>{"thnks"} && bad("/msg judy thnks") == std::vector<std::string>{"thnks"},
          "the text of /me and /msg is");
    check(bad("the buil", 8).empty() && bad("the buil ", 9) == std::vector<std::string>{"buil"}, "the word being typed waits for a space");
    check(bad("it's the dogs' build").empty(), "apostrophes stay in their words");
    check(bad("\x02teh\x02 build") == std::vector<std::string>{"teh"}, "formatting codes split words");
    check(bad("caf\xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x98\x80") == std::vector<std::string>{"caf\xc3\xa9"}, "accents are letters, symbols and emoji aren't");
    check(!wl.suggest("teh", {0, 3}).empty() && wl.suggest("teh", {0, 3})[0] == "the", "suggestions");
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

void test_ircv3() {
    section("ircv3: echo, history, typing, replies, reactions, deletes, read markers");
    Harness h;
    h.line(":irc.test CAP * LS :server-time message-tags batch echo-message draft/chathistory draft/read-marker "
           "draft/message-redaction setname sts=port=6697,duration=60");
    check(h.sent_line("CAP REQ :server-time message-tags batch echo-message draft/chathistory draft/read-marker draft/message-redaction setname")
              || std::ranges::any_of(h.sent, [](const std::string& l) { return l.starts_with("CAP REQ :") && l.contains("echo-message") && l.contains("draft/chathistory"); }),
          "the modern caps are asked for");
    h.line(":irc.test CAP * ACK :server-time message-tags batch echo-message draft/chathistory draft/read-marker draft/message-redaction setname");
    h.line(":irc.test 001 me :Welcome");
    check(std::ranges::any_of(h.sent, [](const std::string& l) { return l.starts_with("CHATHISTORY TARGETS timestamp="); }),
          "connected: which private conversations have something new");
    h.line(":me!~me@h JOIN #ircpp");
    check(h.sent_line("CHATHISTORY LATEST #ircpp * 100"), "joining asks for the latest history");
    const core::Session* ch = h.chan("#ircpp");
    const core::SessionId cid = ch->id;
    h.line(":irc.test BATCH +h1 draft/chathistory #ircpp");
    h.line("@batch=h1;time=2026-10-13T09:00:00.000Z;msgid=m1 :alice!~a@h PRIVMSG #ircpp :yesterday's news");
    h.line("@batch=h1;time=2026-10-13T09:01:00.000Z;msgid=m2 :bob!~b@h PRIVMSG #ircpp :me: did you see?");
    check(h.chan("#ircpp")->history_buf.size() == 2 && h.c.mention_log.empty(), "a history batch is held, and doesn't notify");
    h.line(":irc.test BATCH -h1");
    ch = h.chan("#ircpp");
    check(ch->history_buf.empty() && ch->lines.size() >= 3 && ch->lines[0].msgid == "m1" && ch->lines[0].history,
          "at its end the history goes in before the join, in time order");
    check(ch->edit_rev > 0, "and the view is told the lines changed");
    // echo-message: what you send comes back once, with its id
    const auto before = ch->lines.size();
    h.type(cid, "hello all");
    check(h.chan("#ircpp")->lines.size() == before, "with echo-message nothing is shown until the server echoes it");
    h.line("@msgid=m3 :me!~me@h PRIVMSG #ircpp :hello all");
    check(h.chan("#ircpp")->lines.back().msgid == "m3" && h.chan("#ircpp")->lines.back().nick == "me", "the echo shows it, with its id");
    // replies
    h.c.reply_to_next = "m1";
    h.type(cid, "about that");
    check(h.sent_line("@+draft/reply=m1 PRIVMSG #ircpp :about that"), "a reply carries +draft/reply");
    h.line("@msgid=m4;+draft/reply=m1 :me!~me@h PRIVMSG #ircpp :about that");
    check(h.chan("#ircpp")->lines.back().reply_to == "m1", "and the line knows what it answers");
    // typing
    h.line("@+typing=active :alice!~a@h TAGMSG #ircpp");
    check(h.chan("#ircpp")->typing.size() == 1 && h.chan("#ircpp")->typing[0].first == "alice", "someone typing is shown");
    h.line("@msgid=m5 :alice!~a@h PRIVMSG #ircpp :done typing");
    check(h.chan("#ircpp")->typing.empty(), "their message ends it");
    h.take(h.c.typing(cid, "active"));
    check(h.sent_line("@+typing=active TAGMSG #ircpp"), "and we tell others when we type");
    // reactions
    const std::size_t abs_m1 = h.chan("#ircpp")->first_line;   // m1 is the first line
    h.take(h.c.react(cid, abs_m1, "\U0001F44D"));
    check(h.sent_line("@+draft/react=\U0001F44D;+draft/reply=m1 TAGMSG #ircpp"), "a reaction is a TAGMSG pointing at the message");
    h.line("@+draft/react=\U0001F44D;+draft/reply=m1 :me!~me@h TAGMSG #ircpp");
    h.line("@+draft/react=\U0001F44D;+draft/reply=m1 :bob!~b@h TAGMSG #ircpp");
    const core::Line& m1 = h.chan("#ircpp")->lines[0];
    check(m1.reactions.size() == 1 && m1.reactions[0].nicks.size() == 2, "reactions gather on the message");
    // deletes
    h.line(":alice!~a@h REDACT #ircpp m1");
    check(h.chan("#ircpp")->lines[0].redacted && h.chan("#ircpp")->lines[0].reactions.empty(), "REDACT deletes it");
    // read markers
    h.line(":irc.test MARKREAD #ircpp timestamp=2030-01-01T00:00:00.000Z");
    check(h.chan("#ircpp")->read_at.has_value(), "MARKREAD from another client is kept");
    // standard replies
    h.line(":irc.test FAIL JOIN CHANNEL_FULL #full :That channel is full");
    check(h.last(h.chan("#ircpp")).contains("JOIN: That channel is full"), "FAIL is shown, plainly");
    // older history
    h.take(h.c.load_older(cid));
    check(std::ranges::any_of(h.sent, [](const std::string& l) { return l.starts_with("CHATHISTORY BEFORE #ircpp msgid="); }),
          "scrolling to the top asks for older messages");
}

void test_sts() {
    section("sts");
    core::Client c;
    const auto id = c.add_network({.name = "Plain", .host = "irc.test", .port = 6667, .tls = false, .nick = "me"});
    (void)c.connect(id, core::Clock::now());
    (void)c.on_open(id, core::Clock::now());
    const auto fx = c.on_line(id, ":irc.test CAP * LS :sts=port=6697,duration=300 server-time", core::Clock::now());
    const bool reconnects = std::ranges::any_of(fx, [](const core::Effect& e) {
        const auto* x = std::get_if<core::fx::Connect>(&e);
        return x != nullptr && x->tls && x->port == 6697;
    });
    check(reconnects && c.server(id)->cfg.tls, "STS on a plain connection: back on TLS, on its port");

    // a dropped connection comes back by itself, later each time; one you closed doesn't
    const core::Time t0 = core::Clock::now();
    (void)c.on_close(id, "connection reset", t0);
    const auto& srv = *c.server(id);
    check(srv.retry_at.has_value() && *srv.retry_at > t0, "a drop schedules a reconnect");
    check(c.tick(t0).empty() || std::ranges::none_of(c.tick(t0), [](const core::Effect& e) { return std::holds_alternative<core::fx::Connect>(e); }),
          "not before its time");
    const auto again = c.tick(*srv.retry_at + std::chrono::seconds{1});
    check(std::ranges::any_of(again, [](const core::Effect& e) { return std::holds_alternative<core::fx::Connect>(e); }), "then it reconnects");
    (void)c.on_close(id, "connection reset", t0);
    const auto second = *c.server(id)->retry_at - t0;
    check(second > std::chrono::seconds{2}, "and waits longer the next time");
    (void)c.connect(id, t0);
    (void)c.disconnect(id, "bye", t0);
    check(!c.server(id)->retry_at.has_value(), "/disconnect means stay disconnected");
}

}  // namespace

namespace {
void test_threads() {
    section("threads");
    const irc::CaseMap cm{};
    const std::vector<std::string> here{"alice", "Bob", "carol"};
    check(core::addressed_to("alice: try /reconnect", here, "bob", cm) == "alice", "\"alice: ...\" is to alice");
    check(core::addressed_to("bob, yes", here, "alice", cm) == "Bob", "\"bob, ...\" is to Bob, spelled as he is");
    check(core::addressed_to("@carol look", here, "alice", cm) == "carol", "\"@carol ...\" too");
    check(core::addressed_to("alice:", here, "bob", cm) == "alice", "a bare \"alice:\" too");
    check(!core::addressed_to("note: it works", here, "bob", cm), "a word that isn't someone here isn't an address");
    check(!core::addressed_to("https://x.org", here, "bob", cm), "a link isn't");
    check(!core::addressed_to("alice:bob", here, "bob", cm), "nor \"alice:bob\"");
    check(!core::addressed_to("alice said hi", here, "bob", cm), "a name in the middle of a sentence isn't");
    check(!core::addressed_to("bob: me again", here, "bob", cm), "nor your own name");

    core::Session s;
    const auto say = [&](std::string nick, std::string text) {
        core::Line l;
        l.ev = core::Ev::chan_message;
        l.nick = std::move(nick);
        l.text = l.nick + "\t" + text;
        s.lines.push_back(std::move(l));
    };
    say("alice", "how do I set a bouncer up?");   // 0
    say("dave", "anyone tried the new build?");   // 1
    say("bob", "alice: Stay Online does it");     // 2
    say("alice", "bob: thanks");                   // 3
    check(core::answered_line(s, 2, "alice", cm) == 0u, "bob's answer answers alice's question");
    check(!core::right_after(s, 0, 2), "with dave's line between them");
    check(core::answered_line(s, 3, "bob", cm) == 2u && core::right_after(s, 2, 3), "alice's thanks is right under bob's line");
    check(!core::answered_line(s, 3, "carol", cm), "carol said nothing to answer");
}
}  // namespace

int main() {
    test_threads();
    test_messages();
    test_protocol_bits();
    test_registration();
    test_channels();
    test_spelling();
    test_quiet_meta();
    test_automation();
    test_messages_and_input();
    test_settings();
    test_windows_data();
    test_ircv3();
    test_sts();
    std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
