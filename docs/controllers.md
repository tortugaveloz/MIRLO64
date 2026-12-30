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
* `/Saves/n64/common/<the game's ROM name>.pad` (the name of the ROM without its extension, as the GameShark file `<name>.gs` next to it): the game's own.

With neither file nothing changes: the controllers are exactly as the options and the Controls menu make them. A profile does not show in the menu.

**Which file wins.** Each file is first worked out on its own for each controller (its sections, below). Then **whatever the game's file sets** (a button or an
option, in any of its sections) **replaces what `default.pad` gives that controller**, and what neither file sets is the core's menu. So a game's `[all] Z = L`
beats a `[dock] Z = ZL` in `default.pad`.

### The file

```
# The Dock: the 8BitDo 64 and other modern controllers -- the left stick is the joystick, Z on the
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
| `[p1]` ... `[p4]` | one player, whatever the controller |

Within a file they apply in that order, each over the one before: `[all]`, then `[pocket]` or `[dock]`, then the player's. A line may follow its section on the
same line (`[dock] Z = ZL`).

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

They do what the menu's options of the same name do. So `d-pad = D-pad` under `[dock]` gives the Dock's controllers the Nintendo 64's D-pad while the handheld's
D-pad stays the joystick. Set `stick` too in `[dock]`: the menu's default, D-pad, would leave a Dock controller's stick unused.

Leave the Pocket's Controls menu (the Pocket's own per-game button mapping) at its default for a game that has a profile: the Controls menu comes first, for every
controller, and the profile on top of it. The core cannot see what the Controls menu did, so a profile that names a key the menu moved names the wrong one.

**When it is read.** The files are read when the game starts and at "Restart Game"; a change counts from the next start. A Sleep and a Memory keep the profile
the game had when they were made: a state put back has its own, whatever the files say now. A real N64 controller on the Analogizer's SNAC port is the game's own
and has no profile. With no file, the start sends the Pocket three short requests (two files looked for, the ROM's name) and the game's clock does not count the
time they take. A Pocket that does not answer a request within half a second is not asked again: a file already read stays in use (`default.pad`, if the
request that failed was for the game's file), and nothing more is read; if it was the first request, no profile is used.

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
| Xbox controller | The two joysticks are swapped. |
| Nintendo Switch Online N64 controller | The joystick does not work. C-Right and C-Up are unassigned or repeat another button. |
| 8BitDo 64 controller | C-Right and C-Down repeat another button. |

### Known problems

* **The joystick of any controller works only over Bluetooth.** Over USB, the Dock does not send the four most significant bits of the joystick's X axis, so the joystick cannot work properly. If you need the joystick, connect the controller by Bluetooth; over USB, use the D-pad.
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
