// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#include "clay/shell/platform/linux/gtk/gtk_view.h"

#include <utility>

#include "base/include/no_destructor.h"
#include "clay/shell/common/services/error_reporting_service.h"
#include "clay/shell/common/switches.h"
#ifdef ENABLE_SOFTWARE_RENDERING
#include "clay/shell/platform/headless/gl/clay_headless_renderer_swiftshader.h"
#endif
#include "clay/shell/platform/linux/gtk/clay_gtk_surface.h"
#include "clay/shell/platform/linux/gtk/gtk_cursor.h"
#include "clay/shell/platform/linux/gtk/gtk_keyboard_bridge.h"
#include "clay/shell/platform/linux/gtk/gtk_pointer_bridge.h"
#include "clay/shell/platform/linux/gtk/gtk_text_input.h"
#include "clay/ui/component/page_view.h"
#include "clay/ui/component/view_context.h"
#include "clay/ui/event/key_event.h"
#include "clay/ui/window/key_data_helper.h"

namespace clay {
namespace {
// Always queue on the default GLib context, even from the GTK thread.
void Post(lynx::base::closure task, gint64 time_us) {
  GSource* source = g_timeout_source_new(0);
  g_source_set_ready_time(source, time_us);
  g_source_set_callback(
      source,
      [](gpointer data) -> gboolean {
        (*static_cast<lynx::base::closure*>(data))();
        return G_SOURCE_REMOVE;
      },
      new lynx::base::closure(std::move(task)),
      [](gpointer data) { delete static_cast<lynx::base::closure*>(data); });
  g_source_attach(source, g_main_context_default());
  g_source_unref(source);
}

class GtkTaskRunner final : public lynx::fml::TaskRunnerDelegate {
 public:
  void PostTask(lynx::base::closure task) override { Post(std::move(task), 0); }
  void PostTaskForTime(lynx::base::closure task, int64_t time_us) override {
    Post(std::move(task), time_us);
  }
  void PostDelayedTask(lynx::base::closure task, int64_t delay_ms) override {
    Post(std::move(task), g_get_monotonic_time() + delay_ms * 1000);
  }
  bool RunsTasksOnCurrentThread() override {
    return thread_ == g_thread_self();
  }

