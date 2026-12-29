// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#include "clay/shell/platform/linux/gtk/gtk_text_input.h"

#include <algorithm>
#include <utility>

#include "base/include/string/string_utils.h"
#include "clay/shell/platform/linux/gtk/gtk_keyboard_bridge.h"

namespace clay::gtk {

TextInput::TextInput(GtkWidget* widget, KeyboardBridge& keyboard, Update update)
    : widget_(widget),
      keyboard_(keyboard),
      im_(gtk_im_multicontext_new()),
      update_(std::move(update)) {
  gtk_im_context_set_client_widget(im_, widget_);
  g_signal_connect(
      im_, "commit",
      G_CALLBACK(+[](GtkIMContext*, const char* text, gpointer data) {
        static_cast<TextInput*>(data)->Commit(text);
      }),
      this);
  g_signal_connect(im_, "preedit-changed",
                   G_CALLBACK(+[](GtkIMContext*, gpointer data) {
                     static_cast<TextInput*>(data)->Preedit();
                   }),
                   this);
  g_signal_connect(widget_, "notify::has-focus",
                   G_CALLBACK(+[](GObject*, GParamSpec*, gpointer data) {
                     static_cast<TextInput*>(data)->Focus();
                   }),
                   this);
  keyboard_.SetPasteHandler([this] { return Paste(); });
}

TextInput::~TextInput() {
  g_signal_handlers_disconnect_by_data(widget_, this);
  g_signal_handlers_disconnect_by_data(im_, this);
  keyboard_.SetPasteHandler({});
  keyboard_.SetIMContext(nullptr);
  gtk_im_context_focus_out(im_);
  gtk_im_context_set_client_widget(im_, nullptr);
  g_object_unref(im_);
}

void TextInput::Bind(PlatformViewEmbedder::PlatformDispatchTable& table) {
  table.clipboard.set_clipboard_data_callback =
      [this](const std::u16string& text) {
        gdk_clipboard_set_text(gtk_widget_get_clipboard(widget_),
                               lynx::base::U16StringToU8(text).c_str());
      };
  auto& input = table.textinput;
  input.set_text_input_client_callback = [this](int id, const char*,
                                                const char*) {
    if (client_ == id) return;
    Show(false);
    client_ = id;
    model_ = TextInputModel();
    before_preedit_.reset();
  };
  input.clear_text_input_client_callback = [this] {
    Show(false);
    client_ = -1;
    before_preedit_.reset();
    model_ = TextInputModel();
  };
  input.set_editing_state_callback =
      [this](uint64_t base, uint64_t end, const std::string&,
             const std::string& text, bool, uint64_t extent, uint64_t start) {
        if (client_ < 0) return;
        auto value = lynx::base::U8StringToU16(text);
        TextRange selection(base, extent);
        TextRange composing(start, end);
        if (selection.end() > value.size()) selection = TextRange(value.size());
        if (composing.end() > value.size()) composing = TextRange();
        model_.SetText(value, selection, composing);
        if (!model_.composing()) before_preedit_.reset();
      };
  input.show_text_input_callback = [this] { Show(true); };
  input.hide_text_input_callback = [this] { Show(false); };
  input.update_caret_position_callback = [this](float x, float y, float w,
                                                float h) {
    int scale = gtk_widget_get_scale_factor(widget_);
    GdkRectangle rect{int(x / scale), int(y / scale),
                      std::max(1, int(w / scale)), std::max(1, int(h / scale))};
    gtk_im_context_set_cursor_location(im_, &rect);
  };
}

void TextInput::Show(bool show) {
  if (shown_ == show) return;
  shown_ = show;
  keyboard_.SetIMContext(show ? im_ : nullptr);
  Focus();
}

void TextInput::Focus() {
  if (shown_ && gtk_widget_has_focus(widget_)) {
    gtk_im_context_focus_in(im_);
  } else {
    ++generation_;
    gtk_im_context_focus_out(im_);
    gtk_im_context_reset(im_);
  }
}

void TextInput::Commit(const std::string& text) {
  if (client_ < 0 || text.empty()) return;
  model_.AddText(text);
  model_.EndComposing();
  before_preedit_.reset();
  update_(client_, model_);
}

void TextInput::Preedit() {
  if (client_ < 0) return;
  char* text = nullptr;
  int cursor = 0;
  gtk_im_context_get_preedit_string(im_, &text, nullptr, &cursor);
  if (text && *text) {
    if (!before_preedit_) {
      before_preedit_ = model_;
      model_.BeginComposing();
    }
    model_.UpdateComposingText(text);
    // GTK gives a Unicode character offset; Clay selections use UTF-16.
    cursor = std::clamp(cursor, 0, static_cast<int>(g_utf8_strlen(text, -1)));
    auto prefix = std::string(text, g_utf8_offset_to_pointer(text, cursor));
    model_.SetComposingRange(model_.composing_range(),
                             lynx::base::U8StringToU16(prefix).size());
  } else if (before_preedit_) {
    model_ = *before_preedit_;
    before_preedit_.reset();
  } else {
    g_free(text);
    return;
  }
  g_free(text);
  update_(client_, model_);
}

bool TextInput::Paste() {
  if (client_ < 0 || !shown_) return false;
  // A clipboard provider can be a different process. Keep the main loop
  // running and discard replies if focus moved or this view was destroyed.
  struct Request {
    std::weak_ptr<TextInput> input;
    unsigned generation;
  };
  gdk_clipboard_read_text_async(
      gtk_widget_get_clipboard(widget_), nullptr,
      [](GObject* object, GAsyncResult* result, gpointer data) {
        std::unique_ptr<Request> request(static_cast<Request*>(data));
        char* text = gdk_clipboard_read_text_finish(GDK_CLIPBOARD(object),
                                                    result, nullptr);
        if (auto input = request->input.lock();
            text && input && input->generation_ == request->generation) {
          input->Commit(text);
        }
        g_free(text);
      },
      new Request{weak_from_this(), generation_});
  return true;
}

}  // namespace clay::gtk
