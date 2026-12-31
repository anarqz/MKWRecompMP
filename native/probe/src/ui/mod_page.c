// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// The classic start screen's Options page of the mod (mkw_plugin.h, "The mod's options page"): only a pointer to where
// the options are (#46). The mod's pages are the new interface's (mkw_ui.h, registered in mkw_ui_init); the classic
// start screen (mkw-recomp's default, mkw.ini [ui] shell = classic) shows a mod's Options page only for a plugin that
// exports mkw_mod_page, and without it said "it has none", which players read as a missing menu. This page says where
// they are and how to turn the new interface on, in the menu's words.
//
// It runs in the start screen's process with no MkwUiApi, so the runtime does not pick its texts: they are read here
// from the mod's catalogs (<mod folder>/i18n/<lang>.json, the files the new interface reads, with the same chain: the
// language, its base language, en.json, then the English below). Not in the PS5 build (build_builtin.py NOT_BUILT_IN):
// the console has no start screen.
#include "strings.h"

#include "../mkw_plugin.h"
#include "plat.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CATALOG_MAX = 1 << 20,   // mkw_ui.h's limit of a catalog
    TEXT_MAX = 1024,
};

static const char *const kTexts[] = {
    K("modpage.title", "The options are in the new interface"),
    K("modpage.body", "MKWRecompMP's options (your account, voice and camera, notifications, anti-cheat and updates) "
                      "are pages of mkw-recomp's new interface. This start screen can't show them."),
    K("modpage.how", "Turn it on in Settings > General > Interface > New (preview): the start screen restarts in it. "
                     "Then open Mods > MKWRecompMP > Options."),
};
enum { TEXTS = sizeof kTexts / sizeof kTexts[0] };

static char g_lang[16];              // the language g_text is in ("" before the first frame)
static char g_text[TEXTS][TEXT_MAX];

// ---- a flat JSON object of strings (mkw_ui.h, "Languages")

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static int hex4(const char *p, unsigned *out) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static size_t put_utf8(char *out, size_t at, size_t cap, unsigned cp) {
    char b[4];
    size_t n;
    if (cp < 0x80) b[0] = (char)cp, n = 1;
    else if (cp < 0x800) b[0] = (char)(0xC0 | cp >> 6), b[1] = (char)(0x80 | (cp & 0x3F)), n = 2;
    else if (cp < 0x10000)
        b[0] = (char)(0xE0 | cp >> 12), b[1] = (char)(0x80 | (cp >> 6 & 0x3F)), b[2] = (char)(0x80 | (cp & 0x3F)), n = 3;
    else
        b[0] = (char)(0xF0 | cp >> 18), b[1] = (char)(0x80 | (cp >> 12 & 0x3F)), b[2] = (char)(0x80 | (cp >> 6 & 0x3F)),
        b[3] = (char)(0x80 | (cp & 0x3F)), n = 4;
    if (out && at + n < cap) memcpy(out + at, b, n);
    return n;
}

// A JSON string at p (its opening quote) into out (NULL: skipped; a text longer than cap is refused): after the closing
// quote, or NULL when it is not one.
static const char *json_string(const char *p, char *out, size_t cap) {
    if (*p++ != '"') return NULL;
    size_t n = 0;
    while (*p != '"') {
        unsigned cp;
        if (!*p || (unsigned char)*p < 0x20) return NULL;
        if (*p != '\\') {
            if (out && n + 1 >= cap) return NULL;
            if (out) out[n] = *p;
            n++, p++;
            continue;
        }
        switch (p[1]) {
        case '"': case '\\': case '/': cp = (unsigned char)p[1]; p += 2; break;
        case 'b': cp = '\b'; p += 2; break;
        case 'f': cp = '\f'; p += 2; break;
        case 'n': cp = '\n'; p += 2; break;
        case 'r': cp = '\r'; p += 2; break;
        case 't': cp = '\t'; p += 2; break;
        case 'u': {
            unsigned lo;
            if (!hex4(p + 2, &cp)) return NULL;
            p += 6;
            if (cp >= 0xD800 && cp < 0xDC00 && p[0] == '\\' && p[1] == 'u' && hex4(p + 2, &lo) && lo >= 0xDC00 &&
                lo < 0xE000) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                p += 6;
            } else if (cp >= 0xD800 && cp < 0xE000) {
                cp = 0xFFFD;   // an unpaired surrogate
            }
            break;
        }
        default: return NULL;
        }
        size_t w = put_utf8(out, n, cap, cp);
        if (out && n + w >= cap) return NULL;
        n += w;
    }
    if (out) out[n] = 0;
    return p + 1;
}

