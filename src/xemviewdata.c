/*
 * xemviewdata.c - Viewdata / Prestel emulator for the XEM interface
 *                 (xemviewdata.library)
 *
 * Clean-room implementation; the page model/renderer is in vd_core.c.
 * This file contains the XEM entry points, the AmigaOS drawing backend,
 * keyboard translation, options/preferences and the library skeleton.
 *
 * Build: see Makefile (m68k-linux-gnu-gcc, freestanding) - no NDK required.
 */
#include "xem_defs.h"
#include "vd_core.h"
#include "testpage.h"

#define VERSION   4
#define REVISION  11
#define LIBNAME   "xemviewdata.library"
#define VERSTR    "4.11 (15.11.2026)"

extern unsigned long strlen(const char *);

struct Library *SysBase;
struct Library *DOSBase;
struct Library *GfxBase;
struct Library *KeymapBase;

/* ------------------------------------------------------------------ */
/* console                                                            */
/* ------------------------------------------------------------------ */
struct Con {
	volatile LONG quit, tdone, tstarted;   /* flash process handshake (keep first: offsets 0,4,8) */
	struct XEM_IO   *io;
	struct RastPort *rp;
	struct TextFont *font;
	void            *macrokeys;      /* struct List * from XEmulatorMacroKeyFilter */
	int  bl, bt, bw, bh;             /* drawing box (window inner area) */
	int  ready;
	int  pens[8];                    /* colour 0..7 -> pen number */
	int  curpen;                     /* pen currently set as APen, -1 unknown */
	ULONG sem[12];                   /* struct SignalSemaphore: guards vd + RastPort use */
	APTR proc;                       /* flash helper process (NULL = none) */
	int  stuck;                      /* helper did not exit in time: never free this Con */
	struct vd vd;
};

/* 0x0RGB of a pen on the window's screen, or -1 if it cannot be read.
 * struct Screen: ViewPort at +44, its ColorMap pointer at +4 (= +48).    */
static LONG screen_rgb4(struct Con *con, int pen)
{
	APTR scr, cm;

	if (!con->io || !con->io->xem_window) return -1;
	scr = con->io->xem_window->WScreen;
	if (!scr) return -1;
	cm = *(APTR *)((UBYTE *)scr + 48);
	if (!cm) return -1;
	return GetRGB4(cm, (ULONG)pen);
}

/* Viewdata colours are black, red, green, yellow, blue, magenta, cyan, white.
 * Screen palettes are rarely in that order (Workbench's pen 7 is salmon, not
 * white), so pick, for each colour, the pen whose RGB is nearest to it.  If
 * the palette cannot be read, fall back to pens 0..7 / black+one colour.   */
static void default_pens(struct Con *con)
{
	int i, p, depth = con->io ? con->io->xem_screendepth : 3, n;

	for (i = 0; i < 8; i++)
		con->pens[i] = (depth >= 3) ? i : (i ? 1 : 0);

	if (depth < 1 || screen_rgb4(con, 0) < 0) return;
	n = depth >= 8 ? 256 : (1 << depth);

	for (i = 0; i < 8; i++) {
		int tr = (i & 1) ? 15 : 0, tg = (i & 2) ? 15 : 0, tb = (i & 4) ? 15 : 0;
		int best = -1, bestd = 0x7FFFFFFF;

		for (p = 0; p < n; p++) {
			LONG c = screen_rgb4(con, p);
			int dr, dg, db, d;

			if (c < 0) continue;
			dr = ((c >> 8) & 15) - tr; dg = ((c >> 4) & 15) - tg; db = (c & 15) - tb;
			d = dr * dr + dg * dg + db * db;
			if (d < bestd) { bestd = d; best = p; }
		}
		if (best >= 0) con->pens[i] = best;
	}
}

static void setpen(struct Con *con, int pen)
{
	if (con->curpen != pen) {
		SetAPen(con->rp, pen);
		con->curpen = pen;
	}
}

