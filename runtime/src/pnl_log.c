// Peanuts Native for Linux: the game's log kept to a size that can be sent. The host writes its log to stderr, which the launcher points at the log file. A line that
// repeats every draw made one of over 1 GB (Pokémon Mystery Dungeon: Rescue Team DX, 2026-12-22). Here stderr becomes a stream that looks at each line first: lines
// that are alike but for their numbers count as one kind, and a kind that has written PNL_LOG_KIND_MB (6) is written only at its 2nd, 4th, 8th ... thousandth line
// from then on, with how many there were. Past PNL_LOG_MB (48) in all, that holds for every kind that has written 64 KB. The crash handler writes to the file itself (fd 2), past this.
// PNL_LOG_MB=0: no limit
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { KINDS = 4096 };
static struct { uint64_t key, bytes, held, next; } g_kind[KINDS];   // under stderr's own lock
static uint64_t g_all, g_all_max, g_kind_max;
static int g_mid, g_drop;   // the last piece ended inside a line, and what was done with that line

static int put(const char *p, size_t n) {
    while (n) { ssize_t w = write(2, p, n); if (w < 0) { if (errno == EINTR) continue; return -1; } p += w; n -= (size_t)w; }
    return 0;
}
static int is_hex(unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }
static uint64_t kind_of(const char *p, size_t n) {   // the first 96 characters, each run of digits (and a hexadecimal number's letters) as one '#'
    uint64_t h = 1469598103934665603ull; unsigned used = 0;
    for (size_t i = 0; i < n && used < 96; used++) {
        unsigned char c = (unsigned char)p[i];
        if (c >= '0' && c <= '9') { while (i < n && is_hex((unsigned char)p[i])) i++; if (i < n && p[i] == 'x') { i++; while (i < n && is_hex((unsigned char)p[i])) i++; } c = '#'; }
        else i++;
        h = (h ^ c) * 1099511628211ull;
    }
    return h ? h : 1;
}
static int line(const char *p, size_t n) {   // 1: left out
    uint64_t k = kind_of(p, n); unsigned at = (unsigned)(k ^ (k >> 32)) % KINDS, i = 0;
    while (g_kind[at].key && g_kind[at].key != k && i < 32) at = (at + 1) % KINDS, i++;
    if (g_kind[at].key != k && g_kind[at].key) at = (unsigned)(k >> 20) % KINDS;   // a full neighbourhood: this one shares the place
    else g_kind[at].key = k;
    uint64_t max = g_all > g_all_max ? 64 << 10 : g_kind_max;
    if (g_kind[at].bytes < max) { g_kind[at].bytes += n; g_all += n; return 0; }
    if (!g_kind[at].next) g_kind[at].next = 1000;
    if (++g_kind[at].held < g_kind[at].next) return 1;
    char b[96]; int m = snprintf(b, sizeof b, "[log] %llu more lines like the next one were left out:\n", (unsigned long long)g_kind[at].held - 1);
    put(b, (size_t)m); g_kind[at].next *= 2; g_all += n + (uint64_t)m; return 0;
}
static ssize_t log_write(void *u, const char *buf, size_t size) {
    (void)u;
    const char *p = buf, *end = buf + size, *from = buf;   // from: the start of what is to be written and has not been
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p)), *e = nl ? nl + 1 : end;
        if (!g_mid) {
            if (from < p) { put(from, (size_t)(p - from)); from = p; }   // before line() may write its own
            g_drop = line(p, (size_t)(e - p));
        }
        if (g_drop) from = e;
        g_mid = !nl; p = e;
    }
    if (from < end) put(from, (size_t)(end - from));
    return (ssize_t)size;
}
void pnl_log_limit(void) {
    const char *e = getenv("PNL_LOG_MB"); long all = e && *e ? atol(e) : 48; e = getenv("PNL_LOG_KIND_MB"); long one = e && *e ? atol(e) : 6;
    if (all <= 0 || one <= 0) return;
    g_all_max = (uint64_t)all << 20; g_kind_max = (uint64_t)one << 20;
    FILE *f = fopencookie(NULL, "w", (cookie_io_functions_t){.write = log_write}); if (!f) return;
    static char buf[1 << 14]; setvbuf(f, buf, _IOLBF, sizeof buf);
    fflush(stderr); stderr = f;
}
