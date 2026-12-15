/* host_dump: run the portable engine on a byte stream and dump the framebuffer
 * (pen numbers), for comparison with the emulated 68000 library.
 *   host_dump stream.bin left top width height [cursor_on]  > fb.bin
 * Output: u16 W, u16 H (big endian), then W*H bytes.  0xFF = never drawn.
 * Geometry mirrors the emulated window: right border 4, bottom border 2.   */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/vd_core.h"

static unsigned char *fb;
static int FW, FH, BL, BT, BW, BH;

static void be_fill(void *c, int x, int y, int w, int h, int col)
{
	int x1 = x + w - 1, y1 = y + h - 1, i, j;
	(void)c;
	if (x < BL) x = BL;
	if (y < BT) y = BT;
	if (x1 >= BL + BW) x1 = BL + BW - 1;
	if (y1 >= BT + BH) y1 = BT + BH - 1;
	if (x1 < x || y1 < y) return;
	for (j = y; j <= y1; j++) for (i = x; i <= x1; i++) fb[j * FW + i] = col;
}
static int be_pix(void *c, int chr, int x, int y)
{
	(void)c;
	if (chr < 32 || chr > 255) chr = 256;           /* default glyph */
	return ((chr * 7 + x * 3 + y * 5) % 3) == 0;
}
static void be_cursor(void *c, int x, int y, int w, int h)
{
	int i, j; (void)c;
	for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) fb[j * FW + i] ^= 7;
}

int main(int argc, char **argv)
{
	static struct vd v;
	FILE *f;
	unsigned char *buf;
	long n;
	int i, cursor = 1, toggles = 0, scroll = 0;
	unsigned char hdr[4];

	if (argc < 6) return 2;
	BL = atoi(argv[2]); BT = atoi(argv[3]); BW = atoi(argv[4]); BH = atoi(argv[5]);
	if (argc > 6) cursor = atoi(argv[6]);
	if (argc > 7) toggles = atoi(argv[7]);
	if (argc > 8) scroll = atoi(argv[8]);
	FW = BL + BW + 4; FH = BT + BH + 2;
	fb = malloc(FW * FH); memset(fb, 0xFF, FW * FH);

	f = fopen(argv[1], "rb"); fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
	buf = malloc(n + 1); if (fread(buf, 1, n, f) != (size_t)n) return 2; fclose(f);

	v.be.fill = be_fill; v.be.pix = be_pix; v.be.cursor = be_cursor; v.be.text = 0;
	vd_init(&v);
	v.cursor_on = cursor;
	v.scroll = scroll;
	v.flash_enable = 1;
	vd_set_geometry(&v, BL, BT, BW, BH, 8, 8);
	vd_clear(&v);
	if (v.active) { be_fill(0, BL, BT, BW, BH, 0); vd_redraw_all(&v); }
	/* feed in the same chunking as the emulator test (64 byte writes) */
	for (i = 0; i < n; i += 64)
		vd_write(&v, buf + i, (n - i) < 64 ? n - i : 64);

	while (toggles-- > 0) vd_flash_toggle(&v);
	hdr[0] = FW >> 8; hdr[1] = FW & 255; hdr[2] = FH >> 8; hdr[3] = FH & 255;
	fwrite(hdr, 1, 4, stdout); fwrite(fb, 1, FW * FH, stdout);
	return 0;
}
