# Fast forward and shared audio

[Board #126](https://zyperos.com/board/126) covers shared playback and
Bluetooth. [Board #14](https://zyperos.com/board/14) covers fast-forward sound.
Fast forward works independently of the shared output.

## What to check after an upgrade

Open **MENU > Sound** at Home, in a console list and in a game. Change
**Music in Games** in one menu and check the other two. Existing playlists, settings and
resume positions should still work.

| Mode | While a game is open | Volume controls |
|---|---|---|
| Off | Pause MP4 during play. Resume on exit only if the song was playing. | Game Volume |
| Music Only | Silence the game while MP4 plays. Bring game sound back when MP4 pauses. | Music Volume |
| Mix | Play both sources. Fast forward changes only the game. | Game Volume and Music Volume |

Set different levels in Mix, switch through all three modes, then return
to Mix. Both levels should be unchanged. **VOL+** and **VOL−** adjust
the output for both sources. Listen for a change on a Bluetooth headset
that supports absolute volume and one that does not. On USB Bluetooth,
ZyperOS uses BlueALSA software volume when the headset lacks native
volume control. A moving volume bar alone cannot verify playback.

## Try fast forward

Use **Rewind and Speed > Sound > Follow Speed** (the default). Step
through 1.5×, 2×, 3× and Max, then go back to 1×. The pitch should follow
the speed the game reaches. **Off** silences the game during fast forward
and leaves the player's tempo alone. Cores that stop delivering samples
when they see GET_FASTFORWARDING can still be silent.

The cause of the common silence is proven. In d16a5d58c the Diatom host
discarded core samples and passed zeros to the resampler on every fast
turn. The new test records what drains from the virtual device, including
empty periods. Run it headless from the repository root.

~~~sh
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy make -C diatom check-fastforward
make check-hotkeys check-audioout check-pcmmix
~~~

On Linux, check-pcmmix runs the actual worker with a simulated output.
It checks simultaneous stereo inputs, cursor wrap, full rings, a player seek, mute,
peaks, one output across source changes, a headset reconnect under the
same name and an open failure affecting both producers.

## Try simultaneous music and game sound

Install a complete payload. The packaging script checks the launcher,
Diatom and mp4d for the same shared audio protocol and includes
`ZyperOS/mix-v1` when all three support it. The launcher script exports a
session name to the matching programs. A legacy payload without that
file keeps the individual outputs and hides the extra controls. The old
userdata pilot file has no effect.

1. In **MENU > Sound**, leave **Music in Games** on **Music Only**.
   Start MP4 and launch a game. Pause MP4 and listen for the game.
2. Choose **Mix**, set **Game Volume** to 70% and **Music Volume** to 30%,
   and launch the same game. Verify both sources and restart the handheld
   to check that all three settings persist.
3. With a game paused, press SELECT then A to open MP4. Seek inside the track,
   resume the game and change speed. Only the game should change pitch.
   Repeat with **Rewind and Speed > Sound** set to **Off**.
4. With a song playing, choose **Off** at Home. The song should continue
   until you launch a game. Only **Game Volume** should appear. Check the
   song stays paused through the game and its menu, then resumes at the
   same position on exit. Repeat with a song you paused before launch.
   It should stay paused on exit.
5. Switch from **Mix** to **Off** while a game is open, then back to
   **Mix**. Check the music pauses and resumes, both levels are unchanged,
   and the headset stays connected. Repeat after restarting with **Off** saved.

The launcher binds a listener after the first draw on the home path or
alongside a direct launch. The worker opens the selected PCM on demand.
The game, player, menu music, UI and video previews each feed a separate
48 kHz stereo ring.
The worker sums corresponding channels, limits peaks and ramps in on the
new device. EQ stays in the existing source paths. A failed output stops
the mix for that route. Check the log for `mix:` errors. A producer must
never open the speaker on its own after a failed headset connection.

## Handheld release checks

- Alternate baseline and candidate builds on the same handheld, card,
  game and save. Measure power to home, launch to first displayed frame,
  first audible tone, direct resume and state load. Include premapped and
  cold cores, a relaunch and a core switch. Record median, p95, memory,
  CPU and achieved Max speed with and without music and a headset.
- Play a steady music tone and a different game tone. Listen for each
  across launch, speed changes, pause, seek, resume and exit. Check the
  playhead, gain, mute, UI clicks and speaker and headphone EQ. Capture
  gaps, repeated samples, queued delay and output opens. Diatom tracks
  the game ring separately from the hardware buffer. End-to-end latency
  and continuity still need measurement.
- Switch between speaker, jack, USB DAC and a ready Bluetooth sink. Test
  disconnect, same-peer reconnect, failed open, suspend and launcher
  restart. Require one audible destination. Measure handoff gaps since
  the worker closes the old PCM before opening the next one.
- Qualify built-in and USB radios with a controller connected. Verify
  controller-only pairing leaves the audio route unchanged. Test ports
  and standalone games separately because they can open their own PCMs.
