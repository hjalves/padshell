---
title: "padshell 0.0.6: games for learning the letters"
date: 2026-12-13T13:35:00Z
draft: true
summary: "A games menu with three small games that drill the letter layout, falling words with a speed setting, practice on letters you choose in the tutor, and a files preview that highlights what it shows."
---
padshell 0.0.6 is out. Its biggest change is a new **games** entry in
the launcher. It holds the tutor, falling words and three small games,
each drilling a different part of the letter layout. Files also gets a
preview with highlighting, and the terminal's colours are easier to read.

## A menu of games

Typing with multi-tap on a gamepad comes down to knowing which button
each letter is on, and how many presses away it is. The tutor's lessons
teach that step by step. The games are a quicker way to practise it, a
minute or two at a time.

![The games menu: tutor, falling words, count down, hidden word and lanes](games.png)

Several prototypes were tried, and three were kept.

### Count down

A letter appears with a clock under it. Type it before the clock runs
out. Letters further along their button take more presses, so they get
more time and are worth more. They also come up more often, since those
are the ones that need the practice. After a miss, the game shows the
button and where on it the letter was.

![Count down, with the letter o and its clock](count-down.png)

### Hidden word

Guess a five-letter word in six tries. Each letter of a guess is marked
as in the right place, in the word but elsewhere, or not in it at all.
The button groups on the right are coloured the same way, so you can see
at a glance which letters, and which buttons, are still worth trying.

![Hidden word after two guesses, stone and heart](hidden-word.png)

### Lanes

Notes fall down eight lanes, one for each letter button, and you hit
them as they cross the line. The notes spell words, and each letter is
its button pressed as many times as it takes. That way the rhythm you
play is the same as the one you type. The first note of each letter
shows the letter. A missed letter costs one of five lives.

![Lanes, with the notes for sing falling](lanes.png)

## Letters and speed

Every game has a **letters** setting in its menu, and so do falling
words and the tutor. You can turn each letter button on or off and pick
how many letters of each to use: all of them, only the one-press
letters, or up to two or three. The choice is shared, so what you set
in one game is used by the others.

![The letters menu, with two buttons off and up to two letters per button](letters.png)

Count down, lanes and falling words also have a **speed** setting
(slow, normal, fast or very fast), and each speed keeps its own best
score.

## Falling words and the tutor

**Falling words** has moved out of the tutor's menu and is now a game of
its own, with the new speed and letters settings. Your best score from
0.0.5 comes with it.

The tutor has a new **practice** mode, which types text made only of
the letters you choose instead of following a lesson. The layout that
used to be called *fast* is now **nrst**, after its D-pad's one-press
letters. Your settings and lesson progress are kept.

## A preview in files

Text files now open in a preview first: the D-pad or sticks scroll, A
edits and B goes back to the folder. The preview highlights Markdown,
Gemtext, config files, logs and diffs, using the theme's colours.

![The preview of a Markdown file, with headings, tasks, code and a quote highlighted](preview.png)

The editor also has a **text size** setting, under settings → files. The
old size, medium, is good for writing notes from across the room. Small
fits about 11 lines of 60 columns, which is better for config files.

## Also new

- **Terminal colours**: a tuned palette, the new default, keeps every
  ANSI colour readable on every theme. The dark blue that was almost
  invisible on black is gone. It's under settings → terminal.
- More symbols that terminal programs use now show, such as Braille
  spinners and the marks in Claude Code's interface. They come from
  small subsets of the Noto symbol fonts.
- The terminal comes before radio in the launcher.
- nxlink sends work again after the console sleeps, without restarting
  padshell.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Files, connections, bookmarks, settings and scores from
earlier versions are kept.

[padshell 0.0.6 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.6)