/* ---- vd_backend ---- */
static void be_fill(void *ctx, int x, int y, int w, int h, int colour)
{
	struct Con *con = ctx;
	int x1 = x + w - 1, y1 = y + h - 1;

	if (x < con->bl) x = con->bl;
	if (y < con->bt) y = con->bt;
	if (x1 >= con->bl + con->bw) x1 = con->bl + con->bw - 1;
	if (y1 >= con->bt + con->bh) y1 = con->bt + con->bh - 1;
	if (x1 < x || y1 < y) return;

	setpen(con, con->pens[colour & 7]);
	RectFill(con->rp, x, y, x1, y1);
}

static int be_text(void *ctx, int x, int y, int chr, int fg, int bg)
{
	struct Con *con = ctx;
	char c = (char)chr;

	SetAPen(con->rp, con->pens[fg & 7]);
	SetBPen(con->rp, con->pens[bg & 7]);
	con->curpen = con->pens[fg & 7];
	Move(con->rp, x, y + con->font->tf_Baseline);
	Text(con->rp, &c, 1);
	return 1;
}

static int be_pix(void *ctx, int chr, int x, int y)
{
	struct Con *con = ctx;
	struct TextFont *f = con->font;
	int idx, off, width;
	ULONG loc;
	UBYTE *data;

	if (y < 0 || y >= f->tf_YSize || x < 0) return 0;
	if (chr < f->tf_LoChar || chr > f->tf_HiChar)
		idx = f->tf_HiChar - f->tf_LoChar + 1;      /* default glyph */
	else
		idx = chr - f->tf_LoChar;

	loc   = ((ULONG *)f->tf_CharLoc)[idx];
	off   = (int)(loc >> 16);
	width = (int)(loc & 0xFFFF);
	if (x >= width) return 0;

	off += x;
	data = (UBYTE *)f->tf_CharData;
	return (data[y * f->tf_Modulo + (off >> 3)] >> (7 - (off & 7))) & 1;
}

static void be_cursor(void *ctx, int x, int y, int w, int h)
{
	struct Con *con = ctx;
	int x1 = x + w - 1, y1 = y + h - 1;

	if (x1 < x || y1 < y) return;
	SetDrMd(con->rp, COMPLEMENT);
	RectFill(con->rp, x, y, x1, y1);
	SetDrMd(con->rp, JAM2);
}

/* ---- geometry ---- */
static void con_geometry(struct Con *con, const struct IBox *frame)
{
	struct Window *w = con->io->xem_window;

	if (frame) {
		con->bl = frame->Left;  con->bt = frame->Top;
		con->bw = frame->Width; con->bh = frame->Height;
	} else {
		con->bl = w->BorderLeft;
		con->bt = w->BorderTop;
		con->bw = w->Width  - w->BorderLeft - w->BorderRight;
		con->bh = w->Height - w->BorderTop  - w->BorderBottom;
	}
	vd_set_geometry(&con->vd, con->bl, con->bt, con->bw, con->bh,
	                con->font->tf_XSize, con->font->tf_YSize);
}

static void con_paint_all(struct Con *con)
{
	if (con->vd.active) {
		be_fill(con, con->bl, con->bt, con->bw, con->bh, 0);  /* margins */
		vd_redraw_all(&con->vd);
	}
}

static void con_gfx_defaults(struct Con *con)
{
	SetDrMd(con->rp, JAM2);
	SetFont(con->rp, con->font);
	con->curpen = -1;
}

/* ------------------------------------------------------------------ */
/* small helpers                                                      */
/* ------------------------------------------------------------------ */
static int is_on(const UBYTE *s)
{
	int a = s[0] | 32, b = s[1] | 32;
	return a == 'y' || (a == 'o' && b == 'n') || s[0] == '1';
}

static int parse_pens(const UBYTE *s, int *pens)
{
	int n = 0, v, any;
	int tmp[8];

	while (n < 8) {
		while (*s == ' ' || *s == ',') s++;
		if (!*s) break;
		v = 0; any = 0;
		while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; any = 1; }
		if (!any) return 0;
		tmp[n++] = v > 255 ? 255 : v;
	}
	if (n != 8) return 0;
	for (n = 0; n < 8; n++) pens[n] = tmp[n];
	return 1;
}

