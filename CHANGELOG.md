<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.1.0] - 2026-12-12

The first release.

### Added

- Firmware for a Seeed Studio XIAO RP2350 with a Soldered MCP2518FD CAN
  FD board (333020), a WS2812 chain of a ring and a grid, and a push
  button.
- CAN FD at 500 kbit/s and 2 Mbit/s with fixed bit timing. The node
  restarts the controller if it leaves CAN FD mode or stays bus-off,
  and tries again every second while the board does not answer.
- The ring is a light: LIGHT_CMD turns it on or off, the button turns it
  over, and LIGHT_STATE reports it on every change and every 500 ms.
- The grid shows two lanes that flow between this node and a 10BASE-T1S
  node through a gateway: LANE_CAN out, LANE_T1S in, and LANE_CMD to
  start and stop them. The gateway's substitute frame fills the incoming
  lane until real columns come again.
- The outgoing lane is a train of waves: one colour over a grid's width,
  dim at both ends and bright in the middle (a raised cosine). Each wave
  takes one of green, cyan, blue, violet, purple and yellow at random,
  never the colour of the wave before. The RP2350's true random number
  generator seeds the picks at each start. No wave is red, orange or
  pink, so red still means a node went quiet. LANE_CAN carries each
  column at the wave's brightness.
- The pixel chain shows red, green and blue at start-up as a self-test.
  The ring shows amber while the CAN controller does not run.
- Settings for the pins, the brightest channel values of the grid and
  the ring, the side of the 10BASE-T1S node's grid, the lane step, the
  LIGHT_STATE period, the light's first colour and the debounce time. The ring, behind a diffuser, runs at full
  brightness by default, and the light starts yellow. The grid's
  brightest channel value is 13 by default, a twentieth of full, so that
  it does not burn out white on camera. Up to 160 suits a chain fed from
  USB.
- Serial commands for the status and the grid's layout. `grid` shows
  the chain pattern, `grid <corner> <way> [serp]` sets the layout as it
  is seen and keeps it in flash, `grid rot [ccw | 180]` turns the
  picture and keeps the turned layout, and `grid check` shows a check
  pattern. The same command is on the 10BASE-T1S node.
- Host tests of the node's logic and the grid layout.

[unreleased]: https://github.com/rahuljeyaraj/can-node-rp2350/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/rahuljeyaraj/can-node-rp2350/releases/tag/v0.1.0
