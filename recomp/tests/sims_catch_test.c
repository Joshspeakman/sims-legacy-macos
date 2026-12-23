/* sims_catch_test.c: a library put into a running build of The Sims (sims_smoke.py --catches, DYLD_INSERT_LIBRARIES) that
 * drives the game's own C runtime through what the lifter's landing pads are for (tools/cxx_eh.py, tools/lift.py):
 *   - libpng's longjmp out of png_create_read_struct (a wrong version string is enough);
 *   - a C++ exception caught in ostream's opfx/osfx and flush: a stream buffer whose sync() throws an int;
 *   - one that a catch block throws on, to the next catch block up.
 * Each 500 times, on a thread of its own, with the stack, the frame pointer and the exception chain checked after each. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "w32.h"
int w32_spawn_service(void (*fn)(Ctx *, void *), void *arg);
enum { PNG_CREATE = 0x8ea550, OSFX = 0x421f50, FLUSH = 0x4224c0, CXX_THROW = 0x7aadca, TURNS = 500 };   /* Steam build 17905164 */
#define W(a, v) rt_w32(G_MEM, (a), (v))
#define R(a) rt_r32(G_MEM, (a))

/* a call into the game that leaves its stack and frame pointer as they come back (w32_callback restores them itself) */
static uint32_t call(Ctx *c, uint32_t fn, int n, const uint32_t *a)
{
    for (int k = n - 1; k >= 0; k--) { c->esp -= 4; W(c->esp, a[k]); }
    c->esp -= 4; W(c->esp, 0xffeff000u); rt_call(c, fn); c->esp += 4 * (uint32_t)n; return c->eax;
}
static uint32_t heap(uint32_t n) { uint32_t p = heap_alloc(w32_process_heap, 8, n); memset(G_MEM + p, 0, n); return p; }

static uint32_t thrown, throw_info, outer; static int throws, nested;
/* an ostream: its ios base is 16 bytes in, with `mask` as its exceptions() and a buffer whose sync() is `sync` */
static uint32_t stream(uint32_t sync, uint32_t noop, uint32_t mask)
{
    uint32_t a = heap(0x100), vb = heap(16), sb = heap(0x40), vt = heap(0x80);
    W(a, vb); W(vb + 4, 0x10); W(a + 0x20, mask); W(a + 0x24, 2 /* unitbuf */); W(a + 0x48, sb); W(sb, vt);
    for (int k = 0; k < 0x80; k += 4) W(vt + k, noop);
    W(vt + 0x34, sync);
    return a;
}
static uint32_t state(uint32_t s) { return R(s + 0x1c); }
static void die(const char *why) { fprintf(stderr, "catch test: FAILED: %s\n", why); _exit(9); }
static void t_noop(Ctx *c) { RETC(0); }
static void t_throw(Ctx *c) { throws++; uint32_t a[2] = {thrown, throw_info}; w32_callback(c, CXX_THROW, 2, a); die("a throw came back"); }
static void t_nested(Ctx *c) { nested++; c->ecx = outer; w32_callback(c, FLUSH, 0, 0); die("an exception thrown on was lost"); }

static uint32_t esp0, ebp0, fs0;
static void check(Ctx *c, const char *what, uint32_t got, uint32_t want)
{
    if (c->esp == esp0 && c->ebp == ebp0 && R(c->fs_base) == fs0 && got == want) return;
    fprintf(stderr, "catch test: %s: esp %x (%x), ebp %x (%x), fs:[0] %x (%x), value %x (%x)\n", what, c->esp, esp0, c->ebp, ebp0, R(c->fs_base), fs0, got, want);
    die(what);
}
static void run(Ctx *c, void *unused)
{
    (void)unused;
    uint32_t types = heap(8), type = heap(0x20), desc = heap(16);            /* what "throw 0;" has: one catchable type, int */
    thrown = heap(16); throw_info = heap(16); W(throw_info + 12, types); W(types, 1); W(types + 4, type);
    W(type, 1); W(type + 4, desc); W(type + 12, 0xffffffffu); W(type + 20, 4); strcpy((char *)G_MEM + desc + 8, ".H");
    uint32_t noop = w32_thunk_register("catch test: nothing", t_noop), th = w32_thunk_register("catch test: throw", t_throw),
             in = w32_thunk_register("catch test: nested", t_nested), ver = heap(16);
    esp0 = c->esp; ebp0 = c->ebp = 0x1234; fs0 = R(c->fs_base);
    strcpy((char *)G_MEM + ver, "0.5.0");
    for (int k = 0; k < TURNS; k++) { uint32_t a[4] = {ver, 0, 0, 0}; check(c, "longjmp", call(c, PNG_CREATE, 4, a), 0); }
    uint32_t s = stream(th, noop, 0);
    for (int k = 0; k < TURNS; k++) { c->ecx = s; call(c, OSFX, 0, 0); check(c, "catch and go on", state(s), 0); }
    for (int k = 0; k < TURNS; k++) { W(s + 0x1c, 0); c->ecx = s; call(c, FLUSH, 0, 0); check(c, "catch and set badbit", state(s), 4); }
    outer = stream(th, noop, 4); s = stream(in, noop, 0);
    for (int k = 0; k < TURNS; k++) { W(outer + 0x1c, 0); c->ecx = s; call(c, OSFX, 0, 0); check(c, "thrown on", state(outer), 4); }
    if (throws != 3 * TURNS || nested != TURNS) die("a wrong number of throws");
    fprintf(stderr, "catch test: passed\n");
    _exit(0);
}
static void *start(void *unused) { (void)unused; sleep(12); if (w32_spawn_service(run, 0)) die("no thread"); return 0; }   /* the C runtime is up by then */
__attribute__((constructor)) static void loaded(void) { pthread_t t; pthread_create(&t, 0, start, 0); pthread_detach(t); }
