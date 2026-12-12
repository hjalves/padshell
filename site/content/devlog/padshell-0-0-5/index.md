---
title: "padshell 0.0.5: files and a terminal"
date: 2026-12-12T17:00:00Z
draft: true
summary: "Two new apps that reach other computers: a terminal over SSH, and files, which manages the SD card or a computer's files over SFTP and takes over from notes."
---
padshell 0.0.5 is out. Its two new apps reach past the console: a
**terminal** for another computer's shell, and **files**, which manages
files on the SD card or on that computer. Files also takes over from
notes, which is gone.

## Terminal

The terminal app opens a shell on another computer over SSH. Press + for
the connections: each one has a name, a host, a port, a user and, if you
like, a saved password. A connects, Y edits, X deletes. The first time
you connect, padshell shows the server's key and asks whether to trust
it; if that key ever changes, you get a warning.

![The terminal connected to a home server, after ls and cat todo.txt](terminal.png)

Typing is the same multi-tap as everywhere else. Holding ZR turns the
buttons into a terminal's keys: A is Enter, B Backspace, Y Tab, X Ctrl-C,
the D-pad the arrow keys, L Ctrl for the next letter and R Esc. The hints
at the bottom change to match while ZR is held.

Under the hood, libssh2 runs the connection on its own thread and
libvterm keeps track of the screen, the same way a desktop terminal
does. As in [an earlier entry](../threads-on-the-switch/), that thread
is stopped and joined before padshell exits.

## Files

Files manages files where they are, with nothing copied between places.
Press + and pick where to look: **this Switch** (its SD card) or one of
the terminal's saved connections, over SFTP.

![Files on the SD card, in padshell's own folder (the desktop build calls it this computer)](files.png)

Folders come first, with sizes and dates. The D-pad picks, either stick
scrolls, A opens and B goes up a folder. Y makes a new text file and X a
new folder; the + menu has rename, delete, refresh, hidden files and the
connections.

![Files on the home server, over SFTP](files-sftp.png)

A text file opens in the editor that used to be notes, and + saves it
back where it came from, keeping Windows line ends if it had them. Images
open fitted to the screen. If the connection was lost, after the console
slept for example, the next thing you do connects again.

### Goodbye, notes

With an editor in files, the notes app was one too many, so it's gone.
Your `notes.txt` is still there: files → this Switch opens in padshell's
folder with it selected. As before, changes to a file on the Switch are
saved when you switch apps or quit.

## Help in every app

Every app's + menu now has **help**: a page of that app's controls, drawn
with the buttons of the controller you're holding.

## Also new

- **Capitals**: hold a letter's button to type it in uppercase.
- **Undo and redo** on ZR + Y and ZR + X, in the editor and in text
  fields. They replace delete word and delete line.
- **Falling words**, a game in the tutor menu: words made of the letters
  you've learned so far drift down the screen, and you type them before
  they land.
- The tutor has a **hints** setting, to practise without the lit-up next
  button.
- padshell starts on a **home screen** instead of opening an app; − or A
  opens the apps.
- **Gemini**: X reloads, and with ZR held the D-pad jumps to the top or
  bottom, B goes home, Y up a level and X toggles the bookmark.
- **Focus mode** now hides the button hints in every app.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Notes, bookmarks, identities and settings from earlier
versions are kept.

[padshell 0.0.5 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.5)
