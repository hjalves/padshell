---
title: "padshell 0.0.2: images, identities and new buttons"
date: 2026-12-01T12:00:00Z
draft: true
summary: "The Gemini browser shows images and ANSI colours, signs in with client certificates and takes multi-line input. Typing got simpler, and every push is now built and tested."
---
Two weeks after the first release, padshell 0.0.2 is out. Most of the
changes are in the Gemini browser, but the way you type changed too, in the
notes editor and in every text field.

## Buttons that mean what they say

On the Switch, A goes forward and B goes back, in every menu. padshell's
typing commands didn't follow that: they were laid out by position, from a
design made for an Xbox controller. Now the commands held with ZR follow the
console's own convention:

- ZR + A: newline (in a one-line text field: send)
- ZR + B: backspace
- ZR + Y: delete the previous word
- ZR + X: delete the line

Space was the most awkward character to type, because it needed a chord. It
now has its own button: **R** types a space, and holding it repeats. In the
browser's text fields, + sends and ZR + + cancels.

## Images

Links to PNG, JPEG, GIF, WebP and BMP files now open as a page of their own,
fitted to the screen, with the image's size in the status line.

![An image page in the browser](image.png)

The console has little memory to spare, so padshell reads an image's size
from its header before decoding it, refuses anything over 16 megapixels, and
scales big images down to the screen. Only images close by in the history
keep their pixels; going further back fetches them again.

## Identities

Some Gemini sites, like forums, ask for a *client certificate*: a key pair
that identifies you instead of a password. padshell calls them identities.
When a page asks for one, you can make a new identity on the console and
name it with multi-tap, or pick one you already have.

![Choosing an identity for a page that asks for one](identities.png)

An identity is only sent to the page that asked for it and the pages below
it, never to another site. In the identity menu, Y renames the highlighted
identity and X deletes it.

One caveat: the keys are stored unencrypted on the SD card, and there is no
way to import or export them yet.

## Longer answers and ANSI colours

When a capsule asks a question, the input field can now hold several lines:
ZR + A adds a line break, and a counter shows how close the request is to
Gemini's 1024-byte limit.

Some capsules decorate their pages with ANSI colour codes, the escape
sequences terminals use. padshell now draws them, with 16, 256 and 24-bit colours, backgrounds, bold and reverse.

![ANSI colours in a preformatted block](ansi.png)

Here is a plant from [astrobotany](gemini://astrobotany.mozz.us/), a Gemini
game where you grow a plant and water it every day. Right now it is a
Christmas tree:

![An astrobotany plant drawn as an ANSI Christmas tree](astrobotany-top.png)

![The bottom of the same page: the tree's trunk, its sign and the plant's stats](astrobotany-bottom.png)

## Built on every push

The project now has continuous integration. Every push is built for desktop
Linux with both GCC and Clang, with warnings treated as errors, and the tests
run under AddressSanitizer and UndefinedBehaviorSanitizer. The Switch build
runs too, and the `padshell.nro` in the 0.0.2 release is the one CI built.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Notes, bookmarks and settings from 0.0.1 are kept.

[padshell 0.0.2 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.2)
