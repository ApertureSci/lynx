// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#ifndef CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_VIEW_H_
#define CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_VIEW_H_

#include <gtk/gtk.h>

#include <memory>
#include <string>

#include "base/include/fml/task_runner_delegate.h"
#include "clay/shell/platform/embedder/embedder_engine.h"

namespace clay {
class GtkSurface;
class ClayHeadlessRenderer;
namespace gtk {
class KeyboardBridge;
class PointerBridge;
class TextInput;
}  // namespace gtk

// One GTK child, one EmbedderEngine. The window and its main loop belong to
// the application. All GTK operations except producer GL run on its UI thread.
class GtkView final : public PlatformViewEmbedderDelegate,
                      private GPUSurfaceGLDelegate {
 public:
  explicit GtkView(GtkBox* parent, bool software);
  ~GtkView() override;
  bool Start(const char* icu_path, VsyncRequestCallback vsync,
             fml::TaskRunner* ui_runner);
  static GtkBox* ContentBox(GtkWidget* parent);
  static lynx::fml::TaskRunnerDelegate* TaskRunner();
  GtkWidget* widget() const;
  void SetParent(GtkBox* parent);
  void SetMetrics(float width, float height, float scale);
  void SendKey(const ClayKeyEvent& event);
  void InsertText(const std::string& text);
  void Reset();
  EmbedderEngine& engine() const { return *engine_; }
  Engine& ui() const { return *engine_->GetShell().GetEngine(); }

 private:
  std::unique_ptr<GLContextResult> GLContextMakeCurrent() override;
  bool GLContextClearCurrent() override;
  bool GLContextPresent(const GLPresentInfo&) override;
  GLFBOInfo GLContextFBO(GLFrameInfo info) const override;
  bool GLContextFBOResetAfterPresent() const override { return true; }
  GLProcResolver GetGLProcResolver() const override;
  SurfaceFrame::FramebufferInfo GLContextFramebufferInfo() const override;

  std::shared_ptr<GtkSurface> surface_;
#ifdef ENABLE_SOFTWARE_RENDERING
  std::unique_ptr<ClayHeadlessRenderer> software_;
#endif
  std::unique_ptr<EmbedderEngine> engine_;
  std::unique_ptr<gtk::KeyboardBridge> keyboard_;
  std::unique_ptr<gtk::PointerBridge> pointer_;
  std::shared_ptr<gtk::TextInput> input_;
};
}  // namespace clay
#endif  // CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_VIEW_H_
