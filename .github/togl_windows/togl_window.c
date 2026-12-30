/* Open a Togl window, draw in it, and read the pixels back.
 *
 * Usage: togl_window [seconds to keep the window open]
 *
 * This answers one question for CI: can this machine run a Tk window with
 * an OpenGL context in it?
 */

#ifdef _WIN32
#  include <windows.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tcl.h"
#include "tk.h"
#include "togl/togl.h"

#ifdef __APPLE__
#  include <OpenGL/gl.h>
#else
#  include <GL/gl.h>
#endif

static int failures = 0;

static void
check(const char *name, int ok)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    fflush(stdout);
    if (!ok)
	failures++;
}

static int
eval(Tcl_Interp *interp, const char *script)
{
    if (Tcl_EvalEx(interp, script, -1, TCL_EVAL_GLOBAL) == TCL_OK)
	return 1;
    printf("INFO Tcl error: %s\n", Tcl_GetStringResult(interp));
    return 0;
}

static int
pixel_is(GLenum buffer, int x, int y, int r, int g, int b)
{
    unsigned char p[4] = {0, 0, 0, 0};
    glReadBuffer(buffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
    if (abs(p[0] - r) < 8 && abs(p[1] - g) < 8 && abs(p[2] - b) < 8)
	return 1;
    printf("INFO pixel %d,%d is %d %d %d, expected %d %d %d\n",
	x, y, p[0], p[1], p[2], r, g, b);
    return 0;
}

/* Red on the left half, blue on the right. */
static void
draw(int width, int height)
{
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glColor3f(1.0f, 0.0f, 0.0f);
    glBegin(GL_QUADS);
    glVertex2f(-1.0f, -1.0f);
    glVertex2f(0.0f, -1.0f);
    glVertex2f(0.0f, 1.0f);
    glVertex2f(-1.0f, 1.0f);
    glEnd();
    glFinish();
}

static void
check_frame(Togl *togl, const char *when)
{
    char name[128];
    int w = 0, h = 0;

    if (Togl3d_MakeCurrent(togl) != 0 || Togl3d_FramebufferSize(togl, &w, &h) != 0) {
	check(when, 0);
	return;
    }
    printf("INFO %s: drawing at %dx%d\n", when, w, h);
    draw(w, h);
    snprintf(name, sizeof(name), "%s: back buffer", when);
    check(name, pixel_is(GL_BACK, 4, 4, 255, 0, 0) &&
	pixel_is(GL_BACK, w - 5, h - 5, 0, 0, 255));
    Togl3d_SwapBuffers(togl);
    glFinish();
    snprintf(name, sizeof(name), "%s: front buffer", when);
    check(name, pixel_is(GL_FRONT, 4, 4, 255, 0, 0) &&
	pixel_is(GL_FRONT, w - 5, h - 5, 0, 0, 255));
}

int
main(int argc, char **argv)
{
    const int hold = argc > 1 ? atoi(argv[1]) : 0;
    Tcl_Interp *interp;
    Togl *togl, *second;

    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    check("Tcl starts", Tcl_Init(interp) == TCL_OK);
    if (Tk_Init(interp) != TCL_OK) {
	printf("INFO Tk error: %s\n", Tcl_GetStringResult(interp));
	check("Tk opens a window", 0);
	return 1;
    }
    check("Tk opens a window", 1);
    check("Togl loads", Togl3d_Init(interp) == TCL_OK);

    if (!eval(interp, "wm title . {Togl test}; wm geometry . +60+60; wm attributes . -topmost 1;"
	    "togl3d .t -width 240 -height 180 -rgba 1 -double 1 -depth 1;"
	    "pack .t -expand 1 -fill both; update")) {
	check("Togl widget", 0);
	return 1;
    }
    togl = Togl3d_FromName(interp, ".t");
    if (!togl || Togl3d_MakeCurrent(togl) != 0) {
	check("Togl widget", 0);
	return 1;
    }
    check("Togl widget", 1);
    printf("INFO OpenGL: %s / %s / %s\n", (const char *)glGetString(GL_VENDOR),
	(const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));

    check_frame(togl, "first frame");
    /* Drawing right after a resize can be lost.  Compare a plain first and
     * second frame with a frame drawn after an extra swap or a finish. */
    check("resize", eval(interp, "wm geometry . 400x300; update"));
    check_frame(togl, "first frame after a resize");
    check_frame(togl, "second frame after a resize");
    check("second resize", eval(interp, "wm geometry . 440x340; update"));
    Togl3d_MakeCurrent(togl);
    Togl3d_SwapBuffers(togl);
    check_frame(togl, "first frame after a resize and a swap");
    check("third resize", eval(interp, "wm geometry . 380x280; update"));
    Togl3d_MakeCurrent(togl);
    glFinish();
    check_frame(togl, "first frame after a resize and a finish");

    /* A list made in one widget should draw in the other. */
    if (eval(interp, "toplevel .top; wm geometry .top +500+60;"
	    "togl3d .top.t -width 120 -height 120 -rgba 1 -double 1 -depth 1;"
	    "pack .top.t; update") && (second = Togl3d_FromName(interp, ".top.t")) != NULL) {
	GLuint list;
	int shared;
	Togl3d_MakeCurrent(togl);
	list = glGenLists(1);
	glNewList(list, GL_COMPILE);
	glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glEndList();
	glFinish();
	shared = Togl3d_ShareLists(second, togl) == 0 && Togl3d_MakeCurrent(second) == 0;
	if (shared) {
	    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	    glClear(GL_COLOR_BUFFER_BIT);
	    glCallList(list);
	    glFinish();
	    shared = pixel_is(GL_BACK, 10, 10, 0, 255, 0);
	    Togl3d_SwapBuffers(second);
	}
	check("display lists shared between two windows", shared);
    } else {
	check("second window", 0);
    }

#ifdef _WIN32
    /* What is really on the desktop, past OpenGL's own buffers. */
    if (eval(interp, "raise .; update; after 300; update;"
	    "expr {[winfo rootx .t] + 20 | ([winfo rooty .t] + 20) << 16}")) {
	int at = atoi(Tcl_GetStringResult(interp));
	HDC screen = GetDC(NULL);
	COLORREF c = GetPixel(screen, at & 0xffff, at >> 16);
	ReleaseDC(NULL, screen);
	printf("INFO desktop pixel is %d %d %d\n", GetRValue(c), GetGValue(c), GetBValue(c));
	check("the desktop shows the drawing", c == RGB(255, 0, 0));
    }
#endif

    if (hold > 0) {
	char script[128];
	snprintf(script, sizeof(script), "after %d {set done 1}; vwait done", hold * 1000);
	eval(interp, script);
    }

    check("windows close", eval(interp, "destroy ."));
    printf("%s\n", failures ? "RESULT failed" : "RESULT passed");
    fflush(stdout);
    return failures ? 1 : 0;
}