static int fmt_pens(const int *pens, UBYTE *out)
{
	int i, p = 0;
	for (i = 0; i < 8; i++) {
		int v = pens[i];
		if (i) out[p++] = ',';
		if (v >= 100) out[p++] = '0' + v / 100;
		if (v >= 10)  out[p++] = '0' + (v / 10) % 10;
		out[p++] = '0' + v % 10;
	}
	out[p] = 0;
	return p;
}

static void scopy(UBYTE *d, const char *s)
{
	while ((*d++ = *s++) != 0) ;
}

/* ------------------------------------------------------------------ */
/* XEM entry points (C side of the stubs in crt.S)                    */
/* ------------------------------------------------------------------ */
/* ---- locking: the flash helper process and the host task both draw ---- */
static void lock(struct Con *con)   { ObtainSemaphore(con->sem); }
static void unlock(struct Con *con) { ReleaseSemaphore(con->sem); }

/* ---- flash: a small helper process owns a timer.device request and toggles the
 * flash phase.  It does not depend on the host (some hosts, e.g. DCTelnet, never
 * call XEmulatorSignal).  Hosts only ever see it through the semaphore. ---- */
#define FLASH_ON_MS   750
#define FLASH_OFF_MS  250
#define TR_ADDREQUEST 9
#define NP_Entry      0x800003EBUL      /* TAG_USER + 1000 + 3  */
#define NP_StackSize  0x800003F3UL      /* TAG_USER + 1000 + 11 */
#define NP_Name       0x800003F4UL      /* TAG_USER + 1000 + 12 */
#define SIGBREAKF_CTRL_C 0x1000UL

static struct Con *g_flash_con;         /* handed to the new process */

static void tm_arm(APTR req, int ms)
{
	UBYTE *r = req;
	*(UWORD *)(r + 28) = TR_ADDREQUEST;          /* io_Command */
	r[30] = 0;                                   /* io_Flags   */
	*(ULONG *)(r + 32) = (ULONG)(ms / 1000);     /* tv_secs    */
	*(ULONG *)(r + 36) = (ULONG)(ms % 1000) * 1000UL;
	SendIO(req);
}

void flash_proc(void)
{
	struct Con *con = g_flash_con;
	APTR port = NULL, req = NULL;
	ULONG tsig = 0, got;
	int pending = 0, opened = 0;

	con->tstarted = 1;
	port = CreateMsgPort();
	if (port) req = CreateIORequest(port, 40);
	if (req && OpenDevice("timer.device", 0, req, 0) == 0) {
		opened = 1;
		tsig = 1UL << ((UBYTE *)port)[15];       /* mp_SigBit */
		tm_arm(req, FLASH_ON_MS);
		pending = 1;
	}

	while (!con->quit) {
		got = Wait(tsig | SIGBREAKF_CTRL_C);
		if (con->quit) break;
		if (opened && (got & tsig) && GetMsg(port)) {
			int hidden = 0;
			pending = 0;
			lock(con);
			if (con->ready && !con->quit) hidden = vd_flash_toggle(&con->vd);
			unlock(con);
			tm_arm(req, hidden ? FLASH_OFF_MS : FLASH_ON_MS);
			pending = 1;
		}
	}

	if (opened) {
		if (pending) { AbortIO(req); WaitIO(req); }
		CloseDevice(req);
	}
	if (req) DeleteIORequest(req);
	if (port) DeleteMsgPort(port);
	con->tdone = 1;                              /* last access to con */
}

static void flash_start(struct Con *con)
{
	ULONG tags[8];

	if (con->proc || con->stuck || !con->vd.flash_enable) return;
	con->quit = con->tdone = con->tstarted = 0;
	g_flash_con = con;
	tags[0] = NP_Entry;     tags[1] = (ULONG)flash_proc;
	tags[2] = NP_Name;      tags[3] = (ULONG)"xemviewdata flash";
	tags[4] = NP_StackSize; tags[5] = 8192;
	tags[6] = 0;            tags[7] = 0;
	con->proc = CreateNewProc(tags);
}

/* Must not be called with the semaphore held: the helper may be waiting for it. */
static void flash_stop(struct Con *con)
{
	int i;

	if (!con->proc) return;
	con->quit = 1;
	Signal(con->proc, SIGBREAKF_CTRL_C);
	for (i = 0; i < 250 && !con->tdone; i++) Delay(2);
	if (con->tdone) {
		Delay(1);                                /* let it run off the end of our code */
		con->proc = NULL;
	} else {
		con->stuck = 1;                          /* never free Con: the helper may still use it */
	}
}

