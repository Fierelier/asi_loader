#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned rd16(const unsigned char *p) { return p[0] | (p[1] << 8); }

static unsigned long rd32(const unsigned char *p) {
	return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
	       ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static void wr16(unsigned char *p, unsigned v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; }

static void wr32(unsigned char *p, unsigned long v) {
	p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}

static unsigned long rva2off(const unsigned char *b, unsigned long len, unsigned long so, unsigned n, unsigned long rva) {
	unsigned i;
	for (i = 0; i < n; ++i) {
		unsigned long r = so + (unsigned long)i * 40;
		if (r + 40 > len) break;
		unsigned long va = rd32(b + r + 12), sz = rd32(b + r + 16);
		if (rva >= va && rva < va + sz) return rva - va + rd32(b + r + 20);
	}
	return 0;
}

static int ord_name(const char *s, unsigned long *n) {
	char *end;
	if (strncmp(s, "ord_", 4) || s[4] < '0' || s[4] > '9') return 0;
	*n = strtoul(s + 4, &end, 10);
	return !*end && *n > 0 && *n <= 0xFFFF;
}

static int fix(unsigned char *b, unsigned long len) {
	if (len < 0x40 || rd16(b) != 0x5A4D) return -1;
	unsigned long pe = rd32(b + 0x3C);
	if (pe + 0x18 > len || rd32(b + pe) != 0x4550) return -1;

	unsigned nsec = rd16(b + pe + 6), opt = rd16(b + pe + 20), magic = rd16(b + pe + 24);
	unsigned long so = pe + 24 + opt;
	unsigned long dd = magic == 0x20B ? pe + 136 : magic == 0x10B ? pe + 120 : 0;
	if (!dd || dd + 8 > len) return -1;

	unsigned long e = rva2off(b, len, so, nsec, rd32(b + dd));
	if (!e || e + 0x28 > len) return -1;

	unsigned long base = rd32(b + e + 0x10), nf = rd32(b + e + 0x14), nn = rd32(b + e + 0x18);
	unsigned long af = rd32(b + e + 0x1C), an = rd32(b + e + 0x20), ao = rd32(b + e + 0x24);
	unsigned long fo = rva2off(b, len, so, nsec, af);
	unsigned long no = rva2off(b, len, so, nsec, an);
	unsigned long oo = rva2off(b, len, so, nsec, ao);
	if (!fo || !no || !oo || fo + nf * 4 > len || no + nn * 4 > len || oo + nn * 2 > len) return -1;

	unsigned long *eat = calloc(nf + 1, sizeof(*eat));
	unsigned long *nrva = calloc(nn + 1, sizeof(*nrva));
	unsigned *nidx = calloc(nn + 1, sizeof(*nidx));
	unsigned char *referenced = calloc(nf + 1, 1);
	unsigned long *slot = calloc(0x10000, sizeof(*slot));
	unsigned char *used = calloc(0x10000, 1);
	unsigned long *kname = calloc(nn + 1, sizeof(*kname));
	unsigned long *kfunc = calloc(nn + 1, sizeof(*kfunc));
	if (!eat || !nrva || !nidx || !referenced || !slot || !used || !kname || !kfunc) return -1;

	unsigned long i, j, m = 0, k = 0, f = 0;
	for (i = 0; i < nf; ++i) eat[i] = rd32(b + fo + i * 4);
	for (i = 0; i < nn; ++i) {
		nrva[i] = rd32(b + no + i * 4);
		nidx[i] = rd16(b + oo + i * 2);
		if (nidx[i] >= nf) return -1;
		referenced[nidx[i]] = 1;
	}

	for (i = 0; i < nf; ++i) {
		if (referenced[i] || !eat[i] || base + i > 0xFFFF) continue;
		used[base + i] = 1;
		slot[base + i] = eat[i];
		if (base + i > f) f = base + i;
	}

	for (i = 0; i < nn; ++i) {
		unsigned long s = rva2off(b, len, so, nsec, nrva[i]), n;
		if (!s || s >= len) return -1;
		if (ord_name((const char *)(b + s), &n)) {
			if (used[n]) { fprintf(stderr, "error: ordinal %lu used twice\n", n); return -1; }
			used[n] = 1;
			slot[n] = eat[nidx[i]];
			if (n > f) f = n;
			++m;
		} else {
			kname[k] = nrva[i];
			kfunc[k] = eat[nidx[i]];
			++k;
		}
	}
	if (!m) return 0;

	unsigned long next = 1;
	for (i = 0; i < k; ++i) {
		while (used[next]) ++next;
		if (next > 0xFFFF) return -1;
		used[next] = 1;
		slot[next] = kfunc[i];
		kfunc[i] = next;
		if (next > f) f = next;
	}

	unsigned long nfo = fo, nno = no, noo = oo;
	if (f > nf) {
		if (an != af + nf * 4 || ao != an + nn * 4) { fprintf(stderr, "error: export tables not contiguous\n"); return -1; }
		if (f * 4 + k * 6 > nf * 4 + nn * 6) { fprintf(stderr, "error: no room for %lu ordinals\n", f); return -1; }
		nno = fo + f * 4;
		noo = nno + k * 4;
		wr32(b + e + 0x20, af + f * 4);
		wr32(b + e + 0x24, af + f * 4 + k * 4);
	}

	for (i = 1; i <= f; ++i) wr32(b + nfo + (i - 1) * 4, slot[i]);
	for (j = 0; j < k; ++j) {
		wr32(b + nno + j * 4, kname[j]);
		wr16(b + noo + j * 2, (unsigned)(kfunc[j] - 1));
	}
	wr32(b + e + 0x10, 1);
	wr32(b + e + 0x14, f);
	wr32(b + e + 0x18, k);
	return (int)m;
}

int main(int argc, char **argv) {
	if (argc != 2) { fprintf(stderr, "usage: %s <file.dll>\n", argv[0]); return 1; }

	FILE *f = fopen(argv[1], "rb");
	if (!f) { fprintf(stderr, "error: cannot open input\n"); return 1; }
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char *b = malloc(len > 0 ? (size_t)len : 1);
	if (!b || len <= 0 || fread(b, 1, (size_t)len, f) != (size_t)len) { fprintf(stderr, "error: read failed\n"); return 1; }
	fclose(f);

	int n = fix(b, (unsigned long)len);
	if (n < 0) { fprintf(stderr, "error: not a valid PE / bad export table\n"); return 1; }
	if (!n) return 0;

	f = fopen(argv[1], "wb");
	if (!f || fwrite(b, 1, (size_t)len, f) != (size_t)len) { fprintf(stderr, "error: write failed\n"); return 1; }
	fclose(f);
	printf("ordfix: %d ordinal export(s) fixed\n", n);
	return 0;
}
