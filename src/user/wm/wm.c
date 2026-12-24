#include "../lib/libmight.h"
#include "../lib/lang.h"
#include "../../lib/sha256.h"
#include "../../drivers/font_hy.h"
#include "font8x16_aa.h"
#include "vnc_server.h"
#include "icons.h"
#include "../../browser/browser.h"
#include "../games/car_game.h"

#define WM_MAX_WIDTH 1366
#define WM_MAX_HEIGHT 768
#define MAX_WINDOWS 8
#define TASK_MANAGER_MAX_PROCESSES 16
#define TASK_MANAGER_ROW_HEIGHT 22
#define TERMINAL_HISTORY_LINES 128
#define TERMINAL_LINE_LENGTH 128
#define WINDOW_TITLEBAR_HEIGHT 44
#define TASKBAR_HEIGHT 54

#define COLOR_WINDOW      0x111B2C
#define COLOR_TITLEBAR    0x263955
#define COLOR_PANEL       0x172337
#define COLOR_TEXT        0xE8EEF8
#define COLOR_MUTED       0x93A4BC
#define COLOR_BLUE        0x61AFEF
#define COLOR_GREEN       0x72D6A0
#define COLOR_BORDER      0x435B78

enum window_kind {
    WINDOW_WELCOME,
    WINDOW_TERMINAL,
    WINDOW_SYSTEM,
    WINDOW_ABOUT,
    WINDOW_FILES,
    WINDOW_SETTINGS,
    WINDOW_TASKS,
    WINDOW_BROWSER,
    WINDOW_EDITOR,
    WINDOW_VAULT,
    WINDOW_CAR
};

struct window {
    uint32_t kind;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint8_t visible;
    uint8_t minimized;
    uint8_t maximized;
    int32_t restore_x;
    int32_t restore_y;
    int32_t restore_width;
    int32_t restore_height;
};

static uint32_t desktop_buffer[WM_MAX_WIDTH * WM_MAX_HEIGHT];
static uint8_t wallpaper_pixels[WM_MAX_WIDTH * WM_MAX_HEIGHT * 3];
static uint32_t cursor_patch[16 * 16];
static uint32_t screen_width;
static uint32_t screen_height;
static char current_wallpaper[48];
static int wallpaper_loaded;
static int wallpaper_is_bmp;
static uint32_t wallpaper_width;
static uint32_t wallpaper_height;
static uint32_t wallpaper_pixel_offset;
static uint32_t wallpaper_row_stride;
static uint16_t wallpaper_bits_per_pixel;
static int wallpaper_top_down;
static struct window windows[MAX_WINDOWS];
static int window_order[MAX_WINDOWS];
static int window_count;
static int focused_window = -1;
static int dragging_window = -1;
static int resizing_window = -1;
static int32_t drag_offset_x;
static int32_t drag_offset_y;
static int32_t cursor_x;
static int32_t cursor_y;
static uint32_t previous_mouse_buttons;
static struct might_input_event input_event;
static struct might_file_entry file_entries[32];
static int file_entry_count;
static int selected_file = -1;
static char file_preview[160];
static char current_directory[MIGHT_PATH_MAX] = "/";
static struct might_process_info task_processes[TASK_MANAGER_MAX_PROCESSES];
static int task_process_count;
static int task_selected_process = -1;
static uint32_t task_process_scroll;
static uint32_t last_task_refresh_second = UINT32_MAX;
static int task_refresh_error;
static char task_status[40];

static char terminal_lines[TERMINAL_HISTORY_LINES][TERMINAL_LINE_LENGTH];
static uint32_t terminal_line_start;
static uint32_t terminal_line_count = 1;
static uint32_t terminal_column;
static uint32_t terminal_scroll;
static int desktop_dirty = 1;
static int cursor_moved;
static int32_t presented_cursor_x;
static int32_t presented_cursor_y;

static const uint8_t font[36][5] = {
    {0x7C,0x12,0x11,0x12,0x7C}, {0x7F,0x49,0x49,0x49,0x36},
    {0x3E,0x41,0x41,0x41,0x22}, {0x7F,0x41,0x41,0x22,0x1C},
    {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F},
    {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01},
    {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F},
    {0x3E,0x41,0x41,0x41,0x3E}, {0x7F,0x09,0x09,0x09,0x06},
    {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01},
    {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F},
    {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43},
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x62,0x51,0x49,0x49,0x46}, {0x22,0x41,0x49,0x49,0x36},
    {0x18,0x14,0x12,0x7F,0x10}, {0x2F,0x49,0x49,0x49,0x31},
    {0x3E,0x49,0x49,0x49,0x32}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x26,0x49,0x49,0x49,0x3E}
};

static const uint8_t lowercase_font[26][5] = {
    {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38},
    {0x38,0x44,0x44,0x44,0x28}, {0x38,0x44,0x44,0x48,0x7F},
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02},
    {0x0C,0x52,0x52,0x52,0x3E}, {0x7F,0x08,0x04,0x04,0x78},
    {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00},
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00},
    {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78},
    {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08},
    {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08},
    {0x48,0x54,0x54,0x54,0x24}, {0x04,0x3F,0x44,0x40,0x20},
    {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C},
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44},
    {0x0C,0x50,0x50,0x50,0x3C}, {0x44,0x64,0x54,0x4C,0x44}
};

static void fill_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color) {
    if (width <= 0 || height <= 0 || x >= (int32_t)screen_width || y >= (int32_t)screen_height) return;
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (width > (int32_t)screen_width - x) width = (int32_t)screen_width - x;
    if (height > (int32_t)screen_height - y) height = (int32_t)screen_height - y;
    if (width <= 0 || height <= 0) return;

    for (int32_t row = y; row < y + height; row++) {
        uint32_t* pixels = &desktop_buffer[(uint32_t)row * screen_width + (uint32_t)x];
        for (int32_t column = 0; column < width; column++) pixels[column] = color;
    }
}

static void outline_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color) {
    if (width <= 0 || height <= 0) return;
    fill_rect(x, y, width, 1, color);
    fill_rect(x, y + height - 1, width, 1, color);
    fill_rect(x, y, 1, height, color);
    fill_rect(x + width - 1, y, 1, height, color);
}

static uint32_t shade_color(uint32_t top, uint32_t bottom, uint32_t step, uint32_t count) {
    if (count < 2) return top;
    uint32_t inverse = count - 1 - step;
    uint32_t red = (((top >> 16) & 0xFF) * inverse + ((bottom >> 16) & 0xFF) * step) / (count - 1);
    uint32_t green = (((top >> 8) & 0xFF) * inverse + ((bottom >> 8) & 0xFF) * step) / (count - 1);
    uint32_t blue = ((top & 0xFF) * inverse + (bottom & 0xFF) * step) / (count - 1);
    return (red << 16) | (green << 8) | blue;
}

static void fill_gradient_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                              uint32_t top, uint32_t bottom) {
    if (height <= 0) return;
    for (int32_t row = 0; row < height; row++) {
        fill_rect(x, y + row, width, 1,
                  shade_color(top, bottom, (uint32_t)row, (uint32_t)height));
    }
}

static void draw_beveled_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                              uint32_t top, uint32_t bottom, int raised, int shadow) {
    if (width < 3 || height < 3) return;
    if (shadow && raised) {
        fill_rect(x + 4, y + 5, width, height, 0x080D17);
        fill_rect(x + 2, y + 3, width, height, 0x0B1422);
    }
    fill_gradient_rect(x, y, width, height, top, bottom);
    uint32_t upper = raised ? 0x7188A6 : 0x101827;
    uint32_t left = raised ? 0x536B89 : 0x121C2B;
    uint32_t lower = raised ? 0x0A111D : 0x4C6481;
    uint32_t right = raised ? 0x111B2A : 0x3D5471;
    fill_rect(x, y, width, 1, upper);
    fill_rect(x, y, 1, height, left);
    fill_rect(x + 1, y + 1, width - 2, 1, raised ? 0x3B526F : 0x18263A);
    fill_rect(x + 1, y + height - 2, width - 2, 1, lower);
    fill_rect(x + width - 2, y + 1, 1, height - 2, right);
    fill_rect(x, y + height - 1, width, 1, raised ? 0x060B13 : 0x7188A6);
    fill_rect(x + width - 1, y, 1, height, raised ? 0x060B13 : 0x647B98);
}

static uint8_t glyph_column(char character, uint32_t column) {
    if (character >= 'a' && character <= 'z') return lowercase_font[character - 'a'][column];
    if (character >= 'A' && character <= 'Z') return font[character - 'A'][column];
    if (character >= '0' && character <= '9') return font[26 + character - '0'][column];
    switch (character) {
        case '.': { const uint8_t glyph[5] = {0,0,0x60,0x60,0}; return glyph[column]; }
        case ':': { const uint8_t glyph[5] = {0,0x36,0x36,0,0}; return glyph[column]; }
        case '-': { const uint8_t glyph[5] = {0x08,0x08,0x08,0x08,0x08}; return glyph[column]; }
        case '/': { const uint8_t glyph[5] = {0x60,0x18,0x06,0x01,0}; return glyph[column]; }
        case '+': { const uint8_t glyph[5] = {0x08,0x08,0x3E,0x08,0x08}; return glyph[column]; }
        case '|': { const uint8_t glyph[5] = {0,0,0x7F,0,0}; return glyph[column]; }
        case '!': { const uint8_t glyph[5] = {0,0,0x5F,0,0}; return glyph[column]; }
        case '>': { const uint8_t glyph[5] = {0x41,0x22,0x14,0x08,0}; return glyph[column]; }
        case '_': { const uint8_t glyph[5] = {0x40,0x40,0x40,0x40,0x40}; return glyph[column]; }
        default: return 0;
    }
}

static uint32_t utf8_next(const char** s) {
    const unsigned char* p = (const unsigned char*)(*s);
    if (!p || !*p) return 0;
    if (p[0] < 0x80) {
        (*s)++;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        *s += 2;
        return cp;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(p[0] & 0x0F) << 12) |
                      ((uint32_t)(p[1] & 0x3F) << 6) |
                      (uint32_t)(p[2] & 0x3F);
        *s += 3;
        return cp;
    }
    (*s)++;
    return '?';
}

static void blend_rect(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color, uint8_t alpha) {
    if (alpha == 0 || width <= 0 || height <= 0) return;
    if (alpha == 255) {
        fill_rect(x, y, width, height, color);
        return;
    }
    if (x >= (int32_t)screen_width || y >= (int32_t)screen_height) return;
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (width > (int32_t)screen_width - x) width = (int32_t)screen_width - x;
    if (height > (int32_t)screen_height - y) height = (int32_t)screen_height - y;
    if (width <= 0 || height <= 0) return;

    uint32_t fg_r = (color >> 16) & 0xFF;
    uint32_t fg_g = (color >> 8) & 0xFF;
    uint32_t fg_b = color & 0xFF;
    uint32_t a = alpha;
    uint32_t inv = 255 - a;

    for (int32_t row = y; row < y + height; row++) {
        uint32_t* pixels = &desktop_buffer[(uint32_t)row * screen_width + (uint32_t)x];
        for (int32_t col = 0; col < width; col++) {
            uint32_t bg = pixels[col];
            uint32_t r = (fg_r * a + ((bg >> 16) & 0xFF) * inv) / 255;
            uint32_t g = (fg_g * a + ((bg >> 8) & 0xFF) * inv) / 255;
            uint32_t b = (fg_b * a + (bg & 0xFF) * inv) / 255;
            pixels[col] = (r << 16) | (g << 8) | b;
        }
    }
}

static void draw_text(const char* text, int32_t x, int32_t y, uint32_t color, uint32_t scale) {
    if (!text || scale == 0) return;
    while (*text) {
        uint32_t cp = utf8_next(&text);
        if (cp >= 0x0531 && cp <= 0x058F) {
            uint32_t idx = cp - 0x0531;
            if (idx < 95) {
                for (uint32_t row = 0; row < 16; row++) {
                    uint8_t bits = font_hy_16[idx][row];
                    for (uint32_t col = 0; col < 8; col++) {
                        if (bits & (0x80U >> col)) {
                            fill_rect(x + (int32_t)(col * scale), y + (int32_t)((row / 2) * scale),
                                      (int32_t)scale, (int32_t)scale, color);
                        }
                    }
                }
            }
            x += (int32_t)(9 * scale);
        } else {
            int idx = font_index(cp);
            if (idx >= 0 && idx < font8x16_aa_count) {
                for (uint32_t row = 0; row < 14; row++) {
                    for (uint32_t col = 0; col < 8; col++) {
                        uint8_t alpha = font8x16_aa[idx][row][col];
                        if (alpha > 8) {
                            blend_rect(x + (int32_t)(col * scale),
                                       y - (int32_t)(2 * scale) + (int32_t)(row * scale),
                                       (int32_t)scale, (int32_t)scale, color, alpha);
                        }
                    }
                }
            } else {
                char ch = (cp < 0x80) ? (char)cp : '?';
                for (uint32_t column = 0; column < 5; column++) {
                    uint8_t bits = glyph_column(ch, column);
                    for (uint32_t row = 0; row < 7; row++) {
                        if (bits & (1U << row)) {
                            fill_rect(x + (int32_t)(column * scale), y + (int32_t)(row * scale),
                                      (int32_t)scale, (int32_t)scale, color);
                        }
                    }
                }
            }
            x += (int32_t)(7 * scale);
        }
    }
}

