// libpnl_bionic.so: Android's libc (bionic) for Eden Duo companion modules built only for Android (android-arm64-v8a).
//
// pnl_tool.py import-dsmod copies such a module to modules/linux-aarch64/ and points its libc.so / libm.so / libdl.so / liblog.so needs at "libc.so"
// (this library's soname) with every symbol version "LIBC". peanuts-run loads this library first (RTLD_LOCAL), so the module finds it by that name.
// Every glibc function is here under version LIBC as a jump to glibc's own (runtime/gen_bionic_stubs.py makes the jumps); glibc's functions are LIBC-less, so a module's lookups
// pass them by and land here. Where bionic and glibc differ the jump goes to a wrapper below instead:
//   errno (__errno), stdio's __sF[3] streams, pthread_mutex_t (40 bytes, glibc 48: the glibc mutex lives on the heap, the bionic one holds its address),
//   pthread_attr_t (56 / 64: bionic's own layout), sem_t (4 / 32: a table), sigset_t (8 / 128) and struct sigaction, sysconf's numbers,
//   POSIX strerror_r, bionic's own functions (__assert2, __system_property_get, android_set_abort_message, liblog, the _chk checks).
// No system header: bionic's types are not glibc's. glibc is reached only through dlsym'd pointers (and dlopen / dlsym under their GLIBC_2.17 versions).
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

typedef long ssize_t;
#define RTLD_NOW 2
#define RTLD_NOLOAD 4
void *pnl_real_dlopen(const char *, int);
void *pnl_real_dlsym(void *, const char *);
__asm__(".symver pnl_real_dlopen, dlopen@GLIBC_2.17");
__asm__(".symver pnl_real_dlsym, dlsym@GLIBC_2.17");

#define H __attribute__((visibility("hidden")))
#define X __attribute__((visibility("default")))

// ---- the jump table (runtime/gen_bionic_stubs.py makes the jumps) ----
extern const char *const pnlbs_names[] H;
extern const unsigned pnlbs_count H;
extern void *pnlbs_tab[] H;

static void *g_libc, *g_libm, *g_libcxx;
static void *sym(const char *n) {
    void *p = g_libc ? pnl_real_dlsym(g_libc, n) : 0;
    if (!p && g_libm) p = pnl_real_dlsym(g_libm, n);
    if (!p && g_libcxx) p = pnl_real_dlsym(g_libcxx, n);
    return p;
}

// glibc's functions the wrappers call
static struct {
    int *(*errno_loc)(void);
    int (*vfprintf)(void *, const char *, va_list); int (*vfscanf)(void *, const char *, va_list);
    ssize_t (*write)(int, const void *, size_t);
    void (*abort)(void);
    size_t (*strlen)(const char *);
    int (*vsnprintf)(char *, size_t, const char *, va_list);
    int (*mutex_init)(void *, const void *); int (*mutex_destroy)(void *); int (*mutex_lock)(void *); int (*mutex_unlock)(void *); int (*mutex_trylock)(void *);
    int (*mutex_timedlock)(void *, const void *); int (*mutex_clocklock)(void *, int, const void *);
    int (*mutexattr_init)(void *); int (*mutexattr_settype)(void *, int); int (*mutexattr_destroy)(void *);
    int (*cond_wait)(void *, void *); int (*cond_timedwait)(void *, void *, const void *); int (*cond_clockwait)(void *, void *, int, const void *);
    int (*attr_init)(void *); int (*attr_destroy)(void *); int (*attr_setdetachstate)(void *, int); int (*attr_setstacksize)(void *, size_t);
    int (*attr_setstack)(void *, void *, size_t); int (*attr_setguardsize)(void *, size_t); int (*attr_getstack)(const void *, void **, size_t *);
    int (*attr_getguardsize)(const void *, size_t *); int (*attr_getdetachstate)(const void *, int *);
    int (*attr_setschedpolicy)(void *, int); int (*attr_setschedparam)(void *, const void *); int (*attr_setinheritsched)(void *, int);
    int (*create)(unsigned long *, const void *, void *(*)(void *), void *); int (*getattr_np)(unsigned long, void *); unsigned long (*self)(void);
    int (*sem_init)(void *, int, unsigned); int (*sem_destroy)(void *); int (*sem_wait)(void *); int (*sem_trywait)(void *); int (*sem_post)(void *);
    int (*sem_timedwait)(void *, const void *); int (*sem_getvalue)(void *, int *);
    int (*sigprocmask)(int, const void *, void *); int (*pthread_sigmask)(int, const void *, void *); int (*sigaction)(int, const void *, void *);
    int (*sigsuspend)(const void *); int (*sigpending)(void *); int (*sigwait)(const void *, int *);
    long (*sysconf)(int); int (*xpg_strerror_r)(int, char *, size_t);
    void *(*malloc)(size_t); void *(*calloc)(size_t, size_t); void (*free)(void *);
    void **std[3];   // glibc's stdin, stdout, stderr (FILE **)
    char **(*environ_p); const char *progname;
    long (*syscall)(long, ...);
} R;

