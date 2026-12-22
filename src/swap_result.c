/* SPDX-License-Identifier: MPL-2.0 */
/* The NBT Evo's display answers each frame with eglSwapBuffers' result, and
 * SDK v0.22.0 ignores it (VideoEgl::swap returns nothing). The program is
 * linked with --wrap=eglSwapBuffers: the SDK's calls come here, and the
 * answer is kept for src/repaint.hpp. Drawing happens on one thread. */
unsigned int __real_eglSwapBuffers(void *display, void *surface);
unsigned int __wrap_eglSwapBuffers(void *display, void *surface);
void me_swap_clear(void);
int me_swap_took(void);

static int took; /* the last swap since me_swap_clear() was made and accepted */

unsigned int __wrap_eglSwapBuffers(void *display, void *surface) {
  const unsigned int answer = __real_eglSwapBuffers(display, surface);
  took = answer != 0;
  return answer;
}

void me_swap_clear(void) { took = 0; }
int me_swap_took(void) { return took; }