static uint32_t text_width(const char* text, uint32_t scale) {
    if (!text) return 0;
    uint32_t w = 0;
    while (*text) {
        uint32_t cp = utf8_next(&text);
        w += (cp >= 0x0531 && cp <= 0x058F) ? (9 * scale) : (7 * scale);
    }
    return w;
}

static void draw_circle(int32_t center_x, int32_t center_y, int32_t radius, uint32_t color) {
    for (int32_t dy = -radius; dy <= radius; dy++) {
        int32_t dx = radius;
        while (dx > 0 && dx * dx + dy * dy > radius * radius) dx--;
        if (dx > 0) fill_rect(center_x - dx, center_y + dy, dx * 2, 1, color);
    }
}

static void draw_wallpaper(void) {
    if (wallpaper_loaded) {
        for (uint32_t y = 0; y < screen_height; y++) {
            uint32_t source_y = y * wallpaper_height / screen_height;
            uint32_t row = wallpaper_is_bmp && !wallpaper_top_down ?
                           wallpaper_height - source_y - 1 : source_y;
            for (uint32_t x = 0; x < screen_width; x++) {
                uint32_t source_x = x * wallpaper_width / screen_width;
                uint32_t red, green, blue;
                if (wallpaper_is_bmp) {
                    uint32_t bytes_per_pixel = wallpaper_bits_per_pixel / 8;
                    uint32_t offset = wallpaper_pixel_offset + row * wallpaper_row_stride +
                                      source_x * bytes_per_pixel;
                    blue = wallpaper_pixels[offset];
                    green = wallpaper_pixels[offset + 1];
                    red = wallpaper_pixels[offset + 2];
                } else {
                    uint32_t offset = (source_y * wallpaper_width + source_x) * 3;
                    red = wallpaper_pixels[offset];
                    green = wallpaper_pixels[offset + 1];
                    blue = wallpaper_pixels[offset + 2];
                }
                desktop_buffer[y * screen_width + x] = (red << 16) | (green << 8) | blue;
            }
        }
        return;
    }
    for (uint32_t y = 0; y < screen_height; y++) {
        uint32_t red = 16 + y * 5 / screen_height;
        uint32_t green = 27 + y * 10 / screen_height;
        uint32_t blue = 49 + y * 16 / screen_height;
        fill_rect(0, (int32_t)y, (int32_t)screen_width, 1, (red << 16) | (green << 8) | blue);
    }
    draw_circle((int32_t)(screen_width * 3 / 4), (int32_t)(screen_height / 3),
                (int32_t)(screen_height / 3), 0x182744);
    draw_circle((int32_t)(screen_width * 3 / 4), (int32_t)(screen_height / 3),
                (int32_t)(screen_height / 4), 0x192A49);
    fill_rect(0, (int32_t)(screen_height / 2), (int32_t)screen_width,
              (int32_t)(screen_height / 2), 0x111E33);
}

static uint16_t read_le16(const uint8_t* data) {
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t read_le32(const uint8_t* data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static int wallpaper_has_suffix(const char* path, const char* suffix) {
    uint32_t path_length = 0;
    uint32_t suffix_length = 0;
    while (path[path_length]) path_length++;
    while (suffix[suffix_length]) suffix_length++;
    if (path_length < suffix_length) return 0;
    return might_strcmp(path + path_length - suffix_length, suffix) == 0;
}

static int reload_wallpaper_if_changed(void) {
    char requested[48];
    int length = might_get_wallpaper(requested, sizeof(requested));
    if (length < 0 || might_strcmp(requested, current_wallpaper) == 0) return 0;

    uint32_t i = 0;
    for (; i + 1 < sizeof(current_wallpaper) && requested[i]; i++) {
        current_wallpaper[i] = requested[i];
    }
    current_wallpaper[i] = '\0';
    wallpaper_loaded = 0;
    wallpaper_is_bmp = 0;
    if (!current_wallpaper[0]) return 1;

    if (wallpaper_has_suffix(current_wallpaper, ".RAW")) {
        uint32_t pixel_count = screen_width * screen_height;
        uint32_t bytes = pixel_count * sizeof(uint32_t);
        if (might_read_file_sized(current_wallpaper, desktop_buffer, bytes) != (int)bytes) return 1;
        for (i = 0; i < pixel_count; i++) {
            uint32_t pixel = desktop_buffer[i];
            wallpaper_pixels[i * 3] = (uint8_t)(pixel >> 16);
            wallpaper_pixels[i * 3 + 1] = (uint8_t)(pixel >> 8);
            wallpaper_pixels[i * 3 + 2] = (uint8_t)pixel;
        }
        wallpaper_width = screen_width;
        wallpaper_height = screen_height;
        wallpaper_row_stride = screen_width * 3;
    } else {
        int size = might_read_file_sized(current_wallpaper, wallpaper_pixels, sizeof(wallpaper_pixels));
        if (size < 54 || wallpaper_pixels[0] != 'B' || wallpaper_pixels[1] != 'M') return 1;
        uint32_t pixel_offset = read_le32(&wallpaper_pixels[10]);
        uint32_t dib_size = read_le32(&wallpaper_pixels[14]);
        int32_t width = (int32_t)read_le32(&wallpaper_pixels[18]);
        int32_t signed_height = (int32_t)read_le32(&wallpaper_pixels[22]);
        uint16_t planes = read_le16(&wallpaper_pixels[26]);
        uint16_t bits = read_le16(&wallpaper_pixels[28]);
        uint32_t compression = read_le32(&wallpaper_pixels[30]);
        if (dib_size < 40 || width <= 0 || width > WM_MAX_WIDTH ||
            signed_height == 0 || signed_height > WM_MAX_HEIGHT ||
            signed_height < -WM_MAX_HEIGHT || planes != 1 ||
            (bits != 24 && bits != 32) || compression != 0) return 1;

        uint32_t height = signed_height < 0 ? (uint32_t)-signed_height : (uint32_t)signed_height;
        uint64_t stride = (((uint64_t)(uint32_t)width * bits + 31) / 32) * 4;
        uint64_t end = (uint64_t)pixel_offset + stride * height;
        if (pixel_offset < 54 || end > (uint32_t)size || end > sizeof(wallpaper_pixels)) return 1;
        wallpaper_width = (uint32_t)width;
        wallpaper_height = height;
        wallpaper_pixel_offset = pixel_offset;
        wallpaper_row_stride = (uint32_t)stride;
        wallpaper_bits_per_pixel = bits;
        wallpaper_top_down = signed_height < 0;
        wallpaper_is_bmp = 1;
    }
    wallpaper_loaded = 1;
    return 1;
}

static void draw_pixel_icon(const char icon[16][17], int32_t x, int32_t y, uint32_t scale) {
    for (uint32_t row = 0; row < 16; row++) {
        for (uint32_t column = 0; column < 16 && icon[row][column]; column++) {
            if (icon[row][column] == '.') continue;
            fill_rect(x + (int32_t)(column * scale), y + (int32_t)(row * scale),
                      (int32_t)scale, (int32_t)scale, icon_palette(icon[row][column]));
        }
    }
}

static void draw_icon_label(const char* label, int32_t center_x, int32_t y) {
    int32_t x = center_x - (int32_t)text_width(label, 1) / 2;
    draw_text(label, x + 1, y + 1, 0x080D17, 1);
    draw_text(label, x, y, COLOR_TEXT, 1);
}

static void terminal_new_line(void) {
    if (terminal_line_count < TERMINAL_HISTORY_LINES) {
        terminal_line_count++;
    } else {
        terminal_line_start = (terminal_line_start + 1) % TERMINAL_HISTORY_LINES;
    }
    uint32_t line = (terminal_line_start + terminal_line_count - 1) % TERMINAL_HISTORY_LINES;
    terminal_lines[line][0] = '\0';
    terminal_column = 0;
    terminal_scroll = 0;
}

static void terminal_write_char(char character) {
    if (character == '\r') return;
    if (character == '\n') {
        terminal_new_line();
        return;
    }
    if (character == '\b') {
        if (terminal_column) {
            terminal_column--;
            uint32_t line = (terminal_line_start + terminal_line_count - 1) % TERMINAL_HISTORY_LINES;
            terminal_lines[line][terminal_column] = '\0';
        }
        return;
    }
    if ((uint8_t)character < 32 || (uint8_t)character > 126) return;
    if (terminal_column >= TERMINAL_LINE_LENGTH - 1) terminal_new_line();
    uint32_t line = (terminal_line_start + terminal_line_count - 1) % TERMINAL_HISTORY_LINES;
    terminal_lines[line][terminal_column++] = character;
    terminal_lines[line][terminal_column] = '\0';
}

static void terminal_write(const char* text) {
    while (*text) terminal_write_char(*text++);
}

static void terminal_clear(void) {
    terminal_line_start = 0;
    terminal_line_count = 1;
    terminal_column = 0;
    terminal_scroll = 0;
    terminal_lines[0][0] = '\0';
}

static int find_window(uint32_t kind) {
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (windows[i].visible && windows[i].kind == kind) return i;
    }
    return -1;
}

static void focus_window(int id) {
    if (id < 0 || id >= MAX_WINDOWS || !windows[id].visible) return;
    windows[id].minimized = 0;
    for (int i = 0; i < window_count; i++) {
        if (window_order[i] == id) {
            for (int j = i; j + 1 < window_count; j++) window_order[j] = window_order[j + 1];
            window_order[window_count - 1] = id;
            break;
        }
    }
    focused_window = id;
}

static void focus_top_window(void) {
    focused_window = -1;
    for (int i = window_count - 1; i >= 0; i--) {
        int id = window_order[i];
        if (windows[id].visible && !windows[id].minimized) {
            focused_window = id;
            return;
        }
    }
}

static void clamp_window(struct window* window) {
    int32_t taskbar_height = screen_height < 620 ? 46 : TASKBAR_HEIGHT;
    int32_t max_y = (int32_t)screen_height - taskbar_height;
    if (max_y < 42) max_y = 42;
    if (window->width > (int32_t)screen_width) window->width = (int32_t)screen_width;
    if (window->height > max_y - 42) window->height = max_y - 42;
    if (window->x < 0) window->x = 0;
    if (window->y < 42) window->y = 42;
    if (window->x + window->width > (int32_t)screen_width) window->x = (int32_t)screen_width - window->width;
    if (window->y + window->height > max_y) window->y = max_y - window->height;
    if (window->x < 0) window->x = 0;
    if (window->y < 42) window->y = 42;
}

static void set_file_message(const char* message) {
    uint32_t i = 0;
    while (message[i] && i + 1 < sizeof(file_preview)) {
        file_preview[i] = message[i];
        i++;
    }
    file_preview[i] = '\0';
}

static int set_files_directory(const char* path) {
    uint32_t length = 0;
    while (path[length] && length < sizeof(current_directory) - 1) length++;
    if (path[length]) {
        set_file_message("Directory path is too long");
        terminal_write("File Manager path is too long.\n");
        return -1;
    }

    int count = might_list_directory(path, file_entries, 32);
    if (count < 0) {
        file_entry_count = 0;
        selected_file = -1;
        terminal_write("Unable to read MIGHT FS directory: ");
        terminal_write(path);
        terminal_write("\n");
        set_file_message("Unable to read directory");
        return -1;
    }

    for (uint32_t i = 0; i <= length; i++) current_directory[i] = path[i];
    file_entry_count = count;
    selected_file = -1;
    file_preview[0] = '\0';
    return 0;
}

static void set_task_status(const char* message) {
    uint32_t i = 0;
    while (message[i] && i + 1 < sizeof(task_status)) {
        task_status[i] = message[i];
        i++;
    }
    task_status[i] = '\0';
}

static void refresh_task_processes(void) {
    uint32_t selected_pid = UINT32_MAX;
    if (task_selected_process >= 0 && task_selected_process < task_process_count) {
        selected_pid = task_processes[task_selected_process].pid;
    }

    int count = might_get_tasks(task_processes, TASK_MANAGER_MAX_PROCESSES);
    if (count < 0 || count > TASK_MANAGER_MAX_PROCESSES) {
        task_process_count = 0;
        task_selected_process = -1;
        task_process_scroll = 0;
        task_refresh_error = 1;
        set_task_status("PROCESS LIST UNAVAILABLE");
        return;
    }

    task_refresh_error = 0;
    task_process_count = count;
    task_selected_process = -1;
    for (int i = 0; i < task_process_count; i++) {
        struct might_process_info* process = &task_processes[i];
        process->name[sizeof(process->name) - 1] = '\0';
        if (process->pid >= TASK_MANAGER_MAX_PROCESSES ||
            (process->state != MIGHT_TASK_READY && process->state != MIGHT_TASK_RUNNING)) {
            task_process_count = 0;
            task_selected_process = -1;
            task_process_scroll = 0;
            task_refresh_error = 1;
            set_task_status("INVALID PROCESS DATA");
            return;
        }
        for (int previous = 0; previous < i; previous++) {
            if (task_processes[previous].pid == process->pid) {
                task_process_count = 0;
                task_selected_process = -1;
                task_process_scroll = 0;
                task_refresh_error = 1;
                set_task_status("INVALID PROCESS DATA");
                return;
            }
        }
        if (process->pid == selected_pid) task_selected_process = i;
    }
    if (task_selected_process < 0) task_process_scroll = 0;
    set_task_status("UPDATED");
}

static void go_up_files_directory(void) {
    if (might_strcmp(current_directory, "/") == 0) return;
    char parent[MIGHT_PATH_MAX];
    uint32_t length = 0;
    while (current_directory[length]) {
        parent[length] = current_directory[length];
        length++;
    }
    while (length > 1 && parent[length - 1] != '/') length--;
    if (length <= 1) {
        parent[1] = '\0';
    } else {
        parent[length - 1] = '\0';
    }
    set_files_directory(parent);
}

static int open_window(uint32_t kind) {
    int existing = find_window(kind);
    if (existing >= 0) {
        focus_window(existing);
        return existing;
    }
    if (window_count >= MAX_WINDOWS) return -1;
    int id = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (!windows[i].visible) { id = i; break; }
    }
    if (id < 0) return -1;

    struct window* window = &windows[id];
    window->kind = kind;
    window->visible = 1;
    window->minimized = 0;
    window->maximized = 0;
    if (kind == WINDOW_WELCOME) {
        window->width = screen_width > 850 ? 760 : (int32_t)screen_width - 32;
        window->height = screen_height > 620 ? 500 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 72;
    } else if (kind == WINDOW_TERMINAL) {
        window->width = screen_width > 850 ? 700 : (int32_t)screen_width - 32;
        window->height = screen_height > 620 ? 460 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 88;
    } else if (kind == WINDOW_SYSTEM || kind == WINDOW_SETTINGS) {
        window->width = screen_width > 600 ? 420 : (int32_t)screen_width - 32;
        window->height = screen_height > 450 ? 310 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2 + 35;
        window->y = 105;
    } else if (kind == WINDOW_ABOUT) {
        window->width = screen_width > 760 ? 590 : (int32_t)screen_width - 32;
        window->height = screen_height > 520 ? 420 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 72;
    } else if (kind == WINDOW_BROWSER) {
        window->width = screen_width > 950 ? 850 : (int32_t)screen_width - 32;
        window->height = screen_height > 680 ? 570 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 64;
    } else {
        window->width = screen_width > 900 ? 760 : (int32_t)screen_width - 32;
        window->height = screen_height > 620 ? 520 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 64;
    }
    if (kind == WINDOW_FILES) {
        set_files_directory("/");
    } else if (kind == WINDOW_TASKS) {
        task_selected_process = -1;
        task_process_scroll = 0;
        refresh_task_processes();
    }
    clamp_window(window);
    window_order[window_count++] = id;
    focus_window(id);
    return id;
}

