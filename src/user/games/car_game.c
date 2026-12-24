#include "../lib/libmight.h"
#include "car_game.h"

#define MAX_W 1366
#define MAX_H 768

static uint32_t* fb = 0;
static uint32_t scr_w = 800;
static uint32_t scr_h = 600;
static int32_t vp_x = 0;
static int32_t vp_y = 0;
static int32_t vp_w = 800;
static int32_t vp_h = 600;

typedef struct { float x, y, z; } vec3;
typedef struct { int32_t x, y; float z; int valid; } p2d;

static float f_abs(float v) { return v < 0.0f ? -v : v; }
static float f_clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static float f_sin(float x) {
    const float pi = 3.14159265f;
    while (x > pi) x -= 2.0f * pi;
    while (x < -pi) x += 2.0f * pi;
    float x2 = x * x;
    return x * (1.0f - x2 / 6.0f + (x2 * x2) / 120.0f);
}

static uint32_t shade_col(uint32_t col, float lum) {
    lum = f_clamp(lum, 0.25f, 1.25f);
    uint32_t r = (uint32_t)f_clamp(((col >> 16) & 0xFF) * lum, 0.0f, 255.0f);
    uint32_t g = (uint32_t)f_clamp(((col >> 8) & 0xFF) * lum, 0.0f, 255.0f);
    uint32_t b = (uint32_t)f_clamp((col & 0xFF) * lum, 0.0f, 255.0f);
    return (r << 16) | (g << 8) | b;
}

static uint32_t lerp_col(uint32_t c1, uint32_t c2, uint32_t t, uint32_t max_t) {
    if (max_t == 0) return c1;
    uint32_t inv = max_t - t;
    uint32_t r = (((c1 >> 16) & 0xFF) * inv + ((c2 >> 16) & 0xFF) * t) / max_t;
    uint32_t g = (((c1 >> 8) & 0xFF) * inv + ((c2 >> 8) & 0xFF) * t) / max_t;
    uint32_t b = ((c1 & 0xFF) * inv + (c2 & 0xFF) * t) / max_t;
    return (r << 16) | (g << 8) | b;
}

static void fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t col) {
    if (!fb || w <= 0 || h <= 0) return;
    if (x < vp_x) { w -= (vp_x - x); x = vp_x; }
    if (y < vp_y) { h -= (vp_y - y); y = vp_y; }
    if (x + w > vp_x + vp_w) w = (vp_x + vp_w) - x;
    if (y + h > vp_y + vp_h) h = (vp_y + vp_h) - y;
    if (w <= 0 || h <= 0) return;
    for (int32_t r = y; r < y + h; r++) {
        uint32_t* row = &fb[(uint32_t)r * scr_w + (uint32_t)x];
        for (int32_t c = 0; c < w; c++) row[c] = col;
    }
}

static void draw_digit(int32_t x, int32_t y, int d, uint32_t col, int32_t s) {
    static const uint8_t segs[10] = {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
    };
    if (d < 0 || d > 9) return;
    uint8_t m = segs[d];
    if (m & 0x01) fill_rect(x + s, y, s * 3, s, col);
    if (m & 0x02) fill_rect(x + s * 4, y + s, s, s * 3, col);
    if (m & 0x04) fill_rect(x + s * 4, y + s * 5, s, s * 3, col);
    if (m & 0x08) fill_rect(x + s, y + s * 8, s * 3, s, col);
    if (m & 0x10) fill_rect(x, y + s * 5, s, s * 3, col);
    if (m & 0x20) fill_rect(x, y + s, s, s * 3, col);
    if (m & 0x40) fill_rect(x + s, y + s * 4, s * 3, s, col);
}

static void draw_number(int32_t x, int32_t y, int32_t val, uint32_t col, int32_t s) {
    if (val < 0) val = 0;
    char buf[12];
    int len = 0;
    if (val == 0) buf[len++] = 0;
    else {
        while (val > 0 && len < 10) {
            buf[len++] = (char)(val % 10);
            val /= 10;
        }
    }
    for (int i = len - 1; i >= 0; i--) {
        draw_digit(x, y, buf[i], col, s);
        x += s * 6;
    }
}

