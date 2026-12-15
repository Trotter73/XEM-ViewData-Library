/*
 * vd_core.h - platform independent Viewdata / Prestel (teletext style)
 *             screen model and renderer.
 *
 * Written from scratch from the public Viewdata/Prestel/teletext character
 * set and control code conventions.  No code from any existing emulator.
 *
 * The core knows nothing about AmigaOS: all drawing goes through the small
 * vd_backend table, so the same code is unit-tested on a host machine.
 */
#ifndef VD_CORE_H
#define VD_CORE_H

#define VD_COLS 40
#define VD_ROWS 24

/* colour indices 0..7: black red green yellow blue magenta cyan white
 * (bit0 = red, bit1 = green, bit2 = blue, as on every teletext set)    */

struct vd_backend {
	void *ctx;

	/* fill a rectangle with colour 0..7 (backend maps colour -> pen) */
	void (*fill)(void *ctx, int x, int y, int w, int h, int colour);

	/* OPTIONAL fast path: draw one unscaled cell of text with the native
	 * font (fg on bg).  Return 1 if drawn, 0 to make the core draw the
	 * glyph itself from font pixels.                                    */
	int  (*text)(void *ctx, int x, int y, int chr, int fg, int bg);

	/* font pixel lookup: is pixel (x,y) of glyph chr set?  The glyph box
	 * is vd->gw x vd->gh pixels.                                         */
	int  (*pix)(void *ctx, int chr, int x, int y);

	/* unused since 4.8: the cursor is drawn with fill() (white) and removed by
	 * repainting the cell; kept so existing backends still compile */
	void (*cursor)(void *ctx, int x, int y, int w, int h);
};

struct vd {
	unsigned char scr[VD_ROWS][VD_COLS]; /* 0x00-0x1F = attribute, 0x20-0x7F = char */
	unsigned char dhcnt[VD_ROWS];        /* number of "double height" codes per row  */

	int row, col;                        /* cursor, 0 based                          */
	int cursor_on;                       /* host-controlled (0x11 / 0x14)            */
	int cursor_drawn;
	int reveal;                          /* show concealed text                      */
	int scroll;                          /* 1: scroll up at the bottom row (BBS style), 0: wrap to the top (Prestel) */
	int bell;                            /* BEL count since last vd_take_bell()      */

	/* geometry in pixels (absolute window coordinates) */
	int ox, oy;                          /* top-left of the 40x24 grid               */
	int cw, ch;                          /* cell size                                */
	int gw, gh;                          /* font glyph size                          */
	int active;                          /* 0 if the area is too small to draw       */

	/* lookup tables built by vd_set_geometry (cw, ch are capped at 255) */
	unsigned char xmap[256];             /* dest column -> glyph column              */
	unsigned char ymap[3][256];          /* [0 plain,1 dh top,2 dh bottom][dest row] -> glyph row */
	int ys[2][4];                        /* mosaic row boundaries [plain,dh][0..3]   */

	int flash_enable;                    /* 1 = flash attribute is honoured          */
	int flash_hidden;                    /* 1 = flashing cells currently drawn blank */

	unsigned long dirty;                 /* bit r = row r needs redraw               */

	int esc;                             /* inside ESC sequence                      */
	int us;                              /* 0 / 1 = expect row / 2 = expect column   */
	int usrow;

	struct vd_backend be;
};

void vd_init(struct vd *v);
void vd_clear(struct vd *v);            /* clear page + home, marks all dirty */
void vd_set_geometry(struct vd *v, int left, int top, int width, int height,
                     int glyph_w, int glyph_h);
void vd_write(struct vd *v, const unsigned char *buf, long len);
void vd_flush(struct vd *v);            /* repaint dirty rows + cursor        */
void vd_redraw_all(struct vd *v);       /* repaint whole area                 */
int  vd_flash_toggle(struct vd *v);     /* flip flash phase, repaint flashing rows; returns new phase */
void vd_flash_enable(struct vd *v, int on); /* on/off; repaints if the visible state changes */
void vd_cursor_hide(struct vd *v);
void vd_cursor_show(struct vd *v);
int  vd_take_bell(struct vd *v);

/* ---- cell resolution (exposed for the host tests) ---- */
struct vd_cell {
	unsigned char kind;    /* 0 blank, 1 alpha, 2 mosaic */
	unsigned char chr;     /* alpha char (already mapped to the font) */
	unsigned char bits;    /* mosaic: bit0 TL 1 TR 2 ML 3 MR 4 BL 5 BR */
	unsigned char fg, bg;
	unsigned char sep;     /* separated mosaic */
	unsigned char dh;      /* double height active for this cell */
	unsigned char conceal;
	unsigned char flash;
};
void vd_resolve_row(const unsigned char *row, struct vd_cell out[VD_COLS]);

#endif