/* apply a new flash setting (option dialog / prefs); call without the semaphore */
static void flash_apply(struct Con *con, int on)
{
	lock(con);
	vd_flash_enable(&con->vd, on);
	unlock(con);
	if (on) { if (con->ready) flash_start(con); }
	else flash_stop(con);
}

ULONG c_Setup(struct XEM_IO *io)
{
	struct Con *con;

	io->xem_console = NULL;
	con = AllocMem(sizeof(struct Con), MEMF_PUBLIC | MEMF_CLEAR);
	if (!con) return 0;

	con->io = io;
	con->rp = io->xem_window->RPort;
	con->font = io->xem_font;
	default_pens(con);
	vd_init(&con->vd);
	con->vd.be.ctx = con;
	con->vd.be.fill = be_fill;
	con->vd.be.text = be_text;
	con->vd.be.pix = be_pix;
	con->vd.be.cursor = be_cursor;
	con->vd.active = 0;
	con->curpen = -1;
	InitSemaphore(con->sem);
	vd_flash_enable(&con->vd, 1);
	io->xem_console = con;
	if (io->xem_signal) *io->xem_signal = 0;
	return con->font != NULL;
}

ULONG c_Cleanup(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	if (con) {
		flash_stop(con);
		if (io->xem_signal) *io->xem_signal = 0;
		if (!con->stuck) FreeMem(con, sizeof(struct Con));   /* a stuck helper keeps using it */
		io->xem_console = NULL;
	}
	return 0;
}

ULONG c_OpenConsole(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	if (!con) return 0;

	lock(con);
	con->rp = io->xem_window->RPort;      /* the window may have changed */
	con->font = io->xem_font;
	if (!con->font) { unlock(con); return 0; }

	con_gfx_defaults(con);
	con_geometry(con, NULL);
	con->ready = 1;
	vd_clear(&con->vd);
	con_paint_all(con);
	unlock(con);
	flash_start(con);
	return 1;
}

ULONG c_CloseConsole(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	if (con) {
		flash_stop(con);
		lock(con);
		con->vd.flash_hidden = 0;
		con->ready = 0; con->vd.active = 0; con->vd.cursor_drawn = 0;
		unlock(con);
	}
	return 0;
}

ULONG c_NewSize(struct XEM_IO *io, struct IBox *frame)
{
	struct Con *con = io->xem_console;
	if (con && con->ready) {
		lock(con);
		vd_cursor_hide(&con->vd);
		con_geometry(con, frame);
		con_paint_all(con);
		unlock(con);
	}
	return 0;
}

ULONG c_Write(struct XEM_IO *io, UBYTE *buf, LONG len)
{
	struct Con *con = io->xem_console;
	int bell;

	if (!con) return 0;
	if (len == -1) len = (LONG)strlen((const char *)buf);
	lock(con);
	vd_write(&con->vd, buf, len);
	bell = vd_take_bell(&con->vd);
	unlock(con);
	if (bell && io->xem_tbeep)
		xem_call_beep(io, 1, 0);
	return 0;
}

/* nothing to do: flash is driven by its own process, not by host signals */
ULONG c_Signal(struct XEM_IO *io, ULONG sig)
{
	(void)io; (void)sig;
	return 1;
}

/* remove ESC <char> pairs from the host stream shown to capture/ZModem triggers */
ULONG c_HostMon(struct XEM_IO *io, struct XEmulatorHostData *hd, ULONG actual)
{
	if (hd->Destination != NULL && actual != 0) {
		UBYTE *rd = hd->Source, *wr = hd->Destination;
		ULONG n;

		for (n = 0; n < actual; n++) {
			UBYTE c = *rd++;
			if (hd->InESC) { hd->InESC = FALSE; if (c != 0x1B) continue; }
			if (c == 0x1B) { hd->InESC = TRUE; continue; }
			*wr++ = c;
		}
		actual = (ULONG)(wr - hd->Destination);
	}
	return actual;
}

