/*
 * SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * The CAN node: a Seeed Studio XIAO RP2350 with an MCP2518FD CAN FD
 * controller board (Soldered 333020), a chain of WS2812 pixels (a ring,
 * then a grid) and a push button. The logic is in node.c; this file moves
 * data between it and the hardware. README.md has the wiring and the
 * serial commands.
 *
 * The CAN driver is Pierre Molinaro's ACAN2517FD (MIT licence). The
 * controller's INT pin runs the library's interrupt handler, which moves
 * frames between the controller and two buffers that the loop reads and
 * fills.
 *
 * The node starts and keeps working with no CAN board attached: the ring
 * shows amber, the log says that the board does not answer, and the node
 * tries again every second.
 *
 * The grid's layout, set with the serial command "grid", is kept in the
 * flash sector that Arduino-Pico's EEPROM library sets aside. The sector
 * is written only by that command.
 */

#include <ACAN2517FD.h>
#include <EEPROM.h>
/*
 * The library's PIO program leaves the newer fields of the SDK's
 * pio_program out of its initializer; they are zero, as they should be.
 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include <Adafruit_NeoPixel.h>
#pragma GCC diagnostic pop
#include <Arduino.h>
#include <SPI.h>
#include <hardware/gpio.h>
#include <hardware/watchdog.h>
#include <pico/rand.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "grid.h"
#include "node.h"
#include "version.h"

static_assert(NODE_PIXEL_MAX >= 1 && NODE_PIXEL_MAX <= 255,
    "NODE_PIXEL_MAX must be 1 to 255");
static_assert(NODE_RING_PIXEL_MAX >= 1 && NODE_RING_PIXEL_MAX <= 255,
    "NODE_RING_PIXEL_MAX must be 1 to 255");

/* Nominal bit rate; the data phase runs at four times this. */
static const uint32_t CAN_BITRATE = 500UL * 1000;

/* The watchdog resets the node if the loop stops for this long. */
static const uint32_t WATCHDOG_MS = 2000;

static const uint32_t CAN_RETRY_MS = 1000; /* controller start-up retries */
static const uint32_t HEALTH_MS = 1000;	   /* controller state checks */
static const uint32_t SELFTEST_MS = 300;   /* each colour of the self-test */
static const uint32_t ANSWER_WAIT_MS = 50; /* see say() */

/* CiTREC bits (MCP25xxFD family reference manual, DS20005678). */
static const uint32_t TREC_TXWARN = 1UL << 18;
static const uint32_t TREC_RXBP = 1UL << 19;
static const uint32_t TREC_TXBP = 1UL << 20;
static const uint32_t TREC_TXBO = 1UL << 21;
static const uint32_t TREC_FLAGS = 0x3fUL << 16;

/*
 * The start-up errors of a controller that is not there, or does not
 * answer on SPI: it never reaches configuration mode, or reads back
 * nothing it wrote.
 */
static const uint32_t CAN_NO_ANSWER =
    ACAN2517FD::kRequestedConfigurationModeTimeOut |
    ACAN2517FD::kReadBackErrorWith1MHzSPIClock |
    ACAN2517FD::kReadBackErrorWithFullSpeedSPIClock;

static const uint16_t PIXELS = NODE_RING + NODE_GRID * NODE_GRID;

/*
 * The grid's layout in the EEPROM sector: a mark, the layout from
 * grid_pack(), and its complement, so that an erased sector (all 0xff)
 * or another program's data is not taken for a layout.
 */
static const size_t EE_SIZE = 256; /* the smallest the library uses */
static const int EE_MARK = 0;
static const int EE_LAYOUT = 1;
static const int EE_CHECK = 2;
static const uint8_t LAYOUT_MARK = 'G';

/* A serial command line, without its end. */
static const size_t LINE_MAX = 48;
static const int ARGS_MAX = 5;

static const struct rgb px_red = { 255, 0, 0 };
static const struct rgb px_green = { 0, 255, 0 };
static const struct rgb px_blue = { 0, 0, 255 };
static const struct rgb px_white = { 255, 255, 255 };
static const struct rgb px_amber = { 255, 96, 0 };

