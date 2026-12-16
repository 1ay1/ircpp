#pragma once
// ircpp/dialog.hpp — dialogs and the generic prompts
//
//   dialog            content box: spacing 2, margin 2; the action row: 6px
//                     apart, 6px margin, aligned to the end, every button at
//                     least 85px; Help first, at the far left
//   message dialog    no title, the text centred and wrapped (60 chars),
//                     margins 30/30/6/30; buttons share the bottom row equally
//                     (homogeneous, 2px apart). On macOS: right-aligned, 14px
//                     margins, 8px apart, label margins 18
//   confirm           _Cancel (the default) and a destructive action
//   fe_get_str/int    "label [entry]" in a homogeneous row; Cancel, OK

#include "controls.hpp"

#include <string>
#include <vector>

namespace ircpp::ui {

/// A dialog: its body and the action row. Buttons: id_of(id, response index).
struct DialogButton {
    std::string label;
    bool is_default = false;
    bool destructive = false;
    bool sensitive = true;
};

[[nodiscard]] inline Node dialog_shell(const Ui& u, std::string_view id, Node body,
                                       const std::vector<DialogButton>& buttons) {
    std::vector<Node> btns;
    for (std::size_t i = 0; i < buttons.size(); ++i)
        btns.push_back(button(u, id, buttons[i].label, {.is_default = buttons[i].is_default, .destructive = buttons[i].destructive,
                                                        .sensitive = buttons[i].sensitive, .min_width = 85}, i));
    return (v(node(std::move(body)) | margin(2) | grow(), node(dialog_buttons(std::move(btns))))
            | fill_both() | bg(u.L.ui.bg)).build();
}

struct MessageOpts {
    bool mac = false;
};

/// A message dialog: the text, then the buttons.
[[nodiscard]] inline Node message_dialog(const Ui& u, std::string_view id, std::string_view text_,
                                         const std::vector<DialogButton>& buttons, MessageOpts o = {}) {
    Node msg = (h(text_owned(std::string{text_}) | font(u.L.ui_size) | fg(u.L.ui.fg) | wrap_text | text_center
                  | max_size(u.L.ui_size * 0.55f * 60, 10000))
                | center | fill_width()).build();
    std::vector<Node> btns;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        Node b = button(u, id, buttons[i].label, {.is_default = buttons[i].is_default, .destructive = buttons[i].destructive,
                                                  .min_width = o.mac ? 85.0f : 0.0f, .min_height = 20}, i);
        if (!o.mac) { b.style().layout.grow = 1; b.style().layout.shrink = 1; }
        btns.push_back(std::move(b));
    }
    if (o.mac)
        return (v(node(std::move(msg)) | margin(18, 30, 18, 30), h(spacer(), h_list(std::move(btns), 8)) | pad(0, 14, 14, 14))
                | bg(u.L.ui.bg) | fill_both()).build();
    return (v(node(std::move(msg)) | margin(6, 30, 30, 30), h_list(std::move(btns), 2) | pad(0, 2, 2, 2) | fill_width())
            | bg(u.L.ui.bg) | fill_both()).build();
}

/// A one-line prompt: a label and an entry side by side, then Cancel / OK.
[[nodiscard]] inline Node get_str_dialog(const Ui& u, std::string_view id, std::string_view prompt,
                                         std::string_view value, EntryOpts o = {.focused = true}) {
    Node body = (h(label(u, prompt) | grow(), node(entry(u, id, value, o, 100)) | grow())
                 | gap(6) | align(Align::center) | pad(6) | fill_width()).build();
    return dialog_shell(u, id, std::move(body), {{"_Cancel"}, {"_OK", true}});
}

}  // namespace ircpp::ui