static int macro_key(struct Con *con, struct IntuiMessage *imsg, UBYTE chr)
{
	struct MinNode *n;
	UWORD q = imsg->Qualifier, qual;

	if (!con->macrokeys || !con->io->xem_process_macrokeys) return 0;

	if (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) qual = XMKQ_SHIFT;
	else if (q & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) qual = XMKQ_ALTERNATE;
	else if (q & IEQUALIFIER_CONTROL) qual = XMKQ_CONTROL;
	else qual = XMKQ_NONE;

	for (n = *(struct MinNode **)con->macrokeys; n && n->mln_Succ; n = n->mln_Succ) {
		struct XEmulatorMacroKey *k = (struct XEmulatorMacroKey *)n;
		int match = 0;
		if (k->xmk_Qualifier != qual) continue;
		if (k->xmk_Type == XMKT_RAWKEY && k->xmk_Code == imsg->Code) match = 1;
		if (k->xmk_Type == XMKT_COOKED && k->xmk_Code == chr) match = 1;
		if (match) { xem_call_macrokey(con->io, k); return 1; }
	}
	return 0;
}

ULONG c_UserMon(struct XEM_IO *io, UBYTE *retstr, ULONG maxlen, struct IntuiMessage *imsg)
{
	struct Con *con = io->xem_console;
	struct InputEvent ie;
	LONG len;

	if (!con || (imsg->Code & IECODE_UP_PREFIX)) return 0;

	if (imsg->Code == 0x5F) {                       /* HELP: toggle reveal */
		lock(con);
		con->vd.reveal = !con->vd.reveal;
		if (con->ready) { vd_cursor_hide(&con->vd); con_paint_all(con); }
		unlock(con);
		return 0;
	}

	*retstr = 0;
	ie.ie_NextEvent = NULL;
	ie.ie_Class = IECLASS_RAWKEY;
	ie.ie_SubClass = 0;
	ie.ie_Code = imsg->Code;
	ie.ie_Qualifier = imsg->Qualifier;
	ie.ie_EventAddress = imsg->IAddress ? *((APTR *)imsg->IAddress) : NULL;
	ie.ie_Seconds = ie.ie_Micros = 0;

	len = MapRawKey(&ie, (char *)retstr, (LONG)maxlen);
	if (len <= 0) return 0;
	retstr[len] = 0;

	if (macro_key(con, imsg, retstr[0])) return 0;

	if (retstr[0] == 0x9B) {                        /* cursor keys -> viewdata cursor codes */
		UBYTE c = (len > 1) ? retstr[1] : 0;
		switch (c) {
		case 'A': retstr[0] = 0x0B; break;      /* up    */
		case 'B': retstr[0] = 0x0A; break;      /* down  */
		case 'C': retstr[0] = 0x09; break;      /* right */
		case 'D': retstr[0] = 0x08; break;      /* left  */
		default:  return 0;
		}
		retstr[1] = 0;
		return 1;
	}
	return (ULONG)len;
}

