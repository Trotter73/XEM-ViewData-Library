# xemviewdata.library - change history

Version 4.0 was the first release. Later versions are listed below.

## Version 4.1

* Glyph scaling now uses precomputed lookup tables (built when the window
  size changes), so drawing needs no multiply/divide per pixel. Output is
  pixel-identical to 4.0 (320 random renders compared).
  Emulated 68000 cycles for one full demo page: 8x8 cells 17.0M -> 6.6M,
  10x11 cells 81.1M -> 18.3M, 16x20 cells 125.6M -> 25.8M.
  These are emulator cycle counts, not measurements on real hardware.
* (The 4.1 `Teletext font` option was removed in 4.10; old `TELETEXT=` keys in
  a prefs file are ignored.)


## Flash (version 4.4)

* The flash attribute (ESC H) flashes: text visible for 750 ms, blank for
  250 ms. Mosaics flash too; double-height rows hide and show both halves
  together. Only rows containing a flash code are repainted.
* Flash is driven by a small helper process of its own (named
  "xemviewdata flash") that waits on timer.device, so it works with hosts
  that never call XEmulatorSignal, e.g. DCTelnet. It is started by
  OpenConsole and stopped by CloseConsole/Cleanup. Every entry point that
  draws holds a semaphore, so the helper and the host never draw at once.
* If the helper does not exit within about 10 seconds of a stop request,
  Cleanup leaves the console memory allocated (a small leak) rather than
  free memory the helper may still use.
* Option `Flash` (prefs `FLASH=YES|NO`, default YES) turns it off.
* (The `Debug log` option used in 4.4-4.9 was removed in 4.10; old `DEBUG=`
  keys are ignored.)
* The library never writes through `xem_signal` (DCTelnet leaves it NULL).

## Host differences worth knowing

DCTelnet only calls Setup, OpenConsole, CloseConsole, Cleanup, Write and
Options. It does not call UserMon, HostMon, Signal or NewSize, so with
DCTelnet the HELP key (reveal) and the cursor-key mapping are not available;
use Options -> Reveal instead.

## Version 4.6

* Conceal (ESC X) now ends at the next text or graphics colour code, as in
  teletext/BBC/MythTV decoders. Before, everything after a conceal code was
  hidden to the end of the row, which also hid any flashing text that followed.
* Box codes (ESC J / ESC K, Antiope only; the Prestel terminal specification
  says Prestel does not use start/end box) are treated as ordinary blank
  control cells, so text inside "boxes" displays normally.

## Version 4.7

* Options -> `Show test page` writes a built-in feature test page (colours,
  mosaics, flash, conceal, boxes, double height) into the display, so flash
  and conceal can be checked without any server.
* The debug log also records the page state at the 10th and 40th flash toggle.

## Version 4.8 - cursor (see 4.9 for the version now built)

The Telstar server ends its "Select item or *page# :" prompt with cursor-on
(0x11) after positioning with CR and HTs, and the PC client shows that as a
flashing white block. Until now the library drew the cursor by inverting the
cell, whose colour depends on the screen palette and which never blinked.

- The cursor is now a solid white block (colour 7, so it follows the Pens
  option), drawn with the normal fill call and removed by repainting the cell
  from screen memory, so it can never get out of step with the page.
- It blinks with the flash phase (Options -> Flash). With Flash off it is steady.
- `Cursor` in Options still switches it off completely; 0x14 hides it as before.

## Version 4.9 - pens follow the screen palette

The default pens used to be 0..7, which only gives the right colours when the
screen palette happens to be black, red, green, yellow, blue, magenta, cyan,
white. Workbench's palette is not (its pen 7 is salmon, so white text looked
red). At OpenConsole the library now reads the screen's palette with
GetRGB4 and picks, for each viewdata colour, the nearest pen. If the palette
cannot be read it falls back to pens 0..7 as before. A saved `PENS=` setting
(or Options -> Pens) still overrides this, and Reset returns to the automatic
choice. The debug log now starts with `library-version` (0x0409 = 4.9) and
the chosen pens (`pens-0-3`, `pens-4-7`, one byte per colour).

## Version 4.10 - clean-up

Removed the `Teletext font` option and the `Debug log` option (and the code
behind them: the font-layout switch, the log buffer, the page-state counters).
Old prefs files that still contain `TELETEXT=` or `DEBUG=` load without error;
the keys are ignored. Everything else is unchanged from 4.9.

## Version 4.10 (release)

* The built-in test page is now an original page written for this project
  (`tools/make_testpage.py` generates `src/testpage.h` and `test/test_page.bin`);
  it replaces the page used while debugging.
* README rewritten as user documentation; added LICENSE (MIT) and an Aminet
  `.readme`.

## Version 4.11 - Scroll option

* New option `Scroll` (prefs `SCROLL=YES|NO`, default off). When on, a line
  feed on the bottom row, or text running off the end of it, scrolls the page up
  one row and blanks the new bottom row, instead of wrapping the cursor to the
  top. This is what BBS text screens such as BeeBS mail reading expect; Prestel
  services keep the default (wrap).

## Repository clean-up (no change to the library)

* The unit tests no longer write a picture to a fixed path (it crashed on other
  machines); set `SHOWCASE_PPM=file.ppm` to get one.
* Added `.gitignore` (build output only; the built library is kept in the repository).
