// WebSwing 3DS v5 - Backflip complet (L & saut), Swing stylisé, Menu Titre UI, Smartphone Photo & Appels (Voiture / Backrooms)
#include <3ds.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define W 400
#define H 240
#define NEAR 0.3f
#define FOCAL 230.0f
#define TANX 0.8696f
#define TANY 0.5217f
#define INVLENX 0.7546f
#define INVLENY 0.8866f
#define PI 3.14159265f
#define FOG0 70.0f
#define FOG1 300.0f
#define HZR 205
#define HZG 226
#define HZB 248

typedef struct { float x, y, z; } V3;

static u8 *fb;
static float zbuf[W * H];
static u8 skyCol[H * 3];
static float animT = 0;

// États du jeu
typedef enum { STATE_TITLE, STATE_PLAYING, STATE_PAUSED, STATE_WARDROBE } GameState;
static GameState gameState = STATE_TITLE;
static int titleSel = 0; // 0: Jouer, 1: Tenues, 2: Quitter
static int pauseSel = 0; // 0: Reprendre, 1: Écran titre
static int phoneOpen = 0; // 0: Fermé, 1: Ouvert
static int phoneApp = 0;  // 0: Accueil, 1: Appareil photo, 2: Appels, 3: Infos/Galerie

// États spéciaux (Voiture de Maman, Backrooms de Papa, Photo)
static int inBackrooms = 0;
static int hasCar = 0;
static int drivingCar = 0;
static V3 playerCarPos = {0, 0, 0};
static float playerCarYaw = 0.0f;
static float playerCarSpeed = 0.0f;

static float photoFlashT = 0.0f;
static int photoCount = 0;
static u8 lastPhoto[64 * 48 * 3];
static int hasLastPhoto = 0;
static char callStatusMsg[32] = "";
static float callMsgTimer = 0.0f;

static V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static V3 add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static V3 sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static V3 mul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static V3 norm(V3 a) {
    float l = sqrtf(dot(a, a));
    if (l < 1e-6f) return v3(0, 0, 1);
    return mul(a, 1.0f / l);
}

static void buildSky(void) {
    for (int y = 0; y < H; y++) {
        float t = y / 135.0f;
        if (t > 1) t = 1;
        u8 *p = skyCol + (H - 1 - y) * 3;
        p[0] = (u8)(235 + (HZB - 235) * t);
        p[1] = (u8)(155 + (HZG - 155) * t);
        p[2] = (u8)(95 + (HZR - 95) * t);
    }
}

// ---------- Camera ----------
static V3 camPos, camR, camU, camF;

static V3 toView(V3 p) {
    V3 d = sub(p, camPos);
    return v3(dot(d, camR), dot(d, camU), dot(d, camF));
}

static int visible(float x0, float y0, float z0, float x1, float y1, float z1, float far) {
    float hx = (x1 - x0) * 0.5f, hy = (y1 - y0) * 0.5f, hz = (z1 - z0) * 0.5f;
    float rad = sqrtf(hx * hx + hy * hy + hz * hz);
    float dx = x0 + hx - camPos.x, dy = y0 + hy - camPos.y, dz = z0 + hz - camPos.z;
    float vx = dx * camR.x + dy * camR.y + dz * camR.z;
    float vy = dx * camU.x + dy * camU.y + dz * camU.z;
    float vz = dx * camF.x + dy * camF.y + dz * camF.z;
    if (vz + rad < NEAR) return 0;
    if (vz - rad > far) return 0;
    if ((vx - TANX * vz) * INVLENX > rad) return 0;
    if ((-vx - TANX * vz) * INVLENX > rad) return 0;
    if ((vy - TANY * vz) * INVLENY > rad) return 0;
    if ((-vy - TANY * vz) * INVLENY > rad) return 0;
    return 1;
}

// ---------- Rasterisation ----------
static void raster(float x0, float y0, float z0, float x1, float y1, float z1,
                   float x2, float y2, float z2, u8 r, u8 g, u8 b) {
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabsf(area) < 1e-3f) return;

    float fx0 = fminf(x0, fminf(x1, x2)), fx1 = fmaxf(x0, fmaxf(x1, x2));
    float fy0 = fminf(y0, fminf(y1, y2)), fy1 = fmaxf(y0, fmaxf(y1, y2));
    if (fx1 < 0 || fy1 < 0 || fx0 > W - 1 || fy0 > H - 1) return;
    int minx = fx0 < 0 ? 0 : (int)fx0;
    int miny = fy0 < 0 ? 0 : (int)fy0;
    int maxx = fx1 > W - 1 ? W - 1 : (int)fx1;
    int maxy = fy1 > H - 1 ? H - 1 : (int)fy1;
    if (minx > maxx || miny > maxy) return;

    float inv = 1.0f / area;
    float d0 = -(y2 - y1) * inv, d1 = -(y0 - y2) * inv, d2 = -(y1 - y0) * inv;
    float dz = d0 * z0 + d1 * z1 + d2 * z2;
    float px0 = minx + 0.5f;
    float span = (float)(maxx - minx);

    for (int y = miny; y <= maxy; y++) {
        float py = y + 0.5f;
        float w0 = ((x2 - x1) * (py - y1) - (y2 - y1) * (px0 - x1)) * inv;
        float w1 = ((x0 - x2) * (py - y2) - (y0 - y2) * (px0 - x2)) * inv;
        float w2 = ((x1 - x0) * (py - y0) - (y1 - y0) * (px0 - x0)) * inv;
        float xs = 0, xe = span, t;
        if (d0 > 1e-9f) { t = -w0 / d0; if (t > xs) xs = t; }
        else if (d0 < -1e-9f) { t = -w0 / d0; if (t < xe) xe = t; }
        else if (w0 < 0) continue;
        if (d1 > 1e-9f) { t = -w1 / d1; if (t > xs) xs = t; }
        else if (d1 < -1e-9f) { t = -w1 / d1; if (t < xe) xe = t; }
        else if (w1 < 0) continue;
        if (d2 > 1e-9f) { t = -w2 / d2; if (t > xs) xs = t; }
        else if (d2 < -1e-9f) { t = -w2 / d2; if (t < xe) xe = t; }
        else if (w2 < 0) continue;
        if (xe < -0.001f) continue;
        int i0 = (int)(xs + 0.998f);
        int i1 = (int)(xe + 0.001f);
        if (i1 > maxx - minx) i1 = maxx - minx;
        if (i0 > i1) continue;
        float z = w0 * z0 + w1 * z1 + w2 * z2 + dz * i0;
        int idx = (minx + i0) * H + (H - 1 - y);
        for (int i = i0; i <= i1; i++) {
            if (z > zbuf[idx]) {
                zbuf[idx] = z;
                u8 *p = fb + idx * 3;
                p[0] = b; p[1] = g; p[2] = r;
            }
            z += dz;
            idx += H;
        }
    }
}

static void drawPoly(const V3 *in, int n, u8 r, u8 g, u8 b) {
    V3 out[8];
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = in[i], c = in[(i + 1) % n];
        int ain = a.z >= NEAR, cin = c.z >= NEAR;
        if (ain) out[m++] = a;
        if (ain != cin) {
            float t = (NEAR - a.z) / (c.z - a.z);
            out[m++] = v3(a.x + (c.x - a.x) * t, a.y + (c.y - a.y) * t, NEAR);
        }
    }
    if (m < 3) return;
    float sx[8], sy[8], iz[8], zs = 0;
    for (int i = 0; i < m; i++) {
        iz[i] = 1.0f / out[i].z;
        sx[i] = W / 2 + out[i].x * iz[i] * FOCAL;
        sy[i] = H / 2 - out[i].y * iz[i] * FOCAL;
        zs += out[i].z;
    }
    float f = (zs / m - (inBackrooms ? 18.0f : FOG0)) * (1.0f / ((inBackrooms ? 95.0f : FOG1) - (inBackrooms ? 18.0f : FOG0)));
    if (f > 0) {
        if (f > 1) f = 1;
        u8 fr = inBackrooms ? 95 : HZR;
        u8 fg = inBackrooms ? 88 : HZG;
        u8 fb_c = inBackrooms ? 42 : HZB;
        r = (u8)(r + (fr - (int)r) * f);
        g = (u8)(g + (fg - (int)g) * f);
        b = (u8)(b + (fb_c - (int)b) * f);
    }
    for (int i = 1; i < m - 1; i++)
        raster(sx[0], sy[0], iz[0], sx[i], sy[i], iz[i], sx[i + 1], sy[i + 1], iz[i + 1], r, g, b);
}

static const int FACE[6][4] = {{2, 3, 7, 6}, {0, 1, 5, 4}, {1, 3, 7, 5},
                               {0, 2, 6, 4}, {4, 5, 7, 6}, {0, 1, 3, 2}};
static const float SHADE[6] = {1.0f, 0.45f, 0.8f, 0.62f, 0.72f, 0.9f};

static void boxView(const V3 *c, u8 r, u8 g, u8 b) {
    int bh = 1, br = 1, bl = 1, ba = 1, bb = 1;
    V3 ctr = v3(0, 0, 0);
    for (int i = 0; i < 8; i++) {
        if (c[i].z >= NEAR) bh = 0;
        if (c[i].x <= c[i].z * TANX) br = 0;
        if (c[i].x >= -c[i].z * TANX) bl = 0;
        if (c[i].y <= c[i].z * TANY) ba = 0;
        if (c[i].y >= -c[i].z * TANY) bb = 0;
        ctr = add(ctr, c[i]);
    }
    if (bh | br | bl | ba | bb) return;
    ctr = mul(ctr, 0.125f);
    for (int f = 0; f < 6; f++) {
        V3 q[4] = {c[FACE[f][0]], c[FACE[f][1]], c[FACE[f][2]], c[FACE[f][3]]};
        V3 fc = mul(add(add(q[0], q[1]), add(q[2], q[3])), 0.25f);
        if (dot(sub(fc, ctr), fc) >= 0) continue;
        float s = SHADE[f];
        drawPoly(q, 4, (u8)(r * s), (u8)(g * s), (u8)(b * s));
    }
}

static void box(float x0, float y0, float z0, float x1, float y1, float z1, u8 r, u8 g, u8 b) {
    V3 c[8];
    for (int i = 0; i < 8; i++)
        c[i] = toView(v3((i & 1) ? x1 : x0, (i & 2) ? y1 : y0, (i & 4) ? z1 : z0));
    boxView(c, r, g, b);
}

static void flatQuad(float x0, float z0, float x1, float z1, float y, u8 r, u8 g, u8 b) {
    V3 q[4] = {toView(v3(x0, y, z0)), toView(v3(x1, y, z0)),
               toView(v3(x1, y, z1)), toView(v3(x0, y, z1))};
    drawPoly(q, 4, r, g, b);
}

static void wquad(int alongX, float plane, float a0, float a1, float y0, float y1, u8 r, u8 g, u8 b) {
    V3 q[4];
    if (alongX) {
        q[0] = toView(v3(a0, y0, plane)); q[1] = toView(v3(a1, y0, plane));
        q[2] = toView(v3(a1, y1, plane)); q[3] = toView(v3(a0, y1, plane));
    } else {
        q[0] = toView(v3(plane, y0, a0)); q[1] = toView(v3(plane, y0, a1));
        q[2] = toView(v3(plane, y1, a1)); q[3] = toView(v3(plane, y1, a0));
    }
    drawPoly(q, 4, r, g, b);
}

static void putpx(int x, int y, u8 r, u8 g, u8 b) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    u8 *p = fb + (x * H + (H - 1 - y)) * 3;
    p[0] = b; p[1] = g; p[2] = r;
}