ULONG c_Options(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	struct xem_option o[7], *op[7];
	UBYTE revbuf[8], curbuf[8], penbuf[40], flbuf[8], scbuf[8], tpbuf[8];
	ULONG changed;
	int i;

	if (!con) return 0;
	for (i = 0; i < 7; i++) op[i] = &o[i];

	o[0].xemo_description = (UBYTE *)"Viewdata options:";
	o[0].xemo_type = XEMO_HEADER; o[0].xemo_value = NULL; o[0].xemo_length = 0;

	scopy(revbuf, con->vd.reveal ? "on" : "off");
	o[1].xemo_description = (UBYTE *)"Reveal....:";
	o[1].xemo_type = XEMO_BOOLEAN; o[1].xemo_value = revbuf; o[1].xemo_length = 4;

	scopy(curbuf, con->vd.cursor_on ? "on" : "off");
	o[2].xemo_description = (UBYTE *)"Cursor....:";
	o[2].xemo_type = XEMO_BOOLEAN; o[2].xemo_value = curbuf; o[2].xemo_length = 4;

	fmt_pens(con->pens, penbuf);
	o[3].xemo_description = (UBYTE *)"Pens(0-7).:";
	o[3].xemo_type = XEMO_STRING; o[3].xemo_value = penbuf; o[3].xemo_length = sizeof penbuf;

	scopy(flbuf, con->vd.flash_enable ? "on" : "off");
	o[4].xemo_description = (UBYTE *)"Flash:";
	o[4].xemo_type = XEMO_BOOLEAN; o[4].xemo_value = flbuf; o[4].xemo_length = 4;

	scopy(scbuf, con->vd.scroll ? "on" : "off");
	o[5].xemo_description = (UBYTE *)"Scroll:";
	o[5].xemo_type = XEMO_BOOLEAN; o[5].xemo_value = scbuf; o[5].xemo_length = 4;

	scopy(tpbuf, "off");
	o[6].xemo_description = (UBYTE *)"Show test page:";
	o[6].xemo_type = XEMO_BOOLEAN; o[6].xemo_value = tpbuf; o[6].xemo_length = 4;

	changed = xem_call_toptions(io, 7, op);

	lock(con);
	if (changed & (1 << 1)) con->vd.reveal = is_on(revbuf);
	if (changed & (1 << 2)) con->vd.cursor_on = is_on(curbuf);
	if (changed & (1 << 3)) parse_pens(penbuf, con->pens);
	if (changed && con->ready) { vd_cursor_hide(&con->vd); con_paint_all(con); }
	if (changed & (1 << 5)) con->vd.scroll = is_on(scbuf);
	if ((changed & (1 << 6)) && is_on(tpbuf))
		vd_write(&con->vd, testpage, (long)sizeof testpage);
	unlock(con);
	if (changed & (1 << 4)) flash_apply(con, is_on(flbuf));
	return 1;
}

ULONG c_ClearConsole(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	if (con) {
		lock(con);
		vd_cursor_hide(&con->vd);
		vd_clear(&con->vd);
		if (con->ready) con_paint_all(con);
		unlock(con);
	}
	return 1;
}

ULONG c_ResetConsole(struct XEM_IO *io)
{
	struct Con *con = io->xem_console;
	if (con) {
		lock(con);
		con->vd.cursor_on = 1;
		con->vd.reveal = 0;
		vd_cursor_hide(&con->vd);
		vd_clear(&con->vd);
		if (con->ready) con_paint_all(con);
		unlock(con);
	}
	return 1;
}

ULONG c_ResetTextStyles(struct XEM_IO *io) { (void)io; return 0; }
ULONG c_ResetCharset(struct XEM_IO *io)    { (void)io; return 0; }

ULONG c_GetFreeMacroKeys(struct XEM_IO *io, ULONG qualifier)
{
	(void)io; (void)qualifier;
	return 512 + 256 + 128 + 64 + 32 + 16 + 8 + 4 + 2 + 1;
}

ULONG c_MacroKeyFilter(struct XEM_IO *io, void *keys)
{
	struct Con *con = io->xem_console;
	if (con && io->xem_process_macrokeys) { con->macrokeys = keys; return 1; }
	return 0;
}

ULONG c_Info(struct XEM_IO *io, ULONG type)
{
	struct Con *con = io->xem_console;
	LONG result = -1;

	if (con) {
		if (type == XEMI_CURSOR_POSITION)
			result = (LONG)XEMI_CREATE_POSITION(con->vd.row + 1, con->vd.col + 1);
		else if (type == XEMI_CONSOLE_DIMENSIONS)
			result = (LONG)XEMI_CREATE_DIMENSIONS(VD_COLS, VD_ROWS);
	}
	return (ULONG)result;
}

/* ---- preferences: one text line, e.g.  REVEAL=NO CURSOR=YES PENS=0,1,2,3,4,5,6,7 ---- */
static int prefs_parse(struct Con *con, UBYTE *s)     /* returns FLASH= request or -1 */
{
	int flash = -1;
	while (*s) {
		UBYTE *key, *val;
		while (*s && *s <= ' ') s++;
		if (!*s) break;
		key = s;
		while (*s && *s > ' ' && *s != '=') s++;
		val = (UBYTE *)"";
		if (*s == '=') { *s++ = 0; val = s; while (*s && *s > ' ') s++; }
		if (*s) *s++ = 0;

		if ((key[0] | 32) == 'r' && (key[1] | 32) == 'e')       /* REVEAL */
			con->vd.reveal = is_on(val);
		else if ((key[0] | 32) == 'c')                           /* CURSOR */
			con->vd.cursor_on = is_on(val);
		else if ((key[0] | 32) == 'p')                           /* PENS   */
			parse_pens(val, con->pens);
		else if ((key[0] | 32) == 'f')                           /* FLASH  */
			flash = is_on(val);
		else if ((key[0] | 32) == 's' && (key[1] | 32) == 'c')   /* SCROLL */
			con->vd.scroll = is_on(val);
		/* anything else (HSCROLL, VSCROLL, NEWLINE of other viewdata XEMs, and the
		 * TELETEXT= / DEBUG= keys of earlier versions) is ignored */
	}
	return flash;
}