static p2d project(vec3 v, float cam_x, float cam_y, float cam_z) {
    p2d out = {0, 0, 0.0f, 0};
    float rx = v.x - cam_x;
    float ry = v.y - cam_y;
    float rz = v.z - cam_z;
    if (rz < 0.25f) return out;
    float fov = (float)vp_h * 0.85f;
    out.x = vp_x + (int32_t)((float)vp_w * 0.5f + (rx / rz) * fov);
    out.y = vp_y + (int32_t)((float)vp_h * 0.48f - (ry / rz) * fov);
    out.z = rz;
    out.valid = 1;
    return out;
}

static void draw_tri_2d(p2d a, p2d b, p2d c, uint32_t col) {
    if (!a.valid || !b.valid || !c.valid) return;
    if (a.y > b.y) { p2d t = a; a = b; b = t; }
    if (a.y > c.y) { p2d t = a; a = c; c = t; }
    if (b.y > c.y) { p2d t = b; b = c; c = t; }
    if (c.y < 0 || a.y >= (int32_t)scr_h) return;

    int32_t total_h = c.y - a.y;
    if (total_h == 0) return;

    int32_t y_start = a.y < vp_y ? vp_y : a.y;
    int32_t y_end = c.y >= vp_y + vp_h ? vp_y + vp_h - 1 : c.y;

    for (int32_t y = y_start; y <= y_end; y++) {
        int second_half = y > b.y || b.y == a.y;
        int32_t seg_h = second_half ? (c.y - b.y) : (b.y - a.y);
        if (seg_h == 0) seg_h = 1;
        float alpha = (float)(y - a.y) / (float)total_h;
        float beta = second_half ? (float)(y - b.y) / (float)seg_h
                                 : (float)(y - a.y) / (float)seg_h;
        int32_t ax = a.x + (int32_t)((float)(c.x - a.x) * alpha);
        int32_t bx = second_half ? b.x + (int32_t)((float)(c.x - b.x) * beta)
                                 : a.x + (int32_t)((float)(b.x - a.x) * beta);
        if (ax > bx) { int32_t t = ax; ax = bx; bx = t; }
        if (ax < vp_x) ax = vp_x;
        if (bx >= vp_x + vp_w) bx = vp_x + vp_w - 1;
        if (ax <= bx) {
            uint32_t* row = &fb[(uint32_t)y * scr_w];
            for (int32_t x = ax; x <= bx; x++) row[x] = col;
        }
    }
}

static void draw_quad_3d(vec3 v0, vec3 v1, vec3 v2, vec3 v3,
                         float cx, float cy, float cz, uint32_t col) {
    p2d p0 = project(v0, cx, cy, cz);
    p2d p1 = project(v1, cx, cy, cz);
    p2d p2 = project(v2, cx, cy, cz);
    p2d p3 = project(v3, cx, cy, cz);
    draw_tri_2d(p0, p1, p2, col);
    draw_tri_2d(p0, p2, p3, col);
}

static void draw_box_3d(float x, float y, float z, float w, float h, float d,
                        float cx, float cy, float cz, uint32_t col) {
    float x0 = x - w * 0.5f, x1 = x + w * 0.5f;
    float y0 = y, y1 = y + h;
    float z0 = z, z1 = z + d;

    /* Top */
    draw_quad_3d((vec3){x0, y1, z0}, (vec3){x1, y1, z0}, (vec3){x1, y1, z1}, (vec3){x0, y1, z1},
                 cx, cy, cz, shade_col(col, 1.15f));
    /* Left/Right */
    if (cx < x0) {
        draw_quad_3d((vec3){x0, y0, z1}, (vec3){x0, y0, z0}, (vec3){x0, y1, z0}, (vec3){x0, y1, z1},
                     cx, cy, cz, shade_col(col, 0.80f));
    } else if (cx > x1) {
        draw_quad_3d((vec3){x1, y0, z0}, (vec3){x1, y0, z1}, (vec3){x1, y1, z1}, (vec3){x1, y1, z0},
                     cx, cy, cz, shade_col(col, 0.85f));
    }
    /* Back (facing camera) */
    draw_quad_3d((vec3){x0, y0, z0}, (vec3){x1, y0, z0}, (vec3){x1, y1, z0}, (vec3){x0, y1, z0},
                 cx, cy, cz, shade_col(col, 0.65f));
}

