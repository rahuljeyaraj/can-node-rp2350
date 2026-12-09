/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The node's logic. node.h describes the interface and docs/frames.md the
 * frames.
 *
 * The ring light answers every LIGHT_CMD with a LIGHT_STATE at once, so
 * the sender sees the state the node took, and repeats LIGHT_STATE every
 * state_ms, so a sender that starts later learns it too.
 *
 * The lanes are the node's half of a strip of two grids side by side.
 * The incoming lane moves one column for each LANE_T1S frame, so it moves
 * in step with the T1S node's grid. The outgoing lane moves one column
 * every lane_ms: the next column of a wave enters at the far edge, and
 * the column that leaves at the T1S node's edge goes out as LANE_CAN, for
 * the T1S node to take in.
 */

#include <string.h>

#include "node.h"

/*
 * The outgoing lane is a train of waves. A wave is one colour over
 * NODE_GRID columns, one grid's width, that grows bright and fades again,
 * so one colour is seen moving from one grid to the other. Column i of a
 * wave has the brightness of a raised cosine,
 * 255 * (0.5 - 0.5 * cos(2 * pi * (i + 0.5) / 8)), rounded.
 */
static const uint8_t wave[] = { 10, 79, 176, 245, 245, 176, 79, 10 };
_Static_assert(sizeof(wave) == NODE_GRID, "one wave is one grid wide");

/*
 * The waves' colours. Each wave takes one of them at random, never the
 * colour of the wave before, so the two nodes' lanes do not show the same
 * order. None is red, orange or pink: red is the colour of the gateway's
 * substitute frame, so a red column always means a source went quiet.
 * Yellow has less green than red, as a WS2812's green looks brighter than
 * its red.
 */
static const struct rgb palette[] = {
	{ 0, 255, 0 },	 /* green */
	{ 0, 255, 255 }, /* cyan */
	{ 0, 0, 255 },	 /* blue */
	{ 96, 0, 255 },	 /* violet */
	{ 192, 0, 255 }, /* purple */
	{ 255, 200, 0 }, /* yellow */
};
#define PALETTE_N (sizeof(palette) / sizeof(palette[0]))

static const struct rgb off = { 0, 0, 0 };

/*
 * The next number of the generator that picks the waves' colours, a
 * 32-bit xorshift generator with the shifts 13, 17 and 5 (Marsaglia,
 * "Xorshift RNGs", 2003). conf.seed starts it, so the firmware gives it a
 * number from the chip's random number generator and the host tests a
 * fixed one.
 */
static uint32_t
next_rand(struct node *n)
{
	uint32_t x;

	x = n->rand;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	n->rand = x;
	return (x);
}

/* Starts a new wave, in a colour picked at random from the other five. */
static void
new_wave(struct node *n)
{
	uint32_t other;

	other = 1 + next_rand(n) % (PALETTE_N - 1);
	n->out_wave = (uint8_t)((n->out_wave + other) % PALETTE_N);
	n->out_step = 0;
}

bool
node_due(uint32_t now, uint32_t when)
{
	return ((int32_t)(now - when) >= 0);
}

/* The next time of a timer with this period; if the node fell behind,
 * one period from now, so missed steps are not made up in a burst. */
static uint32_t
next_time(uint32_t now, uint32_t when, uint32_t period)
{
	when += period;
	if (node_due(now, when))
		when = now + period;
	return (when);
}

/* Scales a channel so that 255 becomes level. */
static uint8_t
dim(uint8_t v, uint8_t level)
{
	return ((uint8_t)((v * level + 127) / 255));
}

/*
 * The colour of the next new column of the outgoing lane: the next column
 * of the wave that enters, or the first column of the next wave.
 */
static struct rgb
new_colour(struct node *n)
{
	struct rgb c;
	uint8_t level;

	c = palette[n->out_wave];
	level = wave[n->out_step];
	if (++n->out_step == NODE_GRID)
		new_wave(n);
	return (
	    (struct rgb) { dim(c.r, level), dim(c.g, level), dim(c.b, level) });
}

static bool
same(struct rgb a, struct rgb b)
{
	return (a.r == b.r && a.g == b.g && a.b == b.b);
}

/* Moves a lane one column on and puts c at the entry edge. Returns the
 * column that left at the other edge. */
