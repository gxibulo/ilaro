#include "bazo/utf16/utf16.h"

/*
 * Decode one character from len > 0 bytes at s and set *used to the
 * number of bytes it takes. An invalid part gives U+FFFD and uses the
 * bytes before the first wrong byte, or one byte if the first is wrong.
 */
static uint32_t decode(const unsigned char *s, size_t len, size_t *used)
{
	unsigned char lo = 0x80;
	unsigned char hi = 0xBF;
	uint32_t cp;
	size_t need;
	size_t i;

	if (s[0] < 0x80) {
		*used = 1;
		return s[0];
	}

	if (s[0] >= 0xC2 && s[0] <= 0xDF) {
		need = 1;
		cp = s[0] & 0x1F;
	} else if (s[0] >= 0xE0 && s[0] <= 0xEF) {
		/* E0 80-9F would be overlong. ED A0-BF are surrogates,
		 * which WTF-8 allows. */
		need = 2;
		cp = s[0] & 0x0F;
		if (s[0] == 0xE0)
			lo = 0xA0;
	} else if (s[0] >= 0xF0 && s[0] <= 0xF4) {
		/* F0 80-8F would be overlong, F4 90-BF above U+10FFFF. */
		need = 3;
		cp = s[0] & 0x07;
		if (s[0] == 0xF0)
			lo = 0x90;
		if (s[0] == 0xF4)
			hi = 0x8F;
	} else {
		*used = 1;
		return 0xFFFD;
	}

	for (i = 1; i <= need; i++) {
		if (i == len || s[i] < lo || s[i] > hi) {
			*used = i;
			return 0xFFFD;
		}
		cp = (cp << 6) | (s[i] & 0x3F);
		lo = 0x80;
		hi = 0xBF;
	}

	*used = need + 1;
	return cp;
}

size_t bazo_utf16_from_utf8(uint16_t *dst, size_t n, const char *src,
			    size_t len)
{
	const unsigned char *s = (const unsigned char *)src;
	size_t out = 0;
	size_t used;
	size_t i = 0;
	size_t k;
	uint32_t cp;

	/* out only grows, so after the first miss nothing is written. */
	while (i < len) {
		cp = decode(s + i, len - i, &used);
		i += used;
		k = cp < 0x10000 ? 1 : 2;
		if (out + k <= n && k == 1) {
			dst[out] = (uint16_t)cp;
		} else if (out + k <= n) {
			cp -= 0x10000;
			dst[out] = (uint16_t)(0xD800 + (cp >> 10));
			dst[out + 1] = (uint16_t)(0xDC00 + (cp & 0x3FF));
		}
		out += k;
	}

	return out;
}

/* Write cp as k bytes of UTF-8 to d. */
static void encode(unsigned char *d, uint32_t cp, size_t k)
{
	switch (k) {
	case 1:
		d[0] = (unsigned char)cp;
		break;
	case 2:
		d[0] = (unsigned char)(0xC0 | (cp >> 6));
		d[1] = (unsigned char)(0x80 | (cp & 0x3F));
		break;
	case 3:
		d[0] = (unsigned char)(0xE0 | (cp >> 12));
		d[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
		d[2] = (unsigned char)(0x80 | (cp & 0x3F));
		break;
	default:
		d[0] = (unsigned char)(0xF0 | (cp >> 18));
		d[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
		d[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
		d[3] = (unsigned char)(0x80 | (cp & 0x3F));
		break;
	}
}

size_t bazo_utf16_to_utf8(char *dst, size_t n, const uint16_t *src,
			  size_t len)
{
	unsigned char *d = (unsigned char *)dst;
	size_t out = 0;
	size_t i = 0;
	size_t k;
	uint32_t cp;

	/* out only grows, so after the first miss nothing is written. */
	while (i < len) {
		cp = src[i++];
		if (cp >= 0xD800 && cp <= 0xDBFF && i < len &&
		    src[i] >= 0xDC00 && src[i] <= 0xDFFF)
			cp = 0x10000 + ((cp - 0xD800) << 10) +
			     (src[i++] - 0xDC00);
		if (cp < 0x80)
			k = 1;
		else if (cp < 0x800)
			k = 2;
		else if (cp < 0x10000)
			k = 3;
		else
			k = 4;
		if (out + k <= n)
			encode(d + out, cp, k);
		out += k;
	}

	return out;
}
