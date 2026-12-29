// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef PLATFORM_EMBEDDER_CLAY_VIEW_SERVICES_H_
#define PLATFORM_EMBEDDER_CLAY_VIEW_SERVICES_H_

#include <cstdio>
#include <memory>
#include <utility>

#include "clay/common/service/service_manager.h"
#include "clay/lynx_adaptor/native_module/lynx_module_factory.h"
#include "clay/lynx_adaptor/native_view_service_embedder.h"
#include "clay/lynx_adaptor/resource_loader_embedder.h"
#include "clay/lynx_adaptor/ui_delegate_clay.h"
#include "clay/net/loader/resource_loader_creator_service.h"
#if defined(OS_LINUX)
#include "clay/shell/common/services/error_reporting_service.h"
#endif
#include "clay/shell/common/services/instrumentation_service.h"
#include "clay/shell/platform/embedder/platform_view_embedder_delegate.h"
#include "clay/ui/component/page_view.h"
#include "clay/ui/component/view_context.h"
#include "platform/embedder/frame_timing_listener_impl.h"
#include "platform/embedder/lynx_view_builder_priv.h"
#include "platform/embedder/lynx_view_clients.h"
#include "platform/embedder/public/capi/lynx_generic_resource_fetcher_capi.h"
#include "platform/embedder/public/capi/lynx_memory_capi.h"

namespace lynx::embedder {

// The view owns the delegate and timing listener. The platform owns the
// engine and render target. Both native and offscreen views use these hooks.
inline std::unique_ptr<tasm::UIDelegate> CreateClayUIDelegate(
    lynx_view_builder_t* builder, clay::ViewContext* view_context,
    clay::PlatformViewEmbedderDelegate& platform,
    const std::shared_ptr<FrameTimingListenerImpl>& listener) {
  if (builder->default_background_color) {
    view_context->GetPageView()->SetDefaultBackgroundColor(
        clay::Color(*builder->default_background_color));
  }
  auto module_factory = std::unique_ptr<lynx::runtime::NativeModuleFactory>(
      lynx::LynxModuleFactory::CreateModuleFactory(view_context));
  auto delegate = std::make_unique<lynx::tasm::UIDelegateClay>(
      view_context, std::move(module_factory));

  auto service_manager = view_context->GetServiceManager();
  if (service_manager) {
    clay::Puppet<clay::Owner::kPlatform, clay::InstrumentationService>
        instrumentation_service =
            service_manager->GetService<clay::InstrumentationService>();
    instrumentation_service.Act([frame_timing_listener = listener](auto& impl) {
      impl.AddFrameTimingListener(frame_timing_listener);
    });
  }

#if defined(OS_WIN) || defined(OS_MAC) || defined(OS_LINUX) || \
    defined(OS_HARMONY)
  clay::NativeViewServiceEmbedder::SetViewFactories(
      view_context, std::move(builder->native_view_creators));
#endif

  if (builder->generic_fetcher) {
    auto fetcher_holder =
        std::make_shared<LynxResourceFetcherHolder>(builder->generic_fetcher);
    auto intercept = platform.GetResourceLoaderIntercept();
    if (intercept) {
      intercept->BindShouldInterceptUrlCallback(
          [fetcher_holder](const char* origin_url, bool should_decode,
                           char* intercept_url, int max_path_length) {
            char* redirected = lynx_generic_resource_fetcher_intercept(
                fetcher_holder->GenericFetcher(), origin_url, should_decode);
            if (!redirected || !intercept_url || max_path_length <= 0) {
              if (redirected) {
                lynx_free(redirected);
              }
              return;
            }
            std::snprintf(intercept_url, max_path_length, "%s", redirected);
            lynx_free(redirected);
          });
    }
    service_manager->RegisterService<clay::ResourceLoaderCreatorService>(
        std::make_shared<clay::ResourceLoaderCreatorService>(
            [fetcher_holder](
                fml::RefPtr<fml::TaskRunner> task_runner,
                std::shared_ptr<clay::ResourceLoaderIntercept> intercept) {
              return std::make_shared<clay::ResourceLoaderEmbedder>(
                  task_runner, intercept, fetcher_holder);
            }));
  }
  return delegate;
}

#if defined(OS_LINUX)
inline void SetClayErrorClient(
    const std::shared_ptr<clay::ServiceManager>& manager,
    LynxViewClients* client) {
  if (!manager) {
    return;
  }
  auto actor = manager->GetService<clay::ErrorReportingService>();
  if (!actor) {
    return;
  }
  clay::Puppet<clay::Owner::kUI, clay::ErrorReportingService> errors = actor;
  if (!client) {
    errors->Close();
    return;
  }
  errors->SetErrorCallback([client](const base::LynxError& error) {
    client->OnErrorOccurred(static_cast<int>(error.error_level_),
                            error.error_code_, error.error_message_,
                            error.fix_suggestion_, error.custom_info_,
                            error.is_logbox_only_, error.root_cause_);
  });
}
#endif

}  // namespace lynx::embedder
#endif  // PLATFORM_EMBEDDER_CLAY_VIEW_SERVICES_H_
