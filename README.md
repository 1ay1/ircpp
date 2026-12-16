<p align="center"><img src="assets/ircpp.svg" width="96" alt="ircpp logo"></p>

# ircpp

An IRC client in C++26, drawn on the GPU by [mayag](https://github.com/1ay1/mayag).

It looks and works like the classic GTK clients: a network and channel tree on
the left, the chat box with a timestamp column and right-aligned nicks, the user
list with mode icons on the right, a menu bar, a topic bar, an input box with the
nick button, the Network List on startup. Underneath it is new code, organised in
layers that only see the layers below them.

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

Settings, networks and edited text event formats are saved in
`~/.config/ircpp/ircpp.conf` (or `$XDG_CONFIG_HOME/ircpp`), a plain text file.

### What works

- TLS (certificate and host name checked) or plain text, non-blocking connect, a
  flood-control queue (8 lines at once, then one a second), lag probes and ping timeouts
- registration with IRCv3 capabilities: `multi-prefix`, `away-notify`,
  `account-notify`, `extended-join`, `server-time`, `chghost`, `message-tags`,
  `userhost-in-names`, `invite-notify`, `cap-notify`; SASL PLAIN; a taken nick
  falls back to the second choice, then adds `_`
- channels, queries, the server tab; joins, parts, quits, kicks, nick changes,
  topics, modes (prefixes kept ranked), away status, WHO, WHOIS, CTCP ACTION,
  VERSION, PING, TIME, CLIENTINFO; highlights on your nick as a word
- 34 `/commands` (`/help` lists them; anything else goes to the server as typed),
  a `/` popup that lists them with their usage while you type
- unread counts and activity colours in the tree, the marker line where you left
  off, day separators, line selection and copy
- the input box: history (Up/Down), Tab completion of nicks, channels and
  commands, word moves and deletes, selection, cut/copy/paste (a multi-line paste
  is sent line by line)
- right-click menus on nicks, tabs and the chat; the menu bar by mouse or keyboard
  (F10, arrows, Enter)
- Ctrl+PgUp/PgDn or Alt+Left/Right switch tabs, Alt+1..9 jumps, Ctrl+W closes,
  Ctrl+L clears, Ctrl+S opens the Network List, Ctrl+Q quits
- the Network List and Edit Network: your nicks, the networks (add, rename,
  remove, sort, favourites, filter), each network's server, TLS, autojoin
  channels with keys, connect commands, identity and password, auto-connect
- every menu does something. The windows they open are live:
  - **Channel List** (LIST, filtered by name, topic and user count, sortable,
    double-click joins, Save List)
  - **Ban List** (bans, exceptions, invites, quiets; Remove, Crop, Clear and Refresh
    send the MODE lines, batched to the server's MODES)
  - **Ignore list** and `/ignore` `/unignore` (masks, per kind toggles, counts of
    what was dropped)
  - **Friends List** and `/notify` (MONITOR where the server has it, ISON otherwise)
  - **Mentions**, the **URL Grabber** (double-click opens, Copy, Save As), the
    **Raw Log** (every line in and out, per network, Save As)
  - **Jump To** (Ctrl+J, fuzzy), **Search Text** (Ctrl+F, Ctrl+G / Ctrl+Shift+G),
    the **Character Chart** (a click types it), Reset/Move to Marker Line, Save Text
  - **Preferences**: toggles, choices, numbers and text, applied as you change
    them and saved. Colours, timestamps, the user list, the tree, hiding joins
    and parts, extra highlight words, scrollback, the URL grabber, notifications
  - **Text Events** (double-click a format to edit it, Test All previews every one)
  - the Settings lists: **User Commands** (`/j #chan`, with `%2`, `&2`, `%c`, `%n` ...),
    **Auto Replace**, **User List Buttons**, the **Usermenu**, CTCP replies, URL
    handlers, dialog buttons; Add, Delete, edit in place, Save
  - Fullscreen (F11), About

Not done yet: DCC (the file transfer and direct chat windows open empty),
plugins, sounds, more than one server per network, logging to disk.

The gallery (`build/ircpp-gallery`) draws every window the kit has with sample
data, including the bouncer wizard.

## Code

```
include/ircpp/
  irc/        message.hpp (IRCv3 tags, parse -> std::expected), casemap.hpp, isupport.hpp,
              numeric.hpp, ctcp.hpp, format.hpp (mIRC codes -> styled runs)
  core/       model.hpp (servers, sessions, members, lines; strong ids), client.hpp,
              text_events.hpp, commands.hpp, settings.hpp
  net/        link.hpp
  ui/         the widgets (see the gallery), input_edit.hpp, menu_nav.hpp
              skin.hpp (themes), paint.hpp (the engines that draw them)
src/          core/client.cpp, core/settings.cpp, net/link.cpp
app/          main.cpp (the program), model.hpp (Model and Msg), view_sync.hpp (client -> view),
              network_windows.hpp, networks.hpp, demo_network.hpp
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

The default look is GTK2's Clearlooks: bevelled buttons, white check boxes with a
dark tick, boxed notebook tabs, the tinted scrollbar with stepper arrows, etched
separators, yellow tooltips. View → Theme switches it (and its dark scheme) at
run time; `--theme ID` picks one from the command line (`--themes` lists the
IDs); it's saved with the other settings.

There are 23 of them, all with a light and a dark mode except the two that
are dark by nature (Synthwave '84, Phosphor):

- GTK2 colour schemes on the Clearlooks engine: Clearlooks, Clearlooks Olive,
  Human, Ambiance, Bluecurve, Raleigh.
- Adwaita, the flatter GTK3 look.
- Editor colour schemes, which also bring their own chat colours: Solarized,
  Gruvbox, Catppuccin, Tokyo Night, Nord, Dracula, One, Rosé Pine, Everforest,
  Kanagawa, GitHub, Ayu, Tomorrow, Monokai, Synthwave '84, Phosphor (green
  screen).

A theme is split the way GTK2 split it. An *engine* is code that draws the
controls (`ui/paint.hpp`: one arm per engine in each paint function); a *skin*
is data (`ui/skin.hpp`): an engine, a light and a dark colour scheme, and a few
metrics. A new colour scheme on an existing engine is one entry in `skins()`;
every grey an engine uses is `shade(bg, k)`, so eight colours make a theme.
An editor-style theme is a `Scheme` per mode, fourteen colours (backgrounds,
text, eight hues, the accent); `chrome_of` and `palette_of` derive the window
colours and the 42-colour chat palette from it.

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
