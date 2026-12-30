// SPDX-License-Identifier: AGPL-3.0-only
// Read back a pixel from a real OpenGL pbuffer through the Windows bridge.
#include <windows.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <GL/wglext.h>
#include <stdio.h>
#include <string.h>

#define PROC(type, variable, name) \
    type variable; \
    { PROC address = wglGetProcAddress(name); if (!address) return 1; memcpy(&variable, &address, sizeof variable); }

int main(void) {
    PROC(PFNWGLCHOOSEPIXELFORMATARBPROC, choose, "wglChoosePixelFormatARB");
    PROC(PFNWGLCREATEPBUFFERARBPROC, create, "wglCreatePbufferARB");
    PROC(PFNWGLGETPBUFFERDCARBPROC, get, "wglGetPbufferDCARB");
    PROC(PFNWGLRELEASEPBUFFERDCARBPROC, release, "wglReleasePbufferDCARB");
    PROC(PFNWGLDESTROYPBUFFERARBPROC, destroy, "wglDestroyPbufferARB");
    int wanted[] = { WGL_DRAW_TO_PBUFFER_ARB, TRUE, WGL_SUPPORT_OPENGL_ARB, TRUE,
                     WGL_PIXEL_TYPE_ARB, WGL_TYPE_RGBA_ARB, WGL_DOUBLE_BUFFER_ARB, FALSE, 0 };
    HDC dc = CreateCompatibleDC(NULL);
    int format = 0;
    UINT count = 0;
    if (!dc || !choose(dc, wanted, NULL, 1, &format, &count) || !count) return 2;
    HPBUFFERARB buffer = create(dc, format, 16, 16, NULL);
    DeleteDC(dc);
    if (!buffer) return 3;
    dc = get(buffer);
    HGLRC context = dc ? wglCreateContext(dc) : NULL;
    if (!context || !wglMakeCurrent(dc, context)) return 4;
    const unsigned char *renderer = glGetString(GL_RENDERER);
    if (!renderer) return 5;
    glViewport(0, 0, 16, 16);
    glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char pixel[4] = {0};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    if (glGetError() || pixel[0] || pixel[1] != 255 || pixel[2] || pixel[3] != 255) return 6;
    const GLdouble identity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    const GLint viewport[4] = {0, 0, 16, 16};
    GLdouble x = 0, y = 0, depth = 0;
    if (!gluProject(0, 0, 0, identity, identity, viewport, &x, &y, &depth) ||
        x != 8 || y != 8 || depth != 0.5) return 7;
    printf("OPENGL: %s, green pbuffer pixel and GLU projection verified\n", renderer);
    if (!wglMakeCurrent(NULL, NULL) || !wglDeleteContext(context) || release(buffer, dc) != 1 || !destroy(buffer)) return 8;
    return 0;
}