static void close_window(int id) {
    if (id < 0 || id >= MAX_WINDOWS || !windows[id].visible) return;
    windows[id].visible = 0;
    dragging_window = -1;
    resizing_window = -1;
    for (int i = 0; i < window_count; i++) {
        if (window_order[i] == id) {
            for (int j = i; j + 1 < window_count; j++) window_order[j] = window_order[j + 1];
            window_count--;
            break;
        }
    }
    focused_window = window_count ? window_order[window_count - 1] : -1;
    focus_top_window();
}

static void cycle_focus(void) {
    if (window_count < 2) return;
    int current = -1;
    for (int i = 0; i < window_count; i++) {
        if (window_order[i] == focused_window) { current = i; break; }
    }
    int next = (current + window_count - 1) % window_count;
    focus_window(window_order[next]);
}

static void move_focused_window(int dx, int dy) {
    if (focused_window < 0) return;
    windows[focused_window].x += dx;
    windows[focused_window].y += dy;
    clamp_window(&windows[focused_window]);
}

static void paint_window_frame(const struct window* window, const char* title) {
    int32_t x = window->x;
    int32_t y = window->y;
    int32_t width = window->width;
    int32_t height = window->height;
    int focused = focused_window >= 0 && window == &windows[focused_window];
    draw_beveled_rect(x, y, width, height, 0x263850, 0x0F1827, 1, 1);
    fill_gradient_rect(x + 3, y + WINDOW_TITLEBAR_HEIGHT + 1, width - 6,
                       height - WINDOW_TITLEBAR_HEIGHT - 4, 0x1B2A40, COLOR_WINDOW);
    draw_beveled_rect(x + 2, y + 2, width - 4, WINDOW_TITLEBAR_HEIGHT - 1,
                      focused ? 0x3B5575 : 0x2B3E59,
                      focused ? 0x1E2D43 : 0x19263A, 1, 0);
    fill_rect(x + 8, y + 4, width - 16, 1, focused ? 0x8FA6C4 : 0x687D99);
    draw_circle(x + 20, y + 22, 7, COLOR_BLUE);
    fill_rect(x + 18, y + 19, 5, 6, COLOR_TEXT);
    draw_text(title, x + 36, y + 18, COLOR_TEXT, 1);

    int32_t minimize_x = x + width - 86;
    int32_t maximize_x = x + width - 58;
    int32_t close_x = x + width - 30;
    int32_t control_y = y + 10;
    int hover_minimize = cursor_x >= minimize_x && cursor_x < minimize_x + 20 &&
                         cursor_y >= control_y && cursor_y < control_y + 22;
    int hover_maximize = cursor_x >= maximize_x && cursor_x < maximize_x + 20 &&
                         cursor_y >= control_y && cursor_y < control_y + 22;
    int hover_close = cursor_x >= close_x && cursor_x < close_x + 20 &&
                      cursor_y >= control_y && cursor_y < control_y + 22;
    draw_beveled_rect(minimize_x, control_y, 20, 22,
                      hover_minimize ? 0x425A79 : 0x2A3D57,
                      0x1B2A40, !(hover_minimize && previous_mouse_buttons), 0);
    draw_beveled_rect(maximize_x, control_y, 20, 22,
                      hover_maximize ? 0x425A79 : 0x2A3D57,
                      0x1B2A40, !(hover_maximize && previous_mouse_buttons), 0);
    draw_beveled_rect(close_x, control_y, 20, 22,
                      hover_close ? 0xC95E6A : 0x884653,
                      0x572B3A, !(hover_close && previous_mouse_buttons), 0);
    fill_rect(minimize_x + 6, control_y + 11, 8, 2, COLOR_TEXT);
    outline_rect(maximize_x + 6, control_y + 6, 8, 8, COLOR_TEXT);
    draw_text("X", close_x + 7, control_y + 7, COLOR_TEXT, 1);
}

static void get_welcome_card_rect(const struct window* window, uint32_t index,
                                  int32_t* x, int32_t* y, int32_t* width, int32_t* height) {
    int32_t gap = 12;
    *width = (window->width - 265 - gap * 2) / 3;
    *height = 94;
    *x = window->x + 30 + (int32_t)index * (*width + gap);
    *y = window->y + 179;
}

static void draw_welcome_window(const struct window* window) {
    paint_window_frame(window, "MIGHT OS  /  DESKTOP");
    if (window->width < 480 || window->height < 360) {
        draw_text("WELCOME TO MIGHT OS", window->x + 20, window->y + 62, COLOR_BLUE, 1);
        draw_text("USER-SPACE DESKTOP", window->x + 20, window->y + 82, COLOR_TEXT, 1);
        return;
    }

    int32_t x = window->x + 30;
    int32_t y = window->y + 67;
    draw_text("WELCOME", x, y, COLOR_BLUE, 2);
    draw_text("YOUR RING 3 WORKSPACE", x, y + 24, COLOR_TEXT, 1);
    fill_rect(x, y + 43, window->width - 60, 1, COLOR_BORDER);
    draw_text("A clean desktop, running outside the kernel.", x, y + 59, COLOR_MUTED, 1);
    draw_text("Choose an app to get started.", x, y + 73, COLOR_MUTED, 1);

    const char* titles[3] = {"FILES", "TERMINAL", "CALCULATOR"};
    const char* details[3] = {"MIGHT FS", "USER SHELL", "SYSTEM TOOL"};
    const char (*card_icons[3])[17] = {icon_files, icon_terminal, icon_calculator};
    for (uint32_t i = 0; i < 3; i++) {
        int32_t card_x, card_y, card_width, card_height;
        get_welcome_card_rect(window, i, &card_x, &card_y, &card_width, &card_height);
        int hovered = cursor_x >= card_x && cursor_x < card_x + card_width &&
                       cursor_y >= card_y && cursor_y < card_y + card_height;
        int pressed = hovered && previous_mouse_buttons;
        draw_beveled_rect(card_x, card_y, card_width, card_height,
                          hovered ? 0x324A69 : 0x263850,
                          hovered ? 0x1B2A40 : 0x151F31, !pressed, 1);
        draw_pixel_icon(card_icons[i], card_x + 18, card_y + 14, 1);
        draw_text(titles[i], card_x + 14, card_y + 51, COLOR_TEXT, 1);
        draw_text(details[i], card_x + 14, card_y + 70, COLOR_MUTED, 1);
    }

    int32_t side_x = window->x + window->width - 205;
    int32_t side_y = window->y + 70;
    draw_beveled_rect(side_x - 8, side_y - 8, 166, window->height - 112,
                      0x1B2B40, 0x111B2B, 0, 0);
    fill_rect(side_x - 15, side_y - 4, 1, window->height - 88, COLOR_BORDER);
    draw_text("SYSTEM STATUS", side_x, side_y, COLOR_TEXT, 1);
    draw_circle(side_x + 5, side_y + 26, 4, COLOR_GREEN);
    draw_text("ONLINE", side_x + 16, side_y + 23, COLOR_GREEN, 1);
    draw_text("MODE", side_x, side_y + 56, COLOR_MUTED, 1);
    draw_text("64-BIT / RING 3", side_x, side_y + 70, COLOR_TEXT, 1);
    draw_text("DISPLAY", side_x, side_y + 100, COLOR_MUTED, 1);

    char resolution[20];
    uint32_t w = screen_width, h = screen_height, at = 0, n = 0;
    char digits[10];
    do { digits[n++] = (char)('0' + w % 10); w /= 10; } while (w && n < 10);
    while (n) resolution[at++] = digits[--n];
    resolution[at++] = 'X';
    n = 0;
    do { digits[n++] = (char)('0' + h % 10); h /= 10; } while (h && n < 10);
    while (n) resolution[at++] = digits[--n];
    resolution[at] = '\0';
    draw_text(resolution, side_x, side_y + 114, COLOR_TEXT, 1);
}

static void draw_terminal_window(const struct window* window) {
    paint_window_frame(window, "TERMINAL");
    int32_t x = window->x + 18;
    int32_t y = window->y + 58;
    int32_t bottom = window->y + window->height - 18;
    uint32_t visible_rows = (bottom > y) ? (uint32_t)(bottom - y) / 14 : 1;
    if (visible_rows > TERMINAL_HISTORY_LINES) visible_rows = TERMINAL_HISTORY_LINES;

    uint32_t end = terminal_line_count - 1;
    if (terminal_scroll > end) terminal_scroll = end;
    end -= terminal_scroll;
    uint32_t start = (end + 1 > visible_rows) ? end + 1 - visible_rows : 0;
    for (uint32_t row = start; row <= end; row++) {
        uint32_t line = (terminal_line_start + row) % TERMINAL_HISTORY_LINES;
        draw_text(terminal_lines[line], x, y + (int32_t)(row - start) * 14,
                  row == end && terminal_scroll == 0 ? COLOR_GREEN : COLOR_TEXT, 1);
    }
    if (terminal_scroll) draw_text("PAGE UP/DOWN TO SCROLL", window->x + window->width - 170,
                                   window->y + 18, COLOR_MUTED, 1);
}

static void draw_system_window(const struct window* window) {
    paint_window_frame(window, "SYSTEM");
    int32_t x = window->x + 28;
    int32_t y = window->y + 70;
    draw_beveled_rect(x - 12, y - 10, window->width - 56, 48,
                      0x2B3F5C, 0x19283C, 1, 0);
    draw_text("MIGHT OS SYSTEM", x, y, COLOR_BLUE, 2);
    draw_beveled_rect(x - 12, y + 34, window->width - 56, 44,
                      0x202F45, 0x162338, 1, 0);
    draw_text("ARCHITECTURE", x, y + 45, COLOR_MUTED, 1);
    draw_text("X86-64  /  RING 3", x, y + 60, COLOR_TEXT, 1);
    draw_beveled_rect(x - 12, y + 84, window->width - 56, 44,
                      0x202F45, 0x162338, 1, 0);
    draw_text("MEMORY", x, y + 92, COLOR_MUTED, 1);
    draw_text("ISOLATED ADDRESS SPACES", x, y + 107, COLOR_TEXT, 1);
    draw_beveled_rect(x - 12, y + 134, window->width - 56, 44,
                      0x202F45, 0x162338, 1, 0);
    draw_text("FILESYSTEM", x, y + 142, COLOR_MUTED, 1);
    draw_text("MIGHT FS", x, y + 154, COLOR_TEXT, 1);
    draw_text("INPUT", x, y + 186, COLOR_MUTED, 1);
    draw_text("PS/2 KEYBOARD AND MOUSE", x, y + 201, COLOR_TEXT, 1);
}

