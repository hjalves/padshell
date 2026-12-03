---
title: "padshell 0.0.4: a radio, and skins"
date: 2026-12-03T12:00:00Z
draft: true
summary: "A radio app that keeps playing while you type and browse, and two new skins that change the look of the whole shell."
---
padshell 0.0.4 is out. It adds a fourth app, an internet radio, and lets
you change the look of the whole shell with skins.

## Radio

The new **radio** app sits next to gemini, notes and tutor. It has five
built-in stations:

- Groove Salad (SomaFM): ambient and downtempo
- Drone Zone (SomaFM): atmospheric textures, minimal beats
- Christmas Lounge (SomaFM): holiday grooves and winter lounge
- Venice Classic Radio: classical music from Venice
- Lofi 24/7: lo-fi hip-hop

![The radio playing Groove Salad, with the song's title below the list](radio.png)

Pick a station with the D-pad and press A to play it. The music keeps
going when you switch to another app, so you can write notes or read
Gemini pages with something on in the background. The song that's playing
is shown under the list.

Under the hood, a worker thread reads the stream, picks out the song
titles that internet radio sends between the audio, decodes the MP3 and
queues it for the speakers, with a second of buffer. If a stream drops,
the radio reconnects, trying the station's other servers in turn.

That thread follows the rule from
[an earlier entry](../threads-on-the-switch/): it is stopped and joined
before padshell exits, so it can't outlive the app.

For now the radio only plays MP3 streams over plain HTTP, the stations are
fixed, and playback stops when the console goes to sleep.

## Skins

Until now padshell had one look, which themes, fonts and backgrounds could
recolour. The layout itself is now a setting too, the first item in
settings → appearance:

- **flat**: the familiar layout, and still the default
- **hud**: a sci-fi cockpit display, with cut-corner panels, uppercase
  readouts, slanted button chips and segmented gauges
- **block**: neo-brutalist, with thick outlines, hard offset shadows and
  keys that sink into their shadow while held

![The radio in the hud skin, playing Venice Classic Radio](hud.png)

![The notes editor in the block skin, mid-tap](block.png)

Skins combine with any theme, font and background, and switch live from
the settings.

A few more were tried along the way: three other skins (calm, rail and
swiss) and two backgrounds (nebula and ripples). They didn't make the
cut and were removed before the release. If you had picked nebula or
ripples in 0.0.3, your background is now *none*; ten choices remain.

## Also new

- **Battery level** next to the clock: green while charging, red when it
  gets low.
- **Smaller margins**: down to 8 px at the sides and 10 px at the top and
  bottom, for screens that show the whole picture, like the console's own
  screen or a TV with overscan turned off.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Notes, bookmarks, identities and settings from earlier
versions are kept.

[padshell 0.0.4 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.4)
