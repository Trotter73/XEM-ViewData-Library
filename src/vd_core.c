/*
 * vd_core.c - Viewdata / Prestel screen model and renderer
 *
 * Model: a 40x24 page of bytes.  Bytes 0x20-0x7F are characters, bytes
 * 0x00-0x1F are "serial attributes" (colour, graphics, height, hold ...)
 * that occupy a cell and take effect while the row is displayed, exactly
 * like a real viewdata set.  Rows are therefore re-resolved left to right
 * whenever they are drawn.
 *
 * Attribute codes (as stored, i.e. received as ESC + 0x40+code):
 *   01-07 alpha red..white          11-17 graphics red..white
 *   08 flash      09 steady         0A end box     0B start box
 *   0C normal ht  0D double ht      18 conceal
 *   19 contiguous 1A separated      1C black bg    1D new bg
 *   1E hold gfx   1F release gfx
 * "Set-at" codes (09 0A 0C 19 1A 1C 1D 1E) act on their own cell, the
 * rest ("set-after") from the next cell.
 */
#include "vd_core.h"

#define SPACE 0x20

/* ------------------------------------------------------------------ */
/* character mapping: teletext (UK) -> Amiga Latin-1 font             */
/* ------------------------------------------------------------------ */
static unsigned char map_alpha(unsigned char c)
{
	switch (c) {
	case 0x23: return 0xA3;   /* pound sign        */
	case 0x5B: return '<';    /* left arrow        */
	case 0x5C: return 0xBD;   /* 1/2               */
	case 0x5D: return '>';    /* right arrow       */
	case 0x5E: return '^';    /* up arrow          */
	case 0x5F: return '#';    /* hash              */
	case 0x60: return '-';    /* long dash         */
	case 0x7B: return 0xBC;   /* 1/4               */
	case 0x7C: return '|';    /* double bar        */
	case 0x7D: return 0xBE;   /* 3/4               */
	case 0x7E: return 0xF7;   /* division sign     */
	}
	return c;
}

/* ------------------------------------------------------------------ */
/* row resolution                                                     */
/* ------------------------------------------------------------------ */
void vd_resolve_row(const unsigned char *row, struct vd_cell out[VD_COLS])
{
	int fg = 7, bg = 0, gfx = 0, sep = 0, hold = 0;
	int held = SPACE, heldsep = 0;
	int dh = 0, flash = 0, conceal = 0;
	int c;

	for (c = 0; c < VD_COLS; c++) {
		unsigned char v = row[c];
		struct vd_cell *k = &out[c];

		if (v >= 0x20) {
			k->fg = fg; k->bg = bg; k->dh = dh;
			k->flash = flash; k->conceal = conceal;
			k->sep = 0; k->bits = 0; k->chr = SPACE;

			if (gfx && (v & 0x60) != 0x40) {
				k->kind = 2;
				k->bits = (v & 0x1F) | ((v & 0x40) ? 0x20 : 0);
				k->sep = sep;
				held = v; heldsep = sep;
			} else if (v == 0x7F) {          /* alpha mode: solid block */
				k->kind = 2; k->bits = 0x3F; k->sep = 0;
			} else if (v == SPACE) {
				k->kind = 0;
			} else {
				k->kind = 1; k->chr = map_alpha(v);
			}
		} else {
			/* set-at attributes */
			switch (v) {
			case 0x09: flash = 0; break;
			case 0x0C: dh = 0;    break;
			case 0x19: sep = 0;   break;
			case 0x1A: sep = 1;   break;
			case 0x1C: bg = 0;    break;
			case 0x1D: bg = fg;   break;
			case 0x1E: hold = 1;  break;
			}
			k->fg = fg; k->bg = bg; k->dh = dh;
			k->flash = flash; k->conceal = conceal;
			k->sep = 0; k->bits = 0; k->chr = SPACE; k->kind = 0;
			if (hold && gfx && held != SPACE) {
				k->kind = 2;
				k->bits = (held & 0x1F) | ((held & 0x40) ? 0x20 : 0);
				k->sep = heldsep;
			}
			/* set-after attributes */
			/* a text or graphics colour code also ends conceal (teletext/BBC/MythTV behaviour) */
			if (v >= 0x01 && v <= 0x07)      { gfx = 0; fg = v;        conceal = 0; }
			else if (v >= 0x11 && v <= 0x17) { gfx = 1; fg = v - 0x10; conceal = 0; }
			else switch (v) {
			case 0x08: flash = 1;   break;
			case 0x0D: dh = 1;      break;
			case 0x18: conceal = 1; break;
			case 0x1F: hold = 0;    break;
			}
		}
	}
}

/* ------------------------------------------------------------------ */
/* drawing                                                            */
/* ------------------------------------------------------------------ */
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }

/* dhp: 0 = normal, 1 = top half of a double height cell, 2 = bottom half */
static void draw_mosaic(struct vd *v, int x, int y, int bits, int sep,
                        int fg, int dhp)
{
	int cw = v->cw, ch = v->ch;
	int voff = (dhp == 2) ? ch : 0;
	int xs[3];
	const int *ys = v->ys[dhp ? 1 : 0];
	int gapx = sep ? 1 : 0;
	int gapy = sep ? (dhp ? 2 : 1) : 0;
	int r, k;

	xs[0] = 0; xs[1] = cw / 2; xs[2] = cw;

	for (r = 0; r < 3; r++) {
		for (k = 0; k < 2; k++) {
			int bit = 1 << (r * 2 + k);
			int x0, x1, y0, y1, a, b;

			if (!(bits & bit)) continue;
			x0 = xs[k]; x1 = xs[k + 1] - gapx;
			if (x1 <= x0) x1 = xs[k + 1];
			y0 = ys[r]; y1 = ys[r + 1] - gapy;
			if (y1 <= y0) y1 = ys[r + 1];

			a = imax(y0, voff);
			b = imin(y1, voff + ch);
			if (b > a && x1 > x0)
				v->be.fill(v->be.ctx, x + x0, y + a - voff,
				           x1 - x0, b - a, fg);
		}
	}
}

static void glyph_run(struct vd *v, int x, int y, int chr, int fg,
                      int sy, int dy0, int dy1)
{
	int cw = v->cw;
	const unsigned char *xm = v->xmap;
	int dx = 0;

	while (dx < cw) {
		if (v->be.pix(v->be.ctx, chr, xm[dx], sy)) {
			int a = dx;
			do {
				dx++;
				if (dx >= cw) break;
			} while (v->be.pix(v->be.ctx, chr, xm[dx], sy));
			v->be.fill(v->be.ctx, x + a, y + dy0, dx - a, dy1 - dy0, fg);
		} else {
			dx++;
		}
	}
}

static void draw_alpha(struct vd *v, int x, int y, int chr, int fg, int dhp)
{
	int ch = v->ch;
	const unsigned char *ym = v->ymap[dhp];
	int dy, start = 0, prev = -1;

	for (dy = 0; dy < ch; dy++) {
		int sy = ym[dy];
		if (sy != prev) {
			if (prev >= 0)
				glyph_run(v, x, y, chr, fg, prev, start, dy);
			prev = sy; start = dy;
		}
	}
	if (prev >= 0)
		glyph_run(v, x, y, chr, fg, prev, start, ch);
}

/* mode: 0 plain row, 1 upper row of a double height pair, 2 lower row */
static void draw_cell(struct vd *v, int c, int r, const struct vd_cell *k, int mode)
{
	int x = v->ox + c * v->cw;
	int y = v->oy + r * v->ch;
	int dhp = 0;
	int kind = k->kind;

	if (mode == 1 && k->dh) dhp = 1;
	if (mode == 2) {
		if (k->dh) dhp = 2; else kind = 0;   /* single height cell: empty below */
	}
	if (k->conceal && !v->reveal) kind = 0;
	if (k->flash && v->flash_hidden) kind = 0;

	if (kind == 1 && dhp == 0 && v->be.text &&
	    v->cw == v->gw && v->ch == v->gh) {
		if (v->be.text(v->be.ctx, x, y, k->chr, k->fg, k->bg))
			return;
	}

	v->be.fill(v->be.ctx, x, y, v->cw, v->ch, k->bg);

	if (kind == 2)
		draw_mosaic(v, x, y, k->bits, k->sep, k->fg, dhp);
	else if (kind == 1)
		draw_alpha(v, x, y, k->chr, k->fg, dhp);
}

/* is row r the lower half of a double height pair? */
static int row_is_lower(const struct vd *v, int r)
{
	int lower = 0, i;
	for (i = 1; i <= r; i++)
		lower = (v->dhcnt[i - 1] > 0 && !lower);
	return lower;
}

static void draw_row(struct vd *v, int r)
{
	struct vd_cell cells[VD_COLS];
	int lower = row_is_lower(v, r), c, mode;

	if (lower) {
		vd_resolve_row(v->scr[r - 1], cells);
		mode = 2;
	} else {
		vd_resolve_row(v->scr[r], cells);
		mode = v->dhcnt[r] > 0 ? 1 : 0;
	}
	for (c = 0; c < VD_COLS; c++)
		draw_cell(v, c, r, &cells[c], mode);
}

/* ------------------------------------------------------------------ */
/* public API                                                         */
/* ------------------------------------------------------------------ */
static void mark(struct vd *v, int r)
{
	if (r >= 0 && r < VD_ROWS) v->dirty |= 1UL << r;
}

