// Textures whose pages were written and whose own bytes were not (MKWMP_TEX_KEEP, default on; 0: every written page
// uploads the texture again, as before).
//
// (MKWMP, mkw-recomp 060c0c67 as of v0.1.29, MIT) As upstream's, on the PS5's soft write watch (cpu.h WW_MARK), whose
// pages are 4 KiB as the generation table's. Without upstream's creation hash: the port has no ASTC alpha cache
// (vk_tex_alpha.c) to take it for free, so a texture over KEEP_SMALL gets its whole hash at its second upload, and
// none of upstream's texture prefetch. Upstream's measurements below are its own (a PC); none was made on the console.
//
// The write watch answers by whole pages and does not know what was written. Two things made a texture go up again,
// deswizzled and, for ASTC, decoded and encoded again on the GPU, into the image it already had (26/12/2026, 1.9.0, the
// Star Cup at 150cc in a build that logged who wrote each page and compared the bytes):
// - a neighbour. The game's textures neither start nor end on a page, so the first and the last one usually hold
//   something else too: 7,137 of these checks in four races. The texture's bytes there are 3.9 KB on average.
// - the game itself, which loads over a live texture what it already holds: 2,815 uploads of ~290 KB in the same run,
//   in bursts (Snow Mountain, Ice Buildings), 329 of 706 textures only once.
//
// So an upload keeps two hashes of the storage: of the bytes on the pages the texture shares, and of all of them. A check
// that finds its pages written compares the first and, when only shared pages are newer, is done; else the second.
// Hashing costs the replay thread ~60 us per MiB, an upload three times that and the GPU's work after it. A texture up
// to KEEP_SMALL gets its whole hash at its first upload, a larger one at its second. One whose content did change
// KEEP_MISS times in a row (a movie) is not hashed whole any more, nor one over KEEP_ALL_MAX.
//
// A hash says what the image holds only if the storage held still from the hash to the end of the upload's read: the game
// may clear a texture and write the same bytes back meanwhile. So the watch is asked again after the read, and a page
// written since, or a file read still writing over the storage (memory.c mem_io_over: the soft watch marks a read's pages
// before and after it, not while it writes), drops the hashes: the next check uploads, as before. A later check could
// prove it for nothing, but a texture that has just arrived is where its neighbours are being written.
#include "vk_tex_internal.h"

#include "cfg.h"
#include "host.h"
#include "platform/platform.h"

#define KEEP_PAGE 0x1000ull   // the soft write watch's page (cpu.h WW_MARK), the generation table's (GEN_PAGE_SHIFT)
#define KEEP_SMALL (64ull << 10)
#define KEEP_ALL_MAX (4ull << 20)
#define KEEP_MISS 4

uint64_t keep_edge_n, keep_edge_bytes, keep_all_n, keep_all_bytes;   // texture lock; the perf line's (vk_tex_slots.c)

static int keep_mode(void) {
    static int mode = -1;
    if (mode < 0) mode = rt_knob("TEX_KEEP", "1");
    return mode;
}

// 1 when no page of [addr, addr + size) was seen written after that generation: from this submission's snapshot, no
// system call but for a region nothing has asked about in it. A write the snapshot missed is the next check's.
static int still(uint64_t addr, uint64_t size, uint32_t since) {
    uint32_t now;
    return !vk_mem_changed_snap(addr, size, since, __atomic_load_n(&submit_epoch, __ATOMIC_RELAXED), &now);
}

// The pages wholly inside e's storage: [*lo, *hi), empty (*hi <= *lo) when it fills none.
static void inner(const Tex *e, uint64_t *lo, uint64_t *hi) {
    const uint64_t m = KEEP_PAGE - 1;
    *lo = (e->pub.addr + m) & ~m, *hi = (e->pub.addr + e->t.L.size) & ~m;
}

// The hash of its bytes on the pages it shares; 0 when it shares none.
static uint64_t edge_hash(const Tex *e) {
    uint64_t a = e->pub.addr, end = a + e->t.L.size, lo, hi, h = 0;
    inner(e, &lo, &hi);
    if (hi <= lo) h = vk_texpre_hash(e->t.mem, e->t.L.size);
    else if (lo == a && end == hi) return 0;
    else {
        if (lo > a) h = vk_texpre_hash(e->t.mem, lo - a);
        if (end > hi) h = h * 0x9e3779b97f4a7c15ull + vk_texpre_hash(e->t.mem + (hi - a), end - hi);
    }
    return h ? h : 1;
}

// Every upload, before it reads the storage. keep_all is still what the check that asked for this upload hashed, and
// stands when nothing was written since.
void tex_keep_note(Tex *e) {
    uint64_t had = e->keep_all, size = e->t.L.size;
    e->keep_edge = e->keep_all = 0;
    if (!keep_mode() || !e->pub.mirrored || !e->t.mem || !size || (e->uploaded && e->last_ch < 0)) return;
    e->keep_edge = edge_hash(e);
    if (size > KEEP_ALL_MAX || e->keep_miss >= KEEP_MISS) return;
    if (had && still(e->pub.addr, size, e->keep_gen)) e->keep_all = had;
    else if (e->uploaded || size <= KEEP_SMALL) e->keep_all = vk_texpre_hash(e->t.mem, size);
}

// The image does not hold the storage's bytes (an ASTC the GPU did not decode): the next check uploads.
void tex_keep_drop(Tex *e) { e->keep_edge = e->keep_all = 0; }

// Every upload, after it has read the storage. wgen stays the check's, so a page found written here is newer than it. A
// file read writes its pages with no mark until its end: one over the storage now may have changed it unseen. It is
// asked first, as it marks before it leaves the list. One whose own pages are written during its uploads was not kept
// either: a miss.
void tex_keep_read(Tex *e) {
    uint64_t lo, hi, size = e->t.L.size;
    uint32_t now;
    if (!e->keep_edge && !e->keep_all) return;
    int reading = mem_io_over(e->pub.addr, size);
    if (!vk_mem_changed(e->pub.addr, size, e->wgen, &now) && !reading) return;
    inner(e, &lo, &hi);
    if (e->keep_all && hi > lo && e->keep_miss < KEEP_MISS && vk_mem_changed(lo, hi - lo, e->wgen, &now)) e->keep_miss++;
    tex_keep_drop(e);
}

int tex_kept(Tex *e, uint32_t since) {
    int mode = keep_mode();
    if (!RT_KNOB_ON(mode) || !e->t.mem) return 0;
    if (e->keep_edge && edge_hash(e) == e->keep_edge) {
        uint64_t lo, hi;
        inner(e, &lo, &hi);
        if (hi <= lo || still(lo, hi - lo, since)) {
            keep_edge_n++, keep_edge_bytes += e->t.L.size;
            return 1;
        }
    }
    if (!e->keep_all) return 0;
    uint64_t h = vk_texpre_hash(e->t.mem, e->t.L.size);
    if (h == e->keep_all) {
        e->keep_miss = 0;
        keep_all_n++, keep_all_bytes += e->t.L.size;
        return 1;
    }
    e->keep_miss++;
    e->keep_all = h, e->keep_gen = e->wgen;   // for the upload that follows
    return 0;
}
