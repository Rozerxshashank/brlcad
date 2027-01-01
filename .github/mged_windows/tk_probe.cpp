/* Finds out when a Tk display's picture can be read back.
 *
 * Follows libdm's tk_gl test, but keeps drawing when no line shows up, and
 * reports how long it took.
 *
 * Usage: tk_probe togl|wgl
 */
#include "common.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "tcl.h"
#include "tk.h"

#include "bu/app.h"
#include "bu/env.h"
#include "bu/file.h"
#include "bu/malloc.h"
#include "bv.h"
#include "dm.h"
#include "../../src/libdm/tests/framebuffer_contract.h"

static Tcl_Interp *interp;

static void
script_library(const char *variable, const char *env, const char *directory)
{
    char path[MAXPATHLEN];
    bu_dir(path, sizeof(path), BU_DIR_LIB, directory, NULL);
    if (bu_file_directory(path)) {
	Tcl_SetVar(interp, variable, path, TCL_GLOBAL_ONLY);
	bu_setenv(env, path, 1);
    }
}

static bool
tcl(const char *command)
{
    if (Tcl_Eval(interp, command) == TCL_OK)
	return true;
    printf("FAIL Tcl: %s\n", Tcl_GetStringResult(interp));
    return false;
}

/* Draw the test's line and text, the line from a display list if given. */
static void
draw(struct dm *dmp, int list)
{
    bool ok = dm_draw_begin(dmp) == BRLCAD_OK;
    ok = dm_set_light(dmp, 0) == BRLCAD_OK && ok;
    ok = dm_hud_begin(dmp) == BRLCAD_OK && ok;
    ok = dm_set_fg(dmp, 0, 255, 0, 0, 1.0) == BRLCAD_OK && ok;
    if (list)
	ok = dm_draw_dlist(dmp, list) == BRLCAD_OK && ok;
    else
	ok = dm_draw_line_2d(dmp, -0.5, 0, 0.5, 0) == BRLCAD_OK && ok;
    ok = dm_draw_string_2d(dmp, "Tk", -0.8, 0.5, 12, 0) == BRLCAD_OK && ok;
    ok = dm_hud_end(dmp) == BRLCAD_OK && ok;
    ok = dm_draw_end(dmp) == BRLCAD_OK && ok;
    if (!ok)
	printf("FAIL drawing\n");
}

/* Draw a line that only a widened depth range keeps visible. */
static void
draw_deep(struct dm *dmp)
{
    point_t start = {-0.5, 0.0, 5.0};
    point_t end = {0.5, 0.0, 5.0};
    mat_t identity = MAT_INIT_IDN;
    bool ok = dm_draw_begin(dmp) == BRLCAD_OK;
    ok = dm_set_light(dmp, 0) == BRLCAD_OK && ok;
    ok = dm_loadmatrix(dmp, identity, 0) == BRLCAD_OK && ok;
    ok = dm_set_fg(dmp, 0, 255, 0, 0, 1.0) == BRLCAD_OK && ok;
    ok = dm_draw_line_3d(dmp, start, end) == BRLCAD_OK && ok;
    ok = dm_draw_end(dmp) == BRLCAD_OK && ok;
    if (!ok)
	printf("FAIL drawing the deep line\n");
}

static const int DEEP = -1;

static void
draw_any(struct dm *dmp, int what)
{
    if (what == DEEP)
	draw_deep(dmp);
    else
	draw(dmp, what);
}

/* Returns the number of pure green pixels; describes the picture. */
static long
look(struct dm *dmp, char *text, size_t size)
{
    unsigned char *image = NULL;
    const long pixels = (long)dm_get_pixel_width(dmp) * dm_get_pixel_height(dmp);
    if (dm_get_display_image(dmp, &image, 0, 1) != BRLCAD_OK || !image) {
	snprintf(text, size, "could not be read");
	return 0;
    }
    long green = 0, black = 0, white = 0;
    for (long i = 0; i < pixels; ++i) {
	const unsigned char *p = image + i * 4;
	green += p[0] == 0 && p[1] == 255 && p[2] == 0;
	black += !p[0] && !p[1] && !p[2];
	white += p[0] == 255 && p[1] == 255 && p[2] == 255;
    }
    /* The greenest pixel, in case the line is there in another shade. */
    const unsigned char *m = image;
    for (long i = 0; i < pixels; ++i) {
	const unsigned char *p = image + i * 4;
	if (2 * p[1] - p[0] - p[2] > 2 * m[1] - m[0] - m[2])
	    m = p;
    }
    snprintf(text, size, "%dx%d, %ld green, %ld black, %ld white of %ld, greenest pixel is %d %d %d",
	dm_get_pixel_width(dmp), dm_get_pixel_height(dmp), green, black, white, pixels, m[0], m[1], m[2]);
    bu_free(image, "picture");
    return green;
}

