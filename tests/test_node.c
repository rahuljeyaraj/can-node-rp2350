/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/* Tests of the node's logic: the light, the button and the lanes. */

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "node.h"
#include "t.h"

#define LANE_MS	    125
#define STATE_MS    500
#define DEBOUNCE_MS 20
#define T0	    1000
/* Any fixed seed, so the tests see the same colours on every run. */
#define SEED 0x5c3e9d21u

static const struct rgb black = { 0, 0, 0 };
static const struct rgb red = { 255, 0, 0 };
static const struct rgb teal = { 0, 128, 128 };

static struct node_conf
conf(bool t1s_left)
{
	struct node_conf c;

	memset(&c, 0, sizeof(c));
	c.lane_ms = LANE_MS;
	c.state_ms = STATE_MS;
	c.debounce_ms = DEBOUNCE_MS;
	c.light_rgb = (struct rgb) { 255, 255, 255 };
	c.t1s_left = t1s_left;
	c.seed = SEED;
	return (c);
}

static bool
same(struct rgb a, struct rgb b)
{
	return (a.r == b.r && a.g == b.g && a.b == b.b);
}

/* A node after start-up, with the start-up LIGHT_STATE already taken. */
static void
start_seed(struct node *n, bool t1s_left, uint32_t seed)
{
	struct node_conf c;
	struct frame f;

	c = conf(t1s_left);
	c.seed = seed;
	node_init(n, &c, T0);
	while (node_tx(n, &f))
		;
	(void)node_events(n);
	(void)node_dirty(n);
}

static void
start(struct node *n, bool t1s_left)
{
	start_seed(n, t1s_left, SEED);
}

static struct frame
frame(uint32_t id, uint8_t len, const uint8_t *data)
{
	struct frame f;

	memset(&f, 0, sizeof(f));
	f.id = id;
	f.len = len;
	memcpy(f.data, data, len);
	return (f);
}

static void
light_cmd(struct node *n, uint32_t now, uint8_t on, struct rgb c)
{
	const uint8_t d[] = { on, c.r, c.g, c.b };
	struct frame f;

	f = frame(FRAME_LIGHT_CMD, sizeof(d), d);
	node_rx(n, now, &f);
}

static void
lane_cmd(struct node *n, uint32_t now, uint8_t run)
{
	const uint8_t d[] = { run };
	struct frame f;

	f = frame(FRAME_LANE_CMD, sizeof(d), d);
	node_rx(n, now, &f);
}

static void
lane_t1s(struct node *n, uint32_t now, uint8_t flags, uint8_t seq, struct rgb c)
{
	const uint8_t d[] = { flags, seq, c.r, c.g, c.b };
	struct frame f;

	f = frame(FRAME_LANE_T1S, sizeof(d), d);
	node_rx(n, now, &f);
}

/* Takes the next frame; it must have this identifier. */
static struct frame
take(struct node *n, uint32_t id)
{
	struct frame f;

	CHECK(node_tx(n, &f));
	CHECK(f.id == id);
	return (f);
}

/* Takes the next frame other than the periodic LIGHT_STATE. Returns false
 * when there is none. */
static bool
take_lane(struct node *n, struct frame *f)
{
	while (node_tx(n, f))
		if (f->id != FRAME_LIGHT_STATE)
			return (true);
	return (false);
}

static void
test_start_state(void)
{
	struct node_conf c;
	struct node n;
	struct frame f;

	c = conf(true);
	node_init(&n, &c, T0);
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(!f.ext && !f.fd);
	CHECK(f.len == LIGHT_STATE_LEN);
	CHECK(f.data[0] == 0);
	CHECK(f.data[1] == 255 && f.data[2] == 255 && f.data[3] == 255);
	CHECK(f.data[4] == NODE_CAUSE_START);
	CHECK(!node_tx(&n, &f));
	CHECK(node_dirty(&n));
	CHECK(!node_dirty(&n));
}

