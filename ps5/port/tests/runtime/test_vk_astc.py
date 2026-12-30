"""Pieces of the ASTC decoder (runtime/gfx/vk/tex/vk_astc.c), cut from the source with Vulkan stubbed (from mkw-recomp
276b7515's test, without the parts of upstream's that the port has not: the direct store, the BC7 copy's extent):

- the table that gives a block's colour quantization from its value count and the bits left holds what the
  specification's search from the finest level down finds, where the shader (astc_decode.comp) reads it.
- vk_astc_release destroys every pipeline and layout it made once, the 8x8 decoder's too.
- the decoder's SPIR-V header was made from the shader as it is (tools/shaders/embed_spv.py's LF sha256), and where
  the glslc it names is at hand (shaderc 2023.8, as ps5/build/build.sh installs it), its words are a fresh build's.

Usage: uv run pytest tests/runtime/test_vk_astc.py
"""

from __future__ import annotations

import hashlib
import re
import shutil
import subprocess
from pathlib import Path

import pytest

import srccut

SOURCE = srccut.ROOT / "runtime/gfx/vk/tex/vk_astc.c"
SHADER = srccut.ROOT / "runtime/shaders/texture/astc_decode.comp"

HARNESS = r"""
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

typedef uintptr_t VkDevice, VkDescriptorSetLayout, VkPipelineLayout, VkPipeline, VkBuffer, VkQueryPool;
typedef struct VmaAlloc *VmaAllocation;
typedef uintptr_t VkPhysicalDevice, VkInstance;
typedef void (*PFN_vkCmdPushDescriptorSetKHR)(void);
typedef struct Vma { VkDevice dev; } *VmaAllocator;
typedef struct { VkPhysicalDevice physicalDevice; VkDevice device; VkInstance instance; uint32_t vulkanApiVersion; } VmaAllocatorCreateInfo;
typedef struct { VkPhysicalDevice phys; VkDevice device; VkInstance instance; VmaAllocator vma; } VkCtx;
#define VK_API_VERSION_1_3 0
#define VK_SUCCESS 0
#define VK_NULL_HANDLE 0
static VkCtx ctx;
static int n_gone[64];   // how often each of the handles 100... was destroyed
static void gone(uintptr_t h) { if (h >= 100 && h < 164) n_gone[h - 100]++; }
static VkCtx *vk_ctx(void) { return &ctx; }
static int vmaCreateAllocator(const VmaAllocatorCreateInfo *ai, VmaAllocator *out) {
    *out = malloc(sizeof **out), (*out)->dev = ai->device;
    return VK_SUCCESS;
}
static void vmaDestroyAllocator(VmaAllocator v) { free(v); }
static void vmaDestroyBuffer(VmaAllocator v, VkBuffer b, VmaAllocation a) { (void)v, (void)b, (void)a; }
static void vkDestroyQueryPool(VkDevice d, VkQueryPool p, const void *a) { (void)d, (void)p, (void)a; }
static void vkDestroyPipeline(VkDevice d, VkPipeline p, const void *a) { (void)d, (void)a, gone(p); }
static void vkDestroyPipelineLayout(VkDevice d, VkPipelineLayout p, const void *a) { (void)d, (void)a, gone(p); }
static void vkDestroyDescriptorSetLayout(VkDevice d, VkDescriptorSetLayout p, const void *a) { (void)d, (void)a, gone(p); }
static void vk_astc_time_summary(void) {}
typedef int PlatMutex;
#define PLAT_MUTEX_INIT 0
static void plat_mutex_lock(PlatMutex *m) { (void)m; }
static void plat_mutex_unlock(PlatMutex *m) { (void)m; }
typedef struct { volatile int32_t state; } PlatOnce;
#define PLAT_ONCE_INIT {0}
static void plat_once(PlatOnce *o, void (*fn)(void *), void *arg) {
    if (!o->state) o->state = 1, fn(arg);
}

#include "state.inc"

int main(int argc, char **argv) {
    if (argv[1][0] == 'r') {   // every handle of the decoder set, then released: those not destroyed exactly once
        ctx.device = 1, G.dev = 1;
        uintptr_t *h = (uintptr_t *)&G.dsl;
        int n = (int)((offsetof(__typeof__(G), bc7) - offsetof(__typeof__(G), dsl)) / sizeof *h), bad = 0;
        for (int i = 0; i < n; i++) h[i] = 100 + (uintptr_t)i;
        vk_astc_release();
        for (int i = 0; i < n; i++) bad += n_gone[i] != 1;
        printf("%d of %d\n", bad, n);
    } else {   // the colour quantization table: where it is, then its bytes
        static uint8_t t[TAB_SIZE];
        fill_tables(t);
        printf("%d %d\n", TAB_CQ, CQ_BITS);
        for (int i = TAB_CQ; i < TAB_SIZE; i++) printf("%d ", t[i]);
    }
    (void)argc;
    return 0;
}
"""