static void line2d(int x0, int y0, int x1, int y1, u8 r, u8 g, u8 b) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int i = 0; i < 2000; i++) {
        putpx(x0, y0, r, g, b);
        putpx(x0 + 1, y0, r, g, b);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void line3d(V3 a, V3 b, u8 r, u8 g, u8 bl) {
    V3 va = toView(a), vb = toView(b);
    if (va.z < NEAR && vb.z < NEAR) return;
    if (va.z < NEAR) { float t = (NEAR - va.z) / (vb.z - va.z); va = v3(va.x + (vb.x - va.x) * t, va.y + (vb.y - va.y) * t, NEAR); }
    if (vb.z < NEAR) { float t = (NEAR - vb.z) / (va.z - vb.z); vb = v3(vb.x + (va.x - vb.x) * t, vb.y + (va.y - vb.y) * t, NEAR); }
    int x0 = (int)(W / 2 + va.x / va.z * FOCAL), y0 = (int)(H / 2 - va.y / va.z * FOCAL);
    int x1 = (int)(W / 2 + vb.x / vb.z * FOCAL), y1 = (int)(H / 2 - vb.y / vb.z * FOCAL);
    if (abs(x0) > 3000 || abs(y0) > 3000 || abs(x1) > 3000 || abs(y1) > 3000) return;
    line2d(x0, y0, x1, y1, r, g, bl);
}

// ---------- Monde ----------
#define GRID 3
#define SP 50.0f
#define LIM 185.0f
#define SIDEW 0.15f
#define LK_X0 84.0f
#define LK_X1 166.0f
#define LK_Z0 -166.0f
#define LK_Z1 -84.0f
#define LK_FLOOR -1.6f
typedef struct { float x0, z0, x1, z1, h; u8 r, g, b, roof, win; } Building;
typedef struct { float x, z; u8 type, v; } Prop;
typedef struct { float lane, t, spd; u8 axis, r, g, b; } Car;
typedef struct { float x, z, w, h; } FarB;
#define MAXB 64
#define MAXP 256
#define NCAR 16
#define NFAR 28
static Building bld[MAXB];
static Prop props[MAXP];
static Car cars[NCAR];
static FarB fars[NFAR];
static u8 cellType[2 * GRID + 1][2 * GRID + 1];
static int nbld = 0, nprops = 0;
static int inLake(float x, float z) { return !inBackrooms && x > LK_X0 && x < LK_X1 && z > LK_Z0 && z < LK_Z1; }

static u32 rng = 2463534242u;
static u32 rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static u32 hash3(u32 a, u32 b, u32 c) {
    u32 h = a * 73856093u ^ b * 19349663u ^ c * 83492791u;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
    return h;
}

static void addBld(float x0, float z0, float x1, float z1, float h, u8 r, u8 g, u8 b, u8 roof, u8 win) {
    if (nbld >= MAXB) return;
    Building *q = &bld[nbld++];
    q->x0 = x0; q->z0 = z0; q->x1 = x1; q->z1 = z1; q->h = h;
    q->r = r; q->g = g; q->b = b; q->roof = roof; q->win = win;
}
static void addProp(float x, float z, u8 type) {
    if (nprops >= MAXP) return;
    Prop *p = &props[nprops++];
    p->x = x; p->z = z; p->type = type; p->v = (u8)(rnd() % 3);
}

static void buildCity(void) {
    static const u8 pal[6][3] = {{150, 70, 70}, {70, 95, 150}, {120, 120, 130},
                                 {190, 160, 100}, {90, 130, 110}, {160, 110, 150}};
    nbld = 0; nprops = 0;
    for (int i = -GRID; i <= GRID; i++) {
        for (int j = -GRID; j <= GRID; j++) {
            float cx = i * SP, cz = j * SP;
            int lake = (i >= 2 && j <= -2);
            int plaza = (i == 0 && j == 0);
            int park = !plaza && !lake && (rnd() % 7 == 0);
            cellType[i + GRID][j + GRID] = lake ? 3 : (plaza ? 2 : (park ? 1 : 0));
            if (lake) continue;
            if (plaza) {
                addBld(cx - 4.5f, cz - 4.5f, cx + 4.5f, cz + 4.5f, 1.1f, 170, 170, 178, 255, 0);
                addBld(cx - 0.7f, cz - 0.7f, cx + 0.7f, cz + 0.7f, 3.6f, 200, 200, 208, 255, 0);
                for (int k = 0; k < 4; k++) {
                    addProp(cx + ((k & 1) ? 11.0f : -11.0f), cz + ((k & 2) ? 11.0f : -11.0f), 0);
                    addProp(cx + ((k & 1) ? 13.5f : -13.5f), cz + ((k & 2) ? 2.0f : -2.0f), 0);
                }
            } else if (park) {
                for (int k = 0; k < 6; k++)
                    addProp(cx + ((int)(rnd() % 240) - 120) * 0.1f, cz + ((int)(rnd() % 240) - 120) * 0.1f, 0);
            } else {
                float hx = 11.0f + (rnd() % 5), hz = 11.0f + (rnd() % 5);
                float h = 14.0f + (rnd() % 7) * 8.0f;
                int c = rnd() % 6;
                addBld(cx - hx, cz - hz, cx + hx, cz + hz, h, pal[c][0], pal[c][1], pal[c][2], rnd() % 3, 1);
            }
            addProp(cx + 16.2f, cz + 16.2f, 1);
            addProp(cx - 16.2f, cz - 16.2f, 1);
        }
    }
    addBld(LK_X0 - 8.0f, (LK_Z0 + LK_Z1) * 0.5f - 1.5f, LK_X0 + 28.0f, (LK_Z0 + LK_Z1) * 0.5f + 1.5f, 0.3f, 150, 110, 70, 255, 0);
    static const u8 cc[6][3] = {{200, 40, 40}, {40, 90, 200}, {230, 200, 50}, {235, 235, 235}, {40, 40, 45}, {50, 150, 90}};
    for (int k = 0; k < NCAR; k++) {
        Car *c = &cars[k];
        c->axis = (u8)(k & 1);
        int ri;
        do { ri = (int)(rnd() % (2 * GRID + 2)) - GRID - 1; }
        while ((c->axis == 1 && ri == 2) || (c->axis == 0 && ri == -3));
        float dir = (rnd() & 2) ? 1.0f : -1.0f;
        c->lane = ri * SP + 25.0f + dir * 4.0f;
        c->spd = dir * (10.0f + (rnd() % 10));
        c->t = (float)(rnd() % 340) - 170.0f;
        int q = rnd() % 6;
        c->r = cc[q][0]; c->g = cc[q][1]; c->b = cc[q][2];
    }
    for (int k = 0; k < NFAR; k++) {
        float a = k * (2.0f * PI / NFAR) + (rnd() % 100) * 0.001f;
        float rad = 205.0f + (rnd() % 45);
        fars[k].x = cosf(a) * rad; fars[k].z = sinf(a) * rad;
        fars[k].w = 12.0f + (rnd() % 14); fars[k].h = 40.0f + (rnd() % 90);
    }
}

static void updateCars(float dt) {
    for (int k = 0; k < NCAR; k++) {
        Car *c = &cars[k];
        c->t += c->spd * dt;
        if (c->t > 175) c->t = -175;
        if (c->t < -175) c->t = 175;
    }
}

static void facade(const Building *b, int idx, int alongX, float plane, float sgn, float a0, float a1) {
    float p = plane + sgn * 0.06f;
    wquad(alongX, p, a0 + 1.5f, a1 - 1.5f, 0.3f, 3.6f, 55, 85, 115);
    wquad(alongX, p, a0 + 1.0f, a1 - 1.0f, 3.6f, 4.6f,
          (u8)(120 + (idx * 53) % 120), (u8)(80 + (idx * 97) % 120), (u8)(80 + (idx * 29) % 120));
    int cols = (int)((a1 - a0 - 2.0f) / 4.0f);
    int rows = (int)((b->h - 6.0f) / 4.0f);
    float off = a0 + ((a1 - a0) - cols * 4.0f) * 0.5f + 0.9f;
    for (int r = 0; r < rows; r++) {
        float y0 = 6.0f + r * 4.0f;
        for (int c = 0; c < cols; c++) {
            u32 h = hash3((u32)idx, (u32)(c + 31 * r), (u32)(alongX * 2 + (sgn > 0)));
            int k = h % 7;
            u8 wr, wg, wb;
            if (k < 2) { wr = 240; wg = 215; wb = 120; }
            else if (k < 4) { wr = 90; wg = 125; wb = 165; }
            else { wr = 38; wg = 55; wb = 85; }
            float x = off + c * 4.0f;
            wquad(alongX, p, x, x + 2.2f, y0, y0 + 2.4f, wr, wg, wb);
        }
    }
}

static void drawBuilding(const Building *b, int idx) {
    if (!visible(b->x0, 0, b->z0, b->x1, b->h + 10, b->z1, 330)) return;
    box(b->x0, SIDEW, b->z0, b->x1, b->h, b->z1, b->r, b->g, b->b);
    if (!b->win) return;
    float cx = (b->x0 + b->x1) * 0.5f, cz = (b->z0 + b->z1) * 0.5f;
    float dx = camPos.x - cx, dz = camPos.z - cz;
    float d2 = dx * dx + dz * dz;
    if (d2 > 150.0f * 150.0f) return;
    float h = b->h;
    u8 pr = (u8)(b->r * 0.7f), pg = (u8)(b->g * 0.7f), pb = (u8)(b->b * 0.7f);
    box(b->x0, h, b->z0, b->x1, h + 0.8f, b->z0 + 0.7f, pr, pg, pb);
    box(b->x0, h, b->z1 - 0.7f, b->x1, h + 0.8f, b->z1, pr, pg, pb);
    box(b->x0, h, b->z0, b->x0 + 0.7f, h + 0.8f, b->z1, pr, pg, pb);
    box(b->x1 - 0.7f, h, b->z0, b->x1, h + 0.8f, b->z1, pr, pg, pb);
    if (b->roof == 1) {
        box(cx - 1.6f, h, cz - 1.6f, cx + 1.6f, h + 1.0f, cz + 1.6f, 110, 110, 115);
        box(cx - 1.9f, h + 1.0f, cz - 1.9f, cx + 1.9f, h + 3.6f, cz + 1.9f, 150, 110, 80);
    } else if (b->roof == 2) {
        box(cx - 0.15f, h, cz - 0.15f, cx + 0.15f, h + 9.0f, cz + 0.15f, 180, 180, 185);
        box(cx - 0.3f, h + 9.0f, cz - 0.3f, cx + 0.3f, h + 9.6f, cz + 0.3f, 255, 60, 60);
    } else {
        box(cx - 4.0f, h, cz - 3.0f, cx - 1.5f, h + 1.4f, cz - 1.0f, 150, 150, 155);
        box(cx + 2.0f, h, cz + 1.0f, cx + 5.0f, h + 1.6f, cz + 3.0f, 140, 140, 150);
    }
    if (d2 > 70.0f * 70.0f) return;
    if (camPos.z < b->z0) facade(b, idx, 1, b->z0, -1.0f, b->x0, b->x1);
    if (camPos.z > b->z1) facade(b, idx, 1, b->z1, 1.0f, b->x0, b->x1);
    if (camPos.x < b->x0) facade(b, idx, 0, b->x0, -1.0f, b->z0, b->z1);
    if (camPos.x > b->x1) facade(b, idx, 0, b->x1, 1.0f, b->z0, b->z1);
}

static void drawProp(const Prop *p) {
    float x = p->x, z = p->z;
    if (!visible(x - 3, 0, z - 3, x + 3, 8, z + 3, 260)) return;
    if (p->type == 0) {
        static const u8 gr[3][3] = {{55, 130, 60}, {70, 150, 70}, {45, 115, 70}};
        const u8 *g = gr[p->v];
        box(x - 0.3f, SIDEW, z - 0.3f, x + 0.3f, 2.6f, z + 0.3f, 95, 65, 40);
        box(x - 1.8f, 2.4f, z - 1.8f, x + 1.8f, 5.0f, z + 1.8f, g[0], g[1], g[2]);
        box(x - 1.1f, 5.0f, z - 1.1f, x + 1.1f, 6.4f, z + 1.1f, (u8)(g[0] + 20), (u8)(g[1] + 20), g[2]);
    } else {
        box(x - 0.12f, SIDEW, z - 0.12f, x + 0.12f, 6.5f, z + 0.12f, 60, 60, 65);
        box(x - 0.45f, 6.5f, z - 0.45f, x + 0.45f, 6.9f, z + 0.45f, 255, 240, 170);
    }
}

static void drawCar(const Car *c) {
    float x, z, lx, lz;
    if (c->axis == 0) { x = c->t; z = c->lane; lx = 2.1f; lz = 1.0f; }
    else { x = c->lane; z = c->t; lx = 1.0f; lz = 2.1f; }
    if (!visible(x - lx, 0, z - lz, x + lx, 2.2f, z + lz, 200)) return;
    box(x - lx * 0.95f, 0.1f, z - lz * 0.95f, x + lx * 0.95f, 0.5f, z + lz * 0.95f, 25, 25, 30);
    box(x - lx, 0.5f, z - lz, x + lx, 1.3f, z + lz, c->r, c->g, c->b);
    float cxh = c->axis == 0 ? lx * 0.5f : lx * 0.85f;
    float czh = c->axis == 0 ? lz * 0.85f : lz * 0.5f;
    box(x - cxh, 1.3f, z - czh, x + cxh, 2.0f, z + czh, 150, 190, 215);
}

// Voiture de Maman (orientable et conduisible)
static void drawOrientedBox(V3 center, float yawAng, float hx, float hy, float hz, u8 r, u8 g, u8 b) {
    float s = sinf(yawAng), c = cosf(yawAng);
    V3 corners[8];
    for (int i = 0; i < 8; i++) {
        float lx = (i & 1) ? hx : -hx;
        float ly = (i & 2) ? hy : -hy;
        float lz = (i & 4) ? hz : -hz;
        float wx = center.x + lx * c + lz * s;
        float wy = center.y + ly;
        float wz = center.z - lx * s + lz * c;
        corners[i] = toView(v3(wx, wy, wz));
    }
    boxView(corners, r, g, b);
}

static void drawPlayerCar(void) {
    if (!hasCar || inBackrooms) return;
    if (!visible(playerCarPos.x - 3.0f, playerCarPos.y, playerCarPos.z - 3.0f,
                 playerCarPos.x + 3.0f, playerCarPos.y + 3.0f, playerCarPos.z + 3.0f, 220)) return;
    float y0 = playerCarPos.y;
    float s = sinf(playerCarYaw), c = cosf(playerCarYaw);
    // Châssis bas / roues
    drawOrientedBox(v3(playerCarPos.x, y0 + 0.35f, playerCarPos.z), playerCarYaw, 1.05f, 0.25f, 2.15f, 25, 25, 30);
    // Carrosserie sportive rouge vif
    drawOrientedBox(v3(playerCarPos.x, y0 + 0.85f, playerCarPos.z), playerCarYaw, 1.12f, 0.35f, 2.25f, 225, 35, 55);
    // Habitacle / vitres
    drawOrientedBox(v3(playerCarPos.x - s * 0.2f, y0 + 1.45f, playerCarPos.z - c * 0.2f), playerCarYaw, 0.92f, 0.32f, 1.15f, 160, 210, 240);
    // Phares avant
    drawOrientedBox(v3(playerCarPos.x + s * 2.22f, y0 + 0.85f, playerCarPos.z + c * 2.22f), playerCarYaw, 0.85f, 0.12f, 0.08f, 255, 245, 160);
    // Feux arrière
    drawOrientedBox(v3(playerCarPos.x - s * 2.22f, y0 + 0.85f, playerCarPos.z - c * 2.22f), playerCarYaw, 0.85f, 0.12f, 0.08f, 255, 40, 40);
}

static void drawDashes(void) {
    for (int r = -GRID - 1; r <= GRID; r++) {
        float c = r * SP + 25.0f;
        for (int axis = 0; axis < 2; axis++) {
            float cross = axis == 0 ? camPos.z : camPos.x;
            if (fabsf(c - cross) > 80.0f) continue;
            float along = axis == 0 ? camPos.x : camPos.z;
            float start = floorf(along / 10.0f) * 10.0f - 60.0f;
            for (int k = 0; k < 14; k++) {
                float t = start + k * 10.0f;
                if (t < -190 || t > 190) continue;
                float m = fmodf(t - 25.0f + 100.0f * SP, SP);
                float dd = m < SP - m ? m : SP - m;
                if (dd < 10.0f) continue;
                if (axis == 0) flatQuad(t - 2.0f, c - 0.25f, t + 2.0f, c + 0.25f, 0.06f, 230, 220, 120);
                else flatQuad(c - 0.25f, t - 2.0f, c + 0.25f, t + 2.0f, 0.06f, 230, 220, 120);
            }
        }
    }
}

static void drawLake(void) {
    if (!visible(LK_X0 - 4, -1, LK_Z0 - 4, LK_X1 + 4, 1, LK_Z1 + 4, 340)) return;
    flatQuad(LK_X0 - 3, LK_Z0 - 3, LK_X1 + 3, LK_Z0, 0.04f, 215, 195, 140);
    flatQuad(LK_X0 - 3, LK_Z1, LK_X1 + 3, LK_Z1 + 3, 0.04f, 215, 195, 140);
    flatQuad(LK_X0 - 3, LK_Z0, LK_X0, LK_Z1, 0.04f, 215, 195, 140);
    flatQuad(LK_X1, LK_Z0, LK_X1 + 3, LK_Z1, 0.04f, 215, 195, 140);
    float sx = (LK_X1 - LK_X0) / 4.0f, sz = (LK_Z1 - LK_Z0) / 4.0f;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            float x0 = LK_X0 + i * sx, z0 = LK_Z0 + j * sz;
            if (!visible(x0, 0, z0, x0 + sx, 0.2f, z0 + sz, 340)) continue;
            int alt = (i + j) & 1;
            flatQuad(x0, z0, x0 + sx, z0 + sz, 0.12f, alt ? 50 : 44, alt ? 122 : 114, alt ? 196 : 188);
        }
    float dx = camPos.x - (LK_X0 + LK_X1) * 0.5f, dz = camPos.z - (LK_Z0 + LK_Z1) * 0.5f;
    if (dx * dx + dz * dz < 130.0f * 130.0f) {
        for (int k = 0; k < 22; k++) {
            u32 h = hash3((u32)k, 7u, 9u);
            float x = LK_X0 + 3.0f + (h % 76), z = LK_Z0 + 3.0f + ((h >> 8) % 76);
            float w = 1.5f + (float)((h >> 16) % 3), off = sinf(animT * 1.3f + k) * 0.8f;
            flatQuad(x + off, z, x + off + w, z + 0.3f, 0.13f, 150, 198, 238);
        }
    }
}