static void draw_car_3d(float x, float y, float z, float lean, uint32_t body_col,
                        int braking, float cx, float cy, float cz) {
    /* Soft ground shadow */
    draw_quad_3d((vec3){x - 1.25f, y + 0.02f, z - 0.1f}, (vec3){x + 1.25f, y + 0.02f, z - 0.1f},
                 (vec3){x + 1.25f, y + 0.02f, z + 3.8f}, (vec3){x - 1.25f, y + 0.02f, z + 3.8f},
                 cx, cy, cz, 0x090D14);
    /* 4 Wheels */
    draw_box_3d(x - 0.96f, y + 0.02f, z + 0.35f, 0.28f, 0.42f, 0.65f, cx, cy, cz, 0x111827);
    draw_box_3d(x + 0.96f, y + 0.02f, z + 0.35f, 0.28f, 0.42f, 0.65f, cx, cy, cz, 0x111827);
    draw_box_3d(x - 0.96f, y + 0.02f, z + 2.45f, 0.28f, 0.42f, 0.65f, cx, cy, cz, 0x111827);
    draw_box_3d(x + 0.96f, y + 0.02f, z + 2.45f, 0.28f, 0.42f, 0.65f, cx, cy, cz, 0x111827);

    /* Rear diffuser & twin exhausts */
    draw_box_3d(x + lean * 0.08f, y + 0.14f, z, 1.90f, 0.18f, 0.25f, cx, cy, cz, 0x1F2937);
    draw_box_3d(x - 0.55f + lean * 0.08f, y + 0.18f, z - 0.04f, 0.18f, 0.12f, 0.10f, cx, cy, cz, 0x9CA3AF);
    draw_box_3d(x + 0.55f + lean * 0.08f, y + 0.18f, z - 0.04f, 0.18f, 0.12f, 0.10f, cx, cy, cz, 0x9CA3AF);

    /* Main sculpted body */
    draw_box_3d(x + lean * 0.10f, y + 0.26f, z, 2.04f, 0.48f, 3.60f, cx, cy, cz, body_col);
    /* Tinted glass cabin & rear window */
    draw_box_3d(x + lean * 0.18f, y + 0.74f, z + 0.75f, 1.52f, 0.44f, 1.65f, cx, cy, cz, 0x0F172A);
    draw_box_3d(x + lean * 0.18f, y + 0.76f, z + 0.72f, 1.32f, 0.34f, 0.10f, cx, cy, cz, 0x38BDF8);

    /* Rear wing / spoiler on struts */
    draw_box_3d(x - 0.65f + lean * 0.14f, y + 0.74f, z + 0.12f, 0.08f, 0.22f, 0.20f, cx, cy, cz, 0x111827);
    draw_box_3d(x + 0.65f + lean * 0.14f, y + 0.74f, z + 0.12f, 0.08f, 0.22f, 0.20f, cx, cy, cz, 0x111827);
    draw_box_3d(x + lean * 0.15f, y + 0.94f, z + 0.04f, 2.02f, 0.08f, 0.36f, cx, cy, cz, shade_col(body_col, 0.75f));

    /* LED Taillights & license plate */
    uint32_t tail_col = braking ? 0xFF3333 : 0xB91C1C;
    draw_box_3d(x - 0.70f + lean * 0.10f, y + 0.50f, z - 0.03f, 0.46f, 0.14f, 0.06f, cx, cy, cz, tail_col);
    draw_box_3d(x + 0.70f + lean * 0.10f, y + 0.50f, z - 0.03f, 0.46f, 0.14f, 0.06f, cx, cy, cz, tail_col);
    draw_box_3d(x + lean * 0.10f, y + 0.42f, z - 0.03f, 0.44f, 0.14f, 0.05f, cx, cy, cz, 0xE5E7EB);
}

typedef struct { float x, z, spd; uint32_t col; } traffic_t;

static float g_car_x = 0.0f;
static float g_car_z = 0.0f;
static float g_speed = 0.0f;
static float g_steer = 0.0f;
static int g_hold_left = 0, g_hold_right = 0, g_hold_up = 0, g_hold_down = 0;
static uint32_t g_last_tick = 0;
static traffic_t g_traffic[5] = {
    { -2.2f, 45.0f, 22.0f, 0x3B82F6 },
    {  2.2f, 90.0f, 26.0f, 0x10B981 },
    {  0.0f, 135.0f, 19.0f, 0xF59E0B },
    { -2.4f, 180.0f, 24.0f, 0xA855F7 },
    {  2.0f, 230.0f, 21.0f, 0x06B6D4 }
};

