/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Where each pixel of a square grid sits in its chain, for a grid mounted
 * in any of four turns, with its rows wired in the same direction or as a
 * serpentine.
 */

#ifndef GRID_H
#define GRID_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Returns the position in the grid's chain, 0 for its first pixel, of the
 * pixel the viewer sees at column x (from the left) and row y (from the
 * top) of a grid of size by size pixels.
 *
 * quarter_turns says how the grid is mounted, turned clockwise from the
 * position where its first pixel is at the top left and its first row runs
 * to the right: 0 to 3. With serpentine, every second row of the chain
 * runs back the other way.
 */
unsigned grid_index(unsigned size, unsigned x, unsigned y,
    unsigned quarter_turns, bool serpentine);

#ifdef __cplusplus
}
#endif

#endif /* GRID_H */