/* Draw (or only read again) until the line shows up. */
static void
watch(struct dm *dmp, const char *name, bool redraw, int what = 0)
{
    char text[256];
    const auto start = std::chrono::steady_clock::now();
    draw_any(dmp, what);
    for (int attempt = 1; attempt <= 10; ++attempt) {
	const long green = look(dmp, text, sizeof(text));
	const long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(
	    std::chrono::steady_clock::now() - start).count();
	if (attempt == 1 || green)
	    printf("INFO %s, try %d after %ld ms: %s\n", name, attempt, ms, text);
	if (green) {
	    printf("%s %s: %s\n", attempt == 1 ? "PASS" : "LATE", name,
		attempt == 1 ? "first frame" : "not on the first try");
	    return;
	}
	std::this_thread::sleep_for(std::chrono::milliseconds(50));
	tcl("update");
	if (redraw)
	    draw_any(dmp, what);
    }
    printf("FAIL %s: never showed up: %s\n", name, text);
}

static void
move_away_and_back(struct dm *dmp, const char *pause)
{
    char text[256];
    tcl("set home [wm geometry .first]; wm geometry .first +20000+20000; update");
    (void)look(dmp, text, sizeof(text));
    printf("INFO off the screen: %s\n", text);
    tcl("wm geometry .first $home; raise .first; update");
    tcl(pause);
    tcl("set where \"$home, now [wm geometry .first] mapped [winfo ismapped .first]\"");
    printf("INFO moved back to %s\n", Tcl_GetStringResult(interp));
}

int
main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    bu_setprogname(argv[0]);
    if (argc != 2)
	return 1;
    Tcl_FindExecutable(argv[0]);
    interp = Tcl_CreateInterp();
    script_library("tcl_library", "TCL_LIBRARY", "tcl" TCL_VERSION);
    script_library("tk_library", "TK_LIBRARY", "tk" TK_VERSION);
    if (Tcl_Init(interp) != TCL_OK || Tk_Init(interp) != TCL_OK) {
	printf("FAIL start: %s\n", Tcl_GetStringResult(interp));
	return 1;
    }
    dm_load_plugins();
    tcl("frame .host -width 256 -height 128; pack propagate .host 0; pack .host; wm geometry . +384+384; update");

    struct bview first_view, second_view;
    bv_init(&first_view, NULL);
    bv_init(&second_view, NULL);
    const char *first_args[] = {"attach", "-n", ".first", "-s", "128"};
    struct dm *first = dm_open(&first_view, interp, argv[1], 5, first_args);
    if (!first) {
	printf("FAIL opening %s\n", argv[1]);
	return 1;
    }
    tcl("raise .first; update");
    dm_configure_win(first, 1);
    watch(first, "new window", true);
    watch(first, "second frame", true);
    move_away_and_back(first, "");
    watch(first, "back at once, drawing again", true);
    move_away_and_back(first, "");
    watch(first, "back at once, only reading again", false);
    move_away_and_back(first, "after 300; update");
    watch(first, "back for 0.3 seconds", true);

    const char *second_args[] = {"attach", "-n", ".host.second", "-t", "0", "-s", "128"};
    struct dm *second = dm_open(&second_view, interp, argv[1], 7, second_args);
    if (!second) {
	printf("FAIL opening the embedded display\n");
	return 1;
    }
    tcl("pack .host.second -fill both -expand 1; raise .; update");
    dm_configure_win(second, 1);
    watch(second, "embedded", true);
    tcl(".host configure -width 384 -height 256; update");
    dm_configure_win(second, 1);
    watch(second, "embedded, resized", true);

    struct fb *framebuffer = dm_get_fb(second);
    exercise_framebuffer_contract(framebuffer, dm_get_pixel_width(second), dm_get_pixel_height(second));
    watch(second, "after the framebuffer checks", true);
    exercise_framebuffer_resize_contract(framebuffer, dm_get_pixel_width(second), dm_get_pixel_height(second));
    watch(second, "after the framebuffer resize checks", true);
    exercise_screenshot_contract(second);

    dm_make_current(first);
    const int list = dm_gen_dlists(first, 1);
    dm_begin_dlist(first, list);
    dm_draw_line_2d(first, -0.5, 0, 0.5, 0);
    dm_end_dlist(first);
    const bool deep = !strcmp(argv[1], "togl");
    fastf_t bounds[6] = {-10.0, 10.0, -10.0, 10.0, -10.0, 10.0};
    if (deep) {
	dm_make_current(second);
	dm_set_win_bounds(second, bounds);
	watch(second, "deep line", true, DEEP);
    }
    if (dm_share_dlist(first, second) != BRLCAD_OK)
	printf("FAIL sharing\n");
    if (deep)
	watch(second, "deep line after sharing", true, DEEP);
    watch(second, "shared list", true, list);
    dm_close(first);
    watch(second, "shared list after the first closed", true, list);
    dm_free_dlists(second, list, 1);
    if (dm_share_dlist(second, NULL) != BRLCAD_OK)
	printf("FAIL stopping sharing\n");
    if (deep)
	watch(second, "deep line after stopping sharing", true, DEEP);
    watch(second, "after stopping sharing", true);
    dm_close(second);
    printf("INFO done\n");
    return 0;
}