void car_game_init(void) {
    g_car_x = 0.0f;
    g_car_z = 0.0f;
    g_speed = 0.0f;
    g_steer = 0.0f;
    g_hold_left = g_hold_right = g_hold_up = g_hold_down = 0;
    g_last_tick = might_get_ticks();
}

void car_game_handle_key(int32_t code) {
    if (code == MIGHT_KEY_LEFT || code == 'a' || code == 'A') { g_hold_left = 6; g_hold_right = 0; }
    if (code == MIGHT_KEY_RIGHT || code == 'd' || code == 'D') { g_hold_right = 6; g_hold_left = 0; }
    if (code == MIGHT_KEY_UP || code == 'w' || code == 'W') { g_hold_up = 8; g_hold_down = 0; }
    if (code == MIGHT_KEY_DOWN || code == 's' || code == 'S' || code == ' ') { g_hold_down = 6; g_hold_up = 0; }
}

void car_game_tick(uint32_t now) {
    if (now == g_last_tick) return;
    float dt = (float)(now - g_last_tick) / 30.0f;
    if (dt > 0.1f) dt = 0.1f;
    g_last_tick = now;

    if (g_hold_up > 0) { g_speed += 32.0f * dt; g_hold_up--; }
    else if (g_hold_down > 0) { g_speed -= 48.0f * dt; g_hold_down--; }
    else g_speed -= 6.0f * dt;
    g_speed = f_clamp(g_speed, 0.0f, 75.0f);

    if (g_hold_left > 0) { g_steer -= 8.0f * dt; g_hold_left--; }
    else if (g_hold_right > 0) { g_steer += 8.0f * dt; g_hold_right--; }
    else g_steer *= 0.82f;
    g_steer = f_clamp(g_steer, -1.0f, 1.0f);

    g_car_x += g_steer * (2.5f + g_speed * 0.16f) * dt;
    g_car_x = f_clamp(g_car_x, -5.2f, 5.2f);
    g_car_z += g_speed * dt;

    for (int i = 0; i < 5; i++) {
        g_traffic[i].z += g_traffic[i].spd * dt;
        if (g_traffic[i].z < g_car_z - 10.0f) {
            g_traffic[i].z = g_car_z + 180.0f + (float)(i * 25);
        }
        if (f_abs(g_traffic[i].z - (g_car_z + 6.0f)) < 3.6f &&
            f_abs(g_traffic[i].x - g_car_x) < 1.9f) {
            g_speed *= 0.45f;
            g_traffic[i].z += 12.0f;
        }
    }
}

