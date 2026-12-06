/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The node's settings, with their defaults. Change one with a build flag
 * in platformio.ini instead of editing this file, for example:
 *
 *	build_flags = -D NODE_LANE_MS=100
 *
 * README.md lists them. Pins are XIAO pads.
 */

#ifndef CONFIG_H
#define CONFIG_H

/* SPI to the MCP2518FD board. */
#ifndef NODE_PIN_SCK
#define NODE_PIN_SCK D8
#endif
#ifndef NODE_PIN_MISO
#define NODE_PIN_MISO D9 /* the controller's SDO */
#endif
#ifndef NODE_PIN_MOSI
#define NODE_PIN_MOSI D10 /* the controller's SDI */
#endif
#ifndef NODE_PIN_CS
#define NODE_PIN_CS D3
#endif
/* The controller's INT output, active low. */
#ifndef NODE_PIN_INT
#define NODE_PIN_INT D1
#endif

/* Data in of the pixel chain: the ring, then the grid. */
#ifndef NODE_PIN_PIXELS
#define NODE_PIN_PIXELS D2
#endif
/* The push button, to GND, with the internal pull-up. */
#ifndef NODE_PIN_BUTTON
#define NODE_PIN_BUTTON D6
#endif

/* Every grid colour is scaled so no channel goes above this, 1 to 255. */
#ifndef NODE_PIXEL_MAX
#define NODE_PIXEL_MAX 32
#endif
/* The same for the ring, which sits behind a diffuser, 1 to 255. */
#ifndef NODE_RING_PIXEL_MAX
#define NODE_RING_PIXEL_MAX 255
#endif
/* How the grid is mounted: 0, 90, 180 or 270 degrees clockwise. */
#ifndef NODE_GRID_ROTATION
#define NODE_GRID_ROTATION 0
#endif
/* 1 if every second row of the grid's chain runs back the other way. */
#ifndef NODE_GRID_SERPENTINE
#define NODE_GRID_SERPENTINE 0
#endif
/* 1 if the T1S node's grid stands left of this one, 0 if right. */
#ifndef NODE_T1S_LEFT
#define NODE_T1S_LEFT 1
#endif

/* Time of one lane step, in milliseconds. The same on the T1S node. */
#ifndef NODE_LANE_MS
#define NODE_LANE_MS 125
#endif
/* Period of LIGHT_STATE, in milliseconds. */
#ifndef NODE_STATE_MS
#define NODE_STATE_MS 500
#endif
/*
 * The light's colour until the first LIGHT_CMD, as 0xRRGGBB. Yellow, with
 * less green than red: a WS2812's green looks brighter than its red.
 */
#ifndef NODE_LIGHT_RGB
#define NODE_LIGHT_RGB 0xffb400
#endif
/* The button must be steady this long, in milliseconds. */
#ifndef NODE_DEBOUNCE_MS
#define NODE_DEBOUNCE_MS 20
#endif

#endif /* CONFIG_H */
