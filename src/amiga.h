/*
 * amiga.h - minimal AmigaOS definitions + library call wrappers, written for
 * a freestanding m68k-linux-gnu-gcc build (no NDK needed).
 *
 * Structure layouts / offsets are those of AmigaOS 2.0+ (V36+) and were
 * cross-checked against the Xem 2.0 headers and the function vector tables
 * (exec/dos/graphics .fd files).  Only what the emulator uses is defined.
 */
#ifndef AMIGA_H
#define AMIGA_H

typedef signed char    BYTE;
typedef unsigned char  UBYTE;
typedef short          WORD;
typedef unsigned short UWORD;
typedef long           LONG;
typedef unsigned long  ULONG;
typedef short          BOOL;
typedef void          *APTR;
typedef char          *STRPTR;
#define TRUE  1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

/* ---- exec ---- */
struct Node {
	struct Node *ln_Succ, *ln_Pred;
	UBYTE ln_Type;
	BYTE  ln_Pri;
	char *ln_Name;
};
struct Library {
	struct Node lib_Node;
	UBYTE  lib_Flags;
	UBYTE  lib_pad;
	UWORD  lib_NegSize;
	UWORD  lib_PosSize;
	UWORD  lib_Version;
	UWORD  lib_Revision;
	APTR   lib_IdString;
	ULONG  lib_Sum;
	UWORD  lib_OpenCnt;
};
#define NT_LIBRARY   9
#define LIBF_SUMUSED 2
#define LIBF_CHANGED 4
#define LIBF_DELEXP  8
#define MEMF_PUBLIC  1UL
#define MEMF_CLEAR   0x10000UL

struct MinNode { struct MinNode *mln_Succ, *mln_Pred; };

struct Resident {
	UWORD rt_MatchWord;
	struct Resident *rt_MatchTag;
	APTR  rt_EndSkip;
	UBYTE rt_Flags;
	UBYTE rt_Version;
	UBYTE rt_Type;
	BYTE  rt_Pri;
	char *rt_Name;
	char *rt_IdString;
	APTR  rt_Init;
};
#define RTC_MATCHWORD 0x4AFC
#define RTF_AUTOINIT  0x80

/* ---- intuition / graphics (only used fields) ---- */
struct Window {                      /* offsets checked: Width@8 RPort@50 Border@54 */
	APTR  NextWindow;
	WORD  LeftEdge, TopEdge;
	WORD  Width, Height;
	WORD  MouseY, MouseX;
	WORD  MinWidth, MinHeight;
	UWORD MaxWidth, MaxHeight;
	ULONG Flags;
	APTR  MenuStrip;
	UBYTE *Title;
	APTR  FirstRequest, DMRequest;
	WORD  ReqCount;
	APTR  WScreen;
	struct RastPort *RPort;
	BYTE  BorderLeft, BorderTop, BorderRight, BorderBottom;
};

struct TextFont {                    /* offsets checked: YSize@20 XSize@24 CharData@34 */
	UBYTE tf_Message[20];
	UWORD tf_YSize;
	UBYTE tf_Style;
	UBYTE tf_Flags;
	UWORD tf_XSize;
	UWORD tf_Baseline;
	UWORD tf_BoldSmear;
	UWORD tf_Accessors;
	UBYTE tf_LoChar;
	UBYTE tf_HiChar;
	APTR  tf_CharData;
	UWORD tf_Modulo;
	APTR  tf_CharLoc;
	APTR  tf_CharSpace;
	APTR  tf_CharKern;
};

struct IntuiMessage {
	UBYTE ExecMessage[20];
	ULONG Class;
	UWORD Code;
	UWORD Qualifier;
	APTR  IAddress;
};

struct InputEvent {
	APTR  ie_NextEvent;
	UBYTE ie_Class;
	UBYTE ie_SubClass;
	UWORD ie_Code;
	UWORD ie_Qualifier;
	APTR  ie_EventAddress;           /* ie_position.ie_addr */
	ULONG ie_Seconds, ie_Micros;
};
#define IECLASS_RAWKEY   1
#define IECODE_UP_PREFIX 0x80
#define IEQUALIFIER_LSHIFT  0x0001
#define IEQUALIFIER_RSHIFT  0x0002
#define IEQUALIFIER_CONTROL 0x0008
#define IEQUALIFIER_LALT    0x0010
#define IEQUALIFIER_RALT    0x0020

struct IBox { WORD Left, Top, Width, Height; };

#define JAM2       1
#define COMPLEMENT 2
#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006

/* ---- library bases (set in the library init code) ---- */
extern struct Library *SysBase;
extern struct Library *DOSBase;
extern struct Library *GfxBase;
extern struct Library *KeymapBase;

/* ---- call wrappers: jsr -LVO(a6) with Amiga register conventions ---- */
#define A6CALL(lvo) "jsr %%a6@(-" #lvo ")"

