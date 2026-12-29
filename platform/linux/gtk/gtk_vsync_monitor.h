// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0.

#ifndef PLATFORM_LINUX_GTK_GTK_VSYNC_MONITOR_H_
#define PLATFORM_LINUX_GTK_GTK_VSYNC_MONITOR_H_

#include <gtk/gtk.h>

#include <atomic>
#include <memory>
#include <vector>

#include "core/public/vsync_monitor_platform_impl.h"

namespace lynx::embedder {

// Requests from Lynx and the Clay raster thread share one tick per view.
// GTK state is confined to the UI thread. Hidden views have no display clock.
class GtkVSyncMonitor final
    : public base::VSyncMonitorPlatformImpl,
      public std::enable_shared_from_this<GtkVSyncMonitor> {
 public:
  explicit GtkVSyncMonitor(GtkWidget* widget);
  void RequestVSync(Callback callback) override;
  void Shutdown();

 private:
  void Queue(Callback callback);
  void Fire(GdkFrameClock* clock);
  enum class State { kHidden, kMapped, kStopped };
  std::atomic<State> state_;
  GtkWidget* widget_;
  guint tick_ = 0;
  std::vector<Callback> callbacks_;
};

}  // namespace lynx::embedder
#endif  // PLATFORM_LINUX_GTK_GTK_VSYNC_MONITOR_H_
