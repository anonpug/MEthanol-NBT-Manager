// SPDX-License-Identifier: MPL-2.0
// Test-only: an EGL pbuffer in place of an on-car native window. The app,
// page renderer, SDK lifecycle, CDS parser and controller decoder are real.
#if defined(__arm__) || defined(__QNXNTO__)
#error "Native test fixture must not be included in a vehicle module"
#endif
#include "nbt/app/video.hpp"
namespace nbt { namespace app {
VideoEgl::VideoEgl() : ready_(false), win_w_(0), win_h_(0), dpy_(EGL_NO_DISPLAY),
  surf_(EGL_NO_SURFACE), ctx_(EGL_NO_CONTEXT), native_{} {}
VideoEgl::~VideoEgl() { shutdown(); }
void VideoEgl::shutdown() {
  if (dpy_ != EGL_NO_DISPLAY) {
    eglMakeCurrent(dpy_,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    if (surf_ != EGL_NO_SURFACE) eglDestroySurface(dpy_,surf_);
    if (ctx_ != EGL_NO_CONTEXT) eglDestroyContext(dpy_,ctx_);
    eglTerminate(dpy_);
  }
  dpy_ = EGL_NO_DISPLAY; surf_ = EGL_NO_SURFACE; ctx_ = EGL_NO_CONTEXT; ready_ = false;
}
bool VideoEgl::init(int id, const VideoConfig* cfg) {
  if (id <= 0 || !cfg) return false;
  win_w_ = cfg->host_width; win_h_ = cfg->host_height;
  dpy_ = eglGetPlatformDisplay(0x31dd /* EGL_PLATFORM_SURFACELESS_MESA */,NULL,NULL);
  if (dpy_ == EGL_NO_DISPLAY || !eglInitialize(dpy_,NULL,NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) return false;
  const EGLint props[] = {EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
                           EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
  const EGLint ctx[] = {EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
  const EGLint dim[] = {EGL_WIDTH,win_w_,EGL_HEIGHT,win_h_,EGL_NONE};
  EGLConfig config; EGLint count=0;
  if (!eglChooseConfig(dpy_,props,&config,1,&count) || !count) return false;
  surf_ = eglCreatePbufferSurface(dpy_,config,dim);
  ctx_ = eglCreateContext(dpy_,config,EGL_NO_CONTEXT,ctx);
  return ready_ = eglMakeCurrent(dpy_,surf_,surf_,ctx_) == EGL_TRUE;
}
void VideoEgl::swap() { eglSwapBuffers(dpy_,surf_); }
bool VideoEgl::poll_event(HostEvent*) { return false; }
int VideoEgl::event_fd() const { return -1; }
} }