static ACAN2517FD can(NODE_PIN_CS, SPI, NODE_PIN_INT);
static Adafruit_NeoPixel strip(PIXELS, NODE_PIN_PIXELS, NEO_GRB + NEO_KHZ800);

static struct node logic;

static bool can_ok;	    /* the controller runs in CAN FD mode */
static bool can_recovering; /* a recovery from restricted mode was tried */
static uint32_t can_err;    /* last start-up error, for the log */
static uint32_t can_flags;  /* CiTREC flags at the last check */
static uint32_t can_retry_ms;
static uint32_t next_health_ms;
static uint32_t tx_sent;
static uint32_t tx_dropped;  /* frames the controller could not take */
static uint32_t log_dropped; /* log lines the USB port had no room for */
static bool answering;	     /* say() is writing a command's answer */
static bool redraw;	     /* show the pixels again */

/* What the grid shows: the lanes, or a pattern. */
enum grid_show {
	SHOW_LANES,
	/* The chain in its own order: its first pixel white, the rest of
	 * its first row red, the first pixel of its second row green. */
	SHOW_CHAIN,
	/* Through the layout: the top left pixel white, the rest of the
	 * top row red, the rest of the left column blue. */
	SHOW_CHECK,
};
static enum grid_show showing = SHOW_LANES;
static struct grid_layout layout = GRID_LAYOUT_DEFAULT;

/*
 * Writes one log line to the USB serial port, or drops it. The core's
 * write waits for a host that is connected but does not read, up to a
 * second at a time, and that must never hold up the frames. So a line
 * goes out only if the port has room for all of it now. A command's
 * answer, which someone typed for, may wait up to ANSWER_WAIT_MS per line
 * for the port to drain.
 */
static void
say(const char *fmt, ...)
{
	char buf[200];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	if ((size_t)n >= sizeof(buf))
		n = sizeof(buf) - 1;
	for (uint32_t i = 0;
	     answering && i < ANSWER_WAIT_MS && Serial.availableForWrite() < n;
	     i++)
		delay(1);
	if (Serial.availableForWrite() < n) {
		log_dropped++;
		return;
	}
	Serial.write((const uint8_t *)buf, (size_t)n);
}

/* ---------- pixels ---------- */

/*
 * Scales a channel so that 255 becomes max. A channel that is on stays at
 * least 1, so a dim colour keeps its hue: at a low max the faded edge of
 * a yellow wave would otherwise lose its green and show red.
 */
static uint8_t
scale(uint8_t v, unsigned max)
{
	unsigned s;

	s = (v * max + 127) / 255;
	if (s == 0 && v != 0)
		s = 1;
	return ((uint8_t)s);
}

/* Sets pixel i of the chain: the ring up to NODE_RING, then the grid. */
static void
pixel(uint16_t i, struct rgb c)
{
	unsigned max;

	max = i < NODE_RING ? NODE_RING_PIXEL_MAX : NODE_PIXEL_MAX;
	strip.setPixelColor(i, scale(c.r, max), scale(c.g, max),
	    scale(c.b, max));
}

/* Position in the chain of grid pixel (x, y) as the viewer sees it. */
static uint16_t
grid_pixel(unsigned x, unsigned y)
{
	return ((uint16_t)(NODE_RING + grid_index(NODE_GRID, x, y, layout)));
}

static void
fill(uint16_t first, uint16_t count, struct rgb c)
{
	for (uint16_t i = first; i < first + count; i++)
		pixel(i, c);
}

/* Shows the node's ring and grid; the ring is amber while the CAN
 * controller does not run. */
static void
show_node(void)
{
	struct rgb ring[NODE_RING];
	struct rgb grid[NODE_GRID][NODE_GRID];

	node_render(&logic, ring, grid);
	for (uint16_t i = 0; i < NODE_RING; i++)
		pixel(i, can_ok ? ring[i] : px_amber);
	for (unsigned y = 0; y < NODE_GRID; y++)
		for (unsigned x = 0; x < NODE_GRID; x++)
			pixel(grid_pixel(x, y), grid[y][x]);
	strip.show();
}

/*
 * Shows a pattern on the grid; the ring is left as it is. With the right
 * layout, the check pattern has a white pixel at the top left, red along
 * the rest of the top row and blue down the rest of the left column.
 */
