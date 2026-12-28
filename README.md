# padshell

[![ci](https://github.com/hjalves/padshell/actions/workflows/ci.yml/badge.svg)](https://github.com/hjalves/padshell/actions/workflows/ci.yml)

A Nintendo Switch homebrew "shell": a set of apps in one process, driven
entirely by the gamepad. It has six apps and six games so far, picked
from the launcher (−): **files**, the SD card's files or another computer's
over SFTP, with a text editor you type into with phone-style multi-tap on
the face buttons and D-pad (no on-screen keyboard); **gemini**, a browser
for the [Gemini protocol](https://geminiprotocol.net/); **console**, an SSH
terminal; **chat**, an IRC client made for the soju bouncer; **radio**,
internet radio; **weather**, forecasts from MET Norway; and, under **games**, **tutor**,
lessons for learning to type that way, **rain**, a typing game of falling words,
**spells**, battles fought by typing words, and three small games for
learning the letter layout (**sprint**, **guess** and **lanes**).

padshell is vibe coded: written with an AI coding assistant. Its
development log is at <https://hjalves.github.io/padshell/>.

![padshell text editor in the sunset theme, mid-tap](docs/screenshot.png)

The same code builds for desktop Linux and macOS (SDL2), so you can iterate without
copying to the console.

## Screen

A slim top bar (brand, counts, clock), a large document with characters
coloured by kind, and a status line of flat button badges with their groups.
While a character is being selected it appears at the cursor in its button's
colour, the status line shows its cycle, and a bar counts down to the
commit. Tags on the right show caps and the current mode. That is the
default skin, *flat*; the others (see Settings) arrange the same things
differently.

**Focus mode** (click the left stick; again to leave) hides the top bar.
In the text editor it also hides the counts and the status line, leaving three more
lines of text and the commit bar; the status line comes back while ZL or ZR
is held. Browser pages lose the address, status and button hints too, and
keep the selected link's address. The tutor, menus and browser prompts
keep their hints. It isn't saved: padshell always starts without it.

## Settings

Press − and choose *settings*, then one of its pages. **Appearance**
has the **skin**, the colour **theme**, the **font**, the moving
**background**, the two **margins** and the **launcher**; **input** has the **buttons** layout, the **letters**
layout and the **commit delay**. Each is independent of the others.
**System** has the **nxlink listener**, the **stats overlay** and shows the screen's current
**resolution** (the real output in pixels, such as 1280 × 720 handheld or
1920 × 1080 docked) and the **version**. After those come the apps' own
settings: **files** has the **editor text size**, **console** the
terminal's **colours**, and **weather** its **hours**: the forecast for
the next hours every hour, or every 3 hours.
Highlight one and press A, or D-pad left/right, to change it while the menu
stays open as a preview; B goes back a page. They are saved in
`settings.ini` in padshell's data folder (`skin=flat`, `theme=sunset`, `font=space-mono`,
`background=grid`, `buttons=auto`, `letters=abc`, `commit=1000`,
`side_margin=64`, `top_margin=42`, `launcher=tiles`, `editor_size=medium`, `term_colors=tuned`, `weather_hours=1`, `stats=off`; an older `starfield=on` still loads as
the starfield and `skin=layout` as flat).

The **stats overlay** puts a small panel in the bottom-right corner, over
every app and skin, refreshed twice a second: frames per second and the
slowest frame, the time each frame spends updating and drawing, the
memory in use (on the Switch, of what padshell may use) and malloc's heap,
the cached text (glyphs, strings, fonts), the threads (desktop only), the network bytes
coming in (radio, weather, chat, gemini; not SSH) and the output size.

**Buttons** picks where confirm (A) and back (B) are and which labels the
hints show: *nintendo* (A on the right), *xbox* (A at the bottom), or *auto*,
which follows the controller (see Desktop testing; the Switch is always
nintendo) and shows what it picked. Typing is by button position either way.

#### Checking the skins

`tools/contact-sheet.sh [build dir] [out dir]` runs padshell with a scratch
data folder and writes a contact sheet per skin, `sheet-<skin>-default.png`
and `sheet-<skin>-extreme.png`: the home screen, the launcher, and every app
with and without its + menu, first at the default settings and then at the
widest margins with the widest font. Each picture is captioned with the
layout notes it made, the places where something didn't fit and was
shortened or left out (it takes about a minute). The same notes go to the
log while padshell runs with `PADSHELL_LAYOUT=1` set.

**Letters** picks the letter groups (see Entering text): *abc*, in
phone-keypad order, or *nrst*, grouped by how often letters are used
(named after its D-pad's one-press letters; called *fast* before 0.0.6,
and `letters=fast` still loads as it).
**Commit delay** is how long a previewed character waits before it is
committed: 250, 300, 400, 500, 600, 800, 1000 (default), 1200 or 1500 ms.

**Margins** move everything in from the screen edges, for a TV that crops
them or just for a narrower page. **Side margins** are 32, 48, 64 (default),
96 or 128 px. **Top & bottom margins** place the top bar 26, 42 (default),
58, 74 or 90 px from the top, and the button hints as far up from the
bottom; the text editor and the tutor show fewer lines when that leaves less room.

**Launcher** is how − shows the apps: *tiles* (the default), a row of
large tiles with what each app is doing (the song playing, unread
messages) and games, settings and quit under them; *carousel*, one large
tile at a time with its neighbours at the sides; *dock*, a strip along the
bottom over the app you're in; or *list*, the plain menu. Each skin draws
them in its own style.

**Files → editor text size** is the text editor's: *small* (28 px, about
11 lines of 60 columns), *medium* (38 px, the default, 8 lines of 50) or
*large* (48 px), for reading from across the room.

**Console → colours** are the 16 ANSI colours the terminal shows for programs
that ask for them (`ls` folders, prompts). *tuned* (default) lifts the dark
ones, the blue especially, to read at 4.5:1 or better on every theme, with a
darker set for the light *day* theme, and shows bold text in the bright
colours. *standard* is libvterm's own palette, as in a classic xterm. Colours
a program gives as RGB are shown as given.

The backgrounds (*none*, *starfield*, *warp*, *asteroids*, *galaxy*,
*planet*, *constellations*, *fireflies*, *meteors*, *snow*, *grid*, *city*,
*ridges*, *waves* and *circuit*) work with any theme, drawn in its colours, and stay dim behind the
text. The **starfield** draws stars drifting slowly towards you (on the light
*day* theme they are dark specks). **Warp** is the starfield
at speed, its stars stretched into streaks that surge and ease. **Asteroids** are wireframe rocks
tumbling slowly towards you and past. **Galaxy** is a spiral galaxy seen at a
slant, turning very slowly around its glowing core. **Planet** is a huge globe
of points turning below you, with city lights on its night side.
**Constellations** links slowly wandering stars with faint lines whenever
two come close, so figures form and come apart. **Fireflies** are warm
points of light that wander on looping paths and glow and fade on their
own rhythms. **Meteors** are still twinkling stars with a shooting star
streaking across every few seconds. **Snow** falls in three depths, nearer
flakes bigger and faster, swaying as they go.
The **grid** is a retro wireframe landscape: a
flat grid road through a valley of random wireframe mountains, scrolling
towards you, with mountains rising out of the horizon as they come. Near
peaks hide the ones behind them, and stars twinkle in a glowing sky. The
wires use the theme's blue (the left button colour) and the sky its accent
colour. The **city** drives you down an avenue between wireframe towers with
lit windows, with traffic both ways. **Waves** is a sea of points of light
rolling under the stars, brighter on the crests. **Ridges** are mountain
ranges sliding past at different speeds in front of a striped setting sun.
**Circuit** is a circuit board with pulses of light running along its traces
from pad to pad.

**Skin** is the whole visual design; the theme, font, background and
margins apply to every skin.

* **flat** (default): a slim top bar with the brand, app and clock, the
  document under a line of counts, and a status line of flat square button
  badges with their groups, mode tags and a commit bar.
* **hud**: a sci-fi cockpit display. Thin cut-corner frames with accent
  brackets, uppercase telemetry (LN, COL, CHARS, URL, STATUS), slanted
  button chips, bracketed mode tags and segmented gauges for the commit
  timer, loading and lesson progress, with a faint scan line sweeping down.
* **block**: neo-brutalist. Every element is a box with a thick outline and
  a hard offset shadow: chunky tags for the brand, app and clock, the
  document in a big box with its counts on tabs across the top edge, and
  button keys that sink into their shadow while held. The commit timer and
  lesson progress are bars in outlined tracks.
* **window**: a desktop. A menu bar across the top of the screen, every app
  a window with a title bar (three lights, its labels as the title) and a
  drop shadow, menus as dialog windows, bevelled keycaps that press in while
  held, sunken fields and progress bars that fill in chunks.
* **rail**: the chrome in a column down the left: padshell, the app's name
  in large letters, messages, and a big clock with the battery at its foot.
  Apps sit on a quiet panel beside it, the buttons are keys marked by a bar
  in their colour, and the status line runs the full width under it.
* **pebble**: everything rounded, like a handheld console's menus. The brand,
  app, battery and clock are pills floating over one large soft-cornered
  panel, the selected tile has a ring around it, and the buttons are drawn as
  they feel: round face buttons, a square-ish D-pad, wide shoulders.
* **tui**: a text-mode program. The top line is an inverse shell prompt
  (`padshell:~/files`) with a blinking cursor, apps sit in double-line frames
  with their labels set into the frame, menus are dialogs on a dithered
  shadow, the buttons are in brackets, and bars fill cell by cell over dots.
* **paper**: a notebook. Apps are a page of dotted paper with punched holes
  and a margin, their labels index tabs along its top; the chosen item is
  highlighted, the launcher's tiles are sticky notes (the selected one taped
  on), the buttons are stickers, and bars are scribbled in.
