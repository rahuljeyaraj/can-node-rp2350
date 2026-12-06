/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN frames the node takes and sends. docs/frames.md describes each
 * one. The identifiers are this project's own, not a standard. All of
 * them are classic CAN data frames with 11-bit identifiers.
 */

#ifndef FRAMES_H
#define FRAMES_H

#include <stdbool.h>
#include <stdint.h>

/* Taken: the column leaving the T1S node's grid, through the gateway. */
#define FRAME_LANE_T1S 0x150
/* Taken: turn the ring light on or off. */
#define FRAME_LIGHT_CMD 0x210
/* Taken: start or stop the lanes. */
#define FRAME_LANE_CMD 0x250
/* Sent: the state of the ring light. */
#define FRAME_LIGHT_STATE 0x310
/* Sent: the column leaving this node's grid, for the T1S node. */
#define FRAME_LANE_CAN 0x350

/* LIGHT_CMD: byte 0 is 0 (off) or 1 (on), bytes 1 to 3 the colour. */
#define LIGHT_CMD_LEN 4
/* LIGHT_STATE: LIGHT_CMD's four bytes, then byte 4 the cause. */
#define LIGHT_STATE_LEN 5
/* LANE_CMD: byte 0 is 0 (stop) or 1 (run). */
#define LANE_CMD_LEN 1

/* LANE_T1S and LANE_CAN: flags, sequence number, colour. */
#define LANE_LEN   5
#define LANE_FLAGS 0
#define LANE_SEQ   1
#define LANE_RGB   2
/* Flag set only in the gateway's timeout frame: the source went quiet. */
#define LANE_SUBSTITUTE 0x01

/* The largest payload, that of a CAN FD frame. */
#define FRAME_MAX 64

struct frame {
	uint32_t id;
	bool ext; /* 29-bit identifier */
	bool fd;  /* CAN FD frame */
	bool brs; /* CAN FD frame with bit rate switching */
	uint8_t len;
	uint8_t data[FRAME_MAX];
};

#endif /* FRAMES_H */