// ---- data a module may reference ----
X char pnl_bionic_sF[3 * 152] __asm__("__sF");                 // bionic's struct __sFILE: 152 bytes on 64-bit
X void *pnl_bionic_stdin __asm__("stdin"), *pnl_bionic_stdout __asm__("stdout"), *pnl_bionic_stderr __asm__("stderr");
X char **pnl_bionic_environ __asm__("environ");
X const char *pnl_bionic_progname __asm__("__progname");
X uintptr_t pnl_bionic_stack_chk_guard __asm__("__stack_chk_guard") = 0x5a17c0de9e3779b9ull;

static void *fx(void *f) {   // bionic's &__sF[n] → glibc's stream
    char *p = (char *)f;
    if (p >= pnl_bionic_sF && p < pnl_bionic_sF + sizeof pnl_bionic_sF) return *R.std[(p - pnl_bionic_sF) / 152];
    return f;
}

static void missing(void) {
    static const char m[] = "[pnl-bionic] a companion module called a libc function this system's glibc does not have: stopping\n";
    if (R.write) R.write(2, m, sizeof m - 1);
    if (R.abort) R.abort();
    __builtin_trap();
}

__attribute__((constructor(101))) static void pnl_bionic_init(void) {
    g_libc = pnl_real_dlopen("libc.so.6", RTLD_NOW | RTLD_NOLOAD);
    if (!g_libc) g_libc = pnl_real_dlopen("libc.so.6", RTLD_NOW);
    g_libm = pnl_real_dlopen("libm.so.6", RTLD_NOW);
    g_libcxx = pnl_real_dlopen("libstdc++.so.6", RTLD_NOW);
    for (unsigned i = 0; i < pnlbs_count; i++) { void *p = sym(pnlbs_names[i]); pnlbs_tab[i] = p ? p : (void *)missing; }
#define G(f, n) *(void **)&R.f = sym(n)
    G(errno_loc, "__errno_location"); G(vfprintf, "vfprintf"); G(vfscanf, "vfscanf"); G(write, "write"); G(abort, "abort"); G(strlen, "strlen"); G(vsnprintf, "vsnprintf");
    G(mutex_init, "pthread_mutex_init"); G(mutex_destroy, "pthread_mutex_destroy"); G(mutex_lock, "pthread_mutex_lock"); G(mutex_unlock, "pthread_mutex_unlock");
    G(mutex_trylock, "pthread_mutex_trylock"); G(mutex_timedlock, "pthread_mutex_timedlock"); G(mutex_clocklock, "pthread_mutex_clocklock");
    G(mutexattr_init, "pthread_mutexattr_init"); G(mutexattr_settype, "pthread_mutexattr_settype"); G(mutexattr_destroy, "pthread_mutexattr_destroy");
    G(cond_wait, "pthread_cond_wait"); G(cond_timedwait, "pthread_cond_timedwait"); G(cond_clockwait, "pthread_cond_clockwait");
    G(attr_init, "pthread_attr_init"); G(attr_destroy, "pthread_attr_destroy"); G(attr_setdetachstate, "pthread_attr_setdetachstate");
    G(attr_setstacksize, "pthread_attr_setstacksize"); G(attr_setstack, "pthread_attr_setstack"); G(attr_setguardsize, "pthread_attr_setguardsize");
    G(attr_getstack, "pthread_attr_getstack"); G(attr_getguardsize, "pthread_attr_getguardsize"); G(attr_getdetachstate, "pthread_attr_getdetachstate");
    G(attr_setschedpolicy, "pthread_attr_setschedpolicy"); G(attr_setschedparam, "pthread_attr_setschedparam"); G(attr_setinheritsched, "pthread_attr_setinheritsched");
    G(create, "pthread_create"); G(getattr_np, "pthread_getattr_np"); G(self, "pthread_self");
    G(sem_init, "sem_init"); G(sem_destroy, "sem_destroy"); G(sem_wait, "sem_wait"); G(sem_trywait, "sem_trywait"); G(sem_post, "sem_post");
    G(sem_timedwait, "sem_timedwait"); G(sem_getvalue, "sem_getvalue");
    G(sigprocmask, "sigprocmask"); G(pthread_sigmask, "pthread_sigmask"); G(sigaction, "sigaction"); G(sigsuspend, "sigsuspend"); G(sigpending, "sigpending"); G(sigwait, "sigwait");
    G(sysconf, "sysconf"); G(xpg_strerror_r, "__xpg_strerror_r"); G(malloc, "malloc"); G(calloc, "calloc"); G(free, "free"); G(syscall, "syscall");
    R.std[0] = sym("stdin"); R.std[1] = sym("stdout"); R.std[2] = sym("stderr");
    R.environ_p = sym("environ");
    const char **pn = sym("program_invocation_short_name");
#undef G
    if (R.std[0]) { pnl_bionic_stdin = *R.std[0]; pnl_bionic_stdout = *R.std[1]; pnl_bionic_stderr = *R.std[2]; }
    if (R.environ_p) pnl_bionic_environ = *R.environ_p;
    pnl_bionic_progname = pn ? *pn : "peanuts-run";
}