* **deck**: a hi-fi rack. The app's name and the clock are on lit displays,
  the battery is a row of LEDs, apps are the screen of a unit screwed in
  under them, the buttons are lit from behind, and bars are LED meters.

![Themes](docs/styles.png)

| Theme | Look |
|---|---|
| **sunset** (default) | Pure black, hot orange accent with magenta and lime |
| **dusk** | Violet-black, violet accent |
| **lava** | Warm black, red-orange accent; edit mode is crimson-pink to stay distinct |
| **gold** | Black, amber accent; the caps tag is cyan to stand apart |
| **tropic** | Teal-black, orange accent |
| **rose** | Pink-black, rose accent |
| **ruby** | Red-black, ruby accent; edit mode is magenta to stay distinct |
| **emerald** | Green-black, emerald accent; symbol mode is cyan to stay distinct |
| **ember** | Warm dark brown, coral and amber |
| **midnight** | Violet-black, pink accent |
| **moon** | Pure black with a white accent, pure white text and saturated cool colours |
| **ocean** | Deep navy, cyan accent |
| **carbon** | Neutral black, IBM blue |
| **neon** | Pure black, electric magenta, lime and cyan |
| **cyber** | Pure black, electric cyan accent with yellow and magenta |
| **vapor** | Violet-black, hot pink accent, softer neons |
| **ice** | Blue-black, electric periwinkle accent with cyan and mint |
| **night** | Dim, for dark rooms: everything held at 4.8–8:1 contrast, warm white text, soft amber accent |
| **space** | Black, white text, pale blue accent and cool colours; made for the starfield |
| **day** | Light paper, darkened ink colours for text |