// ---------- Monde des Backrooms (Appel à Papa) ----------
static void drawBackroomsWorld(void) {
    const float cell = 14.0f;
    int ci = (int)floorf(camPos.x / cell);
    int cj = (int)floorf(camPos.z / cell);
    for (int i = ci - 5; i <= ci + 5; i++) {
        for (int j = cj - 5; j <= cj + 5; j++) {
            float x0 = i * cell, z0 = j * cell;
            float x1 = x0 + cell, z1 = z0 + cell;
            if (!visible(x0, 0, z0, x1, 6.2f, z1, 95.0f)) continue;
            // Moquette humide jaune-brun
            int alt = (i + j) & 1;
            flatQuad(x0, z0, x1, z1, 0.0f, alt ? 156 : 146, alt ? 142 : 132, alt ? 68 : 62);
            // Plafond dalles acoustiques + néon grésillant
            flatQuad(x0, z0, x1, z1, 6.0f, 195, 188, 130);
            float flicker = (hash3((u32)i, (u32)j, (u32)(animT * 12.0f)) % 10 == 0) ? 0.55f : 1.0f;
            flatQuad(x0 + 5.2f, z0 + 4.0f, x1 - 5.2f, z1 - 4.0f, 5.96f,
                     (u8)(255 * flicker), (u8)(250 * flicker), (u8)(215 * flicker));

            u32 h = hash3((u32)(i + 1000), (u32)(j + 1000), 42u);
            // Murs labyrinthe papier peint jaune
            if ((h & 3) == 0 && !(i == 0 && j == 0)) {
                box(x0 + 2.0f, 0.0f, z0 + 6.3f, x1 - 2.0f, 6.0f, z0 + 7.7f, 212, 196, 98);
                box(x0 + 2.0f, 0.0f, z0 + 6.25f, x1 - 2.0f, 0.35f, z0 + 7.75f, 115, 92, 54);
            } else if ((h & 3) == 1 && !(i == 0 && j == 0)) {
                box(x0 + 6.3f, 0.0f, z0 + 2.0f, x0 + 7.7f, 6.0f, z1 - 2.0f, 205, 189, 92);
                box(x0 + 6.25f, 0.0f, z0 + 2.0f, x0 + 7.75f, 0.35f, z1 - 2.0f, 115, 92, 54);
            } else if ((h & 7) == 2) {
                // Pilier central
                box(x0 + 5.8f, 0.0f, z0 + 5.8f, x0 + 8.2f, 6.0f, z0 + 8.2f, 198, 182, 88);
            }
        }
    }
}

static void drawWorld(void) {
    if (inBackrooms) {
        drawBackroomsWorld();
        return;
    }
    for (int i = -GRID - 2; i <= GRID + 2; i++)
        for (int j = -GRID - 2; j <= GRID + 2; j++) {
            float x0 = i * SP - 25.0f, z0 = j * SP - 25.0f;
            if (!visible(x0, 0, z0, x0 + SP, 0.1f, z0 + SP, 340)) continue;
            flatQuad(x0, z0, x0 + SP, z0 + SP, 0.0f, 58, 58, 64);
        }
    for (int i = -GRID; i <= GRID; i++)
        for (int j = -GRID; j <= GRID; j++) {
            float cx = i * SP, cz = j * SP;
            if (!visible(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 330)) continue;
            int t = cellType[i + GRID][j + GRID];
            if (t == 3) continue;
            if (t == 1) box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 70, 140, 75);
            else if (t == 2) box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 195, 185, 160);
            else box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 150, 150, 150);
        }
    drawDashes();
    drawLake();
    for (int i = 0; i < nbld; i++) drawBuilding(&bld[i], i);
    flatQuad(-3.7f, -3.7f, 3.7f, 3.7f, 1.12f, 70, 140, 210);
    for (int i = 0; i < nprops; i++) drawProp(&props[i]);
    for (int i = 0; i < NCAR; i++) drawCar(&cars[i]);
    drawPlayerCar();
    for (int i = 0; i < NFAR; i++) {
        FarB *f = &fars[i];
        if (!visible(f->x - f->w, 0, f->z - f->w, f->x + f->w, f->h, f->z + f->w, 450)) continue;
        box(f->x - f->w * 0.5f, 0, f->z - f->w * 0.5f, f->x + f->w * 0.5f, f->h, f->z + f->w * 0.5f, 100, 110, 140);
    }
}

// ---------- Joueur : physique ----------
static V3 pos, vel, prevPos, anchor, handPos, camSmooth, bF, bR;
static int onGround = 1, wasGround = 1, swinging = 0, inWater = 0;
static float ropeLen = 0, yaw = 0, bodyYaw = 0, walkPh = 0, landT = 0, impact = 0;
static float chainCD = 0, swingT = 0;
static V3 chainDir;
static int swingChain = 0;
static float camDist = 12.0f, camElev = 3.5f;

// Variables pour le Backflip complet (jusqu'au bout = 2*PI radians)
static float flipTimer = 0.0f;
static int isDoingFlip = 0;
static int flipFromL = 0;

static float wrapPi(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static float sidewalkH(float x, float z) {
    if (inBackrooms) return 0.0f;
    float gi = floorf(x / SP + 0.5f), gj = floorf(z / SP + 0.5f);
    if (gi < -GRID || gi > GRID || gj < -GRID || gj > GRID) return 0.0f;
    if (cellType[(int)gi + GRID][(int)gj + GRID] == 3) return 0.0f;
    float fx = x - gi * SP, fz = z - gj * SP;
    return (fabsf(fx) < 17.0f && fabsf(fz) < 17.0f) ? SIDEW : 0.0f;
}

static float groundAt(float x, float z, float y) {
    if (inBackrooms) return 0.0f;
    float g = sidewalkH(x, z);
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (x > b->x0 && x < b->x1 && z > b->z0 && z < b->z1 && b->h <= y + 0.5f && b->h > g) g = b->h;
    }
    return g;
}

static V3 pickAnchor(V3 hand, V3 d) {
    if (inBackrooms) {
        return add(hand, add(mul(d, 7.0f), v3(0, 4.1f - hand.y, 0)));
    }
    float best = 1e9f;
    V3 res = add(hand, add(mul(d, 9.0f), v3(0, 15.0f, 0)));
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (!b->win || b->h < hand.y + 6.0f) continue;
        float tx = hand.x + d.x * 20.0f, tz = hand.z + d.z * 20.0f;
        float px = fminf(fmaxf(tx, b->x0), b->x1), pz = fminf(fmaxf(tz, b->z0), b->z1);
        float dx = px - hand.x, dz = pz - hand.z;
        float hd = sqrtf(dx * dx + dz * dz);
        if (hd < 6.0f || hd > 45.0f) continue;
        if ((dx * d.x + dz * d.z) / hd < 0.75f) continue;
        float dy = b->h - hand.y;
        if (dy > 40.0f) continue;
        float score = hd + dy * 0.5f;
        if (score < best) { best = score; res = v3(px, b->h, pz); }
    }
    return res;
}

static void collide(void) {
    const float r = 0.5f;
    onGround = 0;
    if (inBackrooms) {
        // Collisions avec les murs et piliers des Backrooms
        const float cell = 14.0f;
        int ci = (int)floorf(pos.x / cell);
        int cj = (int)floorf(pos.z / cell);
        for (int i = ci - 1; i <= ci + 1; i++) {
            for (int j = cj - 1; j <= cj + 1; j++) {
                float x0 = i * cell, z0 = j * cell, x1 = x0 + cell, z1 = z0 + cell;
                u32 h = hash3((u32)(i + 1000), (u32)(j + 1000), 42u);
                float bx0 = 0, bz0 = 0, bx1 = 0, bz1 = 0;
                int hasWall = 0;
                if ((h & 3) == 0 && !(i == 0 && j == 0)) {
                    bx0 = x0 + 2.0f; bz0 = z0 + 6.3f; bx1 = x1 - 2.0f; bz1 = z0 + 7.7f; hasWall = 1;
                } else if ((h & 3) == 1 && !(i == 0 && j == 0)) {
                    bx0 = x0 + 6.3f; bz0 = z0 + 2.0f; bx1 = x0 + 7.7f; bz1 = z1 - 2.0f; hasWall = 1;
                } else if ((h & 7) == 2) {
                    bx0 = x0 + 5.8f; bz0 = z0 + 5.8f; bx1 = x0 + 8.2f; bz1 = z0 + 8.2f; hasWall = 1;
                }
                if (hasWall && pos.x + r > bx0 && pos.x - r < bx1 && pos.z + r > bz0 && pos.z - r < bz1) {
                    float pl = pos.x + r - bx0, pr = bx1 - (pos.x - r);
                    float pf = pos.z + r - bz0, pb = bz1 - (pos.z - r);
                    float m = fminf(fminf(pl, pr), fminf(pf, pb));
                    if (m == pl) { pos.x -= pl; if (vel.x > 0) vel.x = 0; }
                    else if (m == pr) { pos.x += pr; if (vel.x < 0) vel.x = 0; }
                    else if (m == pf) { pos.z -= pf; if (vel.z > 0) vel.z = 0; }
                    else { pos.z += pb; if (vel.z < 0) vel.z = 0; }
                }
            }
        }
        if (pos.y > 4.2f) { pos.y = 4.2f; if (vel.y > 0) vel.y = 0; }
        if (pos.y <= 0.0f) {
            pos.y = 0.0f;
            if (vel.y < 0) { impact = vel.y; vel.y = 0; }
            onGround = 1;
            if (!flipFromL) isDoingFlip = 0;
        }
        return;
    }

    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (pos.x + r > b->x0 && pos.x - r < b->x1 && pos.z + r > b->z0 && pos.z - r < b->z1 && pos.y < b->h) {
            if (prevPos.y >= b->h - 0.3f) {
                pos.y = b->h;
                if (vel.y < 0) { impact = vel.y; vel.y = 0; }
                onGround = 1;
                if (!flipFromL) isDoingFlip = 0;
            } else {
                float pl = pos.x + r - b->x0, pr = b->x1 - (pos.x - r);
                float pf = pos.z + r - b->z0, pb = b->z1 - (pos.z - r);
                float m = fminf(fminf(pl, pr), fminf(pf, pb));
                if (m == pl) { pos.x -= pl; if (vel.x > 0) vel.x = 0; }
                else if (m == pr) { pos.x += pr; if (vel.x < 0) vel.x = 0; }
                else if (m == pf) { pos.z -= pf; if (vel.z > 0) vel.z = 0; }
                else { pos.z += pb; if (vel.z < 0) vel.z = 0; }
            }
        }
    }
    float fl = inLake(pos.x, pos.z) ? LK_FLOOR : sidewalkH(pos.x, pos.z);
    if (pos.y <= fl) {
        pos.y = fl;
        if (vel.y < 0) { impact = vel.y; vel.y = 0; }
        onGround = 1;
        if (!flipFromL) isDoingFlip = 0;
    } else if (!onGround && pos.y - fl < 0.2f && vel.y <= 0 && !swinging) {
        pos.y = fl; vel.y = 0; onGround = 1;
        if (!flipFromL) isDoingFlip = 0;
    }
    if (pos.x > LIM) pos.x = LIM;
    if (pos.x < -LIM) pos.x = -LIM;
    if (pos.z > LIM) pos.z = LIM;
    if (pos.z < -LIM) pos.z = -LIM;
}

static float roofAhead(V3 hand, V3 d) {
    float m = 0;
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (!b->win) continue;
        float rx = (b->x0 + b->x1) * 0.5f - hand.x, rz = (b->z0 + b->z1) * 0.5f - hand.z;
        float along = rx * d.x + rz * d.z, lat = fabsf(rx * d.z - rz * d.x);
        if (along > 0 && along < 45.0f && lat < 22.0f && b->h > m) m = b->h;
    }
    return m;
}

static V3 aimDir(V3 dir, float mag, V3 fallback) {
    float hv = sqrtf(vel.x * vel.x + vel.z * vel.z);
    if (mag > 0.3f) return norm(dir);
    if (hv > 3.0f) return norm(v3(vel.x, 0, vel.z));
    return fallback;
}

static void startBackflip(int fromL) {
    isDoingFlip = 1;
    flipTimer = 0.0f;
    flipFromL = fromL;
    if (onGround) {
        vel.y = 14.5f;
        onGround = 0;
        // Impulsion légère vers l'arrière pour un vrai backflip acrobatique
        vel.x -= sinf(bodyYaw) * 4.5f;
        vel.z -= cosf(bodyYaw) * 4.5f;
    } else if (vel.y < 6.0f) {
        vel.y = 7.5f;
    }
}

static void fireWeb(V3 d, int chain) {
    V3 hand = add(pos, v3(0, 1.7f, 0));
    if (onGround) { vel.y = 9.0f; onGround = 0; }
    else if (chain && pos.y < 4.0f && vel.y < 9.0f) vel.y = 9.0f;
    if (chain) {
        float dv = inBackrooms ? (4.1f - hand.y) : fmaxf(16.0f, fminf(50.0f, roofAhead(hand, d) - hand.y + 6.0f));
        anchor = add(hand, add(mul(d, 10.0f), v3(0, dv, 0)));
    } else {
        anchor = pickAnchor(hand, d);
    }
    V3 df = sub(hand, anchor);
    ropeLen = sqrtf(dot(df, df));
    vel = add(vel, mul(d, chain ? 4.5f : 5.5f));
    swinging = 1;
    swingT = 0;
    swingChain = chain;
    chainDir = d;
    chainCD = 0;
    isDoingFlip = 0; // On passe en pose de balancement stylée
}

