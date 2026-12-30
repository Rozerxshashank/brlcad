/* Exercise the calls a display manager makes on a Togl widget. */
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
    failures += !ok;
}

static int
eval(Tcl_Interp *interp, const char *script)
{
    if (Tcl_EvalEx(interp, script, -1, TCL_EVAL_GLOBAL) == TCL_OK)
	return 1;
    printf("INFO Tcl error: %s\n", Tcl_GetStringResult(interp));
    return 0;
}

/* Red below, blue above, green in the top right corner. */
static void
draw(int w, int h)
{
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, h / 2, w, h - h / 2);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(w - 20, h - 20, 20, 20);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

static int
is(const unsigned char *p, int r, int g, int b)
{
    if (abs(p[0] - r) < 8 && abs(p[1] - g) < 8 && abs(p[2] - b) < 8)
	return 1;
    printf("INFO pixel is %d %d %d, expected %d %d %d\n", p[0], p[1], p[2], r, g, b);
    return 0;
}

static void
frame(Togl *togl, const char *name, int channels)
{
    int w = 0, h = 0, ok;
    unsigned char *p;
    Togl3d_MakeCurrent(togl);
    Togl3d_FramebufferSize(togl, &w, &h);
    draw(w, h);
    Togl3d_SwapBuffers(togl);
    p = (unsigned char *)calloc((size_t)w * h + 1, channels);
    p[(size_t)w * h * channels] = 77;
    ok = Togl3d_ReadPixels(togl, w, h, channels, p) == 0;
#define AT(x, y) (p + ((size_t)(y) * w + (x)) * channels)
    ok = ok && is(AT(3, 3), 255, 0, 0) && is(AT(3, h - 4), 0, 0, 255) &&
	is(AT(w - 4, h - 4), 0, 255, 0) && is(AT(w - 4, 3), 255, 0, 0);
    ok = ok && p[(size_t)w * h * channels] == 77;
    if (channels == 4)
	ok = ok && AT(3, 3)[3] == 255;
    printf("INFO %dx%d\n", w, h);
    check(name, ok);
    free(p);
}

int
main(int argc, char **argv)
{
    static const char *const opts[] = {"-width", "240", "-height", "180",
	"-rgba", "1", "-double", "1", "-depth", "1"};
    static const char *const bad[] = {"-nope", "1"};
    Tcl_Interp *interp;
    Togl *a, *b;
    XEvent e;
    unsigned char px[4];

    (void)argc;
    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    if (Tcl_Init(interp) != TCL_OK || Tk_Init(interp) != TCL_OK) {
	printf("FAIL start: %s\n", Tcl_GetStringResult(interp));
	return 1;
    }
    eval(interp, "wm geometry . +60+60; wm attributes . -topmost 1; toplevel .top; wm geometry .top +500+60; frame .top.f; pack .top.f; update");

    a = Togl3d_Create(interp, ".t", NULL, 10, opts);
    check("create", a != NULL && Togl3d_FromName(interp, ".t") == a);
    if (!a) {
	printf("INFO %s\n", Tcl_GetStringResult(interp));
	return 1;
    }
    check("result left empty", Tcl_GetStringResult(interp)[0] == '\0');
    b = Togl3d_Create(interp, ".top.f.w", ".top.f.w.togl", 10, opts);
    check("create with its own command name", b != NULL &&
	Togl3d_FromName(interp, ".top.f.w.togl") == b &&
	Togl3d_FromName(interp, ".top.f.w") == NULL &&
	eval(interp, "winfo class .top.f.w") && !strcmp(Tcl_GetStringResult(interp), "Togl"));
    check("path is free for another command",
	eval(interp, "proc .top.f.w args {return mine}; .top.f.w.togl width") && eval(interp, ".top.f.w") &&
	!strcmp(Tcl_GetStringResult(interp), "mine"));

    check("bad option fails", Togl3d_Create(interp, ".bad", NULL, 2, bad) == NULL &&
	strstr(Tcl_GetStringResult(interp), "-nope") != NULL);
    printf("INFO %s\n", Tcl_GetStringResult(interp));
    check("missing parent fails", Togl3d_Create(interp, ".no.such", NULL, 0, NULL) == NULL &&
	Tcl_GetStringResult(interp)[0] != '\0');
    check("used path fails", Togl3d_Create(interp, ".t", NULL, 0, NULL) == NULL);
    check("failures leave no window", eval(interp, "winfo exists .bad") && !strcmp(Tcl_GetStringResult(interp), "0"));
    check("first widget still there", Togl3d_FromName(interp, ".t") == a);

    eval(interp, "pack .t -expand 1 -fill both; pack .top.f.w; raise .top; update; after 200; update");
    frame(a, "read RGB", 3);
    frame(b, "read RGBA", 4);
    eval(interp, "wm geometry . 401x303; update");
    frame(a, "first frame after growing", 3);
    eval(interp, "wm geometry . 150x120; update");
    frame(a, "first frame after shrinking", 4);
    eval(interp, "wm geometry . 300x220; update");
    frame(a, "first frame after growing again", 3);

    check("wrong size is refused", Togl3d_ReadPixels(a, 1, 1, 4, px) == -1);
    check("wrong channels are refused", Togl3d_ReadPixels(a, 1, 1, 2, px) == -1);
    check("no widget is refused", Togl3d_ReadPixels(NULL, 1, 1, 4, px) == -1);
    {
	int w, h;
	unsigned char *p;
	eval(interp, "wm geometry . +20000+20000; update");
	Togl3d_FramebufferSize(a, &w, &h);
	p = (unsigned char *)malloc((size_t)w * h * 4);
	printf("INFO off screen read gives %d\n", Togl3d_ReadPixels(a, w, h, 4, p));
	eval(interp, "wm withdraw .; update");
	printf("INFO hidden read gives %d\n", Togl3d_ReadPixels(a, w, h, 4, p));
	free(p);
	eval(interp, "wm geometry . +60+60; wm deiconify .; raise .; update; after 200; update");
	frame(a, "back on screen", 3);
    }

    memset(&e, 0, sizeof(e));
    e.type = Expose;
#ifdef __APPLE__
    check("expose needs no redraw on Aqua", Togl3d_NeedsRedraw(a, &e) == 0);
#else
    check("expose needs a redraw", Togl3d_NeedsRedraw(a, &e) == 1);
    e.xexpose.count = 2;
    check("only the last expose counts", Togl3d_NeedsRedraw(a, &e) == 0);
    e.xexpose.count = 0;
#endif
    e.type = ConfigureNotify;
    check("other events need no redraw", Togl3d_NeedsRedraw(a, &e) == 0);

    Tk_DestroyWindow(Togl3d_TkWindow(b));
    eval(interp, "update");
    check("destroying the window removes the command", Togl3d_FromName(interp, ".top.f.w.togl") == NULL);
    eval(interp, "destroy .top");
    frame(a, "other widget survives", 3);
    eval(interp, "destroy .");
    printf("%s\n", failures ? "RESULT failed" : "RESULT passed");
    return failures != 0;
}
