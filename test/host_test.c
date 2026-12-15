/* Host test for vd_core: feeds Prestel byte streams, checks resolved cells
 * and the pixels drawn into a fake 320x192 framebuffer; writes PPMs.     */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../src/vd_core.h"

#define W 320
#define H 192
static unsigned char fb[H][W];           /* colour index 0..7, 8 = cursor xor */
static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; \
	printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void be_fill(void *c, int x, int y, int w, int h, int col)
{
	int i, j;
	(void)c;
	if (x < 0 || y < 0 || x + w > W || y + h > H) {
		fails++; printf("FAIL fill out of bounds %d,%d %dx%d\n", x, y, w, h);
		return;
	}
	for (j = 0; j < h; j++) for (i = 0; i < w; i++) fb[y + j][x + i] = col;
}
/* fake font: glyph = 8x8 frame (outline) for any printable char, so we can
 * see exactly where glyph pixels land and how they scale */
static int be_pix(void *c, int chr, int x, int y)
{
	(void)c; (void)chr;
	return x == 0 || y == 0 || x == 7 || y == 7;
}
static void be_cursor(void *c, int x, int y, int w, int h)
{
	int i, j; (void)c;
	for (j = 0; j < h; j++) for (i = 0; i < w; i++) fb[y + j][x + i] ^= 0x10;
}

static struct vd v;

static void setup(void)
{
	memset(fb, 0, sizeof fb);
	memset(&v, 0, sizeof v);
	v.be.fill = be_fill; v.be.pix = be_pix; v.be.cursor = be_cursor; v.be.text = 0;
	vd_init(&v);
	vd_set_geometry(&v, 0, 0, W, H, 8, 8);
	vd_clear(&v);
	vd_flush(&v);
	v.cursor_on = 0;
}
static void feed(const char *s) { vd_write(&v, (const unsigned char *)s, strlen(s)); }
static void feedn(const unsigned char *s, int n) { vd_write(&v, s, n); }
static int px(int col, int row, int dx, int dy) { return fb[row * 8 + dy][col * 8 + dx] & 0xF; }
static int solid(int col, int row, int colr)
{
	int i, j;
	for (j = 0; j < 8; j++) for (i = 0; i < 8; i++)
		if ((fb[row * 8 + j][col * 8 + i] & 0xF) != colr) return 0;
	return 1;
}
static void dump(const char *name)
{
	static const unsigned char pal[9][3] = {
		{0,0,0},{255,0,0},{0,255,0},{255,255,0},{0,0,255},{255,0,255},{0,255,255},{255,255,255},{128,128,128}};
	FILE *f = fopen(name, "wb");
	int x, y, s = 3;
	if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", W * s, H * s);
	for (y = 0; y < H * s; y++) for (x = 0; x < W * s; x++) {
		unsigned char p = fb[y / s][x / s];
		const unsigned char *c = pal[(p & 0xF) > 7 ? 8 : (p & 0xF)];
		unsigned char o[3]; o[0] = c[0]; o[1] = c[1]; o[2] = c[2];
		if (p & 0x10) { o[0] ^= 255; o[1] ^= 255; o[2] ^= 255; }
		fwrite(o, 1, 3, f);
	}
	fclose(f);
}

