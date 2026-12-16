#pragma once
// ircpp/irc/numeric.hpp — the numeric replies the client acts on, by name
//
//   if (m.numeric() == +Reply::welcome) ...
//   switch (reply_of(m)) { case Reply::namreply: ... }

#include "message.hpp"

#include <cstdint>
#include <optional>

namespace ircpp::irc {

enum class Reply : std::uint16_t {
    welcome = 1, yourhost = 2, created = 3, myinfo = 4, isupport = 5,
    umodeis = 221,
    luserclient = 251, luserop = 252, luserunknown = 253, luserchannels = 254, luserme = 255,
    localusers = 265, globalusers = 266,
    away = 301, userhost = 302, ison = 303, unaway = 305, nowaway = 306,
    whoisuser = 311, whoisserver = 312, whoisoperator = 313, endofwho = 315, whoisidle = 317,
    endofwhois = 318, whoischannels = 319, whoisaccount = 330,
    liststart = 321, list = 322, listend = 323, channelmodeis = 324, creationtime = 329,
    notopic = 331, topic = 332, topicwhotime = 333, inviting = 341,
    whoreply = 352, namreply = 353, endofnames = 366,
    banlist = 367, endofbanlist = 368,
    motd = 372, motdstart = 375, endofmotd = 376, whoishost = 378,
    whospcrpl = 354,
    nosuchnick = 401, nosuchserver = 402, nosuchchannel = 403, cannotsendtochan = 404,
    unknowncommand = 421, nomotd = 422,
    erroneusnickname = 432, nicknameinuse = 433, nickcollision = 436,
    usernotinchannel = 441, notonchannel = 442, notregistered = 451, needmoreparams = 461,
    channelisfull = 471, inviteonlychan = 473, bannedfromchan = 474, badchannelkey = 475,
    chanoprivsneeded = 482,
    loggedin = 900, loggedout = 901, saslsuccess = 903, saslfail = 904, sasltoolong = 905,
    saslaborted = 906, saslalready = 907,
};

/// `+Reply::welcome` == 1: compare against Message::numeric() without a cast
[[nodiscard]] constexpr int operator+(Reply r) noexcept { return static_cast<int>(r); }

[[nodiscard]] inline std::optional<Reply> reply_of(const Message& m) noexcept {
    if (const auto n = m.numeric()) return static_cast<Reply>(*n);
    return std::nullopt;
}

/// 400-599 are errors
[[nodiscard]] constexpr bool is_error(int numeric) noexcept { return numeric >= 400 && numeric < 600; }

}  // namespace ircpp::irc