void vd_init(struct vd *v)
{
	int r, c;
	for (r = 0; r < VD_ROWS; r++) {
		for (c = 0; c < VD_COLS; c++) v->scr[r][c] = SPACE;
		v->dhcnt[r] = 0;
	}
	v->row = v->col = 0;
	v->cursor_on = 1; v->cursor_drawn = 0;
	v->bell = 0; v->esc = 0; v->us = 0; v->usrow = 0;
	v->dirty = 0;
	v->flash_enable = 0; v->flash_hidden = 0;
}

void vd_clear(struct vd *v)
{
	int r, c;
	for (r = 0; r < VD_ROWS; r++) {
		for (c = 0; c < VD_COLS; c++) v->scr[r][c] = SPACE;
		v->dhcnt[r] = 0;
	}
	v->row = v->col = 0;
	v->esc = 0; v->us = 0;
	v->dirty = (1UL << VD_ROWS) - 1;
}

/* precompute the pixel mapping so drawing needs no multiply/divide per pixel */
static void build_tables(struct vd *v)
{
	int i, k;
	for (i = 0; i < v->cw; i++)
		v->xmap[i] = (unsigned char)((i * v->gw) / v->cw);
	for (i = 0; i < v->ch; i++) {
		v->ymap[0][i] = (unsigned char)((i * v->gh) / v->ch);
		v->ymap[1][i] = (unsigned char)((i * v->gh) / (v->ch * 2));
		v->ymap[2][i] = (unsigned char)(((i + v->ch) * v->gh) / (v->ch * 2));
	}
	for (k = 0; k < 4; k++) {
		v->ys[0][k] = (v->ch * k + 1) / 3;
		v->ys[1][k] = (v->ch * 2 * k + 1) / 3;
	}
}

void vd_set_geometry(struct vd *v, int left, int top, int width, int height,
                     int glyph_w, int glyph_h)
{
	int cw = width / VD_COLS, ch = height / VD_ROWS;

	v->gw = glyph_w > 0 ? glyph_w : 8;
	v->gh = glyph_h > 0 ? glyph_h : 8;
	if (cw > 255) cw = 255;
	if (ch > 255) ch = 255;
	if (cw < 1 || ch < 1) {
		v->active = 0; v->cw = v->ch = 1; v->ox = left; v->oy = top;
	} else {
		v->active = 1; v->cw = cw; v->ch = ch;
		v->ox = left + (width - cw * VD_COLS) / 2;
		v->oy = top + (height - ch * VD_ROWS) / 2;
		build_tables(v);
	}
	v->cursor_drawn = 0;
	v->dirty = (1UL << VD_ROWS) - 1;
}

/* repaint one cell from the screen memory (used to remove the cursor block) */
static void redraw_cell(struct vd *v, int r, int c)
{
	struct vd_cell cells[VD_COLS];
	int mode;

	if (r < 0 || r >= VD_ROWS || c < 0 || c >= VD_COLS) return;
	if (row_is_lower(v, r)) {
		vd_resolve_row(v->scr[r - 1], cells);
		mode = 2;
	} else {
		vd_resolve_row(v->scr[r], cells);
		mode = v->dhcnt[r] > 0 ? 1 : 0;
	}
	draw_cell(v, c, r, &cells[c], mode);
}

/* The cursor is a solid white block (as in other viewdata clients), drawn
 * with the ordinary fill call and removed by repainting its cell.  It
 * blinks with the flash phase when flashing is enabled.                  */
void vd_cursor_hide(struct vd *v)
{
	if (v->cursor_drawn && v->active) redraw_cell(v, v->row, v->col);
	v->cursor_drawn = 0;
}

void vd_cursor_show(struct vd *v)
{
	if (v->cursor_on && v->active && !v->cursor_drawn &&
	    !(v->flash_enable && v->flash_hidden)) {
		v->be.fill(v->be.ctx, v->ox + v->col * v->cw, v->oy + v->row * v->ch,
		           v->cw, v->ch, 7);
		v->cursor_drawn = 1;
	}
}

void vd_flush(struct vd *v)
{
	int r;
	if (v->active) {
		for (r = 0; r < VD_ROWS; r++)
			if (v->dirty & (1UL << r)) draw_row(v, r);
	}
	v->dirty = 0;
}

/* repaint every row that shows a flash attribute (cursor kept consistent) */
static void flash_repaint(struct vd *v)
{
	int r, c;
	for (r = 0; r < VD_ROWS; r++) {
		int src = row_is_lower(v, r) ? r - 1 : r;
		for (c = 0; c < VD_COLS; c++)
			if (v->scr[src][c] == 0x08) { mark(v, r); break; }
	}
	if (v->dirty) {
		vd_cursor_hide(v);
		vd_flush(v);
		vd_cursor_show(v);
	}
}

int vd_flash_toggle(struct vd *v)
{
	if (!v->flash_enable) return 0;
	v->flash_hidden = !v->flash_hidden;
	flash_repaint(v);
	if (v->flash_hidden) vd_cursor_hide(v); else vd_cursor_show(v);   /* blink */
	return v->flash_hidden;
}

