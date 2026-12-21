/* SPDX-License-Identifier: MPL-2.0 */
/* The original NBT (x86) build only. Its display takes frames drawn by the
 * CPU (the SDK's VideoEgl::cpu_only(): present_pixels through libKD), and
 * its OpenGL libraries are opened at run time, never linked: the unit has
 * no libGLESv2.so.1 or libscreen.so.1 on the loader's path. The SDK's GPU
 * drawing code is still linked in, so these stand-ins answer its OpenGL
 * calls and the program needs only libc, libm and libsocket to start. The
 * GPU path never runs on that unit: a window opens only through libKD.
 * Generated from the SDK's GLES2/gl2.h for the functions the link names
 * (tools/check_package.py checks the program needs no other library).
 * Reached anyway, each reports failure: no program, shader, location. */
#include <GLES2/gl2.h>

#if !defined(__QNXNTO__) || !defined(__X86__)
#error "x86_no_gles.c is for the original NBT (x86) build only"
#endif

/* A libKD opened at run time may refer to the program's kdMain, and the SDK
 * opens it with RTLD_NOW. Until v0.23.0 the SDK defines kdMain for the NBT Evo
 * only. Not known whether the original NBT's libKD needs it. Exported by
 * the SDK's qnx/exports.list. Weak, so a later SDK's own takes its place. */
__attribute__((weak)) int kdMain(int argc, const char *const *argv);
__attribute__((weak)) int kdMain(int argc, const char *const *argv) { (void)argc; (void)argv; return 1; }

GL_APICALL void GL_APIENTRY glActiveTexture (GLenum texture) { (void)texture; }
GL_APICALL void GL_APIENTRY glAttachShader (GLuint program, GLuint shader) { (void)program; (void)shader; }
GL_APICALL void GL_APIENTRY glBindBuffer (GLenum target, GLuint buffer) { (void)target; (void)buffer; }
GL_APICALL void GL_APIENTRY glBindTexture (GLenum target, GLuint texture) { (void)target; (void)texture; }
GL_APICALL void GL_APIENTRY glBlendFunc (GLenum sfactor, GLenum dfactor) { (void)sfactor; (void)dfactor; }
GL_APICALL void GL_APIENTRY glBlendFuncSeparate (GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha) { (void)sfactorRGB; (void)dfactorRGB; (void)sfactorAlpha; (void)dfactorAlpha; }
GL_APICALL void GL_APIENTRY glBufferData (GLenum target, GLsizeiptr size, const void *data, GLenum usage) { (void)target; (void)size; (void)data; (void)usage; }
GL_APICALL void GL_APIENTRY glCompileShader (GLuint shader) { (void)shader; }
GL_APICALL GLuint GL_APIENTRY glCreateProgram (void) { return 0; }
GL_APICALL GLuint GL_APIENTRY glCreateShader (GLenum type) { (void)type; return 0; }
GL_APICALL void GL_APIENTRY glDeleteBuffers (GLsizei n, const GLuint *buffers) { (void)n; (void)buffers; }
GL_APICALL void GL_APIENTRY glDeleteProgram (GLuint program) { (void)program; }
GL_APICALL void GL_APIENTRY glDeleteShader (GLuint shader) { (void)shader; }
GL_APICALL void GL_APIENTRY glDeleteTextures (GLsizei n, const GLuint *textures) { (void)n; (void)textures; }
GL_APICALL void GL_APIENTRY glDisable (GLenum cap) { (void)cap; }
GL_APICALL void GL_APIENTRY glDisableVertexAttribArray (GLuint index) { (void)index; }
GL_APICALL void GL_APIENTRY glDrawArrays (GLenum mode, GLint first, GLsizei count) { (void)mode; (void)first; (void)count; }
GL_APICALL void GL_APIENTRY glEnable (GLenum cap) { (void)cap; }
GL_APICALL void GL_APIENTRY glEnableVertexAttribArray (GLuint index) { (void)index; }
GL_APICALL void GL_APIENTRY glGenBuffers (GLsizei n, GLuint *buffers) { (void)n; (void)buffers; }
GL_APICALL void GL_APIENTRY glGenTextures (GLsizei n, GLuint *textures) { (void)n; (void)textures; }
GL_APICALL GLint GL_APIENTRY glGetAttribLocation (GLuint program, const GLchar *name) { (void)program; (void)name; return -1; }
GL_APICALL GLenum GL_APIENTRY glGetError (void) { return GL_INVALID_OPERATION; }
GL_APICALL void GL_APIENTRY glGetIntegerv (GLenum pname, GLint *data) { (void)pname; (void)data; }
GL_APICALL void GL_APIENTRY glGetProgramiv (GLuint program, GLenum pname, GLint *params) { (void)program; (void)pname; (void)params; }
GL_APICALL void GL_APIENTRY glGetShaderiv (GLuint shader, GLenum pname, GLint *params) { (void)shader; (void)pname; (void)params; }
GL_APICALL GLint GL_APIENTRY glGetUniformLocation (GLuint program, const GLchar *name) { (void)program; (void)name; return -1; }
GL_APICALL void GL_APIENTRY glGetVertexAttribiv (GLuint index, GLenum pname, GLint *params) { (void)index; (void)pname; (void)params; }
GL_APICALL GLboolean GL_APIENTRY glIsEnabled (GLenum cap) { (void)cap; return 0; }
GL_APICALL void GL_APIENTRY glLinkProgram (GLuint program) { (void)program; }
GL_APICALL void GL_APIENTRY glPixelStorei (GLenum pname, GLint param) { (void)pname; (void)param; }
GL_APICALL void GL_APIENTRY glScissor (GLint x, GLint y, GLsizei width, GLsizei height) { (void)x; (void)y; (void)width; (void)height; }
GL_APICALL void GL_APIENTRY glShaderSource (GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length) { (void)shader; (void)count; (void)string; (void)length; }
GL_APICALL void GL_APIENTRY glTexImage2D (GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels) { (void)target; (void)level; (void)internalformat; (void)width; (void)height; (void)border; (void)format; (void)type; (void)pixels; }
GL_APICALL void GL_APIENTRY glTexParameteri (GLenum target, GLenum pname, GLint param) { (void)target; (void)pname; (void)param; }
GL_APICALL void GL_APIENTRY glTexSubImage2D (GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels) { (void)target; (void)level; (void)xoffset; (void)yoffset; (void)width; (void)height; (void)format; (void)type; (void)pixels; }
GL_APICALL void GL_APIENTRY glUniform1f (GLint location, GLfloat v0) { (void)location; (void)v0; }
GL_APICALL void GL_APIENTRY glUniform1i (GLint location, GLint v0) { (void)location; (void)v0; }
GL_APICALL void GL_APIENTRY glUseProgram (GLuint program) { (void)program; }
GL_APICALL void GL_APIENTRY glVertexAttribPointer (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer) { (void)index; (void)size; (void)type; (void)normalized; (void)stride; (void)pointer; }
GL_APICALL void GL_APIENTRY glViewport (GLint x, GLint y, GLsizei width, GLsizei height) { (void)x; (void)y; (void)width; (void)height; }