static void format_number(char* output, uint32_t value) {
    char reversed[10];
    uint32_t count = 0;
    do {
        reversed[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(reversed));
    for (uint32_t i = 0; i < count; i++) output[i] = reversed[count - i - 1];
    output[count] = '\0';
}

static void copy_entry_name(int index, char output[17]) {
    for (int i = 0; i < 16; i++) output[i] = file_entries[index].name[i];
    output[16] = '\0';
}

static int make_entry_path(const char* name, char path[MIGHT_PATH_MAX]) {
    uint32_t directory_length = 0;
    while (current_directory[directory_length]) directory_length++;
    uint32_t name_length = 0;
    while (name[name_length]) name_length++;
    uint32_t separator = directory_length == 1 && current_directory[0] == '/' ? 0 : 1;
    uint32_t prefix_length = directory_length + separator;
    if (prefix_length + name_length >= MIGHT_PATH_MAX) return 0;

    uint32_t index = 0;
    for (; index < directory_length; index++) path[index] = current_directory[index];
    if (separator) path[index++] = '/';
    for (uint32_t i = 0; i < name_length; i++) path[index++] = name[i];
    path[index] = '\0';
    return 1;
}

static void draw_about_window(const struct window* window, uint32_t ticks) {
    struct might_mem_info memory;
    memory.total_mb = might_get_mem_mb();
    memory.used_mb = 0;
    memory.free_mb = memory.total_mb;
    int memory_available = might_get_mem_info(&memory) == 0;

    paint_window_frame(window, "ABOUT THIS SYSTEM");
    int32_t x = window->x + 30;
    int32_t y = window->y + 68;
    int32_t right = window->x + window->width / 2 + 20;
    draw_beveled_rect(x - 12, y + 52, window->width / 2 - 34, 196,
                      0x202F45, 0x152237, 1, 0);
    draw_beveled_rect(right - 12, y + 52, window->width / 2 - 34, 108,
                      0x202F45, 0x152237, 1, 0);
    draw_text("MIGHT OS", x, y, COLOR_BLUE, 2);
    draw_text("64-BIT MONOLITHIC", x, y + 27, COLOR_MUTED, 1);
    draw_text("OS VERSION", x, y + 66, COLOR_MUTED, 1);
    draw_text("MIGHT OS 1.1", x, y + 81, COLOR_TEXT, 1);
    draw_text("ARCHITECTURE", x, y + 111, COLOR_MUTED, 1);
    draw_text("X86_64 MONOLITHIC", x, y + 126, COLOR_TEXT, 1);

    draw_text("MEMORY", right, y + 66, COLOR_MUTED, 1);
    char number[12];
    format_number(number, memory.used_mb);
    draw_text(memory_available ? number : "N/A", right, y + 86, COLOR_TEXT, 1);
    draw_text("MB USED", right + (int32_t)text_width(number, 1) + 6, y + 86, COLOR_MUTED, 1);
    int32_t bar_width = window->width / 2 - 60;
    if (bar_width < 100) bar_width = 100;
    draw_beveled_rect(right, y + 106, bar_width, 16, 0x0B1320, 0x111A29, 0, 0);
    int32_t used_width = memory.total_mb ?
                         (int32_t)((uint64_t)memory.used_mb * bar_width / memory.total_mb) : 0;
    if (used_width > bar_width) used_width = bar_width;
    if (used_width > 4) {
        fill_gradient_rect(right + 2, y + 108, used_width - 4, 12, 0x8AD7FF, 0x327BC3);
        fill_rect(right + 2, y + 108, used_width - 4, 1, 0xC5EBFF);
    }
    format_number(number, memory.total_mb);
    draw_text(number, right, y + 130, COLOR_TEXT, 1);
    draw_text("MB TOTAL", right + (int32_t)text_width(number, 1) + 6, y + 130, COLOR_MUTED, 1);
    format_number(number, memory.free_mb);
    draw_text(number, right, y + 148, COLOR_GREEN, 1);
    draw_text("MB FREE", right + (int32_t)text_width(number, 1) + 6, y + 148, COLOR_MUTED, 1);

    draw_text("SYSTEM UPTIME", x, y + 184, COLOR_MUTED, 1);
    format_number(number, ticks / 30);
    draw_text(number, x, y + 201, COLOR_TEXT, 1);
    draw_text("SECONDS", x + (int32_t)text_width(number, 1) + 6, y + 201, COLOR_MUTED, 1);
    draw_text("USER APPLICATIONS RUN IN RING 3", x, y + 246, COLOR_GREEN, 1);
}

static void draw_files_window(const struct window* window) {
    paint_window_frame(window, "MIGHT FS FILE MANAGER");
    int32_t x = window->x + 20;
    int32_t y = window->y + 60;
    draw_beveled_rect(x, y - 8, window->width - 40, 25,
                      0x202F45, 0x172337, 0, 0);
    draw_beveled_rect(x + 4, y - 5, 32, 19, 0x395575, 0x20344E, 1, 0);
    draw_text("UP", x + 11, y + 1, COLOR_TEXT, 1);
    draw_text(current_directory, x + 44, y + 1, COLOR_GREEN, 1);
    draw_beveled_rect(x, y + 21, window->width - 40, 23,
                      0x263953, 0x19283C, 1, 0);
    draw_text("NAME", x + 8, y + 29, COLOR_TEXT, 1);
    draw_text("SIZE", window->x + window->width - 100, y + 29, COLOR_TEXT, 1);

    uint32_t visible_rows = window->height > 150 ? (uint32_t)(window->height - 165) / 20 : 1;
    if (visible_rows > 20) visible_rows = 20;
    for (int i = 0; i < file_entry_count && (uint32_t)i < visible_rows; i++) {
        int32_t row_y = y + 50 + i * 20;
        int hovered = cursor_x >= x && cursor_x < x + window->width - 40 &&
                      cursor_y >= row_y - 2 && cursor_y < row_y + 16;
        if (i == selected_file || hovered) {
            draw_beveled_rect(x, row_y - 2, window->width - 40, 18,
                              hovered ? 0x365374 : 0x2B4261,
                              0x1B2C43, !(hovered && previous_mouse_buttons), 0);
        }
        draw_text(file_entries[i].type == 2 ? "[DIR]" : "[FILE]", x + 8, row_y, COLOR_BLUE, 1);
        char filename[17];
        copy_entry_name(i, filename);
        draw_text(filename, x + 48, row_y, COLOR_TEXT, 1);
        char size[12];
        format_number(size, file_entries[i].size);
        draw_text(size, window->x + window->width - 100, row_y, COLOR_MUTED, 1);
    }

    int32_t footer_y = window->y + window->height - 42;
    draw_beveled_rect(x, footer_y - 15, window->width - 40, 30,
                      0x111A29, 0x18263A, 0, 0);
    if (file_preview[0]) {
        draw_text(file_preview, x + 8, footer_y, COLOR_GREEN, 1);
    } else {
        draw_text("SELECT A FILE TO PREVIEW OR OPEN", x + 8, footer_y, COLOR_MUTED, 1);
    }
}

static char editor_buf[4096];
static uint32_t editor_len = 0;
static char editor_status[64] = "READY";

static void draw_editor_window(const struct window* window) {
    paint_window_frame(window, tr(TR_EDITOR));
    int32_t x = window->x + 18;
    int32_t y = window->y + 56;
    int32_t w = window->width - 36;
    int32_t h = window->height - 96;
    draw_text("FILE: /UNTITLED.TXT", x, y, COLOR_BLUE, 1);
    draw_text(editor_status, x + 180, y, COLOR_GREEN, 1);
    draw_beveled_rect(x, y + 18, w, h, 0x0B121E, 0x1E2E45, 0, 0);

    int32_t cx = x + 10;
    int32_t cy = y + 28;
    int32_t max_x = x + w - 14;
    int32_t max_y = y + h - 4;
    char ch[2] = {0, 0};
    for (uint32_t i = 0; i < editor_len; i++) {
        if (editor_buf[i] == '\n' || cx + 6 > max_x) {
            cx = x + 10;
            cy += 12;
            if (cy > max_y) break;
            if (editor_buf[i] == '\n') continue;
        }
        ch[0] = editor_buf[i];
        draw_text(ch, cx, cy, COLOR_TEXT, 1);
        cx += 6;
    }
    fill_rect(cx, cy, 2, 9, COLOR_BLUE);
    draw_text("CTRL+S SAVE   CTRL+C COPY   CTRL+V PASTE", x, window->y + window->height - 24, COLOR_MUTED, 1);
}

static void editor_handle_key(int32_t code, uint32_t modifiers) {
    if ((modifiers & MIGHT_MOD_CTRL) && (code == 's' || code == 'S')) {
        might_write_file("/UNTITLED.TXT", editor_buf);
        const char* msg = "SAVED";
        for (int i = 0; i < 6; i++) editor_status[i] = msg[i];
        return;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (code == 'c' || code == 'C')) {
        if (editor_len > 0) {
            might_clipboard_set(editor_buf, editor_len);
            const char* msg = tr(TR_CLIPBOARD_COPIED);
            int i = 0;
            for (; i < 63 && msg[i]; i++) editor_status[i] = msg[i];
            editor_status[i] = '\0';
        }
        return;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (code == 'v' || code == 'V')) {
        char clip[512];
        int n = might_clipboard_get(clip, sizeof(clip));
        for (int i = 0; i < n && editor_len + 1 < sizeof(editor_buf); i++) {
            editor_buf[editor_len++] = clip[i];
        }
        editor_buf[editor_len] = '\0';
        return;
    }
    if (code == MIGHT_KEY_BACKSPACE) {
        if (editor_len > 0) editor_buf[--editor_len] = '\0';
    } else if (code == MIGHT_KEY_ENTER) {
        if (editor_len + 1 < sizeof(editor_buf)) {
            editor_buf[editor_len++] = '\n';
            editor_buf[editor_len] = '\0';
        }
    } else if (code >= 32 && code < 127) {
        if (editor_len + 1 < sizeof(editor_buf)) {
            editor_buf[editor_len++] = (char)code;
            editor_buf[editor_len] = '\0';
        }
    }
}

static char vault_pass[64];
static uint32_t vault_pass_len = 0;
static char vault_buf[1024];
static uint32_t vault_len = 0;
static int vault_unlocked = 0;
static char vault_status[32] = "LOCKED";

static void vault_xor_stream(const char* pass, uint32_t pass_len, uint8_t* data, uint32_t len) {
    uint8_t key[32];
    sha256(pass, pass_len, key);
    uint8_t block_in[36];
    for (int i = 0; i < 32; i++) block_in[i] = key[i];
    uint32_t pos = 0;
    uint32_t ctr = 0;
    while (pos < len) {
        block_in[32] = (uint8_t)(ctr & 0xFF);
        block_in[33] = (uint8_t)((ctr >> 8) & 0xFF);
        block_in[34] = (uint8_t)((ctr >> 16) & 0xFF);
        block_in[35] = (uint8_t)((ctr >> 24) & 0xFF);
        uint8_t ks[32];
        sha256(block_in, 36, ks);
        for (int i = 0; i < 32 && pos < len; i++, pos++) {
            data[pos] ^= ks[i];
        }
        ctr++;
    }
}

static void draw_car_window(const struct window* window) {
    paint_window_frame(window, "3D CAR");
    int32_t x = window->x + 3;
    int32_t y = window->y + WINDOW_TITLEBAR_HEIGHT + 1;
    uint32_t width = window->width > 6 ? (uint32_t)(window->width - 6) : 0;
    uint32_t height = window->height > WINDOW_TITLEBAR_HEIGHT + 4 ?
                      (uint32_t)(window->height - WINDOW_TITLEBAR_HEIGHT - 4) : 0;
    car_game_render(desktop_buffer, screen_width, screen_height, x, y, width, height);
}

static void draw_vault_window(const struct window* window) {
    paint_window_frame(window, tr(TR_VAULT));
    int32_t x = window->x + 18;
    int32_t y = window->y + 56;
    int32_t w = window->width - 36;
    int32_t h = window->height - 96;
    draw_text("STATUS:", x, y, COLOR_BLUE, 1);
    draw_text(vault_status, x + 64, y, vault_unlocked ? COLOR_GREEN : COLOR_MUTED, 1);
    draw_beveled_rect(x, y + 18, w, h, 0x0B121E, 0x1E2E45, 0, 0);

    if (!vault_unlocked) {
        draw_text("ENTER PASSPHRASE + ENTER:", x + 12, y + 36, COLOR_TEXT, 1);
        char stars[64];
        for (uint32_t i = 0; i < vault_pass_len && i < 63; i++) stars[i] = '*';
        stars[vault_pass_len < 63 ? vault_pass_len : 63] = '\0';
        draw_text(stars, x + 12, y + 58, COLOR_BLUE, 1);
        draw_text("AES/SHA256-CTR VAULT (/VAULT.HEX)", x, window->y + window->height - 24, COLOR_MUTED, 1);
        return;
    }

    int32_t cx = x + 10;
    int32_t cy = y + 28;
    int32_t max_x = x + w - 14;
    int32_t max_y = y + h - 4;
    char ch[2] = {0, 0};
    for (uint32_t i = 0; i < vault_len; i++) {
        if (vault_buf[i] == '\n' || cx + 7 > max_x) {
            cx = x + 10;
            cy += 14;
            if (cy > max_y) break;
            if (vault_buf[i] == '\n') continue;
        }
        ch[0] = vault_buf[i];
        draw_text(ch, cx, cy, COLOR_TEXT, 1);
        cx += 7;
    }
    fill_rect(cx, cy, 2, 11, COLOR_GREEN);
    draw_text("CTRL+S ENCRYPT+SAVE   CTRL+L LOCK", x, window->y + window->height - 24, COLOR_MUTED, 1);
}

static void vault_handle_key(int32_t code, uint32_t modifiers) {
    if (!vault_unlocked) {
        if (code == MIGHT_KEY_BACKSPACE) {
            if (vault_pass_len > 0) vault_pass[--vault_pass_len] = '\0';
        } else if (code == MIGHT_KEY_ENTER && vault_pass_len > 0) {
            vault_unlocked = 1;
            const char* ok = "UNLOCKED";
            for (int i = 0; i < 9; i++) vault_status[i] = ok[i];
            struct might_file_entry info;
            if (might_get_file_info("/VAULT.HEX", &info) == 0 && info.type == 1 && info.size > 0) {
                char hexbuf[2048];
                uint32_t to_read = info.size < sizeof(hexbuf) - 1 ? info.size : sizeof(hexbuf) - 1;
                int r = might_read_file_range("/VAULT.HEX", hexbuf, to_read, 0);
                if (r > 0) {
                    vault_len = (uint32_t)r / 2u;
                    if (vault_len >= sizeof(vault_buf)) vault_len = sizeof(vault_buf) - 1;
                    for (uint32_t i = 0; i < vault_len; i++) {
                        char hi = hexbuf[i * 2], lo = hexbuf[i * 2 + 1];
                        uint8_t h = (hi >= 'a') ? (uint8_t)(hi - 'a' + 10) : (uint8_t)(hi - '0');
                        uint8_t l = (lo >= 'a') ? (uint8_t)(lo - 'a' + 10) : (uint8_t)(lo - '0');
                        vault_buf[i] = (char)((h << 4) | l);
                    }
                    vault_xor_stream(vault_pass, vault_pass_len, (uint8_t*)vault_buf, vault_len);
                    vault_buf[vault_len] = '\0';
                }
            }
        } else if (code >= 32 && code < 127 && vault_pass_len + 1 < sizeof(vault_pass)) {
            vault_pass[vault_pass_len++] = (char)code;
            vault_pass[vault_pass_len] = '\0';
        }
        return;
    }

    if ((modifiers & MIGHT_MOD_CTRL) && (code == 'l' || code == 'L')) {
        vault_unlocked = 0;
        vault_pass_len = 0;
        vault_len = 0;
        const char* lk = "LOCKED";
        for (int i = 0; i < 7; i++) vault_status[i] = lk[i];
        return;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (code == 's' || code == 'S')) {
        uint8_t enc[1024];
        for (uint32_t i = 0; i < vault_len; i++) enc[i] = (uint8_t)vault_buf[i];
        vault_xor_stream(vault_pass, vault_pass_len, enc, vault_len);
        static const char hex[] = "0123456789abcdef";
        char hexout[2049];
        for (uint32_t i = 0; i < vault_len; i++) {
            hexout[i * 2] = hex[(enc[i] >> 4) & 0xF];
            hexout[i * 2 + 1] = hex[enc[i] & 0xF];
        }
        hexout[vault_len * 2] = '\0';
        might_write_file("/VAULT.HEX", hexout);
        const char* sv = "SAVED";
        for (int i = 0; i < 6; i++) vault_status[i] = sv[i];
        return;
    }
    if (code == MIGHT_KEY_BACKSPACE) {
        if (vault_len > 0) vault_buf[--vault_len] = '\0';
    } else if (code == MIGHT_KEY_ENTER) {
        if (vault_len + 1 < sizeof(vault_buf)) {
            vault_buf[vault_len++] = '\n';
            vault_buf[vault_len] = '\0';
        }
    } else if (code >= 32 && code < 127) {
        if (vault_len + 1 < sizeof(vault_buf)) {
            vault_buf[vault_len++] = (char)code;
            vault_buf[vault_len] = '\0';
        }
    }
}

static void draw_settings_window(const struct window* window) {
    paint_window_frame(window, "DESKTOP SETTINGS");
    int32_t x = window->x + 28;
    int32_t y = window->y + 72;
    draw_text("WALLPAPER", x, y, COLOR_BLUE, 1);
    draw_text("Use setwallpaper YEREVAN or a path", x, y + 24, COLOR_TEXT, 1);
    draw_text("BMP 24/32-BIT OR RAW uint32 0x00RRGGBB", x, y + 42, COLOR_MUTED, 1);
    draw_beveled_rect(x - 8, y + 70, window->width - 56, 49,
                      0x111A29, 0x18263A, 0, 0);
    draw_text("CURRENT", x, y + 82, COLOR_MUTED, 1);
    draw_text(current_wallpaper[0] ? current_wallpaper : "DEFAULT", x, y + 99, COLOR_GREEN, 1);
    draw_text("A NEW WALLPAPER APPLIES IMMEDIATELY", x, y + 144, COLOR_TEXT, 1);

    draw_text("LANGUAGE", x, y + 170, COLOR_BLUE, 1);
    draw_beveled_rect(x, y + 188, 72, 26,
                      might_lang_get() == LANG_EN ? 0x3E78A7 : 0x263955,
                      0x111A29, 1, 1);
    draw_text("EN", x + 28, y + 197, COLOR_TEXT, 1);
    draw_beveled_rect(x + 84, y + 188, 72, 26,
                      might_lang_get() == LANG_HY ? 0x3E78A7 : 0x263955,
                      0x111A29, 1, 1);
    draw_text("ՀՅ", x + 110, y + 197, COLOR_TEXT, 1);
}

static int32_t task_rows_start(const struct window* window) {
    return window->y + 118;
}

static int task_visible_rows(const struct window* window) {
    int32_t button_y = window->y + window->height - 44;
    int32_t available = button_y - task_rows_start(window);
    int rows = available > 0 ? available / TASK_MANAGER_ROW_HEIGHT : 1;
    return rows > 0 ? rows : 1;
}

static int point_in_rect(int32_t x, int32_t y, int32_t rx, int32_t ry,
                         int32_t width, int32_t height);

static void draw_task_manager_window(const struct window* window) {
    paint_window_frame(window, "TASK MANAGER");
    int32_t x = window->x + 22;
    int32_t y = window->y + 63;
    draw_text("ACTIVE PROCESSES", x, y, COLOR_BLUE, 1);
    char count_text[12];
    format_number(count_text, (uint32_t)task_process_count);
    draw_text(count_text, x + 150, y, COLOR_TEXT, 1);
    draw_text(task_refresh_error ? "CHECK SYSTEM ACCESS" : "AUTO REFRESH", x + 184, y,
              COLOR_MUTED, 1);

    int32_t table_x = window->x + 18;
    int32_t table_width = window->width - 36;
    int32_t state_x = table_x + table_width * 58 / 100;
    int32_t parent_x = table_x + table_width * 73 / 100;
    draw_beveled_rect(table_x, window->y + 87, table_width, 24,
                      0x263953, 0x19283C, 1, 0);
    draw_text("PID", table_x + 9, window->y + 96, COLOR_TEXT, 1);
    draw_text("PROCESS", table_x + 70, window->y + 96, COLOR_TEXT, 1);
    draw_text("STATE", state_x, window->y + 96, COLOR_TEXT, 1);
    draw_text("PARENT", parent_x, window->y + 96, COLOR_TEXT, 1);

    int rows = task_visible_rows(window);
    int32_t row_start = task_rows_start(window);
    for (int row = 0; row < rows; row++) {
        uint32_t index = task_process_scroll + (uint32_t)row;
        if (index >= (uint32_t)task_process_count) break;
        int32_t row_y = row_start + row * TASK_MANAGER_ROW_HEIGHT;
        int hovered = cursor_x >= table_x && cursor_x < table_x + table_width &&
                      cursor_y >= row_y && cursor_y < row_y + TASK_MANAGER_ROW_HEIGHT;
        if ((int)index == task_selected_process || hovered) {
            draw_beveled_rect(table_x, row_y, table_width, TASK_MANAGER_ROW_HEIGHT - 2,
                              hovered ? 0x365374 : 0x2B4261,
                              0x1B2C43, !(hovered && previous_mouse_buttons), 0);
        }

        struct might_process_info* process = &task_processes[index];
        char number[12];
        format_number(number, process->pid);
        draw_text(number, table_x + 9, row_y + 6, COLOR_TEXT, 1);
        draw_text(process->name[0] ? process->name : "UNKNOWN",
                  table_x + 70, row_y + 6, COLOR_TEXT, 1);
        draw_text(process->state == MIGHT_TASK_RUNNING ? "RUNNING" : "READY", state_x, row_y + 6,
                  process->state == MIGHT_TASK_RUNNING ? COLOR_GREEN : COLOR_MUTED, 1);
        if (process->parent_pid < 0) {
            draw_text("SYSTEM", parent_x, row_y + 6, COLOR_MUTED, 1);
        } else {
            format_number(number, (uint32_t)process->parent_pid);
            draw_text(number, parent_x, row_y + 6, COLOR_MUTED, 1);
        }
    }

    int32_t button_y = window->y + window->height - 44;
    int32_t refresh_x = window->x + window->width - 196;
    int32_t end_x = window->x + window->width - 104;
    int refresh_hover = point_in_rect(cursor_x, cursor_y, refresh_x, button_y, 84, 28);
    int end_hover = point_in_rect(cursor_x, cursor_y, end_x, button_y, 84, 28);
    draw_beveled_rect(refresh_x, button_y, 84, 28,
                      refresh_hover ? 0x405C7D : 0x324865, 0x1F3048,
                      !(refresh_hover && previous_mouse_buttons), 0);
    draw_text("REFRESH", refresh_x + 13, button_y + 10, COLOR_TEXT, 1);
    draw_beveled_rect(end_x, button_y, 84, 28,
                      end_hover ? 0xC95E6A : 0x884653, 0x572B3A,
                      !(end_hover && previous_mouse_buttons), 0);
    draw_text("END TASK", end_x + 7, button_y + 10, COLOR_TEXT, 1);
    if (task_status[0]) draw_text(task_status, window->x + 28, button_y + 10, COLOR_MUTED, 1);
}

static void draw_browser_window(const struct window* window) {
    paint_window_frame(window, "BROWSER");
    int32_t x = window->x + 3;
    int32_t y = window->y + WINDOW_TITLEBAR_HEIGHT + 1;
    uint32_t width = window->width > 6 ? (uint32_t)(window->width - 6) : 0;
    uint32_t height = window->height > WINDOW_TITLEBAR_HEIGHT + 4 ?
                      (uint32_t)(window->height - WINDOW_TITLEBAR_HEIGHT - 4) : 0;
    browser_render(desktop_buffer, screen_width, screen_height, x, y, width, height);

    int32_t grip_x = window->x + window->width - 15;
    int32_t grip_y = window->y + window->height - 15;
    fill_rect(grip_x + 8, grip_y + 2, 2, 2, COLOR_MUTED);
    fill_rect(grip_x + 5, grip_y + 5, 2, 2, COLOR_MUTED);
    fill_rect(grip_x + 2, grip_y + 8, 2, 2, COLOR_MUTED);
}

static void move_task_selection(int delta) {
    if (!task_process_count || focused_window < 0 ||
        windows[focused_window].kind != WINDOW_TASKS) return;
    if (task_selected_process < 0) {
        task_selected_process = delta < 0 ? task_process_count - 1 : 0;
    } else {
        task_selected_process += delta;
        if (task_selected_process < 0) task_selected_process = 0;
        if (task_selected_process >= task_process_count) {
            task_selected_process = task_process_count - 1;
        }
    }

    struct window* window = &windows[focused_window];
    int rows = task_visible_rows(window);
    if ((uint32_t)task_selected_process < task_process_scroll) {
        task_process_scroll = (uint32_t)task_selected_process;
    } else if ((uint32_t)task_selected_process >= task_process_scroll + (uint32_t)rows) {
        task_process_scroll = (uint32_t)task_selected_process - (uint32_t)rows + 1;
    }
    desktop_dirty = 1;
}

static void end_selected_task(void) {
    if (task_selected_process < 0 || task_selected_process >= task_process_count) {
        set_task_status("SELECT A PROCESS");
        desktop_dirty = 1;
        return;
    }
    uint32_t pid = task_processes[task_selected_process].pid;
    if (might_kill_task(pid) < 0) {
        set_task_status("PROCESS COULD NOT END");
        desktop_dirty = 1;
        return;
    }
    task_selected_process = -1;
    refresh_task_processes();
    set_task_status("PROCESS ENDED");
    desktop_dirty = 1;
}

static void draw_rounded_icon_box(int32_t x, int32_t y, int32_t size, uint32_t top_col, uint32_t bot_col) {
    int32_t r = 7;
    for (int32_t dy = 0; dy < size; dy++) {
        uint32_t row_col = shade_color(top_col, bot_col, (uint32_t)dy, (uint32_t)size);
        for (int32_t dx = 0; dx < size; dx++) {
            int32_t cx = (dx < r) ? (r - dx) : (dx >= size - r) ? (dx - (size - 1 - r)) : 0;
            int32_t cy = (dy < r) ? (r - dy) : (dy >= size - r) ? (dy - (size - 1 - r)) : 0;
            int32_t d2 = cx * cx + cy * cy;
            if (cx > 0 && cy > 0) {
                if (d2 > r * r + 4) continue;
                if (d2 > (r - 1) * (r - 1)) {
                    blend_rect(x + dx, y + dy, 1, 1, row_col, 140);
                    continue;
                }
            }
            fill_rect(x + dx, y + dy, 1, 1, row_col);
        }
    }
    blend_rect(x + 4, y + 1, size - 8, 1, 0xFFFFFF, 80);
}

static void draw_desktop_icons(void) {
    /* 1. FILES (amber folder) */
    draw_rounded_icon_box(30, 68, 36, 0xF59E0B, 0xB45309);
    fill_rect(36, 77, 10, 4, 0xFEF3C7);
    fill_rect(36, 80, 24, 15, 0xFDE68A);
    draw_icon_label(tr(TR_FILES), 48, 107);

    /* 2. SYSTEM INFO (cyan chip) */
    draw_rounded_icon_box(30, 144, 36, 0x06B6D4, 0x0E7490);
    fill_rect(39, 153, 18, 18, 0xCFFAFE);
    fill_rect(43, 157, 10, 10, 0x0E7490);
    draw_icon_label("SYSTEM INFO", 48, 183);

    /* 3. CALCULATOR (indigo grid) */
    draw_rounded_icon_box(30, 220, 36, 0x6366F1, 0x4338CA);
    fill_rect(38, 228, 20, 6, 0xE0E7FF);
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 3; c++)
            fill_rect(38 + c * 7, 237 + r * 6, 5, 4, 0xC7D2FE);
    draw_icon_label("CALCULATOR", 48, 259);

    /* 4. SETTINGS (slate sliders) */
    draw_rounded_icon_box(30, 296, 36, 0x64748B, 0x334155);
    fill_rect(37, 306, 22, 2, 0xCBD5E1);
    fill_rect(42, 303, 5, 8, 0x38BDF8);
    fill_rect(37, 316, 22, 2, 0xCBD5E1);
    fill_rect(50, 313, 5, 8, 0x38BDF8);
    draw_icon_label("SETTINGS", 48, 335);

    /* 5. TASK MANAGER (emerald bars) */
    draw_rounded_icon_box(30, 372, 36, 0x10B981, 0x047857);
    fill_rect(38, 392, 4, 8, 0xD1FAE5);
    fill_rect(45, 385, 4, 15, 0xD1FAE5);
    fill_rect(52, 380, 4, 20, 0xD1FAE5);
    draw_icon_label("TASK MANAGER", 48, 411);

    /* 6. BROWSER (sky blue globe) */
    draw_rounded_icon_box(30, 448, 36, 0x3B82F6, 0x1D4ED8);
    draw_circle(48, 466, 10, 0xDBEAFE);
    fill_rect(39, 465, 18, 2, 0x2563EB);
    fill_rect(47, 457, 2, 18, 0x2563EB);
    draw_icon_label(tr(TR_BROWSER), 48, 487);

    /* 7. 3D CAR (crimson badge) */
    draw_rounded_icon_box(30, 524, 36, 0xEF4444, 0xB91C1C);
    fill_rect(36, 540, 24, 8, 0xFEE2E2);
    fill_rect(41, 534, 14, 6, 0xFECACA);
    fill_rect(38, 547, 5, 4, 0x1E293B);
    fill_rect(53, 547, 5, 4, 0x1E293B);
    draw_icon_label("3D CAR", 48, 563);

    /* 8. EDITOR (violet document) */
    draw_rounded_icon_box(126, 68, 36, 0x8B5CF6, 0x6D28D9);
    fill_rect(134, 77, 20, 2, 0xEDE9FE);
    fill_rect(134, 83, 15, 2, 0xDDD6FE);
    fill_rect(134, 89, 18, 2, 0xDDD6FE);
    fill_rect(134, 95, 12, 2, 0xC4B5FD);
    draw_icon_label(tr(TR_EDITOR), 144, 107);

    /* 9. VAULT (teal padlock) */
    draw_rounded_icon_box(126, 144, 36, 0x14B8A6, 0x0F766E);
    fill_rect(139, 152, 10, 7, 0xCCFBF1);
    fill_rect(141, 154, 6, 5, 0x0F766E);
    fill_rect(136, 159, 16, 12, 0x99F6E4);
    draw_icon_label(tr(TR_VAULT), 144, 183);
}

