#include "../lib/libmight.h"

#define WM_MAX_WIDTH 1366
#define WM_MAX_HEIGHT 768
#define MAX_WINDOWS 8
#define TERMINAL_HISTORY_LINES 128
#define TERMINAL_LINE_LENGTH 128
#define WINDOW_TITLEBAR_HEIGHT 44
#define TASKBAR_HEIGHT 54

#define COLOR_WINDOW      0x111B2C
#define COLOR_TITLEBAR    0x1B2940
#define COLOR_PANEL       0x101827
#define COLOR_TEXT        0xE8EEF8
#define COLOR_MUTED       0x93A4BC
#define COLOR_BLUE        0x61AFEF
#define COLOR_GREEN       0x72D6A0
#define COLOR_BORDER      0x2A3A54

enum window_kind {
    WINDOW_WELCOME,
    WINDOW_TERMINAL,
    WINDOW_SYSTEM
};

struct window {
    uint32_t kind;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint8_t visible;
};

static uint32_t framebuffer[WM_MAX_WIDTH * WM_MAX_HEIGHT];
static uint32_t screen_width;
static uint32_t screen_height;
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

static char terminal_lines[TERMINAL_HISTORY_LINES][TERMINAL_LINE_LENGTH];
static uint32_t terminal_line_start;
static uint32_t terminal_line_count = 1;
static uint32_t terminal_column;
static uint32_t terminal_scroll;
static char terminal_input[128];
static uint32_t terminal_input_length;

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
        uint32_t* pixels = &framebuffer[(uint32_t)row * screen_width + (uint32_t)x];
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

static void draw_folder_icon(int32_t x, int32_t y, const char* label) {
    fill_rect(x + 3, y, 20, 7, 0xE8B75A);
    fill_rect(x, y + 5, 28, 19, 0xE8B75A);
    fill_rect(x + 2, y + 8, 24, 13, 0xF5CC78);
    draw_text(label, x - 8, y + 30, COLOR_TEXT, 1);
}

