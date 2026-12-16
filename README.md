<p align="center"><img src="assets/ircpp.svg" width="96" alt="ircpp logo"></p>

# ircpp

An IRC client in C++26, drawn on the GPU by [mayag](https://github.com/1ay1/mayag).

A modern, simple IRC client: your networks and channels in a sidebar with
unread badges, the chat with a timestamp column and right-aligned nicks, the
people in the channel on the right, a roomy input box that suggests commands as
you type `/`. One Settings window with the few things worth changing, 36 themes
(glowing glass ones among them),
light and dark. Underneath it is new code, organised in layers that only see the
layers below them.

```
ircpp::irc    the protocol            headers only, no dependencies
ircpp::core   the client              a state machine: no sockets, no clock, no UI
ircpp::net    the connection          POSIX sockets, TLS through OpenSSL, flood control
ircpp::ui     the widget kit          mayag
app/          the program             an Elm loop that wires the four together
```

## Running it

```sh
build/ircpp                                    # the Network List, then whatever you connect to
build/ircpp --connect irc.libera.chat --join '#ircpp' --nick me
build/ircpp --connect irc.example.net:6667 --plain
build/ircpp --demo                             # a scripted network; nothing is sent anywhere
build/ircpp --probe irc.libera.chat            # connect, register, print the MOTD, quit (no window)
```

Settings and networks are saved in
`~/.config/ircpp/ircpp.conf` (or `$XDG_CONFIG_HOME/ircpp`), a plain text file.

### What works

- the connection: TLS 1.2+ (certificate and host name checked, SNI; a
  self-signed certificate can be trusted per network) or plain text;
  Happy Eyeballs (IPv6 and IPv4 raced, a new attempt every 250 ms, so a dead
  route doesn't stall the connect); TCP keepalive and no-delay; a flood-control
  queue (8 lines at once, then one a second, lines sent as soon as the budget
  allows); lag probes and ping timeouts; a dropped connection reconnects by
  itself with exponential backoff and jitter (2 s, 4 s … up to 5 minutes;
  `/disconnect` stops it, `/reconnect` goes now) and rejoins its channels
- `ircpp --probe host` and `ircpp --probe-bouncer host[:port] user password
  [network]` check a server or a bouncer from the command line (the latter is
  exactly what Stay Online does, then the login of the network's entry)
- registration with IRCv3 capabilities: `multi-prefix`, `away-notify`,
  `account-notify`, `extended-join`, `server-time`, `chghost`, `message-tags`,
  `userhost-in-names`, `invite-notify`, `cap-notify`, `batch`, `echo-message`,
  `account-tag`, `setname`, `chathistory` (and `draft/`), `draft/read-marker`,
  `draft/message-redaction`, `draft/channel-rename`, `extended-monitor`; SASL
  PLAIN; STS (a plain connection to a server that asks for TLS reconnects
  securely); a taken nick falls back to the second choice, then adds `_`
- **conversations, the way IRC has them**: no server support needed.
  - a line that opens with someone's name (`alice: …`, `alice, …`,
    `@alice …`) is an answer to them: the name is drawn in their colour, and
    when what they said isn't right above it, a quote of it sits over the
    answer, as with IRCv3 replies (a click scrolls there). Their last line
    within 300 is the one quoted, and someone who just left still counts.
  - **follow a conversation**: click a name over its messages (or
    right-click → Follow Conversation). What that person says, what's said
    to them, and their partners' answers stay; the rest of the channel dims,
    or with Settings → Chat → Following a conversation, hides. A bar over
    the chat says whose and how many messages, with × to stop (or Esc). A
    click on the same name, or switching channels, stops too.
  - right-click → Mention puts `alice: ` at the start of the input box.
  - lines that mention you get the accent's tint and an edge down the left.
- modern IRC, with the UX for it (the reply quotes, reactions and badges are
  drawn by the modern chat layout):
  - **history**: joining fetches what was said while you were away
    (`CHATHISTORY AFTER` the last line you have, else the latest 100), merged
    in time order without duplicates and without notifying you twice;
    scrolling to the top loads older messages ("Loading earlier messages…");
    on connecting, private conversations with something new open themselves
    (`CHATHISTORY TARGETS`)
  - **replies**: right-click a message → Reply; the bar over the input says
    what you answer (Esc or × cancels); the message goes out with
    `+draft/reply`, and replies show a quote of the message they answer (a
    click on it scrolls there)
  - **reactions**: right-click → React (👍 ❤️ 😂 🎉 😮 👀 ✅); chips with counts
    under the message, yours highlighted; a click on a chip adds or takes back
    yours (`TAGMSG` with `+draft/react` / `+draft/unreact`)
  - **typing**: "alice is typing…" under the input; yours is sent while you
    type (`+typing`, at most every 3 s; a setting turns it off)
  - **deletes**: right-click your message → Delete Message (`REDACT`);
    deleted messages show as such, wherever the delete came from
  - **read markers**: reading a channel tells your other clients
    (`MARKREAD`), and reading it elsewhere clears it here
  - **echo-message**: what you send is shown as the server delivered it, with
    its id, once
  - bots get a "bot" badge, standard replies (`FAIL`/`WARN`/`NOTE`) read as
    plain sentences, `/setname` changes your real name without reconnecting,
    a renamed channel's tab follows it
- channels, queries, the server tab; joins, parts, quits, kicks, nick changes,
  topics, modes (prefixes kept ranked), away status, WHO, WHOIS, CTCP ACTION,
  VERSION, PING, TIME, CLIENTINFO; highlights on your nick as a word
- 41 `/commands` (`/help` lists them; anything else goes to the server as typed),
  a `/` popup that lists them with their usage while you type
- unread counts and activity colours in the tree, the marker line where you left
  off, day separators, line selection and copy
- the input box: history (Up/Down), Tab completion of nicks (whoever talked
  last first; "alice: ", "alice, " or "alice " as you like), channels,
  commands (yours too) and `:shortcodes:`, word moves and deletes, selection,
  cut/copy/paste (a long multi-line paste asks first: send each line, keep it
  as one line, or cancel)
- right-click menus on nicks, tabs and the chat; the menu bar by mouse or keyboard
  (F10, arrows, Enter); a menu taller than the window scrolls (arrows, wheel, keys)
- Ctrl+PgUp/PgDn or Alt+Left/Right switch tabs, Alt+1..9 jumps, Ctrl+W closes,
  Ctrl+L clears, Ctrl+S opens Networks, Ctrl+, opens Settings, Ctrl+Q quits
- the Network List and Edit Network: your nicks, the networks (add, rename,
  remove, sort, favourites, filter), each network's server, TLS, autojoin
  channels with keys, connect commands, identity and password, auto-connect
- the chat in two layouts (Settings → Chat → Message layout, or View → Classic
  Chat Layout): **Modern** is a stream: each sender's messages hang off a thin
  rail in their colour under their nick (with op/voice/bot badges and the
  time beside it; a pause of five minutes starts a new group), joins, parts,
  nick and mode changes fold into one quiet line ("→ ivan joined · ← erin
  left · oscar joined and left · frank is now frankie") that opens with a
  click and never lights up a tab (Settings → Chat → Joins, parts and modes:
  Fold, Show, Hide, or Smart: only for people who talked lately), other events are quiet lines
  with a mark on the rail, days a centred label, the marker a NEW line; no
  avatars. **Classic** keeps the IRC columns
- **Settings** (Ctrl+,): seven pages of cards (Appearance, Chat, Typing,
  Notifications, Automation, Logging, Your Commands) with switches, dropdowns,
  steppers and buttons, applied as you change
  them: the theme (previewed live as you move through the list; Esc puts it
  back) and dark mode, the chat font (every installed monospace family) and
  its size, timestamps, nick colours, the sidebar or tabs and which side
  they're on (left, right, or as a tab strip across the top or bottom; the
  wheel scrolls a long strip), the user list (left or right) and
  topic bar, the message layout, how long a pause starts a new group, joins,
  parts and modes (fold, show, hide), the marker line, command suggestions,
  scrollback, link collecting, the cursor (block, bar or underline; blinking
  or not), the input bar (flush or framed, with or without your nick),
  spelling and its language, desktop notifications, extra highlight words,
  and everything below. The self-check flips every one and checks it took
  effect.
- **What people used to write scripts for**, built in, each a setting:
  - **logs**: every channel and query saved as plain text
    (`~/Library/Logs/ircpp/<network>/<#channel>.log` on macOS,
    `~/.local/share/ircpp/logs/...` elsewhere; the folder is a setting), one
    tab-separated line per message; a tab opened again starts with its last
    lines from the log where the server keeps no history; right-click a tab →
    Open Log
  - **auto-away**: away after N minutes away from the *computer* (macOS asks
    the system, so working in another app isn't idle), back as soon as you
    are; optionally answers private messages once each with your away message
  - **smart filter**: joins, parts, quits and nick changes only of people who
    talked in the last N minutes, so netsplits and idlers stay out of the way
  - **filters**: hide messages containing words or a `/regex/`; never
    highlight from some nicks (bots); drop others' colours
  - **per-tab notifications** (right-click a tab → Notify Me): as in
    Settings, about every message, only when mentioned, or never
  - **sounds** for what notifies you (the system's sounds)
  - **nick regain**: connected as `me_` because `me` was taken? It's watched
    (MONITOR, else ISON each minute) and taken back when it frees up
  - **rejoin when kicked** (at once, after 10 s or a minute), **join on
    invite**
  - **CTCP**: your own VERSION reply, your own answers to any request, or no
    answers at all
  - **emoji shortcodes** (`:rocket:` → 🚀, Tab completes them), `/shrug`,
    `/tableflip`, `/unflip`, `/lenny`, `/slap`, `/seen nick` (what they did
    last, and when)
  - **Your Commands**: your own commands, replacements as you type, a menu of
    your own, user list buttons, CTCP answers, each edited in a list
- **Spelling**, with the system's own checker: on macOS NSSpellChecker (the
  system dictionaries; "Add to Dictionary" is shared with every other app),
  with each line's language read by NLLanguageRecognizer (a line in French is
  checked in French; a short or unclear one in your first language); on Linux
  Enchant 2 (Hunspell, Nuspell, Aspell ...), loaded when it's installed, in
  your locale's language. Only real words are asked about: not commands,
  channels, links, addresses, nicks in the channel, ACRONYMS, camelCase,
  words with digits or underscores, nor the word you're still typing.
  Right-click a red word for suggestions, Add to Dictionary or Ignore All.
  `ircpp --spell "some text" [lang]` shows what it flags and suggests.
  On Windows (8 and later) the system's Spell Checking API, the one Edge and
  Office use: a checker for each language you use (display languages and
  keyboard layouts), a word wrong only if all of them say so, its own
  autocorrect pairs (teh → the) first among the suggestions, Add to
  Dictionary into the shared user dictionary. It builds with MinGW but hasn't
  been run on Windows yet, and the rest of ircpp doesn't build there yet (the
  socket layer is POSIX only)
- **Stay Online** (ircpp menu, or Bouncer… in Networks), one window to stay in
  your channels while ircpp is closed:
  - **Your bouncers**: each bouncer you use, how many of its networks are
    connected, Connect/Disconnect and Forget (press twice)
  - **I have a bouncer**: address (`host`, `host:port`, `irc://` for plain
    text), user name and password, *checked as you type* on a connection of
    its own: "That's soju, and the password is right. It's on 2 networks: …",
    or ZNC, a wrong password, nothing answering, no TLS on that port, a plain
    IRC server, an Ergo network, or a certificate it can't check (with "It's
    mine: trust this certificate")
  - **Which networks**: the ones the bouncer is on, popular networks to add
    (soju adds them with `BOUNCER ADDNETWORK` before connecting), or another
    by address. Each gets a Network List entry that logs in as
    `user/network` (SASL on soju, `PASS user/network:password` on ZNC); a
    direct entry for the same network stops connecting at startup, so you're
    not there twice
  - **Keep me online on my network**: checks the network can
    (`draft/persistence`, Ergo), logs in with your account and asks NickServ
    to keep you on
  - **What's a bouncer?**, with links to soju, ZNC and Ergo
- the menus keep to what people use: **Window** has Find (Ctrl+F, Ctrl+G /
  Ctrl+Shift+G), Jump To (Ctrl+J), Mentions, Links and Clear Text; a tab's
  right-click menu has the rest where it belongs: the **Ban List** and "Join on
  Connect" on a channel; the **Channel List**, **Friends**, **Ignored Users**,
  the **Raw Log**, "Connect on Startup", Reconnect and Disconnect on a server
  - **Channel List** (LIST, filtered by name, topic and user count, sortable,
    double-click joins, Save List)
  - **Ban List** (bans, exceptions, invites, quiets; Remove, Crop, Clear and Refresh
    send the MODE lines, batched to the server's MODES)
  - **Ignored Users** and `/ignore` `/unignore`; **Friends** and `/notify`
    (MONITOR where the server has it, ISON otherwise)
  - **Mentions**, **Links** (double-click opens, Copy, Save As), the **Raw Log**
  - **Keyboard Shortcuts**, Fullscreen (F11), **About** (the logo, the link,
    Credits and the License)

The menus keep to what most people use. Your own commands, replacements, CTCP
answers, menu and user list buttons are in Settings → Your Commands; the text
event formats and the character chart are still in the code and the gallery,
but not in the menus. Running a
soju of your own on this computer isn't done yet.

Not done yet: DCC, a plugin API (the usual plugins are built in, above), link
previews, more than one server per network, a Windows build (the spell checker
is ready; the socket layer is POSIX only). Spelling through Enchant on Linux
hasn't been tried on a Linux machine yet.

The gallery (`build/ircpp-gallery`) draws every window the kit has with sample
data, including the bouncer wizard.

## Code

```
include/ircpp/
  irc/        message.hpp (IRCv3 tags, parse -> std::expected), casemap.hpp, isupport.hpp,
              numeric.hpp, ctcp.hpp, format.hpp (mIRC codes -> styled runs)
  core/       model.hpp (servers, sessions, members, lines; strong ids), client.hpp,
              text_events.hpp, commands.hpp, settings.hpp, emoji.hpp (:shortcodes:),
              log.hpp (the log file's lines, written and read back), thread.hpp (who a
              line answers: "alice: …")
  net/        link.hpp
  ui/         the widgets (see the gallery), input_edit.hpp, menu_nav.hpp
              skin.hpp (themes), paint.hpp (the engines that draw them)
src/          core/client.cpp, core/settings.cpp, net/link.cpp
app/          main.cpp (the program), model.hpp (Model and Msg), view_sync.hpp (client -> view),
              network_windows.hpp, networks.hpp, demo_network.hpp, logger.hpp (logs on disk),
              desktop.hpp (browser, notifications, sounds, idle time)
tests/        core_tests.cpp (protocol and client, no window, no socket), tests.cpp (widgets)
examples/     gallery.cpp, demo.hpp
```

`core::Client` never does anything itself: every input (a server line, typed
text, the clock) returns `core::Effects` (send this line, open that socket, bring
this session to the front), and the program carries them out. So the whole client
is testable as plain function calls:

```cpp
core::Client c;
auto id = c.add_network({.name = "Test", .host = "irc.test", .nick = "me"});
c.connect(id, now);
c.on_open(id, now);                              // -> CAP LS 302, NICK me, USER ...
c.on_line(id, ":irc.test 001 me :Welcome", now);
c.on_line(id, ":me!u@h JOIN #ircpp", now);       // -> Focus{#ircpp}
c.input(c.focused(), "/me waves", now);          // -> Send{"PRIVMSG #ircpp :\x01ACTION waves\x01"}
```

## Themes

Every theme has the same layout: compact, square-cornered, the same rows,
menus, controls and chat. Themes change colours only (the window's and the
chat's), so switching never moves anything. The default is **Frost**: cool
blue-greys with an ice-blue accent. Settings → Theme (or View → Theme)
switches it at run time, previewing as you move through the list; `--theme ID`
picks one from the command line (`--themes` lists the IDs); it's saved with the
other settings.

There are 36, all with a light and a dark mode except the ones that are dark by
nature (Synthwave '84, Phosphor and most of the neon set):

- Frost (the default) and Indigo (ircpp's first colours).
- GTK-era colours: Clearlooks, Clearlooks Olive, Human, Ambiance, Bluecurve,
  Raleigh, Adwaita.
- Editor colour schemes, which also bring their own chat colours: Solarized,
  Gruvbox, Catppuccin, Tokyo Night, Nord, Dracula, One, Rosé Pine, Everforest,
  Kanagawa, GitHub, Ayu, Tomorrow, Monokai, Synthwave '84, Phosphor (green
  screen).
- Glass and neon: see-through panes over a colour wash, with selections,
  focus, unread badges and each speaker's rail glowing in their colour. Void
  (black glass, magenta and cyan), Obsidian (solid black for OLED screens),
  Aurora, Neon City, Vaporwave, Ember, Abyss, Toxic, Holo, Sakura and Glass.
  On macOS the window itself turns see-through and the desktop behind it is
  blurred; elsewhere the panes show the theme's wash.

Settings → Appearance has **Glow** (as the theme, off, soft, bright) and
**See-through window** (as the theme, solid, a little, a lot), so any theme
can glow or turn to glass and any neon theme can be calmed down.

A theme is data (`ui/skin.hpp`): a light and a dark colour scheme. A new one is
one entry in `skins()`; an editor-style theme is a `Scheme` per mode, fourteen
colours (backgrounds, text, eight hues, the accent), and `chrome_of` and
`palette_of` derive the window colours and the 42-colour chat palette from it.
`unify()` gives every theme the same layout. The drawing code still has its
older engines (`ui/paint.hpp`: Clearlooks's bevels, Adwaita's flat look), which
no built-in theme uses now.

## Building

mayag needs a C++26 compiler. Recent upstream clang works; on macOS that's
`brew install llvm`. TLS needs OpenSSL (`brew install openssl@3`); without it
ircpp builds and connects in plain text only.

```sh
git clone --recursive https://github.com/1ay1/ircpp
cd ircpp
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
cmake --build build
ctest --test-dir build      # protocol + client checks, widget checks, both programs' self-checks
```

Rebuilds are quick: mayag's headers are precompiled once per program
(`IRCPP_PCH`, on by default), so editing ircpp recompiles only ircpp, and
[ccache](https://ccache.dev) is used automatically when it's installed.

## The gallery

```sh
build/ircpp-gallery                                  # a live window
build/ircpp-gallery --list                           # the scenes
build/ircpp-gallery --png main.png --scene main      # one screenshot (--dark, --theme, --dpi, --size W H)
sh tools/shots.sh /tmp/ircpp                         # every scene, light and dark
python3 tools/sheet.py /tmp/ircpp /tmp/sheets all    # contact sheets of them (needs Pillow)
build/ircpp-gallery --headless                       # scripted self-check
build/ircpp --demo --png client.png                  # the real client, on the scripted network
```

## License

MIT, see [LICENSE](LICENSE). The code, the default text event formats, the
command list and the editor presets are ircpp's own. mayag is a separate project
under its own license.