static void draw_top_panel(uint32_t ticks) {
    draw_beveled_rect(0, 0, (int32_t)screen_width, 42, 0x263750, 0x111A29, 1, 1);
    draw_beveled_rect(15, 8, 24, 26, 0x3E78A7, 0x1B3B63, 1, 0);
    fill_rect(21, 15, 3, 12, COLOR_TEXT);
    fill_rect(30, 15, 3, 12, COLOR_TEXT);
    draw_text("MIGHT OS", 48, 16, COLOR_TEXT, 1);

    uint32_t seconds = ticks / 30;
    char clock[24] = "UPTIME 00:00:00";
    clock[7] = (char)('0' + (seconds / 36000) % 10);
    clock[8] = (char)('0' + (seconds / 3600) % 10);
    clock[10] = (char)('0' + (seconds / 600) % 6);
    clock[11] = (char)('0' + (seconds / 60) % 10);
    clock[13] = (char)('0' + (seconds % 60) / 10);
    clock[14] = (char)('0' + seconds % 10);
    int32_t clock_width = (int32_t)text_width(clock, 1);
    int32_t clock_x = (int32_t)screen_width - clock_width - 18;
    draw_beveled_rect(clock_x - 8, 8, clock_width + 16, 27,
                      0x324865, 0x1C2A3D, 1, 0);
    draw_text(clock, clock_x, 18, COLOR_TEXT, 1);
}