static struct rgb
shift_in(struct rgb lane[NODE_GRID], struct rgb c)
{
	struct rgb gone;

	gone = lane[NODE_GRID - 1];
	memmove(&lane[1], &lane[0], (NODE_GRID - 1) * sizeof(lane[0]));
	lane[0] = c;
	return (gone);
}

static void
lanes_clear(struct node *n)
{
	for (int i = 0; i < NODE_GRID; i++) {
		n->in[i] = off;
		n->out[i] = off;
	}
	n->in_seq_ok = false;
	n->sub = false;
	n->out_now = false;
	/* A wave cut short is not finished later. The next is another one. */
	if (n->out_step != 0)
		new_wave(n);
}

void
node_init(struct node *n, const struct node_conf *conf, uint32_t now)
{
	memset(n, 0, sizeof(*n));
	n->conf = *conf;
	n->light_rgb = conf->light_rgb;
	n->light_cause = NODE_CAUSE_START;
	n->state_now = true;
	n->next_state_ms = now + conf->state_ms;
	n->btn_since = now;
	/* A xorshift generator started at 0 stays at 0. */
	n->rand = conf->seed != 0 ? conf->seed : 1;
	n->out_wave = (uint8_t)(next_rand(n) % PALETTE_N);
	lanes_clear(n);
	n->dirty = true;
}

static void
light_set(struct node *n, bool on, struct rgb c, uint8_t cause)
{
	if (on != n->light_on || !same(c, n->light_rgb)) {
		n->light_on = on;
		n->light_rgb = c;
		n->events |= NODE_EV_LIGHT;
		n->dirty = true;
	}
	n->light_cause = cause;
	n->state_now = true;
}

static void
light_cmd(struct node *n, const struct frame *f)
{
	struct rgb c;

	if (f->len < LIGHT_CMD_LEN || f->data[0] > 1) {
		n->stats.bad++;
		n->events |= NODE_EV_BAD;
		return;
	}
	n->stats.light_cmds++;
	/* Off keeps the colour, for the button to turn the light back on. */
	c = n->light_rgb;
	if (f->data[0] == 1)
		c = (struct rgb) { f->data[1], f->data[2], f->data[3] };
	light_set(n, f->data[0] == 1, c, NODE_CAUSE_CMD);
}

static void
lane_cmd(struct node *n, uint32_t now, const struct frame *f)
{
	bool run;

	if (f->len < LANE_CMD_LEN || f->data[0] > 1) {
		n->stats.bad++;
		n->events |= NODE_EV_BAD;
		return;
	}
	n->stats.lane_cmds++;
	run = f->data[0] == 1;
	/* A repeated command changes nothing, so a sender may repeat it. */
	if (run == n->lanes_on)
		return;
	n->lanes_on = run;
	lanes_clear(n);
	n->next_out_ms = now;
	n->events |= run ? NODE_EV_LANES_ON : NODE_EV_LANES_OFF;
	n->dirty = true;
}

static void
lane_in(struct node *n, uint32_t now, const struct frame *f)
{
	struct rgb c;
	uint8_t seq;

	if (!n->lanes_on) {
		n->stats.lane_idle++;
		return;
	}
	if (f->len < LANE_LEN) {
		n->stats.bad++;
		n->events |= NODE_EV_BAD;
		return;
	}
	c = (struct rgb) { f->data[LANE_RGB], f->data[LANE_RGB + 1],
		f->data[LANE_RGB + 2] };

	if ((f->data[LANE_FLAGS] & LANE_SUBSTITUTE) != 0) {
		/*
		 * The gateway sends its timeout frame once. The lane goes on
		 * filling with it, one column per lane_ms, as if the frames
		 * still came, until a real column arrives.
		 */
		n->stats.substitutes++;
		if (!n->sub)
			n->events |= NODE_EV_SUB_ON;
		n->sub = true;
		n->sub_rgb = c;
		n->next_sub_ms = now + n->conf.lane_ms;
		n->in_seq_ok = false;
		(void)shift_in(n->in, c);
		n->dirty = true;
		return;
	}

	if (n->sub) {
		n->sub = false;
		n->events |= NODE_EV_SUB_OFF;
	}
	seq = f->data[LANE_SEQ];
	if (n->in_seq_ok && seq != n->in_seq)
		n->stats.lane_lost += (uint8_t)(seq - n->in_seq);
	n->in_seq = (uint8_t)(seq + 1);
	n->in_seq_ok = true;
	n->stats.lane_in++;
	(void)shift_in(n->in, c);
	n->dirty = true;
}

