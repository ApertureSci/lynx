// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License, Version 2.0.
#ifndef CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_CURSOR_H_
#define CLAY_SHELL_PLATFORM_LINUX_GTK_GTK_CURSOR_H_
#include "clay/ui/platform/cursor_types.h"
namespace clay::gtk {
inline const char* CursorName(CursorTypes type) {
  switch (type) {
    case CursorTypes::kAuto:
      return "auto";
    case CursorTypes::kBasic:
      return "default";
    case CursorTypes::kNone:
      return "none";
    case CursorTypes::kContextmenu:
      return "context-menu";
    case CursorTypes::kHelp:
      return "help";
    case CursorTypes::kClick:
      return "pointer";
    case CursorTypes::kProgress:
      return "progress";
    case CursorTypes::kWait:
      return "wait";
    case CursorTypes::kCell:
      return "cell";
    case CursorTypes::kPrecise:
      return "crosshair";
    case CursorTypes::kText:
      return "text";
    case CursorTypes::kVerticaltext:
      return "vertical-text";
    case CursorTypes::kAlias:
      return "alias";
    case CursorTypes::kSystemmousecursor:
      return "copy";
    case CursorTypes::kMove:
      return "move";
    case CursorTypes::kNodrop:
      return "no-drop";
    case CursorTypes::kForbidden:
      return "not-allowed";
    case CursorTypes::kGrab:
      return "grab";
    case CursorTypes::kGrabbing:
      return "grabbing";
    case CursorTypes::kAllscroll:
      return "all-scroll";
    case CursorTypes::kResizecolumn:
      return "col-resize";
    case CursorTypes::kResizerow:
      return "row-resize";
    case CursorTypes::kResizeup:
      return "n-resize";
    case CursorTypes::kResizeright:
      return "e-resize";
    case CursorTypes::kResizedown:
      return "s-resize";
    case CursorTypes::kResizeleft:
      return "w-resize";
    case CursorTypes::kResizeupright:
      return "ne-resize";
    case CursorTypes::kResizeupleft:
      return "nw-resize";
    case CursorTypes::kResizedownright:
      return "se-resize";
    case CursorTypes::kResizedownleft:
      return "sw-resize";
    case CursorTypes::kResizeleftright:
      return "ew-resize";
    case CursorTypes::kResizeupdown:
      return "ns-resize";
    case CursorTypes::kResizeuprightdownleft:
      return "nesw-resize";
    case CursorTypes::kResizeupleftdownright:
      return "nwse-resize";
    case CursorTypes::kZoomin:
      return "zoom-in";
    case CursorTypes::kZoomout:
      return "zoom-out";
    default:
      return "default";
  }
}
}  // namespace clay::gtk
#endif
