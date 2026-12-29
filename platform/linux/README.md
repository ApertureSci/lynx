# Build the Lynx SDK for Linux

## System requirements

- A supported x64 Linux host
- Git and Python 3.9 or later

## Install dependencies

Run the following commands from the repository root:

```sh
source tools/envsetup.sh
tools/hab sync . --target clay
```

## Build the SDK

Generate a release build and package the Linux SDK:

```sh
python3 platform/linux/build_release.py --target-cpu x64
```

The command writes these files to `out/Default`:

- `lynx_sdk_linux_x64.zip`
- `lynx_sdk_linux_x64.zip.sha256`

The SDK archive contains `lib/liblynx.so`, public C API headers, the Lynx core
JavaScript files, and ICU data.

## Native GTK4 views

The default SDK build keeps its existing display-independent configuration.
To embed a GTK4 view in a Linux desktop build, add `enable_lynx_gtk=true`
to the full Skity embedder (`enable_embedder_lite=false`, `enable_skity=true`,
`is_headless=true`). The last flag builds the shared desktop input code and
the optional windowless renderer. The host must provide GTK 4.8 or later
and libepoxy through pkg-config.

1. Initialize GTK and run its default GLib main context on the UI thread.
2. Pass a rooted `GtkBox*` or a `GtkWindow*` containing a `GtkBox` to
   `LynxView::Builder::SetParent`. Set the frame in logical units and the
   screen pixel ratio to the GTK widget scale. Keep those metrics current
   when the window changes size or moves to another display.
3. `GetNativeWindow()` returns the borrowed GTK child. `SetParent(nullptr)`
   detaches it. Reparent on the same display and release the view on the UI
   thread. The host owns the top-level window and the main loop.

`LynxUIRendererLinux` creates one [Clay GTK view](../../clay/shell/platform/linux/gtk)
and one `EmbedderEngine`. Lynx and Clay share the host UI task runner and
request ticks from the widget's frame clock. Hidden windows finish pending
work on demand. An explicit builder VSync monitor takes precedence.
`SetWindowlessRenderer` continues to select the independent offscreen path.

The GL path renders into shared textures on a per-view raster thread.
For `SetEnableSoftwareRendering(true)` and startup fallback, build with
`enable_software_rendering=true`, ANGLE Vulkan and SwiftShader enabled.
Ship the SwiftShader library and ICD, use the system Vulkan loader, and
use per-thread GL dispatch in Skity when mixing ANGLE with desktop GL.
The Lynxtron build supplies that Skity patch. Context loss after startup
and custom OSR IME handlers are unsupported.

GTK delivers keyboard events and IME changes in order on the shared UI
thread. To check editing, focus an `input`, select all and send `abcd`,
Left, Backspace, `b` in one burst. Selecting all and copying should yield
`abbd`. Also paste `中文🚀` over the selection and press Backspace once:
the result should be `中文`. The Clay `EditableViewTest` suite checks
grapheme boundaries when edits precede the next layout.

The surface and input code adapt the Apache-2.0 work by icecreamx10 in
[Clay](https://github.com/icecreamx10/lynx/tree/a20955efd646b528bdf7bc20f055c96389fb0e45/clay/shell/platform/linux/gtk)
and [Lynx](https://github.com/icecreamx10/lynx/tree/a20955efd646b528bdf7bc20f055c96389fb0e45/platform/linux/gtk).
Distribute the [Flutter key table license](../../clay/shell/platform/linux/gtk/FLUTTER_KEY_MAPPING_LICENSE)
with GTK builds.