/* Every LIGHT_CMD gets a LIGHT_STATE at once, changed or not. */
static void
test_light_cmd(void)
{
	struct rgb ring[NODE_RING], grid[NODE_GRID][NODE_GRID];
	struct node n;
	struct frame f;

	start(&n, true);
	light_cmd(&n, T0 + 1, 1, teal);
	CHECK(n.light_on);
	CHECK(node_events(&n) == NODE_EV_LIGHT);
	CHECK(node_dirty(&n));
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(f.data[0] == 1);
	CHECK(f.data[1] == 0 && f.data[2] == 128 && f.data[3] == 128);
	CHECK(f.data[4] == NODE_CAUSE_CMD);
	CHECK(!node_tx(&n, &f));
	node_render(&n, ring, grid);
	for (int i = 0; i < NODE_RING; i++)
		CHECK(same(ring[i], teal));

	light_cmd(&n, T0 + 2, 1, teal);
	CHECK(node_events(&n) == 0);
	CHECK(!node_dirty(&n));
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(f.data[0] == 1);

	/* Off keeps the colour; its colour bytes are not used. */
	light_cmd(&n, T0 + 3, 0, red);
	CHECK(!n.light_on);
	CHECK(same(n.light_rgb, teal));
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(f.data[0] == 0);
	CHECK(f.data[1] == 0 && f.data[2] == 128 && f.data[3] == 128);
	node_render(&n, ring, grid);
	for (int i = 0; i < NODE_RING; i++)
		CHECK(same(ring[i], black));
}

static void
test_light_cmd_bad(void)
{
	const uint8_t short_cmd[] = { 1, 0, 0 };
	const uint8_t bad_value[] = { 2, 0, 0, 0 };
	struct node n;
	struct frame f;

	start(&n, true);
	f = frame(FRAME_LIGHT_CMD, sizeof(short_cmd), short_cmd);
	node_rx(&n, T0, &f);
	f = frame(FRAME_LIGHT_CMD, sizeof(bad_value), bad_value);
	node_rx(&n, T0, &f);
	CHECK(n.stats.bad == 2);
	CHECK(n.stats.light_cmds == 0);
	CHECK(node_events(&n) == NODE_EV_BAD);
	CHECK(!n.light_on);
	CHECK(!node_tx(&n, &f));
}

static void
test_other_frames(void)
{
	const uint8_t d[] = { 1, 1, 1, 1 };
	struct node n;
	struct frame f;

	start(&n, true);
	f = frame(0x123, sizeof(d), d);
	node_rx(&n, T0, &f);
	/* An extended identifier is never one of ours. */
	f = frame(FRAME_LIGHT_CMD, sizeof(d), d);
	f.ext = true;
	node_rx(&n, T0, &f);
	CHECK(n.stats.other == 2);
	CHECK(!n.light_on);
	CHECK(!node_tx(&n, &f));
}

/* A press turns the light over; bounces and the release do nothing. */
static void
test_button(void)
{
	struct node n;
	struct frame f;
	uint32_t t;

	start(&n, true);
	light_cmd(&n, T0, 1, teal);
	(void)take(&n, FRAME_LIGHT_STATE);
	(void)node_events(&n);

	t = T0 + 100;
	/* A bounce shorter than the debounce time. */
	node_button(&n, t, true);
	node_button(&n, t + DEBOUNCE_MS - 1, false);
	node_button(&n, t + 2 * DEBOUNCE_MS, false);
	CHECK(n.stats.presses == 0);
	CHECK(n.light_on);

	/* A press held long enough. */
	t += 100;
	node_button(&n, t, true);
	node_button(&n, t + DEBOUNCE_MS - 1, true);
	CHECK(n.stats.presses == 0);
	node_button(&n, t + DEBOUNCE_MS, true);
	CHECK(n.stats.presses == 1);
	CHECK(!n.light_on);
	CHECK(node_events(&n) == (NODE_EV_PRESS | NODE_EV_LIGHT));
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(f.data[0] == 0);
	CHECK(f.data[4] == NODE_CAUSE_BUTTON);
	node_button(&n, t + 500, true);
	CHECK(n.stats.presses == 1);

	/* The release. */
	t += 1000;
	node_button(&n, t, false);
	node_button(&n, t + DEBOUNCE_MS, false);
	CHECK(n.stats.presses == 1);
	CHECK(!node_tx(&n, &f));

	/* The next press turns it back on, in the colour it had. */
	t += 100;
	node_button(&n, t, true);
	node_button(&n, t + DEBOUNCE_MS, true);
	CHECK(n.light_on);
	CHECK(same(n.light_rgb, teal));
	f = take(&n, FRAME_LIGHT_STATE);
	CHECK(f.data[0] == 1);
}

