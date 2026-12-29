// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#ifndef CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_TEXT_INPUT_H_
#define CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_TEXT_INPUT_H_

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "clay/shell/platform/common/text_input_model.h"
#include "clay/shell/platform/embedder/platform_view_embedder.h"

namespace clay::gtk {

class KeyboardBridge;

class TextInput final : public std::enable_shared_from_this<TextInput> {
 public:
  using Update = std::function<void(int, const TextInputModel&)>;
  TextInput(GtkWidget* widget, KeyboardBridge& keyboard, Update update);
  ~TextInput();
  void Bind(PlatformViewEmbedder::PlatformDispatchTable& table);
  void Commit(const std::string& text);
  int client() const { return client_; }

 private:
  void Focus();
  void Show(bool show);
  void Preedit();
  bool Paste();
  GtkWidget* widget_;
  KeyboardBridge& keyboard_;
  GtkIMContext* im_;
  Update update_;
  TextInputModel model_;
  std::optional<TextInputModel> before_preedit_;
  int client_ = -1;
  bool shown_ = false;
  unsigned generation_ = 0;
};

}  // namespace clay::gtk
#endif  // CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_TEXT_INPUT_H_
