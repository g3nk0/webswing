// WebSwing 3DS v2 - ville 3D detaillee, personnage anime, rendu optimise
// Rendu 3D logiciel (aucun shader). Compile avec devkitARM + libctru.
#include <3ds.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define W 400
#define H 240
#define NEAR 0.3f
#define FOCAL 230.0f
#define TANX 0.8696f   // demi-largeur / focale
#define TANY 0.5217f   // demi-hauteur / focale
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

// Ciel degrade pre-calcule : une colonne copiee 400 fois par image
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

// Boite englobante visible ? (sphere contre les plans du frustum)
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

// ---------- Rasterisation (par spans : aucun pixel gaspille hors triangle) ----------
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

// polygone convexe (<=4 sommets) en espace camera : clipping near + brouillard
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
    float f = (zs / m - FOG0) * (1.0f / (FOG1 - FOG0));
    if (f > 0) {
        if (f > 1) f = 1;
        r = (u8)(r + (HZR - (int)r) * f);
        g = (u8)(g + (HZG - (int)g) * f);
        b = (u8)(b + (HZB - (int)b) * f);
    }
    for (int i = 1; i < m - 1; i++)
        raster(sx[0], sy[0], iz[0], sx[i], sy[i], iz[i], sx[i + 1], sy[i + 1], iz[i + 1], r, g, b);
}

static const int FACE[6][4] = {{2, 3, 7, 6}, {0, 1, 5, 4}, {1, 3, 7, 5},
                               {0, 2, 6, 4}, {4, 5, 7, 6}, {0, 1, 3, 2}};
static const float SHADE[6] = {1.0f, 0.45f, 0.8f, 0.62f, 0.72f, 0.9f};

// boite a 8 coins deja en espace camera (sommet i : bit0=x, bit1=y, bit2=z)
// - rejet si tout est hors du frustum, - seules les faces tournees vers la camera sont dessinees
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

// rectangle vertical sur une facade (alongX : mur parallele a l'axe X, sinon a l'axe Z)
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
typedef struct { float x0, z0, x1, z1, h; u8 r, g, b, roof, win; } Building;
typedef struct { float x, z; u8 type, v; } Prop;       // type 0 arbre, 1 lampadaire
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
static u8 cellType[2 * GRID + 1][2 * GRID + 1];        // 0 immeuble, 1 parc, 2 place
static int nbld = 0, nprops = 0;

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
            int plaza = (i == 0 && j == 0);
            int park = !plaza && (rnd() % 7 == 0);
            cellType[i + GRID][j + GRID] = plaza ? 2 : (park ? 1 : 0);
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
    static const u8 cc[6][3] = {{200, 40, 40}, {40, 90, 200}, {230, 200, 50}, {235, 235, 235}, {40, 40, 45}, {50, 150, 90}};
    for (int k = 0; k < NCAR; k++) {
        Car *c = &cars[k];
        int ri = (int)(rnd() % (2 * GRID + 2)) - GRID - 1;
        float dir = (rnd() & 2) ? 1.0f : -1.0f;
        c->axis = (u8)(k & 1);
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
// ---------- Dessin de la ville ----------
static void facade(const Building *b, int idx, int alongX, float plane, float sgn, float a0, float a1) {
    float p = plane + sgn * 0.06f;
    // vitrine + enseigne au rez-de-chaussee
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
    // rebord du toit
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

static void drawWorld(void) {
    // route (tuiles de 50 pour que le brouillard reste correct)
    for (int i = -GRID - 2; i <= GRID + 2; i++)
        for (int j = -GRID - 2; j <= GRID + 2; j++) {
            float x0 = i * SP - 25.0f, z0 = j * SP - 25.0f;
            if (!visible(x0, 0, z0, x0 + SP, 0.1f, z0 + SP, 340)) continue;
            flatQuad(x0, z0, x0 + SP, z0 + SP, 0.0f, 58, 58, 64);
        }
    // trottoirs / parcs / place
    for (int i = -GRID; i <= GRID; i++)
        for (int j = -GRID; j <= GRID; j++) {
            float cx = i * SP, cz = j * SP;
            if (!visible(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 330)) continue;
            int t = cellType[i + GRID][j + GRID];
            if (t == 1) box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 70, 140, 75);
            else if (t == 2) box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 195, 185, 160);
            else box(cx - 17, 0, cz - 17, cx + 17, SIDEW, cz + 17, 150, 150, 150);
        }
    drawDashes();
    for (int i = 0; i < nbld; i++) drawBuilding(&bld[i], i);
    // eau de la fontaine
    flatQuad(-3.7f, -3.7f, 3.7f, 3.7f, 1.12f, 70, 140, 210);
    for (int i = 0; i < nprops; i++) drawProp(&props[i]);
    for (int i = 0; i < NCAR; i++) drawCar(&cars[i]);
    for (int i = 0; i < NFAR; i++) {
        FarB *f = &fars[i];
        if (!visible(f->x - f->w, 0, f->z - f->w, f->x + f->w, f->h, f->z + f->w, 450)) continue;
        box(f->x - f->w * 0.5f, 0, f->z - f->w * 0.5f, f->x + f->w * 0.5f, f->h, f->z + f->w * 0.5f, 100, 110, 140);
    }
}
// ---------- Joueur : physique ----------
static V3 pos, vel, prevPos, anchor, handPos, camSmooth, bF, bR;
static int onGround = 1, wasGround = 1, swinging = 0;
static float ropeLen = 0, yaw = 0, bodyYaw = 0, walkPh = 0, landT = 0, animT = 0, impact = 0;
static float camDist = 12.0f, camElev = 3.5f;