/* LIGHT_STATE every state_ms, and no burst after the node fell behind. */
static void
test_state_period(void)
{
	struct node n;
	struct frame f;

	start(&n, true);
	node_tick(&n, T0 + STATE_MS - 1);
	CHECK(!node_tx(&n, &f));
	node_tick(&n, T0 + STATE_MS);
	(void)take(&n, FRAME_LIGHT_STATE);
	CHECK(!node_tx(&n, &f));
	node_tick(&n, T0 + 10 * STATE_MS);
	(void)take(&n, FRAME_LIGHT_STATE);
	node_tick(&n, T0 + 10 * STATE_MS + 1);
	CHECK(!node_tx(&n, &f));
	node_tick(&n, T0 + 11 * STATE_MS);
	(void)take(&n, FRAME_LIGHT_STATE);
}

/* Columns from the T1S node do nothing while the lanes stand still. */
static void
test_lanes_still(void)
{
	struct rgb ring[NODE_RING], grid[NODE_GRID][NODE_GRID];
	struct node n;
	struct frame f;

	start(&n, true);
	lane_t1s(&n, T0, 0, 0, teal);
	lane_t1s(&n, T0, LANE_SUBSTITUTE, 0, red);
	CHECK(n.stats.lane_idle == 2);
	CHECK(!n.sub);
	node_tick(&n, T0 + LANE_MS);
	CHECK(!node_tx(&n, &f));
	node_render(&n, ring, grid);
	for (int y = 0; y < NODE_GRID; y++)
		for (int x = 0; x < NODE_GRID; x++)
			CHECK(same(grid[y][x], black));
}

/*
 * The waves' colours, as README.md lists them: green, cyan, blue, violet,
 * purple and yellow.
 */
static const struct rgb colours[] = {
	{ 0, 255, 0 },	 /* green */
	{ 0, 255, 255 }, /* cyan */
	{ 0, 0, 255 },	 /* blue */
	{ 96, 0, 255 },	 /* violet */
	{ 192, 0, 255 }, /* purple */
	{ 255, 200, 0 }, /* yellow */
};
#define COLOURS (int)(sizeof(colours) / sizeof(colours[0]))
/* The steps of test_lane_out(), eight waves. */
#define STEPS (8 * NODE_GRID)
/* The waves of test_wave_colours(), enough to see each colour often. */
#define WAVES 120

/* Column i of a wave: 255 * (0.5 - 0.5 * cos(2 pi (i + 0.5) / 8)). */
static unsigned
level(int i)
{
	const double pi = acos(-1.0);

	return ((unsigned)lround(
	    255.0 * (0.5 - 0.5 * cos(2.0 * pi * (i + 0.5) / NODE_GRID))));
}

static uint8_t
dim(uint8_t v, unsigned l)
{
	return ((uint8_t)((v * l + 127) / 255));
}

/*
 * The colour whose column i of a wave c is, an index into colours[], or
 * -1 if c is no such column.
 */
static int
colour_of(struct rgb c, int i)
{
	struct rgb k;
	unsigned l;

	l = level(i);
	for (int n = 0; n < COLOURS; n++) {
		k = colours[n];
		k = (struct rgb) { dim(k.r, l), dim(k.g, l), dim(k.b, l) };
		if (same(c, k))
			return (n);
	}
	return (-1);
}

/* The hue of c in degrees, 0 to 360; red is 0. */
static double
hue(struct rgb c)
{
	double r, g, b, max, min, h;

	r = c.r;
	g = c.g;
	b = c.b;
	max = fmax(r, fmax(g, b));
	min = fmin(r, fmin(g, b));
	if (max == min)
		return (0.0);
	if (max == r)
		h = 60.0 * (g - b) / (max - min);
	else if (max == g)
		h = 120.0 + 60.0 * (b - r) / (max - min);
	else
		h = 240.0 + 60.0 * (r - g) / (max - min);
	return (h < 0.0 ? h + 360.0 : h);
}

/* Red, orange or pink, below 45 or above 295 degrees: never in a wave. */
static bool
reddish(struct rgb c)
{
	return (hue(c) < 45.0 || hue(c) > 295.0);
}

