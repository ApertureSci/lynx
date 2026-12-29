// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#include <memory>

#include "base/include/log/logging.h"
#include "clay/lynx_adaptor/vsync/vsync_monitor_adaptor.h"
#include "clay/shell/platform/linux/gtk/gtk_view.h"
#include "core/base/threading/task_runner_manufactor.h"
#include "platform/embedder/clay_view_services.h"
#include "platform/embedder/lynx_ui_renderer.h"
#include "platform/embedder/lynx_vsync_monitor_priv.h"
#include "platform/linux/gtk/gtk_vsync_monitor.h"

namespace lynx::embedder {
namespace {

class LynxUIRendererLinux final : public LynxUIRenderer {
 public:
  LynxUIRendererLinux(lynx_view_builder_t* builder, GtkBox* parent)
      : LynxUIRenderer(builder),
        view_(parent, builder->enable_software_rendering) {
    std::shared_ptr<base::VSyncMonitorPlatformImpl> monitor =
        builder->custom_vsync_monitor;
    if (!monitor) {
      clock_ = std::make_shared<GtkVSyncMonitor>(view_.widget());
      monitor = clock_;
    }
    if (!view_.Start(builder->GetICUDataPath(),
                     clay::MakeVsyncRequestCallback(monitor),
                     base::UIThread::GetRunner().get())) {
      LOGE("Failed to start the GTK view");
      return;
    }
    delegate_ = CreateClayUIDelegate(builder, view_.ui().GetViewContext(),
                                     view_, timing_);
    view_.SetMetrics(width_, height_, pixel_ratio_);
  }

  ~LynxUIRendererLinux() override {
    InvalidateInputEvents();
    if (clock_) clock_->Shutdown();
  }

  void PrepareForDestroy() override {
    timing_->RemoveAllClients();
    SetClayErrorClient(view_.engine().GetServiceManager(), nullptr);
    if (clock_) clock_->Shutdown();
    view_.SetParent(nullptr);
  }

  void AddClient(LynxViewClients* client) override {
    timing_->AddClient(client);
    SetClayErrorClient(view_.engine().GetServiceManager(), client);
  }

  void SetParent(NativeWindow parent) override {
    auto* box = clay::GtkView::ContentBox(static_cast<GtkWidget*>(parent));
    if (parent && !box) {
      LOGE("Expected GtkBox or GtkWindow with a GtkBox child");
      return;
    }
    view_.SetParent(box);
  }
  NativeWindow GetNativeWindow() override { return view_.widget(); }
  std::shared_ptr<base::VSyncMonitorPlatformImpl> GetVSyncMonitor() override {
    return clock_;
  }
  tasm::UIDelegate* GetUIDelegate() override { return delegate_.get(); }
  void SetPixelRatio(float ratio) override {
    if (ratio == pixel_ratio_) return;
    pixel_ratio_ = ratio;
    view_.SetMetrics(width_, height_, pixel_ratio_);
  }
  void SetFrame(float x, float y, float width, float height) override {
    if (width_ == width && height_ == height) return;
    LynxUIRenderer::SetFrame(x, y, width, height);
    view_.SetMetrics(width_, height_, pixel_ratio_);
  }
  void Reset() override {
    CancelInputEvents();
    view_.Reset();
  }
  void OnEnterForeground() override { view_.ui().OnEnterForeground(); }
  void OnEnterBackground() override { view_.ui().OnEnterBackground(); }
  void RegisterNativeView(const char* name, lynx_native_view_creator creator,
                          void* opaque) override {
    clay::NativeViewServiceEmbedder::AddViewFactory(view_.ui().GetViewContext(),
                                                    name, creator, opaque);
  }
  void RegisterIMEHandler(void* handler, void*) override {
    // GtkIMContext owns text input. There is no Linux ABI for OSR plugins.
    if (handler) LOGW("Custom IME handlers are unsupported on GTK");
  }
  void Focus(int node_id) override {
    gtk_widget_grab_focus(view_.widget());
    view_.ui().GetViewContext()->InvokeUIMethod(
        node_id, "focus", {}, [](clay::LynxUIMethodResult, clay::Value) {});
  }
  void InsertText(const std::string& text) override { view_.InsertText(text); }
  void SendPointerEvent(const ClayPointerEvent& event) override {
    view_.engine().SendPointerEvent(&event, 1);
  }
  void SendKeyEvent(const ClayKeyEvent& event) override {
    view_.SendKey(event);
  }

 private:
  // Destroy the delegate before its Clay context.
  clay::GtkView view_;
  std::shared_ptr<GtkVSyncMonitor> clock_;
  std::shared_ptr<FrameTimingListenerImpl> timing_ =
      std::make_shared<FrameTimingListenerImpl>();
  std::unique_ptr<tasm::UIDelegate> delegate_;
};
}  // namespace

std::unique_ptr<LynxUIRenderer> LynxUIRenderer::CreateWithBuilder(
    lynx_view_builder_t* builder) {
  auto* box =
      clay::GtkView::ContentBox(static_cast<GtkWidget*>(builder->parent));
  if (!box) {
    LOGE("Expected GtkBox or GtkWindow with a GtkBox child");
    return nullptr;
  }
  // A host such as Lynxtron can already have registered its own UI runner.
  base::UIThread::InitTaskRunner(clay::GtkView::TaskRunner());
  if (!base::UIThread::GetRunner()->RunsTasksOnCurrentThread()) {
    LOGE("GTK and Lynx must share the UI thread");
    return nullptr;
  }
  return std::make_unique<LynxUIRendererLinux>(builder, box);
}

}  // namespace lynx::embedder
