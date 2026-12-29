/*
 * warpd - A modal keyboard-driven pointing system.
 *
 * © 2019 Raheman Vaiya (see: LICENSE).
 */

#include "warpd.h"

#ifdef __APPLE__
#define factor 1
#else
#define factor 50
#endif

/* terminal velocity */
#define vt ((float)config_get_int("scroll_max_speed") / factor)
#define v0 ((float)config_get_int("scroll_speed") / factor)
#define da0 ((float)config_get_int("scroll_deceleration") / factor) /* deceleration */
#define a0 ((float)config_get_int("scroll_acceleration") / factor)

static uint64_t last_tick = 0;

/* in scroll units per second. */
static float v = 0;
static float a = 0;
static float d = 0; /* total distance */

static int direction = 0;

static long traveled = 0; /* scroll units emitted. */

void scroll_tick()
{
	int i;
	long steps;
	uint64_t now = get_time_us() / 1000;
	/* Non zero to provide the illusion of continuous scrolling */

	if (last_tick == 0 || (v == 0 && a == 0)) {
		last_tick = now;
		return;
	}

	float t = (float)(now - last_tick); // time elapsed since last tick in ms
	last_tick = now;

	/* Clamp dt to avoid runaway scroll bursts after slow frames or grabs */
	if (t < 0)
		t = 0;
	else if (t > 50)
		t = 50;

	/* distance traveled since the last tick */
	d += v * (t / 1000) + .5 * a * (t / 1000) * (t / 1000);
	v += a * (t / 1000);

	if (v < 0) {
		v = 0;
		a = 0;
		d = 0;
		traveled = 0;
		return;
	}

	if (v >= vt) {
		v = vt;
		a = 0;
	}

	steps = (long)d - traveled;
	if (steps > 1)
		steps = 1;

	for (i = 0; i < steps; i++)
		platform->scroll(direction);

	traveled = (long)d;
	if (steps > 0)
		last_tick = get_time_us() / 1000;
}

void scroll_stop()
{
	v = 0;
	a = 0;
	traveled = 0;
	d = 0;
	last_tick = get_time_us() / 1000;
}

void scroll_decelerate()
{
	a = da0;
}

void scroll_accelerate(int _direction)
{
	direction = _direction;
	a = a0;

	if (v == 0) {
		d = 0;
		traveled = 0;
		v = v0;
		last_tick = get_time_us() / 1000;
	}
}