static void update(float dt, u32 down, u32 held) {
    if (photoFlashT > 0.0f) { photoFlashT -= dt * 3.5f; if (photoFlashT < 0) photoFlashT = 0; }
    if (callMsgTimer > 0.0f) { callMsgTimer -= dt; if (callMsgTimer <= 0) callStatusMsg[0] = '\0'; }

    // Gestion entrée / sortie de la voiture de Maman (Touche B)
    if (hasCar && !inBackrooms && (down & KEY_B)) {
        if (drivingCar) {
            drivingCar = 0;
            pos = add(playerCarPos, v3(cosf(playerCarYaw) * 2.2f, 0.2f, -sinf(playerCarYaw) * 2.2f));
            vel = v3(0, 0, 0);
            playerCarSpeed = 0.0f;
        } else {
            float dx = pos.x - playerCarPos.x, dz = pos.z - playerCarPos.z;
            if (dx * dx + dz * dz < 22.0f) {
                drivingCar = 1;
                swinging = 0;
                isDoingFlip = 0;
                bodyYaw = playerCarYaw;
                yaw = playerCarYaw;
            }
        }
    }

    // Mode conduite de voiture
    if (drivingCar) {
        circlePosition cp;
        hidCircleRead(&cp);
        float steer = abs(cp.dx) > 15 ? cp.dx / 156.0f : 0.0f;
        float throttle = 0.0f;
        if (held & KEY_A) throttle += 1.0f;
        if (held & KEY_Y) throttle -= 0.7f;
        if (abs(cp.dy) > 25 && throttle == 0.0f) throttle = cp.dy / 156.0f;

        playerCarSpeed += throttle * 26.0f * dt;
        playerCarSpeed *= expf(-1.6f * dt);
        if (playerCarSpeed > 34.0f) playerCarSpeed = 34.0f;
        if (playerCarSpeed < -14.0f) playerCarSpeed = -14.0f;

        if (fabsf(playerCarSpeed) > 0.4f) {
            float dirSign = playerCarSpeed >= 0 ? 1.0f : -1.0f;
            playerCarYaw += steer * dirSign * 2.3f * dt;
        }

        float nx = playerCarPos.x + sinf(playerCarYaw) * playerCarSpeed * dt;
        float nz = playerCarPos.z + cosf(playerCarYaw) * playerCarSpeed * dt;
        // Collision simple bâtiments pour la voiture
        int blocked = 0;
        for (int i = 0; i < nbld; i++) {
            const Building *b = &bld[i];
            if (nx + 1.4f > b->x0 && nx - 1.4f < b->x1 && nz + 1.4f > b->z0 && nz - 1.4f < b->z1) {
                blocked = 1; break;
            }
        }
        if (!blocked && nx > -LIM && nx < LIM && nz > -LIM && nz < LIM) {
            playerCarPos.x = nx;
            playerCarPos.z = nz;
        } else {
            playerCarSpeed = -playerCarSpeed * 0.3f;
        }
        playerCarPos.y = sidewalkH(playerCarPos.x, playerCarPos.z);

        pos = playerCarPos;
        vel = v3(sinf(playerCarYaw) * playerCarSpeed, 0, cosf(playerCarYaw) * playerCarSpeed);
        bodyYaw = playerCarYaw;
        yaw += wrapPi(playerCarYaw - yaw) * fminf(1.0f, 6.0f * dt);
        animT += dt;
        updateCars(dt);
        return;
    }

    int camInput = 0;
    if (held & KEY_DRIGHT) { yaw += 2.2f * dt; camInput = 1; }
    if (held & KEY_DLEFT) { yaw -= 2.2f * dt; camInput = 1; }
    if (held & KEY_DUP) camElev += 5.0f * dt;
    if (held & KEY_DDOWN) camElev -= 5.0f * dt;
    if (camElev < 0.8f) camElev = 0.8f;
    if (camElev > (inBackrooms ? 3.5f : 14.0f)) camElev = inBackrooms ? 3.5f : 14.0f;
    circlePosition cs;
    hidCstickRead(&cs);
    if (abs(cs.dx) > 20) { yaw += cs.dx / 156.0f * 2.6f * dt; camInput = 1; }

    // Bouton L : recentre la caméra ET déclenche un backflip complet sur pression !
    if (down & KEY_L) {
        if (!swinging && !inWater) {
            startBackflip(1);
        }
    }
    if (held & KEY_L) yaw += wrapPi(bodyYaw - yaw) * fminf(1.0f, 6.0f * dt);

    V3 fwd = v3(sinf(yaw), 0, cosf(yaw));
    V3 right = v3(cosf(yaw), 0, -sinf(yaw));
    circlePosition cp;
    hidCircleRead(&cp);
    float sx = abs(cp.dx) > 15 ? cp.dx / 156.0f : 0;
    float sy = abs(cp.dy) > 15 ? cp.dy / 156.0f : 0;
    V3 dir = add(mul(fwd, sy), mul(right, sx));
    float mag = sqrtf(dot(dir, dir));
    if (mag > 1) dir = mul(dir, 1.0f / mag);

    int chain = (held & KEY_Y) != 0;
    int wasSwing = swinging, noBoost = 0;
    inWater = inLake(pos.x, pos.z) && pos.y < 0.9f && !swinging && groundAt(pos.x, pos.z, pos.y) < 0.2f;

    if (down & KEY_A) {
        if (onGround) {
            vel.y = 15.0f;
            onGround = 0;
            startBackflip(0);
        } else if (swinging) {
            swinging = 0;
            vel.y += 10.5f;
            noBoost = 1;
            startBackflip(0); // Backflip stylé en lâchant la toile avec A !
        } else if (inWater) {
            vel.y = 13.0f;
        }
        chainCD = 0;
    }
    if (down & (KEY_R | KEY_Y)) fireWeb(aimDir(dir, mag, fwd), (down & KEY_Y) != 0);

    if (!(held & (KEY_R | KEY_Y))) { swinging = 0; chainCD = 0; }
    if (swinging) swingT += dt;

    if (swinging && chain) {
        V3 hand = add(pos, v3(0, 1.7f, 0));
        float fd = (hand.x - anchor.x) * chainDir.x + (hand.z - anchor.z) * chainDir.z;
        float vf = vel.x * chainDir.x + vel.z * chainDir.z;
        if (swingT > 0.35f && (fd > 0.55f * ropeLen || (fd > 0.2f * ropeLen && vf < 4.0f) || swingT > 1.6f)) {
            swinging = 0; noBoost = 1; chainCD = 0.09f; vel.y += 2.0f;
        }
    }
    if (chainCD > 0) {
        if (!chain) chainCD = 0;
        else {
            chainCD -= dt;
            if (chainCD <= 0) fireWeb(aimDir(dir, mag, chainDir), 1);
        }
    }
    if (swinging && chain && !camInput) yaw += wrapPi(bodyYaw - yaw) * fminf(1.0f, 1.2f * dt);
    if (wasSwing && !swinging && !noBoost && vel.y > 0) vel.y += 3.5f;

    if (inWater) {
        float a = 20.0f * dt;
        vel.x += fmaxf(-a, fminf(a, dir.x * 7.0f - vel.x));
        vel.z += fmaxf(-a, fminf(a, dir.z * 7.0f - vel.z));
        vel.y += ((-1.0f - pos.y) * 34.0f - vel.y * 6.0f) * dt;
    } else if (onGround && !swinging) {
        float a = (mag > 0.05f ? 70.0f : 50.0f) * dt;
        vel.x += fmaxf(-a, fminf(a, dir.x * 11.0f - vel.x));
        vel.z += fmaxf(-a, fminf(a, dir.z * 11.0f - vel.z));
        vel.y -= 34.0f * dt;
    } else {
        float a = swinging ? 24.0f : 14.0f;
        vel.x += dir.x * a * dt;
        vel.z += dir.z * a * dt;
        vel.y -= 34.0f * dt;
    }
    float hs = sqrtf(vel.x * vel.x + vel.z * vel.z);
    if (hs > 42) { vel.x *= 42 / hs; vel.z *= 42 / hs; }

    prevPos = pos;
    pos = add(pos, mul(vel, dt));
    if (swinging) {
        ropeLen = fmaxf(8.0f, ropeLen - 5.0f * dt);
        V3 hand = add(pos, v3(0, 1.7f, 0));
        V3 d = sub(hand, anchor);
        float dist = sqrtf(dot(d, d));
        if (dist > ropeLen) {
            V3 n = mul(d, 1.0f / dist);
            pos = sub(pos, mul(n, dist - ropeLen));
            float vn = dot(vel, n);
            if (vn > 0) vel = sub(vel, mul(n, vn));
        }
    }
    impact = 0;
    collide();

    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    animT += dt;
    if (isDoingFlip) {
        // Rotation complète 360° (2*PI) fluide jusqu'au bout !
        flipTimer += dt * 7.2f;
        if (flipTimer >= 2.0f * PI) {
            flipTimer = 0.0f;
            isDoingFlip = 0;
            flipFromL = 0;
        }
    }
    if (onGround && !swinging) walkPh += hsp * 1.5f * dt;
    landT -= 4.0f * dt;
    if (landT < 0) landT = 0;
    if (onGround && !wasGround && impact < -6.0f) landT = fminf(1.0f, -impact / 22.0f);
    wasGround = onGround;
    int turn = 0;
    float tgt = bodyYaw;
    if (hsp > 1.2f) { tgt = atan2f(vel.x, vel.z); turn = 1; }
    else if (mag > 0.2f) { tgt = atan2f(dir.x, dir.z); turn = 1; }
    if (turn) bodyYaw += wrapPi(tgt - bodyYaw) * fminf(1.0f, 14.0f * dt);
    updateCars(dt);
}

// ---------- Tenues ----------
typedef struct { const char *name; u8 suit[3], legs[3], acc[3], boot[3], head[3], eye[3]; } Outfit;
#define NOUT 8
static const Outfit OUTFITS[NOUT] = {
    {"CLASSIQUE", {30, 130, 190}, {25, 40, 90},   {245, 205, 40},  {200, 45, 45},  {30, 35, 70},   {250, 250, 250}},
    {"NUIT NEON", {30, 30, 38},   {20, 20, 26},   {0, 230, 255},   {255, 40, 170}, {18, 18, 24},   {0, 230, 255}},
    {"FLAMME",    {200, 70, 30},  {60, 30, 25},   {255, 210, 60},  {40, 40, 45},   {50, 25, 20},   {255, 240, 200}},
    {"FORET",     {40, 120, 70},  {30, 60, 45},   {230, 200, 90},  {110, 75, 45},  {25, 50, 40},   {255, 255, 230}},
    {"GLACE",     {200, 225, 245},{110, 150, 200},{80, 170, 255},  {240, 240, 250},{90, 120, 170}, {20, 40, 90}},
    {"VIOLET",    {110, 60, 170}, {50, 30, 90},   {255, 120, 200}, {30, 20, 50},   {40, 25, 70},   {255, 255, 255}},
    {"SOLAIRE",   {240, 190, 40}, {160, 90, 30},  {255, 255, 255}, {120, 60, 30},  {120, 70, 30},  {255, 255, 255}},
    {"CARBONE",   {70, 75, 85},   {35, 38, 45},   {230, 60, 60},   {20, 20, 22},   {30, 32, 38},   {255, 80, 80}},
};
static int curOutfit = 0;
static const Outfit *ot = &OUTFITS[0];
#define C_SUIT ot->suit[0], ot->suit[1], ot->suit[2]
#define C_LEGS ot->legs[0], ot->legs[1], ot->legs[2]
#define C_ACC  ot->acc[0], ot->acc[1], ot->acc[2]
#define C_BOOT ot->boot[0], ot->boot[1], ot->boot[2]
#define C_HEAD ot->head[0], ot->head[1], ot->head[2]
#define C_EYE  ot->eye[0], ot->eye[1], ot->eye[2]

// ---------- Joueur : squelette anime (Rotation complète 3D pour backflip + swing stylisé) ----------
static float pRotX = 0.0f;
static V3 pPivot = {0, 0, 0};

static V3 rotBody(V3 p) {
    if (fabsf(pRotX) < 1e-4f) return p;
    V3 rel = sub(p, pPivot);
    float fwd = dot(rel, bF);
    float side = dot(rel, bR);
    float up = rel.y;
    float c = cosf(pRotX), s = sinf(pRotX);
    // Rotation arrière autour de l'axe latéral bR (tête en arrière puis pieds par-dessus)
    float nfwd = fwd * c - up * s;
    float nup = fwd * s + up * c;
    return add(pPivot, add(mul(bF, nfwd), add(mul(bR, side), v3(0, nup, 0))));
}

static void limb(V3 o, V3 d, float len, float w, u8 r, u8 g, u8 b) {
    V3 c1 = cross(d, bF), c2 = cross(d, bR);
    V3 u = dot(c1, c1) > dot(c2, c2) ? norm(c1) : norm(c2);
    V3 v = cross(d, u);
    u = mul(u, w); v = mul(v, w);
    V3 e = mul(d, len), c[8];
    for (int i = 0; i < 8; i++) {
        V3 p = add(o, mul(u, (i & 1) ? 1.0f : -1.0f));
        p = add(p, mul(v, (i & 2) ? 1.0f : -1.0f));
        if (i & 4) p = add(p, e);
        c[i] = toView(rotBody(p));
    }
    boxView(c, r, g, b);
}

static V3 dirA(float a, float side) {
    return norm(v3(bF.x * sinf(a) + bR.x * side, -cosf(a), bF.z * sinf(a) + bR.z * side));
}

static void drawLeg(V3 hip, float sgn, float a, float kb, float spl) {
    V3 o = add(hip, mul(bR, sgn * 0.19f));
    V3 d1 = dirA(a, sgn * spl);
    limb(o, d1, 0.5f, 0.16f, C_LEGS);
    V3 k = add(o, mul(d1, 0.5f));
    V3 d2 = dirA(a - kb, sgn * spl * 0.5f);
    limb(k, d2, 0.5f, 0.14f, C_LEGS);
    V3 ank = add(k, mul(d2, 0.5f));
    limb(add(add(ank, mul(bF, -0.1f)), v3(0, -0.05f, 0)), bF, 0.4f, 0.1f, C_BOOT);
}

static V3 drawArmDir(V3 sh, V3 d1, V3 d2) {
    limb(sh, d1, 0.45f, 0.12f, C_SUIT);
    V3 e = add(sh, mul(d1, 0.45f));
    limb(e, d2, 0.42f, 0.10f, C_SUIT);
    V3 h = add(e, mul(d2, 0.42f));
    limb(h, d2, 0.12f, 0.11f, C_ACC);
    return rotBody(add(h, mul(d2, 0.12f)));
}

