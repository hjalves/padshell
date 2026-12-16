# Spellbook: an RPG where the spells are words

A design for a padshell game in which you fight by typing words with
multi-tap. Like the other games (count down, hidden word, lanes) it trains
the letter layout, but it asks for whole words under pressure and rewards
knowing *which button* each letter lives on.

Status: a one-battle prototype is in `src/apps/games/spellbook.cpp`. The
sections marked **open** are choices still to make.

## The idea in one paragraph

A foe stands across from you. Every few seconds it strikes. You type a word
and send it (R, or ZR + A): if the word is in your spellbook it is cast. The
**button of its first letter** is the spell's *rune* (its element), and the
**presses its letters take** are its power. Each foe is weak to one rune,
shrugs off another, and announces which rune its next strike carries; a
spell in that rune *counters* the strike. So you are always choosing between
a quick short word to counter, a long deep-letter word to hit hard, or a word
on the foe's weak rune, all while its clock runs.

## Why these rules

- **Runes are buttons.** There are eight letter buttons, each drawn in its
  own colour in every skin. Tying elements to buttons means that to play well
  you must think "the foe is weak to ↓, so I need a word starting with m, n
  or o" (abc) or "t, m or g" (nrst). That is the layout drill, dressed up. It
  works for both layouts without any per-layout data.
- **Power is presses.** In multi-tap a letter far along its button (c, s, z)
  costs more presses and more time. Making those letters stronger turns the
  layout's cost into a choice: slow and strong, or fast and weak. Length
  adds power the same way.
- **The dictionary is the spellbook.** Any English word of three letters
  or more is a spell (`romfs/spellbook/words.txt`: about 58,000 words from
  SCOWL, see `COPYING-SCOWL.txt` there); anything else fizzles. No list of
  spell names to learn, and spelling matters.
- **Echoes fade.** Casting the same word again in a battle does half
  damage, then a quarter, so you reach for new words.

## The battle (prototype)

| | |
|---|---|
| You | 40 HP |
| Foe | a named foe with HP, a weak rune (double damage), a warded rune (no damage), and a strike every few seconds |
| Strike | telegraphed: the foe's rune and a bar filling up; when it fills you take its damage |
| Cast | send a word: it must be in the spellbook (an English word) and three letters or more |
| Damage | sum of each letter's presses + 1 per letter past the third; ×2 on the weak rune, ×0 on the warded rune; halved for each earlier cast of the same word |
| Counter | a cast in the strike's rune cancels that strike and resets its bar (it still does its damage) |
| Discovery | the foe's weak and warded runes show as "?" until you cast in them; the rune chart then marks them |
| Win | the foe drops to 0. Score: your HP left × 10 + a time bonus |
| Lose | you drop to 0. Score 0, with the damage you did |

The first numbers (you 30 HP; foe 70 HP, 5 damage every 7 s) were too hard
even on slow, so the foe now has 40 HP and strikes for 4 every 10 s
(about 17 s on slow): about four good words win, and ten strikes lose.

Speed (the shared slow / normal / fast / very fast setting) scales the
foe's strike interval, like the other games' clocks.

### Screen

- Top: the foe's name, its HP bar and a small sprite drawn from boxes (it
  shakes when hit), and the **rune chart**: the eight buttons with a mark
  under each (`×2`, `ward`, `?`, or nothing once tried and ordinary).
- Middle: the foe's next strike: its rune badge, its damage, and the bar.
- Under that: the last cast or event ("ember: 7 damage, ×2!", "fizzles: not
  a spell", "countered!").
- Bottom: the word being typed, large, with a preview of its rune and power
  as you type, and your HP bar. The shared multi-tap status line is below.

## Beyond one battle

These are the choices the prototype leaves open.

1. **Structure (decided: a run of battles, built).** Six foes in a row.
   The first four each bring in one rule on an intro card (just typing,
   then the weak spot, the ward, blocking); the last two use them all and
   hit harder and faster, and the last one's echoes fade twice as fast.
   After each win you heal 10 HP and pick one of three upgrades: +10 max
   HP, heal to full, +3 power on one button's words, blocking heals 3 HP,
   +1 power per letter past three, or foes striking 20% slower. 100 points
   per foe beaten, plus 5 per HP left after the last. The options were:
   - *Run of battles* (recommended): a chain of foes of rising difficulty;
     between fights pick one of three boons (e.g. "+1 power on ←",
     "counter heals 2", "+5 max HP"). Short sessions suit a handheld, and it
     reuses the battle as is.
   - *Map and story*: towns, a world map, a party. Much more work (map
     rendering, dialogue, saves), and most of it isn't typing.
2. **Clock (open).** Real time (the foe strikes while you type, as now)
   trains speed. Turn-based (the foe waits for your cast) trains accuracy
   and is calmer. A "calm" option in the menu could offer both.
3. **Spellbook size (decided).** The tutor's list (827 words) missed too
   many words ("thunder" fizzled), so the game has its own: SCOWL's
   English and American words up to size 50, a-z only, 3 to 12 letters,
   without its offensive and profane lists. About 58,000 words, 520 KB.
4. **Letters setting.** The other games can be limited to chosen buttons
   (letters in the + menu). Here it could limit which runes you have, which
   fits a "you start with three runes and learn more" progression.
5. **Healing and status.** Not in the prototype. Ideas: words that are
   palindromes heal; double letters ("ll", "ee") stun; a word using every
   letter of one button is a "full rune" critical.

## Fitting the framework

The game is a `GameApp` (`src/apps/game.h`) like the others: the + menu,
best score in `games.ini`, the game-over card, the paused clock and the
speed setting come for free. It draws only through `GameView` items, so it
appears in every skin and in the launcher's games page without any skin
changes. The pure rules (rune of a word, its power, the damage multiplier)
live in `src/games.cpp` under `games::spell` and are unit tested.