/*
 * Each wave grows bright and fades over one grid's width: its brightest
 * channel follows the raised cosine, the same on both sides.
 */
static void
test_wave_shape(void)
{
	static const uint8_t want[] = { 10, 79, 176, 245, 245, 176, 79, 10 };
	struct node n;
	struct rgb c;
	uint8_t top;

	start(&n, true);
	lane_cmd(&n, T0, 1);
	for (int step = 0; step < 2 * NODE_GRID; step++) {
		node_tick(&n, T0 + (uint32_t)step * LANE_MS);
		c = n.out[0];
		top = c.r > c.g ? c.r : c.g;
		top = top > c.b ? top : c.b;
		CHECK(top == want[step % NODE_GRID]);
	}
}

/*
 * The outgoing lane: the next column of a wave enters at the far edge each
 * step, and the column leaving at the T1S node's edge goes out as
 * LANE_CAN, with the colour it had on the grid.
 */
static void
test_lane_out(void)
{
	struct rgb ring[NODE_RING], grid[NODE_GRID][NODE_GRID];
	struct rgb entered[STEPS];
	struct node n;
	struct frame f;
	uint32_t t;
	struct rgb c;
	int k, wave_k;

	start(&n, true);
	t = T0 + 10;
	lane_cmd(&n, t, 1);
	CHECK(n.lanes_on);
	CHECK(node_events(&n) == NODE_EV_LANES_ON);

	wave_k = -1;
	for (int step = 0; step < STEPS; step++) {
		node_tick(&n, t + (uint32_t)step * LANE_MS);
		entered[step] = n.out[0];
		/* Each wave is one colour, another than the wave before. */
		k = colour_of(entered[step], step % NODE_GRID);
		CHECK(k >= 0);
		if (step % NODE_GRID == 0)
			CHECK(k != wave_k);
		else
			CHECK(k == wave_k);
		wave_k = k;
		CHECK(!reddish(entered[step]));
		CHECK(take_lane(&n, &f));
		CHECK(f.id == FRAME_LANE_CAN);
		CHECK(f.len == LANE_LEN && !f.fd);
		CHECK(f.data[LANE_FLAGS] == 0);
		CHECK(f.data[LANE_SEQ] == step);
		c = (struct rgb) { f.data[LANE_RGB], f.data[LANE_RGB + 1],
			f.data[LANE_RGB + 2] };
		/* The lane starts empty, so the first columns out are dark. */
		if (step < NODE_GRID)
			CHECK(same(c, black));
		else
			CHECK(same(c, entered[step - NODE_GRID]));
		CHECK(!take_lane(&n, &f));
	}
	CHECK(n.stats.lane_out == STEPS);

	/* With the T1S node on the left, the outgoing lane enters on the
	 * right, in the bottom rows. */
	node_render(&n, ring, grid);
	for (int r = 0; r < NODE_LANE_ROWS; r++) {
		CHECK(same(grid[NODE_GRID - 1 - r][NODE_GRID - 1],
		    entered[STEPS - 1]));
		CHECK(same(grid[NODE_GRID - 1 - r][0],
		    entered[STEPS - NODE_GRID]));
	}
	/* The middle rows stay dark. */
	for (int y = NODE_LANE_ROWS; y < NODE_GRID - NODE_LANE_ROWS; y++)
		for (int x = 0; x < NODE_GRID; x++)
			CHECK(same(grid[y][x], black));

	/* Started again, the lanes start with the first column of a wave. */
	lane_cmd(&n, t + STEPS * LANE_MS, 0);
	lane_cmd(&n, t + STEPS * LANE_MS, 1);
	node_tick(&n, t + STEPS * LANE_MS);
	CHECK(colour_of(n.out[0], 0) >= 0);
}

/* The colours of the first count waves of lanes started with seed. */
static void
wave_order(uint32_t seed, int k[], int count)
{
	struct node n;
	uint32_t t;

	start_seed(&n, true, seed);
	t = T0;
	lane_cmd(&n, t, 1);
	for (int w = 0; w < count; w++) {
		for (int i = 0; i < NODE_GRID; i++) {
			node_tick(&n, t);
			t += LANE_MS;
		}
		k[w] = colour_of(n.out[0], NODE_GRID - 1);
	}
}

