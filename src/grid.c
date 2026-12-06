/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

#include "grid.h"

unsigned
grid_index(unsigned size, unsigned x, unsigned y, unsigned quarter_turns,
    bool serpentine)
{
	unsigned col, row, last;

	/* The pixel's column and row along the chain's own rows. */
	last = size - 1;
	switch (quarter_turns % 4) {
	case 0:
		col = x;
		row = y;
		break;
	case 1: /* first pixel at the top right, first row runs down */
		col = y;
		row = last - x;
		break;
	case 2: /* first pixel at the bottom right, first row runs left */
		col = last - x;
		row = last - y;
		break;
	default: /* first pixel at the bottom left, first row runs up */
		col = last - y;
		row = x;
		break;
	}
	if (serpentine && row % 2 == 1)
		col = last - col;
	return (row * size + col);
}
