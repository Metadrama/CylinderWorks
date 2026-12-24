#pragma once

#include <flutter_linux/flutter_linux.h>

// Desktop host for the CylinderWorks engine renderer.
//
// Android presents the scene through a native SurfaceView. On desktop there is
// no surface to hand the GL context, so the host owns an offscreen EGL/GLES3
// context, renders the same SceneRenderer into an FBO, reads the pixels back and
// publishes them to Flutter as an FlPixelBufferTexture. The Dart side talks to
// the identical `engine/controls` and `engine/diagnostics` method channels, so
// every control and the monitoring overlay work on both platforms without a
// platform branch in the UI.
//
#ifdef __cplusplus
extern "C" {
#endif

// Returns a new texture id, or 0 if an EGL/GLES3 context could not be created.
int64_t cw_desktop_host_create(FlEngine* engine, const char* assets_dir);

// Removes the texture and the method channel handlers, stops the frame timer
// and destroys the GL context. Safe to call once, during shutdown.
void cw_desktop_host_destroy(void);

// Any thread may copy the current frame. The pointer is valid until the next
// call on that thread or until that thread exits.
const uint8_t* cw_desktop_host_copy_pixels(uint32_t* width, uint32_t* height);

#ifdef __cplusplus
}
#endif
