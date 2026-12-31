# Controllers

MIRLO 64 can be played with the Pocket's own buttons, with controllers connected to the Dock, and with real Nintendo 64 controllers through an Analogizer. This page covers the three, and the options of the core's menu that change how the buttons work.

## The Pocket's buttons

The Analogue Pocket has 8 buttons and a D-Pad. A typical Nintendo 64 controller has 9 buttons and a joystick, so some buttons have to share. By default:

| Nintendo 64 | Pocket |
|---|---|
| A | A |
| B | B |
| Z | L |
| L | ZL |
| R | R |
| C-Up | ZR |
| C-Down | Select |
| C-Left | Y |
| C-Right | X |
| Start | Start |
| Joystick | D-Pad |

You can change this in the Pocket's own Controls menu, and with the core's options below.

### Reaching every button

L is on ZL and C-Up is on ZR by default, and the handheld has neither. If you need C-Up, change the configuration as follows:

* In the Pocket's Controls menu, set C-Up to "+".
* In the core's options, set **Start macro** to "C-Down + C-Up".

With this all the buttons are reachable. Start is pressed with the combination C-Down + C-Up, which in this configuration is the "-" and "+" buttons.

## Options in the core's menu

The default of each is in bold.

| Option | Choices | What it does |
|---|---|---|
| Stick | None, **D-pad**, L stick, R stick | What moves the Nintendo 64's joystick. With D-pad, the directions are the joystick at full deflection |
| Stick dead zone | 0 %, **10 %**, 20 % ... 70 % | How far a stick has to move before the game notices it, for both sticks |
| D-pad | **None**, D-pad, L stick, R stick | What moves the Nintendo 64's own D-pad |
| C buttons | **None**, D-pad, L stick, R stick | Lets a stick (or the D-pad) press the C buttons too, besides the face buttons |
| Start macro | **None**, C-Down + C-Up, C-Left + C-Right, C-Down + C-Left, C-Down + C-Right, C-Up + C-Left, C-Up + C-Right | Pressing those two buttons together is Start |
| R as modifier | **None**, Face C buttons, Joystick half press | While R is held: **Face C buttons** turns X, B, Y and A into C-Up, C-Down, C-Left and C-Right; **Joystick half press** makes the D-Pad move the joystick only 60 % of the way. R does not reach the game while it is a modifier |

## Controller profiles: the Pocket's buttons and the Dock's controllers apart

The Pocket's own Controls menu changes the buttons of **every** controller at once: the Pocket's buttons and the Dock's controllers alike, and the core cannot tell
what it changed. The core's options are the same for all of them too. A **controller profile** is a small text file that gives the Pocket's buttons and the Dock's
controllers layouts and options of their own, for every game or for one, so a game played on the handheld and in the Dock needs one copy and one save.

The core reads, when a game starts and at "Restart Game":

