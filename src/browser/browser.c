#include "../user/lib/socket.h"
#include "../lib/inflate.h"
#include "browser.h"
#include "tls_client.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define BROWSER_MAX_WIDTH 1366
#define BROWSER_MAX_HEIGHT 768
#define URL_CAPACITY 256
#define HOST_CAPACITY 128
#define PATH_CAPACITY 256
#define RESPONSE_CAPACITY (1024 * 1024)
#define REQUEST_CAPACITY 1024
#define MAX_LINES 2048
#define LINE_CAPACITY 128
#define MAX_LINKS 48
#define HISTORY_CAPACITY 8
#define MAX_IMAGES 64
#define IMAGE_CACHE_CAPACITY (3 * 1024 * 1024)
#define IMAGE_DECODE_CAPACITY (5 * 1024 * 1024)
#define IMAGE_MAX_DIMENSION 768
#define IMAGE_MAX_FALLBACK_WIDTH 360
#define IMAGE_MAX_FALLBACK_HEIGHT 96
#define IMAGE_SOCKET_TIMEOUT_TICKS (5U * 30U)
#define IMAGE_LOAD_BUDGET_TICKS (6U * 30U)

#define COLOR_CHROME 0x172338
#define COLOR_CHROME_LIGHT 0x22334D
#define COLOR_ACCENT 0x4DA3FF
#define COLOR_TEXT 0x17202D
#define COLOR_MUTED 0x667386
#define COLOR_PAGE 0xF5F7FA
#define COLOR_LINK 0x1769AA
#define COLOR_BORDER 0xCBD3DE

struct browser_line {
    char text[LINE_CAPACITY];
    uint32_t color;
    uint16_t height;
    uint8_t scale;
    int16_t link;
    uint8_t length;
    uint8_t kind;
    uint8_t is_form_input;
    uint8_t is_form_submit;
    uint8_t align_center;
    int16_t image;
};

struct browser_link {
    char url[URL_CAPACITY];
    char download_name[URL_CAPACITY];
    uint8_t download;
};

struct browser_image {
    char url[URL_CAPACITY];
    char alt[64];
    uint16_t requested_width;
    uint16_t requested_height;
    uint16_t width;
    uint16_t height;
    uint16_t natural_width;
    uint16_t natural_height;
    uint8_t failed;
};

enum browser_request_stage {
    BROWSER_REQUEST_IDLE,
    BROWSER_REQUEST_DNS,
    BROWSER_REQUEST_CONNECT,
    BROWSER_REQUEST_TLS_HANDSHAKE,
    BROWSER_REQUEST_SEND,
    BROWSER_REQUEST_RECEIVE
};

enum browser_download_chunk_state {
    BROWSER_DOWNLOAD_CHUNK_SIZE,
    BROWSER_DOWNLOAD_CHUNK_DATA,
    BROWSER_DOWNLOAD_CHUNK_DATA_CR,
    BROWSER_DOWNLOAD_CHUNK_DATA_LF,
    BROWSER_DOWNLOAD_CHUNK_TRAILER,
    BROWSER_DOWNLOAD_CHUNK_FINISHED,
    BROWSER_DOWNLOAD_CHUNK_INVALID
};

struct browser_request {
    uint8_t active;
    uint8_t stage;
    uint8_t is_https;
    uint8_t http_fallback;
    uint8_t is_post;
    uint8_t is_image;
    uint8_t download_requested;
    uint8_t streaming_download;
    uint8_t download_file_created;
    uint8_t download_chunked;
    uint8_t download_chunk_state;
    int fd;
    uint32_t started_ticks;
    uint32_t timeout_ticks;
    uint32_t redirect_depth;
    uint32_t response_length;
    uint32_t request_length;
    uint32_t sent_length;
    uint32_t image_index;
    uint32_t address;
    uint32_t download_chunk_remaining;
    uint32_t download_chunk_line_length;
    uint16_t port;
    char url[URL_CAPACITY];
    char final_url[URL_CAPACITY];
    char host[HOST_CAPACITY];
    char path[PATH_CAPACITY];
    char download_name[URL_CAPACITY];
    char download_path[32];
    char download_chunk_line[32];
    char accept[40];
    char request[REQUEST_CAPACITY];
    char post_body[512];
    uint32_t post_body_length;
};

struct cached_image {
    char url[URL_CAPACITY];
    uint32_t offset;
    uint32_t pixels;
    uint32_t last_used;
    uint16_t width;
    uint16_t height;
    uint8_t used;
};

static uint8_t image_decode_arena[IMAGE_DECODE_CAPACITY];
static uint32_t image_decode_used;
static uint32_t image_decode_last_start;
static uint32_t image_decode_last_size;
static uint32_t image_cache_pixels[IMAGE_CACHE_CAPACITY / sizeof(uint32_t)];
static struct cached_image image_cache[MAX_IMAGES];
static uint32_t image_cache_clock;

static void* browser_image_alloc(size_t size);
static void* browser_image_realloc(void* pointer, size_t old_size, size_t new_size);
static void browser_image_free(void* pointer);
static void browser_image_memcpy(void* destination, const void* source, size_t length);
static void browser_image_memset(void* destination, int value, size_t length);
static int browser_image_abs(int value);

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS IMAGE_MAX_DIMENSION
#define STBI_ASSERT(value) ((void)0)
#define STBI_MALLOC(size) browser_image_alloc(size)
#define STBI_REALLOC_SIZED(pointer, old_size, new_size) \
    browser_image_realloc(pointer, old_size, new_size)
#define STBI_FREE(pointer) browser_image_free(pointer)
#define STBI_MEMCPY(destination, source, length) \
    browser_image_memcpy(destination, source, length)
#define STBI_MEMSET(destination, value, length) \
    browser_image_memset(destination, value, length)
#define memcpy browser_image_memcpy
#define memset browser_image_memset
#define abs(value) browser_image_abs(value)
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#undef memcpy
#undef memset
#undef abs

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

static uint32_t* framebuffer;
static uint32_t framebuffer_stride;
static int32_t framebuffer_origin_x;
static int32_t framebuffer_origin_y;
static char response[RESPONSE_CAPACITY + 1];
static uint8_t inflate_buf[RESPONSE_CAPACITY];
static int response_content_encoding = 0; /* 0=none, 1=gzip, 2=deflate */
static struct browser_line lines[MAX_LINES];
static struct browser_link links[MAX_LINKS];
static struct browser_image images[MAX_IMAGES];
static struct browser_request browser_request;
static char history[HISTORY_CAPACITY][URL_CAPACITY];
static char forward_history[HISTORY_CAPACITY][URL_CAPACITY];
static char current_url[URL_CAPACITY];
static char address_bar[URL_CAPACITY];
static char page_title[URL_CAPACITY];
static char status_text[96];
static char line_buffer[LINE_CAPACITY];
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t viewport_top;
static uint32_t viewport_bottom;
static uint32_t viewport_left;
static uint32_t viewport_right;
static uint32_t line_count;
static uint32_t document_height;
static uint32_t page_scroll;
static uint32_t link_count;
static uint32_t image_count;
static uint32_t line_length;
static uint32_t line_scale = 1;
static uint32_t line_color = COLOR_TEXT;
static int32_t line_link = -1;
static int pending_space;
static uint32_t history_count;
static uint32_t forward_history_count;
static int address_focused;
static int address_select_all;
static int page_truncated;
static int image_load_failed;
static uint32_t image_load_started;
static uint32_t image_load_next;
static int image_loading;
static int download_save_active;
static int download_save_created;
static uint32_t download_save_length;
static uint32_t download_save_offset;
static char download_save_path[32];

static uint32_t page_view_height(void);
static void show_download_result(const char* filename, int succeeded);
static int begin_browser_request(const char* url, uint32_t redirect_depth,
                                 const char* accept, uint32_t timeout_ticks,
                                 int is_image, uint32_t image_index,
                                 int download_requested, const char* download_name);

static void browser_image_memcpy(void* destination, const void* source, size_t length) {
    uint8_t* out = (uint8_t*)destination;
    const uint8_t* in = (const uint8_t*)source;
    for (size_t i = 0; i < length; i++) out[i] = in[i];
}

static void browser_image_memset(void* destination, int value, size_t length) {
    uint8_t* out = (uint8_t*)destination;
    for (size_t i = 0; i < length; i++) out[i] = (uint8_t)value;
}

static int browser_image_abs(int value) {
    return value < 0 ? -value : value;
}

static void* browser_image_alloc(size_t size) {
    if (!size) size = 1;
    size = (size + 7U) & ~(size_t)7U;
    if (size > IMAGE_DECODE_CAPACITY - image_decode_used) return 0;
    uint32_t offset = image_decode_used;
    image_decode_used += (uint32_t)size;
    image_decode_last_start = offset;
    image_decode_last_size = (uint32_t)size;
    return image_decode_arena + offset;
}

static void* browser_image_realloc(void* pointer, size_t old_size, size_t new_size) {
    if (!pointer) return browser_image_alloc(new_size);
    if (!new_size) return 0;
    if ((uint8_t*)pointer == image_decode_arena + image_decode_last_start &&
        old_size <= image_decode_last_size) {
        uint32_t aligned_size = (uint32_t)((new_size + 7U) & ~(size_t)7U);
        uint32_t preceding = image_decode_last_start;
        if (aligned_size <= IMAGE_DECODE_CAPACITY - preceding) {
            image_decode_used = preceding + aligned_size;
            image_decode_last_size = aligned_size;
            return pointer;
        }
    }
    void* replacement = browser_image_alloc(new_size);
    if (replacement) {
        size_t copy_length = old_size < new_size ? old_size : new_size;
        browser_image_memcpy(replacement, pointer, copy_length);
    }
    return replacement;
}

static void browser_image_free(void* pointer) {
    (void)pointer;
}

static uint32_t string_length(const char* text) {
    uint32_t length = 0;
    if (text) while (text[length]) length++;
    return length;
}

