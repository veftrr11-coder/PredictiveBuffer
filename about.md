# Predictive Input Buffer

Trajectory-based 1-2 frame press and release buffer for **every gamemode**:
cube, ship, ball, UFO, wave, robot, spider and swing.

When you press or release, the mod simulates your icon a short time ahead.
If acting immediately would crash you, but acting 1-2 frames later would not,
the input is delayed by the smallest amount that makes it safe.
Otherwise the input goes through untouched.

It never delays a press while you're touching an orb, and it stays off in
platformer mode, on slopes, during dashes and in sideways gravity.

## Settings
- **Max buffer (frames):** longest an input may be delayed (1 or 2 frames at 60 FPS).
- **Lookahead:** how far ahead the path is checked. Wave and ship use a short one;
  the jumping modes use a longer one because each click starts a full arc.
- **Buffer in (mode):** turn the buffer on or off per gamemode.
- **Log delayed inputs:** debug logging.

Note: this changes your inputs, so it counts as a hack. Turn it off for runs you plan to submit to demon lists.
