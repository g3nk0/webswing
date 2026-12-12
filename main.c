// CleanTube - client YouTube minimaliste pour Nintendo 3DS
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <setjmp.h>
#if __has_include(<jpeglib.h>)
#define USE_LIBJPEG 1
#include <jpeglib.h>
#else
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "stb_image.h"
#endif

#define TEX_W 512
#define TEX_H 256
#define MAXV 30
#define MAXPL 20
#define NSLOT 8
#define MAXJ (120 * 1024)
#define MAXA 8192
#define ROWH 40
#define LIST_Y 36
#define LIST_ROWS 4
#define CFG_PATH "sdmc:/3ds/cleantube.cfg"
#define TEX_FLAGS (GX_TRANSFER_FLIP_VERT(1) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) | \
    GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) | \
    GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

typedef struct { char id[16]; char title[110]; char ch[50]; int dur; } Vid;
typedef struct { char name[40]; int count; } Pl;
typedef struct { u32 bg, card, text, sub, accent, line; } Theme;
enum { S_HOME, S_SHORTS, S_SEARCH, S_LIB, S_SET, S_PLV, S_PICK, S_PLAYER };

static struct { char server[128]; char profile[32]; int dark; } cfg;
static Theme TH[2];
#define TC (TH[cfg.dark ? 1 : 0])

static Vid items[MAXV]; static int nitems = 0;
static Pl pls[MAXPL]; static int npls = 0;
static Vid cur; static int cur_idx = 0;
static int screen = S_HOME, prev_screen = S_HOME, sel = 0, top = 0;
static char query[64] = "", toast[64] = ""; static int toast_t = 0;
static const char* busy_msg = NULL;
static bool audio_ok = false, quit = false, liked = false;

// rendu
static C3D_RenderTarget *topT, *botT;
static C2D_TextBuf tbuf, mbuf;
static C3D_Tex topTex; static Tex3DS_SubTexture topSub; static C2D_Image topIm;
static u8* lin = NULL; static bool tex_ok = false;
static volatile bool img_ready = false; static volatile int img_w = 0, img_h = 0, img_kind = 0;
static char img_id[16] = "", tex_id[16] = ""; static int tex_kind = 0;

// lecture
static Thread vth = NULL, thth = NULL;
static volatile bool v_stop = false, v_paused = false, v_running = false, v_err = false, v_ended = false;
static volatile int v_frames = 0, v_t0 = 0, v_fps = 12, thumb_force = 0;
static char v_id[16];
static u8* aslot[NSLOT]; static ndspWaveBuf wbuf[NSLOT];
static char want_id[16] = "";
static bool seeking = false; static int seek_t = 0;

// tactile
static int tx, ty, ptx, pty, sx, sy, dragacc; static bool tmoved = false, tap = false;

static void init_theme(void) {
    TH[0] = (Theme){ C2D_Color32(246,247,249,255), C2D_Color32(255,255,255,255), C2D_Color32(24,24,28,255),
                     C2D_Color32(120,124,134,255), C2D_Color32(255,59,74,255), C2D_Color32(226,228,234,255) };
    TH[1] = (Theme){ C2D_Color32(15,15,18,255), C2D_Color32(30,30,36,255), C2D_Color32(240,240,244,255),
                     C2D_Color32(150,154,164,255), C2D_Color32(255,70,84,255), C2D_Color32(46,46,54,255) };
}
static void cfg_load(void) {
    snprintf(cfg.server, sizeof cfg.server, "http://192.168.1.10:8080");
    snprintf(cfg.profile, sizeof cfg.profile, "default"); cfg.dark = 1;
    FILE* f = fopen(CFG_PATH, "r");
    if (f) { fscanf(f, "%127s %31s %d", cfg.server, cfg.profile, &cfg.dark); fclose(f); }
}
static void cfg_save(void) {
    FILE* f = fopen(CFG_PATH, "w");
    if (f) { fprintf(f, "%s %s %d\n", cfg.server, cfg.profile, cfg.dark); fclose(f); }
}
static void set_toast(const char* s) { snprintf(toast, sizeof toast, "%s", s); toast_t = 120; }

