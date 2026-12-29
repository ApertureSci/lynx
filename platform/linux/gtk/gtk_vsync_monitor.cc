// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#include "platform/linux/gtk/gtk_vsync_monitor.h"

#include <utility>

#include "base/include/fml/message_loop.h"
#include "core/base/threading/task_runner_manufactor.h"

namespace lynx::embedder {

GtkVSyncMonitor::GtkVSyncMonitor(GtkWidget* widget)
    : state_(gtk_widget_get_mapped(widget) ? State::kMapped : State::kHidden),
      widget_(widget) {
  g_signal_connect(widget_, "map", G_CALLBACK(+[](GtkWidget*, gpointer data) {
                     static_cast<GtkVSyncMonitor*>(data)->state_ =
                         State::kMapped;
                   }),
                   this);
  g_signal_connect(
      widget_, "unmap", G_CALLBACK(+[](GtkWidget*, gpointer data) {
        auto* self = static_cast<GtkVSyncMonitor*>(data);
        self->state_ = State::kHidden;
        if (self->tick_) {
          gtk_widget_remove_tick_callback(self->widget_, self->tick_);
          self->tick_ = 0;
          for (auto& callback : std::exchange(self->callbacks_, {})) {
            self->RequestVSync(std::move(callback));
          }
        }
      }),
      this);
}

void GtkVSyncMonitor::RequestVSync(Callback callback) {
  auto state = state_.load();
  if (state == State::kStopped) return;
  auto runner = base::UIThread::GetRunner();
  if (state == State::kHidden) {
    // GTK stops ticking before show() and after hide(). Pace outstanding
    // requests on the caller's loop so raster work can overlap UI layout.
    auto* loop = fml::MessageLoop::IsInitializedForCurrentThread();
    if (loop && !runner->RunsTasksOnCurrentThread())
      runner = loop->GetTaskRunner();
    constexpr int64_t period = 1000000000 / 60;
    const auto now = fml::TimePoint::Now().ToEpochDelta().ToNanoseconds();
    const auto next = now + period - now % period;
    runner->PostTaskForTime(
        [weak = weak_from_this(), cb = std::move(callback), next]() mutable {
          if (auto self = weak.lock();
              self && self->state_ != State::kStopped) {
            cb(next, next + period);
          }
        },
        fml::TimePoint::FromEpochDelta(fml::TimeDelta::FromNanoseconds(next)));
    return;
  }
  fml::TaskRunner::RunNowOrPostTask(
      runner,
      [weak = weak_from_this(), callback = std::move(callback)]() mutable {
        if (auto self = weak.lock()) self->Queue(std::move(callback));
      });
}

void GtkVSyncMonitor::Queue(Callback callback) {
  if (state_ != State::kMapped) {
    RequestVSync(std::move(callback));
    return;
  }
  callbacks_.push_back(std::move(callback));
  if (!tick_) {
    tick_ = gtk_widget_add_tick_callback(
        widget_,
        [](GtkWidget*, GdkFrameClock* clock, gpointer data) -> gboolean {
          auto* self = static_cast<GtkVSyncMonitor*>(data);
          self->tick_ = 0;
          self->Fire(clock);
          return G_SOURCE_REMOVE;
        },
        this, nullptr);
  }
}

void GtkVSyncMonitor::Fire(GdkFrameClock* clock) {
  auto hold = shared_from_this();
  gint64 start = gdk_frame_clock_get_frame_time(clock);
  gint64 interval = 0, target = 0;
  gdk_frame_clock_get_refresh_info(clock, start, &interval, &target);
  if (target <= start) target = start + (interval > 0 ? interval : 16667);
  for (auto& callback : std::exchange(callbacks_, {})) {
    if (!widget_) break;
    callback(start * 1000, target * 1000);
  }
}

void GtkVSyncMonitor::Shutdown() {
  if (!widget_) return;
  state_ = State::kStopped;
  g_signal_handlers_disconnect_by_data(widget_, this);
  if (tick_) gtk_widget_remove_tick_callback(widget_, tick_);
  widget_ = nullptr;
  callbacks_.clear();
}

}  // namespace lynx::embedder
