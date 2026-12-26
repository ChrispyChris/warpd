/*
 * keyd - A key remapping daemon.
 *
 * © 2019 Raheman Vaiya (see also: LICENSE).
 */
#include <limits.h>
#include <time.h>
#include "wayland.h"

#define UNIMPLEMENTED { \
	fprintf(stderr, "FATAL: wayland: %s unimplemented\n", __func__); \
	exit(-1);							 \
}

static uint8_t btn_state[3] = {0};

static int drag_active = 0;
static int drag_btn = 0;
static struct screen *drag_start_scr = NULL;
static int drag_start_x = 0;
static int drag_start_y = 0;

static struct {
	const char *name;
	const char *xname;
} normalization_map[] = {
	{"esc", "Escape"},
	{",", "comma"},
	{".", "period"},
	{"-", "minus"},
	{"/", "slash"},
	{";", "semicolon"},
	{"$", "dollar"},
	{"backspace", "BackSpace"},
};

struct ptr ptr = {0};

/* Input */

uint8_t way_input_lookup_code(const char *name, int *shifted)
{
	size_t i;

	for (i = 0; i < sizeof normalization_map / sizeof normalization_map[0]; i++)
		if (!strcmp(normalization_map[i].name, name))
			name = normalization_map[i].xname;

	for (i = 0; i < 256; i++)
		if (!strcmp(keymap[i].name, name)) {
			*shifted = 0;
			return i;
		} else if (!strcmp(keymap[i].shifted_name, name)) {
			*shifted = 1;
			return i;
		}

	return 0;
}

const char *way_input_lookup_name(uint8_t code, int shifted)
{
	size_t i;
	const char *name = NULL;

	if (shifted && keymap[code].shifted_name[0])
		name = keymap[code].shifted_name;
	else if (!shifted && keymap[code].name[0])
		name = keymap[code].name;
	
	for (i = 0; i < sizeof normalization_map / sizeof normalization_map[0]; i++)
		if (name && !strcmp(normalization_map[i].xname, name))
			name = normalization_map[i].name;

	return name;
}

static uint32_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void get_virtual_bounds(int *out_minx, int *out_miny, int *out_w, int *out_h)
{
	size_t i;
	int maxx = INT_MIN;
	int maxy = INT_MIN;
	int minx = INT_MAX;
	int miny = INT_MAX;

	for (i = 0; i < nr_screens; i++) {
		int sx = screens[i].x + screens[i].w;
		int sy = screens[i].y + screens[i].h;

		if (screens[i].y < miny)
			miny = screens[i].y;
		if (screens[i].x < minx)
			minx = screens[i].x;

		if (sy > maxy)
			maxy = sy;
		if (sx > maxx)
			maxx = sx;
	}

	*out_minx = minx;
	*out_miny = miny;
	*out_w = maxx - minx;
	*out_h = maxy - miny;
}

static void send_motion_global(int gx, int gy, int extent_w, int extent_h)
{
	zwlr_virtual_pointer_v1_motion_absolute(wl.ptr, now_ms(),
						gx, gy, extent_w, extent_h);
	zwlr_virtual_pointer_v1_frame(wl.ptr);
}

void way_mouse_move(struct screen *scr, int x, int y)
{
	int minx, miny, extent_w, extent_h;

	ptr.x = x;
	ptr.y = y;
	ptr.scr = scr;

	get_virtual_bounds(&minx, &miny, &extent_w, &extent_h);

	/*
	 * Virtual pointer space always begins at 0,0, while global compositor
	 * space may have a negative real origin :/.
	 */
	send_motion_global(x + scr->x - minx, y + scr->y - miny, extent_w, extent_h);
	wl_display_flush(wl.dpy);
}

#define normalize_btn(btn) \
	switch (btn) { \
		case 1: btn = 272;break; \
		case 2: btn = 274;break; \
		case 3: btn = 273;break; \
	}

/*
 * On Wayland/Hyprland, an exclusive keyboard-grab layer surface steals pointer
 * focus from underlying windows, which cancels any held mouse button as soon as
 * keyboard grab is restored. Defer the actual button-down/motion/button-up
 * sequence until way_mouse_up so the entire drag executes uninterrupted while
 * the keyboard surface is ungrabbed.
 */
void way_mouse_down(int btn)
{
	assert(btn >= 1 && btn <= (int)(sizeof btn_state / sizeof btn_state[0]));
	drag_active = 1;
	drag_btn = btn;
	drag_start_scr = ptr.scr;
	drag_start_x = ptr.x;
	drag_start_y = ptr.y;
}

