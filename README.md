<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# can-node-rp2350

Firmware for a CAN FD node built from a Seeed Studio XIAO RP2350, a
Soldered MCP2518FD CAN FD board (333020), a chain of WS2812 pixels and a
push button. The pixel chain is a ring followed by a grid.

The node is the CAN half of a gateway set-up. The ring is a light that
another node turns on and off over CAN, and that the node's button turns
over too. The node reports the light's state on every change. The grid
shows two lanes of coloured columns that flow between this node and a
10BASE-T1S node, such as
[t1s-node-esp32s3](https://github.com/rahuljeyaraj/t1s-node-esp32s3),
through a gateway. Each column that crosses from one grid to the other
is one CAN frame. [docs/frames.md](docs/frames.md) describes the frames.

The firmware uses Earle Philhower's
[Arduino-Pico](https://github.com/earlephilhower/arduino-pico) core
(LGPL-2.1) and is built with PlatformIO. The CAN driver is Pierre
Molinaro's [ACAN2517FD](https://github.com/pierremolinaro/acan2517FD)
(MIT), and the pixels use
[Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel)
(LGPL-3.0). All three are downloaded at build time.

## Hardware

| Part | Notes |
|---|---|
| Seeed Studio XIAO RP2350 | Powered and flashed over its USB-C port |
| Soldered CAN FD board (333020) | MCP2518FD with a 40 MHz crystal and a transceiver, on SPI |
| WS2812 chain | 8 pixels in a ring, then 64 in an 8 by 8 grid |
| Push button | Momentary, normally open |

## Wiring

Wire GND first.

| XIAO pad | GPIO | Goes to |
|---|---|---|
| D8 | 2 | CAN board SCK |
| D9 | 4 | CAN board SDO (MISO) |
| D10 | 3 | CAN board SDI (MOSI) |
| D3 | 5 | CAN board CS |
| D1 | 27 | CAN board INT |
| D2 | 28 | DIN of the first pixel of the ring. The ring's DOUT goes to the grid's DIN |
| D6 | 0 | Push button. Its other pin goes to GND |
| 5V | | CAN board VCC |
| GND | | CAN board GND, pixel chain GND and the button |

The CAN board's CANH and CANL go to the bus as a twisted pair, with a
GND wire alongside. Each end of the bus needs a 120 Ω terminator: close
the board's JP1 if the node is at an end.

### Pixel power

The firmware scales every colour so that no channel goes above the
setting `NODE_PIXEL_MAX` in the grid and `NODE_RING_PIXEL_MAX` in the
ring. The ring sits behind a diffuser and runs at full brightness: its
8 pixels draw much less than the grid's 64. At the defaults the chain
can take its current from the XIAO's 5V pin, which comes from USB. The
grid's default is 13, a twentieth of full, so that it does not burn out
white on camera. Up to 160 is fine from USB. For a brighter grid, give
the chain its own 5 V supply and join its GND to the XIAO's GND.

## Building and flashing

Install [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html).
The first build downloads the core, the toolchain and the libraries.
Then, from the top directory of the repository:

```sh
pio run                     # build
pio run -t upload           # flash over USB
pio device monitor          # the log
```

If the XIAO does not reboot into its boot loader for the upload, hold
its BOOT button while plugging it in, then upload again.

The host tests of the node's logic need a C compiler and make:

```sh
make -C tests
```

## Settings

The settings are in [src/config.h](src/config.h). Change one with a
build flag in `platformio.ini` instead of editing the file:

```ini
build_flags =
  -D NODE_LANE_MS=250
```

| Setting | Default | Notes |
|---|---|---|
| `NODE_PIN_SCK`, `NODE_PIN_MISO`, `NODE_PIN_MOSI`, `NODE_PIN_CS`, `NODE_PIN_INT` | as in the wiring table | |
| `NODE_PIN_PIXELS`, `NODE_PIN_BUTTON` | as in the wiring table | |
| `NODE_PIXEL_MAX` | 13 | The brightest channel value of the grid, 1 to 255. The same on the 10BASE-T1S node, so both grids look alike. Go higher only with a separate 5 V supply for the chain |
| `NODE_RING_PIXEL_MAX` | 255 | The brightest channel value of the ring, 1 to 255 |
| `NODE_T1S_LEFT` | 1 | 1 if the 10BASE-T1S node's grid stands left of this one, 0 if right |
| `NODE_LANE_MS` | 125 | Time of one lane step in milliseconds. The same on the 10BASE-T1S node |
| `NODE_STATE_MS` | 500 | Period of LIGHT_STATE in milliseconds |
| `NODE_LIGHT_RGB` | `0xffb400` | The light's colour until the first LIGHT_CMD |
| `NODE_DEBOUNCE_MS` | 20 | The button must be steady this long |

The layout of the grid's chain is not a build setting. It depends on
how the grid is mounted, so it is set from the serial port and kept in
flash (see "The grid's layout").

## The bus

The node runs CAN FD with bit rate switching and ISO CRC: 500 kbit/s in
the arbitration phase and 2 Mbit/s in the data phase. The frames it
sends are classic CAN frames, which every CAN FD node takes.

Every node on a CAN bus must use the same bit timing. The node sets it
from the board's 40 MHz clock with a prescaler of 1:

| Phase | Time quanta | Segment 1 | Segment 2 | SJW | Sample point |
|---|---|---|---|---|---|
| Arbitration, 500 kbit/s | 80 | 63 | 16 | 16 | 80 % |
| Data, 2 Mbit/s | 20 | 15 | 4 | 4 | 80 % |

Segment 1 includes the propagation segment. The transmitter delay
compensation offset is 15 time quanta.

A frame that no other node acknowledges, as on a bus with no other node,
is given up after three attempts, so newer frames are not held up.

## What the node does

### The light

The ring is a light. LIGHT_CMD turns it on in a colour, or off. A press
of the button turns it over: off if it is on, on in its last colour if
it is off. The node sends LIGHT_STATE at once after each change and
after each LIGHT_CMD, and every 500 ms in between. A controlling node
that shows the light should show what LIGHT_STATE says.

### The lanes

LANE_CMD starts and stops the lanes. The node's grid is one half of a
strip, and the 10BASE-T1S node's grid the other half. With the
10BASE-T1S node's grid on the left:

```
         10BASE-T1S node            this node
        +-----------------+  +-----------------+
rows 0-2|  new  ------->  |  |  ------->  gone |   LANE_T1S, through the gateway
rows 3-4|                 |  |                 |   dark
rows 5-7|  gone <-------  |  |  <-------  new  |   LANE_CAN, through the gateway
        +-----------------+  +-----------------+
```

In the bottom rows, the next column of a wave enters at the node's far
edge every lane step and the columns move one step toward the other
grid. The column that leaves goes out as LANE_CAN, for the other node to
take in at its near edge. In the top rows the node takes each LANE_T1S
column in at its near edge and moves the lane one step, so both halves
move together. When the 10BASE-T1S node goes quiet, the gateway's
substitute frame fills the top rows with red until real columns come
again.

The colours come in waves. A wave is one colour over 8 columns, the
width of one grid. It is dim at both ends and bright in the middle, so
the eye follows one colour from one grid to the other. Column `i` of a
wave, 0 to 7, has its colour at the brightness
`0.5 - 0.5 * cos(2 * pi * (i + 0.5) / 8)`, a raised cosine. Each wave
has one of six colours, green, cyan, blue, violet, purple or yellow.
The node picks it at random and never takes the colour of the wave
before. At start-up the node seeds its picks from the RP2350's true
random number generator. So every start gives another order of
colours, and the 10BASE-T1S node picks its own. No wave is red, orange
or pink, because red means that a node went quiet.

A LANE_CAN frame carries the column's colour at the wave's brightness,
so the other node and any screen that shows the frames show the same
wave.

### The grid's layout

The grid is a chain of 64 pixels after the ring. Where the chain starts
and which way it runs depends on how the grid is mounted. The node
keeps the layout in flash and takes it from the serial port.

1. Type `grid`. The grid shows the chain pattern. White is on the
   chain's first pixel, red on the rest of its first row, and green on
   the first pixel of its second row.
2. Type `grid`, the corner of white (`tl`, `tr`, `bl` or `br`) and the
   way the red runs from there along an edge (`right`, `left`, `up` or
   `down`). Add `serp` when green sits at the far end of the red row,
   not next to white. For example `grid br up serp`.
3. The grid shows the check pattern. The layout is right when white is
   at the top left, red runs along the top and blue down the left side.
   `grid check` shows the pattern again.
4. `grid off` shows the lanes again.

A grid that shows the picture on its side or upside down needs no new
reading of the chain pattern. `grid rot` turns the picture a quarter
turn clockwise, as it is seen. `grid rot ccw` turns it a quarter turn
the other way, and `grid rot 180` half round. The node finds the layout
that shows the picture turned, keeps it in flash and prints it. The
grid goes on showing what it showed, turned.

The default layout is `tl right`. The 10BASE-T1S node takes the same
command on its console.

## What the pixels show

At start-up the whole chain shows red, then green, then blue, as a
self-test.

| Pixels | Meaning |
|---|---|
| Ring amber | The CAN controller does not run. The log says why, and the node tries again every second |
| Ring in a colour, or off | The light |
| Grid dark | The lanes are stopped |
| Waves of colour moving in the grid's top and bottom rows | The lanes run |
| Top rows filling with red | The substitute: the 10BASE-T1S node has gone quiet |

## Serial log and commands

`pio device monitor` shows the log: the CAN controller's start, error
state changes, the light's changes, button presses and the lanes
starting, stopping and taking the substitute. It also takes commands,
each ended by Enter:

| Command | Does |
|---|---|
| `s` | Prints the status: CAN error counters, frames sent and dropped, the light, the lanes, and counts of the frames taken |
| `grid` | Shows the grid's chain pattern |
| `grid <corner> <way> [serp]` | Sets the grid's layout, keeps it in flash and shows the check pattern (see "The grid's layout") |
| `grid rot [ccw \| 180]` | Turns the picture a quarter turn clockwise, a quarter turn the other way or half round, keeps the new layout in flash and prints it (see "The grid's layout") |
| `grid check` | Shows the check pattern with the layout in use |
| `grid off` | Shows the lanes again |
| `h` | Help |

## Checking the node on the bus

Put the node on a bus with at least one other node that runs the same bit
timing. The commands below are those of QNX's SocketCAN tools
(`can-read`, `can-write`) on a Raspberry Pi 4 running QNX 8.0, with the
CAN interface `can0` in the io-sock instance `/can`. On Linux,
`candump` and `cansend` from can-utils do the same.

The light's state, every 500 ms:

```sh
SOCK=/can can-read --fd -f 0x310,0x7ff -s 2 can0
```

Turn the light on in teal. The ring lights, and a LIGHT_STATE with
`01 00 80 80 01` comes at once:

```sh
SOCK=/can can-write -i 0x210 -d 01008080 can0
```

Start the lanes. The bottom rows start to move, and a LANE_CAN comes
every 125 ms:

```sh
SOCK=/can can-write -i 0x250 -d 01 can0
SOCK=/can can-read --fd -f 0x350,0x7ff -s 2 can0
```

Send a column to the top rows, then the substitute. The top rows fill
with red until the next column:

```sh
SOCK=/can can-write -i 0x150 -d 000000ff00 can0
SOCK=/can can-write -i 0x150 -d 0100ff0000 can0
```

The check passes when each step shows on the pixels and `s` in the log
shows no bad frames and no dropped frames.

## Licence

Apache-2.0. See [LICENSE](LICENSE). Every file carries an SPDX header or
is listed in [REUSE.toml](REUSE.toml).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Security problems go through
private reporting. See [SECURITY.md](SECURITY.md).
