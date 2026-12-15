/*
 * xem_defs.h - XEM (External EMulator) interface structures.
 *
 * Field order and meaning are those of the public Xem 2.0 header
 * (libraries/xem.h) so a library built against this header is binary
 * compatible with the host terminal programs.  The register-argument
 * annotations of that header are replaced by explicit call helpers.
 */
#ifndef XEM_DEFS_H
#define XEM_DEFS_H
#include "amiga.h"

struct xem_option {
	UBYTE *xemo_description;
	ULONG  xemo_type;
	UBYTE *xemo_value;
	ULONG  xemo_length;
};
#define XEMO_BOOLEAN 1L
#define XEMO_LONG    2L
#define XEMO_STRING  3L
#define XEMO_HEADER  4L
#define XEMO_COMMAND 5L
#define XEMO_COMMPAR 6L

struct XEmulatorMacroKey {
	struct MinNode xmk_Node;
	UWORD xmk_Qualifier;
	UBYTE xmk_Type;
	UBYTE xmk_Code;
	APTR  xmk_UserData;
};
#define XMKQ_NONE      0
#define XMKQ_SHIFT     1
#define XMKQ_ALTERNATE 2
#define XMKQ_CONTROL   3
#define XMKT_IGNORE 1
#define XMKT_RAWKEY 2
#define XMKT_COOKED 3

struct XEM_IO {
	struct Window   *xem_window;
	struct TextFont *xem_font;
	APTR   xem_console;          /* private */
	ULONG  xem_obsolete1;
	ULONG *xem_signal;
	UWORD  xem_screendepth;
	UWORD  xem_pad;

	LONG (*xem_sread)(void);     /* a0 buffer, d0 size, d1 timeout */
	LONG (*xem_swrite)(void);    /* a0 buffer, d0 size             */
	LONG (*xem_sflush)(void);
	LONG (*xem_sbreak)(void);
	LONG (*xem_squery)(void);
	void (*xem_sstart)(void);
	LONG (*xem_sstop)(void);
	void (*xem_tbeep)(void);     /* d0 ntimes, d1 delay            */
	LONG (*xem_tgets)(void);     /* a0 prompt, a1 buffer, d0 len   */
	ULONG (*xem_toptions)(void); /* d0 n, a0 option array          */
	LONG (*xem_process_macrokeys)(void); /* a0 key                 */
};

#define XEM_LIBRARY_VERSION 4

#define XEMI_CURSOR_POSITION    1
#define XEMI_CONSOLE_DIMENSIONS 2
#define XEMI_CREATE_POSITION(ypos, xpos)       (((ULONG)(ypos) << 16) + ((xpos) & 0xffff))
#define XEMI_CREATE_DIMENSIONS(columns, lines) (((ULONG)(columns) << 16) + ((lines) & 0xffff))

#define XEM_PREFS_RESET 0
#define XEM_PREFS_LOAD  1
#define XEM_PREFS_SAVE  2

struct XEmulatorHostData {
	UBYTE *Source;
	UBYTE *Destination;
	BOOL   InESC;
	BOOL   InCSI;
};

/* ---- calling the host's call-back functions (register based) ---- */
static inline ULONG xem_call_toptions(struct XEM_IO *io, LONG n, struct xem_option **opt)
{
	register ULONG d0 __asm__("d0") = (ULONG)n;
	register void *a0 __asm__("a0") = opt;
	register void *a2 __asm__("a2") = (void *)io->xem_toptions;
	__asm__ volatile ("jsr %2@" : "+r"(d0), "+r"(a0) : "r"(a2) : "d1", "a1", "cc", "memory");
	return d0;
}
static inline void xem_call_beep(struct XEM_IO *io, ULONG n, ULONG delay)
{
	register ULONG d0 __asm__("d0") = n;
	register ULONG d1 __asm__("d1") = delay;
	register void *a2 __asm__("a2") = (void *)io->xem_tbeep;
	__asm__ volatile ("jsr %2@" : "+r"(d0), "+r"(d1) : "r"(a2) : "a0", "a1", "cc", "memory");
}
static inline void xem_call_macrokey(struct XEM_IO *io, struct XEmulatorMacroKey *key)
{
	register void *a0 __asm__("a0") = key;
	register void *a2 __asm__("a2") = (void *)io->xem_process_macrokeys;
	__asm__ volatile ("jsr %1@" : "+r"(a0) : "r"(a2) : "d0", "d1", "a1", "cc", "memory");
}

#endif