static void enc(const char* s, char* o, size_t max) {
    static const char* hx = "0123456789ABCDEF"; size_t n = 0;
    for (; *s && n + 4 < max; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o[n++] = c;
        else { o[n++] = '%'; o[n++] = hx[c >> 4]; o[n++] = hx[c & 15]; }
    }
    o[n] = 0;
}
static void fmt_time(int s, char* o) {
    if (s < 0) s = 0;
    if (s >= 3600) sprintf(o, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    else sprintf(o, "%d:%02d", s / 60, s % 60);
}

// ---------- HTTP ----------
static u8* http_get(const char* url, u32* outsz) {
    httpcContext c;
    if (R_FAILED(httpcOpenContext(&c, HTTPC_METHOD_GET, url, 1))) return NULL;
    httpcSetSSLOpt(&c, SSLCOPT_DisableVerify);
    httpcAddRequestHeaderField(&c, "User-Agent", "CleanTube/1.0");
    u32 st = 0;
    if (R_FAILED(httpcBeginRequest(&c)) || R_FAILED(httpcGetResponseStatusCode(&c, &st)) || st != 200) {
        httpcCloseContext(&c); return NULL;
    }
    u32 cap = 0x4000, sz = 0; u8* buf = malloc(cap + 1);
    for (;;) {
        u32 got = 0;
        Result r = httpcDownloadData(&c, buf + sz, cap - sz, &got);
        sz += got;
        if (r == (Result)HTTPC_RESULTCODE_DOWNLOADPENDING) {
            if (sz >= cap) { if (cap >= (1u << 22)) break; cap *= 2; buf = realloc(buf, cap + 1); }
            continue;
        }
        if (R_FAILED(r)) { free(buf); httpcCloseContext(&c); return NULL; }
        break;
    }
    httpcCloseContext(&c);
    buf[sz] = 0; if (outsz) *outsz = sz;
    return buf;
}
static char* api(const char* path) {
    char pe[80], url[600]; enc(cfg.profile, pe, sizeof pe);
    snprintf(url, sizeof url, "%s%s&p=%s", cfg.server, path, pe);
    return (char*)http_get(url, NULL);
}
static bool read_exact(httpcContext* c, u8* dst, u32 n) {
    u32 done = 0;
    while (done < n) {
        u32 got = 0;
        Result r = httpcDownloadData(c, dst + done, n - done, &got);
        done += got;
        if (r == (Result)HTTPC_RESULTCODE_DOWNLOADPENDING) continue;
        if (R_FAILED(r) || done < n) return false;
    }
    return true;
}

// ---------- JPEG ----------
#ifdef USE_LIBJPEG
struct jerr { struct jpeg_error_mgr pub; jmp_buf jb; };
static void jerr_exit(j_common_ptr c) { longjmp(((struct jerr*)c->err)->jb, 1); }
static bool jpeg_to_abgr(const u8* d, unsigned long len, u8* dst, int stride, int* ow, int* oh) {
    struct jpeg_decompress_struct ci; struct jerr je;
    ci.err = jpeg_std_error(&je.pub); je.pub.error_exit = jerr_exit;
    if (setjmp(je.jb)) { jpeg_destroy_decompress(&ci); return false; }
    jpeg_create_decompress(&ci);
    jpeg_mem_src(&ci, d, len);
    jpeg_read_header(&ci, TRUE);
    ci.out_color_space = JCS_EXT_ABGR;
    jpeg_start_decompress(&ci);
    if (ci.output_width > TEX_W || ci.output_height > TEX_H) { jpeg_destroy_decompress(&ci); return false; }
    while (ci.output_scanline < ci.output_height) {
        JSAMPROW row = dst + (size_t)ci.output_scanline * stride;
        jpeg_read_scanlines(&ci, &row, 1);
    }
    *ow = ci.output_width; *oh = ci.output_height;
    jpeg_finish_decompress(&ci); jpeg_destroy_decompress(&ci);
    return true;
}
#else
static bool jpeg_to_abgr(const u8* d, unsigned long len, u8* dst, int stride, int* ow, int* oh) {
    int w, h, n;
    u8* px = stbi_load_from_memory(d, (int)len, &w, &h, &n, 4);
    if (!px) return false;
    if (w > TEX_W || h > TEX_H) { stbi_image_free(px); return false; }
    for (int y = 0; y < h; y++) {
        const u32* s = (const u32*)(px + (size_t)y * w * 4);
        u32* o = (u32*)(dst + (size_t)y * stride);
        for (int x = 0; x < w; x++) o[x] = __builtin_bswap32(s[x]); // RGBA -> ABGR
    }
    stbi_image_free(px);
    *ow = w; *oh = h;
    return true;
}
#endif

// ---------- Threads: miniatures ----------
static void thumb_thread(void* a) {
    char last[16] = "";
    while (!quit) {
        char id[16]; memcpy(id, want_id, 16); id[15] = 0;
        if (thumb_force) { last[0] = 0; thumb_force = 0; }
        if (id[0] && strcmp(id, last) && !v_running) {
            char url[600], pe[80]; enc(cfg.profile, pe, sizeof pe);
            snprintf(url, sizeof url, "%s/thumb?id=%s&p=%s", cfg.server, id, pe);
            u32 sz = 0; u8* d = http_get(url, &sz);
            if (d) {
                while (img_ready && !quit) svcSleepThread(2000000);
                int w, h;
                if (!quit && !v_running && !strcmp(id, want_id) && jpeg_to_abgr(d, sz, lin, TEX_W * 4, &w, &h)) {
                    img_w = w; img_h = h; img_kind = 1; memcpy(img_id, id, 16);
                    __sync_synchronize(); img_ready = true;
                }
                free(d);
            }
            memcpy(last, id, 16);
        } else svcSleepThread(30000000);
    }
}

// ---------- Thread: video + audio ----------
static void video_thread(void* a) {
    char url[300], pe[80]; enc(cfg.profile, pe, sizeof pe);
    snprintf(url, sizeof url, "%s/stream?id=%s&t=%d&fps=%d&p=%s", cfg.server, v_id, v_t0, v_fps, pe);
    httpcContext c;
    if (R_FAILED(httpcOpenContext(&c, HTTPC_METHOD_GET, url, 1))) { v_err = true; v_running = false; return; }
    httpcSetSSLOpt(&c, SSLCOPT_DisableVerify);
    u32 st = 0;
    if (R_FAILED(httpcBeginRequest(&c)) || R_FAILED(httpcGetResponseStatusCode(&c, &st)) || st != 200) {
        httpcCloseContext(&c); v_err = true; v_running = false; return;
    }
    char hb[16] = "";
    if (R_SUCCEEDED(httpcGetResponseHeader(&c, "X-Duration", hb, sizeof hb))) { int d = atoi(hb); if (d > 0) cur.dur = d; }
    if (audio_ok) {
        ndspChnReset(0);
        ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
        ndspChnSetRate(0, 22050.0f);
        ndspChnSetFormat(0, NDSP_FORMAT_MONO_PCM16);
        float mix[12] = {0}; mix[0] = 1.0f; mix[1] = 1.0f;
        ndspChnSetMix(0, mix);
        memset(wbuf, 0, sizeof wbuf);
    }
    u8* jb = malloc(MAXJ); int slot = 0; static u8 dummy[MAXA];
    while (!v_stop && jb) {
        if (v_paused) {
            if (audio_ok) ndspChnSetPaused(0, true);
            while (v_paused && !v_stop) svcSleepThread(20000000);
            if (audio_ok) ndspChnSetPaused(0, false);
            continue;
        }
        u32 h[2];
        if (!read_exact(&c, (u8*)h, 8)) break;
        if (h[0] > MAXJ || h[1] > MAXA) { v_err = true; break; }
        if (!read_exact(&c, jb, h[0])) break;
        u8* pcm = dummy;
        if (audio_ok) {
            while ((wbuf[slot].status == NDSP_WBUF_QUEUED || wbuf[slot].status == NDSP_WBUF_PLAYING) && !v_stop)
                svcSleepThread(2000000);
            if (v_stop) break;
            pcm = aslot[slot];
        }
        if (!read_exact(&c, pcm, h[1])) break;
        int queued = 0;
        if (audio_ok) {
            if (h[1] > 0) {
                ndspWaveBuf* w = &wbuf[slot];
                memset(w, 0, sizeof *w);
                w->data_vaddr = aslot[slot]; w->nsamples = h[1] / 2;
                DSP_FlushDataCache(aslot[slot], h[1]);
                ndspChnWaveBufAdd(0, w);
                slot = (slot + 1) % NSLOT;
            }
            for (int i = 0; i < NSLOT; i++)
                if (wbuf[i].status == NDSP_WBUF_QUEUED || wbuf[i].status == NDSP_WBUF_PLAYING) queued++;
        }
        // on saute le decodage si l'audio risque de manquer de donnees
        if (v_frames == 0 || !audio_ok || queued >= 2) {
            while (img_ready && !v_stop) svcSleepThread(1000000);
            int w, hh;
            if (!v_stop && jpeg_to_abgr(jb, h[0], lin, TEX_W * 4, &w, &hh)) {
                img_w = w; img_h = hh; img_kind = 2; img_id[0] = 0;
                __sync_synchronize(); img_ready = true;
            }
        }
        v_frames++;
        if (!audio_ok) svcSleepThread(1000000000LL / v_fps);
    }
    free(jb);
    if (audio_ok) ndspChnWaveBufClear(0);
    httpcCloseContext(&c);
    v_ended = !v_stop && !v_err;
    v_running = false;
}
static void play_stop(void) {
    if (vth) { v_stop = true; threadJoin(vth, U64_MAX); threadFree(vth); vth = NULL; }
    v_running = false; v_stop = false;
}
static void play_start(int t) {
    v_stop = false; v_paused = false; v_err = false; v_ended = false; v_frames = 0; v_t0 = t; v_running = true;
    snprintf(v_id, sizeof v_id, "%s", cur.id);
    s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    vth = threadCreate(video_thread, NULL, 128 * 1024, prio - 1, -2, false);
    if (!vth) { v_running = false; v_err = true; }
}
static void play_seek(int t) { play_stop(); if (t < 0) t = 0; play_start(t); }
static int cur_pos(void) {
    int p = v_t0 + (int)(v_frames / (float)v_fps);
    if (cur.dur > 0 && p > cur.dur) p = cur.dur;
    return p;
}
static void play_idx(int i) {
    if (i < 0 || i >= nitems) return;
    play_stop();
    cur_idx = i; cur = items[i];
    char p[64]; snprintf(p, sizeof p, "/liked?id=%s", cur.id);
    char* r = api(p); liked = r && r[0] == '1'; free(r);
    play_start(0);
    thumb_force = 1;
}
static void toggle_pause(void) {
    if (!v_running) { int t = cur_pos(); if (cur.dur > 0 && t >= cur.dur - 2) t = 0; play_seek(t); }
    else v_paused = !v_paused;
}

// ---------- Texte & formes ----------
static float text_w(const char* s, float sc) {
    C2D_Text t; C2D_TextBufClear(mbuf);
    C2D_TextParse(&t, mbuf, s); C2D_TextOptimize(&t);
    float w, h; C2D_TextGetDimensions(&t, sc, sc, &w, &h); return w;
}
static void txt(const char* s, float x, float y, float sc, u32 col, float maxw, float z, int center) {
    char b[170]; snprintf(b, sizeof b, "%s", s);
    float w = text_w(b, sc);
    if (maxw > 0 && w > maxw) {
        int n = (int)(strlen(b) * (maxw - 14) / w); if (n < 1) n = 1;
        while (n > 0 && (((unsigned char)b[n]) & 0xC0) == 0x80) n--;
        b[n] = 0; strcat(b, "...");
        w = text_w(b, sc);
    }
    if (center) x -= w / 2;
    C2D_Text t; C2D_TextParse(&t, tbuf, b); C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, z, sc, sc, col);
}
static void rect(float x, float y, float w, float h, u32 c, float z) { C2D_DrawRectSolid(x, y, z, w, h, c); }
static void rrect(float x, float y, float w, float h, float r, u32 c, float z) {
    if (h < 2 * r) r = h / 2; if (w < 2 * r) r = w / 2;
    C2D_DrawRectSolid(x + r, y, z, w - 2 * r, h, c);
    C2D_DrawRectSolid(x, y + r, z, w, h - 2 * r, c);
    C2D_DrawCircleSolid(x + r, y + r, z, r, c); C2D_DrawCircleSolid(x + w - r, y + r, z, r, c);
    C2D_DrawCircleSolid(x + r, y + h - r, z, r, c); C2D_DrawCircleSolid(x + w - r, y + h - r, z, r, c);
}

