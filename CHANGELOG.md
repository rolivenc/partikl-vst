# PARTIKL changelog

## 1.0.1
**Sound**
- Ring: notes from an earlier chord no longer come back when you switch to that chord again.
- Sounds that start or stop abruptly (like a plain sine) no longer trigger a burst of chord notes.
- Shimmer: no more burst of grains when sound returns after silence (2048 / 4096 windows with high Density).
- Echo: synced echoes stay on the beat at slow tempos (1/1 now works down to 40 BPM; below that it uses half the note).
- Mix, Echo and Feed no longer click when automated.

**Performance**
- Uses about a third less CPU on Windows (new FFT and faster maths), and less on macOS too. The sound is the same.
- The spectrum display costs nothing while the window is closed.

**In your DAW**
- Hi-Quality: bypassing PARTIKL keeps the track in time.
- Hi-Quality: the reported latency stays correct after a safety reset.

**Activation**
- A lost connection or a folder that can't be written no longer uses up one of your 3 computers.
- Activating PARTIKL in one window unlocks the others too.

**Other**
- About: link to the PARTIKL video tutorial.
- PARTIKL no longer writes a log file during normal use, only when a safety reset happens.

Projects and presets from 1.0.0 open as before.

## 1.0.0
- First release.