/*
 * The waves take every colour, each about as often as the others, and
 * never the colour of the wave before.
 */
static void
test_wave_colours(void)
{
	int k[WAVES], seen[COLOURS];

	memset(seen, 0, sizeof(seen));
	wave_order(SEED, k, WAVES);
	for (int w = 0; w < WAVES; w++) {
		CHECK(k[w] >= 0);
		if (k[w] < 0)
			return;
		seen[k[w]]++;
		if (w > 0)
			CHECK(k[w] != k[w - 1]);
	}
	/* WAVES / COLOURS of each is the mean. Half of it is plenty. */
	for (int i = 0; i < COLOURS; i++)
		CHECK(seen[i] >= WAVES / COLOURS / 2);
}

/*
 * The seed decides the order: the same seed gives the same colours,
 * another seed other colours. A seed of 0 still gives random colours,
 * not the palette in turn.
 */
static void
test_seeds(void)
{
	enum { N = 16 };
	int a[N], b[N];
	bool in_turn;

	wave_order(SEED, a, N);
	wave_order(SEED, b, N);
	CHECK(memcmp(a, b, sizeof(a)) == 0);
	wave_order(SEED + 1, b, N);
	CHECK(memcmp(a, b, sizeof(a)) != 0);

	wave_order(0, a, N);
	in_turn = true;
	for (int w = 1; w < N; w++) {
		CHECK(a[w] >= 0 && a[w] != a[w - 1]);
		if (a[w] != (a[w - 1] + 1) % COLOURS)
			in_turn = false;
	}
	CHECK(!in_turn);
}

/*
 * Stopped and started again, the lanes never start with the colour of
 * the last wave, whether it was cut short or whole.
 */
static void
test_restart_colour(void)
{
	struct node n;
	uint32_t t;
	int last, k;

	for (uint32_t seed = 1; seed <= 20; seed++) {
		for (int i = 1; i <= NODE_GRID; i++) {
			start_seed(&n, true, seed);
			t = T0;
			lane_cmd(&n, t, 1);
			for (int s = 0; s < i; s++) {
				node_tick(&n, t);
				t += LANE_MS;
			}
			last = colour_of(n.out[0], i - 1);
			lane_cmd(&n, t, 0);
			lane_cmd(&n, t, 1);
			node_tick(&n, t);
			k = colour_of(n.out[0], 0);
			CHECK(last >= 0 && k >= 0);
			CHECK(k != last);
		}
	}
}

/* The incoming lane moves one column per LANE_T1S and counts gaps. */
static void
test_lane_in(void)
{
	struct rgb ring[NODE_RING], grid[NODE_GRID][NODE_GRID];
	const struct rgb a = { 0, 0, 255 }, b = { 0, 255, 0 };
	struct node n;

	start(&n, true);
	lane_cmd(&n, T0, 1);
	lane_t1s(&n, T0 + 1, 0, 7, a);
	lane_t1s(&n, T0 + 2, 0, 8, b);
	CHECK(n.stats.lane_in == 2);
	CHECK(n.stats.lane_lost == 0);
	node_render(&n, ring, grid);
	for (int r = 0; r < NODE_LANE_ROWS; r++) {
		CHECK(same(grid[r][0], b));
		CHECK(same(grid[r][1], a));
		CHECK(same(grid[r][2], black));
	}
	/* Two columns missing. */
	lane_t1s(&n, T0 + 3, 0, 11, a);
	CHECK(n.stats.lane_lost == 2);
	/* The sequence number wraps. */
	lane_t1s(&n, T0 + 4, 0, 12, a);
	n.in_seq = 255;
	lane_t1s(&n, T0 + 5, 0, 255, a);
	lane_t1s(&n, T0 + 6, 0, 0, a);
	CHECK(n.stats.lane_lost == 2);

	/* With the T1S node on the right, the incoming lane enters there. */
	start(&n, false);
	lane_cmd(&n, T0, 1);
	lane_t1s(&n, T0 + 1, 0, 0, a);
	node_render(&n, ring, grid);
	CHECK(same(grid[0][NODE_GRID - 1], a));
	CHECK(same(grid[0][0], black));
}

