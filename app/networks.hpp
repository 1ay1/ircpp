#pragma once
// app/networks.hpp — the networks the Network List starts with
//
// Public networks that take TLS on 6697. Hostnames are facts, not settings:
// the user edits copies of these.

#include <ircpp/core/model.hpp>

#include <vector>

namespace ircpp::app {

[[nodiscard]] inline std::vector<core::NetworkConfig> builtin_networks() {
    const auto net = [](const char* name, const char* host, std::uint16_t port = 6697, bool tls = true) {
        core::NetworkConfig c;
        c.name = name;
        c.host = host;
        c.port = port;
        c.tls = tls;
        return c;
    };
    std::vector<core::NetworkConfig> v{
        net("2600net", "irc.2600.net"),
        net("DALnet", "irc.dal.net"),
        net("EFnet", "irc.efnet.org"),
        net("Ergo", "irc.ergo.chat"),
        net("GIMPNet", "irc.gimp.org"),
        net("hackint", "irc.hackint.org"),
        net("IRCnet", "open.ircnet.net", 6667, false),
        net("Libera.Chat", "irc.libera.chat"),
        net("OFTC", "irc.oftc.net"),
        net("QuakeNet", "irc.quakenet.org", 6667, false),
        net("Rizon", "irc.rizon.net"),
        net("Snoonet", "irc.snoonet.org"),
        net("tilde.chat", "irc.tilde.chat"),
        net("Undernet", "irc.undernet.org", 6667, false),
    };
    for (auto& c : v)
        if (c.name == "Libera.Chat") c.favourite = true;
    return v;
}

}  // namespace ircpp::app
