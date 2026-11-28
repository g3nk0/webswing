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
#define FOG1 250.0f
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

//@@WORLD
//@@DRAW
//@@PLAYER
