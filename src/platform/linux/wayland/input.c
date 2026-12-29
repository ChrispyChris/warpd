/*
 * keyd - A key remapping daemon.
 *
 * © 2019 Raheman Vaiya (see also: LICENSE).
 */
#include <errno.h>
#include "wayland.h"

static struct input_event input_queue[32];
static size_t input_queue_sz;

static uint8_t x_active_mods = 0;

static xkb_mod_index_t mod_ctrl = XKB_MOD_INVALID;
static xkb_mod_index_t mod_shift = XKB_MOD_INVALID;
static xkb_mod_index_t mod_alt = XKB_MOD_INVALID;
static xkb_mod_index_t mod_logo = XKB_MOD_INVALID;

static void noop() {}
struct keymap_entry keymap[256] = {0};

static void update_mods(uint8_t code, uint8_t pressed)
{
	const char *name = way_input_lookup_name(code, 0);

	if (!name)
		return;

	if (strstr(name, "Control") == name) {
		if (pressed)
			x_active_mods |= PLATFORM_MOD_CONTROL;
		else
			x_active_mods &= ~PLATFORM_MOD_CONTROL;
	}

	if (strstr(name, "Shift") == name) {
		if (pressed)
			x_active_mods |= PLATFORM_MOD_SHIFT;
		else
			x_active_mods &= ~PLATFORM_MOD_SHIFT;
	}

	if (strstr(name, "Super") == name) {
		if (pressed)
			x_active_mods |= PLATFORM_MOD_META;
		else
			x_active_mods &= ~PLATFORM_MOD_META;
	}

	if (strstr(name, "Alt") == name) {
		if (pressed)
			x_active_mods |= PLATFORM_MOD_ALT;
		else
			x_active_mods &= ~PLATFORM_MOD_ALT;
	}
}

static uint8_t key_down[256];

static void handle_key(void *data,
		       struct wl_keyboard *wl_keyboard,
		       uint32_t serial,
		       uint32_t time, uint32_t code, uint32_t state)
{
	struct input_event *ev;

	if (code >= 256)
		return;

	key_down[code] = state ? 1 : 0;
	update_mods(code, state);

	if (input_queue_sz >= sizeof(input_queue) / sizeof(input_queue[0]))
		return;

	ev = &input_queue[input_queue_sz++];
	ev->code = (uint8_t)code;
	ev->pressed = state;
	ev->mods = x_active_mods;
}

static void handle_keymap(void *data,
			  struct wl_keyboard *wl_keyboard,
			  uint32_t format, int32_t fd, uint32_t size)
{
	size_t i;
	char *buf;
	struct xkb_context *ctx;
	struct xkb_keymap *xkbmap;
	struct xkb_state *xkbstate;

	assert(format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1);

	buf = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
	assert(buf != MAP_FAILED);

	ctx = xkb_context_new(0);
	assert(ctx);

	xkbmap = xkb_keymap_new_from_string(ctx, buf, XKB_KEYMAP_FORMAT_TEXT_V1, 0);
	munmap(buf, size);
	close(fd);

	assert(xkbmap);
	mod_ctrl = xkb_keymap_mod_get_index(xkbmap, XKB_MOD_NAME_CTRL);
	mod_shift = xkb_keymap_mod_get_index(xkbmap, XKB_MOD_NAME_SHIFT);
	mod_alt = xkb_keymap_mod_get_index(xkbmap, XKB_MOD_NAME_ALT);
	mod_logo = xkb_keymap_mod_get_index(xkbmap, XKB_MOD_NAME_LOGO);

	xkbstate = xkb_state_new(xkbmap);
	assert(xkbstate);

	for (i = 0; i < 248; i++) {
		const xkb_keysym_t *syms;
		if (xkb_keymap_key_get_syms_by_level(xkbmap, i+8,
						     xkb_state_key_get_layout(xkbstate, i+8),
						     0, &syms)) {
			xkb_keysym_get_name(syms[0], keymap[i].name, sizeof keymap[i].name);
		}

		if (xkb_keymap_key_get_syms_by_level(xkbmap, i+8,
						     xkb_state_key_get_layout(xkbstate, i+8),
						     1,
						     &syms)) {
			xkb_keysym_get_name(syms[0], keymap[i].shifted_name, sizeof keymap[i].shifted_name);
		}
	}
	xkb_state_unref(xkbstate);
	xkb_keymap_unref(xkbmap);
	xkb_context_unref(ctx);
}

static int input_grabbed = 0;
static void handle_enter(void *data,
			 struct wl_keyboard *wl_keyboard,
			 uint32_t serial,
			 struct wl_surface *surface,
			 struct wl_array *keys)
{
	uint8_t still_down[256] = {0};
	uint32_t *k;
	size_t i;

	wl_array_for_each(k, keys) {
		if (*k < 256)
			still_down[*k] = 1;
	}

	for (i = 0; i < 256; i++) {
		if (key_down[i] && !still_down[i] &&
		    input_queue_sz < sizeof(input_queue) / sizeof(input_queue[0])) {
			struct input_event *ev = &input_queue[input_queue_sz++];
			key_down[i] = 0;
			update_mods(i, 0);
			ev->code = i;
			ev->pressed = 0;
			ev->mods = x_active_mods;
		}
	}