// ---- errno, asserts, Android's own ----
H int *bw___errno(void) { return R.errno_loc(); }
static void say(const char *a, const char *b) {
    if (!R.write) return;
    R.write(2, a, R.strlen(a)); if (b) R.write(2, b, R.strlen(b)); R.write(2, "\n", 1);
}
H void bw___assert2(const char *file, int line, const char *func, const char *expr) {
    char num[16]; int n = 0, v = line < 0 ? 0 : line; char t[16]; do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 15);
    for (int i = 0; i < n; i++) num[i] = t[n - 1 - i]; num[n] = 0;
    say("[companion module] assertion failed: ", expr); say("  in ", func); say("  at ", file); say("  line ", num);
    R.abort();
}
H void bw___assert(const char *file, int line, const char *expr) { bw___assert2(file, line, "?", expr); }
H void bw_android_set_abort_message(const char *msg) { say("[companion module] abort: ", msg); }
H int bw___system_property_get(const char *name, char *value) { (void)name; if (value) value[0] = 0; return 0; }
H const void *bw___system_property_find(const char *name) { (void)name; return 0; }
H int bw_android_get_device_api_level(void) { return 33; }
H const char *bw_getprogname(void) { return pnl_bionic_progname; }
H int bw_pthread_gettid_np(unsigned long t) { return t == R.self() ? (int)R.syscall(178 /* gettid */) : -1; }