void car_game_render(uint32_t* dst, uint32_t dst_w, uint32_t dst_h,
                     int32_t vx, int32_t vy, uint32_t vw, uint32_t vh) {
    if (!dst || vw == 0 || vh == 0) return;
    fb = dst;
    scr_w = dst_w;
    scr_h = dst_h;
    vp_x = vx;
    vp_y = vy;
    vp_w = (int32_t)vw;
    vp_h = (int32_t)vh;

    int32_t horizon = vp_y + vp_h / 2 - 10;
    for (int32_t y = vp_y; y < horizon; y++) {
        uint32_t c = lerp_col(0x0B132B, 0xF97316, (uint32_t)(y - vp_y), (uint32_t)(horizon - vp_y));
        fill_rect(vp_x, y, vp_w, 1, c);
    }
    /* Glowing sun & distant mountain range */
    int32_t sun_x = vp_x + vp_w * 3 / 4 - (int32_t)(g_car_x * 6.0f);
    int32_t sun_y = horizon - 38;
    fill_rect(sun_x - 22, sun_y - 22, 44, 44, 0xFDE047);
    fill_rect(sun_x - 16, sun_y - 16, 32, 32, 0xFEF9C3);
    for (int m = 0; m < 7; m++) {
        int32_t mx = vp_x + (m * vp_w) / 6 - (int32_t)(g_car_x * 4.0f);
        int32_t mh = 26 + ((m * 19) % 28);
        draw_tri_2d((p2d){mx - 90, horizon, 1.0f, 1},
                    (p2d){mx, horizon - mh, 1.0f, 1},
                    (p2d){mx + 90, horizon, 1.0f, 1}, 0x1E293B);
    }
    for (int32_t y = horizon; y < vp_y + vp_h; y++) {
        uint32_t c = lerp_col(0x166534, 0x052E16, (uint32_t)(y - horizon), (uint32_t)(vp_y + vp_h - horizon));
        fill_rect(vp_x, y, vp_w, 1, c);
    }

    float cam_x = g_car_x * 0.75f;
    float cam_y = 2.4f;
    float cam_z = g_car_z;
    float seg_len = 4.0f;
    int base_seg = (int)(g_car_z / seg_len);
    for (int i = 42; i >= 1; i--) {
        int idx = base_seg + i;
        float z0 = (float)idx * seg_len;
        float z1 = z0 + seg_len;
        float curve0 = f_sin((float)idx * 0.08f) * 3.5f;
        float curve1 = f_sin((float)(idx + 1) * 0.08f) * 3.5f;

        uint32_t road_col = (idx & 1) ? 0x334155 : 0x1E293B;
        uint32_t curb_col = (idx & 1) ? 0xEF4444 : 0xF8FAFC;

        draw_quad_3d((vec3){curve0 - 6.6f, 0.0f, z0}, (vec3){curve0 - 6.0f, 0.0f, z0},
                     (vec3){curve1 - 6.0f, 0.0f, z1}, (vec3){curve1 - 6.6f, 0.0f, z1},
                     cam_x, cam_y, cam_z, curb_col);
        draw_quad_3d((vec3){curve0 + 6.0f, 0.0f, z0}, (vec3){curve0 + 6.6f, 0.0f, z0},
                     (vec3){curve1 + 6.6f, 0.0f, z1}, (vec3){curve1 + 6.0f, 0.0f, z1},
                     cam_x, cam_y, cam_z, curb_col);
        draw_quad_3d((vec3){curve0 - 6.0f, 0.0f, z0}, (vec3){curve0 + 6.0f, 0.0f, z0},
                     (vec3){curve1 + 6.0f, 0.0f, z1}, (vec3){curve1 - 6.0f, 0.0f, z1},
                     cam_x, cam_y, cam_z, road_col);

        if (idx % 2 == 0) {
            draw_quad_3d((vec3){curve0 - 0.15f, 0.01f, z0}, (vec3){curve0 + 0.15f, 0.01f, z0},
                         (vec3){curve1 + 0.15f, 0.01f, z1}, (vec3){curve1 - 0.15f, 0.01f, z1},
                         cam_x, cam_y, cam_z, 0xFACC15);
        }
        if (idx % 3 == 0) {
            draw_box_3d(curve0 - 9.5f, 0.0f, z0, 0.6f, 1.8f, 0.6f, cam_x, cam_y, cam_z, 0x78350F);
            draw_box_3d(curve0 - 9.5f, 1.8f, z0 - 0.6f, 2.4f, 2.6f, 2.0f, cam_x, cam_y, cam_z, 0x16A34A);
            draw_box_3d(curve0 + 9.5f, 0.0f, z0, 0.6f, 1.8f, 0.6f, cam_x, cam_y, cam_z, 0x78350F);
            draw_box_3d(curve0 + 9.5f, 1.8f, z0 - 0.6f, 2.4f, 2.6f, 2.0f, cam_x, cam_y, cam_z, 0x15803D);
        }
    }

    for (int i = 0; i < 5; i++) {
        float tc = f_sin((g_traffic[i].z / seg_len) * 0.08f) * 3.5f;
        draw_car_3d(tc + g_traffic[i].x, 0.0f, g_traffic[i].z, 0.0f, g_traffic[i].col, 0, cam_x, cam_y, cam_z);
    }

    float pc = f_sin(((g_car_z + 6.0f) / seg_len) * 0.08f) * 3.5f;
    draw_car_3d(pc + g_car_x, 0.0f, g_car_z + 6.0f, g_steer, 0xEF4444, g_speed < 2.0f, cam_x, cam_y, cam_z);

    fill_rect(vp_x + 12, vp_y + 12, 180, 48, 0x0F172A);
    int32_t kmh = (int32_t)(g_speed * 3.4f);
    draw_number(vp_x + 22, vp_y + 18, kmh, 0x38BDF8, 3);
    fill_rect(vp_x + 22, vp_y + 48, (kmh * 150) / 255, 5, 0x22C55E);
}
