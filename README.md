# ircpp

An IRC client in C++, drawn with [mayag](https://github.com/1ay1/mayag).

It has the classic IRC client look: a channel tree, a chat box with a nick column and timestamps, and a user list with mode icons. Everything is drawn on the GPU by mayag.

## Status

So far this is the widget kit, `include/ircpp/`. There's no IRC protocol code yet. The kit has:

| Header | What |
|--------|------|
| `palette.hpp` | the 42-colour palette (mIRC 0-15, local 16-31, text/selection/marker/tab states), light and dark |
| `look.hpp` | window chrome colours, look-affecting prefs, the mayag `Theme` derived from them |
| `ircfmt.hpp` | mIRC codes (^B ^C ^D ^O ^V ^] ^^ ^_ ^H) to styled runs |
| `controls.hpp` | button, entry, check, radio, spin, combo, frame, notebook tabs, scrollbar, meter |
| `icons.hpp` | user-mode balls, tree icons, chevrons, all vector |
| `menu.hpp` | menu bar, popover menus, the main menu and nick menu |
| `chanview.hpp` | channel tree and tab strip, activity colours, unread counts |
| `xtext.hpp` | the chat box: stamp column, right-aligned nicks, separator, marker line, wrapping, jump-to-latest |
| `userlist.hpp` | user count, user list, lag/throttle meters, user list buttons |
| `inputbar.hpp` | topic bar + mode buttons, nick button + input box, search bar, reply bar |
| `cmdpopup.hpp` | the `/` command list over the input box |
| `listview.hpp` | multi-column list with sortable headers |
| `dialog.hpp` | dialog shell, message / confirm dialogs, one-line prompt |
| `windows.hpp` | Network List, Edit Network, Preferences (every page), Channel List, Ban List, File Transfers, utility lists, About |
| `main_window.hpp` | the whole main window in every layout (tree / tabs, panes left / right / top / bottom) |

Widgets follow mayag's rules: a widget draws the state it's given and names the nodes you can act on (`id_of(id, i)`). Hover, press and focus come from the frame. What a click means is decided in your `update()`.

## Building

mayag needs a C++26 compiler. Recent upstream clang works; on macOS that's `brew install llvm`.

```sh
git clone --recursive https://github.com/1ay1/ircpp
cd ircpp
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm/bin/clang++
cmake --build build
```

## The gallery

```sh
build/ircpp-gallery                                  # a live window
build/ircpp-gallery --list                           # the scenes
build/ircpp-gallery --png main.png --scene main      # one screenshot (--dark, --dpi, --size W H)
sh tools/shots.sh /tmp/ircpp                         # every scene, light and dark
build/ircpp-gallery --headless                       # scripted self-check
```

## License

MIT, see [LICENSE](LICENSE). mayag is a separate project under its own license.