 private:
  GThread* const thread_ = g_thread_self();
};
}  // namespace

lynx::fml::TaskRunnerDelegate* GtkView::TaskRunner() {
  static lynx::base::NoDestructor<GtkTaskRunner> runner;
  return runner.get();
}

GtkBox* GtkView::ContentBox(GtkWidget* parent) {
  if (GTK_IS_WINDOW(parent)) parent = gtk_window_get_child(GTK_WINDOW(parent));
  return GTK_IS_BOX(parent) ? GTK_BOX(parent) : nullptr;
}

GtkView::GtkView(GtkBox* parent, bool software) {
  surface_ = std::make_shared<GtkSurface>(!software);
  SetParent(parent);
  if (!software) {
    // Realizing the parent chain does not map a hidden window.
    if (gtk_widget_get_root(widget())) gtk_widget_realize(widget());
    if (!gtk_widget_get_realized(widget()) || !surface_->InitializeGL()) {
      FML_LOG(WARNING) << "GTK GL sharing unavailable; using software frames";
      SetParent(nullptr);
      surface_ = std::make_shared<GtkSurface>(false);
      SetParent(parent);
    }
  }
}

GtkWidget* GtkView::widget() const { return surface_->widget(); }

void GtkView::SetParent(GtkBox* parent) {
  auto* old = gtk_widget_get_parent(widget());
  if (old == GTK_WIDGET(parent)) return;
  if (parent && surface_->ProducerContext() &&
      gtk_widget_get_display(GTK_WIDGET(parent)) !=
          gdk_gl_context_get_display(surface_->ProducerContext())) {
    FML_LOG(ERROR) << "Cannot share a GTK GL context across displays";
    return;
  }
  if (old) gtk_box_remove(GTK_BOX(old), widget());
  if (parent) gtk_box_append(parent, widget());
}

bool GtkView::Start(const char* icu_path, VsyncRequestCallback vsync,
                    fml::TaskRunner* ui_runner) {
  auto settings = SettingsFromCommandLine(fml::CommandLine{});
  if (icu_path) settings.icu_data_path = icu_path;
  settings.custom_vsync_request = std::move(vsync);
  GPUSurfaceGLDelegate* gl = this;
  if (!surface_->ProducerContext()) {
#ifdef ENABLE_SOFTWARE_RENDERING
    ClaySoftwareRendererConfig config{};
    config.struct_size = sizeof(config);
    config.present_callback_v2 = [](void* data, const void* pixels,
                                    size_t stride, size_t height,
                                    ClaySharedImageBackingPixelFormat format) {
      return static_cast<GtkSurface*>(data)->PresentSoftware(
          pixels, stride, height,
          format == kClaySharedImageBackingPixelFormatNative8888);
    };
    software_ =
        CreateSwiftShaderSoftwareRenderer(nullptr, config, surface_.get());
    if (!software_) return false;
    gl = software_->GetGLRendererDelegate();
    settings.enable_software_rendering = true;
#else
    return false;
#endif
  }

  ClayCustomTaskRunners runners{};
  runners.struct_size = sizeof(runners);
  runners.platform_runner = ui_runner;
  PlatformViewEmbedder::PlatformDispatchTable table{};
  keyboard_ = std::make_unique<gtk::KeyboardBridge>(
      widget(), [this](ClayKeyEvent* event) { SendKey(*event); });
  pointer_ = std::make_unique<gtk::PointerBridge>(
      widget(), [this] { return surface_->DeviceScale(); },
      [this](ClayPointerEvent* event) { engine_->SendPointerEvent(event, 1); },
      [this](GdkModifierType state) {
        keyboard_->ObservePointerModifiers(state);
      });
  input_ = std::make_shared<gtk::TextInput>(
      widget(), *keyboard_, [this](int id, const TextInputModel& model) {
        const auto& selection = model.selection();
        const auto& composing = model.composing_range();
        ui().GetPageView()->OnPlatformUpdateEditState(
            id, selection.base(), composing.extent(), "TextAffinity.downstream",
            model.GetText().c_str(), selection.extent(), composing.base());
      });
  input_->Bind(table);
  table.activate_system_cursor_callback = [this](int type, const std::string&) {
    gtk_widget_set_cursor_from_name(
        widget(), gtk::CursorName(static_cast<CursorTypes>(type)));
  };
  engine_ =
      EmbedderEngine::CreateEngine(settings, &runners, gl, table, this, this);
  if (!engine_) return false;
  engine_->GetServiceManager()->RegisterService<ErrorReportingService>(
      std::make_shared<ErrorReportingService>());
  return engine_->LaunchShell() && engine_->NotifyCreated();
}

GtkView::~GtkView() {
  // Disconnect input while both the widget and its engine are still alive.
  SetParent(nullptr);
  pointer_.reset();
  if (keyboard_) keyboard_->Release();
  if (engine_ && engine_->IsValid()) {
#ifdef ENABLE_SOFTWARE_RENDERING
    if (software_) {
      engine_->PostRenderThreadTask(
          [this] { software_->CleanupGPUResources(); });
    }
#endif
    engine_->NotifyDestroyed();
    engine_->CollectShell();
  }
  engine_.reset();
}

void GtkView::SetMetrics(float width, float height, float scale) {
  ViewportMetrics metrics{};
  metrics.device_pixel_ratio = scale;
  metrics.device_density_dpi = scale * 96;
  metrics.physical_width = width * scale;
  metrics.physical_height = height * scale;
  engine_->SetViewportMetrics(metrics);
}

void GtkView::SendKey(const ClayKeyEvent& event) {
  if (!engine_ || !engine_->IsValid()) return;
  // GTK and Clay share the UI thread. Dispatch here, just like IME commits:
  // queuing a key lets a later commit overtake a selection change or delete.
  auto key = std::make_unique<KeyEvent>(
      event.timestamp,
      static_cast<KeyEventType>(KeyDataHelper::MapKeyEventType(event.type)),
      event.physical, event.logical, event.synthesized,
      event.character ? event.character : "");
  const bool enter = event.type == kClayKeyEventTypeUp &&
                     event.physical == keycodes::kPhysicalEnter;
  ui().GetPageView()->DispatchKeyEvent(
      std::move(key), [this, enter](bool handled) {
        if (enter && !handled && input_->client() >= 0) {
          ui().GetPageView()->OnPlatformPerformInputAction(input_->client());
        }
      });
}

void GtkView::InsertText(const std::string& text) { input_->Commit(text); }

void GtkView::Reset() {
  pointer_->Cancel();
  keyboard_->Release();
  ui().GetViewContext()->ResetPageView();
}

std::unique_ptr<GLContextResult> GtkView::GLContextMakeCurrent() {
  return std::make_unique<GLContextDefaultResult>(surface_->MakeCurrent());
}
bool GtkView::GLContextClearCurrent() { return surface_->ClearCurrent(); }
bool GtkView::GLContextPresent(const GLPresentInfo&) {
  return surface_->PresentGL();
}
GLFBOInfo GtkView::GLContextFBO(GLFrameInfo info) const {
  // Our own FBO always has a checked, packed depth/stencil attachment.
  int64_t fbo = surface_->CreateFBO(info.width, info.height);
  return {.fbo_id = fbo ? fbo : -1,
          .existing_damage = std::nullopt,
          .has_depth_stencil_attachment = true};
}
GPUSurfaceGLDelegate::GLProcResolver GtkView::GetGLProcResolver() const {
  return GtkSurface::ResolveGLProc;
}
SurfaceFrame::FramebufferInfo GtkView::GLContextFramebufferInfo() const {
  SurfaceFrame::FramebufferInfo info{};
  info.supports_readback = true;
  info.supports_partial_repaint = false;
  return info;
}

}  // namespace clay