typedef void (*RowFn)(int, char*, size_t, char*, size_t);
static void row_vid(int i, char* t, size_t tn, char* s, size_t sn) {
    char d[16]; fmt_time(items[i].dur, d);
    snprintf(t, tn, "%s", items[i].title);
    snprintf(s, sn, "%s%s%s", items[i].ch, items[i].dur ? "  -  " : "", items[i].dur ? d : "");
}
static void row_lib(int i, char* t, size_t tn, char* s, size_t sn) {
    if (i == 0) { snprintf(t, tn, "Videos aimees"); snprintf(s, sn, "Ta bibliotheque de likes"); }
    else if (i <= npls) { snprintf(t, tn, "%s", pls[i - 1].name); snprintf(s, sn, "%d video(s)", pls[i - 1].count); }
    else { snprintf(t, tn, "+ Nouvelle playlist"); s[0] = 0; }
}
static void row_pick(int i, char* t, size_t tn, char* s, size_t sn) {
    if (i < npls) { snprintf(t, tn, "%s", pls[i].name); snprintf(s, sn, "%d video(s)", pls[i].count); }
    else { snprintf(t, tn, "+ Nouvelle playlist"); s[0] = 0; }
}
static void row_set(int i, char* t, size_t tn, char* s, size_t sn) {
    switch (i) {
        case 0: snprintf(t, tn, "Theme"); snprintf(s, sn, "%s (toucher pour changer)", cfg.dark ? "Sombre" : "Clair"); break;
        case 1: snprintf(t, tn, "Serveur"); snprintf(s, sn, "%s", cfg.server); break;
        case 2: snprintf(t, tn, "Compte / profil"); snprintf(s, sn, "%s  (cookies: page /admin du serveur)", cfg.profile); break;
        default: snprintf(t, tn, "Audio"); snprintf(s, sn, "%s", audio_ok ? "Actif" : "Inactif: dspfirm.cdc manquant"); break;
    }
}
static void draw_rows(int count, RowFn fn) {
    Theme* T = &TC;
    for (int r = 0; r < LIST_ROWS; r++) {
        int i = top + r; if (i >= count) break;
        float y = LIST_Y + r * ROWH; char t[120], s[100]; fn(i, t, sizeof t, s, sizeof s);
        if (i == sel) { rrect(8, y + 2, 300, ROWH - 4, 8, T->card, 0.2f); rrect(8, y + 9, 4, ROWH - 18, 2, T->accent, 0.3f); }
        txt(t, 20, y + 4, 0.5f, T->text, 284, 0.5f, 0);
        txt(s, 20, y + 23, 0.38f, T->sub, 284, 0.5f, 0);
    }
    if (count > LIST_ROWS) {
        float th = LIST_ROWS * ROWH, bh = th * LIST_ROWS / count;
        rrect(314, LIST_Y + th * top / count, 3, bh, 1.5f, T->line, 0.3f);
    }
}
static const char* TABS[5] = { "Accueil", "Shorts", "Recherche", "Biblio", "Reglages" };
static int tab_of(int s) { return s == S_PLV ? S_LIB : (s <= S_SET ? s : -1); }
static void draw_tabs(int active) {
    Theme* T = &TC;
    rect(0, 204, 320, 36, T->card, 0.1f); rect(0, 204, 320, 1, T->line, 0.2f);
    for (int i = 0; i < 5; i++) {
        u32 col = i == active ? T->accent : T->sub;
        txt(TABS[i], i * 64 + 32, 214, 0.42f, col, 62, 0.5f, 1);
        if (i == active) rrect(i * 64 + 22, 235, 20, 3, 1.5f, T->accent, 0.3f);
    }
}
static void draw_header(const char* title, bool pill) {
    Theme* T = &TC;
    if (pill) { rrect(10, 4, 300, 28, 14, T->card, 0.2f); txt(title, 24, 8, 0.5f, T->sub, 270, 0.5f, 0); }
    else txt(title, 14, 5, 0.65f, T->text, 292, 0.5f, 0);
}

