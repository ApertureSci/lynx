// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.
#include "clay/shell/platform/linux/gtk/clay_gtk_surface.h"

#include <dlfcn.h>
#include <epoxy/gl.h>

#include <algorithm>
#include <cstdio>
#include <utility>
namespace clay {
void* GtkSurface::ResolveGLProc(const char* name) {
  if (!name) {
    return nullptr;
  }
  using GetProcFn = void* (*)(const char*);
  using GetCtxFn = void* (*)();

  static void* egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
  static auto egl_get_ctx =
      egl_lib
          ? reinterpret_cast<GetCtxFn>(dlsym(egl_lib, "eglGetCurrentContext"))
          : nullptr;
  static auto egl_get_proc =
      egl_lib ? reinterpret_cast<GetProcFn>(dlsym(egl_lib, "eglGetProcAddress"))
              : nullptr;

  static void* glx_lib = []() -> void* {
    if (void* h = dlopen("libGLX.so.0", RTLD_NOW | RTLD_LOCAL)) {
      return h;
    }
    return dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
  }();
  static auto glx_get_ctx =
      glx_lib
          ? reinterpret_cast<GetCtxFn>(dlsym(glx_lib, "glXGetCurrentContext"))
          : nullptr;
  static auto glx_get_proc =
      glx_lib
          ? reinterpret_cast<GetProcFn>(dlsym(glx_lib, "glXGetProcAddressARB"))
          : nullptr;

  if (glx_get_ctx && glx_get_ctx() && glx_get_proc) {
    if (void* proc = glx_get_proc(name)) {
      return proc;
    }
  }
  if (egl_get_ctx && egl_get_ctx() && egl_get_proc) {
    if (void* proc = egl_get_proc(name)) {
      return proc;
    }
  }
  if (void* proc = dlsym(RTLD_DEFAULT, name)) {
    return proc;
  }
  if (egl_get_proc) {
    if (void* proc = egl_get_proc(name)) {
      return proc;
    }
  }
  if (glx_get_proc) {
    if (void* proc = glx_get_proc(name)) {
      return proc;
    }
  }
  return nullptr;
}

GtkSurface::GtkSurface(bool gl) : gl_(gl) {
  trace_frames_ = g_strcmp0(g_getenv("LYNX_GTK_FRAME_TRACE"), "1") == 0;
  widget_ = gl ? gtk_gl_area_new() : gtk_picture_new();
  g_object_ref_sink(widget_);
  gtk_widget_set_hexpand(widget_, TRUE);
  gtk_widget_set_vexpand(widget_, TRUE);
  gtk_widget_set_focusable(widget_, TRUE);
  if (gl) {
#if GTK_CHECK_VERSION(4, 12, 0)
    gtk_gl_area_set_allowed_apis(
        GTK_GL_AREA(widget_),
        static_cast<GdkGLAPI>(GDK_GL_API_GL | GDK_GL_API_GLES));
#endif
    gtk_gl_area_set_auto_render(GTK_GL_AREA(widget_), FALSE);
    g_signal_connect(widget_, "realize",
                     G_CALLBACK(+[](GtkWidget*, gpointer data) {
                       auto* self = static_cast<GtkSurface*>(data);
                       if (self->context_) {
                         self->ValidateGLConsumer();
                       }
                     }),
                     this);
    g_signal_connect(widget_, "unrealize",
                     G_CALLBACK(+[](GtkWidget*, gpointer data) {
                       static_cast<GtkSurface*>(data)->UnrealizeGL();
                     }),
                     this);
    g_signal_connect(
        widget_, "render",
        G_CALLBACK(+[](GtkGLArea*, GdkGLContext*, gpointer data) -> gboolean {
          return static_cast<GtkSurface*>(data)->DrawGL();
        }),
        this);
  } else {
    gtk_picture_set_can_shrink(GTK_PICTURE(widget_), TRUE);
    gtk_picture_set_content_fit(GTK_PICTURE(widget_), GTK_CONTENT_FIT_FILL);
  }
}
double GtkSurface::DeviceScale() const {
  // GtkGLArea allocates its framebuffer at the integer widget scale.
  return gtk_widget_get_scale_factor(widget_);
}
bool GtkSurface::InitializeGL() {
  gtk_gl_area_make_current(GTK_GL_AREA(widget_));
  if (gtk_gl_area_get_error(GTK_GL_AREA(widget_))) {
    gdk_gl_context_clear_current();
    return false;
  }
  GError* error = nullptr;
  // Rendering into textures must survive removal/destruction of the original
  // window. A display context has no window surface/drawable dependency.
  context_ =
      gdk_display_create_gl_context(gtk_widget_get_display(widget_), &error);
  if (context_) {
    auto* consumer = gtk_gl_area_get_context(GTK_GL_AREA(widget_));
    const bool use_es = consumer && gdk_gl_context_get_use_es(consumer);
    gdk_gl_context_set_allowed_apis(context_,
                                    use_es ? GDK_GL_API_GLES : GDK_GL_API_GL);
    gdk_gl_context_set_required_version(context_, 3, use_es ? 0 : 3);
  }
  bool ok = context_ && gdk_gl_context_realize(context_, &error) &&
            gdk_gl_context_is_shared(
                context_, gtk_gl_area_get_context(GTK_GL_AREA(widget_)));
  gdk_gl_context_clear_current();
  if (error) {
    std::fprintf(stderr, "GTK4 GL init: %s\n", error->message);
    g_error_free(error);
  }
  if (trace_frames_) {
    std::fprintf(stderr, "GTK4 GL sharing: %s\n", ok ? "PASS" : "FAIL");
  }
  if (!ok && context_) {
    g_object_unref(context_);
    context_ = nullptr;
  }
  return ok;
}
bool GtkSurface::ValidateGLConsumer() {
  gtk_gl_area_make_current(GTK_GL_AREA(widget_));
  if (gtk_gl_area_get_error(GTK_GL_AREA(widget_))) {
    gdk_gl_context_clear_current();
    return false;
  }
  const bool shared = gdk_gl_context_is_shared(
      context_, gtk_gl_area_get_context(GTK_GL_AREA(widget_)));
  gdk_gl_context_clear_current();
  if (!shared) {
    GError* error =
        g_error_new_literal(GDK_GL_ERROR, GDK_GL_ERROR_NOT_AVAILABLE,
                            "GTK GL context sharing was lost");
    gtk_gl_area_set_error(GTK_GL_AREA(widget_), error);
    g_error_free(error);
    return false;
  }
  gtk_gl_area_queue_render(GTK_GL_AREA(widget_));
  return true;
}
void GtkSurface::UnrealizeGL() {
  // This handler runs before GtkGLArea releases its context. FBO names are
  // context-local: delete the old consumer FBO, retain shared producer
  // textures.
  gtk_gl_area_make_current(GTK_GL_AREA(widget_));
  if (!gtk_gl_area_get_error(GTK_GL_AREA(widget_))) {
    glDeleteFramebuffers(1, &read_fbo_);
  }
  read_fbo_ = 0;
  gdk_gl_context_clear_current();
}
void GtkSurface::RetireProducerGL() {
  if (!MakeCurrent()) {
    return;
  }
  for (auto& slot : slots_) {
    if (slot.produced) {
      glDeleteSync(slot.produced);
    }
    if (slot.consumed) {
      glDeleteSync(slot.consumed);
    }
    if (slot.fbo) {
      glDeleteFramebuffers(1, &slot.fbo);
    }
    if (slot.stencil) {
      glDeleteRenderbuffers(1, &slot.stencil);
    }
    if (slot.texture) {
      glDeleteTextures(1, &slot.texture);
    }
  }
  ClearCurrent();
}
GtkSurface::~GtkSurface() {
  g_clear_pointer(&pixels_, g_bytes_unref);
  if (update_source_) {
    g_source_destroy(update_source_);
    g_source_unref(update_source_);
  }
  g_signal_handlers_disconnect_by_data(widget_, this);
  // The view joins raster work before releasing the surface.
  if (context_) {
    RetireProducerGL();
    g_object_unref(context_);
    context_ = nullptr;
  }
  if (gl_ && gtk_widget_get_realized(widget_)) {
    gtk_gl_area_make_current(GTK_GL_AREA(widget_));
    if (!gtk_gl_area_get_error(GTK_GL_AREA(widget_))) {
      glDeleteFramebuffers(1, &read_fbo_);
    }
    gdk_gl_context_clear_current();
  }
  g_object_unref(widget_);
}
bool GtkSurface::MakeCurrent() {
  if (!context_) {
    return false;
  }
  gdk_gl_context_make_current(context_);
  return gdk_gl_context_get_current() == context_;
}
bool GtkSurface::ClearCurrent() {
  gdk_gl_context_clear_current();
  return true;
}
unsigned GtkSurface::CreateFBO(int width, int height) {
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
    return 0;
  }
  std::unique_lock<std::mutex> lock(mutex_);
  if (writing_ < 0) {
    for (int i = 0; i < 3; ++i) {
      if (slots_[i].state == State::kFree) {
        writing_ = i;
        break;
      }
    }
  }
  if (writing_ < 0) {
    return 0;
  }
  auto& slot = slots_[writing_];
  slot.state = State::kWriting;
  if (trace_frames_) {
    peak_slots_ = std::max(
        peak_slots_, static_cast<unsigned>(std::count_if(
                         slots_.begin(), slots_.end(), [](const Slot& item) {
                           return item.state != State::kFree;
                         })));
  }
  // Only the raster thread touches a writing slot. Leave the GTK thread
  // free to consume a different slot while the driver allocates storage.
  lock.unlock();
  // Queue a GPU-side wait before writing storage sampled by GTK's context.
  if (slot.consumed) {
    glWaitSync(slot.consumed, 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(slot.consumed);
    slot.consumed = nullptr;
  }
  if (slot.produced) {
    glDeleteSync(slot.produced);
    slot.produced = nullptr;
  }
  const bool needs_alloc =
      !slot.texture || slot.width != width || slot.height != height;
  if (!slot.texture) {
    glGenTextures(1, &slot.texture);
    glGenFramebuffers(1, &slot.fbo);
    glGenRenderbuffers(1, &slot.stencil);
  }
  bool complete = true;
  if (needs_alloc) {
    // Skia/Skity cache GL bindings across frames. Save and restore all touched
    // bindings (including PBO so glTexImage2D(..., nullptr) never reads from an
    // active unpack buffer).
    GLint texture_binding = 0, renderbuffer_binding = 0, draw_binding = 0,
          read_binding = 0, unpack_pbo = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture_binding);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &renderbuffer_binding);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_binding);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_binding);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack_pbo);
    if (unpack_pbo) {
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    }
    glBindTexture(GL_TEXTURE_2D, slot.texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindRenderbuffer(GL_RENDERBUFFER, slot.stencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
    slot.width = width;
    slot.height = height;
    glBindFramebuffer(GL_FRAMEBUFFER, slot.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           slot.texture, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                              GL_RENDERBUFFER, slot.stencil);
    complete =
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (unpack_pbo) {
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack_pbo);
    }
    glBindTexture(GL_TEXTURE_2D, texture_binding);
    glBindRenderbuffer(GL_RENDERBUFFER, renderbuffer_binding);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_binding);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_binding);
  }
  if (!complete) {
    // Failed allocation must be retried rather than caching invalid storage.
    slot.width = slot.height = 0;
    lock.lock();
    slot.state = State::kFree;
    writing_ = -1;
  }
  return complete ? slot.fbo : 0;
}
bool GtkSurface::PresentGL() {
  if (writing_ < 0) {
    return false;
  }
  auto& slot = slots_[writing_];
  slot.produced = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!slot.produced) {
    glFinish();
  }
  glFlush();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ready_ >= 0) {
      slots_[ready_].state = State::kFree;
      if (trace_frames_) {
        ++dropped_frames_;
      }
    }
    ready_ = writing_;
    writing_ = -1;
    slots_[ready_].state = State::kReady;
    if (trace_frames_) {
      slots_[ready_].frame_id = ++presented_frames_;
      slots_[ready_].ready_us = g_get_monotonic_time();
    }
    if (trace_frames_ && presented_frames_ <= 1000) {
      g_print(
          "GTK4_FRAME produced=%lu ready_us=%ld peak_slots=%u dropped=%lu\n",
          presented_frames_, slots_[ready_].ready_us, peak_slots_,
          dropped_frames_);
    }
  }
  QueueUpdate();
  return true;
}
bool GtkSurface::DrawGL() {
  // A front slot is exclusively owned by GTK until the next DrawGL.
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ready_ >= 0) {
      if (front_ >= 0) {
        slots_[front_].state = State::kFree;
      }
      front_ = ready_;
      ready_ = -1;
      slots_[front_].state = State::kFront;
    }
  }
  if (front_ < 0) {
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    return TRUE;
  }
  auto& frame = slots_[front_];
  if (frame.produced) {
    glWaitSync(frame.produced, 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(frame.produced);
    frame.produced = nullptr;
  }
  // Drain any unrelated pre-existing GL errors before blitting.
  for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
  }
  GLint target = 0, previous_read = 0;
  glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
  glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read);
  if (!read_fbo_) {
    glGenFramebuffers(1, &read_fbo_);
  }
  glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo_);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                         GL_TEXTURE_2D, frame.texture, 0);
  GLint viewport[4];
  glGetIntegerv(GL_VIEWPORT, viewport);
  glBlitFramebuffer(0, 0, frame.width, frame.height, viewport[0], viewport[1],
                    viewport[0] + viewport[2], viewport[1] + viewport[3],
                    GL_COLOR_BUFFER_BIT, GL_LINEAR);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                         GL_TEXTURE_2D, 0, 0);
  // A retained front may be sampled repeatedly. Its latest fence covers all
  // earlier samples in this context; the producer waits before reusing storage.
  if (frame.consumed) {
    glDeleteSync(frame.consumed);
  }
  frame.consumed = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  if (!frame.consumed) {
    // Preserve ownership even if a driver cannot create a sync object.
    glFinish();
  }
  glFlush();
  GLenum error = glGetError();
  glBindFramebuffer(GL_READ_FRAMEBUFFER, previous_read);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
  if (error) {
    std::fprintf(stderr, "GTK4 GL present error: %u\n", error);
    return TRUE;
  }
  if (trace_frames_ && frame.frame_id != last_traced_frame_ &&
      frame.frame_id <= 1000) {
    const auto now = g_get_monotonic_time();
    last_traced_frame_ = frame.frame_id;
    g_print(
        "GTK4_FRAME consumed=%lu host_us=%ld latency_us=%ld "
        "texture=%dx%d viewport=%dx%d\n",
        frame.frame_id, now, now - frame.ready_us, frame.width, frame.height,
        viewport[2], viewport[3]);
  }
  if (trace_frames_ && !logged_ && !error) {
    std::fprintf(stderr,
                 "GTK4 GL texture present PASS driver=%s cpu_readback=0 "
                 "sync=gpu_fences\n",
                 glGetString(GL_RENDERER));
    logged_ = true;
  }
  return TRUE;
}
bool GtkSurface::PresentSoftware(const void* pixels, size_t stride,
                                 size_t height, bool bgra) {
  if (!pixels || !stride || stride % 4 || stride / 4 > 8192 || !height ||
      height > 8192) {
    return false;
  }
  auto* bytes = g_bytes_new(pixels, stride * height);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    std::swap(pixels_, bytes);
    stride_ = stride;
    height_ = height;
    bgra_ = bgra;
  }
  g_clear_pointer(&bytes, g_bytes_unref);
  QueueUpdate();
  return true;
}
void GtkSurface::QueueUpdate() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (update_source_) {
    return;
  }
  auto* weak = new std::weak_ptr<GtkSurface>(weak_from_this());
  auto* source = g_idle_source_new();
  // Native GTK children can keep redraw sources ready. Presenting a Lynx
  // frame is UI work, not optional idle work: use the host task priority so
  // the render surface keeps updating while native controls are visible.
  g_source_set_priority(source, G_PRIORITY_DEFAULT);
  g_source_set_callback(
      source,
      +[](gpointer data) -> gboolean {
        if (auto self = static_cast<std::weak_ptr<GtkSurface>*>(data)->lock()) {
          self->Update();
        }
        return G_SOURCE_REMOVE;
      },
      weak,
      +[](gpointer data) {
        delete static_cast<std::weak_ptr<GtkSurface>*>(data);
      });
  // Attach rather than invoke: invocation may execute on the raster thread.
  update_source_ = source;
  g_source_attach(source, g_main_context_default());
}
void GtkSurface::Update() {
  std::unique_lock<std::mutex> lock(mutex_);
  if (update_source_) {
    g_source_unref(update_source_);
    update_source_ = nullptr;
  }
  if (gl_) {
    lock.unlock();
    gtk_gl_area_queue_render(GTK_GL_AREA(widget_));
    return;
  }
  if (!pixels_) {
    return;
  }
  GBytes* bytes = std::exchange(pixels_, nullptr);
  const size_t stride = stride_;
  const size_t height = height_;
  const auto format = bgra_ ? GDK_MEMORY_B8G8R8A8_PREMULTIPLIED
                            : GDK_MEMORY_R8G8B8A8_PREMULTIPLIED;
  lock.unlock();
  auto* texture =
      gdk_memory_texture_new(stride / 4, height, format, bytes, stride);
  gtk_picture_set_paintable(GTK_PICTURE(widget_), GDK_PAINTABLE(texture));
  if (trace_frames_ && !logged_) {
    g_print("GTK4 software present %zux%zu\n", stride / 4, height);
    logged_ = true;
  }
  g_object_unref(texture);
  g_bytes_unref(bytes);
}
}  // namespace clay