void
node_rx(struct node *n, uint32_t now, const struct frame *f)
{
	if (f->ext) {
		n->stats.other++;
		return;
	}
	switch (f->id) {
	case FRAME_LIGHT_CMD:
		light_cmd(n, f);
		break;
	case FRAME_LANE_CMD:
		lane_cmd(n, now, f);
		break;
	case FRAME_LANE_T1S:
		lane_in(n, now, f);
		break;
	default:
		n->stats.other++;
		break;
	}
}

void
node_button(struct node *n, uint32_t now, bool down)
{
	if (down != n->btn_raw) {
		n->btn_raw = down;
		n->btn_since = now;
		return;
	}
	if (down == n->btn_down || now - n->btn_since < n->conf.debounce_ms)
		return;
	n->btn_down = down;
	if (!down)
		return;
	n->stats.presses++;
	n->events |= NODE_EV_PRESS;
	light_set(n, !n->light_on, n->light_rgb, NODE_CAUSE_BUTTON);
}

void
node_tick(struct node *n, uint32_t now)
{
	if (node_due(now, n->next_state_ms)) {
		n->next_state_ms = next_time(now, n->next_state_ms,
		    n->conf.state_ms);
		n->state_now = true;
	}
	if (!n->lanes_on)
		return;
	if (node_due(now, n->next_out_ms)) {
		n->next_out_ms = next_time(now, n->next_out_ms,
		    n->conf.lane_ms);
		n->out_rgb = shift_in(n->out, new_colour(n));
		n->out_now = true;
		n->dirty = true;
	}
	if (n->sub && node_due(now, n->next_sub_ms)) {
		n->next_sub_ms = next_time(now, n->next_sub_ms,
		    n->conf.lane_ms);
		(void)shift_in(n->in, n->sub_rgb);
		n->dirty = true;
	}
}

bool
node_tx(struct node *n, struct frame *f)
{
	memset(f, 0, sizeof(*f));
	if (n->state_now) {
		n->state_now = false;
		f->id = FRAME_LIGHT_STATE;
		f->len = LIGHT_STATE_LEN;
		f->data[0] = n->light_on ? 1 : 0;
		f->data[1] = n->light_rgb.r;
		f->data[2] = n->light_rgb.g;
		f->data[3] = n->light_rgb.b;
		f->data[4] = n->light_cause;
		return (true);
	}
	if (n->out_now) {
		n->out_now = false;
		f->id = FRAME_LANE_CAN;
		f->len = LANE_LEN;
		f->data[LANE_FLAGS] = 0;
		f->data[LANE_SEQ] = n->out_seq++;
		f->data[LANE_RGB] = n->out_rgb.r;
		f->data[LANE_RGB + 1] = n->out_rgb.g;
		f->data[LANE_RGB + 2] = n->out_rgb.b;
		n->stats.lane_out++;
		return (true);
	}
	return (false);
}

bool
node_dirty(struct node *n)
{
	bool d;

	d = n->dirty;
	n->dirty = false;
	return (d);
}

void
node_render(const struct node *n, struct rgb ring[NODE_RING],
    struct rgb grid[NODE_GRID][NODE_GRID])
{
	int x_in, x_out;

	for (int i = 0; i < NODE_RING; i++)
		ring[i] = n->light_on ? n->light_rgb : off;
	for (int y = 0; y < NODE_GRID; y++)
		for (int x = 0; x < NODE_GRID; x++)
			grid[y][x] = off;
	if (!n->lanes_on)
		return;
	/*
	 * The incoming lane enters at the T1S node's edge and the outgoing
	 * lane leaves there, so the two run in opposite directions.
	 */
	for (int p = 0; p < NODE_GRID; p++) {
		x_in = n->conf.t1s_left ? p : NODE_GRID - 1 - p;
		x_out = NODE_GRID - 1 - x_in;
		for (int r = 0; r < NODE_LANE_ROWS; r++) {
			grid[r][x_in] = n->in[p];
			grid[NODE_GRID - NODE_LANE_ROWS + r][x_out] = n->out[p];
		}
	}
}

uint32_t
node_events(struct node *n)
{
	uint32_t ev;

	ev = n->events;
	n->events = 0;
	return (ev);
}