// liblog: to stderr
static const char *const prio[] = {"", "", "V", "D", "I", "W", "E", "F", "S"};
H int bw___android_log_vprint(int p, const char *tag, const char *fmt, va_list ap) {
    char b[1024]; R.vsnprintf(b, sizeof b, fmt, ap);
    char h[160]; int n = 0; const char *pp = p >= 0 && p < 9 ? prio[p] : "?";
    for (const char *s = pp; *s && n < 4; s++) h[n++] = *s;
    h[n++] = '/';
    for (const char *s = tag ? tag : ""; *s && n < 150; s++) h[n++] = *s;
    h[n++] = ':'; h[n++] = ' '; h[n] = 0;
    say(h, b);
    return 1;
}
H int bw___android_log_print(int p, const char *tag, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = bw___android_log_vprint(p, tag, fmt, ap); va_end(ap); return r; }
H int bw___android_log_write(int p, const char *tag, const char *text) { return bw___android_log_print(p, tag, "%s", text); }
H int bw___android_log_buf_write(int buf, int p, const char *tag, const char *text) { (void)buf; return bw___android_log_write(p, tag, text); }
H int bw___android_log_buf_print(int buf, int p, const char *tag, const char *fmt, ...) { (void)buf; va_list ap; va_start(ap, fmt); int r = bw___android_log_vprint(p, tag, fmt, ap); va_end(ap); return r; }
H void bw___android_log_assert(const char *cond, const char *tag, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); if (fmt) bw___android_log_vprint(7, tag, fmt, ap); else say("[companion module] assert: ", cond); va_end(ap); R.abort();
}
H int bw___android_log_is_loggable(int p, const char *tag, int def) { (void)tag; (void)def; return p >= 4; }