static inline APTR OpenLibrary(const char *name, ULONG ver)
{
	register APTR a6 __asm__("a6") = SysBase;
	register const char *a1 __asm__("a1") = name;
	register ULONG d0 __asm__("d0") = ver;
	__asm__ volatile (A6CALL(552) : "+r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
	return (APTR)d0;
}
static inline void CloseLibrary(APTR lib)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = lib;
	__asm__ volatile (A6CALL(414) : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}
static inline APTR AllocMem(ULONG size, ULONG flags)
{
	register APTR a6 __asm__("a6") = SysBase;
	register ULONG d0 __asm__("d0") = size;
	register ULONG d1 __asm__("d1") = flags;
	__asm__ volatile (A6CALL(198) : "+r"(d0), "+r"(d1) : "r"(a6) : "a0", "a1", "cc", "memory");
	return (APTR)d0;
}
static inline void FreeMem(APTR mem, ULONG size)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = mem;
	register ULONG d0 __asm__("d0") = size;
	__asm__ volatile (A6CALL(210) : "+r"(a1), "+r"(d0) : "r"(a6) : "d1", "a0", "cc", "memory");
}
static inline void Remove(APTR node)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = node;
	__asm__ volatile (A6CALL(252) : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}

/* ---- exec: message ports / timer I/O (V36+) ---- */
static inline APTR CreateMsgPort(void)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR d0 __asm__("d0");
	__asm__ volatile (A6CALL(666) : "=r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
	return d0;
}
static inline void DeleteMsgPort(APTR port)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = port;
	__asm__ volatile (A6CALL(672) : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static inline APTR CreateIORequest(APTR port, ULONG size)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = port;
	register ULONG d0 __asm__("d0") = size;
	__asm__ volatile (A6CALL(654) : "+r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
	return (APTR)d0;
}
static inline void DeleteIORequest(APTR req)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = req;
	__asm__ volatile (A6CALL(660) : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static inline LONG OpenDevice(const char *name, ULONG unit, APTR req, ULONG flags)
{
	register APTR a6 __asm__("a6") = SysBase;
	register const char *a0 __asm__("a0") = name;
	register ULONG d0 __asm__("d0") = unit;
	register APTR a1 __asm__("a1") = req;
	register ULONG d1 __asm__("d1") = flags;
	__asm__ volatile (A6CALL(444) : "+r"(d0), "+r"(a0), "+r"(a1), "+r"(d1) : "r"(a6) : "cc", "memory");
	return (LONG)d0;
}
static inline void CloseDevice(APTR req)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = req;
	__asm__ volatile (A6CALL(450) : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}
static inline void SendIO(APTR req)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = req;
	__asm__ volatile (A6CALL(462) : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}
static inline LONG WaitIO(APTR req)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = req;
	register LONG d0 __asm__("d0");
	__asm__ volatile (A6CALL(474) : "=r"(d0), "+r"(a1) : "r"(a6) : "d1", "a0", "cc", "memory");
	return d0;
}
static inline void AbortIO(APTR req)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = req;
	__asm__ volatile (A6CALL(480) : "+r"(a1) : "r"(a6) : "d0", "d1", "a0", "cc", "memory");
}
static inline APTR GetMsg(APTR port)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = port;
	register APTR d0 __asm__("d0");
	__asm__ volatile (A6CALL(372) : "=r"(d0), "+r"(a0) : "r"(a6) : "d1", "a1", "cc", "memory");
	return d0;
}

static inline ULONG Wait(ULONG mask)
{
	register APTR a6 __asm__("a6") = SysBase;
	register ULONG d0 __asm__("d0") = mask;
	__asm__ volatile (A6CALL(318) : "+r"(d0) : "r"(a6) : "d1", "a0", "a1", "cc", "memory");
	return d0;
}
static inline void Signal(APTR task, ULONG mask)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a1 __asm__("a1") = task;
	register ULONG d0 __asm__("d0") = mask;
	__asm__ volatile (A6CALL(324) : "+r"(a1), "+r"(d0) : "r"(a6) : "d1", "a0", "cc", "memory");
}
static inline void InitSemaphore(void *sem)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = sem;
	__asm__ volatile (A6CALL(558) : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static inline void ObtainSemaphore(void *sem)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = sem;
	__asm__ volatile (A6CALL(564) : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static inline void ReleaseSemaphore(void *sem)
{
	register APTR a6 __asm__("a6") = SysBase;
	register APTR a0 __asm__("a0") = sem;
	__asm__ volatile (A6CALL(570) : "+r"(a0) : "r"(a6) : "d0", "d1", "a1", "cc", "memory");
}
static inline APTR CreateNewProc(const ULONG *tags)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register const ULONG *d1 __asm__("d1") = tags;
	register APTR d0 __asm__("d0");
	__asm__ volatile (A6CALL(498) : "=r"(d0), "+r"(d1) : "r"(a6) : "a0", "a1", "cc", "memory");
	return d0;
}
static inline void Delay(ULONG ticks)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register ULONG d1 __asm__("d1") = ticks;
	__asm__ volatile (A6CALL(198) : "+r"(d1) : "r"(a6) : "d0", "a0", "a1", "cc", "memory");
}

