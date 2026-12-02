# Predictive Input Buffer

Trajectory-based 1-2 frame press and release buffer for the **wave**.

When you press or release, the mod projects the wave's path a few physics ticks ahead.
If acting immediately would hit a hazard or the side of a block, but acting 1-2 frames
later would not, the input is delayed by the smallest amount that makes it safe.
If no delay helps, or the immediate input is already safe, the input is left untouched.

Other gamemodes are passed through unchanged.

## Settings
- **Max buffer (frames):** longest an input may be delayed (1 or 2 frames at 60 FPS).
- **Lookahead (ticks):** how far past the input the path is checked.
- **Log delayed inputs:** debug logging.