static void drawPlayer(void) {
    if (drivingCar) return; // Le joueur est au volant de la voiture
    float s = sinf(bodyYaw), c = cosf(bodyYaw);
    bF = v3(s, 0, c); bR = v3(c, 0, -s);
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    int mode = (swinging || chainCD > 0) ? 3 : (inWater ? 4 : (onGround ? 0 : (vel.y > 0.5f ? 1 : 2)));
    float amp = fminf(1.0f, hsp / 9.0f);
    float lean = 0.05f + amp * 0.28f;
    float aL = 0, aR = 0, kL = 0, kR = 0, sL = 0.04f, sR = 0.04f;
    float uL = 0, uR = 0, eL = 0.25f, eR = 0.25f, pL = 0.12f, pR = 0.12f;
    float hipH = 1.0f;
    pRotX = 0.0f;

    if (isDoingFlip) {
        // Backflip complet 360° groupé (tuck) puis déploiement à l'atterrissage !
        float progress = flipTimer / (2.0f * PI);
        float tuck = sinf(progress * PI); // 0 -> 1 au sommet -> 0 à la fin
        pRotX = -flipTimer; // Salto arrière complet jusqu'à 2*PI
        aL = 1.45f * tuck + 0.25f;
        aR = 1.35f * tuck + 0.25f;
        kL = 2.15f * tuck + 0.35f;
        kR = 2.05f * tuck + 0.35f;
        sL = sR = 0.12f;
        uL = uR = 1.15f * tuck;
        eL = eR = 1.45f * tuck + 0.3f;
        pL = pR = 0.18f;
        lean = 0.35f * tuck;
        hipH = 1.15f + 0.25f * tuck;
    } else if (mode == 0) {
        float pl = walkPh, pr = walkPh + PI, lt = landT;
        aL = amp * 0.85f * sinf(pl); aR = amp * 0.85f * sinf(pr);
        kL = amp * 0.95f * fmaxf(0, cosf(pl)); kR = amp * 0.95f * fmaxf(0, cosf(pr));
        uL = -aL * 0.9f; uR = -aR * 0.9f;
        eL = eR = 0.25f + amp * 0.9f;
        aL += 0.55f * lt; aR += 0.55f * lt; kL += 1.1f * lt; kR += 1.1f * lt;
        lean += 0.45f * lt; uL += 0.6f * lt; uR += 0.6f * lt;
        float fl = 0.5f * cosf(aL) + 0.5f * cosf(aL - kL), fr = 0.5f * cosf(aR) + 0.5f * cosf(aR - kR);
        hipH = fmaxf(fl, fr) + 0.15f + sinf(animT * 2.2f) * 0.012f * (1.0f - amp);
    } else if (mode == 1) {
        aL = 0.9f; kL = 1.3f; aR = -0.3f; kR = 1.0f; sL = sR = 0.1f;
        uR = 2.5f; eR = 0.2f; uL = 0.9f; eL = 0.4f; pL = 0.6f; pR = 0.2f;
        lean = 0.15f; hipH = 1.1f;
    } else if (mode == 2) {
        float w = sinf(animT * 9.0f) * 0.12f;
        aL = 0.25f + w; aR = -0.1f - w; kL = kR = 0.5f; sL = sR = 0.25f;
        uL = uR = 2.3f + w; eL = eR = 0.3f; pL = pR = 0.7f;
        lean = 0.12f; hipH = 1.1f;
    } else if (mode == 4) {
        // Nage crawl dynamique
        float stroke = animT * 6.5f;
        float kick = animT * 14.0f;
        aL = -1.2f + sinf(kick) * 0.6f;
        aR = -1.2f - sinf(kick) * 0.6f;
        kL = 0.3f + fabsf(sinf(kick)) * 0.4f;
        kR = 0.3f + fabsf(cosf(kick)) * 0.4f;
        sL = sR = 0.08f;
        uL = 1.6f + sinf(stroke) * 1.5f;
        uR = 1.6f + sinf(stroke + PI) * 1.5f;
        eL = eR = 0.4f + fabsf(sinf(stroke)) * 0.3f;
        pL = pR = 0.2f;
        lean = 1.42f;
        hipH = 0.95f + sinf(stroke * 2.0f) * 0.08f;
    } else {
        // Balancement de toile ultra stylé façon Spider-Man (genoux asymétriques, corps profilé, bras libre tendu)
        float swWave = sinf(swingT * 4.5f) * 0.18f;
        aL = 1.35f + swWave; kL = 1.85f;       // Genou gauche bien remonté
        aR = -0.55f - swWave; kR = 0.75f;      // Jambe droite tendue vers l'arrière
        sL = 0.16f; sR = 0.18f;
        uL = -0.85f + swWave; eL = 0.65f; pL = 0.55f; // Bras gauche en équilibre aérien
        lean = 0.92f + fminf(0.38f, hsp * 0.012f);
        hipH = 1.05f;
        pRotX = 0.18f + fminf(0.25f, vel.y * 0.015f); // Inclinaison dynamique selon la montée/descente du pendule
    }

    V3 HP = v3(pos.x, pos.y + hipH, pos.z);
    pPivot = add(HP, v3(0, 0.35f, 0));
    V3 tD = norm(v3(bF.x * sinf(lean), cosf(lean), bF.z * sinf(lean)));

    drawLeg(HP, -1.0f, aL, kL, sL);
    drawLeg(HP, 1.0f, aR, kR, sR);
    limb(HP, tD, 0.18f, 0.27f, C_LEGS);
    limb(add(HP, mul(tD, 0.15f)), tD, 0.12f, 0.285f, C_ACC);
    limb(add(HP, mul(tD, 0.18f)), tD, 0.77f, 0.26f, C_SUIT);
    limb(add(add(add(HP, mul(tD, 0.78f)), mul(bR, -0.42f)), v3(0, 0, 0)), bR, 0.84f, 0.15f, C_SUIT);
    limb(add(add(HP, mul(tD, 0.45f)), mul(bF, 0.22f)), tD, 0.32f, 0.1f, C_ACC);
    V3 hd = add(HP, mul(tD, 0.95f));
    limb(hd, tD, 0.55f, 0.25f, C_HEAD);
    V3 eye = add(add(hd, mul(tD, 0.3f)), mul(bF, 0.22f));
    limb(add(eye, mul(bR, -0.11f)), tD, 0.13f, 0.06f, C_EYE);
    limb(add(eye, mul(bR, 0.11f)), tD, 0.13f, 0.06f, C_EYE);

    V3 shL = add(add(HP, mul(tD, 0.82f)), mul(bR, -0.46f));
    V3 shR = add(add(HP, mul(tD, 0.82f)), mul(bR, 0.46f));
    drawArmDir(shL, dirA(uL, -pL), dirA(uL + eL, -pL * 0.6f));
    if (mode == 3 && !isDoingFlip) {
        V3 dA = norm(sub(anchor, rotBody(shR)));
        handPos = drawArmDir(shR, dA, dA);
    } else {
        drawArmDir(shR, dirA(uR, pR), dirA(uR + eR, pR * 0.6f));
    }
    pRotX = 0.0f;
}

static void drawRipples(void) {
    for (int k = 0; k < 3; k++) {
        float ph = fmodf(animT * 1.2f + k * 0.35f, 1.0f);
        float r = 0.5f + ph * 3.0f, t = 0.12f, a = 1.0f - ph;
        u8 cr = (u8)(70 + 140 * a), cg = (u8)(150 + 90 * a), cb = (u8)(210 + 40 * a);
        float x = pos.x, z = pos.z, y = 0.14f;
        flatQuad(x - r, z - r, x + r, z - r + t, y, cr, cg, cb);
        flatQuad(x - r, z + r - t, x + r, z + r, y, cr, cg, cb);
        flatQuad(x - r, z - r + t, x - r + t, z + r - t, y, cr, cg, cb);
        flatQuad(x + r - t, z - r + t, x + r, z + r - t, y, cr, cg, cb);
    }
}

static void drawShadow(void) {
    if (drivingCar) return;
    float g = groundAt(pos.x, pos.z, pos.y);
    float sh = 1.0f - (pos.y - g) * 0.04f;
    if (sh < 0.3f) sh = 0.3f;
    float r = 0.9f * sh;
    flatQuad(pos.x - r, pos.z - r, pos.x + r, pos.z + r, g + 0.03f, 35, 35, 42);
}

static int camInside(void) {
    if (inBackrooms) return 0;
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (camPos.x > b->x0 - 0.4f && camPos.x < b->x1 + 0.4f &&
            camPos.z > b->z0 - 0.4f && camPos.z < b->z1 + 0.4f && camPos.y < b->h + 0.4f) return 1;
    }
    return 0;
}

static void placeCam(V3 fwd, float d) {
    camPos = add(sub(camSmooth, mul(fwd, d)), v3(0, camElev, 0));
    if (camPos.y < 0.8f) camPos.y = 0.8f;
    if (inBackrooms && camPos.y > 5.2f) camPos.y = 5.2f;
}

static void render(float dt) {
    if (inBackrooms) {
        // Plafond jaunâtre humide des Backrooms sur tout l'écran avant z-buffer
        for (int x = 0; x < W; x++)
            for (int y = 0; y < H; y++) {
                u8 *p = fb + (x * H + (H - 1 - y)) * 3;
                p[0] = 42; p[1] = 88; p[2] = 95;
            }
    } else {
        for (int x = 0; x < W; x++) memcpy(fb + x * H * 3, skyCol, H * 3);
    }
    memset(zbuf, 0, sizeof(zbuf));

    V3 fwd = v3(sinf(yaw), 0, cosf(yaw));
    camSmooth = add(camSmooth, mul(sub(add(pos, v3(0, 1.7f, 0)), camSmooth), 1.0f - expf(-14.0f * dt)));
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    float want = (inBackrooms ? 6.5f : 11.0f) + hsp * 0.1f, d = want;
    for (;;) {
        placeCam(fwd, d);
        if (!camInside()) break;
        d -= 1.2f;
        if (d < 2.5f) { d = 2.5f; break; }
    }
    camDist = d < camDist ? d : camDist + (d - camDist) * fminf(1.0f, 2.5f * dt);
    placeCam(fwd, camDist);
    camF = norm(sub(add(camSmooth, v3(0, 0.2f, 0)), camPos));
    camR = norm(cross(v3(0, 1, 0), camF));
    camU = cross(camF, camR);

    drawWorld();
    drawShadow();
    drawPlayer();
    if (inWater) drawRipples();
    if (swinging) {
        // Toile double brin stylisée avec reflets cyan/blanc
        V3 mid = mul(add(handPos, anchor), 0.5f);
        V3 sideOff = mul(camR, 0.06f * sinf(swingT * 18.0f));
        line3d(handPos, add(mid, sideOff), 255, 255, 255);
        line3d(add(mid, sideOff), anchor, 220, 245, 255);
        line3d(handPos, sub(mid, sideOff), 180, 225, 255);
        line3d(sub(mid, sideOff), anchor, 255, 255, 255);
        box(anchor.x - 0.35f, anchor.y - 0.35f, anchor.z - 0.35f,
            anchor.x + 0.35f, anchor.y + 0.35f, anchor.z + 0.35f, 255, 255, 255);
    }

    // Effet flash blanc lors de la prise de photo
    if (photoFlashT > 0.0f) {
        int alpha = (int)(photoFlashT * 200.0f);
        if (alpha > 255) alpha = 255;
        for (int i = 0; i < W * H * 3; i++) {
            int v = fb[i] + alpha;
            fb[i] = v > 255 ? 255 : (u8)v;
        }
    }
}

// ---------- Écran du bas : UI, Smartphone, Menus ----------
#define BW 320
#define BH 240
static u8 botBuf[BW * BH * 3];
static u8 uiBg[BW * BH * 3];

static const u8 FONT[43][7] = {
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E},
    {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E},
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, {0x11,0x11,0x11,0x11,0x11,0x11,0x0E},
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},
    {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}, {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},
    {0x00,0x04,0x04,0x00,0x04,0x04,0x00}, {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x00,0x00,0x00,0x00,0x00,0x04,0x04},
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, {0x08,0x04,0x02,0x01,0x02,0x04,0x08},
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}};

static const u8 *glyph(char ch) {
    int i = -1;
    if (ch >= 'A' && ch <= 'Z') i = ch - 'A';
    else if (ch >= '0' && ch <= '9') i = 26 + ch - '0';
    else if (ch == ':') i = 36;
    else if (ch == '-') i = 37;
    else if (ch == '.') i = 38;
    else if (ch == '/') i = 39;
    else if (ch == '<') i = 40;
    else if (ch == '>') i = 41;
    else if (ch == '!') i = 42;
    return i < 0 ? NULL : FONT[i];
}

static void pxOn(u8 *buf, int w, int x, int y, u8 r, u8 g, u8 b) {
    if (x < 0 || y < 0 || x >= w || y >= H) return;
    u8 *p = buf + (x * H + (H - 1 - y)) * 3;
    p[0] = b; p[1] = g; p[2] = r;
}
static void rectOn(u8 *buf, int w, int x, int y, int rw, int rh, u8 r, u8 g, u8 b) {
    int x1 = x + rw, y1 = y + rh;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > w) x1 = w;
    if (y1 > H) y1 = H;
    for (int i = x; i < x1; i++)
        for (int j = y; j < y1; j++) {
            u8 *p = buf + (i * H + (H - 1 - j)) * 3;
            p[0] = b; p[1] = g; p[2] = r;
        }
}
static void roundRectOn(u8 *buf, int w, int x, int y, int rw, int rh, u8 r, u8 g, u8 b) {
    rectOn(buf, w, x + 2, y, rw - 4, rh, r, g, b);
    rectOn(buf, w, x, y + 2, rw, rh - 4, r, g, b);
    rectOn(buf, w, x + 1, y + 1, rw - 2, rh - 2, r, g, b);
}
static int textW(const char *s, int sc) { return (int)strlen(s) * 6 * sc - sc; }
static void textOn(u8 *buf, int w, int x, int y, const char *s, int sc, u8 r, u8 g, u8 b) {
    for (; *s; s++, x += 6 * sc) {
        char ch = *s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        const u8 *gl = glyph(ch);
        if (!gl) continue;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (gl[row] & (0x10 >> col)) {
                    if (sc == 1) pxOn(buf, w, x + col, y + row, r, g, b);
                    else rectOn(buf, w, x + col * sc, y + row * sc, sc, sc, r, g, b);
                }
    }
}
static void lineOn(u8 *buf, int w, int x0, int y0, int x1, int y1, u8 r, u8 g, u8 b) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (int i = 0; i < 600; i++) {
        pxOn(buf, w, x0, y0, r, g, b);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
static void triOn(u8 *buf, int w, float ax, float ay, float bx, float by, float cx, float cy, u8 r, u8 g, u8 b) {
    int x0 = (int)floorf(fminf(ax, fminf(bx, cx))), x1 = (int)ceilf(fmaxf(ax, fmaxf(bx, cx)));
    int y0 = (int)floorf(fminf(ay, fminf(by, cy))), y1 = (int)ceilf(fmaxf(ay, fmaxf(by, cy)));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float e0 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
            float e1 = (cx - bx) * (py - by) - (cy - by) * (px - bx);
            float e2 = (ax - cx) * (py - cy) - (ay - cy) * (px - cx);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) pxOn(buf, w, x, y, r, g, b);
        }
}