// ---------- Rendu ----------
static void render(void) {
    Theme* T = &TC;
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TextBufClear(tbuf);
    C2D_TargetClear(topT, screen == S_PLAYER ? C2D_Color32(0, 0, 0, 255) : T->bg);
    C2D_SceneBegin(topT);
    bool listscr = screen == S_HOME || screen == S_SHORTS || screen == S_SEARCH || screen == S_PLV;
    if (screen == S_PLAYER) {
        if (tex_ok && tex_kind) {
            if (tex_kind == 1) C2D_DrawImageAt(topIm, 0, 7, 0.3f, NULL, 1.25f, 1.25f);
            else C2D_DrawImageAt(topIm, 0, 0, 0.3f, NULL, 1.0f, 1.0f);
        }
        if (v_err) txt("Lecture impossible - verifie le serveur", 200, 110, 0.5f, C2D_Color32(255,255,255,255), 380, 0.6f, 1);
        else if (v_running && v_frames == 0) txt("Chargement...", 200, 214, 0.45f, C2D_Color32(255,255,255,255), 380, 0.6f, 1);
    } else if (listscr && nitems > 0 && sel < nitems) {
        if (tex_ok && tex_kind == 1 && !strcmp(tex_id, items[sel].id)) C2D_DrawImageAt(topIm, 40, 12, 0.3f, NULL, 1.0f, 1.0f);
        else rrect(40, 12, 320, 180, 10, T->card, 0.2f);
        txt(items[sel].title, 200, 198, 0.52f, T->text, 380, 0.5f, 1);
        txt(items[sel].ch, 200, 219, 0.4f, T->sub, 380, 0.5f, 1);
    } else {
        float w1 = text_w("Clean", 1.0f), w2 = text_w("Tube", 1.0f), x = 200 - (w1 + w2) / 2;
        txt("Clean", x, 84, 1.0f, T->text, 0, 0.5f, 0);
        txt("Tube", x + w1, 84, 1.0f, T->accent, 0, 0.5f, 0);
        txt("YouTube, simplement.", 200, 130, 0.45f, T->sub, 0, 0.5f, 1);
    }

    C2D_TargetClear(botT, T->bg);
    C2D_SceneBegin(botT);
    switch (screen) {
    case S_HOME: draw_header("Accueil", false); draw_rows(nitems, row_vid); draw_tabs(0); break;
    case S_SHORTS: draw_header("Shorts", false); draw_rows(nitems, row_vid); draw_tabs(1); break;
    case S_SEARCH: draw_header(query[0] ? query : "Rechercher sur YouTube...", true); draw_rows(nitems, row_vid); draw_tabs(2); break;
    case S_PLV: draw_header("Playlist", false); draw_rows(nitems, row_vid); draw_tabs(3); break;
    case S_LIB: draw_header("Bibliotheque", false); draw_rows(npls + 2, row_lib); draw_tabs(3); break;
    case S_SET: draw_header("Reglages", false); draw_rows(4, row_set); draw_tabs(4); break;
    case S_PICK: draw_header("Ajouter a une playlist", false); draw_rows(npls + 1, row_pick);
        txt("B : retour", 160, 212, 0.42f, T->sub, 0, 0.5f, 1); break;
    case S_PLAYER: {
        txt(cur.title, 14, 8, 0.55f, T->text, 292, 0.5f, 0);
        txt(cur.ch, 14, 30, 0.42f, T->sub, 292, 0.5f, 0);
        int pos = seeking ? seek_t : cur_pos();
        float fr = cur.dur > 0 ? (float)pos / cur.dur : 0; if (fr > 1) fr = 1; if (fr < 0) fr = 0;
        rrect(24, 98, 272, 6, 3, T->line, 0.2f);
        rrect(24, 98, 272 * fr, 6, 3, T->accent, 0.3f);
        C2D_DrawCircleSolid(24 + 272 * fr, 101, 0.4f, 8, T->accent);
        char a[16], b[16]; fmt_time(pos, a); fmt_time(cur.dur, b);
        txt(a, 24, 110, 0.4f, T->sub, 0, 0.5f, 0);
        txt(cur.dur > 0 ? b : "--:--", 296 - text_w(cur.dur > 0 ? b : "--:--", 0.4f), 110, 0.4f, T->sub, 0, 0.5f, 0);
        C2D_DrawCircleSolid(60, 158, 0.2f, 22, T->card); txt("-10", 60, 148, 0.5f, T->text, 0, 0.5f, 1);
        C2D_DrawCircleSolid(260, 158, 0.2f, 22, T->card); txt("+10", 260, 148, 0.5f, T->text, 0, 0.5f, 1);
        C2D_DrawCircleSolid(160, 158, 0.2f, 30, T->accent);
        u32 wh = C2D_Color32(255, 255, 255, 255);
        if (v_running && !v_paused) { rect(150, 145, 7, 26, wh, 0.4f); rect(163, 145, 7, 26, wh, 0.4f); }
        else C2D_DrawTriangle(153, 143, wh, 153, 173, wh, 177, 158, wh, 0.4f);
        rrect(12, 200, 96, 32, 16, liked ? T->accent : T->card, 0.2f);
        txt("J'aime", 60, 207, 0.45f, liked ? C2D_Color32(255,255,255,255) : T->text, 0, 0.5f, 1);
        rrect(116, 200, 112, 32, 16, T->card, 0.2f); txt("+ Playlist", 172, 207, 0.45f, T->text, 0, 0.5f, 1);
        rrect(236, 200, 72, 32, 16, T->card, 0.2f); txt("Retour", 272, 207, 0.45f, T->text, 0, 0.5f, 1);
    } break;
    }
    if (screen != S_PLAYER && nitems == 0 && (screen <= S_SEARCH || screen == S_PLV) && !busy_msg)
        txt("Aucune video (verifie le serveur)", 160, 100, 0.45f, T->sub, 300, 0.5f, 1);
    if (toast_t > 0) { rrect(40, 172, 240, 24, 12, T->accent, 0.6f); txt(toast, 160, 175, 0.42f, C2D_Color32(255,255,255,255), 224, 0.7f, 1); }
    if (busy_msg) { rrect(80, 90, 160, 36, 18, T->accent, 0.6f); txt(busy_msg, 160, 98, 0.5f, C2D_Color32(255,255,255,255), 0, 0.7f, 1); }
    C3D_FrameEnd(0);
}