static int string_equal_ci(const char* left, const char* right) {
    while (*left && *right) {
        char a = *left++;
        char b = *right++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

static int string_equal(const char* left, const char* right) {
    while (*left && *right && *left == *right) {
        left++;
        right++;
    }
    return *left == '\0' && *right == '\0';
}

static int starts_with_ci(const char* text, const char* prefix) {
    while (*prefix) {
        char a = *text++;
        char b = *prefix++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return 1;
}

static int copy_text(char* destination, uint32_t capacity, const char* source) {
    if (!destination || !capacity || !source) return 0;
    uint32_t i = 0;
    while (source[i] && i + 1 < capacity) {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';
    return source[i] == '\0';
}

static int append_text(char* destination, uint32_t capacity, uint32_t* length,
                       const char* source) {
    for (uint32_t i = 0; source[i]; i++) {
        if (*length + 1 >= capacity) return 0;
        destination[(*length)++] = source[i];
    }
    destination[*length] = '\0';
    return 1;
}

static int append_char(char* destination, uint32_t capacity, uint32_t* length, char value) {
    if (*length + 1 >= capacity) return 0;
    destination[(*length)++] = value;
    destination[*length] = '\0';
    return 1;
}

static int is_space(char value) {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

static void set_status(const char* text) {
    copy_text(status_text, sizeof(status_text), text);
}

static void fill_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                      uint32_t color) {
    if (width <= 0 || height <= 0 || x >= (int32_t)screen_width ||
        y >= (int32_t)screen_height) return;
    if (x < 0) { width += x; x = 0; }
    if (y < 0) { height += y; y = 0; }
    if (width > (int32_t)screen_width - x) width = (int32_t)screen_width - x;
    if (height > (int32_t)screen_height - y) height = (int32_t)screen_height - y;
    if (width <= 0 || height <= 0) return;
    for (int32_t row = y; row < y + height; row++) {
        uint32_t* pixels = framebuffer +
            ((uint32_t)framebuffer_origin_y + (uint32_t)row) * framebuffer_stride +
            (uint32_t)framebuffer_origin_x + (uint32_t)x;
        for (int32_t column = 0; column < width; column++) pixels[column] = color;
    }
}

static void outline_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                         uint32_t color) {
    fill_rect(x, y, width, 1, color);
    fill_rect(x, y + height - 1, width, 1, color);
    fill_rect(x, y, 1, height, color);
    fill_rect(x + width - 1, y, 1, height, color);
}

static uint32_t page_bg_color = 0x161616;
static uint32_t page_text_color = 0xE6E6E6;
static uint32_t block_color_override = 0;
static uint8_t block_align_center = 0;
static int in_style = 0;

static void fill_viewport_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                               uint32_t color);
static void outline_viewport_rect(int32_t x, int32_t y, int32_t width,
                                  int32_t height, uint32_t color);

static void fill_rounded_viewport_rect(int32_t x, int32_t y, int32_t w, int32_t h,
                                     int32_t r, uint32_t color) {
    if (r <= 0) { fill_viewport_rect(x, y, w, h, color); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    fill_viewport_rect(x + r, y, w - 2 * r, h, color);
    fill_viewport_rect(x, y + r, r, h - 2 * r, color);
    fill_viewport_rect(x + w - r, y + r, r, h - 2 * r, color);
    for (int32_t dy = 0; dy < r; dy++) {
        for (int32_t dx = 0; dx < r; dx++) {
            if ((r - 1 - dx) * (r - 1 - dx) + (r - 1 - dy) * (r - 1 - dy) <= r * r) {
                fill_viewport_rect(x + dx, y + dy, 1, 1, color);
                fill_viewport_rect(x + w - 1 - dx, y + dy, 1, 1, color);
                fill_viewport_rect(x + dx, y + h - 1 - dy, 1, 1, color);
                fill_viewport_rect(x + w - 1 - dx, y + h - 1 - dy, 1, 1, color);
            }
        }
    }
}

static void outline_rounded_viewport_rect(int32_t x, int32_t y, int32_t w, int32_t h,
                                        int32_t r, uint32_t color) {
    if (r <= 0) { outline_viewport_rect(x, y, w, h, color); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    fill_viewport_rect(x + r, y, w - 2 * r, 1, color);
    fill_viewport_rect(x + r, y + h - 1, w - 2 * r, 1, color);
    fill_viewport_rect(x, y + r, 1, h - 2 * r, color);
    fill_viewport_rect(x + w - 1, y + r, 1, h - 2 * r, color);
    for (int32_t dy = 0; dy < r; dy++) {
        for (int32_t dx = 0; dx < r; dx++) {
            int32_t d2 = (r - 1 - dx) * (r - 1 - dx) + (r - 1 - dy) * (r - 1 - dy);
            if (d2 <= r * r && d2 >= (r - 1) * (r - 1)) {
                fill_viewport_rect(x + dx, y + dy, 1, 1, color);
                fill_viewport_rect(x + w - 1 - dx, y + dy, 1, 1, color);
                fill_viewport_rect(x + dx, y + h - 1 - dy, 1, 1, color);
                fill_viewport_rect(x + w - 1 - dx, y + h - 1 - dy, 1, 1, color);
            }
        }
    }
}

static int parse_css_color(const char* s, uint32_t* out) {
    while (*s == ' ' || *s == '\t') s++;
    if (s[0] == '#') {
        uint32_t hex = 0;
        int digits = 0;
        for (int i = 1; i <= 6 && s[i]; i++) {
            char c = s[i];
            uint32_t v;
            if (c >= '0' && c <= '9') v = (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') v = (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v = (uint32_t)(c - 'A' + 10);
            else break;
            hex = (hex << 4) | v;
            digits++;
        }
        if (digits == 6) { *out = hex; return 1; }
        if (digits == 3) {
            uint32_t r = (hex >> 8) & 0xF, g = (hex >> 4) & 0xF, b = hex & 0xF;
            *out = (r << 20) | (r << 16) | (g << 12) | (g << 8) | (b << 4) | b;
            return 1;
        }
        return 0;
    }
    if (starts_with_ci(s, "black")) { *out = 0x000000; return 1; }
    if (starts_with_ci(s, "white")) { *out = 0xFFFFFF; return 1; }
    if (starts_with_ci(s, "red")) { *out = 0xE05252; return 1; }
    if (starts_with_ci(s, "green")) { *out = 0x4CAF50; return 1; }
    if (starts_with_ci(s, "blue")) { *out = 0x3B82F6; return 1; }
    if (starts_with_ci(s, "orange")) { *out = 0xDE5833; return 1; }
    if (starts_with_ci(s, "yellow")) { *out = 0xF5C542; return 1; }
    if (starts_with_ci(s, "gray") || starts_with_ci(s, "grey")) { *out = 0x888888; return 1; }
    return 0;
}

static void apply_inline_style(const char* style, uint32_t* fg, uint32_t* bg, uint8_t* center) {
    const char* p = style;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == ';') p++;
        if (!*p) break;
        if (starts_with_ci(p, "color:")) {
            uint32_t c;
            if (fg && parse_css_color(p + 6, &c)) *fg = c;
        } else if (starts_with_ci(p, "background-color:")) {
            uint32_t c;
            if (bg && parse_css_color(p + 17, &c)) *bg = c;
        } else if (starts_with_ci(p, "background:")) {
            uint32_t c;
            if (bg && parse_css_color(p + 11, &c)) *bg = c;
        } else if (starts_with_ci(p, "text-align:")) {
            const char* v = p + 11;
            while (*v == ' ' || *v == '\t') v++;
            if (center && starts_with_ci(v, "center")) *center = 1;
        }
        while (*p && *p != ';') p++;
    }
}

static void fill_viewport_rect(int32_t x, int32_t y, int32_t width, int32_t height,
                               uint32_t color) {
    int32_t left = (int32_t)viewport_left + 1;
    int32_t right = (int32_t)viewport_right - 1;
    int32_t top = (int32_t)viewport_top + 18;
    int32_t bottom = (int32_t)viewport_bottom - 4;
    if (x < left) { width -= left - x; x = left; }
    if (y < top) { height -= top - y; y = top; }
    if (x + width > right) width = right - x;
    if (y + height > bottom) height = bottom - y;
    fill_rect(x, y, width, height, color);
}

static void outline_viewport_rect(int32_t x, int32_t y, int32_t width,
                                  int32_t height, uint32_t color) {
    fill_viewport_rect(x, y, width, 1, color);
    fill_viewport_rect(x, y + height - 1, width, 1, color);
    fill_viewport_rect(x, y, 1, height, color);
    fill_viewport_rect(x + width - 1, y, 1, height, color);
}

static uint8_t glyph_column(char character, uint32_t column) {
    if (character >= 'a' && character <= 'z') return lowercase_font[character - 'a'][column];
    if (character >= 'A' && character <= 'Z') return font[character - 'A'][column];
    if (character >= '0' && character <= '9') return font[26 + character - '0'][column];
    switch (character) {
        case '.': { const uint8_t g[5] = {0,0,0x60,0x60,0}; return g[column]; }
        case ',': { const uint8_t g[5] = {0,0,0x60,0x20,0}; return g[column]; }
        case ':': { const uint8_t g[5] = {0,0x36,0x36,0,0}; return g[column]; }
        case ';': { const uint8_t g[5] = {0,0x36,0x26,0,0}; return g[column]; }
        case '-': { const uint8_t g[5] = {0x08,0x08,0x08,0x08,0x08}; return g[column]; }
        case '_': { const uint8_t g[5] = {0x40,0x40,0x40,0x40,0x40}; return g[column]; }
        case '/': { const uint8_t g[5] = {0x60,0x18,0x06,0x01,0}; return g[column]; }
        case '\\': { const uint8_t g[5] = {0x03,0x0C,0x30,0x40,0}; return g[column]; }
        case '?': { const uint8_t g[5] = {0x02,0x01,0x51,0x09,0x06}; return g[column]; }
        case '!': { const uint8_t g[5] = {0,0,0x5F,0,0}; return g[column]; }
        case '\'': { const uint8_t g[5] = {0,0x07,0x03,0,0}; return g[column]; }
        case '"': { const uint8_t g[5] = {0x07,0x03,0,0x07,0x03}; return g[column]; }
        case '(': { const uint8_t g[5] = {0,0x1C,0x22,0x41,0}; return g[column]; }
        case ')': { const uint8_t g[5] = {0,0x41,0x22,0x1C,0}; return g[column]; }
        case '[': { const uint8_t g[5] = {0,0x7F,0x41,0x41,0}; return g[column]; }
        case ']': { const uint8_t g[5] = {0,0x41,0x41,0x7F,0}; return g[column]; }
        case '=': { const uint8_t g[5] = {0x14,0x14,0x14,0x14,0x14}; return g[column]; }
        case '+': { const uint8_t g[5] = {0x08,0x08,0x3E,0x08,0x08}; return g[column]; }
        case '*': { const uint8_t g[5] = {0x14,0x08,0x3E,0x08,0x14}; return g[column]; }
        case '#': { const uint8_t g[5] = {0x14,0x7F,0x14,0x7F,0x14}; return g[column]; }
        case '%': { const uint8_t g[5] = {0x63,0x13,0x08,0x64,0x63}; return g[column]; }
        case '&': { const uint8_t g[5] = {0x36,0x49,0x55,0x22,0x50}; return g[column]; }
        case '<': { const uint8_t g[5] = {0x08,0x14,0x22,0x41,0}; return g[column]; }
        case '>': { const uint8_t g[5] = {0x41,0x22,0x14,0x08,0}; return g[column]; }
        case '|': { const uint8_t g[5] = {0,0,0x7F,0,0}; return g[column]; }
        default: return 0;
    }
}

static void draw_text(const char* text, int32_t x, int32_t y, uint32_t color,
                      uint32_t scale, uint32_t max_chars) {
    if (!text || !scale) return;
    for (uint32_t i = 0; text[i] && i < max_chars; i++, x += (int32_t)(6 * scale)) {
        for (uint32_t column = 0; column < 5; column++) {
            uint8_t bits = glyph_column(text[i], column);
            for (uint32_t row = 0; row < 7; row++) {
                if (bits & (1U << row)) {
                    fill_rect(x + (int32_t)(column * scale),
                              y + (int32_t)(row * scale),
                              (int32_t)scale, (int32_t)scale, color);
                }
            }
        }
    }
}

static struct cached_image* find_cached_image(const char* url) {
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (image_cache[i].used && string_equal(image_cache[i].url, url)) {
            image_cache[i].last_used = ++image_cache_clock;
            return &image_cache[i];
        }
    }
    return 0;
}

static void move_image_bytes(uint8_t* destination, const uint8_t* source,
                             uint32_t length) {
    if (destination <= source) {
        for (uint32_t i = 0; i < length; i++) destination[i] = source[i];
    } else {
        while (length) {
            length--;
            destination[length] = source[length];
        }
    }
}

static void compact_image_cache(void) {
    uint32_t order[MAX_IMAGES];
    uint32_t count = 0;
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (!image_cache[i].used) continue;
        uint32_t position = count;
        while (position &&
               image_cache[order[position - 1]].offset > image_cache[i].offset) {
            order[position] = order[position - 1];
            position--;
        }
        order[position] = i;
        count++;
    }

    uint32_t packed = 0;
    for (uint32_t i = 0; i < count; i++) {
        struct cached_image* entry = &image_cache[order[i]];
        if (entry->offset != packed) {
            move_image_bytes((uint8_t*)&image_cache_pixels[packed],
                             (const uint8_t*)&image_cache_pixels[entry->offset],
                             entry->pixels * sizeof(uint32_t));
            entry->offset = packed;
        }
        packed += entry->pixels;
    }
}

static uint32_t image_cache_used_pixels(void) {
    uint32_t used = 0;
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (image_cache[i].used) used += image_cache[i].pixels;
    }
    return used;
}

static int image_cache_has_slot(void) {
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (!image_cache[i].used) return 1;
    }
    return 0;
}

static void evict_oldest_image(void) {
    int oldest = -1;
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (image_cache[i].used &&
            (oldest < 0 || image_cache[i].last_used < image_cache[oldest].last_used)) {
            oldest = (int)i;
        }
    }
    if (oldest >= 0) image_cache[oldest].used = 0;
}

static struct cached_image* cache_decoded_image(const char* url, uint32_t width,
                                                uint32_t height,
                                                const stbi_uc* rgba) {
    if (!width || !height || width > IMAGE_MAX_DIMENSION ||
        height > IMAGE_MAX_DIMENSION ||
        width > IMAGE_CACHE_CAPACITY / sizeof(uint32_t) / height) return 0;
    uint32_t pixels = width * height;
    if (pixels > IMAGE_CACHE_CAPACITY / sizeof(uint32_t)) return 0;

    while (!image_cache_has_slot() ||
           image_cache_used_pixels() > IMAGE_CACHE_CAPACITY / sizeof(uint32_t) - pixels) {
        evict_oldest_image();
    }
    compact_image_cache();

    int slot = -1;
    for (uint32_t i = 0; i < MAX_IMAGES; i++) {
        if (!image_cache[i].used) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) return 0;

    struct cached_image* entry = &image_cache[slot];
    entry->offset = image_cache_used_pixels();
    entry->pixels = pixels;
    entry->width = (uint16_t)width;
    entry->height = (uint16_t)height;
    entry->last_used = ++image_cache_clock;
    if (!copy_text(entry->url, sizeof(entry->url), url)) return 0;
    entry->used = 1;

    uint32_t* output = image_cache_pixels + entry->offset;
    for (uint32_t i = 0; i < pixels; i++) {
        uint32_t alpha = rgba[i * 4 + 3];
        uint32_t red = (rgba[i * 4] * alpha + 255U * (255U - alpha) + 127U) / 255U;
        uint32_t green = (rgba[i * 4 + 1] * alpha + 255U * (255U - alpha) + 127U) / 255U;
        uint32_t blue = (rgba[i * 4 + 2] * alpha + 255U * (255U - alpha) + 127U) / 255U;
        output[i] = (red << 16) | (green << 8) | blue;
    }
    return entry;
}

static void set_image_layout(struct browser_image* image) {
    uint32_t available = viewport_right > viewport_left + 40 ?
                         viewport_right - viewport_left - 40 : 1;
    uint32_t width;
    uint32_t height;
    if (!image->natural_width || !image->natural_height) {
        width = image->requested_width ? image->requested_width : 180;
        height = image->requested_height ? image->requested_height : 28;
        if (width > IMAGE_MAX_FALLBACK_WIDTH) width = IMAGE_MAX_FALLBACK_WIDTH;
        if (height > IMAGE_MAX_FALLBACK_HEIGHT) height = IMAGE_MAX_FALLBACK_HEIGHT;
    } else {
        width = image->requested_width ? image->requested_width : image->natural_width;
        height = image->requested_height ? image->requested_height : image->natural_height;
    }
    if (image->natural_width && image->natural_height) {
        if (image->requested_width && !image->requested_height) {
            height = width * image->natural_height / image->natural_width;
        } else if (image->requested_height && !image->requested_width) {
            width = height * image->natural_width / image->natural_height;
        }
    }
    if (!width) width = 1;
    if (!height) height = 1;
    if (width > available) {
        height = height * available / width;
        width = available;
    }
    if (height > 4096) {
        width = width * 4096 / height;
        height = 4096;
    }
    if (!width) width = 1;
    if (!height) height = 1;
    image->width = (uint16_t)width;
    image->height = (uint16_t)height;
}

static void reflow_image_layout(void) {
    for (uint32_t i = 0; i < image_count; i++) set_image_layout(&images[i]);
    document_height = 0;
    for (uint32_t i = 0; i < line_count; i++) {
        struct browser_line* line = &lines[i];
        if (line->kind == 1 && line->image >= 0 &&
            (uint32_t)line->image < image_count) {
            line->height = (uint16_t)(images[line->image].height + 8);
        }
        document_height += line->height;
    }
    uint32_t maximum = document_height > page_view_height() ?
                      document_height - page_view_height() + 24 : 0;
    if (page_scroll > maximum) page_scroll = maximum;
}

static void draw_cached_image(const struct cached_image* image, int32_t x,
                              int32_t y, uint32_t width, uint32_t height) {
    if (!image || !image->used || !width || !height) return;
    int32_t origin_x = x;
    int32_t origin_y = y;
    int32_t clip_left = (int32_t)viewport_left + 1;
    int32_t clip_right = (int32_t)viewport_right - 1;
    int32_t clip_top = (int32_t)viewport_top + 18;
    int32_t clip_bottom = (int32_t)viewport_bottom - 4;
    int32_t right = origin_x + (int32_t)width;
    int32_t bottom = origin_y + (int32_t)height;
    if (x < clip_left) x = clip_left;
    if (y < clip_top) y = clip_top;
    if (right > clip_right) right = clip_right;
    if (bottom > clip_bottom) bottom = clip_bottom;
    if (right <= x || bottom <= y) return;

    const uint32_t* source = image_cache_pixels + image->offset;
    for (int32_t draw_y = y; draw_y < bottom; draw_y++) {
        uint32_t source_y = (uint32_t)(draw_y - origin_y) * image->height / height;
        if (source_y >= image->height) source_y = image->height - 1;
        uint32_t* destination = framebuffer +
            ((uint32_t)framebuffer_origin_y + (uint32_t)draw_y) * framebuffer_stride +
            (uint32_t)framebuffer_origin_x + (uint32_t)x;
        for (int32_t draw_x = x; draw_x < right; draw_x++) {
            uint32_t source_x = (uint32_t)(draw_x - origin_x) * image->width / width;
            if (source_x >= image->width) source_x = image->width - 1;
            destination[draw_x - x] =
                source[source_y * image->width + source_x];
        }
    }
}

static void draw_image_fallback(const struct browser_image* image, int32_t x,
                                int32_t y) {
    uint32_t width = image->width;
    uint32_t height = image->height;
    fill_viewport_rect(x, y, (int32_t)width, (int32_t)height, 0xF5F7FA);
    outline_viewport_rect(x, y, (int32_t)width, (int32_t)height, COLOR_BORDER);
    const char* text = image->alt[0] ? image->alt : "IMAGE UNAVAILABLE";
    uint32_t maximum = width > 12 ? (width - 12) / 6 : 1;
    if (maximum > 58) maximum = 58;
    int32_t text_y = y + (int32_t)(height > 14 ? (height - 7) / 2 : 3);
    if (text_y >= (int32_t)viewport_top + 18 &&
        text_y + 7 <= (int32_t)viewport_bottom - 4) {
        draw_text(text, x + 6, text_y, COLOR_MUTED, 1, maximum);
    }
}