// Capture de l'écran supérieur 3D pour la galerie / photo
static void capturePhotoFromTop(void) {
    if (!fb) return;
    for (int y = 0; y < 48; y++) {
        int sy = (y * H) / 48;
        for (int x = 0; x < 64; x++) {
            int sx = (x * W) / 64;
            u8 *src = fb + (sx * H + (H - 1 - sy)) * 3;
            u8 *dst = lastPhoto + (y * 64 + x) * 3;
            dst[0] = src[2]; // R
            dst[1] = src[1]; // G
            dst[2] = src[0]; // B
        }
    }
    hasLastPhoto = 1;
    photoCount++;
    photoFlashT = 1.0f;
}

#define MAPX 10
#define MAPY 24
#define MAPS 208
#define MSC (MAPS / 380.0f)
static float w2mx(float x) { return MAPX + (x + 190.0f) * MSC; }
static float w2my(float z) { return MAPY + (190.0f - z) * MSC; }

static void uiBuildBg(void) {
    u8 *B = uiBg;
    const u8 *ac = ot->acc;
    if (inBackrooms) {
        for (int y = 0; y < BH; y++) rectOn(B, BW, 0, y, BW, 1, 35, 32, 16);
        rectOn(B, BW, 0, 0, BW, 18, 22, 20, 10);
        rectOn(B, BW, 0, 18, BW, 2, 220, 195, 70);
        textOn(B, BW, 10, 2, "BACKROOMS LVL 0", 2, 240, 220, 90);
        rectOn(B, BW, MAPX - 3, MAPY - 3, MAPS + 6, MAPS + 6, 200, 180, 70);
        rectOn(B, BW, MAPX, MAPY, MAPS, MAPS, 72, 66, 34);
        for (int g = 16; g < MAPS; g += 16) {
            rectOn(B, BW, MAPX + g, MAPY, 1, MAPS, 95, 86, 42);
            rectOn(B, BW, MAPX, MAPY + g, MAPS, 1, 95, 86, 42);
        }
        textOn(B, BW, MAPX + 44, MAPY + 95, "SIGNAL PERDU...", 1, 235, 215, 95);
    } else {
        for (int y = 0; y < BH; y++) rectOn(B, BW, 0, y, BW, 1, (u8)(10 + y / 18), (u8)(14 + y / 14), (u8)(28 + y / 9));
        rectOn(B, BW, 0, 0, BW, 18, 8, 10, 22);
        rectOn(B, BW, 0, 18, BW, 2, ac[0], ac[1], ac[2]);
        textOn(B, BW, 10, 2, "NEO CITY", 2, 255, 255, 255);
        rectOn(B, BW, MAPX - 3, MAPY - 3, MAPS + 6, MAPS + 6, ac[0], ac[1], ac[2]);
        rectOn(B, BW, MAPX - 1, MAPY - 1, MAPS + 2, MAPS + 2, 8, 10, 22);
        rectOn(B, BW, MAPX, MAPY, MAPS, MAPS, 46, 50, 62);
        for (int r = -4; r <= 3; r++) {
            float c = r * SP + 25.0f;
            rectOn(B, BW, (int)w2mx(c), MAPY, 1, MAPS, 70, 76, 92);
            rectOn(B, BW, MAPX, (int)w2my(c), MAPS, 1, 70, 76, 92);
        }
        int bw = (int)(34.0f * MSC + 0.5f);
        for (int i = -GRID; i <= GRID; i++)
            for (int j = -GRID; j <= GRID; j++) {
                int t = cellType[i + GRID][j + GRID];
                if (t == 3) continue;
                int x0 = (int)w2mx(i * SP - 17.0f), y0 = (int)w2my(j * SP + 17.0f);
                if (t == 1) rectOn(B, BW, x0, y0, bw, bw, 62, 120, 72);
                else if (t == 2) rectOn(B, BW, x0, y0, bw, bw, 196, 186, 160);
                else rectOn(B, BW, x0, y0, bw, bw, 118, 122, 134);
            }
        int lx0 = (int)w2mx(LK_X0 - 3.0f), ly0 = (int)w2my(LK_Z1 + 3.0f);
        rectOn(B, BW, lx0, ly0, (int)((LK_X1 - LK_X0 + 6.0f) * MSC), (int)((LK_Z1 - LK_Z0 + 6.0f) * MSC), 215, 195, 140);
        int wx0 = (int)w2mx(LK_X0), wy0 = (int)w2my(LK_Z1), ww = (int)((LK_X1 - LK_X0) * MSC), wh = (int)((LK_Z1 - LK_Z0) * MSC);
        rectOn(B, BW, wx0, wy0, ww, wh, 45, 115, 190);
        for (int k = 0; k < 7; k++)
            rectOn(B, BW, wx0 + 4 + (k * 13) % (ww - 14), wy0 + 5 + k * 6, 9, 1, 120, 175, 225);
        for (int i = 0; i < nbld; i++) {
            const Building *b = &bld[i];
            int x0 = (int)w2mx(b->x0), y0 = (int)w2my(b->z1);
            int rw = (int)((b->x1 - b->x0) * MSC + 0.5f), rh = (int)((b->z1 - b->z0) * MSC + 0.5f);
            if (b->win) rectOn(B, BW, x0, y0, rw, rh, (u8)(b->r * 0.6f + 70), (u8)(b->g * 0.6f + 70), (u8)(b->b * 0.6f + 70));
            else if (b->h < 0.5f) rectOn(B, BW, x0, y0, rw, rh, 150, 110, 70);
            else if (b->h < 2.0f) rectOn(B, BW, x0, y0, rw, rh, 90, 160, 220);
        }
        textOn(B, BW, (int)w2mx((LK_X0 + LK_X1) * 0.5f) - 8, (int)w2my((LK_Z0 + LK_Z1) * 0.5f) - 3, "LAC", 1, 255, 255, 255);
        rectOn(B, BW, MAPX + 2, MAPY + 2, 11, 11, 8, 10, 22);
        textOn(B, BW, MAPX + 5, MAPY + 4, "N", 1, 255, 255, 255);
    }
    static const char *lab[4] = {"ALTITUDE", "VITESSE", "ETAT", "TENUE"};
    for (int i = 0; i < 4; i++) {
        int y = 24 + i * 54;
        rectOn(B, BW, 228, y, 86, 46, 60, 70, 110);
        rectOn(B, BW, 229, y + 1, 84, 44, 20, 26, 48);
        rectOn(B, BW, 229, y + 1, 3, 44, ac[0], ac[1], ac[2]);
        textOn(B, BW, 237, y + 5, lab[i], 1, 150, 165, 210);
    }
}

// ---------- Smartphone UI Modernisée (Touche X) ----------
// Position du smartphone : px=176, py=14, pw=136, ph=216
#define PH_X 176
#define PH_Y 14
#define PH_W 136
#define PH_H 216

static void drawPhoneOverlay(void) {
    const u8 *ac = ot->acc;
    // Ombre portée du téléphone
    roundRectOn(botBuf, BW, PH_X + 3, PH_Y + 4, PH_W, PH_H, 4, 6, 12);
    // Châssis métallique + bordure lumineuse
    roundRectOn(botBuf, BW, PH_X - 3, PH_Y - 3, PH_W + 6, PH_H + 6, ac[0], ac[1], ac[2]);
    roundRectOn(botBuf, BW, PH_X - 2, PH_Y - 2, PH_W + 4, PH_H + 4, 28, 32, 44);
    // Écran OLED noir profond
    roundRectOn(botBuf, BW, PH_X, PH_Y, PH_W, PH_H, 12, 15, 26);

    // Fond d'écran dégradé stylisé
    for (int y = 18; y < PH_H - 18; y++) {
        float t = (float)y / PH_H;
        u8 r = (u8)(16 + ac[0] * 0.14f * (1.0f - t));
        u8 g = (u8)(22 + ac[1] * 0.16f * t);
        u8 b = (u8)(44 + ac[2] * 0.22f * t);
        rectOn(botBuf, BW, PH_X + 2, PH_Y + y, PH_W - 4, 1, r, g, b);
    }

    // Barre d'état + encoche (Dynamic Island)
    rectOn(botBuf, BW, PH_X + 2, PH_Y + 2, PH_W - 4, 16, 8, 10, 18);
    roundRectOn(botBuf, BW, PH_X + 46, PH_Y + 4, 44, 10, 0, 0, 0);
    // Caméra frontale dans l'encoche
    rectOn(botBuf, BW, PH_X + 80, PH_Y + 7, 4, 4, 30, 90, 160);

    // Heure & Batterie
    int mins = ((int)(animT * 0.5f)) % 60;
    char clk[12];
    snprintf(clk, sizeof clk, "12:%02d", mins);
    textOn(botBuf, BW, PH_X + 8, PH_Y + 6, clk, 1, 240, 245, 255);
    // Icône batterie verte
    rectOn(botBuf, BW, PH_X + PH_W - 22, PH_Y + 6, 14, 7, 180, 190, 210);
    rectOn(botBuf, BW, PH_X + PH_W - 21, PH_Y + 7, 11, 5, 50, 225, 110);

    if (phoneApp == 0) {
        // ÉCRAN D'ACCUEIL DU TÉLÉPHONE
        // Widget Météo / Lieu
        roundRectOn(botBuf, BW, PH_X + 8, PH_Y + 24, PH_W - 16, 32, 24, 34, 62);
        textOn(botBuf, BW, PH_X + 14, PH_Y + 29, inBackrooms ? "BACKROOMS" : "NEO CITY", 1, 255, 255, 255);
        textOn(botBuf, BW, PH_X + 14, PH_Y + 42, inBackrooms ? "ERR 404" : "24C SOLEIL", 1, 130, 210, 255);

        // Grille 2x2 d'applications colorées avec icônes dessinées
        // 1. APPAREIL PHOTO (Haut Gauche : x=186..238, y=78..126)
        roundRectOn(botBuf, BW, PH_X + 10, PH_Y + 64, 52, 48, 38, 130, 245);
        rectOn(botBuf, BW, PH_X + 24, PH_Y + 76, 24, 16, 255, 255, 255);
        rectOn(botBuf, BW, PH_X + 31, PH_Y + 73, 10, 3, 255, 255, 255);
        rectOn(botBuf, BW, PH_X + 32, PH_Y + 80, 8, 8, 30, 90, 190);
        textOn(botBuf, BW, PH_X + 21, PH_Y + 100, "PHOTO", 1, 255, 255, 255);

        // 2. APPELS / TÉLÉPHONE (Haut Droite : x=250..302, y=78..126)
        roundRectOn(botBuf, BW, PH_X + 74, PH_Y + 64, 52, 48, 42, 200, 95);
        rectOn(botBuf, BW, PH_X + 93, PH_Y + 73, 14, 22, 255, 255, 255);
        rectOn(botBuf, BW, PH_X + 96, PH_Y + 76, 8, 13, 42, 200, 95);
        textOn(botBuf, BW, PH_X + 85, PH_Y + 100, "APPEL", 1, 255, 255, 255);

        // 3. GALERIE / PHOTOS (Bas Gauche : x=186..238, y=134..182)
        roundRectOn(botBuf, BW, PH_X + 10, PH_Y + 120, 52, 48, 235, 125, 45);
        rectOn(botBuf, BW, PH_X + 24, PH_Y + 130, 24, 18, 255, 255, 255);
        triOn(botBuf, BW, PH_X + 26, PH_Y + 146, PH_X + 34, PH_Y + 135, PH_X + 42, PH_Y + 146, 235, 125, 45);
        textOn(botBuf, BW, PH_X + 18, PH_Y + 156, "ALBUM", 1, 255, 255, 255);

        // 4. TENUES / STYLE (Bas Droite : x=250..302, y=134..182)
        roundRectOn(botBuf, BW, PH_X + 74, PH_Y + 120, 52, 48, 165, 75, 230);
        rectOn(botBuf, BW, PH_X + 92, PH_Y + 130, 16, 18, 255, 255, 255);
        textOn(botBuf, BW, PH_X + 82, PH_Y + 156, "TENUE", 1, 255, 255, 255);

        // Notification d'appel en cours si active
        if (callMsgTimer > 0.0f && callStatusMsg[0]) {
            roundRectOn(botBuf, BW, PH_X + 6, PH_Y + 174, PH_W - 12, 18, 20, 160, 90);
            textOn(botBuf, BW, PH_X + 12, PH_Y + 179, callStatusMsg, 1, 255, 255, 255);
        }
    } else if (phoneApp == 1) {
        // APPLICATION APPAREIL PHOTO FONCTIONNELLE (Aperçu temps réel de l'écran 3D !)
        textOn(botBuf, BW, PH_X + 12, PH_Y + 23, "CAMERA PRO", 1, 0, 235, 255);
        int vx = PH_X + 8, vy = PH_Y + 35, vw = PH_W - 16, vh = 112;
        rectOn(botBuf, BW, vx - 1, vy - 1, vw + 2, vh + 2, 255, 255, 255);
        // Rendu miniature en temps réel de la caméra du jeu !
        if (fb) {
            for (int py = 0; py < vh; py++) {
                int sy = (py * H) / vh;
                for (int px = 0; px < vw; px++) {
                    int sx = (px * W) / vw;
                    u8 *src = fb + (sx * H + (H - 1 - sy)) * 3;
                    pxOn(botBuf, BW, vx + px, vy + py, src[2], src[1], src[0]);
                }
            }
        }
        // Viseur autofocus (coins blancs)
        rectOn(botBuf, BW, vx + 8, vy + 8, 10, 2, 255, 230, 60);
        rectOn(botBuf, BW, vx + 8, vy + 8, 2, 10, 255, 230, 60);
        rectOn(botBuf, BW, vx + vw - 18, vy + vh - 10, 10, 2, 255, 230, 60);
        rectOn(botBuf, BW, vx + vw - 10, vy + vh - 18, 2, 10, 255, 230, 60);

        char cnt[16];
        snprintf(cnt, sizeof cnt, "PHOTOS: %d", photoCount);
        textOn(botBuf, BW, vx + 4, vy + vh - 11, cnt, 1, 255, 255, 255);

        // Gros déclencheur photo (y=167..193)
        roundRectOn(botBuf, BW, PH_X + 46, PH_Y + 153, 44, 28, 240, 245, 255);
        roundRectOn(botBuf, BW, PH_X + 50, PH_Y + 156, 36, 22, 230, 55, 75);
        textOn(botBuf, BW, PH_X + 55, PH_Y + 163, "SNAP", 1, 255, 255, 255);
    } else if (phoneApp == 2) {
        // APPLICATION APPELS (Contacts : MAMAN & PAPA)
        textOn(botBuf, BW, PH_X + 12, PH_Y + 24, "CONTACTS", 1, 80, 240, 140);

        // Contact 1 : MAMAN -> Fait apparaître une voiture conduisible !
        roundRectOn(botBuf, BW, PH_X + 8, PH_Y + 40, PH_W - 16, 48, 35, 110, 75);
        roundRectOn(botBuf, BW, PH_X + 14, PH_Y + 48, 24, 24, 240, 90, 130);
        textOn(botBuf, BW, PH_X + 23, PH_Y + 56, "M", 1, 255, 255, 255);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 48, "MAMAN", 1, 255, 255, 255);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 61, "SPAWN AUTO", 1, 160, 255, 190);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 73, "TOUCHE B", 1, 220, 240, 220);

        // Contact 2 : PAPA -> Téléporte dans les Backrooms (ou ramène en ville) !
        roundRectOn(botBuf, BW, PH_X + 8, PH_Y + 96, PH_W - 16, 48, 125, 105, 32);
        roundRectOn(botBuf, BW, PH_X + 14, PH_Y + 104, 24, 24, 225, 195, 65);
        textOn(botBuf, BW, PH_X + 23, PH_Y + 112, "P", 1, 30, 25, 10);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 104, "PAPA", 1, 255, 255, 255);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 117, inBackrooms ? "RETOUR VILLE" : "BACKROOMS", 1, 255, 235, 130);
        textOn(botBuf, BW, PH_X + 44, PH_Y + 129, "TELEPORT !", 1, 245, 220, 150);

        if (callMsgTimer > 0.0f && callStatusMsg[0]) {
            roundRectOn(botBuf, BW, PH_X + 8, PH_Y + 152, PH_W - 16, 26, 20, 30, 50);
            textOn(botBuf, BW, PH_X + 14, PH_Y + 161, callStatusMsg, 1, 0, 240, 255);
        }
    } else if (phoneApp == 3) {
        // ALBUM PHOTO (Affiche la dernière photo prise !)
        textOn(botBuf, BW, PH_X + 12, PH_Y + 24, "DERNIERE PHOTO", 1, 255, 185, 90);
        if (hasLastPhoto) {
            int gx = PH_X + 12, gy = PH_Y + 42, gw = 112, gh = 84;
            rectOn(botBuf, BW, gx - 2, gy - 2, gw + 4, gh + 4, 255, 255, 255);
            for (int py = 0; py < gh; py++) {
                int sy = (py * 48) / gh;
                for (int px = 0; px < gw; px++) {
                    int sx = (px * 64) / gw;
                    u8 *src = lastPhoto + (sy * 64 + sx) * 3;
                    pxOn(botBuf, BW, gx + px, gy + py, src[0], src[1], src[2]);
                }
            }
            char info[24];
            snprintf(info, sizeof info, "CLICHE #%d", photoCount);
            textOn(botBuf, BW, PH_X + 14, PH_Y + 136, info, 1, 220, 230, 250);
        } else {
            roundRectOn(botBuf, BW, PH_X + 12, PH_Y + 45, PH_W - 24, 80, 24, 30, 48);
            textOn(botBuf, BW, PH_X + 22, PH_Y + 78, "AUCUNE PHOTO", 1, 160, 175, 205);
        }
    }

    // Barre de navigation inférieure (Bouton Home / Retour tactile)
    rectOn(botBuf, BW, PH_X + 2, PH_Y + PH_H - 22, PH_W - 4, 20, 10, 12, 22);
    roundRectOn(botBuf, BW, PH_X + 38, PH_Y + PH_H - 18, 60, 12, 55, 65, 95);
    textOn(botBuf, BW, PH_X + 53, PH_Y + PH_H - 15, phoneApp == 0 ? "FERMER" : "ACCUEIL", 1, 255, 255, 255);
}