Fonts: **Space Mono** (default), JetBrains Mono, IBM Plex Mono, Fira Mono,
DejaVu Sans Mono and Courier Prime.

Conventions shared by every theme (`src/skins/family.h`):

* **Contrast for TVs.** Dark themes use near-black backgrounds, saturated
  accents (at least 4.9:1 against the background, and for dark text on
  them) and greys at 6.8:1 or better, so they hold up on cheap panels.
* **Button colours.** Each button position has its own colour wherever it
  appears: bottom green, right red, left blue, top yellow (Xbox A, B, X, Y;
  on a Switch controller B, A, Y, X), D-pad down orange, left violet, up
  teal, right magenta. Exact shades vary by theme.
* **Character colours.** In the document, capitals, digits, brackets,
  quotes, operators and other punctuation each have their own colour.
* **Mode colours.** Cursor and mode tag use the theme's accent for letters,
  green while ZL is held and red while ZR is held. The "ABC" tag lights up
  for caps.

Each skin is a file in `src/skins/` (`flat.cpp`, `hud.cpp`, `block.cpp`,
`window.cpp`, `rail.cpp` and so on) listed in `kSkins` in `settings.cpp`.
All but flat, hud and block share their layout in `boxbase.h` (chrome, a main box with labels, a
status line of keys, menus as boxes) and each draws its own chrome, boxes,
labels, keys, tags, cells, rows, cards, fields and bars. A theme is a `Palette` in
`themes::` (`family.h`) listed in `kThemes` there, and a font is a
Regular/Bold pair listed in `kFonts`. What the skins share is in
`common.h`: the palette, the margins, the backgrounds (`backgrounds.cpp`)
and the Gemini page view (`page.cpp`), which each skin dresses through a
`PageLook`. Skins receive a read-only view of the shell and editor state
(`src/skin.h`), so a new skin needs no changes to the editor or input code.

## Controls

Buttons are named as printed on a **Switch** controller. (The design came from
an Xbox layout: Xbox A/B/X/Y sit where the Switch has B/A/Y/X, and
LT/RT/LB are ZL/ZR/L.)

