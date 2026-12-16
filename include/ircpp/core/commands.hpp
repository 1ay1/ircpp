#pragma once
// ircpp/core/commands.hpp — the commands the input box understands
//
// One table: Client::input() implements them, the "/" popup lists them, Tab
// completes them, /help prints them.

#include <array>
#include <string_view>

namespace ircpp::core {

struct CommandInfo {
    std::string_view name;    ///< without the slash
    std::string_view args;    ///< usage after the name
    std::string_view about;
    std::string_view group;   ///< the popup's heading
};

inline constexpr std::array commands{
    CommandInfo{"join", "<channel> [key]", "Join a channel", "Channels"},
    CommandInfo{"part", "[channel] [reason]", "Leave a channel", "Channels"},
    CommandInfo{"topic", "[channel] [new topic]", "Show or change the topic", "Channels"},
    CommandInfo{"names", "[channel]", "List who is in a channel", "Channels"},
    CommandInfo{"invite", "<nick> [channel]", "Invite someone to a channel", "Channels"},
    CommandInfo{"list", "[filter]", "List the network's channels", "Channels"},
    CommandInfo{"msg", "<nick|channel> <text>", "Send a private message", "Talking"},
    CommandInfo{"query", "<nick> [text]", "Open a private conversation", "Talking"},
    CommandInfo{"me", "<action>", "Describe what you are doing", "Talking"},
    CommandInfo{"notice", "<target> <text>", "Send a notice", "Talking"},
    CommandInfo{"say", "<text>", "Send text as is, even if it starts with /", "Talking"},
    CommandInfo{"ctcp", "<nick> <request> [args]", "Send a CTCP request", "Talking"},
    CommandInfo{"shrug", "[text]", "Send text with ¯\\_(ツ)_/¯", "Talking"},
    CommandInfo{"tableflip", "[text]", "Send text with (╯°□°)╯︵ ┻━┻", "Talking"},
    CommandInfo{"unflip", "[text]", "Put the table back", "Talking"},
    CommandInfo{"lenny", "[text]", "Send text with ( ͡° ͜ʖ ͡°)", "Talking"},
    CommandInfo{"slap", "<nick>", "The trout", "Talking"},
    CommandInfo{"nick", "<new nick>", "Change your nick", "You"},
    CommandInfo{"away", "[reason]", "Mark yourself away", "You"},
    CommandInfo{"back", "", "Mark yourself back", "You"},
    CommandInfo{"whois", "<nick>", "Show what the server knows about someone", "You"},
    CommandInfo{"setname", "<real name>", "Change your real name without reconnecting", "You"},
    CommandInfo{"ignore", "[mask] [CHAN PRIV NOTI CTCP DCC INVI ALL UNIGNORE]", "Ignore someone, or list who is ignored", "People"},
    CommandInfo{"unignore", "<mask>", "Stop ignoring someone", "People"},
    CommandInfo{"notify", "[nick]", "Add or remove a friend, or list them", "People"},
    CommandInfo{"seen", "<nick>", "When someone was last seen, and doing what", "People"},
    CommandInfo{"op", "<nick> [nick ...]", "Give channel operator status", "Operators"},
    CommandInfo{"deop", "<nick> [nick ...]", "Take channel operator status", "Operators"},
    CommandInfo{"voice", "<nick> [nick ...]", "Give voice", "Operators"},
    CommandInfo{"devoice", "<nick> [nick ...]", "Take voice", "Operators"},
    CommandInfo{"kick", "<nick> [reason]", "Remove someone from the channel", "Operators"},
    CommandInfo{"ban", "<nick|mask>", "Ban a nick or a mask", "Operators"},
    CommandInfo{"mode", "<target> <modes> [args]", "Set modes", "Operators"},
    CommandInfo{"server", "<host> [port] [-tls|-notls]", "Connect this tab to a server", "Connection"},
    CommandInfo{"reconnect", "", "Connect again", "Connection"},
    CommandInfo{"quit", "[reason]", "Disconnect from this network", "Connection"},
    CommandInfo{"quote", "<raw line>", "Send a raw line to the server", "Connection"},
    CommandInfo{"close", "", "Close this tab", "This window"},
    CommandInfo{"clear", "", "Clear this tab's text", "This window"},
    CommandInfo{"echo", "<text>", "Print text here, sending nothing", "This window"},
    CommandInfo{"help", "", "List the commands", "This window"},
};

}  // namespace ircpp::core