static void uiMap(int fps) {
    memcpy(botBuf, uiBg, sizeof(botBuf));
    u8 *B = botBuf;
    const u8 *ac = ot->acc;
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);

    if (!inBackrooms) {
        for (int k = 0; k < NCAR; k++) {
            const Car *c = &cars[k];
            float x = c->axis == 0 ? c->t : c->lane, z = c->axis == 0 ? c->lane : c->t;
            rectOn(B, BW, (int)w2mx(x) - 1, (int)w2my(z) - 1, 2, 2, c->r, c->g, c->b);
        }
        if (hasCar) {
            int cx = (int)w2mx(playerCarPos.x), cy = (int)w2my(playerCarPos.z);
            rectOn(B, BW, cx - 3, cy - 3, 6, 6, 255, 50, 80);
            rectOn(B, BW, cx - 1, cy - 1, 2, 2, 255, 255, 255);
        }
    }

    int px = inBackrooms ? (MAPX + MAPS / 2) : (int)w2mx(pos.x);
    int py = inBackrooms ? (MAPY + MAPS / 2) : (int)w2my(pos.z);
    if (swinging && !inBackrooms) {
        int ax = (int)w2mx(anchor.x), ay = (int)w2my(anchor.z);
        lineOn(B, BW, px, py, ax, ay, 200, 220, 255);
        rectOn(B, BW, ax - 1, ay - 1, 3, 3, 255, 255, 255);
    }
    for (int s = -1; s <= 1; s += 2) {
        float a = yaw + s * 0.6f;
        lineOn(B, BW, px, py, px + (int)(sinf(a) * 24.0f), py - (int)(cosf(a) * 24.0f), 120, 150, 205);
    }
    float rr = 7.0f + sinf(animT * 4.0f) * 1.5f;
    for (int k = 0; k < 24; k++) {
        float a = k * (2.0f * PI / 24.0f);
        pxOn(B, BW, px + (int)(cosf(a) * rr), py + (int)(sinf(a) * rr), ac[0], ac[1], ac[2]);
    }
    float dx = sinf(bodyYaw), dy = -cosf(bodyYaw), qx = -dy, qy = dx;
    triOn(B, BW, px + dx * 8, py + dy * 8, px - dx * 5 + qx * 5, py - dy * 5 + qy * 5, px - dx * 5 - qx * 5, py - dy * 5 - qy * 5, ac[0], ac[1], ac[2]);
    triOn(B, BW, px + dx * 6, py + dy * 6, px - dx * 3.5f + qx * 3.5f, py - dy * 3.5f + qy * 3.5f, px - dx * 3.5f - qx * 3.5f, py - dy * 3.5f - qy * 3.5f, 255, 255, 255);

    char s[24];
    snprintf(s, sizeof s, "FPS %d", fps);
    textOn(B, BW, BW - 8 - textW(s, 1), 6, s, 1, 150, 165, 210);
    int alt = (int)(pos.y + 0.5f);
    if (alt < 0) alt = 0;
    snprintf(s, sizeof s, "%d", alt);
    textOn(B, BW, 237, 24 + 17, s, 2, 255, 255, 255);
    textOn(B, BW, 237, 24 + 34, "M", 1, 150, 165, 210);
    snprintf(s, sizeof s, "%d", (int)(hsp * 3.6f));
    textOn(B, BW, 237, 78 + 17, s, 2, 255, 255, 255);
    textOn(B, BW, 237, 78 + 34, "KM/H", 1, 150, 165, 210);
    const char *st = drivingCar ? "AUTO" : isDoingFlip ? "FLIP" : (swinging || chainCD > 0) ? (swingChain ? "CHAINE" : "TOILE") : inWater ? "NAGE" : onGround ? "SOL" : "AIR";
    int active = drivingCar || isDoingFlip || swinging || chainCD > 0 || inWater;
    textOn(B, BW, 237, 132 + 17, st, 2, active ? ac[0] : 255, active ? ac[1] : 255, active ? ac[2] : 255);
    textOn(B, BW, 237, 186 + 17, ot->name, 1, 255, 255, 255);
    const u8 *sw[5] = {ot->suit, ot->legs, ot->acc, ot->boot, ot->head};
    for (int k = 0; k < 5; k++) rectOn(B, BW, 237 + k * 14, 186 + 30, 12, 9, sw[k][0], sw[k][1], sw[k][2]);

    // Indicateur rapide voiture proche ou téléphone (X)
    if (hasCar && !drivingCar && !inBackrooms && !phoneOpen) {
        float cdx = pos.x - playerCarPos.x, cdz = pos.z - playerCarPos.z;
        if (cdx * cdx + cdz * cdz < 22.0f) {
            roundRectOn(B, BW, 16, 204, 196, 22, 220, 40, 65);
            textOn(B, BW, 26, 211, "B : CONDUIRE VOITURE", 1, 255, 255, 255);
        }
    } else if (drivingCar && !phoneOpen) {
        roundRectOn(B, BW, 16, 204, 196, 22, 30, 140, 220);
        textOn(B, BW, 24, 211, "A:GAZ Y:RECUL B:SORTIR", 1, 255, 255, 255);
    }

    if (phoneOpen) {
        drawPhoneOverlay();
    }
}

// ---------- Écran Titre Modernisé (Menu Principal UI) ----------
static void renderTitleScreen(void) {
    const u8 *ac = ot->acc;
    u8 col[H * 3];
    for (int y = 0; y < H; y++) {
        float t = y / (float)H;
        u8 *p = col + (H - 1 - y) * 3;
        p[0] = (u8)(22 + 52 * t + ac[2] * 0.12f);
        p[1] = (u8)(16 + 34 * t + ac[1] * 0.10f);
        p[2] = (u8)(36 + 68 * t + ac[0] * 0.14f);
    }
    for (int x = 0; x < W; x++) memcpy(fb + x * H * 3, col, H * 3);
    memset(zbuf, 0, sizeof(zbuf));

    // Silhouette d'immeubles en arrière-plan pour le menu titre
    box(-7.5f, -3.0f, 5.5f, -4.2f, 5.5f, 8.5f, 26, 32, 54);
    box(-3.8f, -3.0f, 6.5f, -0.8f, 3.8f, 9.5f, 32, 40, 66);
    box(3.5f, -3.0f, 5.8f, 7.2f, 6.2f, 8.8f, 24, 30, 50);

    // Personnage en pose héroïque sur piédestal lumineux à droite
    V3 sPos = pos, sVel = vel;
    int sSw = swinging, sOn = onGround, sWa = inWater, sDr = drivingCar;
    float sBy = bodyYaw;
    pos = v3(1.55f, 0.15f, 0.0f); vel = v3(0, 0, 0);
    swinging = 0; onGround = 1; inWater = 0; drivingCar = 0;
    bodyYaw = PI + 0.45f + sinf(animT * 1.4f) * 0.25f;

    camPos = v3(0.0f, 1.85f, -5.2f);
    camF = norm(sub(v3(0.2f, 1.35f, 0.0f), camPos));
    camR = norm(cross(v3(0, 1, 0), camF));
    camU = cross(camF, camR);

    box(0.35f, -0.3f, -1.2f, 2.75f, 0.0f, 1.2f, 35, 42, 68);
    box(0.55f, 0.0f, -1.0f, 2.55f, 0.15f, 1.0f, ac[0], ac[1], ac[2]);
    drawPlayer();

    pos = sPos; vel = sVel; swinging = sSw; onGround = sOn; inWater = sWa; drivingCar = sDr;
    bodyYaw = sBy;

    // Bandeau titre dynamique avec ombre et liseré néon sur l'écran du haut
    rectOn(fb, W, 16, 28, 224, 62, 10, 14, 28);
    rectOn(fb, W, 16, 28, 4, 62, ac[0], ac[1], ac[2]);
    rectOn(fb, W, 16, 88, 224, 2, ac[0], ac[1], ac[2]);

    textOn(fb, W, 28, 37, "WEB-SWING", 3, 8, 10, 20);
    textOn(fb, W, 26, 35, "WEB-SWING", 3, 255, 255, 255);
    textOn(fb, W, 26, 65, "3DS EDITION V5", 2, ac[0], ac[1], ac[2]);

    // Badge contrôles rapides
    rectOn(fb, W, 16, 104, 224, 86, 14, 18, 34);
    textOn(fb, W, 24, 112, "R / Y : TOILE STYLIEE", 1, 210, 225, 250);
    textOn(fb, W, 24, 128, "A / L : BACKFLIP 360", 1, 210, 225, 250);
    textOn(fb, W, 24, 144, "X     : SMARTPHONE PRO", 1, 0, 230, 255);
    textOn(fb, W, 24, 160, "START : PAUSE", 1, 170, 185, 215);
}

static void uiTitleScreen(void) {
    const u8 *ac = ot->acc;
    // Fond dégradé élégant + motif grille cyber
    for (int y = 0; y < BH; y++) {
        rectOn(botBuf, BW, 0, y, BW, 1, (u8)(10 + y / 22), (u8)(14 + y / 18), (u8)(26 + y / 10));
    }
    for (int gx = 0; gx < BW; gx += 20) rectOn(botBuf, BW, gx, 0, 1, BH, 18, 24, 44);
    for (int gy = 0; gy < BH; gy += 20) rectOn(botBuf, BW, 0, gy, BW, 1, 18, 24, 44);

    // En-tête carte UI
    roundRectOn(botBuf, BW, 18, 12, 284, 34, 18, 24, 46);
    rectOn(botBuf, BW, 18, 44, 284, 2, ac[0], ac[1], ac[2]);
    textOn(botBuf, BW, (BW - textW("MENU PRINCIPAL", 2)) / 2, 21, "MENU PRINCIPAL", 2, 255, 255, 255);

    const char *opts[3] = {"JOUER", "GARDE-ROBE", "QUITTER"};
    const char *subs[3] = {"EXPLORER NEO CITY", "CHOISIR UNE TENUE", "FERMER LE JEU"};
    for (int i = 0; i < 3; i++) {
        int sel = (titleSel == i);
        int y = 58 + i * 50;
        int pulse = sel ? (int)(sinf(animT * 6.0f) * 2.0f) : 0;
        if (sel) {
            roundRectOn(botBuf, BW, 34 - pulse, y - 2, 252 + pulse * 2, 42, ac[0], ac[1], ac[2]);
        }
        roundRectOn(botBuf, BW, 36 - pulse, y, 248 + pulse * 2, 38, sel ? 26 : 18, sel ? 36 : 24, sel ? 66 : 44);
        if (sel) {
            rectOn(botBuf, BW, 42 - pulse, y + 6, 4, 26, ac[0], ac[1], ac[2]);
            textOn(botBuf, BW, 264 + pulse, y + 11, ">", 2, ac[0], ac[1], ac[2]);
        }
        textOn(botBuf, BW, 54, y + 6, opts[i], 2, sel ? 255 : 185, sel ? 255 : 195, sel ? 255 : 225);
        textOn(botBuf, BW, 54, y + 24, subs[i], 1, sel ? ac[0] : 115, sel ? ac[1] : 130, sel ? ac[2] : 160);
    }

    roundRectOn(botBuf, BW, 18, 214, 284, 18, 14, 18, 34);
    const char *hint = "HAUT/BAS OU TACTILE   A: VALIDER";
    textOn(botBuf, BW, (BW - textW(hint, 1)) / 2, 219, hint, 1, 155, 170, 205);
}