void vd_flash_enable(struct vd *v, int on)
{
	on = on ? 1 : 0;
	if (v->flash_enable == on) return;
	v->flash_enable = on;
	if (!on && v->flash_hidden) {
		v->flash_hidden = 0;
		flash_repaint(v);
		vd_cursor_show(v);
	}
}

void vd_redraw_all(struct vd *v)
{
	v->dirty = (1UL << VD_ROWS) - 1;
	v->cursor_drawn = 0;
	vd_flush(v);
	vd_cursor_show(v);
}

int vd_take_bell(struct vd *v)
{
	int b = v->bell;
	v->bell = 0;
	return b;
}

/* ---- input stream ---- */
/* scroll the page up one row and blank the bottom row (cursor row unchanged) */
static void scroll_up(struct vd *v)
{
	int r, c;

	for (r = 0; r < VD_ROWS - 1; r++) {
		for (c = 0; c < VD_COLS; c++) v->scr[r][c] = v->scr[r + 1][c];
		v->dhcnt[r] = v->dhcnt[r + 1];
	}
	for (c = 0; c < VD_COLS; c++) v->scr[VD_ROWS - 1][c] = SPACE;
	v->dhcnt[VD_ROWS - 1] = 0;
	v->dirty = (1UL << VD_ROWS) - 1;
}

static void line_down(struct vd *v)
{
	if (v->row < VD_ROWS - 1) v->row++;
	else if (v->scroll) scroll_up(v);
	else v->row = 0;
}

static void advance(struct vd *v)
{
	if (++v->col >= VD_COLS) {
		v->col = 0;
		line_down(v);
	}
}

static void put_cell(struct vd *v, unsigned char val)
{
	unsigned char old = v->scr[v->row][v->col];
	int had = v->dhcnt[v->row] > 0;
	int r = v->row;

	v->scr[r][v->col] = val;
	if (old == 0x0D && v->dhcnt[r]) v->dhcnt[r]--;
	if (val == 0x0D) v->dhcnt[r]++;

	mark(v, r);
	if (had || v->dhcnt[r] > 0) mark(v, r + 1);
	if (old == 0x0D || val == 0x0D) { mark(v, r + 1); mark(v, r + 2); }
	advance(v);
}

static void clear_eol(struct vd *v)
{
	int c, r = v->row;
	for (c = v->col; c < VD_COLS; c++) {
		if (v->scr[r][c] == 0x0D && v->dhcnt[r]) v->dhcnt[r]--;
		v->scr[r][c] = SPACE;
	}
	mark(v, r); mark(v, r + 1); mark(v, r + 2);
}

void vd_write(struct vd *v, const unsigned char *buf, long len)
{
	vd_cursor_hide(v);

	while (len-- > 0) {
		unsigned char b = *buf++;

		if (v->us) {                         /* ESC-less cursor addressing */
			if (v->us == 1) { v->usrow = b; v->us = 2; }
			else {
				int r = (int)(v->usrow & 0x7F) - 0x40;
				int c = (int)(b & 0x7F) - 0x40;
				if (r < 1) r = 1;
				if (r > VD_ROWS) r = VD_ROWS;
				if (c < 1) c = 1;
				if (c > VD_COLS) c = VD_COLS;
				v->row = r - 1; v->col = c - 1; v->us = 0;
			}
			continue;
		}
		if (v->esc) {
			v->esc = 0;
			if (b >= 0x40 && b <= 0x5F) put_cell(v, b - 0x40);
			else if (b == 0x1B) v->esc = 1;
			continue;
		}
		if (b >= 0x80 && b <= 0x9F) { put_cell(v, b - 0x80); continue; }
		if (b >= 0xA0) b &= 0x7F;

		if (b >= 0x20) { put_cell(v, b); continue; }

		switch (b) {
		case 0x07: v->bell++; break;
		case 0x08:
			if (v->col > 0) v->col--;
			else { v->col = VD_COLS - 1; v->row = v->row ? v->row - 1 : VD_ROWS - 1; }
			break;
		case 0x09: advance(v); break;
		case 0x0A: line_down(v); break;
		case 0x0B: v->row = v->row ? v->row - 1 : VD_ROWS - 1; break;
		case 0x0C: vd_clear(v); break;
		case 0x0D: v->col = 0; break;
		case 0x11: v->cursor_on = 1; break;
		case 0x14: v->cursor_on = 0; break;
		case 0x18: clear_eol(v); break;
		case 0x1B: v->esc = 1; break;
		case 0x1E: v->row = v->col = 0; break;
		case 0x1F: v->us = 1; break;
		default: break;
		}
	}

	vd_flush(v);
	vd_cursor_show(v);
}