// ---------- Donnees ----------
static void parse_vids(char* s) {
    nitems = 0; char* line = s;
    while (line && *line && nitems < MAXV) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        char* f[4] = { 0 }; int k = 0; char* p = line;
        while (k < 4) { f[k++] = p; char* t = strchr(p, '\t'); if (!t) break; *t = 0; p = t + 1; }
        if (k == 4 && f[0][0]) {
            Vid* v = &items[nitems++];
            snprintf(v->id, sizeof v->id, "%s", f[0]); snprintf(v->title, sizeof v->title, "%s", f[1]);
            snprintf(v->ch, sizeof v->ch, "%s", f[2]); v->dur = atoi(f[3]);
        }
        line = nl ? nl + 1 : NULL;
    }
}
static void load_vids(const char* path) {
    busy_msg = "Chargement..."; render();
    char* r = api(path);
    busy_msg = NULL; sel = 0; top = 0; nitems = 0; thumb_force = 1;
    if (r) { parse_vids(r); free(r); } else set_toast("Serveur injoignable");
}
static void load_pls(void) {
    busy_msg = "Chargement..."; render();
    char* r = api("/playlists?a=1"); busy_msg = NULL; npls = 0;
    if (!r) { set_toast("Serveur injoignable"); return; }
    char* line = r;
    while (line && *line && npls < MAXPL) {
        char* nl = strchr(line, '\n'); if (nl) *nl = 0;
        char* t = strchr(line, '\t');
        if (t) { *t = 0; snprintf(pls[npls].name, sizeof pls[npls].name, "%s", line); pls[npls].count = atoi(t + 1); npls++; }
        line = nl ? nl + 1 : NULL;
    }
    free(r);
}
static bool ask_text(const char* hint, const char* init, char* out, int max) {
    SwkbdState s; swkbdInit(&s, SWKBD_TYPE_NORMAL, 2, max - 1);
    swkbdSetHintText(&s, hint); swkbdSetInitialText(&s, init);
    return swkbdInputText(&s, out, max) == SWKBD_BUTTON_CONFIRM;
}
static void do_search(void) {
    char q[64];
    if (!ask_text("Rechercher sur YouTube", query, q, sizeof q) || !q[0]) return;
    snprintf(query, sizeof query, "%s", q);
    char e[200], p[260]; enc(q, e, sizeof e); snprintf(p, sizeof p, "/search?q=%s", e); load_vids(p);
}
static void new_playlist(void) {
    char n[40];
    if (!ask_text("Nom de la playlist", "", n, sizeof n) || !n[0]) return;
    char e[130], p[200]; enc(n, e, sizeof e); snprintf(p, sizeof p, "/pnew?name=%s", e);
    char* r = api(p); free(r); load_pls();
}
static void enter(int s) {
    screen = s; sel = 0; top = 0;
    switch (s) {
    case S_HOME: load_vids("/home?a=1"); break;
    case S_SHORTS: load_vids("/shorts?a=1"); break;
    case S_SEARCH: nitems = 0; if (query[0]) { char e[200], p[260]; enc(query, e, sizeof e); snprintf(p, sizeof p, "/search?q=%s", e); load_vids(p); } else do_search(); break;
    case S_LIB: load_pls(); break;
    default: break;
    }
}
static void open_pl_videos(int i) { // i==0 : likes
    char p[200];
    if (i == 0) snprintf(p, sizeof p, "/likes?a=1");
    else { char e[130]; enc(pls[i - 1].name, e, sizeof e); snprintf(p, sizeof p, "/playlist?name=%s", e); }
    screen = S_PLV; load_vids(p);
}