static uint32_t taskbar_y(void) {
    uint32_t height = screen_height < 620 ? 46 : TASKBAR_HEIGHT;
    return screen_height - height;
}

static void draw_taskbar(uint32_t ticks) {
    uint32_t y = taskbar_y();
    uint32_t height = screen_height - y;
    draw_beveled_rect(0, (int32_t)y, (int32_t)screen_width, (int32_t)height,
                      0x26364E, 0x111A29, 1, 1);

    int start_x = 14;
    int start_y = (int32_t)y + 10;
    int start_hover = cursor_x >= start_x && cursor_x < start_x + 34 &&
                      cursor_y >= start_y && cursor_y < start_y + 34;
    draw_beveled_rect(start_x, start_y, 34, 34,
                      start_hover ? 0x3E5D82 : 0x2A3E5A, 0x18263A,
                      !(start_hover && previous_mouse_buttons), 0);
    fill_rect(23, (int32_t)y + 18, 16, 3, COLOR_BLUE);
    fill_rect(23, (int32_t)y + 24, 16, 3, COLOR_TEXT);
    fill_rect(23, (int32_t)y + 30, 16, 3, COLOR_BLUE);

    int32_t search_x = 58;
    int32_t search_width = screen_width > 700 ? 210 : (int32_t)screen_width / 3;
    int search_hover = cursor_x >= search_x && cursor_x < search_x + search_width &&
                       cursor_y >= (int32_t)y + 10 && cursor_y < (int32_t)y + 44;
    draw_beveled_rect(search_x, (int32_t)y + 10, search_width, 34,
                      search_hover ? 0x405C7D : 0x324865,
                      search_hover ? 0x243750 : 0x1F3048,
                      !(search_hover && previous_mouse_buttons), 0);
    draw_circle(search_x + 17, (int32_t)y + 26, 5, COLOR_MUTED);
    fill_rect(search_x + 21, (int32_t)y + 30, 5, 2, COLOR_MUTED);
    draw_text("SEARCH", search_x + 34, (int32_t)y + 23, COLOR_MUTED, 1);

    int32_t app_x = search_x + search_width + 22;
    const char (*icons[7])[17] = {
        icon_files, icon_terminal, icon_calculator, icon_system,
        icon_wallpaper, icon_tasks, icon_browser
    };
    for (uint32_t i = 0; i < 7 && app_x + (int32_t)i * 54 + 34 < (int32_t)screen_width - 140; i++) {
        int32_t ix = app_x + (int32_t)i * 54;
        int32_t tile_y = (int32_t)y + 10;
        int hovered = cursor_x >= ix && cursor_x < ix + 34 &&
                      cursor_y >= tile_y && cursor_y < tile_y + 34;
        int active = (i == 1 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_TERMINAL) ||
                     (i == 0 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_FILES) ||
                     (i == 3 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_ABOUT) ||
                     (i == 4 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_SETTINGS) ||
                     (i == 5 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_TASKS) ||
                     (i == 6 && focused_window >= 0 &&
                      windows[focused_window].kind == WINDOW_BROWSER);
        draw_beveled_rect(ix, tile_y, 34, 34,
                          hovered || active ? 0x3A5272 : 0x253750,
                          active ? 0x1F3048 : 0x172438,
                          !(hovered && previous_mouse_buttons), 0);
        if (active) fill_rect(ix + 5, tile_y + 31, 24, 2, COLOR_BLUE);
        draw_pixel_icon(icons[i], ix + 9, (int32_t)y + 19, 1);
    }

    int32_t clock_x = (int32_t)screen_width - 116;
    draw_beveled_rect(clock_x, (int32_t)y + 7, 104, (int32_t)height - 14,
                      0x324865, 0x1C2A3D, 1, 0);
    uint32_t seconds = ticks / 30;
    char clock[6] = {
        (char)('0' + (seconds / 36000) % 10),
        (char)('0' + (seconds / 3600) % 10),
        ':',
        (char)('0' + (seconds / 600) % 6),
        (char)('0' + (seconds / 60) % 10),
        '\0'
    };
    draw_text(clock, (int32_t)screen_width - 105, (int32_t)y + 18, COLOR_TEXT, 1);
    draw_text("UPTIME", (int32_t)screen_width - 105, (int32_t)y + 32, COLOR_MUTED, 1);
}

static void present_cursor_at(int32_t x, int32_t y, int visible) {
    static const uint16_t shape[16] = {
        0x8000,0xC000,0xE000,0xF000,0xF800,0xFC00,0xFE00,0xFF00,
        0xFF80,0xFC00,0xCC00,0x8600,0x0600,0x0300,0x0300,0x0000
    };
    if (x < 0 || y < 0 || x >= (int32_t)screen_width || y >= (int32_t)screen_height) return;
    uint32_t width = screen_width - (uint32_t)x;
    uint32_t height = screen_height - (uint32_t)y;
    if (width > 16) width = 16;
    if (height > 16) height = 16;
    for (uint32_t row = 0; row < height; row++) {
        int32_t last = -1;
        for (int32_t col = 0; col < (int32_t)width; col++) {
            if (shape[row] & (0x8000 >> col)) last = col;
        }
        for (uint32_t column = 0; column < width; column++) {
            uint32_t pixel = desktop_buffer[((uint32_t)y + row) * screen_width +
                                            (uint32_t)x + column];
            if (visible && last >= 0 && (int32_t)column <= last) {
                pixel = 0x050914;
                if (shape[row] & (0x8000 >> column)) pixel = COLOR_TEXT;
            }
            cursor_patch[row * width + column] = pixel;
        }
    }
    static int region_error_reported;
    if (might_blit_framebuffer_rect(cursor_patch, (uint32_t)x, (uint32_t)y,
                                    width, height) < 0 && !region_error_reported) {
        might_print("[WM] Cursor region blit rejected\n");
        region_error_reported = 1;
    }
}

static void draw_desktop(uint32_t ticks) {
    draw_wallpaper();
    draw_desktop_icons();
    for (int i = 0; i < window_count; i++) {
        struct window* window = &windows[window_order[i]];
        if (!window->visible || window->minimized) continue;
        if (window->kind == WINDOW_WELCOME) draw_welcome_window(window);
        else if (window->kind == WINDOW_TERMINAL) draw_terminal_window(window);
        else if (window->kind == WINDOW_ABOUT) draw_about_window(window, ticks);
        else if (window->kind == WINDOW_FILES) draw_files_window(window);
        else if (window->kind == WINDOW_SETTINGS) draw_settings_window(window);
        else if (window->kind == WINDOW_TASKS) draw_task_manager_window(window);
        else if (window->kind == WINDOW_BROWSER) draw_browser_window(window);
        else if (window->kind == WINDOW_EDITOR) draw_editor_window(window);
        else if (window->kind == WINDOW_VAULT) draw_vault_window(window);
        else if (window->kind == WINDOW_CAR) draw_car_window(window);
        else draw_system_window(window);
    }
    draw_top_panel(ticks);
    draw_taskbar(ticks);
}

static int point_in_rect(int32_t x, int32_t y, int32_t rx, int32_t ry, int32_t width, int32_t height) {
    return x >= rx && y >= ry && x < rx + width && y < ry + height;
}

