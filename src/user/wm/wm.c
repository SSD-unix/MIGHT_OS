#include "../lib/libmight.h"
#include "icons.h"

#define WM_MAX_WIDTH 1366
#define WM_MAX_HEIGHT 768
#define MAX_WINDOWS 8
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
    WINDOW_SETTINGS
};

struct window {
    uint32_t kind;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint8_t visible;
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
    if (character >= 'a' && character <= 'z') character -= 'a' - 'A';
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

static void draw_text(const char* text, int32_t x, int32_t y, uint32_t color, uint32_t scale) {
    if (!text || scale == 0) return;
    for (; *text; text++, x += (int32_t)(6 * scale)) {
        for (uint32_t column = 0; column < 5; column++) {
            uint8_t bits = glyph_column(*text, column);
            for (uint32_t row = 0; row < 7; row++) {
                if (bits & (1U << row)) {
                    fill_rect(x + (int32_t)(column * scale), y + (int32_t)(row * scale),
                              (int32_t)scale, (int32_t)scale, color);
                }
            }
        }
    }
}

static uint32_t text_width(const char* text, uint32_t scale) {
    uint32_t length = 0;
    while (text[length]) length++;
    return length * 6 * scale;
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
    for (int i = 0; i < window_count; i++) {
        if (window_order[i] == id) {
            for (int j = i; j + 1 < window_count; j++) window_order[j] = window_order[j + 1];
            window_order[window_count - 1] = id;
            break;
        }
    }
    focused_window = id;
}

static void clamp_window(struct window* window) {
    int32_t max_y = (int32_t)screen_height - (int32_t)TASKBAR_HEIGHT - 32;
    if (max_y < 42) max_y = 42;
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
    } else {
        window->width = screen_width > 900 ? 760 : (int32_t)screen_width - 32;
        window->height = screen_height > 620 ? 520 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2;
        window->y = 64;
    }
    if (kind == WINDOW_FILES) {
        set_files_directory("/");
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
    for (int i = 0; i < window_count; i++) {
        if (window_order[i] == id) {
            for (int j = i; j + 1 < window_count; j++) window_order[j] = window_order[j + 1];
            window_count--;
            break;
        }
    }
    focused_window = window_count ? window_order[window_count - 1] : -1;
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
}

static void draw_desktop_icons(void) {
    draw_pixel_icon(icon_files, 32, 70, 2);
    draw_icon_label("FILES", 48, 105);
    draw_pixel_icon(icon_system, 32, 146, 2);
    draw_icon_label("SYSTEM INFO", 48, 181);
    draw_pixel_icon(icon_calculator, 32, 222, 2);
    draw_icon_label("CALCULATOR", 48, 257);
    draw_pixel_icon(icon_wallpaper, 32, 298, 2);
    draw_icon_label("SETTINGS", 48, 333);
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
    const char (*icons[5])[17] = {
        icon_files, icon_terminal, icon_calculator, icon_system, icon_wallpaper
    };
    for (uint32_t i = 0; i < 5 && app_x + (int32_t)i * 54 + 34 < (int32_t)screen_width - 140; i++) {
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
                      windows[focused_window].kind == WINDOW_SETTINGS);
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
        if (window->kind == WINDOW_WELCOME) draw_welcome_window(window);
        else if (window->kind == WINDOW_TERMINAL) draw_terminal_window(window);
        else if (window->kind == WINDOW_ABOUT) draw_about_window(window, ticks);
        else if (window->kind == WINDOW_FILES) draw_files_window(window);
        else if (window->kind == WINDOW_SETTINGS) draw_settings_window(window);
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
        for (int i = 0; i < 5; i++) {
            if (point_in_rect(x, y, app_x + i * 54, bar_y, 34, 34)) return 3 + i;
        }
        return -1;
    }

    for (int i = window_count - 1; i >= 0; i--) {
        int id = window_order[i];
        const struct window* window = &windows[id];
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
        } else if (window->kind == WINDOW_FILES) {
            if (point_in_rect(x, y, window->x + 24, window->y + 55, 32, 19)) return 100 + id;
            int32_t list_y = window->y + 110;
            int32_t row = y >= list_y ? (y - list_y) / 20 : -1;
            uint32_t visible_rows = window->height > 150 ?
                                   (uint32_t)(window->height - 165) / 20 : 1;
            if (row >= 0 && (uint32_t)row < visible_rows && row < file_entry_count) {
                return 70 + row;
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

    if (point_in_rect(x, y, window->x + window->width - 36, window->y + 8, 28, 30)) {
        close_window(id);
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
    }
}

static void handle_click(int32_t x, int32_t y) {
    for (int i = window_count - 1; i >= 0; i--) {
        int id = window_order[i];
        struct window* window = &windows[id];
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
        return;
    }

    if (point_in_rect(x, y, 10, 64, 100, 68)) launch_app("FM", "files");
    else if (point_in_rect(x, y, 10, 140, 112, 68)) launch_app("ABOUT", "about");
    else if (point_in_rect(x, y, 10, 216, 112, 68)) launch_app("CALC", "calculator");
    else if (point_in_rect(x, y, 10, 292, 112, 68)) open_window(WINDOW_SETTINGS);
}

static void handle_mouse_event(const struct might_input_event* event) {
    int32_t old_x = cursor_x;
    int32_t old_y = cursor_y;
    int old_hover = hover_target_at(old_x, old_y);
    cursor_x += event->dx;
    cursor_y += event->dy;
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
    if (!left) dragging_window = -1;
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
    might_set_wallpaper("/SYS/WALLPAPERS/NEWYORK.BMP");
    open_window(WINDOW_WELCOME);
    might_print("[WM] Interactive Ring 3 desktop started\n");

    uint32_t last_second = UINT32_MAX;
    uint32_t last_frame_tick = UINT32_MAX;
    int blit_error_reported = 0;
    for (;;) {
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
        if (second != last_second) desktop_dirty = 1;
        if (ticks != last_frame_tick && desktop_dirty) {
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
        might_yield();
    }
}
