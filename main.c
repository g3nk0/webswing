// WebSwing 3DS - petit jeu de test : ville 3D + web swinging
// Rendu 3D logiciel (aucun shader), compile avec devkitARM + libctru.
#include <3ds.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define W 400
#define H 240
#define NEAR 0.3f
#define FOCAL 230.0f

typedef struct { float x, y, z; } V3;

static u8 *fb;
static float zbuf[W * H];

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

// ---------- Camera ----------
static V3 camPos, camR, camU, camF;

static V3 toView(V3 p) {
    V3 d = sub(p, camPos);
    return v3(dot(d, camR), dot(d, camU), dot(d, camF));
}

// ---------- Rasterisation ----------
static void raster(float x0, float y0, float z0, float x1, float y1, float z1,
                   float x2, float y2, float z2, u8 r, u8 g, u8 b) {
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabsf(area) < 1e-4f) return;

    int minx = (int)floorf(fminf(x0, fminf(x1, x2)));
    int maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
    int miny = (int)floorf(fminf(y0, fminf(y1, y2)));
    int maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > W - 1) maxx = W - 1;
    if (maxy > H - 1) maxy = H - 1;
    if (minx > maxx || miny > maxy) return;

    float inv = 1.0f / area;
    float d0x = -(y2 - y1) * inv;
    float d1x = -(y0 - y2) * inv;
    float d2x = -(y1 - y0) * inv;
    float px0 = minx + 0.5f;

    for (int y = miny; y <= maxy; y++) {
        float py = y + 0.5f;
        float w0 = ((x2 - x1) * (py - y1) - (y2 - y1) * (px0 - x1)) * inv;
        float w1 = ((x0 - x2) * (py - y2) - (y0 - y2) * (px0 - x2)) * inv;
        float w2 = ((x1 - x0) * (py - y0) - (y1 - y0) * (px0 - x0)) * inv;
        for (int x = minx; x <= maxx; x++) {
            if (w0 >= 0 && w1 >= 0 && w2 >= 0) {
                float z = w0 * z0 + w1 * z1 + w2 * z2; // z = 1/profondeur
                int idx = x * H + (H - 1 - y);
                if (z > zbuf[idx]) {
                    zbuf[idx] = z;
                    u8 *p = fb + idx * 3;
                    p[0] = b; p[1] = g; p[2] = r;
                }
            }
            w0 += d0x; w1 += d1x; w2 += d2x;
        }
    }
}

// polygone convexe (<=4 sommets) en espace camera, avec clipping near
static void drawPoly(V3 *in, int n, u8 r, u8 g, u8 b) {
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
    float sx[8], sy[8], iz[8];
    for (int i = 0; i < m; i++) {
        iz[i] = 1.0f / out[i].z;
        sx[i] = W / 2 + out[i].x * iz[i] * FOCAL;
        sy[i] = H / 2 - out[i].y * iz[i] * FOCAL;
    }
    for (int i = 1; i < m - 1; i++)
        raster(sx[0], sy[0], iz[0], sx[i], sy[i], iz[i], sx[i + 1], sy[i + 1], iz[i + 1], r, g, b);
}

static void box(float x0, float y0, float z0, float x1, float y1, float z1, u8 r, u8 g, u8 b) {
    V3 c[8];
    for (int i = 0; i < 8; i++)
        c[i] = toView(v3((i & 1) ? x1 : x0, (i & 2) ? y1 : y0, (i & 4) ? z1 : z0));
    static const int F[6][4] = {{2, 3, 7, 6}, {0, 1, 5, 4}, {1, 3, 7, 5},
                                {0, 2, 6, 4}, {4, 5, 7, 6}, {0, 1, 3, 2}};
    static const float S[6] = {1.0f, 0.4f, 0.8f, 0.6f, 0.7f, 0.9f};
    for (int f = 0; f < 6; f++) {
        V3 q[4] = {c[F[f][0]], c[F[f][1]], c[F[f][2]], c[F[f][3]]};
        drawPoly(q, 4, (u8)(r * S[f]), (u8)(g * S[f]), (u8)(b * S[f]));
    }
}

