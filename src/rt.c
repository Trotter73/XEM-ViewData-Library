/*
 * rt.c - tiny freestanding runtime for 68000 (no libgcc, no libc).
 * Provides the helpers GCC calls for 32-bit multiply/divide on a plain
 * 68000 plus the memcpy/memset/strlen routines it may emit for struct copies.
 */
typedef unsigned long u32;
typedef long          s32;

#define NOOPT __attribute__((optimize("no-tree-loop-distribute-patterns"), noinline))

/* 32x32 -> 32 multiply by shift/add (does NOT use '*') */
NOOPT s32 __mulsi3(s32 a, s32 b)
{
	u32 x = (u32)a, y = (u32)b, r = 0;
	while (y) {
		if (y & 1) r += x;
		x <<= 1;
		y >>= 1;
	}
	return (s32)r;
}

/* unsigned divide/modulo by shift-subtract */
static u32 udivmod(u32 n, u32 d, u32 *rem)
{
	u32 q = 0, r = 0;
	int i;
	if (d == 0) { if (rem) *rem = 0; return 0xFFFFFFFFUL; }
	for (i = 31; i >= 0; i--) {
		r = (r << 1) | ((n >> i) & 1);
		if (r >= d) { r -= d; q |= 1UL << i; }
	}
	if (rem) *rem = r;
	return q;
}

NOOPT u32 __udivsi3(u32 n, u32 d) { return udivmod(n, d, 0); }
NOOPT u32 __umodsi3(u32 n, u32 d) { u32 r; udivmod(n, d, &r); return r; }

NOOPT s32 __divsi3(s32 n, s32 d)
{
	int neg = 0;
	u32 q;
	if (n < 0) { n = -n; neg ^= 1; }
	if (d < 0) { d = -d; neg ^= 1; }
	q = udivmod((u32)n, (u32)d, 0);
	return neg ? -(s32)q : (s32)q;
}

NOOPT s32 __modsi3(s32 n, s32 d)
{
	u32 r;
	int neg = n < 0;
	if (n < 0) n = -n;
	if (d < 0) d = -d;
	udivmod((u32)n, (u32)d, &r);
	return neg ? -(s32)r : (s32)r;
}

NOOPT void *memcpy(void *dst, const void *src, u32 n)
{
	unsigned char *d = dst; const unsigned char *s = src;
	while (n--) *d++ = *s++;
	return dst;
}

NOOPT void *memmove(void *dst, const void *src, u32 n)
{
	unsigned char *d = dst; const unsigned char *s = src;
	if (d < s) { while (n--) *d++ = *s++; }
	else { d += n; s += n; while (n--) *--d = *--s; }
	return dst;
}

NOOPT void *memset(void *dst, int c, u32 n)
{
	unsigned char *d = dst;
	while (n--) *d++ = (unsigned char)c;
	return dst;
}

NOOPT u32 strlen(const char *s)
{
	const char *p = s;
	while (*p) p++;
	return (u32)(p - s);
}
