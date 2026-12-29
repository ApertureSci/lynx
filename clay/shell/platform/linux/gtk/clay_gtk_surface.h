// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.
#ifndef CLAY_SHELL_PLATFORM_LINUX_GTK_CLAY_GTK_SURFACE_H_
#define CLAY_SHELL_PLATFORM_LINUX_GTK_CLAY_GTK_SURFACE_H_
#include <epoxy/gl.h>
#include <gtk/gtk.h>

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
namespace clay {
// UI owns the widget; the engine must stop its raster thread before
// destruction. GPU frames use three bounded shared textures. No CPU readback is
// performed.
class GtkSurface : public std::enable_shared_from_this<GtkSurface> {
 public:
  explicit GtkSurface(bool gl);
  ~GtkSurface();
  GtkWidget* widget() const { return widget_; }
  double DeviceScale() const;
  GdkGLContext* ProducerContext() const { return context_; }
  bool InitializeGL();  // UI thread, after attaching/realizing the widget.
  static void* ResolveGLProc(const char* name);
  bool MakeCurrent();
  bool ClearCurrent();
  unsigned CreateFBO(int width, int height);
  bool PresentGL();
  bool PresentSoftware(const void* pixels, size_t stride, size_t height,
                       bool bgra);

 private:
  enum class State { kFree, kWriting, kReady, kFront };
  struct Slot {
    unsigned texture = 0, fbo = 0, stencil = 0;
    int width = 0, height = 0;
    State state = State::kFree;
    GLsync produced = nullptr;
    GLsync consumed = nullptr;
    uint64_t frame_id = 0;
    gint64 ready_us = 0;
  };
  bool DrawGL();
  bool ValidateGLConsumer();
  void UnrealizeGL();
  void RetireProducerGL();
  void QueueUpdate();
  void Update();
  GtkWidget* widget_;
  bool gl_;
  GdkGLContext* context_ = nullptr;
  std::mutex mutex_;
  std::array<Slot, 3> slots_;
  int writing_ = -1, ready_ = -1, front_ = -1;
  unsigned read_fbo_ = 0;
  GBytes* pixels_ = nullptr;
  size_t stride_ = 0, height_ = 0;
  bool bgra_ = false;
  GSource* update_source_ = nullptr;
  bool logged_ = false;
  uint64_t presented_frames_ = 0;
  bool trace_frames_ = false;
  unsigned peak_slots_ = 0;
  uint64_t dropped_frames_ = 0, last_traced_frame_ = 0;
};
}  // namespace clay
#endif