static void draw_button(int32_t x, int32_t y, int32_t width, const char* label,
                        int active) {
    fill_rect(x, y, width, 32, active ? 0x31547A : COLOR_CHROME_LIGHT);
    outline_rect(x, y, width, 32, active ? COLOR_ACCENT : 0x40516A);
    uint32_t text_width = string_length(label) * 6;
    int32_t text_x = x + (width - (int32_t)text_width) / 2;
    draw_text(label, text_x, y + 12, 0xF0F4FA, 1, 16);
}

static uint32_t page_view_height(void) {
    return viewport_bottom > viewport_top ? viewport_bottom - viewport_top : 0;
}

static char form_action[URL_CAPACITY];
static char form_input_name[32];
static char form_input_value[256];
static char form_hidden_params[256];
static int form_method_post;
static int form_present;
static int form_focused;
static int duckai_mode;
static uint8_t duckai_stage; /* 0=idle, 1=get_vqd, 2=post_chat */
static char duckai_vqd[128];
static char duckai_last_prompt[256];
static char duckai_reply[1024];
static void render_duckai_page(const char* user_msg, const char* ai_msg);
static void duckai_send_chat_request(void);
static void parse_duckai_sse(uint32_t body_offset, uint32_t total_len);
static char pending_post_body[512];
static int has_pending_post;
static int append_url_encoded(char* dst, uint32_t cap, uint32_t* len, const char* src);

static void draw_browser(void) {
    if (!framebuffer || !screen_width || !screen_height) return;
    if (screen_width < 240 || screen_height < 120) {
        fill_rect(0, 0, (int32_t)screen_width, (int32_t)screen_height, COLOR_PAGE);
        draw_text("WINDOW TOO SMALL", 12, 16, COLOR_MUTED, 1, 32);
        return;
    }
    fill_rect(0, 0, (int32_t)screen_width, (int32_t)screen_height, COLOR_PAGE);
    fill_rect(0, 0, (int32_t)screen_width, 54, COLOR_CHROME);

    draw_button(10, 11, 32, "<", 0);
    draw_button(46, 11, 32, ">", 0);
    draw_button(82, 11, 52, "RELOAD", 0);

    int32_t address_x = 142;
    int32_t go_width = 48;
    int32_t go_x = (int32_t)screen_width - (go_width + 12);
    int32_t address_width = go_x - address_x - 8;
    fill_rect(address_x, 11, address_width, 32,
              address_focused && address_select_all ? 0xDCEBFA : 0xF8FAFC);
    outline_rect(address_x, 11, address_width, 32,
                 address_focused ? COLOR_ACCENT : 0x51637C);

    uint32_t text_capacity = address_width > 20 ? (uint32_t)(address_width - 20) / 6 : 1;
    uint32_t url_length = string_length(address_bar);
    uint32_t first = url_length > text_capacity ? url_length - text_capacity : 0;
    draw_text(address_bar + first, address_x + 9, 23,
              address_focused && address_select_all ? 0x164E85 :
              (address_focused ? 0x152338 : 0x38485D), 1, text_capacity);
    if (address_focused && (might_get_ticks() / 15) % 2 == 0) {
        int32_t caret_x = address_x + 9 +
                          (int32_t)((url_length - first) * 6);
        if (caret_x < address_x + address_width - 4) {
            fill_rect(caret_x, 21, 1, 13, COLOR_ACCENT);
        }
    }
    draw_button(go_x, 11, go_width, "GO", 1);

    fill_rect(0, 54, (int32_t)screen_width, 1, COLOR_BORDER);
    fill_rect((int32_t)viewport_left, (int32_t)viewport_top,
              (int32_t)(viewport_right - viewport_left),
              (int32_t)(viewport_bottom - viewport_top), page_bg_color);
    outline_rect((int32_t)viewport_left, (int32_t)viewport_top,
                 (int32_t)(viewport_right - viewport_left),
                 (int32_t)(viewport_bottom - viewport_top), COLOR_BORDER);
    draw_text(page_title, (int32_t)viewport_left + 8,
              (int32_t)viewport_top + 5, COLOR_MUTED, 1, 64);

    if (line_count == 0) {
        draw_text("MIGHT BROWSER", (int32_t)viewport_left + 24,
                  (int32_t)viewport_top + 30, COLOR_ACCENT, 2, 30);
        draw_text("ENTER AN HTTP ADDRESS ABOVE TO BEGIN",
                  (int32_t)viewport_left + 24,
                  (int32_t)viewport_top + 70, COLOR_MUTED, 1, 64);
    }

    uint32_t y = viewport_top + 18;
    uint32_t content_x = viewport_left + 20;
    for (uint32_t i = 0; i < line_count; i++) {
        struct browser_line* line = &lines[i];
        int32_t draw_y = (int32_t)y - (int32_t)page_scroll;
        int32_t line_bottom = draw_y + line->height;
        if (line_bottom > (int32_t)viewport_top + 8 &&
            draw_y < (int32_t)viewport_bottom - 4) {
            if (line->kind == 1 && line->image >= 0 &&
                (uint32_t)line->image < image_count) {
                struct browser_image* image = &images[line->image];
                int32_t image_y = draw_y + 4;
                struct cached_image* cached = image->failed ?
                                              0 : find_cached_image(image->url);
                if (cached) {
                    draw_cached_image(cached, (int32_t)content_x, image_y,
                                      image->width, image->height);
                } else {
                    draw_image_fallback(image, (int32_t)content_x, image_y);
                }
            } else if (line->is_form_input) {
                int32_t ix = (int32_t)content_x;
                fill_rounded_viewport_rect(ix, draw_y + 2, 260, 20, 6, 0x222222);
                outline_rounded_viewport_rect(ix, draw_y + 2, 260, 20, 6,
                                              form_focused ? 0x3B82F6 : 0x444444);
                char disp[64];
                copy_text(disp, sizeof(disp), form_input_value[0] ? form_input_value : "Search...");
                draw_text(disp, ix + 8, draw_y + 8,
                          form_input_value[0] ? 0xFFFFFF : 0x888888, 1, 38);
            } else if (line->is_form_submit) {
                int32_t bx = (int32_t)content_x;
                fill_rounded_viewport_rect(bx, draw_y + 2, 88, 20, 6, 0x3B82F6);
                draw_text("Search", bx + 26, draw_y + 8, 0xFFFFFF, 1, 16);
            } else if (line->kind == 0) {
                    int32_t tx = (int32_t)content_x;
                    if (line->align_center && viewport_right > viewport_left + 40) {
                        uint32_t tw = (uint32_t)line->length * 6 * line->scale;
                        uint32_t avail = viewport_right - viewport_left - 40;
                        if (tw < avail) tx += (int32_t)((avail - tw) / 2);
                    }
                    draw_text(line->text, tx, draw_y, line->color,
                              line->scale, LINE_CAPACITY - 1);
                    if (line->link >= 0 && (uint32_t)line->link < link_count) {
                        uint32_t text_width = (uint32_t)line->length * 6 * line->scale;
                        fill_rect(tx,
                                  draw_y + (int32_t)(7 * line->scale),
                                  (int32_t)text_width, 1, line->color);
                    }
            }
        }
        y += line->height;
    }

    uint32_t status_y = screen_height - 25;
    fill_rect(0, (int32_t)status_y, (int32_t)screen_width, 25, COLOR_CHROME);
    draw_text(status_text, 12, (int32_t)status_y + 9, 0xD6DFEA, 1, 80);
    draw_text("HTTP / IPV4", (int32_t)screen_width - 96,
              (int32_t)status_y + 9, 0x91A4BD, 1, 16);
}

static void clear_document(void) {
    page_bg_color = 0x161616;
    page_text_color = 0xE6E6E6;
    block_color_override = 0;
    block_align_center = 0;
    in_style = 0;
    form_action[0] = '\0';
    form_input_name[0] = '\0';
    form_input_value[0] = '\0';
    form_hidden_params[0] = '\0';
    form_method_post = 0;
    form_present = 0;
    form_focused = 0;
    line_count = 0;
    document_height = 0;
    page_scroll = 0;
    link_count = 0;
    image_count = 0;
    line_length = 0;
    line_buffer[0] = '\0';
    line_scale = 1;
    line_color = COLOR_TEXT;
    line_link = -1;
    pending_space = 0;
    page_truncated = 0;
    image_load_failed = 0;
    copy_text(page_title, sizeof(page_title), "WEB PAGE");
}

static void commit_line(int force_empty) {
    if (!line_length && !force_empty) return;
    if (line_count >= MAX_LINES) {
        page_truncated = 1;
        line_length = 0;
        line_buffer[0] = '\0';
        return;
    }
    struct browser_line* line = &lines[line_count++];
    for (uint32_t i = 0; i < line_length; i++) line->text[i] = line_buffer[i];
    line->text[line_length] = '\0';
    line->length = (uint8_t)line_length;
    line->color = block_color_override ? block_color_override :
                  (line_color == COLOR_TEXT ? page_text_color : line_color);
    line->align_center = block_align_center;
    line->scale = (uint8_t)line_scale;
    line->link = (int16_t)line_link;
    line->height = (uint16_t)(line_scale * 10 + 3);
    line->kind = 0;
    line->image = -1;
    document_height += line->height;
    line_length = 0;
    line_buffer[0] = '\0';
    pending_space = 0;
}

static void blank_line(void) {
    commit_line(0);
    if (line_count && lines[line_count - 1].length) commit_line(1);
}

static void append_page_character(char value) {
    if (value == '\r' || value == '\n' || value == '\t' || value == ' ') {
        pending_space = 1;
        return;
    }
    if ((unsigned char)value < 32 || (unsigned char)value > 126) value = '?';
    uint32_t maximum = (viewport_right - viewport_left - 48) / (6 * line_scale);
    if (!maximum) maximum = 1;
    if (pending_space && line_length) {
        if (line_length >= maximum || line_length >= LINE_CAPACITY - 1) commit_line(0);
        else line_buffer[line_length++] = ' ';
    }
    pending_space = 0;
    if (line_length >= maximum || line_length >= LINE_CAPACITY - 1) commit_line(0);
    line_buffer[line_length++] = value;
    line_buffer[line_length] = '\0';
}