	input_grabbed = 1;
}

static void handle_leave(void *data,
			 struct wl_keyboard *wl_keyboard,
			 uint32_t serial,
			 struct wl_surface *surface)
{
	input_grabbed = 0;
}


static void handle_modifiers(void *data,
			     struct wl_keyboard *wl_keyboard,
			     uint32_t serial,
			     uint32_t mods_depressed,
			     uint32_t mods_latched,
			     uint32_t mods_locked,
			     uint32_t group)
{
	uint32_t active = mods_depressed | mods_latched;
	x_active_mods = 0;

	if (mod_ctrl != XKB_MOD_INVALID && (active & (1u << mod_ctrl)))
		x_active_mods |= PLATFORM_MOD_CONTROL;
	if (mod_shift != XKB_MOD_INVALID && (active & (1u << mod_shift)))
		x_active_mods |= PLATFORM_MOD_SHIFT;
	if (mod_alt != XKB_MOD_INVALID && (active & (1u << mod_alt)))
		x_active_mods |= PLATFORM_MOD_ALT;
	if (mod_logo != XKB_MOD_INVALID && (active & (1u << mod_logo)))
		x_active_mods |= PLATFORM_MOD_META;
}

static struct wl_keyboard_listener wl_keyboard_listener = {
	.key = handle_key,
	.keymap = handle_keymap,
	.enter = handle_enter,
	.leave = handle_leave,
	.modifiers = handle_modifiers,
	.repeat_info = noop,
};

static struct surface *input_surface = NULL;
/*
 * *Note*: Wayland does not allow for global input handlers.
 * Input events can only be captured by a focused window :(.
 */
void way_input_grab_keyboard()
{
	input_surface = create_surface(&screens[0], 0, 0, 1, 1, 1);
	surface_set_clickthrough(input_surface);

	wl_display_flush(wl.dpy);
	input_grabbed = 0;
	while (!input_grabbed) {
		struct pollfd pfd = { .fd = wl_display_get_fd(wl.dpy), .events = POLLIN };
		int prc;

		while (wl_display_prepare_read(wl.dpy) != 0) {
			if (wl_display_dispatch_pending(wl.dpy) < 0)
				goto grab_err;
		}
		if (input_grabbed) {
			wl_display_cancel_read(wl.dpy);
			break;
		}
		if (wl_display_flush(wl.dpy) < 0 && errno != EAGAIN) {
			wl_display_cancel_read(wl.dpy);
			goto grab_err;
		}

		prc = poll(&pfd, 1, 1000);
		if (prc <= 0) {
			wl_display_cancel_read(wl.dpy);
			if (prc < 0 && errno == EINTR)
				continue;
			goto grab_err;
		}
		if (wl_display_read_events(wl.dpy) < 0 ||
		    wl_display_dispatch_pending(wl.dpy) < 0)
			goto grab_err;
	}
	return;

grab_err:
	fprintf(stderr, "wayland: failed to acquire keyboard grab\n");
	destroy_surface(input_surface);
	input_surface = NULL;
	exit(1);
}

void way_input_ungrab_keyboard()
{
	destroy_surface(input_surface);
	input_surface = NULL;
	wl_display_roundtrip(wl.dpy);
	input_grabbed = 0;
}

int way_input_is_grabbed()
{
	return input_surface != NULL;
}


struct input_event *way_input_next_event(int timeout)
{
	static struct input_event ev;

	struct pollfd pfds[] = {
		{ .fd = wl_display_get_fd(wl.dpy), .events = POLLIN },
	};

	while (1) {
		int prc;

		if (wl_display_flush(wl.dpy) < 0 && errno != EAGAIN) {
			fprintf(stderr, "wayland: display flush error\n");
			if (input_surface) {
				destroy_surface(input_surface);
				input_surface = NULL;
			}
			exit(1);
		}

		if (wl_display_dispatch_pending(wl.dpy) < 0) {
			fprintf(stderr, "wayland: display dispatch_pending error\n");
			if (input_surface) {
				destroy_surface(input_surface);
				input_surface = NULL;
			}
			exit(1);
		}

		if (input_queue_sz) {
			input_queue_sz--;
			ev = input_queue[0];
			memcpy(input_queue, input_queue+1, sizeof(struct input_event)*input_queue_sz);

			return &ev;
		}

		prc = poll(pfds, sizeof pfds / sizeof pfds[0], timeout ? timeout : -1);
		if (prc == 0)
			return NULL;
		if (prc < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "wayland: poll error: %s\n", strerror(errno));
			if (input_surface) {
				destroy_surface(input_surface);
				input_surface = NULL;
			}
			exit(1);
		}

		if (wl_display_dispatch(wl.dpy) < 0) {
			fprintf(stderr, "wayland: display dispatch error\n");
			if (input_surface) {
				destroy_surface(input_surface);
				input_surface = NULL;
			}
			exit(1);
		}
	}
}

void init_input()
{
	wl_keyboard_add_listener(wl_seat_get_keyboard(wl.seat), &wl_keyboard_listener, NULL);
}
