/* SPDX-License-Identifier: MPL-2.0 */
/* For tests/test_lifecycle.py, loaded with LD_PRELOAD: a display that refuses
 * frames for as long as the file named by ME_TEST_REFUSE exists. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

unsigned int eglSwapBuffers(void *display, void *surface);
unsigned int eglSwapBuffers(void *display, void *surface) {
  unsigned int (*real)(void *, void *) = 0;
  const char *const refuse = getenv("ME_TEST_REFUSE");
  void *found;
  if (refuse && access(refuse, F_OK) == 0) return 0;
  found = dlsym(RTLD_NEXT, "eglSwapBuffers");
  if (!found) return 0;
  memcpy(&real, &found, sizeof real);
  return real(display, surface);
}
