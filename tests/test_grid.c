/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/* Tests of grid_index(). */

#include <stdbool.h>
#include <string.h>

#include "grid.h"
#include "t.h"

#define N 8

/* Every mounting gives each chain position to exactly one pixel. */
static void
test_each_position_once(void)
{
	bool seen[N * N];
	unsigned i;

	for (unsigned turns = 0; turns < 4; turns++) {
		for (int serp = 0; serp < 2; serp++) {
			memset(seen, 0, sizeof(seen));
			for (unsigned y = 0; y < N; y++) {
				for (unsigned x = 0; x < N; x++) {
					i = grid_index(N, x, y, turns,
					    serp != 0);
					CHECK(i < N * N);
					if (i < N * N) {
						CHECK(!seen[i]);
						seen[i] = true;
					}
				}
			}
		}
	}
}

/* The chain's first pixel and the way its first row runs. */
static void
test_turns(void)
{
	/* Not turned: first pixel top left, first row runs right. */
	CHECK(grid_index(N, 0, 0, 0, false) == 0);
	CHECK(grid_index(N, 1, 0, 0, false) == 1);
	CHECK(grid_index(N, 0, 1, 0, false) == N);
	/* A quarter turn: first pixel top right, first row runs down. */
	CHECK(grid_index(N, N - 1, 0, 1, false) == 0);
	CHECK(grid_index(N, N - 1, 1, 1, false) == 1);
	CHECK(grid_index(N, N - 2, 0, 1, false) == N);
	/* A half turn: first pixel bottom right, first row runs left. */
	CHECK(grid_index(N, N - 1, N - 1, 2, false) == 0);
	CHECK(grid_index(N, N - 2, N - 1, 2, false) == 1);
	CHECK(grid_index(N, N - 1, N - 2, 2, false) == N);
	/* Three quarter turns: first pixel bottom left, first row runs up. */
	CHECK(grid_index(N, 0, N - 1, 3, false) == 0);
	CHECK(grid_index(N, 0, N - 2, 3, false) == 1);
	CHECK(grid_index(N, 1, N - 1, 3, false) == N);
}

/* In a serpentine, the second row of the chain runs back. */
static void
test_serpentine(void)
{
	CHECK(grid_index(N, N - 1, 0, 0, true) == N - 1);
	CHECK(grid_index(N, N - 1, 1, 0, true) == N);
	CHECK(grid_index(N, 0, 1, 0, true) == 2 * N - 1);
	CHECK(grid_index(N, 0, 2, 0, true) == 2 * N);
}

int
main(void)
{
	T_RUN(test_each_position_once);
	T_RUN(test_turns);
	T_RUN(test_serpentine);
	return (t_done());
}