static void
show_pattern(void)
{
	fill(NODE_RING, NODE_GRID * NODE_GRID, (struct rgb) { 0, 0, 0 });
	if (showing == SHOW_CHAIN) {
		pixel(NODE_RING, px_white);
		fill(NODE_RING + 1, NODE_GRID - 1, px_red);
		pixel(NODE_RING + NODE_GRID, px_green);
	} else {
		for (unsigned i = 1; i < NODE_GRID; i++) {
			pixel(grid_pixel(i, 0), px_red);
			pixel(grid_pixel(0, i), px_blue);
		}
		pixel(grid_pixel(0, 0), px_white);
	}
	strip.show();
}

/* The whole chain shows red, green and blue, then goes dark. */
static void
selftest(void)
{
	const struct rgb steps[] = { px_red, px_green, px_blue };

	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		fill(0, PIXELS, steps[i]);
		strip.show();
		delay(SELFTEST_MS);
	}
	strip.clear();
	strip.show();
}

/* ---------- CAN ---------- */

/*
 * Stops the controller. ACAN2517FD's end() detaches the INT handler but
 * leaves the pin in SPI's list of interrupts to mask, so the next SPI
 * transaction turns the level-low interrupt back on with no handler, and
 * the node hangs as soon as INT goes low. Take the pin out of the list
 * and turn its interrupt off.
 */
static void
can_end(void)
{
	can.end();
	SPI.notUsingInterrupt(digitalPinToInterrupt(NODE_PIN_INT));
	gpio_set_irq_enabled(NODE_PIN_INT,
	    GPIO_IRQ_LEVEL_LOW | GPIO_IRQ_LEVEL_HIGH | GPIO_IRQ_EDGE_FALL |
		GPIO_IRQ_EDGE_RISE,
	    false);
}

/*
 * Starts the CAN controller: CAN FD with bit rate switching, ISO CRC.
 * Returns 0 or ACAN2517FD's error bits; on an error the controller is
 * stopped and can be started again.
 */
static uint32_t
can_start(void)
{
	/*
	 * 40 MHz crystal without the PLL. 500 kbit/s nominal (80 time
	 * quanta) and 2 Mbit/s data (20), each sampled at 80 %, with
	 * transmitter delay compensation. ACAN2517FD computes the same
	 * values; setting them here keeps them fixed if the library
	 * changes. Every node on the bus must use the same bit timing.
	 */
	ACAN2517FDSettings s(ACAN2517FDSettings::OSC_40MHz, CAN_BITRATE,
	    DataBitRateFactor::x4);
	uint32_t err;

	s.mBitRatePrescaler = 1;
	s.mArbitrationPhaseSegment1 = 63;
	s.mArbitrationPhaseSegment2 = 16;
	s.mArbitrationSJW = 16;
	s.mDataPhaseSegment1 = 15;
	s.mDataPhaseSegment2 = 4;
	s.mDataSJW = 4;
	s.mTDCO = 15;
	s.mRequestedMode = ACAN2517FDSettings::NormalFD;
	s.mISOCRCEnabled = true;
	/*
	 * Every frame the node sends is a state that the next one replaces.
	 * A frame nobody acknowledges (a pulled cable, a Pi without its CAN
	 * stack) is given up after three attempts instead of blocking newer
	 * ones, and only a few wait in the driver, so the bus never gets a
	 * burst of old values when it comes back.
	 */
	s.mControllerTransmitFIFORetransmissionAttempts =
	    ACAN2517FDSettings::ThreeAttempts;
	s.mDriverTransmitFIFOSize = 4;

	err = can.begin(s, [] { can.isr(); });
	if (err != 0) {
		can_end();
		return (err);
	}
	say("can: %lu bit/s nominal, %lu bit/s data, sample points"
	    " %lu %% and %lu %%\n",
	    (unsigned long)s.actualArbitrationBitRate(),
	    (unsigned long)s.actualDataBitRate(),
	    (unsigned long)s.arbitrationSamplePointFromBitStart(),
	    (unsigned long)s.dataSamplePointFromBitStart());
	return (0);
}