/*
 * The gateway's substitute frame comes once; the lane goes on filling
 * with it each step until a real column comes.
 */
static void
test_substitute(void)
{
	const struct rgb a = { 0, 0, 255 };
	struct node n;
	uint32_t t;

	start(&n, true);
	t = T0;
	lane_cmd(&n, t, 1);
	lane_t1s(&n, t, 0, 0, a);
	(void)node_events(&n);

	t += 500;
	lane_t1s(&n, t, LANE_SUBSTITUTE, 0, red);
	CHECK(n.sub);
	CHECK(node_events(&n) == NODE_EV_SUB_ON);
	CHECK(same(n.in[0], red));
	CHECK(same(n.in[1], a));
	for (int step = 1; step < NODE_GRID; step++)
		node_tick(&n, t + (uint32_t)step * LANE_MS);
	for (int p = 0; p < NODE_GRID; p++)
		CHECK(same(n.in[p], red));
	CHECK(n.stats.substitutes == 1);
	CHECK(n.stats.lane_in == 1);

	/* A real column ends it; the red moves on with the next ones. */
	t += NODE_GRID * LANE_MS;
	lane_t1s(&n, t, 0, 40, a);
	CHECK(!n.sub);
	CHECK(node_events(&n) == NODE_EV_SUB_OFF);
	CHECK(same(n.in[0], a));
	CHECK(same(n.in[1], red));
	node_tick(&n, t + 4 * LANE_MS);
	CHECK(same(n.in[0], a));
	CHECK(same(n.in[2], red));
	/* The jump in sequence numbers across the gap is not a loss. */
	lane_t1s(&n, t + 5, 0, 41, a);
	CHECK(n.stats.lane_lost == 0);
}

/* Stop clears the grid and the frames; a repeated run changes nothing. */
static void
test_lane_cmd(void)
{
	struct rgb ring[NODE_RING], grid[NODE_GRID][NODE_GRID];
	const uint8_t bad[] = { 3 };
	struct node n;
	struct frame f;

	start(&n, true);
	lane_cmd(&n, T0, 1);
	node_tick(&n, T0);
	(void)take(&n, FRAME_LANE_CAN);
	lane_t1s(&n, T0, 0, 0, teal);
	(void)node_events(&n);

	lane_cmd(&n, T0 + 1, 1);
	CHECK(same(n.in[0], teal));
	CHECK(node_events(&n) == 0);

	f = frame(FRAME_LANE_CMD, sizeof(bad), bad);
	node_rx(&n, T0 + 2, &f);
	CHECK(n.stats.bad == 1);
	CHECK(node_events(&n) == NODE_EV_BAD);
	CHECK(n.lanes_on);

	node_tick(&n, T0 + LANE_MS);
	lane_cmd(&n, T0 + LANE_MS, 0);
	CHECK(!n.lanes_on);
	CHECK(node_events(&n) == NODE_EV_LANES_OFF);
	/* The column made before the stop is not sent after it. */
	CHECK(!take_lane(&n, &f));
	node_tick(&n, T0 + 10 * LANE_MS);
	CHECK(!take_lane(&n, &f));
	node_render(&n, ring, grid);
	for (int y = 0; y < NODE_GRID; y++)
		for (int x = 0; x < NODE_GRID; x++)
			CHECK(same(grid[y][x], black));
}

static void
test_due(void)
{
	CHECK(node_due(100, 100));
	CHECK(!node_due(99, 100));
	CHECK(node_due(5, 0xfffffff0u));
	CHECK(!node_due(0xfffffff0u, 5));
}

int
main(void)
{
	T_RUN(test_start_state);
	T_RUN(test_light_cmd);
	T_RUN(test_light_cmd_bad);
	T_RUN(test_other_frames);
	T_RUN(test_button);
	T_RUN(test_state_period);
	T_RUN(test_lanes_still);
	T_RUN(test_wave_shape);
	T_RUN(test_lane_out);
	T_RUN(test_wave_colours);
	T_RUN(test_seeds);
	T_RUN(test_restart_colour);
	T_RUN(test_lane_in);
	T_RUN(test_substitute);
	T_RUN(test_lane_cmd);
	T_RUN(test_due);
	return (t_done());
}