static int hex_digit(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

static char decode_entity(const char* entity, uint32_t* consumed) {
    static const char* names[] = {"amp;", "lt;", "gt;", "quot;", "apos;", "nbsp;"};
    static const char values[] = {'&', '<', '>', '"', '\'', ' '};
    for (uint32_t i = 0; i < sizeof(values); i++) {
        uint32_t j = 0;
        while (names[i][j] && entity[j] == names[i][j]) j++;
        if (!names[i][j]) {
            *consumed = j;
            return values[i];
        }
    }
    if (entity[0] == '#') {
        uint32_t i = 1;
        uint32_t base = 10;
        if (entity[i] == 'x' || entity[i] == 'X') { base = 16; i++; }
        uint32_t value = 0;
        uint32_t digits = 0;
        while (entity[i] && entity[i] != ';') {
            int digit = base == 16 ? hex_digit(entity[i]) :
                        (entity[i] >= '0' && entity[i] <= '9' ? entity[i] - '0' : -1);
            if (digit < 0 || (base == 10 && digit > 9)) break;
            value = value * base + (uint32_t)digit;
            digits++;
            i++;
        }
        if (digits && entity[i] == ';' && value >= 32 && value <= 126) {
            *consumed = i + 1;
            return (char)value;
        }
    }
    *consumed = 0;
    return '&';
}

static int parse_url(const char* input, char normalized[URL_CAPACITY],
                     char host[HOST_CAPACITY], char path[PATH_CAPACITY],
                     uint16_t* port, int* is_https) {
    char expanded[URL_CAPACITY];
    uint32_t expanded_length = 0;
    uint32_t scheme_length;
    int secure;
    if (!input || !input[0]) return -1;
    if (starts_with_ci(input, "https://")) {
        secure = 1;
        scheme_length = 8;
        if (!copy_text(expanded, sizeof(expanded), input)) return -1;
    } else if (starts_with_ci(input, "http://")) {
        secure = 0;
        scheme_length = 7;
        if (!copy_text(expanded, sizeof(expanded), input)) return -1;
    } else {
        secure = 1;
        scheme_length = 8;
        if (!append_text(expanded, sizeof(expanded), &expanded_length, "https://") ||
            !append_text(expanded, sizeof(expanded), &expanded_length, input)) return -1;
    }

    uint32_t index = scheme_length;
    uint32_t host_length = 0;
    uint32_t default_port = secure ? 443 : 80;
    uint32_t port_value = default_port;
    uint32_t port_digits = 0;
    while (expanded[index] && expanded[index] != '/' &&
           expanded[index] != '?' && expanded[index] != '#') {
        char value = expanded[index++];
        if (value == ':') {
            if (!host_length || !expanded[index]) return -1;
            port_value = 0;
            while (expanded[index] >= '0' && expanded[index] <= '9') {
                port_value = port_value * 10 + (uint32_t)(expanded[index++] - '0');
                if (port_value > 65535) return -1;
                port_digits++;
            }
            if (!port_digits || (expanded[index] && expanded[index] != '/' &&
                expanded[index] != '?' && expanded[index] != '#')) return -1;
            break;
        }
        if (!((value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
              (value >= '0' && value <= '9') || value == '.' || value == '-')) {
            return -1;
        }
        if (host_length + 1 >= HOST_CAPACITY) return -1;
        host[host_length++] = value;
    }
    host[host_length] = '\0';
    if (!host_length || !port_value) return -1;

    uint32_t path_length = 0;
    if (expanded[index] == '/' || expanded[index] == '?') {
        if (expanded[index] == '?') path[path_length++] = '/';
        while (expanded[index] && expanded[index] != '#') {
            char value = expanded[index++];
            if (value == '\r' || value == '\n') return -1;
            if (value == ' ') {
                if (!append_text(path, PATH_CAPACITY, &path_length, "%20")) return -1;
            } else if (!append_char(path, PATH_CAPACITY, &path_length, value)) {
                return -1;
            }
        }
    } else {
        path[path_length++] = '/';
    }
    path[path_length] = '\0';
    *port = (uint16_t)port_value;
    if (is_https) *is_https = secure;

    uint32_t normalized_length = 0;
    if (!append_text(normalized, URL_CAPACITY, &normalized_length,
                     secure ? "https://" : "http://") ||
        !append_text(normalized, URL_CAPACITY, &normalized_length, host)) return -1;
    if (port_value != default_port) {
        if (!append_char(normalized, URL_CAPACITY, &normalized_length, ':')) return -1;
        char port_text[6];
        uint32_t digits = 0;
        do {
            port_text[digits++] = (char)('0' + port_value % 10);
            port_value /= 10;
        } while (port_value && digits < sizeof(port_text));
        while (digits) {
            if (!append_char(normalized, URL_CAPACITY, &normalized_length,
                             port_text[--digits])) return -1;
        }
    }
    if (!append_text(normalized, URL_CAPACITY, &normalized_length, path)) return -1;
    return 0;
}

static int resolve_link(const char* href, const char* base, char output[URL_CAPACITY]) {
    if (!href || !href[0] || href[0] == '#' || starts_with_ci(href, "javascript:") ||
        starts_with_ci(href, "mailto:") || starts_with_ci(href, "data:")) return 0;
    if (starts_with_ci(href, "http://") || starts_with_ci(href, "https://")) {
        char host[HOST_CAPACITY], path[PATH_CAPACITY];
        uint16_t port;
        int is_https;
        return parse_url(href, output, host, path, &port, &is_https) == 0;
    }
    if (href[0] == '/' && href[1] == '/') {
        uint32_t length = 0;
        if (!append_text(output, URL_CAPACITY, &length,
                         starts_with_ci(base, "https://") ? "https:" : "http:") ||
            !append_text(output, URL_CAPACITY, &length, href)) return 0;
        char host[HOST_CAPACITY], path[PATH_CAPACITY];
        uint16_t port;
        int is_https;
        char normalized[URL_CAPACITY];
        return parse_url(output, normalized, host, path, &port, &is_https) == 0 &&
               copy_text(output, URL_CAPACITY, normalized);
    }

    char base_normalized[URL_CAPACITY], host[HOST_CAPACITY], path[PATH_CAPACITY];
    uint16_t port;
    int is_https;
    if (parse_url(base, base_normalized, host, path, &port, &is_https) != 0) return 0;

    char origin[URL_CAPACITY];
    uint32_t authority_end = is_https ? 8 : 7;
    while (base_normalized[authority_end] && base_normalized[authority_end] != '/') {
        authority_end++;
    }
    uint32_t origin_length = authority_end;
    for (uint32_t i = 0; i < origin_length; i++) origin[i] = base_normalized[i];
    origin[origin_length] = '\0';

    uint32_t length = 0;
    if (!append_text(output, URL_CAPACITY, &length, origin)) return 0;
    if (href[0] == '/') {
        if (!append_text(output, URL_CAPACITY, &length, href)) return 0;
    } else if (href[0] == '?') {
        uint32_t path_length = 0;
        while (path[path_length] && path[path_length] != '?') {
            if (!append_char(output, URL_CAPACITY, &length, path[path_length++])) return 0;
        }
        if (!append_text(output, URL_CAPACITY, &length, href)) return 0;
    } else {
        uint32_t directory_end = string_length(path);
        while (directory_end && path[directory_end - 1] != '/') directory_end--;
        for (uint32_t i = 0; i < directory_end; i++) {
            if (!append_char(output, URL_CAPACITY, &length, path[i])) return 0;
        }
        if (!append_text(output, URL_CAPACITY, &length, href)) return 0;
    }
    char final_url[URL_CAPACITY];
    return parse_url(output, final_url, host, path, &port, &is_https) == 0 &&
           copy_text(output, URL_CAPACITY, final_url);
}

static void parser_add_text(char value, int title_mode, uint32_t* title_length) {
    if (title_mode) {
        if (is_space(value)) {
            if (*title_length && *title_length + 1 < sizeof(page_title) &&
                page_title[*title_length - 1] != ' ') {
                page_title[(*title_length)++] = ' ';
                page_title[*title_length] = '\0';
            }
        } else if ((unsigned char)value >= 32 && (unsigned char)value <= 126 &&
                   *title_length + 1 < sizeof(page_title)) {
            page_title[(*title_length)++] = value;
            page_title[*title_length] = '\0';
        }
    } else {
        append_page_character(value);
    }
}

static int get_attribute(const char* attributes, const char* wanted,
                         char* output, uint32_t capacity) {
    const char* cursor = attributes;
    while (*cursor) {
        while (is_space(*cursor) || *cursor == '/') cursor++;
        if (!*cursor) break;

        char key[24];
        uint32_t key_length = 0;
        while (*cursor && !is_space(*cursor) && *cursor != '=' &&
               key_length + 1 < sizeof(key)) {
            char value = *cursor++;
            if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
            key[key_length++] = value;
        }
        key[key_length] = '\0';
        while (is_space(*cursor)) cursor++;
        if (*cursor != '=') {
            while (*cursor && !is_space(*cursor)) cursor++;
            continue;
        }
        cursor++;
        while (is_space(*cursor)) cursor++;
        char quote = (*cursor == '"' || *cursor == '\'') ? *cursor++ : 0;
        int match = string_equal_ci(key, wanted);
        uint32_t output_length = 0;
        while (*cursor && (quote ? *cursor != quote : !is_space(*cursor))) {
            char value = *cursor++;
            if (match && value == '&') {
                uint32_t consumed = 0;
                char decoded = decode_entity(cursor, &consumed);
                if (consumed) {
                    value = decoded;
                    cursor += consumed;
                }
            }
            if (match && output_length + 1 < capacity) output[output_length++] = value;
        }
        if (quote && *cursor == quote) cursor++;
        if (match) {
            if (!capacity) return 0;
            output[output_length] = '\0';
            return 1;
        }
    }
    if (capacity) output[0] = '\0';
    return 0;
}

static uint16_t get_dimension_attribute(const char* attributes, const char* name) {
    char value[16];
    if (!get_attribute(attributes, name, value, sizeof(value))) return 0;
    uint32_t dimension = 0;
    uint32_t digits = 0;
    while (value[digits] >= '0' && value[digits] <= '9') {
        dimension = dimension * 10 + (uint32_t)(value[digits] - '0');
        if (dimension > 65535) return 65535;
        digits++;
    }
    return digits && dimension ? (uint16_t)dimension : 0;
}

static void append_image_element(const char* attributes) {
    commit_line(0);
    if (image_count >= MAX_IMAGES || line_count >= MAX_LINES) {
        page_truncated = 1;
        return;
    }

    uint32_t image_index = image_count++;
    struct browser_image* image = &images[image_index];
    image->url[0] = '\0';
    image->alt[0] = '\0';
    image->requested_width = get_dimension_attribute(attributes, "width");
    image->requested_height = get_dimension_attribute(attributes, "height");
    image->width = 180;
    image->height = 28;
    image->natural_width = 0;
    image->natural_height = 0;
    image->failed = 0;

    char source[URL_CAPACITY];
    if (get_attribute(attributes, "src", source, sizeof(source)) && source[0]) {
        resolve_link(source, current_url, image->url);
    }
    get_attribute(attributes, "alt", image->alt, sizeof(image->alt));

    struct browser_line* line = &lines[line_count++];
    line->text[0] = '\0';
    line->length = 0;
    line->color = COLOR_MUTED;
    line->scale = 1;
    line->link = -1;
    line->height = 36;
    line->kind = 1;
    line->image = (int16_t)image_index;
    document_height += line->height;
}

static void handle_tag(char* tag, int* skip_mode, int* title_mode) {
    char* cursor = tag;
    while (is_space(*cursor)) cursor++;
    int closing = 0;
    if (*cursor == '/') { closing = 1; cursor++; }
    while (is_space(*cursor)) cursor++;

    char name[16];
    uint32_t name_length = 0;
    while (((*cursor >= 'a' && *cursor <= 'z') ||
            (*cursor >= 'A' && *cursor <= 'Z') ||
            (*cursor >= '0' && *cursor <= '9')) &&
           name_length + 1 < sizeof(name)) {
        char value = *cursor++;
        if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
        name[name_length++] = value;
    }
    name[name_length] = '\0';
    if (!name_length) return;

    if (*skip_mode) {
        if (closing && ((*skip_mode == 1 && string_equal_ci(name, "script")) ||
                        (*skip_mode == 2 && string_equal_ci(name, "style")) ||
                        (*skip_mode == 3 && string_equal_ci(name, "svg")) ||
                        (*skip_mode == 4 && string_equal_ci(name, "nav")) ||
                        (*skip_mode == 5 && string_equal_ci(name, "footer")) ||
                        (*skip_mode == 6 && string_equal_ci(name, "noscript")))) {
            *skip_mode = 0;
        }
        return;
    }
    if (!closing && string_equal_ci(name, "script")) { *skip_mode = 1; return; }
    if (!closing && string_equal_ci(name, "style")) { *skip_mode = 2; return; }
    if (!closing && string_equal_ci(name, "svg")) { *skip_mode = 3; return; }
    if (!closing && string_equal_ci(name, "nav")) { *skip_mode = 4; return; }
    if (!closing && string_equal_ci(name, "footer")) { *skip_mode = 5; return; }
    if (!closing && string_equal_ci(name, "noscript")) { *skip_mode = 6; return; }
    if (string_equal_ci(name, "title")) {
        *title_mode = !closing;
        if (!closing) page_title[0] = '\0';
        else if (!page_title[0]) copy_text(page_title, sizeof(page_title), "WEB PAGE");
        return;
    }
    if (*title_mode) return;

    if (string_equal_ci(name, "h1") || string_equal_ci(name, "h2") ||
        string_equal_ci(name, "h3")) {
        if (closing) {
            commit_line(0);
            line_scale = 1;
            line_color = COLOR_TEXT;
            line_link = -1;
            blank_line();
        } else {
            blank_line();
            line_scale = string_equal_ci(name, "h1") ? 2 : 1;
            line_color = string_equal_ci(name, "h1") ? 0x164E85 : 0x27618F;
            line_link = -1;
        }
        return;
    }
    if (string_equal_ci(name, "p") || string_equal_ci(name, "div") ||
        string_equal_ci(name, "section") || string_equal_ci(name, "article") ||
        string_equal_ci(name, "ul") || string_equal_ci(name, "ol")) {
        if (closing) blank_line();
        else if (line_length) blank_line();
        return;
    }
    if (string_equal_ci(name, "br") || string_equal_ci(name, "hr")) {
        blank_line();
        return;
    }
    if (string_equal_ci(name, "li")) {
        if (closing) {
            commit_line(0);
            blank_line();
        } else {
            if (line_length) blank_line();
            line_color = COLOR_TEXT;
            line_link = -1;
            append_page_character('*');
            append_page_character(' ');
        }
        return;
    }
    if (string_equal_ci(name, "a")) {
        if (closing) {
            commit_line(0);
            line_link = -1;
            line_color = COLOR_TEXT;
            return;
        }
        commit_line(0);
        char* attribute = cursor;
        char href[URL_CAPACITY];
        char download_name[URL_CAPACITY];
        href[0] = '\0';
        download_name[0] = '\0';
        int download = 0;
        while (*attribute) {
            while (is_space(*attribute) || *attribute == '/') attribute++;
            if (!*attribute) break;
            char key[16];
            uint32_t key_length = 0;
            while (*attribute && !is_space(*attribute) && *attribute != '=' &&
                   key_length + 1 < sizeof(key)) {
                char value = *attribute++;
                if (value >= 'A' && value <= 'Z') value += 'a' - 'A';
                key[key_length++] = value;
            }
            key[key_length] = '\0';
            while (is_space(*attribute)) attribute++;
            if (*attribute != '=') {
                if (string_equal_ci(key, "download")) download = 1;
                while (*attribute && !is_space(*attribute)) attribute++;
                continue;
            }
            attribute++;
            while (is_space(*attribute)) attribute++;
            char quote = (*attribute == '"' || *attribute == '\'') ? *attribute++ : 0;
            char value[URL_CAPACITY];
            uint32_t value_length = 0;
            while (*attribute && (quote ? *attribute != quote : !is_space(*attribute)) &&
                   value_length + 1 < sizeof(value)) {
                value[value_length++] = *attribute++;
            }
            value[value_length] = '\0';
            if (quote && *attribute == quote) attribute++;
            if (string_equal_ci(key, "href")) copy_text(href, sizeof(href), value);
            else if (string_equal_ci(key, "download")) {
                download = 1;
                copy_text(download_name, sizeof(download_name), value);
            }
        }
        if (href[0] && link_count < MAX_LINKS) {
            char resolved[URL_CAPACITY];
            if (resolve_link(href, current_url, resolved)) {
                struct browser_link* link = &links[link_count];
                copy_text(link->url, sizeof(link->url), resolved);
                copy_text(link->download_name, sizeof(link->download_name), download_name);
                link->download = download ? 1 : 0;
                line_link = (int32_t)link_count++;
                line_color = COLOR_LINK;
            }
        }
        return;
    }
    if (!closing && string_equal_ci(name, "body")) {
        char st[128];
        if (get_attribute(tag, "style", st, sizeof(st))) {
            apply_inline_style(st, &page_text_color, &page_bg_color, 0);
        }
        return;
    }
    if (!closing && (string_equal_ci(name, "div") || string_equal_ci(name, "p") ||
                     string_equal_ci(name, "h1") || string_equal_ci(name, "h2") ||
                     string_equal_ci(name, "h3") || string_equal_ci(name, "span"))) {
        char st[128];
        if (get_attribute(tag, "style", st, sizeof(st))) {
            apply_inline_style(st, &block_color_override, 0, &block_align_center);
        }
    }
    if (closing && (string_equal_ci(name, "div") || string_equal_ci(name, "p") ||
                    string_equal_ci(name, "h1") || string_equal_ci(name, "h2") ||
                    string_equal_ci(name, "h3") || string_equal_ci(name, "span"))) {
        block_color_override = 0;
        block_align_center = 0;
    }
    if (!closing && string_equal_ci(name, "button") && form_present) {
        commit_line(0);
        if (line_count < MAX_LINES) {
            struct browser_line* bl = &lines[line_count++];
            browser_image_memset(bl, 0, sizeof(*bl));
            bl->is_form_submit = 1;
            bl->scale = 1;
            bl->height = 24;
            bl->link = -1;
            bl->image = -1;
        }
        return;
    }
    if (!closing && string_equal_ci(name, "form")) {
        char action[URL_CAPACITY];
        char method[16];
        if (!get_attribute(tag, "action", action, sizeof(action))) {
            copy_text(action, sizeof(action), current_url);
        }
        if (resolve_link(action, current_url, form_action)) {
            form_present = 1;
            form_method_post = (get_attribute(tag, "method", method, sizeof(method)) &&
                                string_equal_ci(method, "post")) ? 1 : 0;
            form_hidden_params[0] = '\0';
        }
        return;
    }
    if (!closing && string_equal_ci(name, "input") && form_present) {
        char type[32], iname[32], ival[128];
        int has_type = get_attribute(tag, "type", type, sizeof(type));
        if (has_type && string_equal_ci(type, "hidden") &&
            get_attribute(tag, "name", iname, sizeof(iname))) {
            if (!get_attribute(tag, "value", ival, sizeof(ival))) ival[0] = '\0';
            uint32_t hlen = string_length(form_hidden_params);
            if (hlen > 0) append_char(form_hidden_params, sizeof(form_hidden_params), &hlen, '&');
            append_text(form_hidden_params, sizeof(form_hidden_params), &hlen, iname);
            append_char(form_hidden_params, sizeof(form_hidden_params), &hlen, '=');
            append_url_encoded(form_hidden_params, sizeof(form_hidden_params), &hlen, ival);
            return;
        }
        if (has_type && string_equal_ci(type, "submit")) {
            commit_line(0);
            if (line_count < MAX_LINES) {
                struct browser_line* bl = &lines[line_count++];
                browser_image_memset(bl, 0, sizeof(*bl));
                bl->is_form_submit = 1;
                bl->scale = 1;
                bl->height = 24;
                bl->link = -1;
                bl->image = -1;
            }
            return;
        }
        if ((!has_type || string_equal_ci(type, "text") || string_equal_ci(type, "search")) &&
            get_attribute(tag, "name", iname, sizeof(iname)) &&
            !form_input_name[0]) {
            copy_text(form_input_name, sizeof(form_input_name), iname);
            commit_line(0);
            if (line_count < MAX_LINES) {
                struct browser_line* fl = &lines[line_count++];
                browser_image_memset(fl, 0, sizeof(*fl));
                fl->is_form_input = 1;
                fl->scale = 1;
                fl->height = 22;
                fl->color = COLOR_TEXT;
                fl->link = -1;
                fl->image = -1;
            }
        }
        return;
    }
    if (!closing && string_equal_ci(name, "img")) {
        append_image_element(cursor);
    }
}

static void render_plain_text(uint32_t body_length) {
    clear_document();
    for (uint32_t i = 0; i < body_length; i++) {
        if (response[i] == '\n') {
            commit_line(0);
            blank_line();
        } else {
            append_page_character(response[i]);
        }
    }
    commit_line(0);
}

static void render_html(uint32_t body_length) {
    clear_document();
    int skip_mode = 0;
    int title_mode = 0;
    uint32_t title_length = 0;
    uint32_t index = 0;
    while (index < body_length && response[index]) {
        if (response[index] == '<' && index + 3 < body_length &&
            response[index + 1] == '!' && response[index + 2] == '-' &&
            response[index + 3] == '-') {
            uint32_t end = index + 4;
            while (end + 2 < body_length &&
                   !(response[end] == '-' && response[end + 1] == '-' &&
                     response[end + 2] == '>')) end++;
            index = end + 2 < body_length ? end + 3 : body_length;
            continue;
        }
        if (response[index] == '<') {
            uint32_t end = index + 1;
            while (end < body_length && response[end] && response[end] != '>') end++;
            if (end >= body_length || response[end] != '>') {
                if (!skip_mode) parser_add_text('<', title_mode, &title_length);
                index++;
                continue;
            }
            char saved = response[end];
            response[end] = '\0';
            handle_tag(&response[index + 1], &skip_mode, &title_mode);
            response[end] = saved;
            index = end + 1;
            continue;
        }
        if (skip_mode) { index++; continue; }
        char value = response[index++];
        if (value == '&') {
            uint32_t consumed = 0;
            char decoded = decode_entity(&response[index], &consumed);
            if (consumed) index += consumed;
            value = decoded;
        }
        parser_add_text(value, title_mode, &title_length);
    }
    commit_line(0);
    if (page_truncated) {
        line_color = COLOR_MUTED;
        line_link = -1;
        copy_text(line_buffer, sizeof(line_buffer), "[PAGE TEXT TRUNCATED]");
        line_length = string_length(line_buffer);
        commit_line(0);
    }
    if (!page_title[0]) copy_text(page_title, sizeof(page_title), "WEB PAGE");
}

static int decode_chunked(uint32_t source, uint32_t length, uint32_t* decoded_length) {
    uint32_t read = source;
    uint32_t write = 0;
    while (read < length) {
        uint32_t chunk_size = 0;
        uint32_t digits = 0;
        while (read < length && response[read] != '\r' && response[read] != '\n') {
            if (response[read] == ';') {
                while (read < length && response[read] != '\r' &&
                       response[read] != '\n') read++;
                break;
            }
            int digit = hex_digit(response[read++]);
            if (digit < 0 || chunk_size > (RESPONSE_CAPACITY - (uint32_t)digit) / 16) {
                return 0;
            }
            chunk_size = chunk_size * 16 + (uint32_t)digit;
            digits++;
        }
        while (read < length && (response[read] == '\r' || response[read] == '\n')) read++;
        if (!digits) return 0;
        if (!chunk_size) {
            *decoded_length = write;
            return 1;
        }
        if (chunk_size > length - read || chunk_size > RESPONSE_CAPACITY - write) return 0;
        for (uint32_t i = 0; i < chunk_size; i++) response[write++] = response[read++];
        if (read < length && response[read] == '\r') read++;
        if (read < length && response[read] == '\n') read++;
    }
    *decoded_length = write;
    return 1;
}

static void parse_content_disposition(const char* value, int* is_download,
                                      char filename[URL_CAPACITY]) {
    if (starts_with_ci(value, "attachment")) *is_download = 1;
    while (*value) {
        while (*value == ' ' || *value == '\t' || *value == ';') value++;
        char key[16];
        uint32_t key_length = 0;
        while (*value && *value != '=' && *value != ';' &&
               key_length + 1 < sizeof(key)) {
            char character = *value++;
            if (character >= 'A' && character <= 'Z') character += 'a' - 'A';
            key[key_length++] = character;
        }
        key[key_length] = '\0';
        while (*value == ' ' || *value == '\t') value++;
        if (*value != '=') {
            while (*value && *value != ';') value++;
            continue;
        }
        value++;
        while (*value == ' ' || *value == '\t') value++;
        char quote = (*value == '"' || *value == '\'') ? *value++ : 0;
        char parameter[URL_CAPACITY];
        uint32_t parameter_length = 0;
        while (*value && (quote ? *value != quote : *value != ';') &&
               parameter_length + 1 < sizeof(parameter)) {
            parameter[parameter_length++] = *value++;
        }
        parameter[parameter_length] = '\0';
        if (quote && *value == quote) value++;
        if (string_equal_ci(key, "filename") && parameter[0]) {
            copy_text(filename, URL_CAPACITY, parameter);
        }
        while (*value && *value != ';') value++;
    }
}

static int parse_response_headers(uint32_t length, uint32_t* body_offset,
                                  uint32_t* status_code, int* chunked,
                                  char location[URL_CAPACITY],
                                  int* is_html, int* is_download,
                                  char filename[URL_CAPACITY]) {
    uint32_t header_end = 0;
    for (uint32_t i = 0; i + 3 < length; i++) {
        if (response[i] == '\r' && response[i + 1] == '\n' &&
            response[i + 2] == '\r' && response[i + 3] == '\n') {
            header_end = i + 4;
            break;
        }
    }
    if (!header_end) return 0;
    uint32_t first_space = 0;
    while (first_space < header_end && response[first_space] != ' ') first_space++;
    if (first_space + 3 >= header_end) return 0;
    *status_code = 0;
    for (uint32_t i = 1; i <= 3; i++) {
        if (response[first_space + i] < '0' || response[first_space + i] > '9') return 0;
        *status_code = *status_code * 10 + (uint32_t)(response[first_space + i] - '0');
    }
    *chunked = 0;
    *is_html = 1;
    *is_download = 0;
    response_content_encoding = 0;
    location[0] = '\0';
    filename[0] = '\0';
    uint32_t line = first_space;
    while (line + 2 < header_end) {
        while (line + 1 < header_end &&
               !(response[line] == '\r' && response[line + 1] == '\n')) line++;
        line += 2;
        if (line + 2 >= header_end || response[line] == '\r') break;
        uint32_t end = line;
        while (end + 1 < header_end &&
               !(response[end] == '\r' && response[end + 1] == '\n')) end++;
        uint32_t colon = line;
        while (colon < end && response[colon] != ':') colon++;
        if (colon < end) {
            char saved_colon = response[colon];
            response[colon] = '\0';
            response[end] = '\0';
            char* value = &response[colon + 1];
            while (*value == ' ' || *value == '\t') value++;
            if ((colon - line == 17 &&
                 string_equal_ci(&response[line], "transfer-encoding")) &&
                starts_with_ci(value, "chunked")) {
                *chunked = 1;
            } else if (colon - line == 12 &&
                       string_equal_ci(&response[line], "content-type")) {
                *is_html = starts_with_ci(value, "text/html") ||
                           starts_with_ci(value, "application/xhtml");
                if (!*is_html &&
                    (starts_with_ci(value, "application/") ||
                     starts_with_ci(value, "image/") ||
                     starts_with_ci(value, "audio/") ||
                     starts_with_ci(value, "video/") ||
                     starts_with_ci(value, "font/") ||
                     starts_with_ci(value, "model/") ||
                     starts_with_ci(value, "text/csv"))) {
                    *is_download = 1;
                }
            } else if (colon - line == 7 &&
                       string_equal_ci(&response[line], "x-vqd-4")) {
                copy_text(duckai_vqd, sizeof(duckai_vqd), value);
            } else if (colon - line == 8 &&
                       string_equal_ci(&response[line], "location")) {
                copy_text(location, URL_CAPACITY, value);
            } else if (colon - line == 16 &&
                       string_equal_ci(&response[line], "content-encoding")) {
                if (starts_with_ci(value, "gzip")) {
                    response_content_encoding = 1;
                } else if (starts_with_ci(value, "deflate")) {
                    response_content_encoding = 2;
                }
            } else if (colon - line == 19 &&
                       string_equal_ci(&response[line], "content-disposition")) {
                parse_content_disposition(value, is_download, filename);
            }
            response[end] = '\r';
            response[colon] = saved_colon;
        }
        line = end;
    }
    *body_offset = header_end;
    return 1;
}

static int response_headers_ready_for_download(void) {
    uint32_t length = browser_request.response_length;
    uint32_t body_offset;
    uint32_t status_code;
    int chunked;
    int is_html;
    int is_download;
    char location[URL_CAPACITY];
    char filename[URL_CAPACITY];
    int found_end = 0;
    for (uint32_t i = 0; i + 3 < length; i++) {
        if (response[i] == '\r' && response[i + 1] == '\n' &&
            response[i + 2] == '\r' && response[i + 3] == '\n') {
            found_end = 1;
            break;
        }
    }
    if (!found_end ||
        !parse_response_headers(length, &body_offset, &status_code, &chunked,
                                location, &is_html, &is_download, filename)) {
        return 0;
    }
    return browser_request.download_requested || is_download;
}

static uint32_t timeout_remaining(uint32_t start, uint32_t timeout_ticks) {
    uint32_t elapsed = (uint32_t)(might_get_ticks() - start);
    return elapsed >= timeout_ticks ? 0 : timeout_ticks - elapsed;
}

static int append_decimal(char* output, uint32_t capacity, uint32_t* length,
                          uint16_t value) {
    char digits[5];
    uint32_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count) {
        if (!append_char(output, capacity, length, digits[--count])) return 0;
    }
    return 1;
}

static void close_browser_request(void) {
    if (browser_request.is_https) tls_client_close();
    if (browser_request.active && browser_request.fd >= 0) close(browser_request.fd);
    browser_image_memset(&browser_request, 0, sizeof(browser_request));
    browser_request.fd = -1;
}

static int begin_browser_request(const char* url, uint32_t redirect_depth,
                                 const char* accept, uint32_t timeout_ticks,
                                 int is_image, uint32_t image_index,
                                 int download_requested, const char* download_name) {
    char normalized[URL_CAPACITY], host[HOST_CAPACITY], path[PATH_CAPACITY];
    uint16_t port;
    int is_https;
    if (parse_url(url, normalized, host, path, &port, &is_https) != 0) {
        return 0;
    }

    close_browser_request();
    struct browser_request* request = &browser_request;
    request->fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (request->fd < 0 ||
        !copy_text(request->url, sizeof(request->url), normalized) ||
        !copy_text(request->final_url, sizeof(request->final_url), normalized) ||
        !copy_text(request->host, sizeof(request->host), host) ||
        !copy_text(request->path, sizeof(request->path), path) ||
        !copy_text(request->accept, sizeof(request->accept), accept) ||
        (download_name &&
         !copy_text(request->download_name, sizeof(request->download_name),
                    download_name))) {
        if (request->fd >= 0) close(request->fd);
        browser_image_memset(request, 0, sizeof(*request));
        request->fd = -1;
        return 0;
    }

    request->port = port;
    request->is_https = is_https ? 1 : 0;
    if (has_pending_post && !is_image && redirect_depth == 0) {
        request->is_post = 1;
        copy_text(request->post_body, sizeof(request->post_body), pending_post_body);
        request->post_body_length = string_length(request->post_body);
        has_pending_post = 0;
        pending_post_body[0] = '\0';
    }
    request->redirect_depth = redirect_depth;
    request->timeout_ticks = timeout_ticks;
    request->started_ticks = might_get_ticks();
    request->is_image = is_image ? 1 : 0;
    request->download_requested = download_requested ? 1 : 0;
    request->image_index = image_index;
    request->stage = BROWSER_REQUEST_DNS;
    request->active = 1;
    return 1;
}

static void show_navigation_failure(const char* message) {
    close_browser_request();
    image_loading = 0;
    set_status(message);
    clear_document();
    line_color = 0xB33C42;
    line_scale = 2;
    copy_text(line_buffer, sizeof(line_buffer), "PAGE COULD NOT BE LOADED");
    line_length = string_length(line_buffer);
    commit_line(0);
    line_scale = 1;
    line_color = COLOR_TEXT;
    line_link = -1;
    copy_text(line_buffer, sizeof(line_buffer), message);
    line_length = string_length(line_buffer);
    commit_line(0);
}

static void fail_image(uint32_t image_index) {
    if (image_index >= image_count) return;
    images[image_index].failed = 1;
    image_load_failed = 1;
    set_image_layout(&images[image_index]);
    image_load_next = image_index + 1;
}

static void fail_browser_request(const char* message) {
    int is_image = browser_request.is_image;
    uint32_t image_index = browser_request.image_index;
    int streaming_download = browser_request.streaming_download;
    if (streaming_download && browser_request.download_file_created &&
        might_delete_file(browser_request.download_path) < 0) {
        message = "Unable to remove partial download";
    }
    close_browser_request();
    if (streaming_download) {
        show_download_result(message, 0);
    } else if (is_image && image_index < image_count) {
        fail_image(image_index);
    } else {
        show_navigation_failure(message);
    }
}

static void show_http_status_failure(uint32_t status_code) {
    clear_document();
    line_color = 0xB33C42;
    line_scale = 2;
    copy_text(line_buffer, sizeof(line_buffer), "HTTP REQUEST FAILED");
    line_length = string_length(line_buffer);
    commit_line(0);
    line_scale = 1;
    line_color = COLOR_TEXT;
    line_buffer[0] = '\0';
    line_length = 0;
    line_link = -1;
    char message[48] = "HTTP status ";
    uint32_t message_length = string_length(message);
    append_decimal(message, sizeof(message), &message_length, (uint16_t)status_code);
    copy_text(line_buffer, sizeof(line_buffer), message);
    line_length = string_length(line_buffer);
    commit_line(0);
    set_status("The HTTP server reported an error");
}

static void finish_page_response(uint32_t body_length, uint32_t status_code,
                                 int is_html, int truncated) {
    if (status_code < 200 || status_code >= 400) {
        show_http_status_failure(status_code);
        return;
    }

    if (is_html) render_html(body_length);
    else render_plain_text(body_length);
    image_loading = image_count != 0;
    image_load_next = 0;
    image_load_started = might_get_ticks();
    set_status(image_loading ? "Page loaded - loading images..." :
               (truncated || page_truncated ?
                "Page loaded (display or response truncated)" : "Page loaded"));
}

static int download_filename(const char* requested, char output[16]) {
    uint32_t length = 0;
    for (uint32_t i = 0; requested[i] && length < 15; i++) {
        char character = requested[i];
        if ((character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '.' || character == '_' || character == '-') {
            output[length++] = character;
        } else {
            output[length++] = '_';
        }
    }
    output[length] = '\0';
    if (!length || string_equal_ci(output, ".") || string_equal_ci(output, "..")) {
        return copy_text(output, 16, "download.bin");
    }
    return 1;
}

static void show_download_result(const char* filename, int succeeded) {
    clear_document();
    line_color = succeeded ? COLOR_TEXT : 0xB33C42;
    copy_text(line_buffer, sizeof(line_buffer),
              succeeded ? "FILE DOWNLOAD COMPLETE" : "FILE DOWNLOAD FAILED");
    line_length = string_length(line_buffer);
    commit_line(0);
    line_color = COLOR_MUTED;
    copy_text(line_buffer, sizeof(line_buffer), filename);
    line_length = string_length(line_buffer);
    commit_line(0);
    line_color = COLOR_TEXT;
    set_status(filename);
}

static int make_download_destination(const char* response_filename,
                                    char destination[32]) {
    char fallback[URL_CAPACITY];
    const char* filename = response_filename;
    if (!filename[0]) filename = browser_request.download_name;
    if (!filename[0]) {
        const char* path = browser_request.path;
        uint32_t end = 0;
        while (path[end] && path[end] != '?' && path[end] != '#') end++;
        uint32_t basename = end;
        while (basename && path[basename - 1] != '/') basename--;
        if (basename == end) {
            copy_text(fallback, sizeof(fallback), "download.bin");
        } else {
            uint32_t length = end - basename;
            if (length >= sizeof(fallback)) length = sizeof(fallback) - 1;
            for (uint32_t i = 0; i < length; i++) fallback[i] = path[basename + i];
            fallback[length] = '\0';
        }
        filename = fallback;
    }

    char safe_name[16];
    copy_text(destination, 32, "/DOWNLOADS/");
    uint32_t destination_length = string_length(destination);
    if (!download_filename(filename, safe_name) ||
        !append_text(destination, 32, &destination_length, safe_name)) {
        return 0;
    }

    if (might_mkdir("/DOWNLOADS") < 0) {
        struct might_file_entry directory;
        if (might_get_file_info("/DOWNLOADS", &directory) < 0 || directory.type != 2) {
            return 0;
        }
    }
    return 1;
}

static int save_download(const char* response_filename, uint32_t body_length) {
    char destination[32];
    if (!make_download_destination(response_filename, destination)) {
        show_download_result("Unable to create download destination", 0);
        return 0;
    }
    copy_text(download_save_path, sizeof(download_save_path), destination);
    download_save_length = body_length;
    download_save_offset = 0;
    download_save_created = 0;
    download_save_active = 1;
    set_status("Saving downloaded file...");
    return 1;
}

static int append_streamed_download(const uint8_t* data, uint32_t length) {
    if (!length) return 1;
    uint32_t flags = browser_request.download_file_created ? MIGHT_WRITE_APPEND :
                     MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE;
    if (might_write_file_sized(browser_request.download_path, data, length, flags) < 0) {
        return 0;
    }
    browser_request.download_file_created = 1;
    return 1;
}

static int stream_download_body(const uint8_t* data, uint32_t length) {
    if (!browser_request.download_chunked) {
        return append_streamed_download(data, length) ? 1 : 0;
    }

    uint32_t offset = 0;
    while (offset < length &&
           browser_request.download_chunk_state != BROWSER_DOWNLOAD_CHUNK_FINISHED) {
        if (browser_request.download_chunk_state == BROWSER_DOWNLOAD_CHUNK_SIZE) {
            char character = (char)data[offset++];
            if (character == '\r') continue;
            if (character != '\n') {
                if (browser_request.download_chunk_line_length + 1 >=
                    sizeof(browser_request.download_chunk_line)) {
                    browser_request.download_chunk_state =
                        BROWSER_DOWNLOAD_CHUNK_INVALID;
                    break;
                }
                browser_request.download_chunk_line[
                    browser_request.download_chunk_line_length++] = character;
                continue;
            }

            browser_request.download_chunk_line[
                browser_request.download_chunk_line_length] = '\0';
            uint32_t chunk_length = 0;
            uint32_t digits = 0;
            for (uint32_t i = 0;
                 browser_request.download_chunk_line[i] &&
                 browser_request.download_chunk_line[i] != ';'; i++) {
                char digit = browser_request.download_chunk_line[i];
                uint32_t value;
                if (digit >= '0' && digit <= '9') value = (uint32_t)(digit - '0');
                else if (digit >= 'a' && digit <= 'f') value = (uint32_t)(digit - 'a' + 10);
                else if (digit >= 'A' && digit <= 'F') value = (uint32_t)(digit - 'A' + 10);
                else {
                    browser_request.download_chunk_state =
                        BROWSER_DOWNLOAD_CHUNK_INVALID;
                    break;
                }
                if (chunk_length > (UINT32_MAX - value) / 16U) {
                    browser_request.download_chunk_state =
                        BROWSER_DOWNLOAD_CHUNK_INVALID;
                    break;
                }
                chunk_length = chunk_length * 16U + value;
                digits++;
            }
            if (!digits && browser_request.download_chunk_state !=
                           BROWSER_DOWNLOAD_CHUNK_INVALID) {
                browser_request.download_chunk_state = BROWSER_DOWNLOAD_CHUNK_INVALID;
            }
            browser_request.download_chunk_line_length = 0;
            browser_request.download_chunk_remaining = chunk_length;
            if (browser_request.download_chunk_state !=
                BROWSER_DOWNLOAD_CHUNK_INVALID) {
                browser_request.download_chunk_state = chunk_length ?
                    BROWSER_DOWNLOAD_CHUNK_DATA : BROWSER_DOWNLOAD_CHUNK_TRAILER;
            }
        } else if (browser_request.download_chunk_state ==
                   BROWSER_DOWNLOAD_CHUNK_DATA) {
            uint32_t amount = length - offset;
            if (amount > browser_request.download_chunk_remaining) {
                amount = browser_request.download_chunk_remaining;
            }
            if (!append_streamed_download(data + offset, amount)) return 0;
            offset += amount;
            browser_request.download_chunk_remaining -= amount;
            if (!browser_request.download_chunk_remaining) {
                browser_request.download_chunk_state =
                    BROWSER_DOWNLOAD_CHUNK_DATA_CR;
            }
        } else if (browser_request.download_chunk_state ==
                   BROWSER_DOWNLOAD_CHUNK_DATA_CR) {
            browser_request.download_chunk_state = data[offset++] == '\r' ?
                BROWSER_DOWNLOAD_CHUNK_DATA_LF : BROWSER_DOWNLOAD_CHUNK_INVALID;
        } else if (browser_request.download_chunk_state ==
                   BROWSER_DOWNLOAD_CHUNK_DATA_LF) {
            browser_request.download_chunk_state = data[offset++] == '\n' ?
                BROWSER_DOWNLOAD_CHUNK_SIZE : BROWSER_DOWNLOAD_CHUNK_INVALID;
        } else if (browser_request.download_chunk_state ==
                   BROWSER_DOWNLOAD_CHUNK_TRAILER) {
            char character = (char)data[offset++];
            if (character == '\r') continue;
            if (character == '\n') {
                if (!browser_request.download_chunk_line_length) {
                    browser_request.download_chunk_state =
                        BROWSER_DOWNLOAD_CHUNK_FINISHED;
                }
                browser_request.download_chunk_line_length = 0;
            } else if (browser_request.download_chunk_line_length + 1 <
                       sizeof(browser_request.download_chunk_line)) {
                browser_request.download_chunk_line[
                    browser_request.download_chunk_line_length++] = character;
            } else {
                browser_request.download_chunk_state =
                    BROWSER_DOWNLOAD_CHUNK_INVALID;
            }
        }
        if (browser_request.download_chunk_state ==
            BROWSER_DOWNLOAD_CHUNK_INVALID) break;
    }
    return browser_request.download_chunk_state == BROWSER_DOWNLOAD_CHUNK_INVALID ?
           -1 : 1;
}

static void fail_streamed_download(const char* message) {
    if (browser_request.download_file_created &&
        might_delete_file(browser_request.download_path) < 0) {
        message = "Unable to remove partial download";
    }
    close_browser_request();
    show_download_result(message, 0);
}

static void finish_streamed_download(void) {
    if (!browser_request.download_file_created &&
        might_write_file_sized(browser_request.download_path, "", 0,
                               MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE) < 0) {
        fail_streamed_download("Unable to create downloaded file");
        return;
    }
    char destination[32];
    copy_text(destination, sizeof(destination), browser_request.download_path);
    close_browser_request();
    show_download_result(destination, 1);
}

static int cancel_streamed_download(void) {
    if (!browser_request.active || !browser_request.streaming_download) return 1;
    if (browser_request.download_file_created &&
        might_delete_file(browser_request.download_path) < 0) {
        close_browser_request();
        show_download_result("Unable to remove partial download", 0);
        return 0;
    }
    return 1;
}

static int advance_download_save(void) {
    if (!download_save_active) return 0;
    if (download_save_offset == download_save_length && download_save_created) {
        download_save_active = 0;
        show_download_result(download_save_path, 1);
        return 1;
    }

    uint32_t amount = download_save_length - download_save_offset;
    if (amount > MIGHT_NET_RPC_DATA_CAPACITY) amount = MIGHT_NET_RPC_DATA_CAPACITY;
    uint32_t flags = download_save_created ? MIGHT_WRITE_APPEND :
                     MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE;
    if (might_write_file_sized(download_save_path, response + download_save_offset,
                               amount, flags) < 0) {
        if (download_save_created) might_delete_file(download_save_path);
        download_save_active = 0;
        show_download_result("Unable to save downloaded file", 0);
        return 1;
    }
    download_save_offset += amount;
    download_save_created = 1;
    if (download_save_offset == download_save_length) {
        download_save_active = 0;
        show_download_result(download_save_path, 1);
        return 1;
    }
    return 0;
}

static int cancel_download_save(void) {
    if (!download_save_active) return 1;
    if (download_save_created && might_delete_file(download_save_path) < 0) {
        download_save_active = 0;
        show_download_result("Unable to remove partial download", 0);
        return 0;
    }
    download_save_active = 0;
    return 1;
}

static int process_http_response(void) {
    uint32_t body_offset;
    uint32_t status_code;
    int chunked;
    int is_html;
    char location[URL_CAPACITY];
    int is_download;
    char response_filename[URL_CAPACITY];
    if (!browser_request.response_length) {
        fail_browser_request("The server returned an empty response");
        return 1;
    }
    response[browser_request.response_length] = '\0';
    if (!parse_response_headers(browser_request.response_length, &body_offset,
                                &status_code, &chunked, location, &is_html,
                                &is_download, response_filename)) {
        fail_browser_request("The server returned malformed HTTP headers");
        return 1;
    }
    if (status_code >= 300 && status_code < 400 && location[0]) {
        int is_image = browser_request.is_image;
        uint32_t image_index = browser_request.image_index;
        if (browser_request.redirect_depth >= 5) {
            fail_browser_request("Too many HTTP redirects");
            return 1;
        }
        char redirect_url[URL_CAPACITY];
        char base_url[URL_CAPACITY];
        char accept[sizeof(browser_request.accept)];
        uint32_t depth = browser_request.redirect_depth + 1;
        uint32_t timeout = browser_request.timeout_ticks;
        copy_text(base_url, sizeof(base_url), browser_request.url);
        copy_text(accept, sizeof(accept), browser_request.accept);
        char download_name[URL_CAPACITY];
        copy_text(download_name, sizeof(download_name), browser_request.download_name);
        int download_requested = browser_request.download_requested;
        if (!resolve_link(location, base_url, redirect_url)) {
            fail_browser_request("Unsupported or invalid redirect destination");
            return 1;
        }
        close_browser_request();
        if (!begin_browser_request(redirect_url, depth, accept, timeout,
                                   is_image, image_index, download_requested,
                                   download_name)) {
            if (is_image) {
                fail_image(image_index);
            } else {
                show_navigation_failure("Unsupported or invalid redirect destination");
            }
        }
        return 1;
    }

    uint32_t body_length = browser_request.response_length - body_offset;
    int truncated = browser_request.response_length == RESPONSE_CAPACITY;
    if (duckai_stage == 1) {
        close_browser_request();
        if (duckai_vqd[0]) {
            duckai_send_chat_request();
        } else {
            duckai_stage = 0;
            render_duckai_page(duckai_last_prompt, "Error: failed to get x-vqd-4 token");
            set_status("Duck.ai error");
        }
        return 1;
    }
    if (duckai_stage == 2) {
        parse_duckai_sse(body_offset, body_offset + body_length);
        close_browser_request();
        duckai_stage = 0;
        render_duckai_page(duckai_last_prompt, duckai_reply[0] ? duckai_reply : "(empty response)");
        set_status("Ready");
        return 1;
    }
    if (!browser_request.is_image &&
        (browser_request.download_requested || is_download) &&
        browser_request.streaming_download) {
        if (status_code < 200 || status_code >= 300) {
            show_http_status_failure(status_code);
            close_browser_request();
            return 1;
        }
        if (!make_download_destination(response_filename,
                                       browser_request.download_path)) {
            fail_streamed_download("Unable to create download destination");
            return 1;
        }
        browser_request.download_chunked = chunked ? 1 : 0;
        browser_request.download_chunk_state = BROWSER_DOWNLOAD_CHUNK_SIZE;
        set_status("Downloading file...");
        int result = stream_download_body((const uint8_t*)response + body_offset,
                                          body_length);
        browser_request.response_length = 0;
        if (result <= 0) {
            fail_streamed_download(result < 0 ?
                "Invalid chunked HTTP response" : "Unable to save downloaded file");
            return 1;
        }
        if (chunked && browser_request.download_chunk_state ==
                       BROWSER_DOWNLOAD_CHUNK_FINISHED) {
            finish_streamed_download();
        }
        return 1;
    }

    if (chunked) {
        uint32_t decoded_length = 0;
        if (!decode_chunked(body_offset, browser_request.response_length, &decoded_length)) {
            fail_browser_request("Invalid chunked HTTP response");
            return 1;
        }
        body_length = decoded_length;
    } else {
        for (uint32_t i = 0; i < body_length; i++) response[i] = response[body_offset + i];
    }
    if (response_content_encoding == 1 ||
        (body_length >= 2 && (uint8_t)response[0] == 0x1Fu && (uint8_t)response[1] == 0x8Bu)) {
        uint32_t out_len = 0;
        if (inflate_gzip((const uint8_t*)response, body_length,
                         inflate_buf, sizeof(inflate_buf), &out_len)) {
            for (uint32_t i = 0; i < out_len; i++) response[i] = (char)inflate_buf[i];
            body_length = out_len;
        }
    } else if (response_content_encoding == 2) {
        uint32_t out_len = 0;
        if (inflate_zlib((const uint8_t*)response, body_length,
                         inflate_buf, sizeof(inflate_buf), &out_len) ||
            inflate_raw((const uint8_t*)response, body_length,
                        inflate_buf, sizeof(inflate_buf), &out_len)) {
            for (uint32_t i = 0; i < out_len; i++) response[i] = (char)inflate_buf[i];
            body_length = out_len;
        }
    }
    response[body_length] = '\0';

    if (duckai_stage == 1) {
        close_browser_request();
        if (duckai_vqd[0]) {
            duckai_send_chat_request();
        } else {
            duckai_stage = 0;
            render_duckai_page(duckai_last_prompt, "Error: failed to get x-vqd-4 token");
            set_status("Duck.ai error");
        }
        return 1;
    }
    if (duckai_stage == 2) {
        parse_duckai_sse(body_offset, body_offset + body_length);
        close_browser_request();
        duckai_stage = 0;
        render_duckai_page(duckai_last_prompt, duckai_reply[0] ? duckai_reply : "(empty response)");
        set_status("Ready");
        return 1;
    }
    if (!browser_request.is_image &&
        (browser_request.download_requested || is_download)) {
        if (truncated) {
            show_download_result("Download exceeds browser response limit", 0);
            close_browser_request();
            return 1;
        }
        int downloaded = status_code >= 200 && status_code < 300 &&
                         save_download(response_filename, body_length);
        if (!downloaded && (status_code < 200 || status_code >= 300)) {
            show_http_status_failure(status_code);
        }
        close_browser_request();
        return 1;
    }

    if (browser_request.is_image) {
        uint32_t image_index = browser_request.image_index;
        if (image_index < image_count && status_code >= 200 && status_code < 300 &&
            !truncated && body_length <= 0x7FFFFFFFU) {
            struct browser_image* image = &images[image_index];
            int width = 0;
            int height = 0;
            int channels = 0;
            image_decode_used = 0;
            image_decode_last_start = 0;
            image_decode_last_size = 0;
            stbi_uc* rgba = stbi_load_from_memory((const stbi_uc*)response,
                                                   (int)body_length,
                                                   &width, &height, &channels, 4);
            struct cached_image* cached = 0;
            if (rgba && width > 0 && height > 0 &&
                width <= IMAGE_MAX_DIMENSION && height <= IMAGE_MAX_DIMENSION) {
                cached = cache_decoded_image(image->url, (uint32_t)width,
                                             (uint32_t)height, rgba);
            }
            if (rgba) stbi_image_free(rgba);
            image_decode_used = 0;
            if (cached) {
                image->natural_width = cached->width;
                image->natural_height = cached->height;
            } else {
                image->failed = 1;
                image_load_failed = 1;
            }
        } else if (image_index < image_count) {
            images[image_index].failed = 1;
            image_load_failed = 1;
        }
        if (image_index < image_count) set_image_layout(&images[image_index]);
        image_load_next = image_index + 1;
    } else {
        copy_text(current_url, sizeof(current_url), browser_request.final_url);
        copy_text(address_bar, sizeof(address_bar), browser_request.final_url);
        finish_page_response(body_length, status_code, is_html, truncated);
    }
    close_browser_request();
    return 1;
}

static int advance_streamed_download(void) {
    uint8_t buffer[MIGHT_NET_RPC_DATA_CAPACITY];
    int received = browser_request.is_https
        ? tls_client_recv(buffer, sizeof(buffer))
        : might_socket_call(SYS_RECV, (uint64_t)browser_request.fd,
                            (uint64_t)buffer, sizeof(buffer), 0, 0);
    if (received == MIGHT_SOCKET_WOULD_BLOCK) return 0;
    if (received < 0) {
        fail_streamed_download("Failed while receiving downloaded file");
        return 1;
    }
    if (received == 0) {
        if (browser_request.download_chunked &&
            browser_request.download_chunk_state != BROWSER_DOWNLOAD_CHUNK_FINISHED) {
            fail_streamed_download("Incomplete chunked download");
        } else {
            finish_streamed_download();
        }
        return 1;
    }

    int result = stream_download_body(buffer, (uint32_t)received);
    if (result <= 0) {
        fail_streamed_download(result < 0 ? "Invalid chunked HTTP response" :
                               "Unable to save downloaded file");
        return 1;
    }
    browser_request.started_ticks = might_get_ticks();
    if (browser_request.download_chunked &&
        browser_request.download_chunk_state == BROWSER_DOWNLOAD_CHUNK_FINISHED) {
        finish_streamed_download();
        return 1;
    }
    return 0;
}

static int fallback_to_http(void) {
    struct browser_request* request = &browser_request;
    if (!request->http_fallback || !starts_with_ci(request->url, "https://")) return 0;
    char fallback_url[URL_CAPACITY];
    uint32_t len = 0;
    if (!append_text(fallback_url, sizeof(fallback_url), &len, "http://") ||
        !append_text(fallback_url, sizeof(fallback_url), &len, request->url + 8)) {
        return 0;
    }
    char accept[sizeof(request->accept)];
    char download_name[URL_CAPACITY];
    uint32_t timeout = request->timeout_ticks;
    uint32_t depth = request->redirect_depth;
    int is_image = request->is_image;
    uint32_t image_index = request->image_index;
    int download_requested = request->download_requested;
    copy_text(accept, sizeof(accept), request->accept);
    copy_text(download_name, sizeof(download_name), request->download_name);
    if (!is_image) {
        copy_text(current_url, sizeof(current_url), fallback_url);
        copy_text(address_bar, sizeof(address_bar), fallback_url);
        set_status("HTTPS failed, trying HTTP...");
    }
    close_browser_request();
    return begin_browser_request(fallback_url, depth, accept, timeout,
                                 is_image, image_index, download_requested,
                                 download_name);
}

static int advance_browser_request(void) {
    struct browser_request* request = &browser_request;
    uint32_t remaining = timeout_remaining(request->started_ticks,
                                          request->timeout_ticks);
    if (!remaining) {
        fail_browser_request("Network request timed out");
        return 1;
    }
    if (request->streaming_download) return advance_streamed_download();

    if (request->stage == BROWSER_REQUEST_DNS) {
        struct in_addr address = {0};
        int result = might_resolve_ipv4(request->host, &address);
        if (result == MIGHT_SOCKET_WOULD_BLOCK) return 0;
        if (result != 0) {
            fail_browser_request("Name resolution failed");
            return 1;
        }
        request->address = address.s_addr;
        request->stage = BROWSER_REQUEST_CONNECT;
        if (!request->is_image) set_status("Connecting...");
    }
    if (request->stage == BROWSER_REQUEST_CONNECT) {
        struct sockaddr_in server_address = {0};
        server_address.sin_family = AF_INET;
        server_address.sin_port = htons(request->port);
        server_address.sin_addr.s_addr = request->address;
        int result = might_socket_call(SYS_CONNECT, (uint64_t)request->fd,
                                       (uint64_t)&server_address,
                                       sizeof(server_address), 0, 0);
        if (result == MIGHT_SOCKET_WOULD_BLOCK) return 0;
        if (result != 0) {
            if (fallback_to_http()) return 1;
            fail_browser_request("Could not connect to the HTTP server");
            return 1;
        }

        request->request_length = 0;
        if (!append_text(request->request, sizeof(request->request),
                         &request->request_length, request->is_post ? "POST " : "GET ") ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length, request->path) ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length, " HTTP/1.0\r\nHost: ") ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length, request->host) ||
            (request->port != (request->is_https ? 443 : 80) &&
             (!append_char(request->request, sizeof(request->request),
                           &request->request_length, ':') ||
              !append_decimal(request->request, sizeof(request->request),
                              &request->request_length, request->port))) ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length,
                         "\r\nUser-Agent: Lynx/2.8.9rel.1\r\nAccept: ") ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length, request->accept) ||
            (request->is_post &&
             (!append_text(request->request, sizeof(request->request),
                           &request->request_length,
                           duckai_stage == 2
                           ? "\r\nContent-Type: application/json\r\nContent-Length: "
                           : "\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: ") ||
              !append_decimal(request->request, sizeof(request->request),
                              &request->request_length, request->post_body_length))) ||
            (duckai_stage == 1 &&
             !append_text(request->request, sizeof(request->request),
                          &request->request_length, "\r\nx-vqd-accept: 1")) ||
            (duckai_stage == 2 && duckai_vqd[0] &&
             (!append_text(request->request, sizeof(request->request),
                           &request->request_length, "\r\nx-vqd-4: ") ||
              !append_text(request->request, sizeof(request->request),
                           &request->request_length, duckai_vqd))) ||
            !append_text(request->request, sizeof(request->request),
                         &request->request_length,
                         "\r\nConnection: close\r\n\r\n") ||
            (request->is_post &&
             !append_text(request->request, sizeof(request->request),
                          &request->request_length, request->post_body))) {
            fail_browser_request("Unable to build HTTP request");
            return 1;
        }
        request->sent_length = 0;
        if (request->is_https) {
            if (tls_client_start(request->fd, request->host) != 0) {
                if (fallback_to_http()) return 1;
                fail_browser_request("Could not initialize TLS session");
                return 1;
            }
            request->stage = BROWSER_REQUEST_TLS_HANDSHAKE;
            if (!request->is_image) set_status("TLS handshake...");
        } else {
            request->stage = BROWSER_REQUEST_SEND;
            if (!request->is_image) set_status("Sending request...");
        }
    }
    if (request->stage == BROWSER_REQUEST_TLS_HANDSHAKE) {
        int result = tls_client_handshake();
        if (result == MIGHT_SOCKET_WOULD_BLOCK) return 0;
        if (result != 0) {
            if (fallback_to_http()) return 1;
            fail_browser_request("TLS handshake failed");
            return 1;
        }
        request->stage = BROWSER_REQUEST_SEND;
        if (!request->is_image) set_status("Sending request...");
    }
    if (request->stage == BROWSER_REQUEST_SEND) {
        int result = request->is_https
            ? tls_client_send(request->request + request->sent_length,
                              request->request_length - request->sent_length)
            : might_socket_call(SYS_SEND, (uint64_t)request->fd,
                                (uint64_t)(request->request +
                                           request->sent_length),
                                request->request_length - request->sent_length,
                                0, 0);
        if (result == MIGHT_SOCKET_WOULD_BLOCK) return 0;
        if (result <= 0) {
            fail_browser_request("Failed to send HTTP request");
            return 1;
        }
        request->sent_length += (uint32_t)result;
        if (request->sent_length < request->request_length) return 0;
        request->stage = BROWSER_REQUEST_RECEIVE;
        if (!request->is_image) set_status("Downloading page...");
    }
    if (request->stage == BROWSER_REQUEST_RECEIVE) {
        uint32_t capacity = RESPONSE_CAPACITY - request->response_length;
        if (capacity > MIGHT_NET_RPC_DATA_CAPACITY) capacity = MIGHT_NET_RPC_DATA_CAPACITY;
        int received = request->is_https
            ? tls_client_recv(response + request->response_length, capacity)
            : might_socket_call(SYS_RECV, (uint64_t)request->fd,
                                (uint64_t)(response + request->response_length),
                                capacity, 0, 0);
        if (received == MIGHT_SOCKET_WOULD_BLOCK) return 0;
        if (received < 0) {
            fail_browser_request("Failed while receiving HTTP response");
            return 1;
        }
        if (received > 0) {
            request->response_length += (uint32_t)received;
            request->started_ticks = might_get_ticks();
            if (request->response_length < RESPONSE_CAPACITY) {
                if (response_headers_ready_for_download()) {
                    request->streaming_download = 1;
                    return process_http_response();
                }
                return 0;
            }
        }
        return process_http_response();
    }
    return 0;
}