static int hover_target_at(int32_t x, int32_t y) {
    if (y >= (int32_t)taskbar_y()) {
        int32_t bar_y = (int32_t)taskbar_y() + 10;
        if (point_in_rect(x, y, 14, bar_y, 34, 34)) return 1;
        int32_t search_width = screen_width > 700 ? 210 : (int32_t)screen_width / 3;
        if (point_in_rect(x, y, 58, bar_y, search_width, 34)) return 2;
        int32_t app_x = 58 + search_width + 22;
        for (int i = 0; i < 7 && app_x + i * 54 + 34 < (int32_t)screen_width - 140; i++) {
            if (point_in_rect(x, y, app_x + i * 54, bar_y, 34, 34)) return 3 + i;
        }
        return -1;
    }

    for (int i = window_count - 1; i >= 0; i--) {
        int id = window_order[i];
        const struct window* window = &windows[id];
        if (!window->visible || window->minimized) continue;
        if (!point_in_rect(x, y, window->x, window->y, window->width, window->height)) continue;
        int32_t control_y = window->y + 10;
        if (point_in_rect(x, y, window->x + window->width - 86, control_y, 20, 22)) return 16 + id * 3;
        if (point_in_rect(x, y, window->x + window->width - 58, control_y, 20, 22)) return 17 + id * 3;
        if (point_in_rect(x, y, window->x + window->width - 30, control_y, 20, 22)) return 18 + id * 3;
        if (window->kind == WINDOW_WELCOME && window->width >= 480 && window->height >= 360) {
            for (uint32_t card = 0; card < 3; card++) {
                int32_t cx, cy, cw, ch;
                get_welcome_card_rect(window, card, &cx, &cy, &cw, &ch);
                if (point_in_rect(x, y, cx, cy, cw, ch)) return 40 + (int)i * 3 + (int)card;
            }
        } else if (window->kind == WINDOW_SETTINGS) {
        int32_t sx = window->x + 28;
        int32_t sy = window->y + 72;
        if (point_in_rect(x, y, sx, sy + 188, 72, 26)) {
            might_lang_set(LANG_EN);
            desktop_dirty = 1;
        } else if (point_in_rect(x, y, sx + 84, sy + 188, 72, 26)) {
            might_lang_set(LANG_HY);
            desktop_dirty = 1;
        }
    } else if (window->kind == WINDOW_FILES) {
            if (point_in_rect(x, y, window->x + 24, window->y + 55, 32, 19)) return 100 + id;
            int32_t list_y = window->y + 110;
            int32_t row = y >= list_y ? (y - list_y) / 20 : -1;
            uint32_t visible_rows = window->height > 150 ?
                                   (uint32_t)(window->height - 165) / 20 : 1;
            if (row >= 0 && (uint32_t)row < visible_rows && row < file_entry_count) {
                return 70 + row;
            }
        } else if (window->kind == WINDOW_TASKS) {
            int32_t button_y = window->y + window->height - 44;
            if (point_in_rect(x, y, window->x + window->width - 196, button_y, 84, 28)) {
                return 120 + id * 2;
            }
            if (point_in_rect(x, y, window->x + window->width - 104, button_y, 84, 28)) {
                return 121 + id * 2;
            }
            int32_t row_start = task_rows_start(window);
            int row = y >= row_start ? (y - row_start) / TASK_MANAGER_ROW_HEIGHT : -1;
            if (row >= 0 && row < task_visible_rows(window) &&
                task_process_scroll + (uint32_t)row < (uint32_t)task_process_count) {
                return 140 + row;
            }
        }
        return -1;
    }
    return -1;
}

static void launch_app(const char* name, const char* command) {
    open_window(WINDOW_TERMINAL);
    if (command) {
        terminal_write("> ");
        terminal_write(command);
        terminal_write("\n");
    }
    terminal_write("Launching ");
    terminal_write(name);
    terminal_write("...\n");
    if (might_spawn(name) < 0) {
        terminal_write("Unable to launch ");
        terminal_write(name);
        terminal_write(".\n");
    }
}

static void launch_browser_app(void) {
    if (might_spawn("BROWSER") < 0) {
        might_print("[WM] Unable to launch /SYS/BROWSER.\n");
    }
}

static void handle_terminal_key(int32_t code) {
    if (code == MIGHT_KEY_PAGE_UP) {
        uint32_t page = windows[focused_window].height > 180 ?
                        (uint32_t)(windows[focused_window].height - 100) / 28 : 1;
        terminal_scroll += page ? page : 1;
        if (terminal_scroll >= terminal_line_count) terminal_scroll = terminal_line_count - 1;
        return;
    }
    if (code == MIGHT_KEY_PAGE_DOWN) {
        uint32_t page = windows[focused_window].height > 180 ?
                        (uint32_t)(windows[focused_window].height - 100) / 28 : 1;
        terminal_scroll = terminal_scroll > page ? terminal_scroll - page : 0;
        return;
    }
}

static void open_terminal(void) {
    if (open_window(WINDOW_TERMINAL) < 0) return;
    terminal_write("Starting /SYS/SH...\n");
    if (might_spawn("SH") < 0) {
        terminal_write("Unable to start /SYS/SH.\n");
    }
}

static void activate_welcome_card(const struct window* window, uint32_t card) {
    if (card == 0) launch_app("FM", "files");
    else if (card == 1) open_terminal();
    else launch_app("CALC", "calc");
    (void)window;
}

static void handle_window_click(int id, int32_t x, int32_t y) {
    struct window* window = &windows[id];
    focus_window(id);

    if (point_in_rect(x, y, window->x + window->width - 30, window->y + 10, 20, 22)) {
        close_window(id);
        return;
    }
    if (point_in_rect(x, y, window->x + window->width - 86, window->y + 10, 20, 22)) {
        window->minimized = 1;
        dragging_window = -1;
        resizing_window = -1;
        focus_top_window();
        desktop_dirty = 1;
        return;
    }
    if (point_in_rect(x, y, window->x + window->width - 58, window->y + 10, 20, 22)) {
        if (window->maximized) {
            window->x = window->restore_x;
            window->y = window->restore_y;
            window->width = window->restore_width;
            window->height = window->restore_height;
            window->maximized = 0;
        } else {
            window->restore_x = window->x;
            window->restore_y = window->y;
            window->restore_width = window->width;
            window->restore_height = window->height;
            window->x = 0;
            window->y = 42;
            window->width = (int32_t)screen_width;
            window->height = (int32_t)taskbar_y() - window->y;
            window->maximized = 1;
        }
        clamp_window(window);
        desktop_dirty = 1;
        return;
    }
    if (window->kind == WINDOW_BROWSER &&
        point_in_rect(x, y, window->x + window->width - 18,
                      window->y + window->height - 18, 18, 18)) {
        resizing_window = id;
        return;
    }
    if (y < window->y + WINDOW_TITLEBAR_HEIGHT) {
        dragging_window = id;
        drag_offset_x = x - window->x;
        drag_offset_y = y - window->y;
        return;
    }
    if (window->kind == WINDOW_WELCOME && window->width >= 480 && window->height >= 360) {
        for (uint32_t card = 0; card < 3; card++) {
            int32_t cx, cy, cw, ch;
            get_welcome_card_rect(window, card, &cx, &cy, &cw, &ch);
            if (point_in_rect(x, y, cx, cy, cw, ch)) {
                activate_welcome_card(window, card);
                return;
            }
        }
    } else if (window->kind == WINDOW_SETTINGS) {
        int32_t sx = window->x + 28;
        int32_t sy = window->y + 72;
        if (point_in_rect(x, y, sx, sy + 188, 72, 26)) {
            might_lang_set(LANG_EN);
            desktop_dirty = 1;
        } else if (point_in_rect(x, y, sx + 84, sy + 188, 72, 26)) {
            might_lang_set(LANG_HY);
            desktop_dirty = 1;
        }
    } else if (window->kind == WINDOW_FILES) {
        if (point_in_rect(x, y, window->x + 24, window->y + 55, 32, 19)) {
            go_up_files_directory();
            return;
        }
        int32_t list_y = window->y + 110;
        int32_t row = y >= list_y ? (y - list_y) / 20 : -1;
        uint32_t visible_rows = window->height > 150 ? (uint32_t)(window->height - 165) / 20 : 1;
        if (row >= 0 && (uint32_t)row < visible_rows && row < file_entry_count) {
            selected_file = row;
            if (file_entries[row].type == 2) {
                char path[MIGHT_PATH_MAX];
                if (!make_entry_path(file_entries[row].name, path)) {
                    terminal_write("File Manager path is too long.\n");
                    return;
                }
                set_files_directory(path);
                return;
            }
            char filename[17];
            copy_entry_name(row, filename);
            char file_path[MIGHT_PATH_MAX];
            if (!make_entry_path(filename, file_path)) {
                terminal_write("File Manager path is too long.\n");
                return;
            }
            int length = might_read_file_sized(file_path, file_preview, sizeof(file_preview) - 1);
            if (length < 0) {
                set_file_message("Unable to read file");
                return;
            }
            file_preview[length < (int)sizeof(file_preview) - 1 ? length : (int)sizeof(file_preview) - 1] = '\0';
            if (length >= 4 && (uint8_t)file_preview[0] == 0x7F &&
                file_preview[1] == 'E' && file_preview[2] == 'L' && file_preview[3] == 'F') {
                if (might_spawn(file_path) < 0) {
                    set_file_message("Unable to launch ELF application");
                    terminal_write("Unable to launch ");
                    terminal_write(file_path);
                    terminal_write("\n");
                } else {
                    terminal_write("Opened ");
                    terminal_write(filename);
                    terminal_write("\n");
                    file_preview[0] = '\0';
                }
            } else if (file_entries[row].type == 1) {
                if (wallpaper_has_suffix(filename, ".RAW") ||
                    wallpaper_has_suffix(filename, ".BMP")) {
                    if (might_set_wallpaper(file_path) == 0) {
                        terminal_write("Wallpaper updated: ");
                        terminal_write(file_path);
                        terminal_write("\n");
                        file_preview[0] = '\0';
                    } else {
                        set_file_message("Unable to apply wallpaper");
                        terminal_write("Unable to apply wallpaper: ");
                        terminal_write(file_path);
                        terminal_write("\n");
                    }
                } else {
                    for (int i = 0; file_preview[i]; i++) {
                        if ((uint8_t)file_preview[i] < 32 || (uint8_t)file_preview[i] > 126) {
                            file_preview[i] = ' ';
                        }
                    }
                }
            }
        }
    } else if (window->kind == WINDOW_TASKS) {
        int32_t button_y = window->y + window->height - 44;
        if (point_in_rect(x, y, window->x + window->width - 196, button_y, 84, 28)) {
            refresh_task_processes();
            desktop_dirty = 1;
            return;
        }
        if (point_in_rect(x, y, window->x + window->width - 104, button_y, 84, 28)) {
            end_selected_task();
            return;
        }
        int32_t row_start = task_rows_start(window);
        int row = y >= row_start ? (y - row_start) / TASK_MANAGER_ROW_HEIGHT : -1;
        if (row >= 0 && row < task_visible_rows(window)) {
            uint32_t index = task_process_scroll + (uint32_t)row;
            if (index < (uint32_t)task_process_count) {
                task_selected_process = (int)index;
                desktop_dirty = 1;
            }
        }
    } else if (window->kind == WINDOW_BROWSER) {
        browser_handle_click(x - (window->x + 3),
                             y - (window->y + WINDOW_TITLEBAR_HEIGHT + 1));
        desktop_dirty = 1;
    }
}

static void handle_click(int32_t x, int32_t y) {
    for (int i = window_count - 1; i >= 0; i--) {
        int id = window_order[i];
        struct window* window = &windows[id];
        if (!window->visible || window->minimized) continue;
        if (point_in_rect(x, y, window->x, window->y, window->width, window->height)) {
            handle_window_click(id, x, y);
            return;
        }
    }

    if (y >= (int32_t)taskbar_y()) {
        int32_t search_width = screen_width > 700 ? 210 : (int32_t)screen_width / 3;
        if (point_in_rect(x, y, 58, (int32_t)taskbar_y() + 10, search_width, 34)) {
            open_terminal();
            return;
        }
        int32_t app_x = 58 + search_width + 22;
        if (point_in_rect(x, y, app_x, (int32_t)taskbar_y() + 10, 34, 34)) launch_app("FM", "files");
        else if (point_in_rect(x, y, app_x + 54, (int32_t)taskbar_y() + 10, 34, 34)) open_terminal();
        else if (point_in_rect(x, y, app_x + 108, (int32_t)taskbar_y() + 10, 34, 34)) launch_app("CALC", "calc");
        else if (point_in_rect(x, y, app_x + 162, (int32_t)taskbar_y() + 10, 34, 34)) launch_app("ABOUT", "about");
        else if (point_in_rect(x, y, app_x + 216, (int32_t)taskbar_y() + 10, 34, 34)) open_window(WINDOW_SETTINGS);
        else if (app_x + 304 < (int32_t)screen_width - 140 &&
                 point_in_rect(x, y, app_x + 270, (int32_t)taskbar_y() + 10, 34, 34)) {
            launch_app("TASKMGR", "taskmgr");
        } else if (app_x + 358 < (int32_t)screen_width - 140 &&
                   point_in_rect(x, y, app_x + 324, (int32_t)taskbar_y() + 10, 34, 34)) {
            if (find_window(WINDOW_BROWSER) >= 0) open_window(WINDOW_BROWSER);
            else launch_browser_app();
        }
        return;
    }

    if (point_in_rect(x, y, 10, 64, 100, 68)) launch_app("FM", "files");
    else if (point_in_rect(x, y, 10, 140, 112, 68)) launch_app("ABOUT", "about");
    else if (point_in_rect(x, y, 10, 216, 112, 68)) launch_app("CALC", "calculator");
    else if (point_in_rect(x, y, 10, 292, 112, 68)) open_window(WINDOW_SETTINGS);
    else if (point_in_rect(x, y, 10, 368, 112, 68)) launch_app("TASKMGR", "taskmgr");
    else if (point_in_rect(x, y, 10, 444, 112, 68)) launch_browser_app();
    else if (point_in_rect(x, y, 10, 520, 112, 68)) {
        if (find_window(WINDOW_CAR) < 0) car_game_init();
        open_window(WINDOW_CAR);
    }
    else if (point_in_rect(x, y, 120, 64, 96, 68)) open_window(WINDOW_EDITOR);
    else if (point_in_rect(x, y, 120, 140, 96, 68)) open_window(WINDOW_VAULT);
}