/* Tries to start the controller; on failure, again after CAN_RETRY_MS. */
static void
can_try(uint32_t now)
{
	uint32_t err;

	err = can_start();
	if (err == 0) {
		can_ok = true;
		can_recovering = false;
		can_flags = 0;
		can_err = 0;
		next_health_ms = now + HEALTH_MS;
		redraw = true;
		say("can: running\n");
		return;
	}
	if (err != can_err) {
		if ((err & CAN_NO_ANSWER) != 0)
			say("can: board absent, the controller does not"
			    " answer on SPI (error bits 0x%lx); retrying\n",
			    (unsigned long)err);
		else
			say("can: controller start failed, error bits 0x%lx;"
			    " retrying\n",
			    (unsigned long)err);
	}
	can_err = err;
	can_retry_ms = now + CAN_RETRY_MS;
}

/* Stops the controller and lets the loop start it again. */
static void
can_restart(uint32_t now, const char *why)
{
	say("can: %s: restarting the controller\n", why);
	can_end();
	can_ok = false;
	can_err = 0;
	can_retry_ms = now;
	redraw = true;
}

/*
 * Checks the controller once per HEALTH_MS: it must be in CAN FD mode,
 * and the error state is logged when it changes. A controller that has
 * dropped out of CAN FD mode, or stays bus-off, is restarted.
 */
static void
can_health(uint32_t now)
{
	ACAN2517FDSettings::OperationMode mode;
	uint32_t trec, flags;

	if (!can_ok || !node_due(now, next_health_ms))
		return;
	next_health_ms = now + HEALTH_MS;

	mode = can.currentOperationMode();
	if (mode != ACAN2517FDSettings::NormalFD) {
		if (mode == ACAN2517FDSettings::RestrictedOperation &&
		    !can_recovering) {
			say("can: restricted mode: recovering\n");
			can_recovering = true;
			(void)can.recoverFromRestrictedOperationMode();
			return;
		}
		can_restart(now, "controller not in CAN FD mode");
		return;
	}
	can_recovering = false;

	trec = can.errorCounters();
	flags = trec & TREC_FLAGS;
	if (flags == can_flags && (flags & TREC_TXBO) != 0) {
		/* Still bus-off one check later: start afresh. */
		can_restart(now, "still bus-off");
		return;
	}
	if (flags != can_flags)
		say("can: tec %lu rec %lu%s%s%s%s\n",
		    (unsigned long)((trec >> 8) & 0xff),
		    (unsigned long)(trec & 0xff),
		    (flags & TREC_TXWARN) != 0 ? " tx-warning" : "",
		    (flags & TREC_TXBP) != 0 ? " tx-passive" : "",
		    (flags & TREC_RXBP) != 0 ? " rx-passive" : "",
		    (flags & TREC_TXBO) != 0 ? " bus-off" : "");
	can_flags = flags;
}

static void
frame_from_can(struct frame *f, const CANFDMessage &m)
{
	memset(f, 0, sizeof(*f));
	f->id = m.id;
	f->ext = m.ext;
	f->fd = m.type == CANFDMessage::CANFD_NO_BIT_RATE_SWITCH ||
	    m.type == CANFDMessage::CANFD_WITH_BIT_RATE_SWITCH;
	f->brs = m.type == CANFDMessage::CANFD_WITH_BIT_RATE_SWITCH;
	f->len = m.len > FRAME_MAX ? FRAME_MAX : m.len;
	memcpy(f->data, m.data, f->len);
}

/* Hands a frame to the controller, or counts it as dropped. */
static void
can_send(const struct frame *f)
{
	CANFDMessage m;

	m.id = f->id;
	m.ext = f->ext;
	if (!f->fd)
		m.type = CANFDMessage::CAN_DATA;
	else if (f->brs)
		m.type = CANFDMessage::CANFD_WITH_BIT_RATE_SWITCH;
	else
		m.type = CANFDMessage::CANFD_NO_BIT_RATE_SWITCH;
	m.len = f->len;
	memcpy(m.data, f->data, f->len);
	if (can.tryToSend(m))
		tx_sent++;
	else
		tx_dropped++;
}

/* ---------- log and serial commands ---------- */

static const char *
cause_name(uint8_t cause)
{
	switch (cause) {
	case NODE_CAUSE_CMD:
		return ("LIGHT_CMD");
	case NODE_CAUSE_BUTTON:
		return ("button");
	default:
		return ("start-up");
	}
}

