/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The node's logic, apart from the hardware: the ring light, the button,
 * the two lanes on the grid and the frames between them and the bus.
 * main.cpp feeds it frames, button readings and the time, sends the
 * frames it hands back, and shows its pixels. The host tests in tests/
 * run the same code.
 */

#ifndef NODE_H
#define NODE_H

#include <stdbool.h>
#include <stdint.h>

#include "frames.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Pixels in the ring. */
#define NODE_RING 8
/* The grid is NODE_GRID by NODE_GRID pixels. */
#define NODE_GRID 8
/* Rows of each lane: the top rows carry the incoming lane, the bottom
 * rows the outgoing one. */
#define NODE_LANE_ROWS 3

struct rgb {
	uint8_t r;
	uint8_t g;
	uint8_t b;
};

/* Why the light is in its state: LIGHT_STATE byte 4. */
enum node_cause {
	NODE_CAUSE_START = 0,  /* not changed since start-up */
	NODE_CAUSE_CMD = 1,    /* a LIGHT_CMD */
	NODE_CAUSE_BUTTON = 2, /* the node's button */
};

/* Events for the log, read and cleared with node_events(). */
#define NODE_EV_LIGHT	  0x01 /* the light changed */
#define NODE_EV_PRESS	  0x02 /* the button was pressed */
#define NODE_EV_LANES_ON  0x04 /* the lanes started */
#define NODE_EV_LANES_OFF 0x08 /* the lanes stopped */
#define NODE_EV_SUB_ON	  0x10 /* the incoming lane fills with the substitute */
#define NODE_EV_SUB_OFF	  0x20 /* the incoming lane flows again */
#define NODE_EV_BAD	  0x40 /* a frame of ours was too short or wrong */

struct node_conf {
	uint32_t lane_ms;     /* time of one lane step */
	uint32_t state_ms;    /* period of LIGHT_STATE */
	uint32_t debounce_ms; /* the button must be steady this long */
	struct rgb light_rgb; /* the light's colour before any LIGHT_CMD */
	bool t1s_left;	      /* the T1S node's grid is left of this one */
	uint32_t seed;	      /* seeds the waves' random colours */
};

struct node_stats {
	uint32_t light_cmds;  /* LIGHT_CMD frames taken */
	uint32_t lane_cmds;   /* LANE_CMD frames taken */
	uint32_t lane_in;     /* LANE_T1S columns taken */
	uint32_t lane_lost;   /* LANE_T1S columns missing from the sequence */
	uint32_t lane_idle;   /* LANE_T1S frames while the lanes stood still */
	uint32_t substitutes; /* substitute frames taken */
	uint32_t lane_out;    /* LANE_CAN columns handed out to send */
	uint32_t bad;	      /* frames of ours too short or with a bad value */
	uint32_t other;	      /* frames with other identifiers */
	uint32_t presses;     /* button presses */
};

struct node {
	struct node_conf conf;

	/* The ring light. */
	bool light_on;
	struct rgb light_rgb;
	uint8_t light_cause;
	bool state_now; /* LIGHT_STATE is due */
	uint32_t next_state_ms;

	/* The button, debounced. */
	bool btn_raw;
	bool btn_down;
	uint32_t btn_since;

	/*
	 * The lanes. Each holds one colour per grid column in the order the
	 * columns flow: [0] is the column at the edge where they enter.
	 */
	bool lanes_on;
	struct rgb in[NODE_GRID];  /* from the T1S node */
	struct rgb out[NODE_GRID]; /* made here, to the T1S node */
	bool in_seq_ok;		   /* in_seq holds the next expected number */
	uint8_t in_seq;
	bool sub; /* filling the incoming lane with sub_rgb */
	struct rgb sub_rgb;
	uint32_t next_sub_ms;
	uint32_t next_out_ms;
	bool out_now;	    /* LANE_CAN is due, with out_rgb */
	struct rgb out_rgb; /* the column that left the grid */
	uint8_t out_seq;
	uint8_t out_wave; /* the colour of the wave that enters */
	uint8_t out_step; /* that wave's columns already in */
	uint32_t rand;	  /* picks the next wave's colour */

	struct node_stats stats;
	uint32_t events;
	bool dirty; /* the pixels changed */
};

/*
 * Starts the node at time now (milliseconds), with the light off and the
 * lanes still.
 */
void node_init(struct node *n, const struct node_conf *conf, uint32_t now);

/* Takes one frame from the bus. */
void node_rx(struct node *n, uint32_t now, const struct frame *f);

/* Takes a reading of the button, true while it is held down. */
void node_button(struct node *n, uint32_t now, bool down);

/* Runs the timers: LIGHT_STATE, the outgoing lane and the substitute. */
void node_tick(struct node *n, uint32_t now);

/*
 * Hands out the next frame to send. Returns false when there is none.
 * Call it until it returns false after node_rx(), node_button() and
 * node_tick().
 */
bool node_tx(struct node *n, struct frame *f);

/* Returns true once after the pixels changed. */
bool node_dirty(struct node *n);

/* Fills in the ring and the grid, grid[y][x] with x from the left and y
 * from the top as the viewer sees it. */
void node_render(const struct node *n, struct rgb ring[NODE_RING],
    struct rgb grid[NODE_GRID][NODE_GRID]);

/* Returns the NODE_EV_ bits since the last call, and clears them. */
uint32_t node_events(struct node *n);

/* True once now has reached when; correct across the counter wrapping. */
bool node_due(uint32_t now, uint32_t when);

#ifdef __cplusplus
}
#endif

#endif /* NODE_H */