static void handle_mouse_event(const struct might_input_event* event) {
    int32_t old_x = cursor_x;
    int32_t old_y = cursor_y;
    int old_hover = hover_target_at(old_x, old_y);
    int32_t dx = event->dx;
    int32_t dy = event->dy;
    int32_t mag = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    if (mag > 6) {
        dx = (dx * 3) / 2;
        dy = (dy * 3) / 2;
    }
    cursor_x += dx;
    cursor_y += dy;
    if (cursor_x < 0) cursor_x = 0;
    if (cursor_y < 42) cursor_y = 42;
    if (cursor_x >= (int32_t)screen_width) cursor_x = (int32_t)screen_width - 1;
    if (cursor_y >= (int32_t)screen_height) cursor_y = (int32_t)screen_height - 1;
    if (cursor_x != old_x || cursor_y != old_y) {
        cursor_moved = 1;
        if (old_hover != hover_target_at(cursor_x, cursor_y)) desktop_dirty = 1;
    }

    uint32_t left = event->buttons & 1;
    if (left && !previous_mouse_buttons) {
        handle_click(cursor_x, cursor_y);
        desktop_dirty = 1;
    }
    if (left && dragging_window >= 0) {
        int32_t old_window_x = windows[dragging_window].x;
        int32_t old_window_y = windows[dragging_window].y;
        windows[dragging_window].x = cursor_x - drag_offset_x;
        windows[dragging_window].y = cursor_y - drag_offset_y;
        clamp_window(&windows[dragging_window]);
        if (windows[dragging_window].x != old_window_x ||
            windows[dragging_window].y != old_window_y) desktop_dirty = 1;
    }
    if (left && resizing_window >= 0) {
        struct window* window = &windows[resizing_window];
        int32_t old_width = window->width;
        int32_t old_height = window->height;
        int32_t width = cursor_x - window->x + 1;
        int32_t height = cursor_y - window->y + 1;
        int32_t min_width = screen_width < 480 ? (int32_t)screen_width : 480;
        int32_t min_height = screen_height < 300 ? (int32_t)screen_height : 300;
        int32_t max_width = (int32_t)screen_width - window->x;
        int32_t max_height = (int32_t)taskbar_y() - window->y;
        if (width < min_width) width = min_width;
        if (height < min_height) height = min_height;
        if (width > max_width) width = max_width;
        if (height > max_height) height = max_height;
        window->width = width;
        window->height = height;
        clamp_window(window);
        if (window->width != old_width || window->height != old_height) desktop_dirty = 1;
    }
    if (!left) dragging_window = -1;
    if (!left) resizing_window = -1;
    previous_mouse_buttons = left;
}

static void handle_keyboard_event(const struct might_input_event* event) {
    int32_t code = event->code;
    if ((event->modifiers & MIGHT_MOD_ALT) && code == MIGHT_KEY_TAB) {
        cycle_focus();
        return;
    }
    if ((event->modifiers & MIGHT_MOD_ALT) &&
        (code == MIGHT_KEY_LEFT || code == MIGHT_KEY_RIGHT ||
         code == MIGHT_KEY_UP || code == MIGHT_KEY_DOWN)) {
        int32_t dx = (code == MIGHT_KEY_LEFT) ? -16 : (code == MIGHT_KEY_RIGHT) ? 16 : 0;
        int32_t dy = (code == MIGHT_KEY_UP) ? -16 : (code == MIGHT_KEY_DOWN) ? 16 : 0;
        move_focused_window(dx, dy);
        return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_TASKS) {
        if (code == MIGHT_KEY_UP) move_task_selection(-1);
        else if (code == MIGHT_KEY_DOWN) move_task_selection(1);
        else if (code == MIGHT_KEY_PAGE_UP) {
            move_task_selection(-(task_visible_rows(&windows[focused_window]) - 1));
        } else if (code == MIGHT_KEY_PAGE_DOWN) {
            move_task_selection(task_visible_rows(&windows[focused_window]) - 1);
        } else if (code == 'r' || code == 'R') {
            refresh_task_processes();
            desktop_dirty = 1;
        } else if (code == 'k' || code == 'K') {
            end_selected_task();
        }
        if (code == MIGHT_KEY_UP || code == MIGHT_KEY_DOWN ||
            code == MIGHT_KEY_PAGE_UP || code == MIGHT_KEY_PAGE_DOWN ||
            code == 'r' || code == 'R' || code == 'k' || code == 'K') return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_BROWSER) {
        if (browser_handle_key(code, event->modifiers)) {
            close_window(focused_window);
        }
        desktop_dirty = 1;
        return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_EDITOR) {
        editor_handle_key(code, event->modifiers);
        desktop_dirty = 1;
        return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_VAULT) {
        vault_handle_key(code, event->modifiers);
        desktop_dirty = 1;
        return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_CAR) {
        car_game_handle_key(code);
        desktop_dirty = 1;
        return;
    }

    if (code == MIGHT_KEY_LEFT || code == MIGHT_KEY_RIGHT ||
        code == MIGHT_KEY_UP || code == MIGHT_KEY_DOWN) {
        int32_t old_x = cursor_x;
        int32_t old_y = cursor_y;
        int old_hover = hover_target_at(old_x, old_y);
        cursor_x += (code == MIGHT_KEY_LEFT) ? -14 : (code == MIGHT_KEY_RIGHT) ? 14 : 0;
        cursor_y += (code == MIGHT_KEY_UP) ? -14 : (code == MIGHT_KEY_DOWN) ? 14 : 0;
        if (cursor_x < 0) cursor_x = 0;
        if (cursor_y < 42) cursor_y = 42;
        if (cursor_x >= (int32_t)screen_width) cursor_x = (int32_t)screen_width - 1;
        if (cursor_y >= (int32_t)screen_height) cursor_y = (int32_t)screen_height - 1;
        if (cursor_x != old_x || cursor_y != old_y) {
            cursor_moved = 1;
            if (old_hover != hover_target_at(cursor_x, cursor_y)) desktop_dirty = 1;
        }
        return;
    }

    if (focused_window >= 0 && windows[focused_window].kind == WINDOW_TERMINAL) {
        handle_terminal_key(code);
        return;
    }
    if (code == MIGHT_KEY_ENTER || code == ' ') handle_click(cursor_x, cursor_y);
    else if (code == MIGHT_KEY_ESCAPE && focused_window >= 0) close_window(focused_window);
}

static void collect_stdout(void) {
    char output[256];
    int count = might_read_stdout(output, sizeof(output));
    if (count > 0) {
        for (int i = 0; i < count; i++) terminal_write_char(output[i]);
        desktop_dirty = 1;
    }
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    uint64_t dimensions = might_get_screen_size();
    screen_width = (uint32_t)dimensions;
    screen_height = (uint32_t)(dimensions >> 32);
    if (screen_width < 128 || screen_height < 180) {
        might_print("[WM] Invalid framebuffer dimensions\n");
        return 1;
    }
    if (screen_width > WM_MAX_WIDTH) screen_width = WM_MAX_WIDTH;
    if (screen_height > WM_MAX_HEIGHT) screen_height = WM_MAX_HEIGHT;

    cursor_x = (int32_t)screen_width / 2;
    cursor_y = (int32_t)screen_height / 2;
    might_set_wallpaper("/SYS/WALLPAPERS/YEREVAN.BMP");
    open_window(WINDOW_WELCOME);
    might_print("[WM] Interactive Ring 3 desktop started\n");

    uint32_t last_second = UINT32_MAX;
    uint32_t last_frame_tick = UINT32_MAX;
    int blit_error_reported = 0;
    for (;;) {
        if (browser_poll()) desktop_dirty = 1;
        int car_dirty = 0;
        if (find_window(WINDOW_CAR) >= 0) {
            car_game_tick(might_get_ticks());
            car_dirty = 1;
        }
        vnc_server_poll(desktop_buffer, screen_width, screen_height);
        if (might_get_terminal_clear()) {
            terminal_clear();
            desktop_dirty = 1;
        }
        int wallpaper_changed = reload_wallpaper_if_changed();
        if (wallpaper_changed) desktop_dirty = 1;
        int request = might_get_desktop_request();
        if (request == MIGHT_DESKTOP_ABOUT) open_window(WINDOW_ABOUT);
        else if (request == MIGHT_DESKTOP_FILES) open_window(WINDOW_FILES);
        else if (request == MIGHT_DESKTOP_SETTINGS) open_window(WINDOW_SETTINGS);
        else if (request == MIGHT_DESKTOP_TASKS) open_window(WINDOW_TASKS);
        else if (request == MIGHT_DESKTOP_BROWSER) {
            char url[256];
            int length = might_read_file_sized("/SYS/BROWSER.URL", url, sizeof(url) - 1);
            if (length < 0) {
                url[0] = '\0';
                might_print("[WM] Browser launch URL unavailable; using the default page.\n");
            } else {
                if (length >= (int)sizeof(url)) length = sizeof(url) - 1;
                url[length] = '\0';
            }
            int id = open_window(WINDOW_BROWSER);
            if (id >= 0) {
                struct window* window = &windows[id];
                uint32_t width = window->width > 6 ? (uint32_t)(window->width - 6) : 0;
                uint32_t height = window->height > WINDOW_TITLEBAR_HEIGHT + 4 ?
                                  (uint32_t)(window->height - WINDOW_TITLEBAR_HEIGHT - 4) : 0;
                browser_initialize(url, width, height);
            } else {
                might_print("[WM] Unable to create a Browser window.\n");
            }
        }
        if (request) desktop_dirty = 1;

        while (might_poll_input(&input_event) > 0) {
            if (input_event.type == MIGHT_INPUT_MOUSE) handle_mouse_event(&input_event);
            else if (input_event.type == MIGHT_INPUT_KEYBOARD) {
                int32_t old_x = cursor_x;
                int32_t old_y = cursor_y;
                handle_keyboard_event(&input_event);
                if (cursor_x != old_x || cursor_y != old_y) cursor_moved = 1;
                else desktop_dirty = 1;
            }
        }

        collect_stdout();
        uint32_t ticks = might_get_ticks();
        uint32_t second = ticks / 30;
        if (find_window(WINDOW_TASKS) >= 0 && second != last_task_refresh_second) {
            refresh_task_processes();
            last_task_refresh_second = second;
            desktop_dirty = 1;
        }
        if (second != last_second) desktop_dirty = 1;
        if (cursor_moved && !desktop_dirty) {
            if (presented_cursor_x != cursor_x || presented_cursor_y != cursor_y) {
                present_cursor_at(presented_cursor_x, presented_cursor_y, 0);
                present_cursor_at(cursor_x, cursor_y, 1);
                presented_cursor_x = cursor_x;
                presented_cursor_y = cursor_y;
            }
            cursor_moved = 0;
        }
        if (car_dirty && !desktop_dirty && might_get_display_owner() == 0) {
            int car_idx = find_window(WINDOW_CAR);
            if (car_idx >= 0 && windows[car_idx].visible && !windows[car_idx].minimized) {
                struct window* cw = &windows[car_idx];
                draw_car_window(cw);
                might_blit_framebuffer(desktop_buffer, screen_width, screen_height);
                present_cursor_at(cursor_x, cursor_y, 1);
                presented_cursor_x = cursor_x;
                presented_cursor_y = cursor_y;
            }
        }
        if (ticks != last_frame_tick && desktop_dirty &&
            might_get_display_owner() == 0) {
            draw_desktop(ticks);
            if (might_blit_framebuffer(desktop_buffer, screen_width, screen_height) < 0) {
                if (!blit_error_reported) {
                    might_print("[WM] Framebuffer blit rejected\n");
                    blit_error_reported = 1;
                }
                desktop_dirty = 1;
            } else {
                present_cursor_at(cursor_x, cursor_y, 1);
                presented_cursor_x = cursor_x;
                presented_cursor_y = cursor_y;
                desktop_dirty = 0;
            }
            cursor_moved = 0;
            last_second = second;
            last_frame_tick = ticks;
        } else {
            if (cursor_moved) {
                if (presented_cursor_x != cursor_x || presented_cursor_y != cursor_y) {
                    present_cursor_at(presented_cursor_x, presented_cursor_y, 0);
                    present_cursor_at(cursor_x, cursor_y, 1);
                    presented_cursor_x = cursor_x;
                    presented_cursor_y = cursor_y;
                }
                cursor_moved = 0;
            }
            if (ticks != last_frame_tick) {
                last_frame_tick = ticks;
                last_second = second;
            }
        }
        if (!cursor_moved && !desktop_dirty && !car_dirty) {
            might_yield();
        }
    }
}