static void
log_events(void)
{
	uint32_t ev;

	ev = node_events(&logic);
	if ((ev & NODE_EV_PRESS) != 0)
		say("button: pressed\n");
	if ((ev & NODE_EV_LIGHT) != 0)
		say("light: %s, colour %02x%02x%02x, by %s\n",
		    logic.light_on ? "on" : "off", logic.light_rgb.r,
		    logic.light_rgb.g, logic.light_rgb.b,
		    cause_name(logic.light_cause));
	if ((ev & NODE_EV_LANES_ON) != 0)
		say("lanes: running\n");
	if ((ev & NODE_EV_LANES_OFF) != 0)
		say("lanes: stopped\n");
	if ((ev & NODE_EV_SUB_ON) != 0)
		say("lanes: substitute from the gateway, filling with %02x%02x%02x\n",
		    logic.sub_rgb.r, logic.sub_rgb.g, logic.sub_rgb.b);
	if ((ev & NODE_EV_SUB_OFF) != 0)
		say("lanes: LANE_T1S flows again\n");
	if ((ev & NODE_EV_BAD) != 0)
		say("can: a frame of ours was too short or had a bad value"
		    " (%lu so far)\n",
		    (unsigned long)logic.stats.bad);
}

static void
log_status(uint32_t now)
{
	uint32_t trec;

	trec = can_ok ? can.errorCounters() : 0;
	say("up %lu s, can %s tec %lu rec %lu, tx %lu dropped %lu, light %s"
	    " %02x%02x%02x, lanes %s%s\n",
	    (unsigned long)(now / 1000), can_ok ? "running" : "not running",
	    (unsigned long)((trec >> 8) & 0xff), (unsigned long)(trec & 0xff),
	    (unsigned long)tx_sent, (unsigned long)tx_dropped,
	    logic.light_on ? "on" : "off", logic.light_rgb.r, logic.light_rgb.g,
	    logic.light_rgb.b, logic.lanes_on ? "running" : "stopped",
	    logic.sub ? " (substitute)" : "");
	say("rx: LIGHT_CMD %lu, LANE_CMD %lu, LANE_T1S %lu (lost %lu, while"
	    " stopped %lu, substitute %lu), bad %lu, other %lu; LANE_CAN out"
	    " %lu; button %lu; log dropped %lu\n",
	    (unsigned long)logic.stats.light_cmds,
	    (unsigned long)logic.stats.lane_cmds,
	    (unsigned long)logic.stats.lane_in,
	    (unsigned long)logic.stats.lane_lost,
	    (unsigned long)logic.stats.lane_idle,
	    (unsigned long)logic.stats.substitutes,
	    (unsigned long)logic.stats.bad, (unsigned long)logic.stats.other,
	    (unsigned long)logic.stats.lane_out,
	    (unsigned long)logic.stats.presses, (unsigned long)log_dropped);
}

static void
log_help(void)
{
	say("serial commands, each ended by Enter: s status; grid shows the"
	    " grid's chain pattern; grid <corner> <way> [serp] sets the"
	    " layout; grid rot [ccw | 180] turns the picture; grid check;"
	    " grid off; h help\n");
}

static void
log_layout(const char *what)
{
	say("grid: %s %s %s%s\n", what, grid_corner_name(layout),
	    grid_way_name(layout), layout.serpentine ? " serp" : "");
}

/* ---------- the grid's layout in flash ---------- */

/* Reads the layout from the EEPROM sector; the default if none is kept. */
static void
layout_load(void)
{
	struct grid_layout l;

	EEPROM.begin(EE_SIZE);
	if (EEPROM.read(EE_MARK) == LAYOUT_MARK &&
	    EEPROM.read(EE_CHECK) == (uint8_t)~EEPROM.read(EE_LAYOUT) &&
	    grid_unpack(EEPROM.read(EE_LAYOUT), &l))
		layout = l;
	else
		layout = GRID_LAYOUT_DEFAULT;
}

/*
 * Keeps the layout in the EEPROM sector. commit() erases and writes the
 * sector with interrupts off, for some tens of milliseconds. Returns
 * false if the library refused.
 */