// ---------- Entrees ----------
static void update_touch(u32 kd, u32 kh, u32 ku) {
    touchPosition p; tap = false;
    if (kd & KEY_TOUCH) { hidTouchRead(&p); sx = ptx = tx = p.px; sy = pty = ty = p.py; tmoved = false; dragacc = 0; }
    else if (kh & KEY_TOUCH) {
        hidTouchRead(&p); ptx = tx; pty = ty; tx = p.px; ty = p.py;
        if (abs(tx - sx) > 8 || abs(ty - sy) > 8) tmoved = true;
    }
    if ((ku & KEY_TOUCH) && !tmoved) tap = true;
}
static int list_input(u32 kd, u32 kh, int count) {
    int act = -1, maxtop = count > LIST_ROWS ? count - LIST_ROWS : 0;
    if ((kd & KEY_DOWN) && sel < count - 1) sel++;
    if ((kd & KEY_UP) && sel > 0) sel--;
    if (sel < top) top = sel;
    if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
    if ((kh & KEY_TOUCH) && tmoved && sy >= LIST_Y && sy < 204) {
        dragacc += pty - ty;
        while (dragacc >= ROWH) { top++; dragacc -= ROWH; }
        while (dragacc <= -ROWH) { top--; dragacc += ROWH; }
        if (top > maxtop) top = maxtop; if (top < 0) top = 0;
        if (sel < top) sel = top; if (sel >= top + LIST_ROWS) sel = top + LIST_ROWS - 1;
        if (sel >= count) sel = count - 1; if (sel < 0) sel = 0;
    }
    if (kd & KEY_A) act = sel < count ? sel : -1;
    if (tap && sy >= LIST_Y && sy < LIST_Y + LIST_ROWS * ROWH) {
        int i = top + (sy - LIST_Y) / ROWH; if (i < count) { sel = i; act = i; }
    }
    return act;
}
static void player_input(u32 kd, u32 kh, u32 ku) {
    if (kd & KEY_B) { play_stop(); screen = prev_screen; thumb_force = 1; return; }
    if (kd & KEY_A) toggle_pause();
    if (kd & (KEY_LEFT | KEY_L)) play_seek(cur_pos() - 10);
    if (kd & (KEY_RIGHT | KEY_R)) play_seek(cur_pos() + 10);
    if (kd & KEY_DOWN) { play_idx(cur_idx + 1); return; }
    if (kd & KEY_UP) { play_idx(cur_idx - 1); return; }
    bool dolike = (kd & KEY_Y) != 0;
    if ((kd & KEY_TOUCH) && cur.dur > 0 && sy >= 84 && sy <= 120 && sx >= 14 && sx <= 306) seeking = true;
    if (seeking && (kh & KEY_TOUCH)) {
        float f = (tx - 24) / 272.0f; if (f < 0) f = 0; if (f > 1) f = 1; seek_t = (int)(f * cur.dur);
    }
    if (seeking && (ku & KEY_TOUCH)) { seeking = false; play_seek(seek_t); return; }
    if (tap && !seeking) {
        if (sy >= 200 && sy <= 232) {
            if (sx >= 12 && sx <= 108) dolike = true;
            else if (sx >= 116 && sx <= 228) { load_pls(); screen = S_PICK; sel = 0; top = 0; return; }
            else if (sx >= 236) { play_stop(); screen = prev_screen; thumb_force = 1; return; }
        } else {
            int dx = sx - 160, dy = sy - 158;
            if (dx * dx + dy * dy <= 30 * 30) toggle_pause();
            dx = sx - 60; if (dx * dx + dy * dy <= 24 * 24) play_seek(cur_pos() - 10);
            dx = sx - 260; if (dx * dx + dy * dy <= 24 * 24) play_seek(cur_pos() + 10);
        }
    }
    if (dolike) {
        char p[64]; snprintf(p, sizeof p, "/like?id=%s", cur.id);
        char* r = api(p); if (r) { liked = r[0] == '1'; set_toast(liked ? "Ajoute aux j'aime" : "Retire des j'aime"); free(r); }
    }
}

