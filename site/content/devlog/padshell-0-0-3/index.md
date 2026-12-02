---
title: "padshell 0.0.3: a typing tutor, a faster alphabet and twelve backgrounds"
date: 2026-12-02T12:00:00Z
draft: true
summary: "A new letter layout that needs a third fewer presses, a tutor app to learn it, twelve animated backgrounds, QR codes for web links and settings for TVs that crop the picture."
---
padshell 0.0.3 is out, a day after 0.0.2. This release is about typing
faster, and about learning how.

## A faster alphabet

Until now padshell grouped the letters like a phone keypad: `abc` on one
button, `def` on the next. It's easy to learn, but it wasn't designed for
speed. Typing English this way takes about 2.1 presses per letter.

The new **fast** layout groups the letters differently. It was found by
optimising on real English text, padshell's own README and this devlog,
for two things: as few presses as possible, and as few pairs of
consecutive letters on the same button. Those pairs are slow, because the
first letter has to commit before you can start the second. The result
takes about 1.5 presses per letter, with a third as many same-button
pairs. Vowels lead on the face buttons and consonants on the D-pad.

The **abc** layout stays the default; choose between them in the settings.
The **commit delay**, the pause before a letter is accepted, can now be set
from 250 ms to 1500 ms. Below about 250 ms, letters that need several
presses commit before the next press lands.

The symbols on ZL were redone too: every printable ASCII symbol is now
there exactly once, the most used ones first.

## Learning it: the tutor

A new layout is only faster once your thumbs know it, so padshell has a
third app: a **typing tutor**, next to gemini and notes. It teaches the
layout chosen in the settings, using the real multi-tap input.

![The tutor in lesson 5: two words done, and a hint for the next letter](tutor.png)

Each layout has eight lessons. Three warm-ups use only the four face
buttons, and each later lesson adds a few letters, practised with common
English words. A wrong character flashes and doesn't advance. If you
pause, the next character's button lights up with how many presses it
needs. At the end you see your speed, accuracy and presses per letter, and
95% accuracy passes.

## Twelve backgrounds

The starfield behind the text got company. The old starfield on/off setting is now a **background** setting with
twelve choices: starfield, nebula, constellations, fireflies, meteors,
snow, tunnel, aurora, orbits, ripples, grid, or none. They all use the
theme's colours and stay dim behind the text. Ripples spread rings from
each button you press, from where that button sits on the controller. The
grid flies through an endless wireframe valley:

![The notes editor over the grid background](grid.png)

## Made for the TV

Some TVs crop the edges of the picture. Two new settings, **side margins**
and **top & bottom margins**, move everything in from the screen edges.

Clicking the left stick turns on **focus mode**: it hides the top bar and,
in notes and on browser pages, the status line and button hints, leaving
more room for text.

## Web links as QR codes

padshell only speaks Gemini, but Gemini pages often link to websites.
Following an http or https link now shows the address as a **QR code**, so
you can open it on your phone. The QR encoder was written for padshell
from scratch and has its own unit tests.

![A web link shown as a QR code](qr.png)

The selected link's full address now also shows above the button hints,
so you can see where a link goes before you open it.

## Smaller things

- Settings are split into pages: appearance, input and system. The system
  page shows the padshell version.
- On a PC, the buttons and their labels follow the controller you use: a
  Switch Pro Controller gets Nintendo's layout, other pads Xbox's. A
  setting can override it.
- For developers: an **nxlink listener** setting lets padshell receive a
  new build from `nxlink` and restart into it, without going back to the
  Homebrew Menu. It accepts files from anyone on your network while it's
  on, so it is off by default.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Notes, bookmarks, identities and settings from earlier
versions are kept.

[padshell 0.0.3 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.3)