static bool
layout_save(void)
{
	uint8_t v;

	v = grid_pack(layout);
	EEPROM.write(EE_MARK, LAYOUT_MARK);
	EEPROM.write(EE_LAYOUT, v);
	EEPROM.write(EE_CHECK, (uint8_t)~v);
	return (EEPROM.commit());
}

/*
 * grid rot [ccw | 180]
 *
 * Turns the picture a quarter turn clockwise, a quarter turn the other
 * way or a half turn, as the viewer sees it. The new layout is kept, and
 * the grid shows what it showed, turned.
 */
static void
cmd_grid_rot(int argc, char **argv)
{
	struct grid_layout l;
	unsigned turns;

	turns = 0;
	if (argc == 2)
		turns = 1;
	else if (argc == 3 && strcmp(argv[2], "180") == 0)
		turns = 2;
	else if (argc == 3 && strcmp(argv[2], "ccw") == 0)
		turns = 3;
	if (turns == 0) {
		say("grid: rot turns the picture clockwise, rot ccw the other"
		    " way and rot 180 half round\n");
		return;
	}
	if (!grid_rotate(NODE_GRID, layout, turns, &l)) {
		say("grid: no layout shows that turn\n");
		return;
	}
	layout = l;
	if (showing == SHOW_LANES)
		redraw = true;
	else
		show_pattern();
	log_layout("layout set to");
	if (!layout_save())
		say("grid: not kept for the next start\n");
}

/*
 * grid               the chain pattern, and how to read it
 * grid <corner> <way> [serp]
 *                    sets the layout, keeps it, and shows the check
 * grid rot [ccw | 180]
 *                    turns the picture and keeps the layout
 * grid check         the check pattern with the layout in use
 * grid off           the lanes again
 */
static void
cmd_grid(int argc, char **argv)
{
	struct grid_layout l;

	if (argc >= 2 && strcmp(argv[1], "rot") == 0) {
		cmd_grid_rot(argc, argv);
		return;
	}
	if (argc == 1) {
		showing = SHOW_CHAIN;
		show_pattern();
		log_layout("layout in use:");
		say("grid: the chain pattern. White is the chain's first"
		    " pixel, red the rest of its first row, green the first"
		    " pixel of its second row.\n");
		say("grid: type grid <corner of white: tl tr bl br> <way the"
		    " red runs: right left up down>, and serp if green is at"
		    " the end of the red row, not next to white.\n");
		return;
	}
	if (argc == 2 && strcmp(argv[1], "check") == 0) {
		showing = SHOW_CHECK;
		show_pattern();
		log_layout("layout in use:");
		say("grid: right when white is at the top left, red runs along"
		    " the top and blue down the left side\n");
		return;
	}
	if (argc == 2 && strcmp(argv[1], "off") == 0) {
		showing = SHOW_LANES;
		redraw = true;
		return;
	}
	if ((argc != 3 && argc != 4) ||
	    !grid_parse(argv[1], argv[2], argc == 4 ? argv[3] : NULL, &l)) {
		say("grid: say the corner of white (tl tr bl br), the way the"
		    " red runs from it along an edge (right left up down), and"
		    " serp or nothing\n");
		return;
	}
	layout = l;
	showing = SHOW_CHECK;
	show_pattern();
	log_layout("layout set to");
	if (!layout_save()) {
		say("grid: not kept for the next start\n");
		return;
	}
	say("grid: right when white is at the top left, red runs along the"
	    " top and blue down the left side. grid off shows the lanes"
	    " again\n");
}

/* Says what the node is, for a terminal that has just opened the port. */
static void
log_banner(void)
{
	say("can node %s\n", NODE_VERSION);
	if (can_ok)
		say("can: running\n");
	else
		say("can: %s (error bits 0x%lx), trying again every second\n",
		    (can_err & CAN_NO_ANSWER) != 0 ?
			"board absent, the controller does not answer on SPI" :
			"not running",
		    (unsigned long)can_err);
	log_layout("layout");
	log_help();
}