static int advance_image_loading(void) {
    while (image_loading && !browser_request.active) {
        if (image_load_next >= image_count) {
            image_loading = 0;
            reflow_image_layout();
            if (page_truncated) set_status("Page loaded (display or response truncated)");
            else if (image_load_failed) set_status("Page loaded (some images unavailable)");
            else set_status("Page loaded");
            return 1;
        }

        uint32_t elapsed = (uint32_t)(might_get_ticks() - image_load_started);
        struct browser_image* image = &images[image_load_next];
        struct cached_image* cached = image->url[0] ?
                                      find_cached_image(image->url) : 0;
        if (cached) {
            image->natural_width = cached->width;
            image->natural_height = cached->height;
            set_image_layout(image);
            image_load_next++;
            continue;
        }
        if (!image->url[0] || elapsed >= IMAGE_LOAD_BUDGET_TICKS) {
            image->failed = 1;
            image_load_failed = 1;
            set_image_layout(image);
            image_load_next++;
            continue;
        }
        uint32_t timeout = IMAGE_LOAD_BUDGET_TICKS - elapsed;
        if (timeout > IMAGE_SOCKET_TIMEOUT_TICKS) timeout = IMAGE_SOCKET_TIMEOUT_TICKS;
        if (!begin_browser_request(image->url, 0, "image/*,*/*", timeout,
                                  1, image_load_next, 0, 0)) {
            fail_image(image_load_next);
            continue;
        }
    }
    return 0;
}