| Button | Use |
|---|---|
| B / A / Y / X, D-pad | character groups |
| ZL (hold) | numbers and symbols (green cursor) |
| ZR (hold) | newline, backspace, undo (Y), redo (X); D-pad moves the cursor (red cursor). Backspace, undo and redo auto-repeat |
| L | toggle uppercase (or hold a letter's button) |
| R | space (auto-repeats while held) |
| + | the app's menu (in the text editor: save, close, help). Every app's menu has **help**, a page of its controls drawn with the buttons of your controller (D-pad scrolls, B closes). In menus: A select, B cancel, D-pad up/down move |
| − | app menu |
| Left stick (click) | focus mode on or off |

### Entering text

Press a character button to preview the first character of its group, and
press it again within the commit delay (one second by default) to cycle. The
character is committed after the commit delay without input, or when a
character from another group is selected. In the *abc* layout B B, wait, Y,
wait types `bd`. For two characters from the same group, wait for
the first to commit, or tap ZR to commit it straight away. R types a space,
committing the pending character first: B B, R, Y types `b d`.

| Button | Letters: abc | Letters: nrst | ZL held |
|---|---|---|---|
| B | `a b c` | `e u y` | `1 2 3` |
| Y | `d e f` | `o d z` | `4 5 6` |
| X | `g h i` | `i p k` | `7 8 9` |
| A | `j k l` | `a w x` | `0 # * + = % $` |
| D-pad down | `m n o` | `t m g` | `. , ? ! : ;` |
| D-pad left | `p q r s` | `s c f j` | `' " ( [ { <` |
| D-pad up | `t u v` | `r l v` | `- / _ @ & ~ \` |
| D-pad right | `w x y z` | `n h b q` | ``) ] } > \| ^ ` `` |

The *nrst* layout was found by optimising on English prose (this README and
the devlog) for the fewest presses per letter, with a penalty for consecutive
letters of a word in the same group, which need a wait or a ZR tap. It takes
about 1.46 presses per letter against 2.14 for *abc*, with a third as many
same-group pairs (mostly doubled letters such as `ll`). Vowels lead the face
buttons and consonants the D-pad, so most words alternate thumbs.

With ZL held every printable ASCII symbol is in exactly one group, the most
used first and none more than seven presses away: A has 0 and then markup and
maths, D-pad down sentence punctuation, left the quotes and opening brackets,
right the closing brackets and then the rarest symbols, and up the joiners
used in words, paths and addresses. Releasing ZL commits the pending
character.

**Uppercase:** L toggles it, including for the character being previewed, and
restarts that character's commit timer. It turns off after the next
committed character. If L is held while characters are committed, it stays on
while held, and after release it stays on until the next commit (or another
press of L). Or hold a letter's button for 0.4 s: the letter being previewed
goes in as a capital at once. While the button is held the letter doesn't
commit by the timer, so a short commit delay can't type it in lowercase first.

**Commands (hold ZR):** A newline, B backspace (it auto-repeats while held,
like space on R), Y delete the word before the cursor, X delete the current
line, and the D-pad moves the cursor (it also auto-repeats). Newline and backspace follow each controller's
confirm and back buttons, so with an Xbox-style pad on desktop they are A
(bottom) and B (right). Deletion grows around the face buttons: B a character, Y a
word (with the spaces after it), X a line.
Deleting on the last line is the spec's "delete the last segment"
(`first\nsecond` → `first`, `first\n` → `first`, a single line is
cleared); on another line it removes that line. Pressing ZR, or any
command, commits the pending character first. ZR takes precedence when both
triggers are held.

Text goes in at the cursor, which starts at the top of the file; the view
scrolls to keep it visible and the top bar shows its line and column. The
editor is part of **files** (see [Files](#files)). padshell's data folder is
`sdmc:/switch/padshell/` on the Switch, or `~/.local/share/padshell/` on
desktop (override with `PADSHELL_DATA`); `notes.txt` there is a handy place
for notes.

### Desktop testing

On desktop the keyboard acts as a gamepad, for testing without a controller:
`I/L/K/J` top/right/bottom/left face button, arrows D-pad, `Q/E` L/R, `Z/C`
ZL/ZR, `Return` +, `Tab` −, `F` left stick click (focus mode), `F11` fullscreen on/off, `Esc` quit. On a
Mac, F11 may be taken by Show Desktop (System Settings › Keyboard ›
Keyboard Shortcuts › Mission Control); the window's green button also
goes fullscreen. `tools/xdo_type.py "text"` types a
string through it with xdotool.

On desktop, with the *buttons* setting on *auto*, confirm/back and the
on-screen labels follow the controller in use: Switch Pro Controllers and Joy-Cons (and pads in a Switch mode, such as
8BitDo's) get the Nintendo layout, A on the right; every other pad, and the
keyboard, gets the Xbox layout, A at the bottom. Typing is by button position
either way.

## Typing tutor

**tutor** (launcher → games) teaches the letter layout chosen in the settings (*abc* or *nrst*),
using the same multi-tap input as the text editor. Each layout has eight lessons. The
first two bring in every one-press letter: the four face buttons' (in
*nrst*, e a o i), then the D-pad's (t n s r). The next two finish the face
buttons, their second presses and then the rest of their letters, and each
later lesson adds three letters, ordered by presses needed and then by how
common they are, until all 26 are in. A
lesson is a line or two of common English words using only the letters
learned so far, at least half of them with the new ones; where too few words
fit (the first lessons), short letter drills fill in. The words are in `romfs/tutor/words.txt`:
about 9,800 common words, SCOWL's English and American words up to size 20
(licence in `romfs/spellbook/COPYING-SCOWL.txt`).

Type the text; the character being cycled shows under the current one in its
button's colour. A wrong character flashes red and doesn't advance, so there
is nothing to delete. After a pause of 1.5 s the next character's button
lights up above the status line, with its group and the number of presses.
The **hints** setting in the tutor menu (+) turns this off (A or
left/right), for practising from memory.

At the end of a lesson it shows speed (words per minute), accuracy, presses
per letter against the fewest possible, and how many hints were shown. A
lesson passes at 95% accuracy. A then goes on to the next lesson, or after a
miss tries again, and B does the other. + opens the tutor menu: *lessons*
lists them, and any of them can be picked at any time (B goes back to the
menu). The lesson in use is remembered for each layout in
`tutor.ini` in the data folder (`abc=3`, `nrst=1`; an older `fast=` still loads), with the hints setting
(`hints=on`). Progress saved against an older order of the lessons moves to
the lesson with the same letters.

*practice* in the tutor menu types text of letters you choose instead of a
lesson's, with the same letters menu as the games (each letter button on or
off, and how many letters of each, counted from the first; the choice is
shared with them). A on its results gives more of it; *lessons* goes back
to them. Whether you're practising is remembered too (`practice=on`).

## Rain

**rain** (launcher → games) is a typing game. Words drift down the
screen; type one before it lands. Its first letter locks onto the lowest
word starting with it, and the rest must follow. A word that lands costs
one of three lives. Every eight words the level rises, and words fall faster
and come more often. Points are the word's length times ten times the level.

Its menu (+) has *new game*, *speed*, *letters* and *help*, and pauses the
game; after it, A plays again and B opens the menu. *speed* (slow, normal,
fast or very fast) scales how fast words fall and how often they come, on
top of the levels; each speed keeps its own best score. *letters* chooses
the letters the words are made of, as in the letter-layout games below.
Changing either starts a new game. The best scores and the speed are kept
in `fall.ini` (`fall_best=` for normal, `fall_best_slow=` and so on, and
`speed=`); a best score from before 0.0.6, when the game was in the
tutor's menu, is taken over from `tutor.ini`.

## Letter-layout games

Three small games under launcher → games, each drilling a part of the
letter layout. They share a menu (+: *new game*, *help* and, for sprint and lanes,
*speed* and *letters*), a game-over card (A plays again, B opens the
menu), and `games.ini`, which keeps each game's best (`<game>_best=`, and
`<game>_best_slow=` and so on for the other speeds) and speed (`<game>_speed=`).

*letters* (shared with rain) picks the letters to play with: each
letter button on or off, and how many letters of each, counted from the
first: all, 1 (the one-press letters), up to 2 or up to 3. *all letters*
turns everything back on. It's kept in `games.ini` too (`keys=`, a mask of
the buttons, and `reach=`); a change starts a new game.