* `/Assets/n64/common/default.pad`: your profile for every game;
* `/Saves/n64/common/<the game's ROM name>.pad` (the name of the ROM without its extension, as the GameShark file `<name>.gs` next to it): the game's own;
* `/Assets/n64/common/n64paddb.txt`, the controller database ([below](#the-controller-database)), only if one of the two files says `database = on`.

With neither file nothing changes: the controllers are exactly as the options and the Controls menu make them. A profile does not show in the menu.

**Which file wins.** Each file is first worked out on its own for each controller (its sections, below). Then **whatever the game's file sets** (a button or an
option, in any of its sections) **replaces what `default.pad` gives that controller**, and what neither file sets is the core's menu. So a game's `[all] Z = L`
beats a `[dock] Z = ZL` in `default.pad`. The database's line for the game, when it is on, only fills in what neither file sets, and what you set in the menu
beats it ([below](#the-controller-database)).

### The file

```
# The Dock: the 8BitDo 64, a Switch Pro controller and the like -- the left stick is the joystick, Z on the
# Z trigger (ZL), L on L, their own D-pad, C buttons on the right stick too, Start and R plain
[dock]
stick = L stick
Z = ZL
L = L
d-pad = D-pad
c buttons = R stick
start macro = none
r modifier = none

# The handheld, as "Reaching every button" above: C-Up on Start, and the Start macro C-Down + C-Up,
# which is then Select + Start. Every button but L (on ZL, which the handheld has not) and the D-pad
[pocket]
C-Up = Start
start macro = C-Down + C-Up
```

* A line is `name = value`. Lines end with LF, CR LF or CR; a UTF-8 byte order mark at the start of the file is ignored.
* `#` or `;` starts a comment, to the end of the line.
* In names and in values that are words, case, spaces, `-` and `_` do not matter: `C-Up`, `c up` and `cup` are the same.
* A line that is not understood (an unknown name or value, no `=`, a control character such as a NUL) is skipped. So is an unknown section, or a section line
  that is not understood, with the lines under it.
* A later line for the same name in the same section replaces the earlier one.
* A file over 16 KiB is not used at all.

**Sections** say which controllers the lines below them are for:

| Section | For |
|---|---|
| `[all]` (also the lines before any section) | every controller: the Pocket's buttons and the Dock's controllers (not a keyboard or a mouse) |
| `[pocket]` | the Pocket's own buttons |
| `[dock]` | the controllers in the Dock |
| `[dock n64]`, `[dock modern]` | the controllers in the Dock of the players whose [Dock style](#two-kinds-of-dock-controller) is that one |
| `[dock no sticks]` | the controllers in the Dock [without sticks](#a-controller-without-sticks) |
| `[p1]` ... `[p4]` | one player, whatever the controller |

Within a file they apply in that order, each over the one before: `[all]`, then `[pocket]`, or `[dock]` and then at most one of `[dock n64]`, `[dock modern]`
and `[dock no sticks]`, then the player's. A line may follow its section on the same line (`[dock] Z = ZL`).

**Buttons**: `A`, `B`, `Z`, `L`, `R`, `Start`, `C-Up`, `C-Down`, `C-Left`, `C-Right` = the controller's keys that press it: `A`, `B`, `X`, `Y`, `L`, `R`, `ZL`, `ZR`,
`Select`, `Start` (`L1`, `R1`, `L2`, `R2` are other names for `L`, `R`, `ZL`, `ZR`), several separated by `,` (`Z = ZL, L`), or `none` alone. The handheld has
no `ZL` or `ZR`. This is what the Controls menu does, for these controllers only, before the core's options: each button is pressed by the keys the profile names
(a button it does not name keeps its key of the table at the top of this page), and a key that no button has any more presses nothing. The options then work on
the buttons as the profile left them: the Start macro's C-Down + C-Up is the keys of C-Down and C-Up, R as modifier is the key of R, and with R held its
**Face C buttons** turns the keys of C-Right, B, C-Left and A (wherever the profile put them) into C-Up, C-Down, C-Left and C-Right.

**Options**, for these controllers instead of the menu's (an option not named is the menu's):

| Name | Values |
|---|---|
| `stick` | `D-pad`, `L stick`, `R stick`, `none` |
| `d-pad` | `none`, `D-pad`, `L stick`, `R stick` |
| `c buttons` | `none`, `D-pad`, `L stick`, `R stick` |
| `start macro` | `none`, `C-Down + C-Up`, `C-Left + C-Right`, `C-Down + C-Left`, `C-Down + C-Right`, `C-Up + C-Left`, `C-Up + C-Right`, `Select + Start` (the two in either order) |
| `r modifier` (or `R as modifier`) | `none`, `face C buttons` (or `face`), `joystick half press` (or `half`) |
| `dead zone` (or `stick dead zone`) | `0` to `70` in steps of 5: one to three digits (no sign), with a `%` after them or not (`25`, `25 %`, `025`) |

`database = on` (a line in any section: it is the file's) turns the [controller database](#the-controller-database) on, `database = off` off; the game's
file's line beats `default.pad`'s, and with neither the database is off.

They do what the menu's options of the same name do. So `d-pad = D-pad` under `[dock]` gives the Dock's controllers the Nintendo 64's D-pad while the handheld's
D-pad stays the joystick. Set `stick` too in `[dock]`: the menu's default, D-pad, would leave a Dock controller's stick unused.

### Two kinds of Dock controller

Controllers for the Dock come in two shapes:

* **N64-shaped** (the 8BitDo 64, the Nintendo Switch Online N64 controller): A and B, no X or Y. Analogue's Dock table gives their A, B, L, R and Start
  (and the 8BitDo 64's − as Select); the Home or heart button opens the Pocket's menu and never reaches the core. With the Pocket's firmware 3.0, the Z trigger
  (the 8BitDo 64's left Z) is likely `ZL`, the 8BitDo 64's right Z `ZR`, and the C buttons the right stick, but no document says so and it has not been checked
  on hardware.
* **Modern** (the Switch Pro controller, an Xbox controller): A, B, X and Y, `L` and `R` above `ZL` and `ZR` triggers, two sticks.

The core cannot tell them apart: the Dock tells it only whether a controller has sticks, the same for both shapes, and not its maker or model. One `[dock]`
layout serves both in most games: the keys an N64-shaped controller has keep their Nintendo 64 meaning, and X, Y, ZR and Select, which it has not (or has as
extra buttons), add what a modern controller wants. A game that needs a layout of its own for each shape (a shooter with movement on the left stick and looking
on the right for a modern controller) can have one, for the players who say which shape they have:

* `dock style = n64` or `dock style = modern`, in `[all]`, `[dock]` or a player's section, says which shape the Dock's controllers are, or that player's. In a
  file the player's section beats `[dock]`, which beats `[all]`; the game's file beats `default.pad`, as with every line. With neither, the player has **no**
  style, and gets `[dock]` alone. In `[pocket]` or a `[dock ...]` section the line is not understood (the handheld has no Dock style).
* `[dock n64]` is for the Dock's controllers of the players whose style is `n64`, `[dock modern]` for those whose style is `modern`. Each comes after `[dock]`.

```
# default.pad: player 1 has a Switch Pro controller, player 2 an 8BitDo 64
[p1]
dock style = modern
[p2]
dock style = n64
[p3]
sticks = off            # a controller whose sticks do not work (below)

# A game's file, for every shape: the left stick is the joystick and the right stick the C buttons,
# Z on both triggers, L on L, C-Up on the right stick only
[dock]
stick = L stick
c buttons = R stick
Z = ZL, ZR
L = L
C-Up = none

# A modern controller: move with the left stick (the C buttons), look with the right (the joystick)
[dock modern]
stick = R stick
c buttons = L stick
```

The Dock style cannot change while a game runs: there is no menu entry for it, and no key combination switches it. Every key a Nintendo 64-shaped controller
has can reach the game, in some combination; the stick clicks (L3, R3), which no game sees, are only on modern controllers. Change the file and choose Restart
Game.

### A controller without sticks

A Dock controller **has no sticks** when:

* its player's `sticks = off` (or `sticks = on`, the default), in the same sections as `dock style` and with the same precedence; or
* it is a controller the Dock reports without analog sticks (Analogue's controller type 2, "no analog support"), whatever stick bytes come with it: the
  openFPGA documentation does not say what they are for such a controller. (With no profile for it, the core's own mapping still reads them unless they are all 0 or all 1,
  as it always has.)

A controller with sticks is reported with sticks even when they do not work, and the core cannot tell. Before the Pocket's firmware 3.0, over USB, the
Dock was reported to drop the four high bits of a stick's X axis (upstream issue #118, a Switch Pro controller), so the X the core gets repeats 16 times
across the stick's travel, and a stick at rest reads the same as a working stick pushed to one side; whether firmware 3.0 still does this is not known. If a
controller's sticks do not work, give its player `sticks = off` in `default.pad`.

A controller without sticks gets `[dock no sticks]` instead of `[dock n64]` or `[dock modern]`, whatever its player's style: `[all]`, `[dock]`, `[dock no sticks]`,
its player's. Then, after everything else (the files, the database and the menu):

* no option reads a stick: **Stick** set to a stick is D-pad (the D-pad moves the joystick, as the Pocket's own D-pad does), and **C buttons** or **D-pad** set
  to a stick are None. **D-pad** set to D-pad stays: the D-pad then moves the joystick and presses the Nintendo 64's D-pad too;
* if **C buttons** was a stick, each C button (C-Up, C-Down, C-Left, C-Right in turn) that no key presses gets one: its key in the table at the top of this page
  (ZR, Select, Y, X) if that key is free -- no other button has it, or each that has it has another key too (it then loses this one) --, else the first of ZR,
  Select, Y, X that is free, else its own key in the table, shared with the buttons on it.

So the game's `[dock]` above gives player 3 C-Up on ZR, and Z on ZL only. `sticks = off` alone is a profile for that player's Dock controller (the rules above
and nothing else); a controller the Dock reports without sticks has a profile, and these rules, only when a line is for it.

The Dock may keep **Down + Select** for itself on a controller without a Home button (Settings → Dock → Input → Hotkey Combo, firmware 3.0). Without sticks,
the D-pad is the joystick and Select is often C-Down, so pulling the joystick down while pressing C-Down can open the Pocket's menu instead: turn the Hotkey
Combo off, or give C-Down another key.

```
# The same game's file: without sticks, C-Up on R, R on ZR, Z on ZL
[dock no sticks]
C-Up = R
R = ZR
Z = ZL
```

**An N64-shaped controller without sticks** (an 8BitDo 64 with `sticks = off`) has no Y or X, the keys the rule gives C-Left and C-Right, and only eight keys (A, B,
L, R, ZL, ZR, Select, Start) for the Nintendo 64's ten buttons, with its D-pad as the joystick. So in most layouts C-Left and C-Right, and any button a layout
puts on Y or X, cannot be pressed on it. No layout fixes this for every game: a key given to C-Left is taken from a button some other game needs (R is the shield,
the camera or the hop in many games). So in `default.pad` give such a controller only `sticks = off`:

```
# default.pad: player 3 has an 8BitDo 64 whose stick does not work
[p3]
sticks = off
```

and choose, game by game, which buttons to give up, in that game's own file. Its `[dock no sticks]` is only for controllers without sticks, and a game's file
beats `default.pad` and the database:

```
# A game's file, for a game that uses neither L nor R: C-Left and C-Right on L and R, without sticks only
[dock no sticks]
C-Left = L
C-Right = R
L = none
R = none
```

### Swapped sticks

Before the Pocket's firmware 3.0, the Dock swapped an Xbox controller's two sticks over USB: its left stick arrived as the right one (upstream issue #55).
Firmware 3.0 fixes this ("Fix: Swapped analog sticks on Xbox controllers when connected via USB"). For a controller whose sticks still arrive swapped (older
firmware, or any other controller that does this), give its player:

* `swap sticks = on` (or `swap sticks = off`, the default), in the same sections as `dock style` and with the same precedence. After everything else (the
  files, the database and the menu), **Stick**, **C buttons** and **D-pad** set to the L stick read the R stick, and the reverse, so the layout works as
  written. `swap sticks = on` alone is a profile for that player's Dock controller (the swap and nothing else). A controller without sticks has nothing to
  swap.
* Do not set it for a controller whose sticks are not swapped: it would swap them the wrong way.

```
# default.pad: player 2's controller has its sticks swapped (an Xbox controller over USB, firmware before 3.0)
[p2]
swap sticks = on
```

Leave the Pocket's Controls menu (the Pocket's own per-game button mapping) at its default for a game that has a profile: the Controls menu comes first, for every
controller, and the profile on top of it. The core cannot see what the Controls menu did, so a profile that names a key the menu moved names the wrong one.

### The controller database

`/Assets/n64/common/n64paddb.txt` gives games profiles by their cartridge, as `n64savedb.txt` gives their save type: one line a game, the profile on one line
with `|` where a file would have a new line. It is used only when `database = on` is in `default.pad` (for every game) or in the game's file (for that game).

```
# <ID> [rev=<versions>] [crc=<CRC1><CRC2>]  <profile>
NSME crc=0123456789ABCDEF -        # (an example) a hack that keeps Super Mario 64's ID: nothing from the next line
NSM?  [pocket] C-Up = Start | start macro = C-Down + C-Up | [dock] stick = L stick | Z = ZL | L = L | c buttons = R stick
NZL? rev=0,1  [pocket] C-Up = Start | start macro = C-Down + C-Up | [dock] stick = L stick | Z = ZL | L = L | d-pad = D-pad
```

* **ID**: the four characters at 0x3B of the ROM header (the game's code and its region: `NSME` is Super Mario 64, USA); `?` matches any character, usually the
  region (`NSM?`: every region).
* `rev=0,1` (optional): the line is for those versions of the cartridge only (the header's byte 0x3F), 1 to 3 digits each.
* `crc=` (optional): the header's CRC1 and CRC2 (0x10 to 0x17), 16 hex digits: one ROM exactly. A ROM hack keeps the ID of its game but not its CRCs, so this is how
  a hack gets a line of its own, or (`-` for the profile) none of its game's.
* `#` or `;` starts a comment, to the end of the line (in a line of the database, `;` ends the whole line, not only its part up to the next `|`). Lines end as
  in a profile, and the file has at most 64 KiB (a bigger one is not used).
* A line with anything it does not understand is skipped whole, as if it were not there: a word after the ID that starts with `rev` or `crc` and is not written
  exactly as above (`crc = ...` with spaces), a control character, a profile with a line that would not be understood in a file (or a `database =`, a
  `dock style =`, a `sticks =` or a `swap sticks =`), or no profile at all (an ID alone). A line that is for a game but gives it nothing has `-` for its profile.
* The **first line that matches and is understood wins**, so a `crc=` or `rev=` line goes before its game's line, and a `?` line after the lines of a region.

What a line gives is the least it can: **your files and your menu beat it**.

* A button it sets counts only if neither `.pad` file sets that button for that controller.
* An option it sets counts only if neither `.pad` file sets it for that controller, and only while that option is at its default in the core's menu (in bold
  [above](#options-in-the-cores-menu), or not yet set by the Pocket): an option you changed in the menu is yours.
* The Pocket's Controls menu is not covered: it comes first, for every controller, and the core cannot see it. With `database = on`, as with a profile, leave
  the Controls menu at its default for the game (a line such as `[pocket] C-Up = Start` assumes the Pocket's Start key is the one the table at the top of this
  page gives).

A database line should describe what the game needs for any player: the Pocket's buttons (`[pocket]`: every button the game uses on the handheld's own keys) and
the Dock's controllers (`[dock]`: one layout for both [shapes](#two-kinds-of-dock-controller) where it can be: the left stick, Z on the Z trigger, L on L, the C
buttons on the right stick, the D-pad as the game wants it, and X, Y, ZR and Select for what a modern controller wants). Where the two shapes need different
layouts, the line has a `[dock modern]` part (or a `[dock n64]` part), as a file can; each is for the players whose style the files make it, and a player with no
style gets `[dock]` alone. The line cannot set a style: `dock style` in a line makes it one that is not understood, as `sticks` and `swap sticks` do. A controller [without
sticks](#a-controller-without-sticks) gets the line's `[all]`, `[dock]`, `[dock no sticks]` and player parts, and then the rules for it. For example:

```
NDN?  [dock] stick = L stick | c buttons = R stick | Z = ZL, ZR | L = L | C-Up = none | [dock modern] stick = R stick | c buttons = L stick
```

**When it is read.** The files are read when the game starts and at "Restart Game"; a change counts from the next start. A Sleep and a Memory keep the profile
the game had when they were made: a state put back has its own, whatever the files say now. A real N64 controller on the Analogizer's SNAC port is the game's own
and has no profile. With no file, the start sends the Pocket three short requests (two files looked for, the ROM's name; the database is looked for only when a file
asks for it) and the game's clock does not count the
time they take. A Pocket that does not answer a request within half a second is not asked again: a file already read stays in use (`default.pad`, if the
request that failed was for the game's file), and nothing more is read; if it was the first request, no profile is used. The time the start takes for them
is an estimate, not a measurement: from the times measured for the Pocket's answers to such requests (16 to 20 ms to give the ROM's name, 50 ms to make a
file: [mips.md](mips.md)), about 50 to 75 ms with no file, 100 to 150 ms with both files, and up to about 250 ms with the database on as well.

#### The database that comes with the core

The core's package has an `n64paddb.txt` (it goes to `/Assets/n64/common/` with `n64savedb.txt`): 133 lines: 98 cartridges by their ID, and 35 ROMs by
their CRCs (ROM hacks, translations and a debug ROM). A hack gets its own line, ahead of its game's. It is off until you turn it on. Each line gives:

* `[pocket]`, in 120 lines: every input the game needs on the handheld's own keys (D-pad, A, B, X, Y, L, R, Select, Start), the frequent ones on
  the face buttons and the shoulders. Where the game needs more buttons than that, the line moves the rare ones to a chord or to R as modifier. The most
  common is `start macro = Select + Start`: Start alone is C-Up, Select is C-Down, and Select and Start together are the Nintendo 64's Start.
* `[dock]`, in every line: every controller in the Dock, players 1 to 4, in one layout made for both [Dock styles](#two-kinds-of-dock-controller), so
  no style needs to be set. The left stick is the joystick, Z is on the Z trigger (ZL), A, B and Start are where a Nintendo 64-shaped controller has
  them, and so, in most lines, are L and R. In 33 lines the game has no use for one of those buttons, or wants another with it, and its key
  carries another: L is C-Up in Ocarina of Time and Majora's Mask, Z in Mario Kart 64 and Star Fox 64, C-Left in Jet Force Gemini, for example; the
  line's own text shows which.
  The C buttons are on the right stick, which on an 8BitDo 64 is expected to be its C buttons (firmware 3.0; not checked on hardware). What only a modern controller has (X, Y, and on an 8BitDo 64 the
  right Z and minus too) adds to that: the C buttons, or the game's frequent actions, such as fire on ZR. The D-pad is the Nintendo 64's D-pad unless
  the game wants something else.
* `[dock modern]`, in 9 lines: the games whose best layout on a modern controller cannot be the 8BitDo 64's. The two-stick shooters move with
  the left stick and look with the right one, and Bangaioh and Mortal Kombat 4 put their attacks on the face buttons. A player gets it with
  `dock style = modern`; without it these games play the Nintendo 64's own layout.
* `[dock no sticks]`, in 35 lines: where the layout the core makes for a controller without sticks would not suit the game: the D-pad moves
  the joystick there and also presses the Nintendo 64's D-pad, which some games use for something else (and a game played on the D-pad wants the
  other way round), or the C buttons the core places would share a key with another button. Every other line relies on that automatic layout.
  A controller whose sticks do not work (over USB before firmware 3.0, for one) needs `sticks = off` for its player (see [A controller without sticks](#a-controller-without-sticks)).

Each line was written from the game's manual, the hack's readme, FAQs and walkthroughs, and for some hacks their source or the ROM's own code. Three
SM64 hacks (Return to Yoshi's Island, Only Up 64, Peach's Fury) document no controls of their own, so their lines are Super Mario 64's, and Virtual Pro
Wrestling 2's line follows its sibling WWF WrestleMania 2000. A game has a line only if the line plays better than the menu's
defaults. Every line is the whole profile with the defaults of the core's menu and no file of yours. [The database, game by game](n64paddb.md) has a row for each line:
what it gives the handheld, the Dock's controllers and a controller without sticks.

**To use it**, write a `default.pad` in `/Assets/n64/common/` with this one line in it:

```
database = on
```

Leave the Pocket's Controls menu and the core's controller options at their defaults. Add `dock style = modern` only if you want the 9 games'
modern layouts (your controllers are Switch Pro or Xbox style), and `sticks = off` in a player's section (`[p2]`, ...) for a controller whose sticks do not work.
Your files still come first. A game's own `.pad` changes what you want for that game, and `database = off` in it turns the line off for that game alone.
An update of the core replaces `n64paddb.txt`, so keep your own changes in `.pad` files, not in the database.

**Swapped sticks.** Before firmware 3.0 the Dock swapped an Xbox controller's two sticks over USB; 3.0 fixes it. With older firmware (or any controller
whose sticks still arrive swapped), `swap sticks = on` for its player in `default.pad` ([Swapped sticks](#swapped-sticks)) swaps them back, so every line
works as written, the `[dock modern]` parts included. Do not set it for a controller whose sticks are not swapped.

**8BitDo 64.** The lines take its C buttons as arriving only as its right stick, as expected with firmware 3.0 (not checked on hardware). Before 3.0,
C-Right and C-Down were reported to repeat another button too (see [Tested controllers](#tested-controllers)); with such firmware, those two press that
button too, with the database as without it.

**Without sticks.** Checked for every line, through the runtime's parser, with `sticks = off` and with a pad the Dock reports without analog sticks (whatever its stick bytes). On a **modern controller
without sticks** (all its keys), every button the game uses has a key, and no key presses two buttons that the game's Dock layout keeps apart. An
**N64-shaped controller without sticks** (an 8BitDo 64 with `sticks = off`: eight keys, no X or Y) is not fully covered: in 128 of the 133 lines at least one
button the game uses cannot be pressed on it, mostly C-Left and C-Right, which the automatic layout puts on Y and X (in 49 lines one of them is a core
action). For such a player, give those buttons keys in that game's own `.pad` (its `[dock no sticks]`), as [A controller without
sticks](#a-controller-without-sticks) shows: keys the game's line leaves free, since what the line puts on a key stays there. In `default.pad` that
player needs only `sticks = off`.

## Controllers in the Dock

Up to four players can play with the controllers connected to the Dock. Each controller the Dock reports as connected is a player. A controller with analog sticks can use one of them as the joystick: set **Stick** to L stick or R stick.

### Supported

* Up to four controllers, with the same buttons and options as above.
* Controllers can be connected or removed while a game runs.
* Controller Pak in controller 1.
* Transfer Pak in controller 1 and in controller 2. Transfer Pak with a Game Boy cartridge in the Pocket's slot is controller 1's only; Transfer Pak SD can be in either ([settings](usage.md#transfer-paks)).

### Not supported

* **Rumble Pak.** The Dock gives the core no way to make a controller vibrate.
* A Controller Pak in controllers 2, 3 and 4.
* A Transfer Pak in controllers 3 and 4.
* **Different settings for each controller in the menu.** The core's options apply to all the controllers connected. A [controller profile](#controller-profiles-the-pockets-buttons-and-the-docks-controllers-apart) gives the Pocket's buttons, the Dock's controllers and each player their own.
* **The joystick of a controller connected by USB.** See [known problems](#known-problems).

### Tested controllers

| Controller | Result |
|---|---|
| Nintendo Switch Pro Controller | Works well. |
| Xbox controller | Before firmware 3.0, over USB, the two joysticks were swapped; 3.0 fixes it. With older firmware, a [controller profile](#swapped-sticks) swaps them back: `swap sticks = on` for its player. |
| Nintendo Switch Online N64 controller | Before firmware 3.0: the joystick does not work, and C-Right and C-Up are unassigned or repeat another button. Reported fixed by 3.0 (upstream issue #130). With 3.0 its C buttons are expected on the right stick and its Z on `ZL`: likely, not checked. |
| 8BitDo 64 controller | Before firmware 3.0: C-Right and C-Down repeat another button. Reported fixed by 3.0 (upstream issue #213). With 3.0 its C buttons are expected on the right stick, its left Z on `ZL` and its right Z on `ZR`: likely, not checked. |

### Known problems

* **The joystick of a controller connected by USB.** Before firmware 3.0, over USB, the Dock was reported not to send the four most significant bits of the joystick's X axis (upstream issue #118, a Switch Pro controller), so the joystick cannot work properly; whether 3.0 still does this is not known. If the joystick does not work, connect the controller by Bluetooth, or use the D-pad. With [controller profiles](#a-controller-without-sticks), `sticks = off` for that player keeps the sticks out of its layout and puts each C button on a key.
* **An Xbox controller's two joysticks were swapped** over USB before firmware 3.0, which fixes it. With older firmware, [controller profiles](#swapped-sticks) swap them back: `swap sticks = on` for that player.
* **The left stick on the D-pad.** Before firmware 3.0 the Dock was seen to press the D-pad too while a Switch Pro controller's left stick was pushed (upstream pull request #122). The core ignores those D-pad presses while a setting reads the left stick. Whether 3.0 still does this, and for which controllers, has not been checked: where it does, a layout with **D-pad** set to D-pad and the joystick not on the left stick presses the Nintendo 64's D-pad when that stick moves.
* All the problems on this page have been reported to Analogue Support.

## Controllers on the Analogizer

With an [Analogizer](https://analogizer-fpga.com) in the Pocket's cartridge slot and an N64 SNAC board connected to it, real Nintendo 64 controllers can be plugged in. The wiring is explained on the Analogizer's own page: <https://analogizer-fpga.com/pages/nintendo-64-snac>.

### The harness

To connect the SNAC board to the Analogizer you need a small harness: two USB 3 boards, six Dupont cables and 18 pins, soldered and wired as the infographic shows.

* [Harness infographic (English)](snac-harness-en.pdf)
* [Infografía del arnés (español)](snac-harness-es.pdf)

### Supported

The original Nintendo 64 controllers and all the peripherals tested so far work.

* Up to four original Nintendo 64 controllers, one for each port of the SNAC board.
* Players are chosen one by one with the **Analogizer controllers** option, so the SNAC board can serve all four players or just some of them, and the Dock's controllers the rest:

  | Choice | Players on the SNAC | Players on the Dock |
  |---|---|---|
  | **Dock: P1P2P3P4** | none | 1, 2, 3, 4 |
  | SNAC: P1P2P3P4 | 1, 2, 3, 4 | none |
  | Dock: P1, SNAC: P2P3P4 | 2, 3, 4 | 1 |
  | SNAC: P1, Dock: P2P3P4 | 1 | 2, 3, 4 |
  | SNAC: P1P2, Dock: P3P4 | 1, 2 | 3, 4 |
  | SNAC: P1P2P3, Dock: P4 | 1, 2, 3 | 4 |

* A real controller reports what it has plugged in, and the game talks to it directly, so the accessories in a real controller (Controller Pak, Rumble Pak, Transfer Pak) are the real ones. Their own settings in the core's menu are not used for them.
* The choice can be changed while a game runs, but a game looks for its controllers when it starts: use **Restart Game** after changing it.