int browser_poll(void) {
    if (download_save_active) return advance_download_save();
    if (browser_request.active) return advance_browser_request();
    return advance_image_loading();
}

static void push_history_entry(char stack[][URL_CAPACITY], uint32_t* count,
                               const char* url) {
    if (!url || !url[0]) return;
    if (*count && string_equal_ci(stack[*count - 1], url)) return;
    if (*count == HISTORY_CAPACITY) {
        for (uint32_t i = 1; i < HISTORY_CAPACITY; i++) {
            copy_text(stack[i - 1], URL_CAPACITY, stack[i]);
        }
        (*count)--;
    }
    copy_text(stack[(*count)++], URL_CAPACITY, url);
}

static void render_duckai_page(const char* user_msg, const char* ai_msg) {
    clear_document();
    duckai_mode = 1;
    form_present = 1;
    copy_text(form_action, sizeof(form_action), "https://duck.ai/");
    copy_text(form_input_name, sizeof(form_input_name), "q");
    copy_text(page_title, sizeof(page_title), "Duck.ai Chat");
    page_bg_color = 0x161616;
    page_text_color = 0xE6E6E6;

    line_scale = 2;
    line_color = 0xDE5833;
    copy_text(line_buffer, sizeof(line_buffer), "Duck.ai");
    line_length = string_length(line_buffer);
    commit_line(0);
    line_scale = 1;
    line_color = 0x888888;
    copy_text(line_buffer, sizeof(line_buffer), "Private AI Chat (gpt-4o-mini)");
    line_length = string_length(line_buffer);
    commit_line(0);

    if (user_msg && user_msg[0]) {
        line_color = 0x66A3FF;
        copy_text(line_buffer, sizeof(line_buffer), "You: ");
        line_length = string_length(line_buffer);
        append_text(line_buffer, sizeof(line_buffer), &line_length, user_msg);
        commit_line(0);
    }
    if (ai_msg && ai_msg[0]) {
        line_color = 0xE6E6E6;
        copy_text(line_buffer, sizeof(line_buffer), "AI: ");
        line_length = string_length(line_buffer);
        append_text(line_buffer, sizeof(line_buffer), &line_length, ai_msg);
        commit_line(0);
    }

    if (line_count < MAX_LINES) {
        struct browser_line* fl = &lines[line_count++];
        browser_image_memset(fl, 0, sizeof(*fl));
        fl->is_form_input = 1;
        fl->scale = 1;
        fl->height = 22;
        fl->link = -1;
        fl->image = -1;
    }
    if (line_count < MAX_LINES) {
        struct browser_line* bl = &lines[line_count++];
        browser_image_memset(bl, 0, sizeof(*bl));
        bl->is_form_submit = 1;
        bl->scale = 1;
        bl->height = 24;
        bl->link = -1;
        bl->image = -1;
    }
    form_focused = 1;
}