- **sprint**: type the letter shown before its clock runs out. Letters
  further along their button are worth more and come more often; a miss
  costs one of three lives and shows where the letter was. Its menu has
  *speed* (as in rain), which scales the clock.
- **guess**: guess a five-letter word in six tries; each guess's
  letters are marked as in the right place, elsewhere, or absent, and each
  button's letters are coloured by what's known.
- **lanes**: notes fall down eight lanes, one per letter button, to be hit
  as they cross the line. They spell words, each letter its button pressed
  as many times as it takes, so the rhythm is the multi-tap's; a letter's
  first note shows it. A missed letter costs one of five lives. Its menu has
  *speed* too (slow, normal, fast or very fast, as in rain), with
  a best score for each.

## Spells

**spells** (launcher → games) is a run of six battles where the spells are
words. Type any English word of three letters or more and cast it with R (or
ZR + the confirm button). The foe strikes each time its bar fills; you start
with 40 HP, and the run ends when they're gone.

- **Power** is the presses the word's letters take, plus one for each letter
  past the third, so it depends on the letter layout in the settings.
- **Weak spot**: words starting on one button do double damage.
- **Ward**: words starting on another button do nothing.
- **Blocking**: the foe shows the button of its next strike; a word starting
  on it blocks the strike, and still does its damage.
- **Echoes**: the same word again in a battle does half the damage, then a
  quarter. Against the last foe they fade twice as fast.

The weak spot, the ward and blocking come in one at a time with the second,
third and fourth foes, each explained before the fight; which buttons are weak
and warded is found out by casting. After each win you heal 10 HP and pick one of three upgrades. Each foe beaten is 100 points,
and winning the run adds 5 for each HP left.

Its menu (+) has *new game*, *speed* (how often foes strike) and *help*. The
best score for each speed and the speed are kept in `games.ini`
(`spellbook_best=`, `spellbook_speed=`). The words are in
`romfs/spellbook/words.txt`, about 58,000 from SCOWL; the design is in
[docs/spellbook.md](docs/spellbook.md).

## Gemini browser

![Gemini browser](docs/gemini.png)

| Button | Action |
|---|---|
| D-pad up/down | Previous/next link (scrolls instead when the next link is far away) |
| D-pad left/right | Page up/down |
| Left or right stick | Smooth scrolling, faster the further you push |
| A | Open the selected link |
| B | Back (stops loading while a page is loading) |
| L / R | Back / forward |
| Y | Type an address |
| X | Reload the page; on the home page, edit the selected bookmark |
| ZR + D-pad up/down | Top / bottom of the page |
| ZR + B | Home page, with bookmarks |
| ZR + Y | Up a level (`/a/b.gmi` → `/a/` → `/`), then home |
| ZR + X | Bookmark this page, or remove its bookmark; again to undo |
| + | Menu: bookmark this page, bookmarks, address, reload, identity, trust a changed certificate |

