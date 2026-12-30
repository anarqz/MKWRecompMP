"""The memory of the draws' transient buffers (scratch in runtime/gfx/vk/exec/vk_exec_cb.c), cut from the real source over
a scripted allocator: nothing flushes what the replay writes there, so it must require coherent memory. On a GPU whose
only cached memory is not coherent (Mali-G615) the draws read the constants of an earlier one (mkw-recomp d40d0d89,
#1427). The port has one kind of scratch memory, not upstream's three (MKW_SCRATCH_MEM).

Usage: uv run pytest tests/runtime/test_vk_exec_cb_scratch.py
"""

from __future__ import annotations

from pathlib import Path

import srccut

SOURCE = srccut.ROOT / "runtime/gfx/vk/exec/vk_exec_cb.c"

HARNESS = r"""
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t VkBuffer, VkDeviceSize, VmaAllocation;
typedef int VkResult;
typedef struct { int sType; uint64_t size; uint32_t usage; } VkBufferCreateInfo;
typedef struct { int usage; uint32_t flags, requiredFlags, preferredFlags; } VmaAllocationCreateInfo;
typedef struct { void *pMappedData; uint32_t memoryType; } VmaAllocationInfo;
typedef struct { int vma; } VkCtx;
typedef struct { VkBuffer buf; VmaAllocation alloc; uint8_t *map; uint64_t size, used; } Chunk;
typedef struct { Chunk *chunks; int nchunks, cchunks; } CbRes;
typedef struct { CbRes *res; } VkExec;
enum { VK_SUCCESS, VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, VMA_MEMORY_USAGE_AUTO_PREFER_HOST };
enum { VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
       VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
#define VK_MEMORY_PROPERTY_HOST_COHERENT_BIT 4u
#define VMA_ALLOCATION_CREATE_MAPPED_BIT 0x4u
#define VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT 0x400u
#define VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT 0x800u
#define CHUNK_BYTES 4096ull
static int nspare_chunk, spare_lock;
static Chunk spare_chunk[4];
static VkCtx ctx;
static VkCtx *vk_ctx(void) { return &ctx; }
static CbRes *cb_res(VkExec *ex) { return ex->res; }
static void plat_mutex_lock(int *m) { (void)m; }
static void plat_mutex_unlock(int *m) { (void)m; }
static void vk_mem_relieve(uint64_t n, const char *w) { (void)n, (void)w; }
static void rt_fatal(const char *f, ...) { puts(f), exit(1); }
static void *grow(void *p, int *cap, size_t n) { *cap = *cap ? 2 * *cap : 4; return realloc(p, (size_t)*cap * n); }
static VkResult vmaCreateBuffer(int a, const VkBufferCreateInfo *bi, const VmaAllocationCreateInfo *ai, VkBuffer *b,
                                VmaAllocation *al, VmaAllocationInfo *info) {
    (void)a;
    printf("coherent %d\n", (ai->requiredFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0);
    *b = 1, *al = 1, info->pMappedData = malloc(bi->size), info->memoryType = 0;
    return VK_SUCCESS;
}

#include "scratch.inc"

int main(void) {
    CbRes res = {0};
    VkExec ex = {.res = &res};
    VkBuffer b;
    VkDeviceSize off;
    scratch(&ex, 256, &b, &off);           // a chunk
    scratch(&ex, 2 * CHUNK_BYTES, &b, &off);   // one of its own, larger
    return 0;
}
"""


def test_the_transient_buffers_require_coherent_memory(tmp_path: Path) -> None:
    cut = srccut.function(SOURCE, "uint8_t *scratch(VkExec *ex")
    r = srccut.run(srccut.build(tmp_path, HARNESS, {"scratch.inc": cut}))
    assert r.stdout.splitlines() == ["coherent 1", "coherent 1"], r.stdout + r.stderr