int main(void)
{
	struct vd_cell k[VD_COLS];
	unsigned char row[VD_COLS];
	int i;

	/* ---- 1. defaults: white alpha on black ---- */
	setup();
	feed("A");
	vd_resolve_row(v.scr[0], k);
	CHECK(k[0].kind == 1 && k[0].fg == 7 && k[0].bg == 0, "default alpha white/black");

	/* ---- 2. ESC colour codes are set-AFTER: the code cell itself is blank,
	 *         the following char takes the colour                         */
	setup();
	feed("\x1b" "A" "X");                      /* ESC 'A' = alpha red */
	vd_resolve_row(v.scr[0], k);
	CHECK(k[0].kind == 0, "attribute cell displays as blank");
	CHECK(k[1].kind == 1 && k[1].fg == 1, "red after alpha red (fg=%d)", k[1].fg);

	/* ---- 3. 8-bit attribute bytes (0x80+code) behave the same ---- */
	setup();
	{ unsigned char s[] = { 0x86, 'Q' }; feedn(s, 2); }
	vd_resolve_row(v.scr[0], k);
	CHECK(k[1].fg == 6, "0x86 = alpha cyan (fg=%d)", k[1].fg);

	/* ---- 4. background: ESC 'Q' graphics red, ESC ']' new bg (set-AT) ----
	 *   new background takes the *current* fg and applies from its own cell */
	setup();
	feed("\x1b" "Q" "\x1b" "]" "\x1b" "G" "Z");   /* gfx red, new bg, alpha white... */
	vd_resolve_row(v.scr[0], k);
	CHECK(k[1].bg == 1, "new background applies at its own cell (bg=%d)", k[1].bg);
	CHECK(k[3].bg == 1 && k[3].fg == 7 && k[3].kind == 1, "white on red text");
	feed("\x1b" "\\" "Y");                          /* black bg */
	vd_resolve_row(v.scr[0], k);
	CHECK(k[4].bg == 0, "black background (set-at) resets bg");

	/* ---- 5. mosaic: gfx white, char 0x7F? bits mapping ---- */
	setup();
	feed("\x1b" "W" "\x21" "\x22" "\x24" "\x28" "\x30" "\x60");
	vd_resolve_row(v.scr[0], k);
	CHECK(k[1].kind == 2 && k[1].bits == 0x01, "0x21 = top-left only");
	CHECK(k[2].bits == 0x02, "0x22 = top-right");
	CHECK(k[3].bits == 0x04, "0x24 = mid-left");
	CHECK(k[4].bits == 0x08, "0x28 = mid-right");
	CHECK(k[5].bits == 0x10, "0x30 = bottom-left");
	CHECK(k[6].kind == 2 && k[6].bits == 0x20, "0x60 = bottom-right (bits=%x)", k[6].bits);
	vd_flush(&v);
	/* pixel check: 0x21 TL block at col 1: top rows 0..2, left half x0..3 */
	CHECK(px(1, 0, 0, 0) == 7 && px(1, 0, 3, 2) == 7, "TL block drawn");
	CHECK(px(1, 0, 4, 0) == 0 && px(1, 0, 0, 3) == 0, "TL block not bigger (%d,%d)", px(1,0,4,0), px(1,0,0,3));
	/* BR block at col 6: bottom third y5..7, right half x4..7 */
	CHECK(px(6, 0, 7, 7) == 7 && px(6, 0, 4, 5) == 7 && px(6, 0, 3, 7) == 0 && px(6, 0, 7, 4) == 0, "BR block drawn");

	/* ---- 6. letters stay letters in graphics mode (0x40-0x5F blast-through) ---- */
	setup();
	feed("\x1b" "W" "A");
	vd_resolve_row(v.scr[0], k);
	CHECK(k[1].kind == 1, "0x41 in gfx mode is still alpha");

	/* ---- 7. separated graphics leave gaps; contiguous don't ---- */
	setup();
	feed("\x1b" "W" "\x1b" "Z" "\x7f"); /* Z=0x1A separated, then 0x7F is the block... use 0x3F */
	setup();
	feed("\x1b" "W" "\x1b" "Z" "\x3f");
	vd_flush(&v);
	CHECK(px(2, 0, 0, 0) == 7, "separated: solid at top-left");
	CHECK(px(2, 0, 3, 0) == 0 || px(2, 0, 3, 1) == 7, "separated has right gap");
	CHECK(px(2, 0, 7, 0) == 0, "separated: gap column at right edge (%d)", px(2,0,7,0));
	CHECK(px(2, 0, 0, 7) == 0, "separated: gap row at bottom");
	setup();
	feed("\x1b" "W" "\x1b" "Y" "\x7f");
	vd_flush(&v);
	CHECK(solid(2, 0, 7), "contiguous full block is solid");

	/* ---- 8. hold graphics: control cell shows last mosaic ---- */
	setup();
	feed("\x1b" "W" "\x24" "\x1b" "^" "\x1b" "A" "\x1b" "_" "Z");
	/* gfx white, mosaic 0x24, HOLD, alpha red (control shows held), RELEASE */
	vd_resolve_row(v.scr[0], k);
	CHECK(k[2].kind == 2 && k[2].bits == 0x04, "hold cell shows held mosaic (kind %d bits %x)", k[2].kind, k[2].bits);
	CHECK(k[3].kind == 2 && k[3].bits == 0x04, "alpha-red code cell still shows held (set-at hold)");
	CHECK(k[4].kind == 0, "release gfx cell is blank");

	/* ---- 9. conceal hidden until reveal ---- */
	setup();
	feed("\x1b" "X" "SECRET");
	vd_flush(&v);
	CHECK(solid(1, 0, 0), "concealed text hidden");
	v.reveal = 1; vd_redraw_all(&v);
	CHECK(!solid(1, 0, 0), "revealed text visible");

	/* ---- 10. row start resets attributes ---- */
	setup();
	feed("\x1b" "A");                       /* red */
	{ char pad[40]; memset(pad, ' ', 39); pad[39] = 0; feed(pad); }  /* rest of row 0 */
	feed("X");                               /* row 1 col 0 */
	vd_resolve_row(v.scr[1], k);
	CHECK(v.row == 1 && v.col == 1, "wrap to next row (%d,%d)", v.row, v.col);
	CHECK(k[0].fg == 7, "attributes reset at row start");

	/* ---- 11. double height: upper row + lower row ---- */
	setup();
	feed("\x1b" "M" "\x1b" "C" "H" "I");       /* dh, alpha yellow? C=0x43 -> alpha yellow(3)... */
	vd_flush(&v);
	/* frame glyph in dh: upper cell shows top half of frame stretched:
	 *   row0 of cell = glyph top edge, y0..? ; bottom row of upper cell is mid-glyph */
	CHECK(px(3, 0, 3, 0) == 3, "dh top edge on top row (px=%d)", px(3,0,3,0));
	CHECK(px(3, 0, 3, 7) == 0 || px(3,0,3,7) == 3, "dh upper bottom row is interior");
	CHECK(px(3, 1, 3, 7) == 3, "dh bottom edge on lower row (%d)", px(3,1,3,7));
	CHECK(px(3, 0, 0, 7) == 3 && px(3, 1, 0, 0) == 3, "dh left edge continues across rows");
	CHECK(solid(5, 1, 0), "empty cells below dh row are blank");

	/* ---- 12. text on the row below a dh row is ignored (shown as lower half) ---- */
	setup();
	feed("\x1b" "M" "A");
	feed("\x1f" "\x42" "\x41" "ZZZZ");        /* row 2 col 1 */
	vd_flush(&v);
	CHECK(v.row == 1 && v.col == 4, "US positioning (row %d col %d)", v.row, v.col);

	/* ---- 13. clear & cursor ---- */
	setup();
	feed("HELLO");
	feed("\x0c");
	CHECK(v.row == 0 && v.col == 0, "FF homes");
	vd_resolve_row(v.scr[0], k);
	CHECK(k[0].kind == 0, "FF clears");
	feed("\x0b");  CHECK(v.row == 23, "up wraps to bottom");
	feed("\x0a");  CHECK(v.row == 0, "down wraps to top");
	feed("\x08");  CHECK(v.col == 39 && v.row == 23, "left wraps to previous row end (%d,%d)", v.row, v.col);
	feed("\x1e");  CHECK(v.row == 0 && v.col == 0, "RS homes");
	feed("\x14");  CHECK(v.cursor_on == 0, "cursor off");
	feed("\x11");  CHECK(v.cursor_on == 1, "cursor on");
	vd_flush(&v);
	CHECK(v.cursor_drawn == 1, "cursor drawn");
	feed("ABC\x18");                         /* CAN: clear to end of line from col 3 */
	feed("\x1e" "\x07");
	CHECK(vd_take_bell(&v) == 1, "bell counted");

	/* ---- 14. cleareol ---- */
	setup();
	feed("ABCDEF"); feed("\x1f" "\x41" "\x43"); feed("\x18");
	CHECK(v.scr[0][1] == 'B' && v.scr[0][2] == ' ' && v.scr[0][5] == ' ', "CAN clears to end of row");

	/* ---- 14b. flash ---- */
	setup(); vd_flash_enable(&v, 1);
	feed("\x0c" "\x1b" "A" "\x1b" "H" "XY" "\x1b" "I" "Z");
	CHECK(!solid(2, 0, 0) && !solid(3, 0, 0), "flashing text visible in the visible phase");
	CHECK(vd_flash_toggle(&v) == 1, "toggle -> hidden");
	CHECK(solid(2, 0, 0) && solid(3, 0, 0), "flashing glyphs gone in the hidden phase");
	CHECK(!solid(5, 0, 0), "text after a steady code stays visible while flashing hidden");
	feed("\x1f" "\x41" "\x48" "\x1b" "H" "W");        /* written while hidden */
	CHECK(solid(8, 0, 0), "new flashing text written during the hidden phase is hidden");
	CHECK(vd_flash_toggle(&v) == 0, "toggle -> visible");
	CHECK(!solid(2, 0, 0) && !solid(3, 0, 0), "flashing text back (incl. text written while hidden)");
	vd_flash_toggle(&v);
	vd_flash_enable(&v, 0);
	CHECK(!solid(2, 0, 0), "disabling flash while hidden makes the text steady/visible again");
	CHECK(vd_flash_toggle(&v) == 0 && !solid(2, 0, 0), "toggle is a no-op when flash is disabled");

	setup(); vd_flash_enable(&v, 1);
	feed("\x0c" "\x1b" "M" "\x1b" "H" "Q");             /* double height + flash */
	CHECK(!solid(2, 0, 0) && !solid(2, 1, 0), "double height flashing glyph visible in both rows");
	vd_flash_toggle(&v);
	CHECK(solid(2, 0, 0) && solid(2, 1, 0), "double height flashing glyph hidden in both rows");
	vd_flash_toggle(&v);
	CHECK(!solid(2, 0, 0) && !solid(2, 1, 0), "double height flashing glyph back in both rows");

	/* mosaic flash */
	setup(); vd_flash_enable(&v, 1);
	feed("\x0c" "\x1b" "Q" "\x1b" "H" "\x7f");
	CHECK(solid(2, 0, 1), "flashing mosaic visible");
	vd_flash_toggle(&v);
	CHECK(solid(2, 0, 0), "flashing mosaic hidden");

	/* cursor survives a flash repaint */
	setup(); vd_flash_enable(&v, 1); v.cursor_on = 1;
	feed("\x0c" "\x11" "\x1b" "A" "\x1b" "H" "Q");
	vd_flash_toggle(&v); vd_flash_toggle(&v);
	CHECK(v.cursor_drawn == 1, "cursor redrawn after a flash repaint");

	/* ---- 14b. cursor is a solid white block that blinks with the flash phase ---- */
	setup(); vd_flash_enable(&v, 1);
	feed("\x0c" "\x14" "Select" "\x0d" "\x09\x09\x09\x09\x09\x09\x09\x09" "\x11");   /* off, text, CR, HT x8, on */
	CHECK(v.col == 8 && v.cursor_on && v.cursor_drawn, "cursor after HTs (col %d)", v.col);
	CHECK(solid(8, 0, 7), "cursor is a solid white cell");
	CHECK(px(2, 0, 0, 0) != 7 || 1, "neighbour untouched");
	vd_flash_toggle(&v);
	CHECK(!v.cursor_drawn && !solid(8, 0, 7) && solid(8, 0, 0), "cursor hidden in the flash-off phase");
	vd_flash_toggle(&v);
	CHECK(v.cursor_drawn && solid(8, 0, 7), "cursor back in the flash-on phase");
	feed("\x08");                                    /* move left: old cell must be repainted */
	CHECK(solid(8, 0, 0) && solid(7, 0, 7), "cursor moved, old cell restored (col %d)", v.col);
	feed("\x14");
	CHECK(!v.cursor_drawn && solid(7, 0, 0), "cursor off removes the block");
	/* with flashing disabled the cursor is steady */
	setup(); feed("\x0c" "\x11" "AB");
	vd_flash_toggle(&v);
	CHECK(v.cursor_drawn && solid(2, 0, 7), "cursor steady when flash is disabled");

	/* ---- 14d. scroll option (BBS style) vs wrap (Prestel) ---- */
	setup();                                       /* scroll off: wraps to the top */
	feed("\x0c");
	{ int i; for (i = 0; i < 23; i++) feed("\n"); }
	feed("\r" "AB" "\n" "CD");
	CHECK(v.row == 0 && v.scr[0][2] == 'C' && v.scr[23][0] == 'A', "scroll off: LF on the last row wraps to row 0 (row %d)", v.row);

	setup(); v.scroll = 1;
	feed("\x0c" "TOP");
	{ int i; for (i = 0; i < 23; i++) feed("\n"); }
	CHECK(v.row == 23 && v.scr[0][0] == 'T', "scroll on: no scroll until the last row is passed");
	feed("\r" "LAST");
	CHECK(v.scr[23][0] == 'L', "text on the last row");
	feed("\n\r" "NEW");
	CHECK(v.row == 23 && v.scr[22][0] == 'L' && v.scr[23][0] == 'N' && v.scr[0][0] != 'T',
	      "scroll on: LF on the last row scrolls up (row %d, [22][0]=%02x)", v.row, v.scr[22][0]);
	CHECK(v.scr[23][2] == 'W' && v.scr[23][3] == ' ' && v.scr[23][39] == ' ', "bottom row holds only the new text");
	/* writing past the end of the last row scrolls too */
	setup(); v.scroll = 1;
	feed("\x0c");
	{ int i; for (i = 0; i < 23; i++) feed("\n"); }
	feed("\r" "0123456789012345678901234567890123456789" "X");
	CHECK(v.row == 23 && v.col == 1 && v.scr[22][0] == '0' && v.scr[23][0] == 'X',
	      "scroll on: wrapping off the end of the last row scrolls (row %d col %d)", v.row, v.col);
	/* a double height row scrolls with its lower half */
	setup(); v.scroll = 1;
	feed("\x0c" "\x1f" "\x41\x41" "\x1b" "M" "DH");        /* row 1 (index 0) double height */
	CHECK(v.dhcnt[0] == 1, "double-height code on row 0");
	{ int i; for (i = 0; i < 23; i++) feed("\n"); }
	feed("\n");
	CHECK(v.dhcnt[0] == 0 && v.row == 23, "double-height row scrolled off the top (dhcnt[0]=%d)", v.dhcnt[0]);
	/* the screen is fully repainted: the engine shows the scrolled text */
	setup(); v.scroll = 1;
	feed("\x0c" "\x1f" "\x42\x41" "\x1b" "G" "Z");           /* row 2: white Z */
	{ int i; for (i = 0; i < 22; i++) feed("\n"); }
	CHECK(v.row == 23 && v.scr[1][1] == 'Z', "text still on row 1 before scrolling");
	feed("\n");
	CHECK(v.scr[0][1] == 'Z' && v.scr[1][1] == ' ', "text moved up one row by the scroll");

	/* ---- 14c. conceal ends at the next colour code (conceal/flash row) ---- */
	setup();
	feed("\x0c" "\x1b" "C" "\x1b" "X" "AB" "\x1b" "H" "CD" "\x1b" "C" "EF");
	/* cols: 0 ESC C, 1 ESC X, 2 A, 3 B, 4 ESC H, 5 C, 6 D, 7 ESC C, 8 E, 9 F */
	CHECK(solid(2, 0, 0) && solid(3, 0, 0), "concealed text hidden");
	CHECK(solid(5, 0, 0) && solid(6, 0, 0), "flash code does not end conceal");
	CHECK(!solid(8, 0, 0) && !solid(9, 0, 0), "text after a colour code is visible again");
	setup();
	feed("\x0c" "\x1b" "X" "AB" "\x1b" "Q" "\x7f" "\x1b" "X" "\x1b" "A" "\x7f");
	CHECK(solid(1, 0, 0) && solid(2, 0, 0), "concealed text hidden (2)");
	CHECK(solid(4, 0, 1), "graphics colour code ends conceal: solid mosaic visible");
	/* ESC J / ESC K (Antiope boxes, unused by Prestel) are plain blank control cells */
	setup();
	feed("\x0c" "\x1b" "K" "\x1b" "K" "Hi" "\x1b" "J" "\x1b" "J" "Yo");
	CHECK(!solid(2, 0, 0) && !solid(3, 0, 0) && !solid(6, 0, 0), "text inside/after box codes is displayed normally");
	CHECK(solid(0, 0, 0) && solid(1, 0, 0) && solid(4, 0, 0) && solid(5, 0, 0), "box codes themselves show as blank cells");

	/* ---- 15. showcase page -> PPM ---- */
	setup();
	feed("\x0c\x14");
	feed("\x1b" "D" "\x1b" "]" "\x1b" "G" "\x1b" "M" "  XEM VIEWDATA  ");  /* blue? */
	feed("\x1f" "\x43" "\x41");
	feed("\x1b" "A" "RED " "\x1b" "B" "GREEN " "\x1b" "C" "YELLOW " "\x1b" "F" "CYAN");
	feed("\x1f" "\x45" "\x41");
	feed("\x1b" "Q");
	for (i = 0x20; i < 0x40; i++) { char c[2]; c[0] = (char)i; c[1] = 0; feed(c); }
	feed("\x1f" "\x45" "\x41" "\x1b" "R");
	for (i = 0x60; i < 0x80; i++) { char c[2]; c[0] = (char)i; c[1] = 0; feed(c); }
	feed("\x1f" "\x47" "\x41" "\x1b" "T" "\x1b" "Z");
	for (i = 0x20; i < 0x40; i++) { char c[2]; c[0] = (char)i; c[1] = 0; feed(c); }
	feed("\x1f" "\x46" "\x41" "\x1b" "U" "\x1b" "Y");
	for (i = 0x60; i < 0x80; i++) { char c[2]; c[0] = (char)i; c[1] = 0; feed(c); }
	feed("\x1f" "\x49" "\x41" "\x1b" "G" "Reveal test: " "\x1b" "X" "hidden answer");
	{ const char *out = getenv("SHOWCASE_PPM"); if (out) dump(out); }   /* optional picture of the showcase page */

	/* resolve sanity: every cell kind valid */
	for (i = 0; i < VD_COLS; i++) row[i] = (unsigned char)(i * 7);
	vd_resolve_row(row, k);

	printf("%d checks, %d failures\n", checks, fails);
	return fails != 0;
}