static float wrapPi(float a) {
    while (a > PI) a -= 2 * PI;
    while (a < -PI) a += 2 * PI;
    return a;
}

static float sidewalkH(float x, float z) {
    float gi = floorf(x / SP + 0.5f), gj = floorf(z / SP + 0.5f);
    if (gi < -GRID || gi > GRID || gj < -GRID || gj > GRID) return 0.0f;
    float fx = x - gi * SP, fz = z - gj * SP;
    return (fabsf(fx) < 17.0f && fabsf(fz) < 17.0f) ? SIDEW : 0.0f;
}

static float groundAt(float x, float z, float y) {
    float g = sidewalkH(x, z);
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (x > b->x0 && x < b->x1 && z > b->z0 && z < b->z1 && b->h <= y + 0.5f && b->h > g) g = b->h;
    }
    return g;
}

// ou accrocher la toile : le bord de toit d'un immeuble devant le joueur, sinon un point dans le ciel
static V3 pickAnchor(V3 hand, V3 d) {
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
    for (int i = 0; i < nbld; i++) {
        const Building *b = &bld[i];
        if (pos.x + r > b->x0 && pos.x - r < b->x1 && pos.z + r > b->z0 && pos.z - r < b->z1 && pos.y < b->h) {
            if (prevPos.y >= b->h - 0.3f) {
                pos.y = b->h;
                if (vel.y < 0) { impact = vel.y; vel.y = 0; }
                onGround = 1;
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
    float fl = sidewalkH(pos.x, pos.z);
    if (pos.y <= fl) {
        pos.y = fl;
        if (vel.y < 0) { impact = vel.y; vel.y = 0; }
        onGround = 1;
    } else if (!onGround && pos.y - fl < 0.2f && vel.y <= 0 && !swinging) {
        pos.y = fl; vel.y = 0; onGround = 1;   // descend le trottoir sans "tomber"
    }
    if (pos.x > LIM) pos.x = LIM;
    if (pos.x < -LIM) pos.x = -LIM;
    if (pos.z > LIM) pos.z = LIM;
    if (pos.z < -LIM) pos.z = -LIM;
}

static void update(float dt, u32 down, u32 held) {
    // camera : croix + C-stick (New 3DS) + L pour recentrer
    if (held & KEY_DRIGHT) yaw += 2.2f * dt;
    if (held & KEY_DLEFT) yaw -= 2.2f * dt;
    if (held & KEY_DUP) camElev += 5.0f * dt;
    if (held & KEY_DDOWN) camElev -= 5.0f * dt;
    if (camElev < 0.8f) camElev = 0.8f;
    if (camElev > 14.0f) camElev = 14.0f;
    circlePosition cs;
    hidCstickRead(&cs);
    if (abs(cs.dx) > 20) yaw += cs.dx / 156.0f * 2.6f * dt;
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

    int wasSwing = swinging, jumpOut = 0;
    if (down & KEY_A) {
        if (onGround) { vel.y = 15.0f; onGround = 0; }
        else if (swinging) { swinging = 0; vel.y += 9.0f; jumpOut = 1; }
    }
    if (down & KEY_R) {
        V3 d;
        float hv = sqrtf(vel.x * vel.x + vel.z * vel.z);
        if (mag > 0.3f) d = norm(dir);
        else if (hv > 3) d = norm(v3(vel.x, 0, vel.z));
        else d = fwd;
        if (onGround) { vel.y = 9.0f; onGround = 0; }
        V3 hand = add(pos, v3(0, 1.7f, 0));
        anchor = pickAnchor(hand, d);
        V3 df = sub(hand, anchor);
        ropeLen = sqrtf(dot(df, df));
        vel = add(vel, mul(d, 5.0f));
        swinging = 1;
    }
    if (!(held & KEY_R)) swinging = 0;
    if (wasSwing && !swinging && !jumpOut && vel.y > 0) vel.y += 3.5f;   // petit elan en lachant

    if (onGround && !swinging) {
        float a = (mag > 0.05f ? 70.0f : 50.0f) * dt;
        vel.x += fmaxf(-a, fminf(a, dir.x * 11.0f - vel.x));
        vel.z += fmaxf(-a, fminf(a, dir.z * 11.0f - vel.z));
    } else {
        float a = swinging ? 22.0f : 14.0f;
        vel.x += dir.x * a * dt;
        vel.z += dir.z * a * dt;
    }
    vel.y -= 34.0f * dt;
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

    // etat d'animation
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    animT += dt;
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

// ---------- Joueur : squelette anime ----------
// boite orientee : part de o, va dans la direction d (unitaire) sur len, demi-section w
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
        c[i] = toView(p);
    }
    boxView(c, r, g, b);
}

// angle a : 0 = vers le bas, positif = vers l'avant, > PI/2 = vers le haut
static V3 dirA(float a, float side) {
    return norm(v3(bF.x * sinf(a) + bR.x * side, -cosf(a), bF.z * sinf(a) + bR.z * side));
}

static void drawLeg(V3 hip, float sgn, float a, float kb, float spl) {
    V3 o = add(hip, mul(bR, sgn * 0.19f));
    V3 d1 = dirA(a, sgn * spl);
    limb(o, d1, 0.5f, 0.16f, 25, 40, 90);
    V3 k = add(o, mul(d1, 0.5f));
    V3 d2 = dirA(a - kb, sgn * spl * 0.5f);
    limb(k, d2, 0.5f, 0.14f, 25, 40, 90);
    V3 ank = add(k, mul(d2, 0.5f));
    limb(add(add(ank, mul(bF, -0.1f)), v3(0, -0.05f, 0)), bF, 0.4f, 0.1f, 200, 45, 45);
}

static V3 drawArmDir(V3 sh, V3 d1, V3 d2) {
    limb(sh, d1, 0.45f, 0.12f, 30, 130, 190);
    V3 e = add(sh, mul(d1, 0.45f));
    limb(e, d2, 0.42f, 0.10f, 30, 130, 190);
    V3 h = add(e, mul(d2, 0.42f));
    limb(h, d2, 0.12f, 0.11f, 245, 205, 40);
    return add(h, mul(d2, 0.12f));
}

static void drawPlayer(void) {
    float s = sinf(bodyYaw), c = cosf(bodyYaw);
    bF = v3(s, 0, c); bR = v3(c, 0, -s);
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    int mode = swinging ? 3 : (onGround ? 0 : (vel.y > 0.5f ? 1 : 2));
    float amp = fminf(1.0f, hsp / 9.0f);
    float lean = 0.05f + amp * 0.28f;
    float aL = 0, aR = 0, kL = 0, kR = 0, sL = 0.04f, sR = 0.04f;     // jambes : angle, genou, ecart
    float uL = 0, uR = 0, eL = 0.25f, eR = 0.25f, pL = 0.12f, pR = 0.12f; // bras : angle, coude, ecart
    float hipH = 1.0f;

    if (mode == 0) {                       // marche / course / reception
        float pl = walkPh, pr = walkPh + PI, lt = landT;
        aL = amp * 0.85f * sinf(pl); aR = amp * 0.85f * sinf(pr);
        kL = amp * 0.95f * fmaxf(0, cosf(pl)); kR = amp * 0.95f * fmaxf(0, cosf(pr));
        uL = -aL * 0.9f; uR = -aR * 0.9f;
        eL = eR = 0.25f + amp * 0.9f;
        aL += 0.55f * lt; aR += 0.55f * lt; kL += 1.1f * lt; kR += 1.1f * lt;
        lean += 0.45f * lt; uL += 0.6f * lt; uR += 0.6f * lt;
        float fl = 0.5f * cosf(aL) + 0.5f * cosf(aL - kL), fr = 0.5f * cosf(aR) + 0.5f * cosf(aR - kR);
        hipH = fmaxf(fl, fr) + 0.15f + sinf(animT * 2.2f) * 0.012f * (1.0f - amp);
    } else if (mode == 1) {                // montee du saut
        aL = 0.9f; kL = 1.3f; aR = -0.3f; kR = 1.0f; sL = sR = 0.1f;
        uR = 2.5f; eR = 0.2f; uL = 0.9f; eL = 0.4f; pL = 0.6f; pR = 0.2f;
        lean = 0.15f; hipH = 1.1f;
    } else if (mode == 2) {                // chute
        float w = sinf(animT * 9.0f) * 0.12f;
        aL = 0.25f + w; aR = -0.1f - w; kL = kR = 0.5f; sL = sR = 0.25f;
        uL = uR = 2.3f + w; eL = eR = 0.3f; pL = pR = 0.7f;
        lean = 0.12f; hipH = 1.1f;
    } else {                               // swing : jambes en arriere, bras droit sur la toile
        aL = -0.7f; kL = 1.0f; aR = 0.2f + sinf(animT * 6.0f) * 0.15f; kR = 0.9f;
        sL = sR = 0.1f;
        uL = -0.9f; eL = 0.5f; pL = 0.4f;
        lean = 0.5f + fminf(0.3f, hsp * 0.01f); hipH = 1.1f;
    }

    V3 HP = v3(pos.x, pos.y + hipH, pos.z);
    V3 tD = norm(v3(bF.x * sinf(lean), cosf(lean), bF.z * sinf(lean)));

    drawLeg(HP, -1.0f, aL, kL, sL);
    drawLeg(HP, 1.0f, aR, kR, sR);
    limb(HP, tD, 0.18f, 0.27f, 25, 40, 90);                                  // bassin
    limb(add(HP, mul(tD, 0.15f)), tD, 0.12f, 0.285f, 245, 205, 40);          // ceinture
    limb(add(HP, mul(tD, 0.18f)), tD, 0.77f, 0.26f, 30, 130, 190);           // torse
    limb(add(add(add(HP, mul(tD, 0.78f)), mul(bR, -0.42f)), v3(0, 0, 0)), bR, 0.84f, 0.15f, 30, 130, 190);   // epaules
    limb(add(add(HP, mul(tD, 0.45f)), mul(bF, 0.22f)), tD, 0.32f, 0.1f, 245, 205, 40);                       // embleme
    V3 hd = add(HP, mul(tD, 0.95f));
    limb(hd, tD, 0.55f, 0.25f, 30, 35, 70);                                  // tete
    V3 eye = add(add(hd, mul(tD, 0.3f)), mul(bF, 0.22f));
    limb(add(eye, mul(bR, -0.11f)), tD, 0.13f, 0.06f, 250, 250, 250);       // yeux
    limb(add(eye, mul(bR, 0.11f)), tD, 0.13f, 0.06f, 250, 250, 250);

    V3 shL = add(add(HP, mul(tD, 0.82f)), mul(bR, -0.46f));
    V3 shR = add(add(HP, mul(tD, 0.82f)), mul(bR, 0.46f));
    drawArmDir(shL, dirA(uL, -pL), dirA(uL + eL, -pL * 0.6f));
    if (mode == 3) {
        V3 dA = norm(sub(anchor, shR));
        handPos = drawArmDir(shR, dA, dA);
    } else {
        drawArmDir(shR, dirA(uR, pR), dirA(uR + eR, pR * 0.6f));
    }
}

static void drawShadow(void) {
    float g = groundAt(pos.x, pos.z, pos.y);
    float sh = 1.0f - (pos.y - g) * 0.04f;
    if (sh < 0.3f) sh = 0.3f;
    float r = 0.9f * sh;
    flatQuad(pos.x - r, pos.z - r, pos.x + r, pos.z + r, g + 0.03f, 35, 35, 42);
}

static int camInside(void) {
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
}

static void render(float dt) {
    for (int x = 0; x < W; x++) memcpy(fb + x * H * 3, skyCol, H * 3);
    memset(zbuf, 0, sizeof(zbuf));

    V3 fwd = v3(sinf(yaw), 0, cosf(yaw));
    camSmooth = add(camSmooth, mul(sub(add(pos, v3(0, 1.7f, 0)), camSmooth), 1.0f - expf(-14.0f * dt)));
    float hsp = sqrtf(vel.x * vel.x + vel.z * vel.z);
    float want = 11.0f + hsp * 0.1f, d = want;
    for (;;) {                              // la camera ne traverse pas les immeubles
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
    if (swinging) {
        line3d(handPos, anchor, 255, 255, 255);
        box(anchor.x - 0.4f, anchor.y - 0.4f, anchor.z - 0.4f, anchor.x + 0.4f, anchor.y + 0.4f, anchor.z + 0.4f, 255, 255, 255);
    }
}

int main(void) {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    consoleInit(GFX_BOTTOM, NULL);
    osSetSpeedupEnable(true);               // New 3DS : 804 MHz (sans effet sur l'ancienne)

    buildSky();
    buildCity();
    pos = v3(0, 0, 9.0f);
    vel = v3(0, 0, 0);
    prevPos = pos;
    camSmooth = add(pos, v3(0, 1.7f, 0));

    printf("\x1b[1;1H  === WEB SWING v2 ===\n\n");
    printf("  Pad : se deplacer\n");
    printf("  A : sauter\n");
    printf("  R (maintenir) : toile / swing\n");
    printf("  A pendant le swing : saut\n");
    printf("  Croix G/D : tourner camera\n");
    printf("  Croix H/B : hauteur camera\n");
    printf("  L : camera derriere soi\n");
    printf("  C-stick : camera (New 3DS)\n");
    printf("  START : quitter\n");

    u64 last = osGetTime(), fpsT = last;
    int frames = 0;
    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld();
        if (down & KEY_START) break;

        u64 now = osGetTime();
        float dt = (now - last) / 1000.0f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.001f) dt = 0.001f;

        update(dt, down, held);
        fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
        render(dt);

        frames++;
        if (now - fpsT >= 1000) {
            printf("\x1b[13;1H  FPS: %2d   Hauteur: %5.1f   Vitesse: %5.1f   \n", frames, pos.y,
                   sqrtf(vel.x * vel.x + vel.z * vel.z));
            frames = 0; fpsT = now;
        }
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
    gfxExit();
    return 0;
}