int main(void) {
    osSetSpeedupEnable(true);
    gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(C2D_DEFAULT_MAX_OBJECTS); C2D_Prepare();
    topT = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT); botT = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    tbuf = C2D_TextBufNew(8192); mbuf = C2D_TextBufNew(512);
    init_theme(); cfg_load();
    httpcInit(0);
    audio_ok = R_SUCCEEDED(ndspInit());
    if (audio_ok) {
        ndspSetOutputMode(NDSP_OUTPUT_STEREO);
        for (int i = 0; i < NSLOT; i++) aslot[i] = linearAlloc(MAXA);
    }
    bool n3 = false; APT_CheckNew3DS(&n3); v_fps = n3 ? 20 : 12;
    lin = linearAlloc(TEX_W * TEX_H * 4);
    tex_ok = lin && C3D_TexInit(&topTex, TEX_W, TEX_H, GPU_RGBA8);
    if (tex_ok) {
        memset(lin, 0, TEX_W * TEX_H * 4);
        C3D_TexSetFilter(&topTex, GPU_LINEAR, GPU_NEAREST);
        topSub = (Tex3DS_SubTexture){ 400, 240, 0.0f, 1.0f - 240.0f / TEX_H, 400.0f / TEX_W, 1.0f }; 
        topIm.tex = &topTex; topIm.subtex = &topSub;
    }
    s32 prio = 0x30; svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    thth = threadCreate(thumb_thread, NULL, 128 * 1024, prio - 1, -2, false);

    enter(S_HOME);
    while (aptMainLoop()) {
        hidScanInput();
        u32 kd = hidKeysDown(), kh = hidKeysHeld(), ku = hidKeysUp();
        if (kd & KEY_START) break;
        update_touch(kd, kh, ku);
        if (toast_t > 0) toast_t--;

        if (screen == S_PLAYER) player_input(kd, kh, ku);
        else {
            int cur_tab = tab_of(screen);
            if (screen != S_PICK) {
                int nt = -1;
                if (tap && sy >= 204) { nt = sx / 64; if (nt > 4) nt = 4; }
                if (kd & KEY_R) nt = (cur_tab + 1) % 5;
                if (kd & KEY_L) nt = (cur_tab + 4) % 5;
                if (nt >= 0 && (nt != cur_tab || screen == S_PLV)) { enter(nt); goto frame; }
            }
            if (screen == S_SEARCH && ((tap && sy < LIST_Y) || (kd & KEY_Y))) do_search();
            int count = 0; RowFn fn = row_vid;
            switch (screen) {
                case S_LIB: count = npls + 2; break;
                case S_SET: count = 4; break;
                case S_PICK: count = npls + 1; break;
                default: count = nitems; break;
            }
            (void)fn;
            int act = list_input(kd, kh, count);
            switch (screen) {
            case S_HOME: case S_SHORTS: case S_SEARCH: case S_PLV:
                if (act >= 0) { prev_screen = screen; screen = S_PLAYER; play_idx(act); if (!v_running && !vth) screen = prev_screen; }
                if ((kd & KEY_B) && screen == S_PLV) enter(S_LIB);
                break;
            case S_LIB:
                if (act == 0 || (act > 0 && act <= npls)) open_pl_videos(act);
                else if (act == npls + 1) new_playlist();
                break;
            case S_PICK:
                if (act >= 0 && act < npls) {
                    char e[130], p[250], m[64]; enc(pls[act].name, e, sizeof e);
                    snprintf(p, sizeof p, "/padd?name=%s&id=%s", e, cur.id);
                    char* r = api(p); free(r);
                    snprintf(m, sizeof m, "Ajoute a %s", pls[act].name); set_toast(m); screen = S_PLAYER;
                } else if (act == npls) new_playlist();
                if (kd & KEY_B) screen = S_PLAYER;
                break;
            case S_SET:
                if (act == 0) { cfg.dark = !cfg.dark; cfg_save(); }
                else if (act == 1) { char b[128]; if (ask_text("http://IP-du-PC:8080", cfg.server, b, sizeof b) && b[0]) { snprintf(cfg.server, sizeof cfg.server, "%s", b); cfg_save(); } }
                else if (act == 2) { char b[32]; if (ask_text("Nom du profil", cfg.profile, b, sizeof b) && b[0]) { snprintf(cfg.profile, sizeof cfg.profile, "%s", b); cfg_save(); } }
                break;
            }
            // miniature demandee pour la video selectionnee
            const char* w = (screen <= S_SEARCH || screen == S_PLV) && sel < nitems && screen != S_LIB && screen != S_SET ? items[sel].id : "";
            if (strcmp(w, want_id)) snprintf(want_id, sizeof want_id, "%s", w);
        }
        if (screen == S_PLAYER) want_id[0] = 0;
    frame:
        if (img_ready && tex_ok) {
            __sync_synchronize();
            GSPGPU_FlushDataCache(lin, TEX_W * TEX_H * 4);
            C3D_SyncDisplayTransfer((u32*)lin, GX_BUFFER_DIM(TEX_W, TEX_H), (u32*)topTex.data, GX_BUFFER_DIM(TEX_W, TEX_H), TEX_FLAGS);
            topSub.width = img_w; topSub.height = img_h;
            topSub.right = (float)img_w / TEX_W; topSub.top = 1.0f - (float)img_h / TEX_H; topSub.bottom = 1.0f;
            tex_kind = img_kind; memcpy(tex_id, img_id, 16);
            img_ready = false;
        }
        render();
    }
    quit = true; play_stop();
    if (thth) { threadJoin(thth, U64_MAX); threadFree(thth); }
    if (audio_ok) { ndspExit(); }
    if (lin) linearFree(lin);
    httpcExit(); C2D_Fini(); C3D_Fini(); gfxExit();
    return 0;
}