// bionic's own _FORTIFY checks (glibc has the others)
static void chk_fail(const char *what) { say("[companion module] buffer overflow detected in ", what); R.abort(); }
H size_t bw___strlen_chk(const char *s, size_t n) { size_t l = R.strlen(s); if (l >= n) chk_fail("strlen"); return l; }
H char *bw___strchr_chk(const char *s, int c, size_t n) { for (size_t i = 0;; i++) { if (i >= n) chk_fail("strchr"); if (s[i] == (char)c) return (char *)s + i; if (!s[i]) return 0; } }
H char *bw___strrchr_chk(const char *s, int c, size_t n) { const char *r = 0; for (size_t i = 0;; i++) { if (i >= n) chk_fail("strrchr"); if (s[i] == (char)c) r = s + i; if (!s[i]) return (char *)r; } }
H void *bw___memchr_chk(const void *s, int c, size_t len, size_t n) { if (len > n) chk_fail("memchr"); const unsigned char *p = s; for (size_t i = 0; i < len; i++) if (p[i] == (unsigned char)c) return (void *)(p + i); return 0; }
H void *bw___memrchr_chk(const void *s, int c, size_t len, size_t n) { if (len > n) chk_fail("memrchr"); const unsigned char *p = s; for (size_t i = len; i-- > 0;) if (p[i] == (unsigned char)c) return (void *)(p + i); return 0; }
H size_t bw___strlcpy_chk(char *d, const char *s, size_t sz, size_t dn) { if (sz > dn) chk_fail("strlcpy"); size_t l = R.strlen(s); if (sz) { size_t c = l < sz - 1 ? l : sz - 1; for (size_t i = 0; i < c; i++) d[i] = s[i]; d[c] = 0; } return l; }
H size_t bw___strlcat_chk(char *d, const char *s, size_t sz, size_t dn) { if (sz > dn) chk_fail("strlcat"); size_t dl = 0; while (dl < sz && d[dl]) dl++; if (dl == sz) return sz + R.strlen(s); return dl + bw___strlcpy_chk(d + dl, s, sz - dl, sz - dl); }
H char *bw___strncpy_chk2(char *d, const char *s, size_t n, size_t dn, size_t sn) { (void)sn; if (n > dn) chk_fail("strncpy"); size_t i = 0; for (; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
H unsigned bw___umask_chk(unsigned m) { return (unsigned)R.syscall(166 /* umask */, m & 0777); }
H void bw___FD_SET_chk(int fd, unsigned long *set, size_t n) { if (fd < 0 || (size_t)fd >= n * 8) chk_fail("FD_SET"); set[fd / 64] |= 1ul << (fd % 64); }
H void bw___FD_CLR_chk(int fd, unsigned long *set, size_t n) { if (fd < 0 || (size_t)fd >= n * 8) chk_fail("FD_CLR"); set[fd / 64] &= ~(1ul << (fd % 64)); }
H int bw___FD_ISSET_chk(int fd, const unsigned long *set, size_t n) { if (fd < 0 || (size_t)fd >= n * 8) chk_fail("FD_ISSET"); return (set[fd / 64] >> (fd % 64)) & 1; }

// ---- POSIX strerror_r and sysconf's numbers ----
H int bw_strerror_r(int e, char *b, size_t n) { return R.xpg_strerror_r(e, b, n); }
H long bw_sysconf(int name) {
    static const struct { int b, g; } m[] = {
        {0x00, 0}, {0x05, 1}, {0x06, 2}, {0x0a, 3}, {0x0b, 4}, {0x27, 30}, {0x28, 30},
        {0x60, 83}, {0x61, 84}, {0x62, 85}, {0x63, 86},
    };
    for (unsigned i = 0; i < sizeof m / sizeof *m; i++) if (m[i].b == name) return R.sysconf(m[i].g);
    *R.errno_loc() = 22; return -1;
}

// ---- stdio over bionic's __sF ----
H int bw_vfprintf(void *f, const char *fmt, va_list ap) { return R.vfprintf(fx(f), fmt, ap); }
H int bw_fprintf(void *f, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = R.vfprintf(fx(f), fmt, ap); va_end(ap); return r; }
H int bw_vfscanf(void *f, const char *fmt, va_list ap) { return R.vfscanf(fx(f), fmt, ap); }
H int bw_fscanf(void *f, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = R.vfscanf(fx(f), fmt, ap); va_end(ap); return r; }
#define F1(ret, name, T1)                     static ret (*r_##name)(T1); H ret bw_##name(T1 a) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(fx(a)); }
#define F2L(ret, name, T0, T1)                static ret (*r_##name)(T0, T1); H ret bw_##name(T0 a, T1 b) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(a, fx(b)); }
#define F2F(ret, name, T1, T2)                static ret (*r_##name)(T1, T2); H ret bw_##name(T1 a, T2 b) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(fx(a), b); }
#define F3F(ret, name, T1, T2, T3)            static ret (*r_##name)(T1, T2, T3); H ret bw_##name(T1 a, T2 b, T3 c) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(fx(a), b, c); }
#define F3L(ret, name, T0, T1, T2)            static ret (*r_##name)(T0, T1, T2); H ret bw_##name(T0 a, T1 b, T2 c) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(a, b, fx(c)); }
#define F4L(ret, name, T0, T1, T2, T3)        static ret (*r_##name)(T0, T1, T2, T3); H ret bw_##name(T0 a, T1 b, T2 c, T3 d) { if (!r_##name) *(void **)&r_##name = sym(#name); return r_##name(a, b, c, fx(d)); }
F2L(int, fputc, int, void *) F2L(int, putc, int, void *) F2L(int, putc_unlocked, int, void *) F2L(int, fputc_unlocked, int, void *) F2L(int, ungetc, int, void *)
F2L(int, fputs, const char *, void *) F4L(size_t, fwrite, const void *, size_t, size_t, void *) F4L(size_t, fread, void *, size_t, size_t, void *)
F3L(char *, fgets, char *, int, void *)
F1(int, fgetc, void *) F1(int, getc, void *) F1(int, getc_unlocked, void *) F1(int, fclose, void *) F1(int, fileno, void *) F1(int, ferror, void *)
F1(int, feof, void *) F1(void, clearerr, void *) F1(long, ftell, void *) F1(long, ftello, void *) F1(void, rewind, void *) F1(void, flockfile, void *)
F1(void, funlockfile, void *) F1(void, setlinebuf, void *)
F3F(int, fseek, void *, long, int) F3F(int, fseeko, void *, long, int) F2F(void, setbuf, void *, char *) F2F(int, fgetpos, void *, void *) F2F(int, fsetpos, void *, const void *)
static int (*r_setvbuf)(void *, char *, int, size_t);
H int bw_setvbuf(void *f, char *b, int mode, size_t n) { if (!r_setvbuf) *(void **)&r_setvbuf = sym("setvbuf"); return r_setvbuf(fx(f), b, mode, n); }
static int (*r_fflush)(void *);
H int bw_fflush(void *f) { if (!r_fflush) *(void **)&r_fflush = sym("fflush"); return r_fflush(f ? fx(f) : f); }

// ---- pthread_mutex_t: 40 bytes in bionic; the glibc mutex on the heap, its address at +8 ----
typedef struct { volatile int state; int magic; void *volatile real; char pad[24]; } bmutex;
#define BM_MAGIC 0x4d4c4e50
static void *mreal(void *m) {
    bmutex *b = m; void *r = __atomic_load_n(&b->real, __ATOMIC_ACQUIRE);
    if (r && b->magic == BM_MAGIC) return r;
    int type = (b->state >> 14) & 3;   // bionic's static initializers: 0 normal, 1 recursive, 2 error-checking
    void *n = R.calloc(1, 64); char attr[16] __attribute__((aligned(16))) = {0};
    R.mutexattr_init(attr); R.mutexattr_settype(attr, type == 1 ? 1 : type == 2 ? 2 : 0); R.mutex_init(n, attr); R.mutexattr_destroy(attr);
    void *exp = 0;
    if (r == 0 && __atomic_compare_exchange_n(&b->real, &exp, n, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { b->magic = BM_MAGIC; return n; }
    R.mutex_destroy(n); R.free(n);
    while (b->magic != BM_MAGIC && __atomic_load_n(&b->real, __ATOMIC_ACQUIRE) == 0) {}
    return __atomic_load_n(&b->real, __ATOMIC_ACQUIRE);
}
H int bw_pthread_mutex_init(void *m, const void *attr) {
    bmutex *b = m; void *n = R.calloc(1, 64); int r = R.mutex_init(n, attr);
    b->state = 0; b->real = n; b->magic = BM_MAGIC; return r;
}
H int bw_pthread_mutex_destroy(void *m) {
    bmutex *b = m; void *r = b->magic == BM_MAGIC ? b->real : 0;
    if (r) { R.mutex_destroy(r); R.free(r); }
    b->real = 0; b->magic = 0; b->state = 0; return 0;
}
H int bw_pthread_mutex_lock(void *m) { return R.mutex_lock(mreal(m)); }
H int bw_pthread_mutex_unlock(void *m) { return R.mutex_unlock(mreal(m)); }
H int bw_pthread_mutex_trylock(void *m) { return R.mutex_trylock(mreal(m)); }
H int bw_pthread_mutex_timedlock(void *m, const void *ts) { return R.mutex_timedlock(mreal(m), ts); }
H int bw_pthread_mutex_clocklock(void *m, int clk, const void *ts) { return R.mutex_clocklock(mreal(m), clk, ts); }
H int bw_pthread_mutex_timedlock_monotonic_np(void *m, const void *ts) { return R.mutex_clocklock(mreal(m), 1, ts); }
H int bw_pthread_cond_wait(void *c, void *m) { return R.cond_wait(c, mreal(m)); }
H int bw_pthread_cond_timedwait(void *c, void *m, const void *ts) { return R.cond_timedwait(c, mreal(m), ts); }
H int bw_pthread_cond_clockwait(void *c, void *m, int clk, const void *ts) { return R.cond_clockwait(c, mreal(m), clk, ts); }
H int bw_pthread_cond_timedwait_monotonic_np(void *c, void *m, const void *ts) { return R.cond_clockwait(c, mreal(m), 1, ts); }

// ---- pthread_attr_t: bionic's own 56-byte layout ----
typedef struct { uint32_t flags; void *stack_base; size_t stack_size; size_t guard_size; int32_t sched_policy, sched_priority; char reserved[16]; } battr;
#define BA_DETACHED 1
H int bw_pthread_attr_init(void *a) { battr *b = a; char *p = a; for (int i = 0; i < (int)sizeof *b; i++) p[i] = 0; b->stack_size = 1024 * 1024 - 4096 * 2; b->guard_size = 4096; return 0; }
H int bw_pthread_attr_destroy(void *a) { (void)a; return 0; }
H int bw_pthread_attr_setdetachstate(void *a, int s) { battr *b = a; if (s) b->flags |= BA_DETACHED; else b->flags &= ~BA_DETACHED; return 0; }
H int bw_pthread_attr_getdetachstate(const void *a, int *s) { *s = ((const battr *)a)->flags & BA_DETACHED ? 1 : 0; return 0; }
H int bw_pthread_attr_setstacksize(void *a, size_t n) { if (n < 16384) return 22; ((battr *)a)->stack_size = n; return 0; }
H int bw_pthread_attr_getstacksize(const void *a, size_t *n) { *n = ((const battr *)a)->stack_size; return 0; }
H int bw_pthread_attr_setstack(void *a, void *base, size_t n) { battr *b = a; b->stack_base = base; b->stack_size = n; return 0; }
H int bw_pthread_attr_getstack(const void *a, void **base, size_t *n) { const battr *b = a; *base = b->stack_base; *n = b->stack_size; return 0; }
H int bw_pthread_attr_setguardsize(void *a, size_t n) { ((battr *)a)->guard_size = n; return 0; }
H int bw_pthread_attr_getguardsize(const void *a, size_t *n) { *n = ((const battr *)a)->guard_size; return 0; }
H int bw_pthread_attr_setschedpolicy(void *a, int p) { ((battr *)a)->sched_policy = p; return 0; }
H int bw_pthread_attr_getschedpolicy(const void *a, int *p) { *p = ((const battr *)a)->sched_policy; return 0; }
H int bw_pthread_attr_setschedparam(void *a, const int *prm) { ((battr *)a)->sched_priority = *prm; return 0; }
H int bw_pthread_attr_getschedparam(const void *a, int *prm) { *prm = ((const battr *)a)->sched_priority; return 0; }
H int bw_pthread_attr_setscope(void *a, int s) { (void)a; return s == 0 ? 0 : 95; }
H int bw_pthread_attr_getscope(const void *a, int *s) { (void)a; *s = 0; return 0; }
H int bw_pthread_attr_setinheritsched(void *a, int s) { (void)a; (void)s; return 0; }
H int bw_pthread_attr_getinheritsched(const void *a, int *s) { (void)a; *s = 0; return 0; }
H int bw_pthread_create(unsigned long *t, const void *a, void *(*fn)(void *), void *arg) {
    if (!a) return R.create(t, 0, fn, arg);
    const battr *b = a; char g[128] __attribute__((aligned(16))) = {0}; R.attr_init(g);
    if (b->flags & BA_DETACHED) R.attr_setdetachstate(g, 1);
    if (b->stack_base) R.attr_setstack(g, b->stack_base, b->stack_size); else if (b->stack_size) R.attr_setstacksize(g, b->stack_size);
    R.attr_setguardsize(g, b->guard_size);
    int r = R.create(t, g, fn, arg); R.attr_destroy(g); return r;
}
H int bw_pthread_getattr_np(unsigned long t, void *a) {
    char g[128] __attribute__((aligned(16))) = {0}; int r = R.getattr_np(t, g); if (r) return r;
    bw_pthread_attr_init(a); battr *b = a; void *base; size_t n, gs; int ds;
    R.attr_getstack(g, &base, &n); R.attr_getguardsize(g, &gs); R.attr_getdetachstate(g, &ds);
    b->stack_base = base; b->stack_size = n; b->guard_size = gs; if (ds) b->flags |= BA_DETACHED;
    R.attr_destroy(g); return 0;
}

// ---- sem_t: 4 bytes in bionic; the glibc semaphore found in a table by its address ----
static struct { void *key, *real; } g_sem[256];
static char g_semlock[64] __attribute__((aligned(16)));
static void *semreal(void *s, int make) {
    R.mutex_lock(g_semlock); void *r = 0; int freei = -1;
    for (int i = 0; i < 256; i++) { if (g_sem[i].key == s) { r = g_sem[i].real; break; } if (!g_sem[i].key && freei < 0) freei = i; }
    if (!r && make && freei >= 0) { r = R.calloc(1, 64); g_sem[freei].key = s; g_sem[freei].real = r; }
    R.mutex_unlock(g_semlock); return r;
}
H int bw_sem_init(void *s, int pshared, unsigned v) { void *r = semreal(s, 1); if (!r) { *R.errno_loc() = 12; return -1; } return R.sem_init(r, pshared, v); }
H int bw_sem_destroy(void *s) {
    R.mutex_lock(g_semlock); int r = 0;
    for (int i = 0; i < 256; i++) if (g_sem[i].key == s) { r = R.sem_destroy(g_sem[i].real); R.free(g_sem[i].real); g_sem[i].key = g_sem[i].real = 0; break; }
    R.mutex_unlock(g_semlock); return r;
}
#define SEMR(s) void *r_ = semreal(s, 0); if (!r_) { *R.errno_loc() = 22; return -1; }
H int bw_sem_wait(void *s) { SEMR(s) return R.sem_wait(r_); }
H int bw_sem_trywait(void *s) { SEMR(s) return R.sem_trywait(r_); }
H int bw_sem_post(void *s) { SEMR(s) return R.sem_post(r_); }
H int bw_sem_timedwait(void *s, const void *ts) { SEMR(s) return R.sem_timedwait(r_, ts); }
H int bw_sem_getvalue(void *s, int *v) { SEMR(s) return R.sem_getvalue(r_, v); }

// ---- sigset_t: 8 bytes in bionic (signals 1-64), 128 in glibc ----
typedef struct { unsigned long w[16]; } gset;
static void g_of(gset *g, const void *b) { for (int i = 0; i < 16; i++) g->w[i] = 0; if (b) g->w[0] = *(const unsigned long *)b; }
H int bw_sigemptyset(void *s) { *(unsigned long *)s = 0; return 0; }
H int bw_sigfillset(void *s) { *(unsigned long *)s = ~0ul; return 0; }
H int bw_sigaddset(void *s, int n) { if (n < 1 || n > 64) { *R.errno_loc() = 22; return -1; } *(unsigned long *)s |= 1ul << (n - 1); return 0; }
H int bw_sigdelset(void *s, int n) { if (n < 1 || n > 64) { *R.errno_loc() = 22; return -1; } *(unsigned long *)s &= ~(1ul << (n - 1)); return 0; }
H int bw_sigismember(const void *s, int n) { if (n < 1 || n > 64) { *R.errno_loc() = 22; return -1; } return (*(const unsigned long *)s >> (n - 1)) & 1; }
H int bw_sigprocmask(int how, const void *set, void *old) {
    gset a, o; g_of(&a, set); int r = R.sigprocmask(how, set ? &a : 0, old ? &o : 0); if (!r && old) *(unsigned long *)old = o.w[0]; return r;
}
H int bw_pthread_sigmask(int how, const void *set, void *old) {
    gset a, o; g_of(&a, set); int r = R.pthread_sigmask(how, set ? &a : 0, old ? &o : 0); if (!r && old) *(unsigned long *)old = o.w[0]; return r;
}
H int bw_sigsuspend(const void *set) { gset a; g_of(&a, set); return R.sigsuspend(&a); }
H int bw_sigpending(void *set) { gset a; int r = R.sigpending(&a); if (!r) *(unsigned long *)set = a.w[0]; return r; }
H int bw_sigwait(const void *set, int *sig) { gset a; g_of(&a, set); return R.sigwait(&a, sig); }
// struct sigaction: bionic (64-bit) { int flags; handler; sigset_t mask (8); restorer }, glibc { handler; sigset_t mask (128); int flags; restorer }
typedef struct { int flags; void *handler; unsigned long mask; void *restorer; } bsa;
typedef struct { void *handler; gset mask; int flags; void *restorer; } gsa;
H int bw_sigaction(int sig, const void *act, void *old) {
    gsa a, o; const bsa *b = act;
    if (b) { a.handler = b->handler; g_of(&a.mask, &b->mask); a.flags = b->flags; a.restorer = b->restorer; }
    int r = R.sigaction(sig, b ? &a : 0, old ? &o : 0);
    if (!r && old) { bsa *ob = old; ob->flags = o.flags; ob->handler = o.handler; ob->mask = o.mask.w[0]; ob->restorer = o.restorer; }
    return r;
}