@pytest.fixture(scope="module")
def exe(tmp_path_factory: pytest.TempPathFactory) -> Path:
    state = (
        srccut.between(SOURCE, "static const uint8_t wunq_data[] = {", "typedef struct {\n    uint32_t in_base")
        + srccut.function(SOURCE, "static int ise_bits(")
        + srccut.function(SOURCE, "static void fill_tables(")
        + srccut.between(SOURCE, "static PlatMutex g_lock", "static uint64_t n_dispatch")
        + srccut.between(SOURCE, "static PlatMutex t_lock", "static double t_ns_per_tick")
        + srccut.between(SOURCE, "static VmaAllocator svma_;", "// One scratch buffer")
        + srccut.between(SOURCE, "static VkBuffer fx_buf;", "static int fx_tried;")
        + "static int fx_tried;\n"
        + srccut.function(SOURCE, "void vk_astc_release(void)")
    )
    return srccut.build(tmp_path_factory.mktemp("astc"), HARNESS, {"state.inc": state})


def test_the_release_destroys_every_object_once(exe: Path) -> None:
    r = srccut.run(exe, "r")
    assert r.returncode == 0 and r.stdout.split()[0] == "0", r.stdout + r.stderr


def ise_bits(values: int, level: int) -> int:
    """The bits an ASTC integer sequence takes (the specification's table 11): a level's plain bits, trits or quints."""
    n = (2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80, 96, 128, 160, 192, 256)[level]
    trit, quint = n % 3 == 0, n % 5 == 0
    bits = (n // (3 if trit else 5 if quint else 1)).bit_length() - 1
    return values * bits + (-(-8 * values // 5) if trit else -(-7 * values // 3) if quint else 0)


def test_the_colour_quantization_table_is_the_search_it_replaces(exe: Path) -> None:
    out = srccut.run(exe, "q").stdout.splitlines()
    at, per = map(int, out[0].split())
    m = re.search(r"TAB_CQ = (\d+)u, CQ_BITS = (\d+)u", SHADER.read_text(encoding="utf-8"))
    assert m and (int(m[1]), int(m[2])) == (at, per)
    want = [
        next((q for q in range(20, -1, -1) if ise_bits(n, q) <= bits), 255) for n in range(2, 19, 2) for bits in range(per)
    ]
    assert list(map(int, out[1].split())) == want


def test_the_decoder_header_is_its_source() -> None:
    # tools/shaders/embed_spv.py names the source and its LF sha256: a shader changed without its header shows
    head = (srccut.ROOT / "runtime/gfx/vk/spv/astc_decode_spv.h").read_text(encoding="utf-8")[:600]
    m = re.search(r"from (\S+\.comp)\b.*\n// source sha256 ([0-9a-f]{64})", head)
    assert m and m[1] == "runtime/shaders/texture/astc_decode.comp"
    assert m[2] == hashlib.sha256(SHADER.read_bytes().replace(b"\r\n", b"\n")).hexdigest()


def test_the_decoder_header_is_a_fresh_build(tmp_path: Path) -> None:
    # The words, built again with the glslc the header names (its third line), where that glslc is at hand
    header = (srccut.ROOT / "runtime/gfx/vk/spv/astc_decode_spv.h").read_text(encoding="utf-8")
    m = re.search(r"^// glslc (.+)$", header, re.M)
    assert m, "astc_decode_spv.h does not name its glslc: make it again with tools/shaders/embed_spv.py"
    if not shutil.which("glslc"):
        pytest.skip("no glslc")
    have = subprocess.run(["glslc", "--version"], capture_output=True, text=True).stdout.splitlines()[0]
    if have != m[1]:
        pytest.skip(f"glslc is {have}, the header's is {m[1]}")
    spv = tmp_path / "a.spv"
    subprocess.run(["glslc", "--target-env=vulkan1.3", "-O", str(SHADER), "-o", str(spv)], check=True)
    data = spv.read_bytes()
    words = [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]
    assert [int(w, 16) for w in re.findall(r"0x([0-9a-f]{8})", header.split("{", 1)[1])] == words


def test_the_8x8_decoder_takes_the_footprint_as_a_constant() -> None:
    shader = SHADER.read_text(encoding="utf-8")
    assert "layout(constant_id = 0) const int BW = 0;" in shader and "layout(constant_id = 1) const int BH = 0;" in shader
    src = SOURCE.read_text(encoding="utf-8")
    assert "{{0, 0, 4}, {1, 4, 4}}" in src and "is8 && G.pipe8 ? G.pipe8 : G.pipe" in src