* **Gemtext** is rendered: headings, links (→, with "↗ https" on links to
  other protocols, which can't be opened), list items, quotes and
  preformatted blocks (not wrapped). Other text types are shown as plain
  text.
* **The selected link's address** shows on its own line above the button
  hints, resolved against the page (so a relative link shows where it
  really goes), with its middle cut out if it's too long. Web links say
  they open as a QR code.
* **Web links** (http and https) can't be opened here, so following one
  shows a page with a QR code of the address: scan it to open the link on
  a phone. Links to other protocols just show the address.
* **Input** (status 10/11), the address bar and bookmark names use the
  same multi-tap as the text editor. + sends and ZR + + cancels, whatever the field
  holds; in a single-line field ZR + A (newline) also sends, and ZR + B
  (backspace) pressed on an empty field also cancels (holding it to clear
  the field stops once it is empty). Input for status 10 can span several lines:
  there ZR + A starts a new line (sent as `%0A`), ZR + D-pad moves between
  lines, and only + sends. The field shows the request's size against the
  protocol's 1024-byte limit, and a longer request is not sent. Sensitive
  input (11) is masked and stays on one line.
* **Bookmarks** are listed on the home page, named after the page's first
  heading. + → *bookmark this page* or ZR + X adds one. On the home page, X
  opens the selected bookmark's menu: *move*, *rename*, *remove* and *put in
  a new group*. While moving, D-pad up/down carries it, A drops it and B
  puts it back. ZR + X undoes the last removal, until something else changes.
* **Groups** are titles in the same list: a bookmark belongs to the title
  above it, so carrying it past one puts it in that group. New bookmarks go
  after the ones in no group, at the top. In a group, a bookmark's menu can
  also rename the group or *ungroup* it (remove its title, keeping the
  bookmarks).
* **`bookmarks.gmi`** in the data folder holds them as gemtext, which can be
  edited by hand: links are bookmarks and `##` or `###` headings are groups.
  Anything else in it (notes, a `#` title) isn't shown but is kept.
* **Certificates** use trust on first use: a host's certificate SHA-256
  is remembered in `known_hosts` on the first visit, and a later change is
  refused with an explanation until you choose *trust new certificate*.
* **Identities** (client certificates) are made on the console: when a page
  asks for one (status 60, or 61/62 when it refuses the one sent), the page
  explains why and its *Choose an identity* link, or + → *identity*, lists
  your identities, *no identity* and *new identity*. With an identity
  highlighted, Y renames it and X deletes it (after a confirmation that
  starts on *keep it*). Renaming changes only padshell's name for it: the
  certificate keeps its original name, so sites still recognise you. A new identity is a
  self-signed ECDSA P-256 certificate, valid for 100 years, with the name
  you type as its common name. It is used for the directory of the page that
  asked and everything under it (`gemini://host/app/login` →
  `gemini://host/app/…`), never for other hosts; the status line shows
  "as *name*" while it is in use. Identities are stored as `<name>.crt` and
  `<name>.key` (PEM, unencrypted) in `identities/` in the data folder, with
  the scopes in `identities/scopes.txt`.
* **ANSI colours** in text, list items, quotes, preformatted blocks and
  plain-text pages are shown: the 16 basic colours, 256-colour and 24-bit
  codes, foreground and background, bold and reverse. Colours carry across
  the lines of a preformatted block, as in a terminal. Other escape
  sequences (cursor movement, titles) are removed rather than shown, and
  link labels and headings keep their usual colours.
* **Images** (PNG, JPEG, GIF, WebP, BMP) open as a page of their own,
  fitted to the screen, with their size in the status line; B goes back.
  The size is read from the file header first, and images over 16
  megapixels are refused rather than decoded. Decoded images are kept only
  for the last three pages each way in the history; older ones are fetched
  again when you return to them.
* **Emoji** and other symbols missing from the chosen font come from DejaVu
  Sans Mono, then Noto Emoji (monochrome, so they follow the theme colour),
  then symbols cut from Noto Sans Symbols 2, Noto Sans Symbols and Noto Sans
  Math (Braille spinners, ⏵, ⎿, ⧉ and the like, as terminal programs use).
  A symbol wider than its cell is scaled down to fit. This applies everywhere,
  the terminal included.
* **Books**: see [Gempub books](#gempub-books).
* Redirects are followed up to five times; responses are limited to 8 MB;
  network work runs on a background thread with a 15 s timeout.

`tools/gemfetch` (desktop only) fetches one URL with the same client and
prints the response, for testing.

### Gempub books

[Gempub](https://codeberg.org/oppenlab/gempub) books (`.gpub`, a ZIP archive
of gemtext and images) open in the browser: with A in **files**, from the SD
card or over SFTP, or by following a link to one on a Gemini site. Like other
files opened here, they can be up to 8 MB.

* A book opens at its index, the table of contents. D-pad left/right goes
  a page up or down, and at the top or end of a page to the previous or next
  one in the order the index links to them (links out of the book are
  skipped); the status line shows the place, "3 of 12".
* B goes back to the contents, and from there to **files**. + has *contents*
  and *about this book*: the author, dates, description and cover from the
  book's `metadata.txt`.
* Images in the book open as a page of their own. Links to Gemini sites and
  the web work as on any page. Text has to be UTF-8, and a file of another
  type is named rather than shown.
* A book without an index page is refused, with a message saying so.

## Files

**files** manages files where they are: this Switch's SD card, or another
computer's over SFTP (nothing is copied between them). + lists "this Switch"
first (on desktop, "this computer"), which opens in padshell's data folder
with `notes.txt` selected, then console's saved connections (a password can be
saved with the connection or asked for each time; host keys are trusted on
first use, as in console).

The list shows a folder, folders first. A opens a folder, a text file or an
image; B goes up a folder; either stick scrolls, as in gemini; Y makes a new
text file and X a new folder (on a Switch controller). A text file (UTF-8,
up to 1 MB) opens in a preview first, to read without changing it: the
D-pad or either stick scrolls, L/R a page, ZR + up/down the top or
bottom; A edits it, B goes back to the folder. Left and right, in a preview or
an image, open the previous or next file in the folder, passing over folders
and files that can't be shown. Some formats are
highlighted in the theme's colours, the text kept as written:

* **Markdown** (`.md`, `.markdown`): headings, list, task and quote
  markers, code, links, bold, emphasis, rules and front matter
* **Gemtext** (`.gmi`, `.gemini`): headings, link addresses, items, quotes
  and preformatted blocks
* **Configuration** (`.ini`, `.conf`, `.cfg`, `.toml`, `.properties`,
  `.env`, `.gitconfig`, `.editorconfig`): sections, keys, strings, numbers,
  booleans and comment lines; Atmosphère's typed values (`u8!0x1`) show the
  type muted
* **Logs** (`.log`): timestamps muted; errors red, warnings yellow, info
  blue and debug muted
* **Diffs** (`.diff`, `.patch`, `git show` output): added lines green,
  removed red, hunk and file headers

In the text editor, + save writes it back and + close returns to the preview (asking about unsaved
changes); a new file opens straight in the editor. On this Switch a changed
file is also saved when you switch apps or quit. Windows line ends are kept.
Images (PNG, JPEG, GIF, WebP, BMP) are shown fitted to the screen, and
[Gempub books](#gempub-books) (`.gpub`) open in **gemini**. + in the
list is the menu: rename, delete (a folder with everything in it), refresh, hidden
files, connections and help. If the connection was
lost, after the Switch slept say, the next action connects again.

## Chat

**chat** is an IRC client, made to work with the
[soju](https://soju.im/) bouncer. Connected to soju, it opens every network
soju has, each channel with its recent history (soju keeps it while the
Switch is off), and what you read is marked read on your other clients too
(Goguma, gamja, senpai...). It also connects to a plain IRC server.

+ is the menu: go to a buffer, the people in a channel (A on one opens a
conversation), close, connections and help. Connections are saved as
console's are, in their own list (`irc_connections.ini`): the server, the
port (6697, TLS; 6667 is plain text), the user name (also the nick) and the
password, sent with SASL. The server's key is trusted on first use.

Every network, channel and conversation is a tab along the top; ZR + L and
ZR + R move between them, and the tabs count what's unread (red when it's
for you). Type a message with multi-tap and send it with ZR + A; ZR + Y
completes a nick (again for the next one), ZR + X clears the message and
ZR + up/down scroll a page; the left stick scrolls smoothly. Messages starting with / are commands: /join #channel,
/part, /close, /me, /msg nick text, /query nick, /nick, /topic, /names and
/quote; others go to the server as they are (/whois nick). A mention
elsewhere shows as a message at the top. If the connection drops, it
connects again by itself.

## Radio

**radio** plays internet radio stations, and keeps playing while you use
the other apps. Up and down pick a station, A plays it (A again, or B,
stops it), and + is the menu: stop, reload stations and help. It plays MP3
streams over plain HTTP, which most Icecast and SHOUTcast stations offer.
The song playing is shown under the station, and each new song gets a
notification at the top of the screen, whichever app is in front. Rainwave's
streams carry no song titles, so for its stations the song comes from
Rainwave's API instead.

The stations are listed in `stations.ini` in the data folder, which padshell
writes with its built-in list (SomaFM's Groove Salad, Drone Zone and
Christmas Lounge, Venice Classic Radio and its Auditorium channel, Lofi 24/7,
and RTP's Antena 1 and Antena 3) the first time it's missing. Each station is
a section, in the order shown, with a description, who runs it (shown above
the list) and one `url=` for each mirror, tried in turn:

```ini
[Antena 3]
description=Pop, rock and new Portuguese music, from RTP.
source=RTP · Portugal's public radio · rtp.pt
url=http://radiocast.rtp.pt/antena380a.mp3
```

Edit it in **files** and choose *reload stations* in the radio's menu.
Deleting the file brings the built-in list back.

## Weather

**weather** shows forecasts from [MET Norway](https://api.met.no/)'s
Locationforecast API for the places you add: the weather now (temperature,
wind, rain in the next hour, humidity, clouds and pressure), the next hours
and the next nine days. L and R (or the D-pad's left and right) move between
places, A updates, and + is the menu: go to a place, add a place, delete the
one shown, update now and help. The next hours are shown every hour, or
every 3 hours with *settings › weather › hours* (each with the rain of its
three hours). Sunrise and sunset are marked among the hours where they
fall, with their times, worked out on the console from the place's
latitude and longitude (none in polar day or night).

A place is a name and its latitude and longitude in decimal degrees, north
and east positive (`38.72, -9.14` for Lisbon); any map app shows them. The
places are kept in `weather_places.ini` in the data folder, a section each;
it starts out with Proença-a-Nova (39.73, -7.91):

```ini
current=Lisbon

[Lisbon]
lat=38.7200
lon=-9.1400
```

Forecasts are fetched over HTTPS (checked against the bundled Mozilla CA
list, `romfs/certs/cacert.pem`) on a thread of their own, only once the app
has been opened, and kept in `weather_cache/` so a place shows its last
forecast at once, offline too. As MET's terms ask, a forecast isn't fetched
again before it expires, and requests name padshell in their User-Agent.
Weather data: MET Norway, under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

## Building

### Desktop (Linux)

Needs CMake, a C++20 compiler, SDL2, SDL2_ttf, SDL2_image, libmpg123 and libssh2
(Arch: `pacman -S cmake sdl2-compat sdl2_ttf sdl2_image mpg123 libssh2`). The first configure
downloads and builds mbedtls 2.28.10, the version the Switch uses
(distributions now ship 3.x/4.x, whose API differs), and libvterm 0.3.3 for the SSH terminal.

```sh
cmake -S . -B build && cmake --build build -j
ctest --test-dir build          # unit tests
./build/padshell
```

Options: `-DPADSHELL_WERROR=ON` treats warnings as errors, and
`-DPADSHELL_SANITIZE=address,undefined` builds with sanitizers.

### Desktop (macOS)

The same build works on macOS (tested on Apple silicon), with Apple's
compiler from the Xcode Command Line Tools (`xcode-select --install`) and
the libraries from [Homebrew](https://brew.sh):

```sh
brew install cmake ninja pkgconf sdl2-compat sdl2_ttf sdl2_image mpg123 libssh2
cmake -S . -B build -G Ninja && cmake --build build -j
ctest --test-dir build          # unit tests
./build/padshell
```

The configure prints a deprecation warning from mbedtls's own
`CMakeLists.txt` about CMake < 3.10; it is harmless. If a later
`brew upgrade` makes the configure fail with *includes non-existent path*
under `/opt/homebrew/Cellar`, the build directory remembers the old
library paths: delete it (`rm -rf build`) and configure again.

Text is rendered at the window's real resolution, so it stays sharp on
Retina screens and in fullscreen (`F11`, see Desktop testing).

### Continuous integration

Every push and pull request runs `.github/workflows/ci.yml`: the desktop
build with GCC and Clang and warnings as errors, the unit tests (also under
AddressSanitizer and UndefinedBehaviorSanitizer), and the Switch build, whose
`padshell.nro` is kept as a downloadable artifact of the run.

### Switch (.nro)

With devkitPro installed natively (`dkp-pacman -S switch-dev switch-sdl2 switch-sdl2_ttf switch-sdl2_image switch-mbedtls switch-libssh2 switch-libmpg123`):

```sh
/opt/devkitpro/portlibs/switch/bin/aarch64-none-elf-cmake -S . -B build-switch
cmake --build build-switch -j
```

Or use the official container, with no local install:

```sh
./tools/build-switch.sh         # -> build-switch/padshell.nro
```

### Running on the console

* **Copy:** put `padshell.nro` in `sdmc:/switch/` and start it from the
  Homebrew Menu.
* **Over Wi-Fi:** in the Homebrew Menu press Y (netloader), then run
  `nxlink -s build-switch/padshell.nro`. `-s` shows the app's log output in
  your terminal.
* Start the Homebrew Menu by holding R while launching a game (title
  override), not from the Album. Album/applet mode gives apps much less memory.

## Layout

```
src/
  main.cpp          SDL setup and main loop
  platform.*        Switch and desktop differences: paths, init, controller mapping
  sheet.*           the contact sheet of every app in every skin (desktop only)
  fsutil.h          replacing a file with a new one written beside it
  connect.h         a TCP connection that can be given up on (SSH, radio)
  overlay.*         the stats overlay (frame times, memory, caches, threads, network)
  stats.h           counters it reads, such as the network bytes received
  pad.h             logical gamepad state + edge/repeat tracking
  multitap.*        multi-tap text entry (pure logic, unit tested)
  tutor.*           typing tutor lessons, text and scoring (pure logic, unit tested)
  qr.*              QR code encoder for web links (pure logic, unit tested)
  textbuffer.*      editable UTF-8 text
  gfx.*             drawing helpers, cached monospace glyphs
  zip.*             reading ZIP archives in memory (for Gempub books)
  image.*           image size sniffing, decoding (SDL_image) and downscaling
  shell.*           app launcher and app switching (drawing is done by skins)
  skin.*            skin interface, registry and shared helpers
  skins/            the skins (flat, hud, block, window, rail, ...), their themes
                    (family.h), settings, backgrounds and page view
  app.h             interface every app implements
  apps/browser.*    the Gemini browser
  apps/tutor.*      the typing tutor
  apps/words.*      rain, the typing game (the game itself is fall.*)
  apps/game.*       what spells and the letter-layout games share (menu, best scores)
  apps/letterset.*  the letters the games play with, and its menu
  apps/games/       spells and the letter-layout games, one file each (helpers in games.*)
  apps/radio.*      internet radio
  apps/weather.*    weather, its view (the forecasts are fetched by weather.*)
  weather.*         MET Norway forecasts: places, parsing, the fetching thread
  https.*           a small HTTPS GET client (mbedtls)
  json.*            a small JSON parser
  apps/ssh.*        console, the SSH client
  apps/irc.*        chat, the IRC client
  apps/files.*      files, SFTP file management (helpers in fileutil.*)
  apps/connections.* the saved connections: SSH (console and files) and IRC
  highlight.*       syntax highlighting for the text preview in files
  ssh/              the SSH session thread (libssh2): shell and SFTP
  irc/              IRC: messages, the protocol and its soju extensions
                    (client.*, tested without a network) and the
                    connection thread (conn.*, TLS with mbedtls)
  gemini/           URL handling, gemtext parsing, Gempub books, TLS client and identities (mbedtls)
  textinput.h       single-line multi-tap field (address bar, prompts)
tests/              host-only unit tests
romfs/              bundled fonts: DejaVu Sans Mono, plus JetBrains Mono,
                    IBM Plex Mono, Fira Mono, Space Mono, Courier Prime,
                    Noto Emoji and Noto symbol subsets under the SIL OFL
                    (licences alongside); the
                    tutor's word list (tutor/words.txt) and spells'
                    (spellbook/words.txt), both from SCOWL; the Mozilla CA
                    certificates (certs/cacert.pem, from curl)
tools/              build script, xdotool typing helper for desktop testing,
                    subset-symbol-fonts.py (remakes the Noto symbol subsets)
```

### Adding an app

Subclass `App` (`title`, `heading`, `update`, `render`, and optionally
`onEnter`/`onLeave`; `game()` returning true lists it under games), then
register it in `main.cpp` with `shell.add(...)`;
padshell starts on the launcher with no app open; B closes it to the home
screen, which shows the version, and − or A opens the launcher again. Apps draw through the skin (`skin.h`)
and those that need text input use `MultiTap` or the single-line
`TextInput`.

Every skin describes its screen with `layout()`: the content rectangle an
app may draw in and the line for the button hints, so scenes, menus and
hints agree in every skin, whatever the margins and font. An app whose
screen is a scene of its own needs no skin code: its `render` calls
`skin.appPanel(gfx, title, hints)`, which draws the skin's frame and hints
and returns the content rectangle, and draws the scene inside it (the
weather app does this, `skins/weatherscene.cpp`). When something doesn't
fit, a scene says so with `skins::layoutNote(...)` and leaves it out or
shortens it rather than drawing over its neighbours; the contact sheet
shows those notes.

## Licence

MIT, see [LICENSE](LICENSE). The bundled fonts keep their own licences
(DejaVu, and the SIL Open Font License for the others), included next to
them in `romfs/fonts/`.
