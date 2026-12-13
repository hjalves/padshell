---
title: "padshell 0.0.7: chat, and a new launcher"
date: 2026-12-13T18:44:00Z
summary: "An IRC client made for the soju bouncer, a launcher of tiles that show what each app is doing, two new skins, and radio stations you can edit."
draft: true
---
padshell 0.0.7 is out. It adds a sixth app, **chat**, an IRC client made
for the soju bouncer. Pressing − now opens a row of tiles instead of a
list, and there are two new skins.

## Chat

IRC suits a gamepad better than you might expect. Most of what happens
in a channel is reading, and replies are short. Typing them with
multi-tap is slower than on a keyboard, but no slower than in the
console or the editor.

![Chat in the #padshell channel, with a reply being typed](chat.png)

Chat is built around [soju](https://soju.im/), an IRC bouncer: a server
that stays connected to your networks while your clients come and go.
Connected to soju, chat opens every network the bouncer has, with each
channel's recent history, so you see what was said while the Switch was
asleep. What you read is marked read on your other clients too, so the
same messages don't show up as new on your laptop later.

Each network, channel and conversation is a tab along the top. ZR + L
and ZR + R move between them, and each tab counts its unread messages,
in red when someone mentions you. You type a message with multi-tap and
send it with ZR + A. ZR + Y completes a nick, and pressing it again
cycles through the other matches. Commands start with /, as in any IRC
client: /join, /me, /msg, /query and the rest. Anything chat doesn't
know goes to the server as it is, such as /whois. The left stick
scrolls back through the messages smoothly.

Connections use TLS. As in the Gemini browser and the console, the
server's key is trusted the first time you connect, and you're asked
again only if it changes.

## A launcher of tiles

The list that − used to open had grown long, with chat added, and the
apps all looked alike in it. Now it opens a row of tiles, one per app, each
showing what the app is doing: the song on the radio, or the networks
chat is on and how many messages are unread. Games, settings and quit
sit in a quieter row underneath.

![The tiles launcher, with the radio playing and three unread messages in chat](tiles.png)

Settings → appearance → **launcher** has two other layouts. The
**carousel** shows one large tile with room for more detail, its
neighbours at the sides:

![The carousel launcher in the hud skin, with the radio in the middle](carousel.png)

The **dock** is a strip along the bottom, with the app you're in still
showing above it:

![The dock launcher in the window skin, over the radio](dock.png)

The old **list** is still there too. Each skin draws the launcher its
own way: the hud cuts the tiles' corners and brackets the selected one,
and the window skin draws them as bevelled boxes.

## Two new skins

**Window** makes padshell look like a desktop, with a menu bar across
the top, each app in a window with a title bar, and bevelled keys that
press in while held. **Rail** moves the shell's bar into a column down
the left, with the app's name large and the clock at the bottom. The
dock picture above shows the window skin.

## Radio

The stations now live in `stations.ini`, in padshell's data folder,
so you can add your own. *Reload stations* in the radio's menu reads the
file again without restarting. Venice Classic Radio's **Auditorium**
channel and RTP's **Antena 1** and **Antena 3** joined the built-in list.

Venice Classic Radio sends very long song titles, with the work, the
performers and the conductor. Fitting one into its line used to take a
third of a second per frame on the Switch. It's now worked out once and
remembered. The station also sends accented names encoded twice, so
"Árpád Joó" arrived as a garble with a character padshell couldn't draw.
Titles like that are now repaired as they come in.

## Also new

- In files, left and right open the previous or next file in the folder,
  from a text preview or an image.
- Deleting a folder in files deletes everything in it, on the SD card and
  over SFTP.
- The terminal is now called **console**.
- Menus that don't fit on the screen scroll, with arrows when there's
  more. Before, a channel with forty people squeezed its people list into
  rows a few pixels tall.

## Get it

Copy `padshell.nro` to `/switch/` on the SD card and start it from the
Homebrew Menu. Files, connections, bookmarks, settings and scores from
earlier versions are kept.

[padshell 0.0.7 on GitHub](https://github.com/hjalves/padshell/releases/tag/v0.0.7)
