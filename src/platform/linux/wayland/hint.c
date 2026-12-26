/*
 * keyd - A key remapping daemon.
 *
 * © 2019 Raheman Vaiya (see also: LICENSE).
 */
#include "wayland.h"

static char bgcolor[16];
static char fgcolor[16];
static uint8_t bg_r, bg_g, bg_b, bg_a;
static uint8_t fg_r, fg_g, fg_b, fg_a;
static const char *font_family;

static int cached_w = -1;
static int cached_h = -1;
static int cached_ptsz = -1;
static const char *cached_font = NULL;

static int calculate_font_size(cairo_t *cr, int w, int h)
{
	cairo_text_extents_t extents;

	if (cached_w == w && cached_h == h && cached_font == font_family && cached_ptsz > 0)
		return cached_ptsz;

	int lo = 1;
	int hi = 100;
	int best = 1;

	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		cairo_set_font_size(cr, mid);
		cairo_text_extents(cr, "WW", &extents);
		if (extents.height <= h && extents.width <= w) {
			best = mid;
			lo = mid + 1;
		} else {
			hi = mid - 1;
		}
	}

	cached_w = w;
	cached_h = h;
	cached_font = font_family;
	cached_ptsz = best;

	return best;
}

static void cairo_draw_text(cairo_t *cr, const char *s, int x, int y, int w, int h)
{
	cairo_text_extents_t extents;
	cairo_text_extents(cr, s, &extents);

	cairo_move_to(cr, x + (w-extents.width)/2, y-extents.y_bearing + (h-extents.height)/2);
	cairo_show_text(cr, s);
}

void way_hint_draw(struct screen *scr, struct hint *hints, size_t n)
{
	size_t i;
	int cur_w = -1, cur_h = -1;

	cairo_t *cr = scr->cr;

	if (scr->hints)
		destroy_surface(scr->hints);

	cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
	cairo_set_source_rgba(cr, 0, 0, 0, 0);
	cairo_paint(cr);
	cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

	cairo_set_source_rgba(cr, bg_r / 255.0, bg_g / 255.0, bg_b / 255.0,
			      bg_a / 255.0);
	for (i = 0; i < n; i++)
		cairo_rectangle(cr, hints[i].x, hints[i].y, hints[i].w, hints[i].h);
	cairo_fill(cr);

	cairo_select_font_face(cr,
			       font_family,
			       CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
	cairo_set_source_rgba(cr, fg_r / 255.0, fg_g / 255.0, fg_b / 255.0,
			      fg_a / 255.0);

	for (i = 0; i < n; i++) {
		if (hints[i].w != cur_w || hints[i].h != cur_h) {
			cur_w = hints[i].w;
			cur_h = hints[i].h;
			cairo_set_font_size(cr, calculate_font_size(cr, cur_w, cur_h));
		}

		cairo_draw_text(cr, hints[i].label, hints[i].x, hints[i].y,
				hints[i].w, hints[i].h);
	}

	scr->hints = create_surface(scr, 0, 0, scr->w, scr->h, 0);
	surface_set_clickthrough(scr->hints);
}

void way_init_hint(const char *bg, const char *fg, int border_radius, const char *font)
{
	strncpy(bgcolor, bg, sizeof bgcolor);
	strncpy(fgcolor, fg, sizeof fgcolor);
	way_hex_to_rgba(bgcolor, &bg_r, &bg_g, &bg_b, &bg_a);
	way_hex_to_rgba(fgcolor, &fg_r, &fg_g, &fg_b, &fg_a);

	//TODO: handle border radius

	font_family = font;
	cached_ptsz = -1;
}