static void duckai_send_chat_request(void) {
    uint32_t plen = 0;
    append_text(pending_post_body, sizeof(pending_post_body), &plen,
                "{\"model\":\"gpt-4o-mini\",\"messages\":[{\"role\":\"user\",\"content\":\"");
    for (uint32_t i = 0; duckai_last_prompt[i] && plen + 4 < sizeof(pending_post_body); i++) {
        char c = duckai_last_prompt[i];
        if (c == '"' || c == '\\') append_char(pending_post_body, sizeof(pending_post_body), &plen, '\\');
        append_char(pending_post_body, sizeof(pending_post_body), &plen, c);
    }
    append_text(pending_post_body, sizeof(pending_post_body), &plen, "\"}]}");
    has_pending_post = 1;
    duckai_stage = 2;
    set_status("Duck.ai: thinking...");
    begin_browser_request("https://duckduckgo.com/duckchat/v1/chat", 0,
                          "text/event-stream", 30U * 30U, 0, 0, 0, 0);
}

static void parse_duckai_sse(uint32_t body_offset, uint32_t total_len) {
    uint32_t rlen = 0;
    duckai_reply[0] = '\0';
    uint32_t i = body_offset;
    while (i < total_len) {
        if (i + 6 < total_len && response[i] == 'd' && response[i+1] == 'a' &&
            response[i+2] == 't' && response[i+3] == 'a' && response[i+4] == ':') {
            uint32_t line_end = i;
            while (line_end < total_len && response[line_end] != '\n') line_end++;
            for (uint32_t j = i + 5; j + 11 < line_end; j++) {
                if (response[j] == '"' && response[j+1] == 'm' && response[j+2] == 'e' &&
                    response[j+3] == 's' && response[j+4] == 's' && response[j+5] == 'a' &&
                    response[j+6] == 'g' && response[j+7] == 'e' && response[j+8] == '"' &&
                    response[j+9] == ':') {
                    uint32_t k = j + 10;
                    while (k < line_end && response[k] != '"') k++;
                    if (k < line_end) {
                        k++;
                        while (k < line_end && response[k] != '"' && rlen + 1 < sizeof(duckai_reply)) {
                            if (response[k] == '\\' && k + 1 < line_end) {
                                k++;
                                if (response[k] == 'n') duckai_reply[rlen++] = ' ';
                                else duckai_reply[rlen++] = response[k];
                            } else {
                                duckai_reply[rlen++] = response[k];
                            }
                            k++;
                        }
                    }
                    break;
                }
            }
            i = line_end + 1;
        } else {
            i++;
        }
    }
    duckai_reply[rlen] = '\0';
}

