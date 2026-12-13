#include "../user/lib/libmight.h"

#define BROWSER_URL_PATH "/SYS/BROWSER.URL"
#define BROWSER_URL_CAPACITY 256

int main(int argc, char** argv) {
    const char* url = argc > 1 && argv && argv[1] && argv[1][0] ?
                      argv[1] : "http://example.com/";
    uint32_t length = 0;
    while (url[length] && length + 1 < BROWSER_URL_CAPACITY) length++;
    if (url[length]) {
        might_print("Browser: URL is too long.\n");
        return 1;
    }

    if (might_write_file_sized(BROWSER_URL_PATH, url, length,
                               MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE) < 0) {
        might_print("Browser: unable to pass the URL to the Window Manager.\n");
        return 1;
    }
    if (might_request_desktop(MIGHT_DESKTOP_BROWSER) < 0) {
        might_print("Browser: unable to open a Window Manager browser window.\n");
        return 1;
    }
    return 0;
}