ULONG c_Preferences(struct XEM_IO *io, char *filename, ULONG mode)
{
	struct Con *con = io->xem_console;
	LONG fh;
	ULONG ok = 0;
	int flashreq = -1;

	if (!con) return 0;

	switch (mode) {
	case XEM_PREFS_RESET:
		lock(con);
		con->vd.reveal = 0; con->vd.cursor_on = 1; con->vd.scroll = 0;
		default_pens(con);
		unlock(con);
		flashreq = 1;
		ok = 1;
		break;

	case XEM_PREFS_LOAD:
		if ((fh = DosOpen(filename, MODE_OLDFILE)) != 0) {
			UBYTE buf[160];
			LONG n = DosRead(fh, buf, sizeof buf - 1);
			DosClose(fh);
			if (n > 0) {
				buf[n] = 0;
				lock(con);
				flashreq = prefs_parse(con, buf);
				unlock(con);
				ok = 1;
			}
		}
		break;

	case XEM_PREFS_SAVE:
		if ((fh = DosOpen(filename, MODE_NEWFILE)) != 0) {
			UBYTE buf[140];
			int p = 0;
			scopy(buf, con->vd.reveal ? "REVEAL=YES CURSOR=" : "REVEAL=NO CURSOR=");
			p = (int)strlen((char *)buf);
			scopy(buf + p, con->vd.cursor_on ? "YES PENS=" : "NO PENS=");
			p = (int)strlen((char *)buf);
			p += fmt_pens(con->pens, buf + p);
			scopy(buf + p, con->vd.flash_enable ? " FLASH=YES" : " FLASH=NO");
			p = (int)strlen((char *)buf);
			scopy(buf + p, con->vd.scroll ? " SCROLL=YES\n" : " SCROLL=NO\n");
			p = (int)strlen((char *)buf);
			DosWrite(fh, buf, p);
			DosClose(fh);
			ok = 1;
		}
		break;
	}
	if (flashreq >= 0) flash_apply(con, flashreq);
	return ok;
}

/* ------------------------------------------------------------------ */
/* library skeleton                                                   */
/* ------------------------------------------------------------------ */
struct XLib {
	struct Library lib;
	ULONG seglist;
	UWORD pad;
};

extern void xs_LibOpen(void), xs_LibClose(void), xs_LibExpunge(void), xs_LibNull(void);
extern void xs_Setup(void), xs_OpenConsole(void), xs_CloseConsole(void), xs_Cleanup(void);
extern void xs_Write(void), xs_Signal(void), xs_HostMon(void), xs_UserMon(void);
extern void xs_Options(void), xs_ClearConsole(void), xs_ResetConsole(void);
extern void xs_ResetTextStyles(void), xs_ResetCharset(void), xs_GetFreeMacroKeys(void);
extern void xs_MacroKeyFilter(void), xs_Info(void), xs_Preferences(void), xs_NewSize(void);
extern void xs_LibInit(void);

static const char libname[]  = LIBNAME;
static const char idstring[] = "$VER: " LIBNAME " " VERSTR "\r\n";
/* idstring+0 = "$VER:" so the AmigaDOS 'Version' command finds it in the file */

/* vector order is fixed by the XEM specification: first the 4 standard library
 * vectors, then -0x1E Setup ... -0x7E Preferences, then NewSize at -0x84 */
