#pragma once
// app/demo_network.hpp — a pretend network, for screenshots and self-tests
//
// `ircpp --demo` plays this script into a real core::Client, exactly as a
// socket would deliver it, so everything on screen comes out of the same
// code a live connection runs through. Nothing is sent anywhere.

#include <ircpp/core/client.hpp>

#include <chrono>
#include <string_view>
#include <variant>

namespace ircpp::app {

inline core::ServerId play_demo(core::Client& c, core::Time now) {
    using namespace std::chrono_literals;
    const core::ServerId id = c.add_network({.name = "Libera.Chat", .host = "irc.libera.chat", .nick = "ircpp"});
    (void)c.connect(id, now - 20min);
    (void)c.on_open(id, now - 20min);
    core::Time t = now - 19min;
    const auto feed = [&](std::string_view line, std::chrono::seconds later = 7s) {
        t += later;
        for (const core::Effect& e : c.on_line(id, line, t))
            if (const auto* f = std::get_if<core::fx::Focus>(&e)) c.focus(f->session);
    };
    feed(":zinc.libera.chat CAP * LS :multi-prefix away-notify server-time message-tags");
    feed(":zinc.libera.chat CAP * ACK :multi-prefix away-notify server-time message-tags", 0s);
    feed(":zinc.libera.chat 001 ircpp :Welcome to the Libera.Chat Internet Relay Chat Network ircpp", 1s);
    feed(":zinc.libera.chat 005 ircpp CHANTYPES=# PREFIX=(ov)@+ NETWORK=Libera.Chat CASEMAPPING=rfc1459 :are supported", 0s);
    feed(":zinc.libera.chat 375 ircpp :- zinc.libera.chat Message of the Day -", 0s);
    feed(":zinc.libera.chat 372 ircpp :- Welcome to Libera Chat, the IRC network for", 0s);
    feed(":zinc.libera.chat 372 ircpp :- free & open-source software and peer directed projects.", 0s);
    feed(":zinc.libera.chat 376 ircpp :End of /MOTD command.", 0s);

    feed(":ircpp!~ircpp@user/ircpp JOIN #ircpp", 2s);
    feed(":zinc.libera.chat 332 ircpp #ircpp :ircpp 0.1 | an IRC client in C++26, drawn by mayag | https://github.com/1ay1/ircpp", 0s);
    feed(":zinc.libera.chat 333 ircpp #ircpp ayush!~ayush@user/ayush 1791000000", 0s);
    feed(":zinc.libera.chat 353 ircpp = #ircpp :ircpp @ayush @ChanServ +alice +bob carol dave erin frank grace heidi ivan judy mallory", 0s);
    feed(":zinc.libera.chat 366 ircpp #ircpp :End of /NAMES list.", 0s);
    feed("@msgid=d1 :alice!~alice@user/alice PRIVMSG #ircpp :morning all");
    feed(":bob!~bob@user/bob PRIVMSG #ircpp :o/ alice");
    feed(":carol!~carol@198.51.100.7 JOIN #ircpp");
    feed("@msgid=d2 :ayush!~ayush@user/ayush PRIVMSG #ircpp :the network layer is in: TCP, TLS, flood control, CAP and SASL");
    feed("@+draft/react=\U0001F389;+draft/reply=d2 :alice!~alice@user/alice TAGMSG #ircpp", 1s);
    feed("@+draft/react=\U0001F389;+draft/reply=d2 :bob!~bob@user/bob TAGMSG #ircpp", 1s);
    feed("@+draft/react=\U0001F44D;+draft/reply=d2 :ircpp!~ircpp@user/ircpp TAGMSG #ircpp", 1s);
    feed(":alice!~alice@user/alice PRIVMSG #ircpp :\x01" "ACTION tries it on Libera\x01");
    feed("@msgid=d3 :dave!~dave@user/dave PRIVMSG #ircpp :does it do \x02" "bold\x02" ", \x1d" "italics\x1d" " and \x03" "04c\x03" "07o\x03" "08l\x03" "09o\x03" "12r\x03" "13s\x0f" "?");
    feed("@msgid=d4;+draft/reply=d3 :ayush!~ayush@user/ayush PRIVMSG #ircpp :it does, and replies and reactions too");
    feed("@bot :ChanServ!ChanServ@services.libera.chat PRIVMSG #ircpp :Reminder: be nice, and paste long code on a pastebin");
    feed(":oscar!~oscar@user/oscar JOIN #ircpp");
    feed(":erin!~erin@user/erin PART #ircpp :see you");
    feed(":frank!~frank@user/frank NICK frankie");
    feed(":ivan!~ivan@user/ivan JOIN #ircpp");
    feed(":oscar!~oscar@user/oscar QUIT :Client closed connection");
    feed(":ChanServ!ChanServ@services.libera.chat MODE #ircpp +v carol");
    feed(":grace!~grace@user/grace PRIVMSG #ircpp :the user list sorts by rank, then name - nice");
    // two conversations through each other, IRC style: "nick: ..."
    feed(":dave!~dave@user/dave PRIVMSG #ircpp :anyone running it through a bouncer?");
    feed(":carol!~carol@198.51.100.7 PRIVMSG #ircpp :grace: and voiced people go right under the ops");
    feed(":bob!~bob@user/bob PRIVMSG #ircpp :dave: soju here, works fine");
    feed(":grace!~grace@user/grace PRIVMSG #ircpp :carol: yep, each with their own dot");
    feed(":dave!~dave@user/dave PRIVMSG #ircpp :bob: does it pick up what I missed?");
    feed(":bob!~bob@user/bob PRIVMSG #ircpp :dave, yes - it asks for chathistory when it joins");
    feed(":heidi!~heidi@user/heidi AWAY :lunch");
    feed(":mallory!~m@203.0.113.9 QUIT :Ping timeout: 240 seconds");

    feed(":ircpp!~ircpp@user/ircpp JOIN #mayag", 3s);
    feed(":zinc.libera.chat 332 ircpp #mayag :mayag - a GPU UI framework in C++26", 0s);
    feed(":zinc.libera.chat 353 ircpp = #mayag :ircpp @ayush bob", 0s);
    feed(":zinc.libera.chat 366 ircpp #mayag :End of /NAMES list.", 0s);
    feed(":bob!~bob@user/bob PRIVMSG #mayag :frame times look great on the new renderer");
    feed(":ayush!~ayush@user/ayush PRIVMSG ircpp :got a minute? want to show you something", 30s);
    feed(":bob!~bob@user/bob PRIVMSG #ircpp :https://github.com/1ay1/ircpp builds clean here", 40s);
    feed(":judy!~judy@user/judy PRIVMSG #ircpp :ircpp: how do I connect to OFTC?");

    // you come back to #ircpp: what arrived meanwhile is under the marker line
    for (const core::Session& s : c.sessions())
        if (s.name == "#ircpp") c.focus(s.id);
    // and someone is typing right now
    (void)c.on_line(id, "@+typing=active :alice!~alice@user/alice TAGMSG #ircpp", now);
    return id;
}

}  // namespace ircpp::app