// ---------- Menu Pause (Touche START) ----------
static void uiPauseMenu(void) {
    for (int y = 0; y < BH; y++) rectOn(botBuf, BW, 0, y, BW, 1, 10, 12, 20);
    rectOn(botBuf, BW, 40, 30, 240, 180, 20, 25, 40);
    rectOn(botBuf, BW, 40, 30, 240, 30, 0, 180, 220);
    textOn(botBuf, BW, (BW - textW("PAUSE", 2)) / 2, 38, "PAUSE", 2, 255, 255, 255);

    const char *opts[2] = {"REPRENDRE", "ECRAN TITRE"};
    for (int i = 0; i < 2; i++) {
        int sel = (pauseSel == i);
        int y = 90 + i * 50;
        if (sel) rectOn(botBuf, BW, 65, y - 2, 190, 34, 0, 180, 220);
        rectOn(botBuf, BW, 67, y, 186, 30, sel ? 35 : 30, sel ? 50 : 38, sel ? 80 : 60);
        textOn(botBuf, BW, (BW - textW(opts[i], 2)) / 2, y + 7, opts[i], 2, sel ? 255 : 170, sel ? 255 : 180, sel ? 255 : 210);
    }
}

// ---- Garde-robe (Menu Tenues) ----
#define ROW_Y0 30
#define ROW_H 23
static void uiMenu(int sel) {
    u8 *B = botBuf;
    const u8 *ac = OUTFITS[sel].acc;
    for (int y = 0; y < BH; y++) rectOn(B, BW, 0, y, BW, 1, (u8)(10 + y / 18), (u8)(14 + y / 14), (u8)(28 + y / 9));
    rectOn(B, BW, 0, 0, BW, 24, 8, 10, 22);
    rectOn(B, BW, 0, 24, BW, 2, ac[0], ac[1], ac[2]);
    textOn(B, BW, 14, 5, "GARDE-ROBE", 2, 255, 255, 255);
    char s[16];
    snprintf(s, sizeof s, "%d/%d", sel + 1, NOUT);
    textOn(B, BW, BW - 14 - textW(s, 2), 5, s, 2, ac[0], ac[1], ac[2]);
    for (int i = 0; i < NOUT; i++) {
        const Outfit *o = &OUTFITS[i];
        int y = ROW_Y0 + i * ROW_H, on = (i == sel);
        if (on) rectOn(B, BW, 14, y, 292, 21, o->acc[0], o->acc[1], o->acc[2]);
        rectOn(B, BW, 14 + (on ? 2 : 0), y + (on ? 2 : 0), 292 - (on ? 4 : 0), 21 - (on ? 4 : 0), on ? 36 : 18, on ? 44 : 22, on ? 78 : 42);
        const u8 *sw[5] = {o->suit, o->legs, o->acc, o->boot, o->head};
        for (int k = 0; k < 5; k++) rectOn(B, BW, 22 + k * 13, y + 5, 11, 11, sw[k][0], sw[k][1], sw[k][2]);
        textOn(B, BW, 95, y + 4, o->name, 2, on ? 255 : 170, on ? 255 : 180, on ? 255 : 210);
        if (on) textOn(B, BW, 14 + 292 - 24, y + 4, ">", 2, o->acc[0], o->acc[1], o->acc[2]);
    }
    const char *hint = "HAUT BAS: CHOIX   A: OK   B: ANNULER";
    textOn(B, BW, (BW - textW(hint, 1)) / 2, 226, hint, 1, 150, 165, 210);
}

static void renderWardrobe(float dt) {
    static float spin = 0;
    spin += dt * 0.9f;
    const u8 *ac = ot->acc;
    u8 col[H * 3];
    for (int y = 0; y < H; y++) {
        float t = y / (float)H;
        u8 *p = col + (H - 1 - y) * 3;
        p[0] = (u8)(30 + ac[2] * 0.25f * t);
        p[1] = (u8)(20 + ac[1] * 0.25f * t);
        p[2] = (u8)(16 + ac[0] * 0.25f * t);
    }
    for (int x = 0; x < W; x++) memcpy(fb + x * H * 3, col, H * 3);
    memset(zbuf, 0, sizeof(zbuf));

    V3 sPos = pos, sVel = vel;
    int sSw = swinging, sOn = onGround, sWa = inWater, sDr = drivingCar;
    float sCD = chainCD, sBy = bodyYaw, sLand = landT, sWalk = walkPh;
    pos = v3(0, 0.12f, 0); vel = v3(0, 0, 0);
    swinging = 0; onGround = 1; inWater = 0; drivingCar = 0; chainCD = 0; landT = 0; walkPh = 0;
    bodyYaw = spin;

    camPos = v3(0, 1.9f, -5.8f);
    camF = norm(sub(v3(0, 1.5f, 0), camPos));
    camR = norm(cross(v3(0, 1, 0), camF));
    camU = cross(camF, camR);

    flatQuad(-14, -9, 14, 4, -0.35f, 28, 32, 54);
    box(-12, -0.35f, 4.0f, 12, 12, 4.5f, 22, 26, 46);
    u8 sr = (u8)(ac[0] * 0.8f), sg = (u8)(ac[1] * 0.8f), sb = (u8)(ac[2] * 0.8f);
    box(-3.4f, -0.35f, 3.9f, -2.9f, 12, 4.0f, sr, sg, sb);
    box(2.9f, -0.35f, 3.9f, 3.4f, 12, 4.0f, sr, sg, sb);
    box(-1.5f, -0.35f, -1.5f, 1.5f, 0, 1.5f, 60, 65, 90);
    box(-1.3f, 0, -1.3f, 1.3f, 0.12f, 1.3f, ac[0], ac[1], ac[2]);
    drawPlayer();

    pos = sPos; vel = sVel; swinging = sSw; onGround = sOn; inWater = sWa; drivingCar = sDr;
    chainCD = sCD; bodyYaw = sBy; landT = sLand; walkPh = sWalk;

    char s[32];
    int nw = textW(ot->name, 3);
    textOn(fb, W, (W - nw) / 2 + 2, 14, ot->name, 3, 0, 0, 0);
    textOn(fb, W, (W - nw) / 2, 12, ot->name, 3, 255, 255, 255);
    snprintf(s, sizeof s, "< %d/%d >", curOutfit + 1, NOUT);
    textOn(fb, W, (W - textW(s, 2)) / 2, 44, s, 2, ac[0], ac[1], ac[2]);
}

int main(void) {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    osSetSpeedupEnable(true);

    buildSky();
    buildCity();
    pos = v3(0, 0, 9.0f);
    vel = v3(0, 0, 0);
    prevPos = pos;
    camSmooth = add(pos, v3(0, 1.7f, 0));
    chainDir = v3(0, 0, 1);
    uiBuildBg();

    int menuSel = 0, menuPrev = 0, fromTitleWardrobe = 0, tick = 0, frames = 0, fps = 0;
    u64 last = osGetTime(), fpsT = last;

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld();

        u64 now = osGetTime();
        float dt = (now - last) / 1000.0f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.001f) dt = 0.001f;
        animT += dt;

        int force = 0;
        fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);

        if (gameState == STATE_TITLE) {
            if (down & (KEY_DUP | KEY_DLEFT)) { titleSel = (titleSel + 2) % 3; force = 1; }
            if (down & (KEY_DDOWN | KEY_DRIGHT)) { titleSel = (titleSel + 1) % 3; force = 1; }
            if (down & KEY_TOUCH) {
                touchPosition t;
                hidTouchRead(&t);
                if (t.px >= 34 && t.px <= 286) {
                    for (int i = 0; i < 3; i++) {
                        int y = 58 + i * 50;
                        if (t.py >= y && t.py <= y + 38) {
                            titleSel = i;
                            down |= KEY_A;
                        }
                    }
                }
            }
            if (down & KEY_A) {
                if (titleSel == 0) {
                    gameState = STATE_PLAYING;
                    inBackrooms = 0;
                    drivingCar = 0;
                    pos = v3(0, 0, 9.0f);
                    vel = v3(0, 0, 0);
                    uiBuildBg();
                } else if (titleSel == 1) {
                    gameState = STATE_WARDROBE;
                    menuSel = menuPrev = curOutfit;
                    fromTitleWardrobe = 1;
                    force = 1;
                } else {
                    break; // Quitter le jeu
                }
            }
            renderTitleScreen();
            if (force || (tick % 2) == 0) uiTitleScreen();
        }
        else if (gameState == STATE_PAUSED) {
            if (down & (KEY_DUP | KEY_DLEFT)) { pauseSel = 0; force = 1; }
            if (down & (KEY_DDOWN | KEY_DRIGHT)) { pauseSel = 1; force = 1; }
            if (down & KEY_A) {
                if (pauseSel == 0) {
                    gameState = STATE_PLAYING;
                    uiBuildBg();
                } else {
                    gameState = STATE_TITLE;
                    inBackrooms = 0;
                    drivingCar = 0;
                    titleSel = 0;
                }
                force = 1;
            }
            if (down & KEY_START) {
                gameState = STATE_PLAYING;
                uiBuildBg();
                force = 1;
            }
            render(dt);
            if (force || (tick % 2) == 0) uiPauseMenu();
        }
        else if (gameState == STATE_WARDROBE) {
            int done = 0;
            if (down & (KEY_DDOWN | KEY_DRIGHT)) { menuSel = (menuSel + 1) % NOUT; force = 1; }
            if (down & (KEY_DUP | KEY_DLEFT)) { menuSel = (menuSel + NOUT - 1) % NOUT; force = 1; }
            if (down & KEY_TOUCH) {
                touchPosition t;
                hidTouchRead(&t);
                int row = ((int)t.py - ROW_Y0) / ROW_H;
                if (t.px >= 14 && t.px < 306 && (int)t.py >= ROW_Y0 && row >= 0 && row < NOUT) {
                    if (row == menuSel) done = 1;
                    else { menuSel = row; force = 1; }
                }
            }
            if (down & KEY_A) done = 1;
            if (down & KEY_B) { menuSel = menuPrev; done = 1; }
            curOutfit = menuSel;
            ot = &OUTFITS[curOutfit];
            renderWardrobe(dt);
            if (force || (tick % 2) == 0) uiMenu(menuSel);
            if (done) {
                if (fromTitleWardrobe) {
                    fromTitleWardrobe = 0;
                    gameState = STATE_TITLE;
                    uiTitleScreen();
                } else {
                    gameState = STATE_PLAYING;
                    uiBuildBg();
                    uiMap(fps);
                }
                force = 1;
            }
        }
        else { // STATE_PLAYING
            if (down & KEY_START) {
                gameState = STATE_PAUSED;
                pauseSel = 0;
                force = 1;
            }
            if (down & KEY_SELECT) {
                gameState = STATE_WARDROBE;
                menuSel = menuPrev = curOutfit;
                fromTitleWardrobe = 0;
                force = 1;
            }

            // Ouverture / fermeture du smartphone avec la touche X
            if (down & KEY_X) {
                phoneOpen = !phoneOpen;
                phoneApp = 0;
                force = 1;
            }

            // Interactions tactiles avec le Smartphone (PH_X=176, PH_Y=14, PH_W=136, PH_H=216)
            if (phoneOpen && (down & KEY_TOUCH)) {
                touchPosition t;
                hidTouchRead(&t);
                int tx = t.px - PH_X;
                int ty = t.py - PH_Y;
                if (tx >= 0 && tx <= PH_W && ty >= 0 && ty <= PH_H) {
                    // Barre du bas : Retour accueil / Fermer
                    if (ty >= PH_H - 24) {
                        if (phoneApp == 0) phoneOpen = 0;
                        else phoneApp = 0;
                        force = 1;
                    } else if (phoneApp == 0) {
                        // Grille 2x2 des applications
                        if (tx >= 10 && tx <= 62 && ty >= 64 && ty <= 112) {
                            phoneApp = 1; force = 1; // PHOTO
                        } else if (tx >= 74 && tx <= 126 && ty >= 64 && ty <= 112) {
                            phoneApp = 2; force = 1; // APPEL
                        } else if (tx >= 10 && tx <= 62 && ty >= 120 && ty <= 168) {
                            phoneApp = 3; force = 1; // ALBUM
                        } else if (tx >= 74 && tx <= 126 && ty >= 120 && ty <= 168) {
                            phoneOpen = 0;
                            gameState = STATE_WARDROBE;
                            menuSel = menuPrev = curOutfit;
                            fromTitleWardrobe = 0;
                            force = 1;
                        }
                    } else if (phoneApp == 1) {
                        // Déclencheur Photo (SNAP)
                        if (tx >= 36 && tx <= 100 && ty >= 148 && ty <= 186) {
                            capturePhotoFromTop();
                            force = 1;
                        }
                    } else if (phoneApp == 2) {
                        // Contact 1 : MAMAN -> Spawn une voiture conduisible juste devant le joueur !
                        if (tx >= 8 && tx <= PH_W - 8 && ty >= 40 && ty <= 88) {
                            if (inBackrooms) {
                                inBackrooms = 0;
                                pos = v3(0, 0, 9.0f);
                                uiBuildBg();
                            }
                            hasCar = 1;
                            drivingCar = 0;
                            playerCarPos = add(pos, v3(sinf(bodyYaw) * 4.5f, 0.0f, cosf(bodyYaw) * 4.5f));
                            playerCarPos.y = sidewalkH(playerCarPos.x, playerCarPos.z);
                            playerCarYaw = bodyYaw + PI * 0.5f;
                            playerCarSpeed = 0.0f;
                            snprintf(callStatusMsg, sizeof callStatusMsg, "MAMAN: AUTO LIVREE!");
                            callMsgTimer = 4.0f;
                            force = 1;
                        }
                        // Contact 2 : PAPA -> Téléportation dans les Backrooms (ou retour en ville) !
                        else if (tx >= 8 && tx <= PH_W - 8 && ty >= 96 && ty <= 144) {
                            inBackrooms = !inBackrooms;
                            swinging = 0;
                            chainCD = 0;
                            drivingCar = 0;
                            if (inBackrooms) {
                                pos = v3(3.5f, 0.0f, 3.5f);
                                snprintf(callStatusMsg, sizeof callStatusMsg, "PAPA: BACKROOMS...");
                            } else {
                                pos = v3(0.0f, 0.0f, 9.0f);
                                snprintf(callStatusMsg, sizeof callStatusMsg, "PAPA: RETOUR VILLE");
                            }
                            vel = v3(0, 0, 0);
                            prevPos = pos;
                            camSmooth = add(pos, v3(0, 1.7f, 0));
                            uiBuildBg();
                            callMsgTimer = 4.0f;
                            force = 1;
                        }
                    }
                }
            }

            update(dt, down, held);
            render(dt);
            if (force || (tick % 2) == 0) uiMap(fps);
        }

        if (force || (tick % (gameState == STATE_WARDROBE ? 2 : 2)) == 0) {
            u8 *bf = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
            memcpy(bf, botBuf, sizeof(botBuf));
        }
        tick++;

        frames++;
        if (now - fpsT >= 1000) { fps = frames; frames = 0; fpsT = now; }
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    gfxExit();
    return 0;
}
