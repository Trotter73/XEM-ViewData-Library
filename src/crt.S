| crt.S - xemviewdata.library entry code
|
| AmigaOS calls library functions with arguments in registers and the library
| base in A6.  Each stub below pushes the register arguments on the stack in C
| order and calls the matching C function (which preserves D2-D7/A2-A6 per the
| normal GCC m68k ABI - exactly what an Amiga library must preserve).
|
| MIT syntax (default for gas m68k).

	.section .text.start,"ax"
	.globl	_start_guard
_start_guard:				| a library file must not be run: moveq #-1,d0 ; rts
	moveq	#-1,%d0
	rts

	.text

	.macro	STUB_A0 name,fn
	.globl	\name
\name:
	movel	%a0,%sp@-
	jsr	\fn
	addql	#4,%sp
	rts
	.endm

	.macro	STUB_A0_D0 name,fn
	.globl	\name
\name:
	movel	%d0,%sp@-
	movel	%a0,%sp@-
	jsr	\fn
	addql	#8,%sp
	rts
	.endm

	.macro	STUB_A0_A1 name,fn
	.globl	\name
\name:
	movel	%a1,%sp@-
	movel	%a0,%sp@-
	jsr	\fn
	addql	#8,%sp
	rts
	.endm

	.macro	STUB_A0_A1_D0 name,fn
	.globl	\name
\name:
	movel	%d0,%sp@-
	movel	%a1,%sp@-
	movel	%a0,%sp@-
	jsr	\fn
	lea	%sp@(12),%sp
	rts
	.endm

| ---- XEM vectors (-30 ... -0x84) ----
	STUB_A0		xs_Setup,           c_Setup
	STUB_A0		xs_OpenConsole,     c_OpenConsole
	STUB_A0		xs_CloseConsole,    c_CloseConsole
	STUB_A0		xs_Cleanup,         c_Cleanup
	STUB_A0_A1_D0	xs_Write,           c_Write
	STUB_A0_D0	xs_Signal,          c_Signal
	STUB_A0_A1_D0	xs_HostMon,         c_HostMon

	.globl	xs_UserMon			| a0 io, a1 retstr, d0 maxlen, a2 imsg
xs_UserMon:
	movel	%a2,%sp@-
	movel	%d0,%sp@-
	movel	%a1,%sp@-
	movel	%a0,%sp@-
	jsr	c_UserMon
	lea	%sp@(16),%sp
	rts

	STUB_A0		xs_Options,         c_Options
	STUB_A0		xs_ClearConsole,    c_ClearConsole
	STUB_A0		xs_ResetConsole,    c_ResetConsole
	STUB_A0		xs_ResetTextStyles, c_ResetTextStyles
	STUB_A0		xs_ResetCharset,    c_ResetCharset
	STUB_A0_D0	xs_GetFreeMacroKeys,c_GetFreeMacroKeys
	STUB_A0_A1	xs_MacroKeyFilter,  c_MacroKeyFilter
	STUB_A0_D0	xs_Info,            c_Info
	STUB_A0_A1_D0	xs_Preferences,     c_Preferences
	STUB_A0_A1	xs_NewSize,         c_NewSize

| ---- standard library vectors: A6 = library base ----
	.globl	xs_LibOpen			| d0 = version
xs_LibOpen:
	movel	%d0,%sp@-
	movel	%a6,%sp@-
	jsr	c_LibOpen
	addql	#8,%sp
	rts

	.globl	xs_LibClose
xs_LibClose:
	movel	%a6,%sp@-
	jsr	c_LibClose
	addql	#4,%sp
	rts

	.globl	xs_LibExpunge
xs_LibExpunge:
	movel	%a6,%sp@-
	jsr	c_LibExpunge
	addql	#4,%sp
	rts

	.globl	xs_LibNull			| reserved vector: return 0
xs_LibNull:
	moveq	#0,%d0
	rts

| ---- InitResident entry (RTF_AUTOINIT): d0 = library base, a0 = seglist, a6 = SysBase
	.globl	xs_LibInit
xs_LibInit:
	movel	%a6,%sp@-
	movel	%a0,%sp@-
	movel	%d0,%sp@-
	jsr	c_LibInit
	lea	%sp@(12),%sp
	rts