static const void *const functable[] = {
	xs_LibOpen, xs_LibClose, xs_LibExpunge, xs_LibNull,
	xs_Setup,            /* -0x1E */
	xs_OpenConsole,      /* -0x24 */
	xs_CloseConsole,     /* -0x2A */
	xs_Cleanup,          /* -0x30 */
	xs_Write,            /* -0x36 */
	xs_Signal,           /* -0x3C */
	xs_HostMon,          /* -0x42 */
	xs_UserMon,          /* -0x48 */
	xs_Options,          /* -0x4E */
	xs_ClearConsole,     /* -0x54 */
	xs_ResetConsole,     /* -0x5A */
	xs_ResetTextStyles,  /* -0x60 */
	xs_ResetCharset,     /* -0x66 */
	xs_GetFreeMacroKeys, /* -0x6C */
	xs_MacroKeyFilter,   /* -0x72 */
	xs_Info,             /* -0x78 */
	xs_Preferences,      /* -0x7E */
	xs_NewSize,          /* -0x84 */
	(const void *)-1L
};

static const struct {
	ULONG size;
	const void *const *funcs;
	APTR  datatab;
	void (*init)(void);
} inittab = { sizeof(struct XLib), functable, NULL, xs_LibInit };

extern const struct Resident romtag;
__attribute__((section(".text.rt"), used))
const struct Resident romtag = {
	RTC_MATCHWORD,
	(struct Resident *)&romtag,
	(APTR)(&romtag + 1),
	RTF_AUTOINIT,
	VERSION,
	NT_LIBRARY,
	0,
	(char *)libname,
	(char *)idstring,
	(APTR)&inittab
};

static void close_bases(void)
{
	if (KeymapBase) { CloseLibrary(KeymapBase); KeymapBase = NULL; }
	if (GfxBase)    { CloseLibrary(GfxBase);    GfxBase    = NULL; }
	if (DOSBase)    { CloseLibrary(DOSBase);    DOSBase    = NULL; }
}

ULONG c_LibInit(ULONG base, ULONG seglist, ULONG sysbase)
{
	struct XLib *lb = (struct XLib *)base;

	SysBase = (struct Library *)sysbase;

	lb->lib.lib_Node.ln_Type = NT_LIBRARY;
	lb->lib.lib_Node.ln_Name = (char *)libname;
	lb->lib.lib_Flags    = LIBF_SUMUSED | LIBF_CHANGED;
	lb->lib.lib_Version  = VERSION;
	lb->lib.lib_Revision = REVISION;
	lb->lib.lib_IdString = (APTR)idstring + 6;   /* skip "$VER: " */
	lb->seglist = seglist;

	DOSBase    = OpenLibrary("dos.library", 36);
	GfxBase    = OpenLibrary("graphics.library", 36);
	KeymapBase = OpenLibrary("keymap.library", 36);
	if (!DOSBase || !GfxBase || !KeymapBase) {
		close_bases();
		FreeMem((UBYTE *)lb - lb->lib.lib_NegSize,
		        (ULONG)lb->lib.lib_NegSize + lb->lib.lib_PosSize);
		return 0;
	}
	return base;
}

ULONG c_LibOpen(ULONG base, ULONG version)
{
	struct XLib *lb = (struct XLib *)base;
	(void)version;
	lb->lib.lib_OpenCnt++;
	lb->lib.lib_Flags &= ~LIBF_DELEXP;
	return base;
}

ULONG c_LibExpunge(ULONG base)
{
	struct XLib *lb = (struct XLib *)base;
	ULONG seg;

	if (lb->lib.lib_OpenCnt != 0) {
		lb->lib.lib_Flags |= LIBF_DELEXP;
		return 0;
	}
	seg = lb->seglist;
	Remove(lb);
	close_bases();
	FreeMem((UBYTE *)lb - lb->lib.lib_NegSize,
	        (ULONG)lb->lib.lib_NegSize + lb->lib.lib_PosSize);
	return seg;
}

ULONG c_LibClose(ULONG base)
{
	struct XLib *lb = (struct XLib *)base;
	if (lb->lib.lib_OpenCnt) lb->lib.lib_OpenCnt--;
	if (lb->lib.lib_OpenCnt == 0 && (lb->lib.lib_Flags & LIBF_DELEXP))
		return c_LibExpunge(base);
	return 0;
}