// key's text in a catalog (a byte order mark is accepted): 1 and out filled when it is there and not "" (untranslated).
static int catalog_text(const char *json, const char *key, char *out, size_t cap) {
    const char *p = json;
    if (!memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    p = skip_ws(p);
    if (*p++ != '{') return 0;
    for (p = skip_ws(p); *p != '}'; p = skip_ws(p + 1)) {
        char name[64];
        p = json_string(p, name, sizeof name);
        if (!p) return 0;
        p = skip_ws(p);
        if (*p++ != ':') return 0;
        p = skip_ws(p);
        int want = !strcmp(name, key);
        const char *end = json_string(p, want ? out : NULL, cap);
        if (want) return end && out[0];
        if (!end) return 0;
        p = skip_ws(end);
        if (*p == '}') break;
        if (*p != ',') return 0;
    }
    return 0;
}

// ---- the page

static char *read_catalog(const char *mod_dir, const char *lang) {
    char path[1024];
    if (!mod_dir || !*lang || snprintf(path, sizeof path, "%s/i18n/%s.json", mod_dir, lang) >= (int)sizeof path)
        return NULL;
    char *buf = malloc(CATALOG_MAX + 1);
    long n = buf ? plat_read_file(path, buf, CATALOG_MAX + 1) : -1;
    if (n < 0 || n > CATALOG_MAX) {
        free(buf);
        return NULL;
    }
    buf[n] = 0;
    return buf;
}

// The texts in lang: each from the first of lang.json, its base language's file and en.json that has it, else the
// English of the source.
static void load_texts(const char *mod_dir, const char *lang) {
    char base[16] = "";
    const char *dash = strchr(lang, '-');
    if (dash && (size_t)(dash - lang) < sizeof base) memcpy(base, lang, (size_t)(dash - lang)), base[dash - lang] = 0;
    char *files[3] = {read_catalog(mod_dir, lang), dash ? read_catalog(mod_dir, base) : NULL,
                      strcmp(lang, "en") ? read_catalog(mod_dir, "en") : NULL};
    for (int i = 0; i < TEXTS; i++) {
        int found = 0;
        for (int f = 0; f < 3 && !found; f++)
            found = files[f] && catalog_text(files[f], mkwmp_str_key(kTexts[i]), g_text[i], sizeof g_text[i]);
        if (!found) snprintf(g_text[i], sizeof g_text[i], "%s", mkwmp_str_en(kTexts[i]));
    }
    for (int f = 0; f < 3; f++) free(files[f]);
}

// The language as a file name: the runtime's code ("pt-BR"), anything else is English.
static const char *lang_of(const MkwPage *page) {
    const char *l = page->language;
    size_t n = l ? strlen(l) : 0;
    if (!n || n >= sizeof g_lang) return "en";
    for (size_t i = 0; i < n; i++) {
        char c = l[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return "en";
    }
    return l;
}

MKW_PLUGIN_EXPORT void mkw_mod_page(const MkwPage *page) {
    if (!page || page->size < offsetof(MkwPage, separator) || !page->heading || !page->text || !page->note) return;
    const char *lang = lang_of(page);
    if (page->opened || strcmp(lang, g_lang)) {
        load_texts(page->mod_dir, lang);
        snprintf(g_lang, sizeof g_lang, "%s", lang);
    }
    page->heading(g_text[0]);
    page->text(g_text[1]);
    page->note(MKW_NOTE_INFO, g_text[2]);
}