static void groundQuad(float x0, float z0, float x1, float z1, u8 r, u8 g, u8 b) {
    V3 q[4] = {toView(v3(x0, 0, z0)), toView(v3(x1, 0, z0)),
               toView(v3(x1, 0, z1)), toView(v3(x0, 0, z1))};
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
typedef struct { float x0, z0, x1, z1, h; u8 r, g, b; } Building;
#define GRID 2
#define NB ((2 * GRID + 1) * (2 * GRID + 1))
static Building bld[NB];
static int nbld = 0;

static void buildCity(void) {
    static const u8 pal[4][3] = {{150, 70, 70}, {70, 95, 150}, {120, 120, 130}, {190, 160, 100}};
    nbld = 0;
    for (int i = -GRID; i <= GRID; i++) {
        for (int j = -GRID; j <= GRID; j++) {
            if (i == 0 && j == 0) continue; // place centrale = point de depart
            u32 hs = (u32)(i + 5) * 73856093u ^ (u32)(j + 5) * 19349663u;
            Building *b = &bld[nbld++];
            b->x0 = i * 50 - 15; b->x1 = i * 50 + 15;
            b->z0 = j * 50 - 15; b->z1 = j * 50 + 15;
            b->h = 14.0f + (float)((hs >> 4) % 6) * 8.0f;
            int c = (hs >> 8) % 4;
            b->r = pal[c][0]; b->g = pal[c][1]; b->b = pal[c][2];
        }
    }
}

// ---------- Joueur ----------
static V3 pos, vel, prevPos, anchor;
static int onGround = 1, swinging = 0;
static float ropeLen = 0, yaw = 0;

static void collide(void) {
    const float r = 0.5f;
    onGround = 0;
    for (int i = 0; i < nbld; i++) {
        Building *b = &bld[i];
        if (pos.x + r > b->x0 && pos.x - r < b->x1 && pos.z + r > b->z0 && pos.z - r < b->z1 && pos.y < b->h) {
            if (prevPos.y >= b->h - 0.3f) {
                pos.y = b->h;
                if (vel.y < 0) vel.y = 0;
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
    if (pos.y <= 0) {
        pos.y = 0;
        if (vel.y < 0) vel.y = 0;
        onGround = 1;
    }
    if (pos.x > 140) pos.x = 140;
    if (pos.x < -140) pos.x = -140;
    if (pos.z > 140) pos.z = 140;
    if (pos.z < -140) pos.z = -140;
}

static void update(float dt, u32 down, u32 held, u32 up) {
    // camera
    if (held & KEY_DRIGHT) yaw += 2.2f * dt;
    if (held & KEY_DLEFT) yaw -= 2.2f * dt;
    V3 fwd = v3(sinf(yaw), 0, cosf(yaw));
    V3 right = v3(cosf(yaw), 0, -sinf(yaw));

    circlePosition cp;
    hidCircleRead(&cp);
    float sx = fabsf((float)cp.dx) > 15 ? cp.dx / 156.0f : 0;
    float sy = fabsf((float)cp.dy) > 15 ? cp.dy / 156.0f : 0;
    V3 dir = add(mul(fwd, sy), mul(right, sx));
    float mag = sqrtf(dot(dir, dir));
    if (mag > 1) dir = mul(dir, 1.0f / mag);

    // saut
    if ((down & KEY_A)) {
        if (onGround) { vel.y = 15.0f; onGround = 0; }
        else if (swinging) { swinging = 0; vel.y += 9.0f; } // saut depuis la toile
    }

    // toile
    if (down & KEY_R) {
        V3 d;
        float hv = sqrtf(vel.x * vel.x + vel.z * vel.z);
        if (mag > 0.3f) d = norm(dir);
        else if (hv > 3) d = norm(v3(vel.x, 0, vel.z));
        else d = fwd;
        if (onGround) { vel.y = 9.0f; onGround = 0; }
        V3 hand = add(pos, v3(0, 1.7f, 0));
        anchor = add(hand, add(mul(d, 9.0f), v3(0, 15.0f, 0)));
        ropeLen = sqrtf(dot(sub(hand, anchor), sub(hand, anchor)));
        vel = add(vel, mul(d, 5.0f));
        swinging = 1;
    }
    if (up & KEY_R) swinging = 0;
    if (!(held & KEY_R)) swinging = 0;

    // mouvement
    if (onGround && !swinging) {
        float tx = dir.x * 11.0f, tz = dir.z * 11.0f;
        float a = (mag > 0.05f ? 70.0f : 50.0f) * dt;
        vel.x += fmaxf(-a, fminf(a, tx - vel.x));
        vel.z += fmaxf(-a, fminf(a, tz - vel.z));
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

    // contrainte de la corde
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
    collide();
}

static void drawPlayer(void) {
    float x = pos.x, y = pos.y, z = pos.z;
    // jambes
    box(x - 0.40f, y, z - 0.25f, x - 0.05f, y + 0.9f, z + 0.25f, 25, 40, 90);
    box(x + 0.05f, y, z - 0.25f, x + 0.40f, y + 0.9f, z + 0.25f, 25, 40, 90);
    // torse
    box(x - 0.45f, y + 0.9f, z - 0.30f, x + 0.45f, y + 1.9f, z + 0.30f, 30, 130, 190);
    box(x - 0.15f, y + 1.1f, z - 0.32f, x + 0.15f, y + 1.7f, z + 0.32f, 245, 205, 40);
    // bras
    box(x - 0.78f, y + 0.95f, z - 0.20f, x - 0.45f, y + 1.85f, z + 0.20f, 30, 130, 190);
    box(x + 0.45f, y + 0.95f, z - 0.20f, x + 0.78f, y + 1.85f, z + 0.20f, 30, 130, 190);
    // tete
    box(x - 0.30f, y + 1.9f, z - 0.30f, x + 0.30f, y + 2.5f, z + 0.30f, 235, 235, 240);
}

static void render(void) {
    // ciel + z-buffer
    for (int i = 0; i < W * H; i++) {
        u8 *p = fb + i * 3;
        p[0] = 235; p[1] = 190; p[2] = 135;
    }
    memset(zbuf, 0, sizeof(zbuf));

    V3 fwd = v3(sinf(yaw), 0, cosf(yaw));
    V3 target = add(pos, v3(0, 1.5f, 0));
    camPos = add(sub(target, mul(fwd, 10.0f)), v3(0, 4.0f, 0));
    camF = norm(sub(target, camPos));
    camR = norm(cross(v3(0, 1, 0), camF));
    camU = cross(camF, camR);

    // sol (route) + trottoirs
    groundQuad(-160, -160, 160, 160, 60, 60, 66);
    for (int i = -GRID; i <= GRID; i++)
        for (int j = -GRID; j <= GRID; j++)
            box(i * 50 - 17, 0, j * 50 - 17, i * 50 + 17, 0.25f, j * 50 + 17, 150, 150, 150);

    for (int i = 0; i < nbld; i++) {
        Building *b = &bld[i];
        box(b->x0, 0.25f, b->z0, b->x1, b->h, b->z1, b->r, b->g, b->b);
    }

    drawPlayer();

    if (swinging) {
        line3d(add(pos, v3(0, 1.7f, 0)), anchor, 255, 255, 255);
        box(anchor.x - 0.4f, anchor.y - 0.4f, anchor.z - 0.4f, anchor.x + 0.4f, anchor.y + 0.4f, anchor.z + 0.4f, 255, 255, 255);
    }
}

int main(void) {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    consoleInit(GFX_BOTTOM, NULL);

    buildCity();
    pos = v3(0, 0, 0);
    vel = v3(0, 0, 0);
    prevPos = pos;

    printf("\x1b[1;1H  === WEB SWING (test) ===\n\n");
    printf("  Pad : se deplacer\n");
    printf("  D-pad gauche/droite : camera\n");
    printf("  A : sauter\n");
    printf("  R (maintenir) : toile / swing\n");
    printf("  A pendant le swing : saut\n");
    printf("  START : quitter\n");

    u64 last = osGetTime();
    int frame = 0;

    while (aptMainLoop()) {
        hidScanInput();
        u32 down = hidKeysDown(), held = hidKeysHeld(), up = hidKeysUp();
        if (down & KEY_START) break;

        u64 now = osGetTime();
        float dt = (now - last) / 1000.0f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt < 0.001f) dt = 0.001f;

        update(dt, down, held, up);

        fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
        render();

        if ((frame++ % 15) == 0)
            printf("\x1b[10;1H  Hauteur: %5.1f   Vitesse: %5.1f   \n", pos.y,
                   sqrtf(vel.x * vel.x + vel.z * vel.z));

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    gfxExit();
    return 0;
}