static void draw_file_icon(int32_t x, int32_t y, const char* label, uint32_t accent) {
    fill_rect(x + 4, y, 20, 25, 0xDCE5F2);
    fill_rect(x + 8, y + 7, 12, 2, accent);
    fill_rect(x + 8, y + 12, 12, 2, 0xA9B7CA);
    fill_rect(x + 8, y + 17, 9, 2, 0xA9B7CA);
    draw_text(label, x - 8, y + 31, COLOR_TEXT, 1);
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
    } else {
        window->width = screen_width > 600 ? 420 : (int32_t)screen_width - 32;
        window->height = screen_height > 450 ? 310 : (int32_t)screen_height - 150;
        window->x = ((int32_t)screen_width - window->width) / 2 + 35;
        window->y = 105;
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
    fill_rect(x + 9, y + 10, width, height, 0x080D17);
    fill_rect(x, y, width, height, COLOR_WINDOW);
    outline_rect(x, y, width, height, COLOR_BORDER);
    fill_rect(x + 1, y + 1, width - 2, WINDOW_TITLEBAR_HEIGHT, COLOR_TITLEBAR);
    draw_circle(x + 20, y + 22, 7, COLOR_BLUE);
    fill_rect(x + 18, y + 19, 5, 6, COLOR_TEXT);
    draw_text(title, x + 36, y + 18, COLOR_TEXT, 1);
    fill_rect(x + width - 74, y + 20, 10, 2, COLOR_MUTED);
    outline_rect(x + width - 54, y + 15, 10, 10, COLOR_MUTED);
    draw_text("X", x + width - 27, y + 17, 0xF07D86, 1);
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
    const uint32_t accents[3] = {0xE8B75A, COLOR_GREEN, COLOR_BLUE};
    for (uint32_t i = 0; i < 3; i++) {
        int32_t card_x, card_y, card_width, card_height;
        get_welcome_card_rect(window, i, &card_x, &card_y, &card_width, &card_height);
        fill_rect(card_x, card_y, card_width, card_height, 0x19263A);
        outline_rect(card_x, card_y, card_width, card_height, COLOR_BORDER);
        fill_rect(card_x + 14, card_y + 14, 25, 25, accents[i]);
        fill_rect(card_x + 19, card_y + 21, 15, 2, COLOR_WINDOW);
        fill_rect(card_x + 19, card_y + 26, 11, 2, COLOR_WINDOW);
        draw_text(titles[i], card_x + 14, card_y + 51, COLOR_TEXT, 1);
        draw_text(details[i], card_x + 14, card_y + 70, COLOR_MUTED, 1);
    }

    int32_t side_x = window->x + window->width - 205;
    int32_t side_y = window->y + 70;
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

static void draw_terminal_window(const struct window* window, uint32_t ticks) {
    paint_window_frame(window, "TERMINAL");
    int32_t x = window->x + 18;
    int32_t y = window->y + 58;
    int32_t bottom = window->y + window->height - 52;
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

    int32_t prompt_y = window->y + window->height - 38;
    fill_rect(window->x + 12, prompt_y - 7, window->width - 24, 1, COLOR_BORDER);
    draw_text("> ", x, prompt_y, COLOR_BLUE, 1);
    uint32_t available = window->width > 70 ? (uint32_t)(window->width - 70) / 6 : 1;
    uint32_t first = terminal_input_length > available ? terminal_input_length - available : 0;
    draw_text(terminal_input + first, x + 12, prompt_y, COLOR_TEXT, 1);
    if ((ticks / 15) & 1) {
        int32_t cursor = x + 12 + (int32_t)(terminal_input_length - first) * 6;
        fill_rect(cursor, prompt_y, 2, 8, COLOR_BLUE);
    }
    if (terminal_scroll) draw_text("PAGE UP/DOWN TO SCROLL", window->x + window->width - 170,
                                   window->y + 18, COLOR_MUTED, 1);
}

static void draw_system_window(const struct window* window) {
    paint_window_frame(window, "SYSTEM");
    int32_t x = window->x + 28;
    int32_t y = window->y + 70;
    draw_text("MIGHT OS SYSTEM", x, y, COLOR_BLUE, 2);
    draw_text("ARCHITECTURE", x, y + 45, COLOR_MUTED, 1);
    draw_text("X86-64  /  RING 3", x, y + 60, COLOR_TEXT, 1);
    draw_text("MEMORY", x, y + 92, COLOR_MUTED, 1);
    draw_text("ISOLATED ADDRESS SPACES", x, y + 107, COLOR_TEXT, 1);
    draw_text("FILESYSTEM", x, y + 139, COLOR_MUTED, 1);
    draw_text("MIGHT FS", x, y + 154, COLOR_TEXT, 1);
    draw_text("INPUT", x, y + 186, COLOR_MUTED, 1);
    draw_text("PS/2 KEYBOARD AND MOUSE", x, y + 201, COLOR_TEXT, 1);
}

static void draw_desktop_icons(void) {
    draw_folder_icon(30, 78, "FILES");
    draw_file_icon(31, 150, "NETWORK", COLOR_BLUE);
    draw_file_icon(31, 222, "SYSTEM", COLOR_GREEN);
}

static void draw_top_panel(uint32_t ticks) {
    fill_rect(0, 0, (int32_t)screen_width, 42, 0xE0101827);
    fill_rect(0, 41, (int32_t)screen_width, 1, COLOR_BORDER);
    fill_rect(18, 12, 18, 18, COLOR_BLUE);
    fill_rect(22, 16, 3, 10, COLOR_TEXT);
    fill_rect(29, 16, 3, 10, COLOR_TEXT);
    draw_text("MIGHT OS", 48, 16, COLOR_TEXT, 1);

    uint32_t seconds = ticks / 30;
    char clock[24] = "UPTIME 00:00:00";
    clock[7] = (char)('0' + (seconds / 36000) % 10);
    clock[8] = (char)('0' + (seconds / 3600) % 10);
    clock[10] = (char)('0' + (seconds / 600) % 6);
    clock[11] = (char)('0' + (seconds / 60) % 10);
    clock[13] = (char)('0' + (seconds % 60) / 10);
    clock[14] = (char)('0' + seconds % 10);
    draw_text(clock, (int32_t)screen_width - (int32_t)text_width(clock, 1) - 20,
              17, COLOR_MUTED, 1);
}

static uint32_t taskbar_y(void) {
    uint32_t height = screen_height < 620 ? 46 : TASKBAR_HEIGHT;
    return screen_height - height;
}

static void draw_taskbar(uint32_t ticks) {
    uint32_t y = taskbar_y();
    uint32_t height = screen_height - y;
    fill_rect(0, (int32_t)y, (int32_t)screen_width, (int32_t)height, COLOR_PANEL);
    fill_rect(0, (int32_t)y, (int32_t)screen_width, 1, COLOR_BORDER);

    fill_rect(14, (int32_t)y + 10, 34, 34, 0x22334D);
    fill_rect(23, (int32_t)y + 18, 16, 3, COLOR_BLUE);
    fill_rect(23, (int32_t)y + 24, 16, 3, COLOR_TEXT);
    fill_rect(23, (int32_t)y + 30, 16, 3, COLOR_BLUE);

    int32_t search_x = 58;
    int32_t search_width = screen_width > 700 ? 210 : (int32_t)screen_width / 3;
    fill_rect(search_x, (int32_t)y + 10, search_width, 34, 0x1A2639);
    outline_rect(search_x, (int32_t)y + 10, search_width, 34, COLOR_BORDER);
    draw_circle(search_x + 17, (int32_t)y + 26, 5, COLOR_MUTED);
    fill_rect(search_x + 21, (int32_t)y + 30, 5, 2, COLOR_MUTED);
    draw_text("SEARCH", search_x + 34, (int32_t)y + 23, COLOR_MUTED, 1);

    int32_t app_x = search_x + search_width + 22;
    const uint32_t colors[3] = {0xE8B75A, COLOR_GREEN, COLOR_BLUE};
    for (uint32_t i = 0; i < 3 && app_x + (int32_t)i * 54 + 34 < (int32_t)screen_width - 140; i++) {
        int32_t ix = app_x + (int32_t)i * 54;
        fill_rect(ix, (int32_t)y + 10, 34, 34, 0x1A2639);
        fill_rect(ix + 9, (int32_t)y + 18, 16, 16, colors[i]);
        if (i == 0) fill_rect(ix + 11, (int32_t)y + 16, 8, 4, colors[i]);
    }

    fill_rect((int32_t)screen_width - 124, (int32_t)y + 12, 1, (int32_t)height - 24, COLOR_BORDER);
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

static void draw_cursor(void) {
    static const uint16_t shape[16] = {
        0x8000,0xC000,0xE000,0xF000,0xF800,0xFC00,0xFE00,0xFF00,
        0xFF80,0xFC00,0xCC00,0x8600,0x0600,0x0300,0x0300,0x0000
    };
    for (int32_t row = 0; row < 16; row++) {
        int32_t last = -1;
        for (int32_t col = 0; col < 16; col++) {
            if (shape[row] & (0x8000 >> col)) last = col;
        }
        if (last >= 0) {
            fill_rect(cursor_x, cursor_y + row, last + 1, 1, 0x050914);
            for (int32_t col = 0; col <= last; col++) {
                if (shape[row] & (0x8000 >> col)) fill_rect(cursor_x + col, cursor_y + row, 1, 1, COLOR_TEXT);
            }
        }
    }
}

static void draw_desktop(uint32_t ticks) {
    draw_wallpaper();
    draw_desktop_icons();
    for (int i = 0; i < window_count; i++) {
        struct window* window = &windows[window_order[i]];
        if (window->kind == WINDOW_WELCOME) draw_welcome_window(window);
        else if (window->kind == WINDOW_TERMINAL) draw_terminal_window(window, ticks);
        else draw_system_window(window);
    }
    draw_top_panel(ticks);
    draw_taskbar(ticks);
    draw_cursor();
}

static int point_in_rect(int32_t x, int32_t y, int32_t rx, int32_t ry, int32_t width, int32_t height) {
    return x >= rx && y >= ry && x < rx + width && y < ry + height;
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
    might_spawn(name);
}

static void launch_app_with_args(const char* name, const char* arguments, const char* command) {
    open_window(WINDOW_TERMINAL);
    if (command) {
        terminal_write("> ");
        terminal_write(command);
        terminal_write("\n");
    }
    terminal_write("Launching ");
    terminal_write(name);
    terminal_write("...\n");
    might_spawn_with_args(name, arguments);
}

static void terminal_command(const char* command) {
    if (!*command) return;

    if (might_strcmp(command, "ls") == 0 || might_strcmp(command, "files") == 0) {
        launch_app("LS", command);
    } else if (might_strcmp(command, "calc") == 0 || might_strcmp(command, "calculator") == 0) {
        launch_app("CALC", command);
    } else if (might_strcmp(command, "fetch") == 0 || might_strcmp(command, "network") == 0) {
        launch_app("FETCH", command);
    } else if (might_strcmp(command, "help") == 0) {
        terminal_write("Commands: ls, calc, fetch, RUN <name>, help, clear, info\n");
    } else if (might_strcmp(command, "clear") == 0) {
        terminal_clear();
    } else if (might_strcmp(command, "info") == 0) {
        terminal_write("MIGHT OS 64-BIT USER DESKTOP\n");
        terminal_write("WINDOW MANAGER AND TERMINAL RUN IN RING 3\n");
    } else if ((command[0] == 'r' || command[0] == 'R') &&
               (command[1] == 'u' || command[1] == 'U') &&
               (command[2] == 'n' || command[2] == 'N') && command[3] == ' ') {
        const char* name = command + 4;
        while (*name == ' ') name++;
        if (*name) launch_app_with_args("RUN", name, command);
        else terminal_write("Usage: RUN <name>\n");
    } else {
        terminal_write("Command not found: ");
        terminal_write(command);
        terminal_write("\n");
    }
}

static void handle_terminal_key(int32_t code) {
    if (code == MIGHT_KEY_BACKSPACE) {
        if (terminal_input_length) terminal_input[--terminal_input_length] = '\0';
        return;
    }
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
    if (code == MIGHT_KEY_ENTER) {
        terminal_write("> ");
        terminal_write(terminal_input);
        terminal_write("\n");
        terminal_input[terminal_input_length] = '\0';
        terminal_command(terminal_input);
        terminal_input_length = 0;
        terminal_input[0] = '\0';
        return;
    }
    if (code >= 32 && code <= 126 && terminal_input_length < sizeof(terminal_input) - 1) {
        terminal_input[terminal_input_length++] = (char)code;
        terminal_input[terminal_input_length] = '\0';
    }
}

static void open_terminal(void) {
    open_window(WINDOW_TERMINAL);
}

static void activate_welcome_card(const struct window* window, uint32_t card) {
    if (card == 0) launch_app("LS", "ls");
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
        if (point_in_rect(x, y, app_x, (int32_t)taskbar_y() + 10, 34, 34)) launch_app("LS", "ls");
        else if (point_in_rect(x, y, app_x + 54, (int32_t)taskbar_y() + 10, 34, 34)) open_terminal();
        else if (point_in_rect(x, y, app_x + 108, (int32_t)taskbar_y() + 10, 34, 34)) launch_app("CALC", "calc");
        return;
    }

    if (point_in_rect(x, y, 10, 70, 64, 68)) launch_app("LS", "ls");
    else if (point_in_rect(x, y, 10, 142, 90, 68)) launch_app("FETCH", "fetch");
    else if (point_in_rect(x, y, 10, 214, 80, 68)) open_window(WINDOW_SYSTEM);
}

static void handle_mouse_event(const struct might_input_event* event) {
    cursor_x += event->dx;
    cursor_y += event->dy;
    if (cursor_x < 0) cursor_x = 0;
    if (cursor_y < 42) cursor_y = 42;
    if (cursor_x >= (int32_t)screen_width) cursor_x = (int32_t)screen_width - 1;
    if (cursor_y >= (int32_t)screen_height) cursor_y = (int32_t)screen_height - 1;

    uint32_t left = event->buttons & 1;
    if (left && !previous_mouse_buttons) handle_click(cursor_x, cursor_y);
    if (left && dragging_window >= 0) {
        windows[dragging_window].x = cursor_x - drag_offset_x;
        windows[dragging_window].y = cursor_y - drag_offset_y;
        clamp_window(&windows[dragging_window]);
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
        cursor_x += (code == MIGHT_KEY_LEFT) ? -14 : (code == MIGHT_KEY_RIGHT) ? 14 : 0;
        cursor_y += (code == MIGHT_KEY_UP) ? -14 : (code == MIGHT_KEY_DOWN) ? 14 : 0;
        if (cursor_x < 0) cursor_x = 0;
        if (cursor_y < 42) cursor_y = 42;
        if (cursor_x >= (int32_t)screen_width) cursor_x = (int32_t)screen_width - 1;
        if (cursor_y >= (int32_t)screen_height) cursor_y = (int32_t)screen_height - 1;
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
    open_window(WINDOW_WELCOME);
    might_print("[WM] Interactive Ring 3 desktop started\n");

    uint32_t last_second = UINT32_MAX;
    int blit_error_reported = 0;
    for (;;) {
        int dirty = 0;
        for (int i = 0; i < 64 && might_poll_input(&input_event) > 0; i++) {
            if (input_event.type == MIGHT_INPUT_MOUSE) handle_mouse_event(&input_event);
            else if (input_event.type == MIGHT_INPUT_KEYBOARD) handle_keyboard_event(&input_event);
            dirty = 1;
        }

        collect_stdout();
        uint32_t ticks = might_get_ticks();
        uint32_t second = ticks / 30;
        if (dirty || second != last_second) {
            draw_desktop(ticks);
            if (might_blit_framebuffer(framebuffer, screen_width, screen_height) < 0 && !blit_error_reported) {
                might_print("[WM] Framebuffer blit rejected\n");
                blit_error_reported = 1;
            }
            last_second = second;
        }
        might_yield();
    }
}
