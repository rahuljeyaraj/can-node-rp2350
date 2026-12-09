<!--
SPDX-FileCopyrightText: 2026 Rahul Jeyaraj
SPDX-License-Identifier: Apache-2.0
-->

# Frames

The node takes three frames and sends two. The identifiers are this
project's own, not a standard. All five are classic CAN data frames with
11-bit identifiers. The node ignores remote frames, frames with 29-bit
identifiers and frames with other identifiers, and counts them.

| Identifier | Name | From | To | Length |
|---|---|---|---|---|
| `0x150` | LANE_T1S | the 10BASE-T1S node, through the gateway | this node | 5 |
| `0x210` | LIGHT_CMD | a controlling node, such as the gateway's host | this node | 4 |
| `0x250` | LANE_CMD | a controlling node | this node | 1 |
| `0x310` | LIGHT_STATE | this node | any node | 5 |
| `0x350` | LANE_CAN | this node | the 10BASE-T1S node, through the gateway | 5 |

A frame may be longer than its length in the table: the node reads only
the bytes it needs. A shorter frame, or one with a value the table below
does not allow, is dropped and counted as bad.

## LIGHT_CMD (0x210)

Turns the ring light on or off.

| Byte | Meaning |
|---|---|
| 0 | `0` off, `1` on |
| 1 to 3 | The colour: red, green, blue, 0 to 255 each. Used only with `1`. |

Off keeps the colour, so the button turns the light back on in it. The
node answers every LIGHT_CMD with a LIGHT_STATE at once, also when
nothing changed.

## LIGHT_STATE (0x310)

The state of the ring light. The node sends it at once when the light
changes or a LIGHT_CMD comes, and every 500 ms in between.

| Byte | Meaning |
|---|---|
| 0 | `0` off, `1` on |
| 1 to 3 | The colour: red, green, blue |
| 4 | What set the state: `0` nothing since start-up, `1` a LIGHT_CMD, `2` the node's button |

A controlling node that shows the light's state should take it from
LIGHT_STATE, not from the LIGHT_CMD it sent. Then it shows what the node
did, including a press of the node's button.

## LANE_CMD (0x250)

Starts or stops the lanes.

| Byte | Meaning |
|---|---|
| 0 | `0` stop, `1` run |

Starting clears both lanes. Stopping clears them and turns the grid off.
A command that repeats the current state changes nothing, so a
controlling node may send it more than once.

## LANE_T1S (0x150) and LANE_CAN (0x350)

One column of a lane: the column that left the sender's grid at the edge
next to the receiver's grid.

| Byte | Meaning |
|---|---|
| 0 | Flags. Bit 0 set: substitute (below). Other bits `0`. |
| 1 | Sequence number, one more for each column, wrapping from 255 to 0 |
| 2 to 4 | The column's colour: red, green, blue. All three rows of the column show it. |

The node sends LANE_CAN every lane step (125 ms by default) while the
lanes run. The first eight are dark: they are the columns of the empty
lane that the first wave pushes out. After them come the waves, each
one colour over eight columns that grows bright and fades again. The
sender picks each wave's colour at random (see "The lanes" in
README.md). Bytes 2 to 4 carry the column's colour at
the wave's brightness, before the sender scales it for its own pixels.
No wave is red, orange or pink.

The incoming lane moves one column for each LANE_T1S, so it moves in
step with the 10BASE-T1S node's grid. A gap in the sequence numbers is
counted as lost columns. LANE_T1S frames that come while the lanes are
stopped are counted and dropped.

### Substitute

When the 10BASE-T1S node goes quiet, the gateway sends one frame in its
place, with bit 0 of the flags set and a fixed colour: red. The node then
fills its incoming lane with that colour, one column per lane step, as
if the frames still came. The next LANE_T1S without the flag ends it,
and the new columns push the red out.

## Gateway routes

These routes for [qnx-t1s-can-gateway](https://github.com/rahuljeyaraj/qnx-t1s-can-gateway)
pass the lanes between the two buses. Each sends the substitute when its
source has been quiet for 500 ms, four lane steps.

```
route lane_to_can
	from		t1s 0x150
	to		can
	timeout		500 01 00 ff 00 00
end

route lane_to_t1s
	from		can 0x350
	to		t1s
	timeout		500 01 00 ff 00 00
end
```

LIGHT_CMD, LANE_CMD and LIGHT_STATE need no route when the controlling
node is the gateway's host: it sends and reads them on the CAN bus
itself. The 10BASE-T1S node takes LANE_CMD too, so a third route passes
it to the 10BASE-T1S bus.

```
route lane_cmd
	from		can 0x250
	to		t1s
end
```

The demo's configuration of the gateway, with these routes, is
`config/gateway.conf.example` of
[qnx-demo-app](https://github.com/rahuljeyaraj/qnx-demo-app).