/* Runs one command line: words separated by spaces. */
static void
run_line(uint32_t now, char *line)
{
	char *argv[ARGS_MAX];
	char *p;
	int argc;

	argc = 0;
	for (p = strtok(line, " \t"); p != NULL && argc < ARGS_MAX;
	     p = strtok(NULL, " \t"))
		argv[argc++] = p;
	if (argc == 0)
		return;
	answering = true;
	if (strcmp(argv[0], "s") == 0 || strcmp(argv[0], "status") == 0)
		log_status(now);
	else if (strcmp(argv[0], "grid") == 0)
		cmd_grid(argc, argv);
	else if (strcmp(argv[0], "h") == 0 || strcmp(argv[0], "help") == 0 ||
	    strcmp(argv[0], "?") == 0)
		log_banner();
	else
		say("%s: no such command; h for help\n", argv[0]);
	answering = false;
}

/*
 * Reads command lines from the serial port, echoing what is typed, and
 * says hello when a terminal opens it. A line ends at CR or LF.
 */
static void
serial_commands(uint32_t now)
{
	static char line[LINE_MAX + 1];
	static size_t len;
	static bool was_open;
	bool open;
	int ch;

	open = Serial.dtr();
	if (open && !was_open)
		log_banner();
	was_open = open;

	while ((ch = Serial.read()) >= 0) {
		if (ch == '\r' || ch == '\n') {
			if (len == 0)
				continue;
			say("\n");
			line[len] = '\0';
			len = 0;
			run_line(now, line);
		} else if ((ch == '\b' || ch == 0x7f) && len > 0) {
			len--;
			say("\b \b");
		} else if (ch >= ' ' && ch < 0x7f && len < LINE_MAX) {
			line[len++] = (char)ch;
			say("%c", ch);
		}
	}
}

/* ---------- start-up and loop ---------- */

void
setup(void)
{
	struct node_conf conf;
	uint32_t now;
	bool wd;

	Serial.begin(115200);
	wd = watchdog_caused_reboot();
	pinMode(NODE_PIN_BUTTON, INPUT_PULLUP);

	strip.begin();
	selftest();

	memset(&conf, 0, sizeof(conf));
	conf.lane_ms = NODE_LANE_MS;
	conf.state_ms = NODE_STATE_MS;
	conf.debounce_ms = NODE_DEBOUNCE_MS;
	conf.light_rgb.r = (NODE_LIGHT_RGB >> 16) & 0xff;
	conf.light_rgb.g = (NODE_LIGHT_RGB >> 8) & 0xff;
	conf.light_rgb.b = NODE_LIGHT_RGB & 0xff;
	conf.t1s_left = NODE_T1S_LEFT != 0;
	/* The Pico SDK's get_rand_32() draws on the RP2350's true random
	 * number generator, so each start gives the waves another order of
	 * colours. */
	conf.seed = get_rand_32();
	now = millis();
	node_init(&logic, &conf, now);

	/* No hardware chip select: the library drives the CS pin itself. */
	SPI.setSCK(NODE_PIN_SCK);
	SPI.setTX(NODE_PIN_MOSI);
	SPI.setRX(NODE_PIN_MISO);
	SPI.begin(false);

	/* From here a stuck loop resets the node instead of hanging it. */
	rp2040.wdt_begin(WATCHDOG_MS);
	layout_load();

	if (wd)
		say("can node: restarted by the watchdog\n");
	can_try(now);
	redraw = true;
}

void
loop(void)
{
	struct frame f;
	CANFDMessage m;
	uint32_t now;

	rp2040.wdt_reset();
	now = millis();
	serial_commands(now);
	if (!can_ok && node_due(now, can_retry_ms))
		can_try(now);

	while (can_ok && can.receive(m)) {
		if (m.type == CANFDMessage::CAN_REMOTE)
			continue;
		frame_from_can(&f, m);
		node_rx(&logic, now, &f);
	}
	node_button(&logic, now, digitalRead(NODE_PIN_BUTTON) == LOW);
	node_tick(&logic, now);
	/* With the controller down, frames wait in the node until it runs. */
	while (can_ok && node_tx(&logic, &f))
		can_send(&f);

	if (node_dirty(&logic))
		redraw = true;
	if (redraw && showing == SHOW_LANES) {
		redraw = false;
		show_node();
	}

	log_events();
	can_health(now);
	/* About one pass per millisecond; the idle time goes to the USB port.
	 */
	delay(1);
}