static inline LONG DosOpen(const char *name, LONG mode)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register const char *d1 __asm__("d1") = name;
	register LONG d2 __asm__("d2") = mode;
	register LONG d0 __asm__("d0");
	__asm__ volatile (A6CALL(30) : "=r"(d0), "+r"(d1), "+r"(d2) : "r"(a6) : "a0", "a1", "cc", "memory");
	return d0;
}
static inline void DosClose(LONG fh)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register LONG d1 __asm__("d1") = fh;
	__asm__ volatile (A6CALL(36) : "+r"(d1) : "r"(a6) : "d0", "a0", "a1", "cc", "memory");
}
static inline LONG DosRead(LONG fh, void *buf, LONG len)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register LONG d1 __asm__("d1") = fh;
	register void *d2 __asm__("d2") = buf;
	register LONG d3 __asm__("d3") = len;
	register LONG d0 __asm__("d0");
	__asm__ volatile (A6CALL(42) : "=r"(d0), "+r"(d1), "+r"(d2), "+r"(d3) : "r"(a6) : "a0", "a1", "cc", "memory");
	return d0;
}
static inline LONG DosWrite(LONG fh, const void *buf, LONG len)
{
	register APTR a6 __asm__("a6") = DOSBase;
	register LONG d1 __asm__("d1") = fh;
	register const void *d2 __asm__("d2") = buf;
	register LONG d3 __asm__("d3") = len;
	register LONG d0 __asm__("d0");
	__asm__ volatile (A6CALL(48) : "=r"(d0), "+r"(d1), "+r"(d2), "+r"(d3) : "r"(a6) : "a0", "a1", "cc", "memory");
	return d0;
}

/* graphics */
static inline void Move(struct RastPort *rp, LONG x, LONG y)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register LONG d0 __asm__("d0") = x;
	register LONG d1 __asm__("d1") = y;
	__asm__ volatile (A6CALL(240) : "+r"(a1), "+r"(d0), "+r"(d1) : "r"(a6) : "a0", "cc", "memory");
}
static inline void Text(struct RastPort *rp, const char *s, LONG n)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register const char *a0 __asm__("a0") = s;
	register LONG d0 __asm__("d0") = n;
	__asm__ volatile (A6CALL(60) : "+r"(a1), "+r"(a0), "+r"(d0) : "r"(a6) : "d1", "cc", "memory");
}
static inline void SetAPen(struct RastPort *rp, ULONG pen)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register ULONG d0 __asm__("d0") = pen;
	__asm__ volatile (A6CALL(342) : "+r"(a1), "+r"(d0) : "r"(a6) : "d1", "a0", "cc", "memory");
}
static inline void SetBPen(struct RastPort *rp, ULONG pen)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register ULONG d0 __asm__("d0") = pen;
	__asm__ volatile (A6CALL(348) : "+r"(a1), "+r"(d0) : "r"(a6) : "d1", "a0", "cc", "memory");
}
/* graphics.library GetRGB4(colormap a0, entry d0) -> 0x0RGB, or -1 if out of range */
static inline LONG GetRGB4(APTR cm, ULONG entry)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register APTR a0 __asm__("a0") = cm;
	register LONG d0 __asm__("d0") = (LONG)entry;
	__asm__ volatile (A6CALL(582) : "+r"(a0), "+r"(d0) : "r"(a6) : "d1", "a1", "cc", "memory");
	return d0;
}
static inline void SetDrMd(struct RastPort *rp, ULONG mode)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register ULONG d0 __asm__("d0") = mode;
	__asm__ volatile (A6CALL(354) : "+r"(a1), "+r"(d0) : "r"(a6) : "d1", "a0", "cc", "memory");
}
static inline void SetFont(struct RastPort *rp, struct TextFont *f)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register struct TextFont *a0 __asm__("a0") = f;
	__asm__ volatile (A6CALL(66) : "+r"(a1), "+r"(a0) : "r"(a6) : "d0", "d1", "cc", "memory");
}
static inline void RectFill(struct RastPort *rp, LONG x0, LONG y0, LONG x1, LONG y1)
{
	register APTR a6 __asm__("a6") = GfxBase;
	register struct RastPort *a1 __asm__("a1") = rp;
	register LONG d0 __asm__("d0") = x0;
	register LONG d1 __asm__("d1") = y0;
	register LONG d2 __asm__("d2") = x1;
	register LONG d3 __asm__("d3") = y1;
	__asm__ volatile (A6CALL(306) : "+r"(a1), "+r"(d0), "+r"(d1), "+r"(d2), "+r"(d3) : "r"(a6) : "a0", "cc", "memory");
}

/* keymap.library: MapRawKey(event a0, buffer a1, length d1, keymap a2) */
static inline LONG MapRawKey(struct InputEvent *ev, char *buf, LONG len)
{
	register APTR a6 __asm__("a6") = KeymapBase;
	register struct InputEvent *a0 __asm__("a0") = ev;
	register char *a1 __asm__("a1") = buf;
	register LONG d1 __asm__("d1") = len;
	register APTR a2 __asm__("a2") = NULL;
	register LONG d0 __asm__("d0");
	__asm__ volatile (A6CALL(42) : "=r"(d0), "+r"(a0), "+r"(a1), "+r"(d1), "+r"(a2) : "r"(a6) : "cc", "memory");
	return d0;
}

#endif