void way_mouse_up(int btn)
{
	int was_grabbed;
	int minx, miny, extent_w, extent_h;
	int gx1, gy1, gx2, gy2;
	int dx, dy, dist, steps, s;
	struct screen *end_scr;
	int end_x, end_y;

	assert(btn >= 1 && btn <= (int)(sizeof btn_state / sizeof btn_state[0]));
	if (!drag_active || drag_btn != btn || !drag_start_scr || !ptr.scr)
		return;

	drag_active = 0;
	end_scr = ptr.scr;
	end_x = ptr.x;
	end_y = ptr.y;

	get_virtual_bounds(&minx, &miny, &extent_w, &extent_h);
	gx1 = drag_start_x + drag_start_scr->x - minx;
	gy1 = drag_start_y + drag_start_scr->y - miny;
	gx2 = end_x + end_scr->x - minx;
	gy2 = end_y + end_scr->y - miny;

	normalize_btn(btn);
	was_grabbed = way_input_is_grabbed();
	if (was_grabbed)
		way_input_ungrab_keyboard();

	send_motion_global(gx1, gy1, extent_w, extent_h);
	wl_display_roundtrip(wl.dpy);
	usleep(10000);

	zwlr_virtual_pointer_v1_button(wl.ptr, now_ms(), btn, 1);
	zwlr_virtual_pointer_v1_frame(wl.ptr);
	wl_display_roundtrip(wl.dpy);
	usleep(10000);

	dx = gx2 - gx1;
	dy = gy2 - gy1;
	dist = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
	if (dist > 0) {
		steps = dist / 8;
		if (steps < 8)
			steps = 8;
		if (steps > 40)
			steps = 40;

		for (s = 1; s <= steps; s++) {
			int cur_x = gx1 + (dx * s) / steps;
			int cur_y = gy1 + (dy * s) / steps;
			send_motion_global(cur_x, cur_y, extent_w, extent_h);
			wl_display_roundtrip(wl.dpy);
			usleep(4000);
		}
		usleep(10000);
	}

	zwlr_virtual_pointer_v1_button(wl.ptr, now_ms(), btn, 0);
	zwlr_virtual_pointer_v1_frame(wl.ptr);
	wl_display_roundtrip(wl.dpy);

	ptr.scr = end_scr;
	ptr.x = end_x;
	ptr.y = end_y;

	if (was_grabbed)
		way_input_grab_keyboard();
}

void way_mouse_click(int btn)
{
	uint32_t t = now_ms();
	int was_grabbed = way_input_is_grabbed();
	normalize_btn(btn);

	if (was_grabbed)
		way_input_ungrab_keyboard();

	zwlr_virtual_pointer_v1_button(wl.ptr, t, btn, 1);
	zwlr_virtual_pointer_v1_frame(wl.ptr);
	wl_display_roundtrip(wl.dpy);

	usleep(10000);

	zwlr_virtual_pointer_v1_button(wl.ptr, now_ms(), btn, 0);
	zwlr_virtual_pointer_v1_frame(wl.ptr);
	wl_display_roundtrip(wl.dpy);

	if (was_grabbed)
		way_input_grab_keyboard();
}

void way_mouse_get_position(struct screen **scr, int *x, int *y)
{
	if (scr)
		*scr = ptr.scr;
	if (x)
		*x = ptr.x;
	if (y)
		*y = ptr.y;
}

void way_mouse_show()
{
}

void way_mouse_hide()
{
	fprintf(stderr, "wayland: mouse hiding not implemented\n");
}

void way_scroll(int direction)
{
	int was_grabbed = way_input_is_grabbed();
	//TODO: add horizontal scroll
	direction = direction == SCROLL_DOWN ? 1 : -1;

	if (was_grabbed)
		way_input_ungrab_keyboard();

	zwlr_virtual_pointer_v1_axis_source(wl.ptr, WL_POINTER_AXIS_SOURCE_WHEEL);
	zwlr_virtual_pointer_v1_axis_discrete(wl.ptr, now_ms(), 0,
					      wl_fixed_from_int(15*direction),
					      direction);

	zwlr_virtual_pointer_v1_frame(wl.ptr);
	wl_display_roundtrip(wl.dpy);

	if (was_grabbed)
		way_input_grab_keyboard();
}

void way_copy_selection() { UNIMPLEMENTED }
struct input_event *way_input_wait(struct input_event *events, size_t sz) { UNIMPLEMENTED }

void way_screen_list(struct screen *scr[MAX_SCREENS], size_t *n)
{
	size_t i;
	for (i = 0; i < nr_screens; i++)
		scr[i] = &screens[i];

	*n = nr_screens;
}

void way_monitor_file(const char *path) { UNIMPLEMENTED }

void way_commit()
{
	wl_display_flush(wl.dpy);
}

static void cleanup()
{
	if (btn_state[0])
		zwlr_virtual_pointer_v1_button(wl.ptr, 0, 272, 0);
	if (btn_state[1])
		zwlr_virtual_pointer_v1_button(wl.ptr, 0, 274, 0);
	if (btn_state[2])
		zwlr_virtual_pointer_v1_button(wl.ptr, 0, 273, 0);
	wl_display_flush(wl.dpy);
}

void wayland_init(struct platform *platform)
{
	way_init();

	platform->monitor_file = way_monitor_file;

	atexit(cleanup);

	platform->commit = way_commit;
	platform->copy_selection = way_copy_selection;
	platform->hint_draw = way_hint_draw;
	platform->init_hint = way_init_hint;
	platform->input_grab_keyboard = way_input_grab_keyboard;
	platform->input_lookup_code = way_input_lookup_code;
	platform->input_lookup_name = way_input_lookup_name;
	platform->input_next_event = way_input_next_event;
	platform->input_ungrab_keyboard = way_input_ungrab_keyboard;
	platform->input_wait = way_input_wait;
	platform->mouse_click = way_mouse_click;
	platform->mouse_down = way_mouse_down;
	platform->mouse_get_position = way_mouse_get_position;
	platform->mouse_hide = way_mouse_hide;
	platform->mouse_move = way_mouse_move;
	platform->mouse_show = way_mouse_show;
	platform->mouse_up = way_mouse_up;
	platform->screen_clear = way_screen_clear;
	platform->screen_draw_box = way_screen_draw_box;
	platform->screen_get_dimensions = way_screen_get_dimensions;
	platform->screen_list = way_screen_list;
	platform->scroll = way_scroll;
}