static void navigate_with_download(const char* requested_url, int save_history,
                                   int download_requested,
                                   const char* download_name) {
    char normalized[URL_CAPACITY], host[HOST_CAPACITY], path[PATH_CAPACITY];
    char requested_download_name[URL_CAPACITY] = {0};
    uint16_t port;
    int is_https;
    if (download_name &&
        !copy_text(requested_download_name, sizeof(requested_download_name),
                   download_name)) {
        set_status("Download filename is too long");
        return;
    }
    int result = parse_url(requested_url, normalized, host, path, &port, &is_https);
    if (result != 0) {
        set_status("Invalid HTTP URL or address is too long");
        return;
    }
    if (!cancel_download_save() || !cancel_streamed_download()) return;
    close_browser_request();
    image_loading = 0;
    if (starts_with_ci(normalized, "https://duck.ai") ||
        starts_with_ci(normalized, "http://duck.ai")) {
        copy_text(current_url, sizeof(current_url), "https://duck.ai/");
        copy_text(address_bar, sizeof(address_bar), "https://duck.ai/");
        address_focused = 0;
        render_duckai_page(0, "Ask me anything!");
        set_status("Ready");
        return;
    }

    if (save_history) {
        if (current_url[0]) {
            push_history_entry(history, &history_count, current_url);
        }
        forward_history_count = 0;
    }
    copy_text(current_url, sizeof(current_url), normalized);
    copy_text(address_bar, sizeof(address_bar), normalized);
    address_focused = 0;
    clear_document();
    copy_text(page_title, sizeof(page_title), "LOADING");
    set_status("Resolving host...");
    if (!begin_browser_request(normalized, 0, "text/html,text/plain,*/*",
                               30U * 30U, 0, 0, download_requested,
                               requested_download_name)) {
        show_navigation_failure("Could not start HTTP request");
    } else if (!starts_with_ci(requested_url, "http://") &&
               !starts_with_ci(requested_url, "https://")) {
        browser_request.http_fallback = 1;
    }
}

static void navigate(const char* requested_url, int save_history) {
    navigate_with_download(requested_url, save_history, 0, 0);
}

static void navigate_back(void) {
    if (!history_count) {
        set_status("No previous page in history");
        return;
    }
    char previous[URL_CAPACITY];
    push_history_entry(forward_history, &forward_history_count, current_url);
    copy_text(previous, sizeof(previous), history[--history_count]);
    navigate(previous, 0);
}

static void navigate_forward(void) {
    if (!forward_history_count) {
        set_status("No next page in history");
        return;
    }
    char next[URL_CAPACITY];
    push_history_entry(history, &history_count, current_url);
    copy_text(next, sizeof(next), forward_history[--forward_history_count]);
    navigate(next, 0);
}

static void scroll_document(int32_t amount) {
    int32_t maximum = (int32_t)document_height - (int32_t)page_view_height() + 24;
    if (maximum < 0) maximum = 0;
    int32_t next = (int32_t)page_scroll + amount;
    if (next < 0) next = 0;
    if (next > maximum) next = maximum;
    if ((uint32_t)next != page_scroll) {
        page_scroll = (uint32_t)next;
    }
}

static void edit_address(int32_t key) {
    if (key == MIGHT_KEY_BACKSPACE) {
        uint32_t length = string_length(address_bar);
        if (address_select_all) {
            address_bar[0] = '\0';
        } else if (length) {
            address_bar[length - 1] = '\0';
        }
        address_select_all = 0;
        return;
    }
    if (key < 32 || key > 126) return;
    if (address_select_all) {
        address_bar[0] = '\0';
        address_select_all = 0;
    }
    uint32_t length = string_length(address_bar);
    if (length + 1 < sizeof(address_bar)) {
        address_bar[length] = (char)key;
        address_bar[length + 1] = '\0';
    }
}

static void open_link_at(int32_t x, int32_t y) {
    if (x < (int32_t)viewport_left || x > (int32_t)viewport_right ||
        y < (int32_t)viewport_top || y > (int32_t)viewport_bottom) return;
    int32_t row_y = (int32_t)viewport_top + 18;
    int32_t text_x = (int32_t)viewport_left + 20;
    for (uint32_t i = 0; i < line_count; i++) {
        struct browser_line* line = &lines[i];
        int32_t draw_y = row_y - (int32_t)page_scroll;
        if (line->is_form_submit &&
            y >= draw_y && y < draw_y + line->height &&
            x >= text_x && x < text_x + 88) {
            if (form_present && form_input_name[0]) {
                browser_handle_key(MIGHT_KEY_ENTER, 0);
            }
            return;
        }
        if (line->is_form_input &&
            y >= draw_y && y < draw_y + line->height &&
            x >= text_x && x < text_x + 260) {
            form_focused = 1;
            address_focused = 0;
            return;
        }
        if (line->link >= 0 && (uint32_t)line->link < link_count &&
            y >= draw_y && y < draw_y + line->height &&
            x >= text_x &&
            x < text_x + line->length * 6 * line->scale) {
            char target[URL_CAPACITY];
            struct browser_link* link = &links[line->link];
            copy_text(target, sizeof(target), link->url);
            if (link->download) {
                navigate_with_download(target, 1, 1, link->download_name);
            } else {
                navigate(target, 1);
            }
            return;
        }
        row_y += line->height;
    }
}

static void set_browser_geometry(uint32_t width, uint32_t height) {
    screen_width = width;
    screen_height = height;
    viewport_left = 12;
    viewport_right = screen_width > 24 ? screen_width - 12 : 0;
    viewport_top = 65;
    viewport_bottom = screen_height > 34 ? screen_height - 34 : 0;
}

void browser_initialize(const char* initial_url, uint32_t width, uint32_t height) {
    if (!width || !height || width > BROWSER_MAX_WIDTH || height > BROWSER_MAX_HEIGHT) {
        copy_text(status_text, sizeof(status_text), "Unsupported browser window size");
        return;
    }
    set_browser_geometry(width, height);
    history_count = 0;
    forward_history_count = 0;
    current_url[0] = '\0';
    copy_text(address_bar, sizeof(address_bar), "https://lite.duckduckgo.com/lite/");
    copy_text(page_title, sizeof(page_title), "MIGHT BROWSER");
    copy_text(status_text, sizeof(status_text), "Ready - enter an HTTP address");
    clear_document();
    navigate(initial_url && initial_url[0] ? initial_url : address_bar, 0);
    address_focused = 1;
    address_select_all = 1;
}

void browser_render(uint32_t* target, uint32_t target_stride, uint32_t target_height,
                    int32_t x, int32_t y, uint32_t width, uint32_t height) {
    if (!target || !target_stride || x < 0 || y < 0 ||
        !width || !height || width > BROWSER_MAX_WIDTH || height > BROWSER_MAX_HEIGHT ||
        (uint32_t)x + width > target_stride || (uint32_t)y + height > target_height) return;
    framebuffer = target;
    framebuffer_stride = target_stride;
    framebuffer_origin_x = x;
    framebuffer_origin_y = y;
    uint32_t old_content_width = viewport_right > viewport_left ?
                                 viewport_right - viewport_left : 0;
    set_browser_geometry(width, height);
    uint32_t new_content_width = viewport_right > viewport_left ?
                                viewport_right - viewport_left : 0;
    if (old_content_width && old_content_width != new_content_width) {
        reflow_image_layout();
    }
    draw_browser();
}

void browser_handle_click(int32_t x, int32_t y) {
    if (x < 0 || y < 0 || x >= (int32_t)screen_width || y >= (int32_t)screen_height) return;
    int32_t go_x = (int32_t)screen_width - 60;
    if (y >= 11 && y < 43 && x >= 10 && x < 42) {
        navigate_back();
    } else if (y >= 11 && y < 43 && x >= 46 && x < 78) {
        navigate_forward();
    } else if (y >= 11 && y < 43 && x >= 82 && x < 134) {
        if (current_url[0]) navigate(current_url, 0);
    } else if (y >= 11 && y < 43 && x >= go_x && x < go_x + 48) {
        navigate(address_bar, 1);
    } else if (y >= 11 && y < 43 && x >= 142 && x < go_x - 8) {
        address_focused = 1;
        address_select_all = 1;
    } else {
        open_link_at(x, y);
    }
}

static int append_url_encoded(char* dst, uint32_t cap, uint32_t* len, const char* src) {
    static const char hex[] = "0123456789ABCDEF";
    for (uint32_t i = 0; src[i]; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == ' ') {
            if (!append_char(dst, cap, len, '+')) return 0;
        } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                   c == '.' || c == '~') {
            if (!append_char(dst, cap, len, (char)c)) return 0;
        } else {
            if (!append_char(dst, cap, len, '%') ||
                !append_char(dst, cap, len, hex[(c >> 4) & 0xF]) ||
                !append_char(dst, cap, len, hex[c & 0xF])) return 0;
        }
    }
    return 1;
}

int browser_handle_key(int32_t key, uint32_t modifiers) {
    if (key == MIGHT_KEY_ESCAPE) {
        if (address_focused) {
            address_focused = 0;
            address_select_all = 0;
        } else if (form_focused) {
            form_focused = 0;
        } else {
            return 1;
        }
        return 0;
    }
    if (duckai_mode && form_focused && !address_focused &&
        (key == MIGHT_KEY_ENTER || key == '\n' || key == '\r')) {
        if (form_input_value[0]) {
            copy_text(duckai_last_prompt, sizeof(duckai_last_prompt), form_input_value);
            render_duckai_page(duckai_last_prompt, "...");
            if (duckai_vqd[0]) {
                duckai_send_chat_request();
            } else {
                duckai_stage = 1;
                set_status("Duck.ai: connecting...");
                begin_browser_request("https://duckduckgo.com/duckchat/v1/status", 0,
                                      "*/*", 30U * 30U, 0, 0, 0, 0);
            }
        }
        return 0;
    }
    if (form_focused && !address_focused) {
        uint32_t len = string_length(form_input_value);
        if (key == MIGHT_KEY_ENTER || key == '\n' || key == '\r') {
            char params[512];
            uint32_t plen = 0;
            if (form_action[0] && form_input_name[0]) {
                if (form_hidden_params[0]) {
                    append_text(params, sizeof(params), &plen, form_hidden_params);
                    append_char(params, sizeof(params), &plen, '&');
                }
                if (append_text(params, sizeof(params), &plen, form_input_name) &&
                    append_char(params, sizeof(params), &plen, '=') &&
                    append_url_encoded(params, sizeof(params), &plen, form_input_value)) {
                    if (form_method_post) {
                        copy_text(pending_post_body, sizeof(pending_post_body), params);
                        has_pending_post = 1;
                        form_focused = 0;
                        navigate(form_action, 1);
                    } else {
                        char submit_url[URL_CAPACITY];
                        uint32_t slen = 0;
                        int has_q = 0;
                        for (uint32_t qi = 0; form_action[qi]; qi++) {
                            if (form_action[qi] == '?') { has_q = 1; break; }
                        }
                        if (append_text(submit_url, sizeof(submit_url), &slen, form_action) &&
                            append_char(submit_url, sizeof(submit_url), &slen, has_q ? '&' : '?') &&
                            append_text(submit_url, sizeof(submit_url), &slen, params)) {
                            form_focused = 0;
                            navigate(submit_url, 1);
                        }
                    }
                }
            }
            return 0;
        } else if (key == MIGHT_KEY_BACKSPACE || key == '\b') {
            if (len > 0) form_input_value[len - 1] = '\0';
            return 0;
        } else if (key >= 32 && key < 127) {
            if (len + 1 < sizeof(form_input_value)) {
                form_input_value[len] = (char)key;
                form_input_value[len + 1] = '\0';
            }
            return 0;
        }
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (key == 'l' || key == 'L')) {
        address_focused = 1;
        address_select_all = 1;
        return 0;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (key == 'r' || key == 'R')) {
        if (current_url[0]) navigate(current_url, 0);
        return 0;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (key == 'c' || key == 'C')) {
        const char *src = address_focused ? address_bar : current_url;
        uint32_t len = 0;
        while (src[len]) len++;
        if (len > 0) might_clipboard_set(src, len);
        return 0;
    }
    if ((modifiers & MIGHT_MOD_CTRL) && (key == 'v' || key == 'V')) {
        if (address_focused) {
            char clip[512];
            int n = might_clipboard_get(clip, sizeof(clip));
            for (int i = 0; i < n; i++) {
                if (clip[i] >= 32 && clip[i] < 127) {
                    edit_address((uint32_t)(unsigned char)clip[i]);
                }
            }
        }
        return 0;
    }
    if (address_focused) {
        if (key == MIGHT_KEY_ENTER) {
            navigate(address_bar, 1);
            return 0;
        }
        edit_address(key);
        return 0;
    }
    if (key == MIGHT_KEY_PAGE_DOWN || key == MIGHT_KEY_DOWN) {
        scroll_document(key == MIGHT_KEY_PAGE_DOWN ?
                        (int32_t)page_view_height() - 24 : 36);
    } else if (key == MIGHT_KEY_PAGE_UP || key == MIGHT_KEY_UP) {
        scroll_document(key == MIGHT_KEY_PAGE_UP ?
                        -((int32_t)page_view_height() - 24) : -36);
    } else if (key == MIGHT_KEY_BACKSPACE) {
        navigate_back();
    }
    return 0;
}
