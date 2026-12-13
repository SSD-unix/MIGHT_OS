#include "../lib/socket.h"

#define WGET_URL_CAPACITY 256
#define WGET_PATH_CAPACITY 256
#define WGET_ARGUMENT_CAPACITY 640
#define WGET_HOST_CAPACITY 128
#define WGET_HEADER_CAPACITY 4096
#define WGET_IO_CAPACITY MIGHT_NET_RPC_DATA_CAPACITY
#define WGET_TIMEOUT_TICKS (30U * 30U)

enum chunk_state {
    CHUNK_SIZE,
    CHUNK_DATA,
    CHUNK_DATA_CR,
    CHUNK_DATA_LF,
    CHUNK_TRAILER,
    CHUNK_FINISHED,
    CHUNK_INVALID
};

struct chunk_decoder {
    enum chunk_state state;
    char line[32];
    uint32_t line_length;
    uint32_t remaining;
};

static int text_equal_ci(const char* left, const char* right) {
    while (*left && *right) {
        char a = *left++;
        char b = *right++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == '\0' && *right == '\0';
}

static int text_starts_ci(const char* text, const char* prefix) {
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
    uint32_t length = 0;
    if (!destination || !capacity || !source) return 0;
    while (source[length]) {
        if (length + 1 >= capacity) return 0;
        destination[length] = source[length];
        length++;
    }
    destination[length] = '\0';
    return 1;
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

static int append_number(char* destination, uint32_t capacity, uint32_t* length,
                         uint32_t value) {
    char digits[10];
    uint32_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value && count < sizeof(digits));
    while (count) {
        char digit[2] = {digits[--count], '\0'};
        if (!append_text(destination, capacity, length, digit)) return 0;
    }
    return 1;
}

static int parse_url(const char* url, char host[WGET_HOST_CAPACITY],
                     char path[WGET_URL_CAPACITY], uint16_t* port) {
    if (!text_starts_ci(url, "http://")) return 0;
    const char* authority = url + 7;
    uint32_t authority_length = 0;
    while (authority[authority_length] && authority[authority_length] != '/' &&
           authority[authority_length] != '?' && authority[authority_length] != '#') {
        authority_length++;
    }
    if (!authority_length) return 0;

    uint32_t host_length = 0;
    uint32_t port_value = 80;
    int reading_port = 0;
    for (uint32_t i = 0; i < authority_length; i++) {
        char character = authority[i];
        if (character == ':') {
            if (reading_port || !host_length) return 0;
            reading_port = 1;
            port_value = 0;
            continue;
        }
        if (reading_port) {
            if (character < '0' || character > '9') return 0;
            port_value = port_value * 10U + (uint32_t)(character - '0');
            if (port_value > 65535U) return 0;
        } else {
            if (host_length + 1 >= WGET_HOST_CAPACITY) return 0;
            host[host_length++] = character;
        }
    }
    if (!host_length || !port_value) return 0;
    host[host_length] = '\0';
    *port = (uint16_t)port_value;

    const char* path_start = authority + authority_length;
    if (*path_start == '/') {
        uint32_t length = 0;
        while (path_start[length] && path_start[length] != '#') {
            if (length + 1 >= WGET_URL_CAPACITY) return 0;
            path[length] = path_start[length];
            length++;
        }
        path[length] = '\0';
    } else if (*path_start == '?') {
        if (!copy_text(path, WGET_URL_CAPACITY, "/")) return 0;
        uint32_t length = 1;
        if (!append_text(path, WGET_URL_CAPACITY, &length, path_start)) return 0;
    } else {
        if (!copy_text(path, WGET_URL_CAPACITY, "/")) return 0;
    }
    return 1;
}

static int normalize_path(const char* cwd, const char* path,
                          char output[WGET_PATH_CAPACITY]) {
    char combined[WGET_PATH_CAPACITY * 2];
    uint32_t combined_length = 0;
    if (!path || !path[0] || !cwd || cwd[0] != '/') return 0;
    if (path[0] == '/') {
        if (!copy_text(combined, sizeof(combined), path)) return 0;
    } else {
        if (!append_text(combined, sizeof(combined), &combined_length, cwd) ||
            (combined_length > 1 &&
             !append_text(combined, sizeof(combined), &combined_length, "/")) ||
            !append_text(combined, sizeof(combined), &combined_length, path)) {
            return 0;
        }
    }

    uint32_t output_length = 1;
    output[0] = '/';
    output[1] = '\0';
    uint32_t index = 0;
    while (combined[index]) {
        while (combined[index] == '/') index++;
        if (!combined[index]) break;
        uint32_t start = index;
        while (combined[index] && combined[index] != '/') index++;
        uint32_t component_length = index - start;
        if (component_length == 1 && combined[start] == '.') continue;
        if (component_length == 2 && combined[start] == '.' &&
            combined[start + 1] == '.') {
            if (output_length > 1) {
                while (output_length > 1 && output[output_length - 1] != '/') {
                    output_length--;
                }
                if (output_length > 1) output_length--;
                output[output_length] = '\0';
            }
            continue;
        }
        if (component_length > 15 ||
            output_length + component_length + (output_length > 1 ? 1U : 0U) >=
                WGET_PATH_CAPACITY) {
            return 0;
        }
        if (output_length > 1) output[output_length++] = '/';
        for (uint32_t i = 0; i < component_length; i++) {
            output[output_length++] = combined[start + i];
        }
        output[output_length] = '\0';
    }
    return 1;
}

static int ensure_directory(const char* directory) {
    struct might_file_entry info;
    if (might_get_file_info(directory, &info) == 0) return info.type == 2;
    if (might_mkdir(directory) == 0) return 1;
    return might_get_file_info(directory, &info) == 0 && info.type == 2;
}

static int get_url_filename(const char* url, char filename[16]) {
    char host[WGET_HOST_CAPACITY];
    char path[WGET_URL_CAPACITY];
    uint16_t port;
    if (!parse_url(url, host, path, &port)) return 0;
    uint32_t end = 0;
    while (path[end] && path[end] != '?') end++;
    uint32_t start = end;
    while (start && path[start - 1] != '/') start--;
    const char* name = "index.html";
    if (start < end) name = path + start;
    char safe_name[16];
    uint32_t name_length = 0;
    for (uint32_t i = 0; name[i] && name_length < 15; i++) {
        char character = name[i];
        if ((character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '.' || character == '_' || character == '-') {
            safe_name[name_length++] = character;
        } else {
            safe_name[name_length++] = '_';
        }
    }
    safe_name[name_length] = '\0';
    if (!name_length || text_equal_ci(safe_name, ".") ||
        text_equal_ci(safe_name, "..")) {
        if (!copy_text(safe_name, sizeof(safe_name), "download")) return 0;
    }
    return copy_text(filename, 16, safe_name);
}

static int join_path(const char* directory, const char* filename,
                     char output[WGET_PATH_CAPACITY]) {
    if (!directory || !directory[0] || !filename || !filename[0]) return 0;
    uint32_t length = 0;
    if (!append_text(output, WGET_PATH_CAPACITY, &length, directory)) return 0;
    if (length > 1 && output[length - 1] == '/') length--;
    if (output[length - 1] != '/' &&
        !append_text(output, WGET_PATH_CAPACITY, &length, "/")) return 0;
    return append_text(output, WGET_PATH_CAPACITY, &length, filename);
}

static int valid_output_path(const char* path) {
    if (!path || path[0] != '/') return 0;
    uint32_t component_length = 0;
    uint32_t component_start = 1;
    for (uint32_t i = component_start; ; i++) {
        char character = path[i];
        if (character == '/' || character == '\0') {
            if (!component_length || component_length > 15) return 0;
            if ((component_length == 1 && path[i - 1] == '.') ||
                (component_length == 2 && path[i - 2] == '.' && path[i - 1] == '.')) {
                return 0;
            }
            if (character == '\0') break;
            component_start = i + 1;
            component_length = 0;
        } else {
            component_length++;
        }
    }
    return 1;
}

static int normalize_url(const char* input, char output[WGET_URL_CAPACITY]) {
    if (text_starts_ci(input, "http://") || text_starts_ci(input, "https://")) {
        return copy_text(output, WGET_URL_CAPACITY, input);
    }
    uint32_t length = 0;
    return append_text(output, WGET_URL_CAPACITY, &length, "http://") &&
           append_text(output, WGET_URL_CAPACITY, &length, input);
}

static char* next_argument(char** input) {
    while (**input == ' ' || **input == '\t') (*input)++;
    if (!**input) return 0;
    char* argument = *input;
    while (**input && **input != ' ' && **input != '\t') (*input)++;
    if (**input) *(*input)++ = '\0';
    return argument;
}

static int is_directory(const char* path) {
    struct might_file_entry info;
    return might_get_file_info(path, &info) == 0 && info.type == 2;
}

static int choose_output_path(const char* url, const char* cwd,
                              const char* directory, const char* output_option,
                              const char* positional_output,
                              char output[WGET_PATH_CAPACITY]) {
    char filename[16];
    if (!get_url_filename(url, filename)) return 0;
    if (output_option || positional_output) {
        const char* requested = output_option ? output_option : positional_output;
        char resolved[WGET_PATH_CAPACITY];
        if (!normalize_path(cwd, requested, resolved)) return 0;
        if (is_directory(resolved)) {
            if (!ensure_directory(resolved)) return 0;
            return join_path(resolved, filename, output);
        }
        return copy_text(output, WGET_PATH_CAPACITY, resolved);
    }

    char resolved_directory[WGET_PATH_CAPACITY];
    if (!normalize_path(cwd, directory ? directory : cwd, resolved_directory) ||
        !ensure_directory(resolved_directory)) {
        return 0;
    }
    return join_path(resolved_directory, filename, output);
}

static int write_file_chunk(const char* output, const uint8_t* data, uint32_t length,
                            int* created) {
    uint32_t flags = *created ? MIGHT_WRITE_APPEND :
                     MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE;
    if (might_write_file_sized(output, data, length, flags) < 0) return 0;
    *created = 1;
    return 1;
}

static int parse_status_and_headers(char* headers, uint32_t length, int* status,
                                    int* chunked, char location[WGET_URL_CAPACITY]) {
    uint32_t first_line_end = 0;
    while (first_line_end + 1 < length &&
           !(headers[first_line_end] == '\r' && headers[first_line_end + 1] == '\n')) {
        first_line_end++;
    }
    uint32_t space = 0;
    while (space < first_line_end && headers[space] != ' ') space++;
    if (space + 3 >= first_line_end) return 0;
    *status = 0;
    for (uint32_t i = 1; i <= 3; i++) {
        if (headers[space + i] < '0' || headers[space + i] > '9') return 0;
        *status = *status * 10 + headers[space + i] - '0';
    }
    *chunked = 0;
    location[0] = '\0';

    uint32_t line = first_line_end + 2;
    while (line + 1 < length) {
        uint32_t end = line;
        while (end + 1 < length &&
               !(headers[end] == '\r' && headers[end + 1] == '\n')) end++;
        if (end == line) break;
        uint32_t colon = line;
        while (colon < end && headers[colon] != ':') colon++;
        if (colon < end) {
            headers[end] = '\0';
            headers[colon] = '\0';
            char* value = &headers[colon + 1];
            while (*value == ' ' || *value == '\t') value++;
            if (text_equal_ci(headers + line, "transfer-encoding") &&
                text_starts_ci(value, "chunked")) {
                *chunked = 1;
            } else if (text_equal_ci(headers + line, "location")) {
                if (!copy_text(location, WGET_URL_CAPACITY, value)) return 0;
            }
            headers[colon] = ':';
            headers[end] = '\r';
        }
        line = end + 2;
    }
    return 1;
}

static int write_chunked_body(struct chunk_decoder* decoder, const char* output,
                              const uint8_t* data, uint32_t length, int* created) {
    uint32_t offset = 0;
    while (offset < length && decoder->state != CHUNK_FINISHED) {
        if (decoder->state == CHUNK_SIZE) {
            char character = (char)data[offset++];
            if (character == '\r') continue;
            if (character != '\n') {
                if (decoder->line_length + 1 >= sizeof(decoder->line)) {
                    decoder->state = CHUNK_INVALID;
                    break;
                }
                decoder->line[decoder->line_length++] = character;
                continue;
            }
            decoder->line[decoder->line_length] = '\0';
            uint32_t chunk_length = 0;
            uint32_t digits = 0;
            for (uint32_t i = 0; decoder->line[i] && decoder->line[i] != ';'; i++) {
                char digit = decoder->line[i];
                uint32_t value;
                if (digit >= '0' && digit <= '9') value = (uint32_t)(digit - '0');
                else if (digit >= 'a' && digit <= 'f') value = (uint32_t)(digit - 'a' + 10);
                else if (digit >= 'A' && digit <= 'F') value = (uint32_t)(digit - 'A' + 10);
                else {
                    decoder->state = CHUNK_INVALID;
                    break;
                }
                if (chunk_length > (UINT32_MAX - value) / 16U) {
                    decoder->state = CHUNK_INVALID;
                    break;
                }
                chunk_length = chunk_length * 16U + value;
                digits++;
            }
            if (!digits && decoder->state != CHUNK_INVALID) decoder->state = CHUNK_INVALID;
            decoder->line_length = 0;
            decoder->remaining = chunk_length;
            if (decoder->state != CHUNK_INVALID) {
                decoder->state = chunk_length ? CHUNK_DATA : CHUNK_TRAILER;
            }
        } else if (decoder->state == CHUNK_DATA) {
            uint32_t amount = length - offset;
            if (amount > decoder->remaining) amount = decoder->remaining;
            if (!write_file_chunk(output, data + offset, amount, created)) return 0;
            offset += amount;
            decoder->remaining -= amount;
            if (!decoder->remaining) decoder->state = CHUNK_DATA_CR;
        } else if (decoder->state == CHUNK_DATA_CR) {
            if (data[offset++] != '\r') decoder->state = CHUNK_INVALID;
            else decoder->state = CHUNK_DATA_LF;
        } else if (decoder->state == CHUNK_DATA_LF) {
            if (data[offset++] != '\n') decoder->state = CHUNK_INVALID;
            else decoder->state = CHUNK_SIZE;
        } else if (decoder->state == CHUNK_TRAILER) {
            char character = (char)data[offset++];
            if (character == '\r') continue;
            if (character == '\n') {
                if (!decoder->line_length) decoder->state = CHUNK_FINISHED;
                decoder->line_length = 0;
            } else if (decoder->line_length + 1 < sizeof(decoder->line)) {
                decoder->line[decoder->line_length++] = character;
            } else {
                decoder->state = CHUNK_INVALID;
            }
        }
    }
    return decoder->state != CHUNK_INVALID;
}

static int resolve_redirect(const char* location, const char* host, uint16_t port,
                            const char current_path[WGET_URL_CAPACITY],
                            char output[WGET_URL_CAPACITY]) {
    if (text_starts_ci(location, "http://")) {
        return copy_text(output, WGET_URL_CAPACITY, location);
    }
    if (text_starts_ci(location, "https://")) return 0;
    if (location[0] == '/' && location[1] == '/') {
        uint32_t length = 0;
        return append_text(output, WGET_URL_CAPACITY, &length, "http:") &&
               append_text(output, WGET_URL_CAPACITY, &length, location);
    }

    uint32_t length = 0;
    if (!append_text(output, WGET_URL_CAPACITY, &length, "http://") ||
        !append_text(output, WGET_URL_CAPACITY, &length, host)) return 0;
    if (port != 80) {
        if (!append_text(output, WGET_URL_CAPACITY, &length, ":")) return 0;
        if (!append_number(output, WGET_URL_CAPACITY, &length, port)) return 0;
    }
    if (location[0] == '/') return append_text(output, WGET_URL_CAPACITY, &length, location);
    if (location[0] == '?') {
        uint32_t path_length = 0;
        while (current_path[path_length] && current_path[path_length] != '?') path_length++;
        for (uint32_t i = 0; i < path_length; i++) {
            char character[2] = {current_path[i], '\0'};
            if (!append_text(output, WGET_URL_CAPACITY, &length, character)) return 0;
        }
        return append_text(output, WGET_URL_CAPACITY, &length, location);
    }
    uint32_t directory_end = 0;
    while (current_path[directory_end] && current_path[directory_end] != '?') directory_end++;
    while (directory_end && current_path[directory_end - 1] != '/') directory_end--;
    for (uint32_t i = 0; i < directory_end; i++) {
        char character[2] = {current_path[i], '\0'};
        if (!append_text(output, WGET_URL_CAPACITY, &length, character)) return 0;
    }
    return append_text(output, WGET_URL_CAPACITY, &length, location);
}

static int download_url(const char* url, const char* output, uint32_t redirects) {
    char host[WGET_HOST_CAPACITY];
    char path[WGET_URL_CAPACITY];
    uint16_t port;
    if (!parse_url(url, host, path, &port)) {
        might_print("wget: only valid http:// URLs are supported.\n");
        return 0;
    }

    struct in_addr remote = {0};
    uint32_t started = might_get_ticks();
    int result;
    do {
        result = might_resolve_ipv4(host, &remote);
        if (result == 0) break;
        if (result != MIGHT_SOCKET_WOULD_BLOCK) {
            might_print("wget: host lookup failed.\n");
            return 0;
        }
        if ((uint32_t)(might_get_ticks() - started) >= WGET_TIMEOUT_TICKS) {
            might_print("wget: host lookup timed out.\n");
            return 0;
        }
        might_yield();
    } while (1);

    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr = remote;
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        might_print("wget: unable to create socket.\n");
        return 0;
    }

    started = might_get_ticks();
    do {
        result = connect(fd, (const struct sockaddr*)&address, sizeof(address));
        if (result == 0) break;
        if (result != MIGHT_SOCKET_WOULD_BLOCK) {
            might_print("wget: connection failed.\n");
            close(fd);
            return 0;
        }
        if ((uint32_t)(might_get_ticks() - started) >= WGET_TIMEOUT_TICKS) {
            might_print("wget: connection timed out.\n");
            close(fd);
            return 0;
        }
        might_yield();
    } while (1);

    char request[512];
    uint32_t request_length = 0;
    request[0] = '\0';
    if (!append_text(request, sizeof(request), &request_length, "GET ") ||
        !append_text(request, sizeof(request), &request_length, path) ||
        !append_text(request, sizeof(request), &request_length, " HTTP/1.0\r\nHost: ") ||
        !append_text(request, sizeof(request), &request_length, host) ||
        (port != 80 &&
         (!append_text(request, sizeof(request), &request_length, ":") ||
          !append_number(request, sizeof(request), &request_length, port))) ||
        !append_text(request, sizeof(request), &request_length,
                     "\r\nUser-Agent: MIGHT-WGET/1.0\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n")) {
        might_print("wget: request URL is too long.\n");
        close(fd);
        return 0;
    }
    uint32_t sent = 0;
    started = might_get_ticks();
    while (sent < request_length) {
        result = send(fd, request + sent, request_length - sent, 0);
        if (result > 0) {
            sent += (uint32_t)result;
        } else if (result == MIGHT_SOCKET_WOULD_BLOCK) {
            if ((uint32_t)(might_get_ticks() - started) >= WGET_TIMEOUT_TICKS) {
                might_print("wget: sending request timed out.\n");
                close(fd);
                return 0;
            }
            might_yield();
        } else {
            might_print("wget: failed to send request.\n");
            close(fd);
            return 0;
        }
    }

    char headers[WGET_HEADER_CAPACITY];
    uint32_t header_length = 0;
    int header_done = 0;
    int status = 0;
    int chunked = 0;
    int file_created = 0;
    struct chunk_decoder decoder = {CHUNK_SIZE, {0}, 0, 0};
    started = might_get_ticks();
    uint8_t buffer[WGET_IO_CAPACITY];
    while (1) {
        int received = recv(fd, buffer, sizeof(buffer), 0);
        if (received == MIGHT_SOCKET_WOULD_BLOCK) {
            if ((uint32_t)(might_get_ticks() - started) >= WGET_TIMEOUT_TICKS) {
                might_print("wget: response timed out.\n");
                close(fd);
                if (file_created) might_delete_file(output);
                return 0;
            }
            might_yield();
            continue;
        }
        if (received < 0) {
            might_print("wget: receive failed.\n");
            close(fd);
            if (file_created) might_delete_file(output);
            return 0;
        }
        if (received == 0) break;
        started = might_get_ticks();

        uint32_t offset = 0;
        if (!header_done) {
            while (offset < (uint32_t)received) {
                if (header_length + 1 >= sizeof(headers)) {
                    might_print("wget: response headers are too large.\n");
                    close(fd);
                    return 0;
                }
                headers[header_length++] = (char)buffer[offset++];
                if (header_length >= 4 &&
                    headers[header_length - 4] == '\r' &&
                    headers[header_length - 3] == '\n' &&
                    headers[header_length - 2] == '\r' &&
                    headers[header_length - 1] == '\n') {
                    headers[header_length] = '\0';
                    char location[WGET_URL_CAPACITY];
                    if (!parse_status_and_headers(headers, header_length,
                                                  &status, &chunked, location)) {
                        might_print("wget: malformed HTTP response.\n");
                        close(fd);
                        return 0;
                    }
                    if (status >= 300 && status < 400 && location[0]) {
                        char redirect[WGET_URL_CAPACITY];
                        close(fd);
                        if (redirects >= 3 ||
                            !resolve_redirect(location, host, port, path, redirect)) {
                            might_print("wget: too many or invalid redirects.\n");
                            return 0;
                        }
                        return download_url(redirect, output, redirects + 1);
                    }
                    if (status < 200 || status >= 300) {
                        might_print("wget: server returned HTTP status ");
                        might_print_int(status);
                        might_print(".\n");
                        close(fd);
                        return 0;
                    }
                    header_done = 1;
                    break;
                }
            }
        }

        if (header_done && offset < (uint32_t)received) {
            uint32_t body_length = (uint32_t)received - offset;
            int written = chunked ?
                write_chunked_body(&decoder, output, buffer + offset,
                                   body_length, &file_created) :
                write_file_chunk(output, buffer + offset, body_length, &file_created);
            if (!written) {
                might_print(chunked && decoder.state == CHUNK_INVALID ?
                            "wget: invalid chunked response.\n" :
                            "wget: unable to write destination file.\n");
                close(fd);
                might_delete_file(output);
                return 0;
            }
            if (chunked && decoder.state == CHUNK_FINISHED) break;
            if (chunked && decoder.state == CHUNK_INVALID) {
                might_print("wget: invalid chunked response.\n");
                close(fd);
                might_delete_file(output);
                return 0;
            }
        }
    }
    close(fd);
    if (!header_done) {
        might_print("wget: response ended before HTTP headers completed.\n");
        return 0;
    }
    if (chunked && decoder.state != CHUNK_FINISHED) {
        might_print("wget: incomplete chunked response.\n");
        if (file_created) might_delete_file(output);
        return 0;
    }
    if (!file_created && !write_file_chunk(output, (const uint8_t*)"", 0, &file_created)) {
        might_print("wget: unable to create destination file.\n");
        return 0;
    }
    might_print("Saved to ");
    might_print(output);
    might_print("\n");
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 2 || !argv || !argv[1]) {
        might_print("Usage: wget [-O output] [-P directory] <url> [output-path-or-directory]\n");
        return 1;
    }

    char arguments[WGET_ARGUMENT_CAPACITY];
    if (!copy_text(arguments, sizeof(arguments), argv[1])) {
        might_print("wget: arguments are too long.\n");
        return 1;
    }

    char cwd_input[WGET_PATH_CAPACITY] = "/";
    char directory_input[WGET_PATH_CAPACITY] = {0};
    char output_option[WGET_PATH_CAPACITY] = {0};
    char positional_output[WGET_PATH_CAPACITY] = {0};
    char* url_input = 0;
    char* cursor = arguments;
    char* argument;
    while ((argument = next_argument(&cursor)) != 0) {
        if (text_equal_ci(argument, "--cwd")) {
            char* value = next_argument(&cursor);
            if (!value || !copy_text(cwd_input, sizeof(cwd_input), value)) {
                might_print("wget: --cwd requires a valid directory.\n");
                return 1;
            }
        } else if (text_starts_ci(argument, "--cwd=")) {
            if (!copy_text(cwd_input, sizeof(cwd_input), argument + 6)) {
                might_print("wget: working directory is too long.\n");
                return 1;
            }
        } else if (text_equal_ci(argument, "-O") ||
                   text_equal_ci(argument, "-P")) {
            char* value = next_argument(&cursor);
            char* destination = argument[1] == 'O' || argument[1] == 'o' ?
                                output_option : directory_input;
            uint32_t capacity = argument[1] == 'O' || argument[1] == 'o' ?
                                sizeof(output_option) : sizeof(directory_input);
            if (!value || !copy_text(destination, capacity, value)) {
                might_print(argument[1] == 'O' || argument[1] == 'o' ?
                            "wget: -O requires an output path.\n" :
                            "wget: -P requires a directory path.\n");
                return 1;
            }
        } else if (text_starts_ci(argument, "-O") && argument[2]) {
            if (!copy_text(output_option, sizeof(output_option), argument + 2)) {
                might_print("wget: output path is too long.\n");
                return 1;
            }
        } else if (text_starts_ci(argument, "-P") && argument[2]) {
            if (!copy_text(directory_input, sizeof(directory_input), argument + 2)) {
                might_print("wget: directory path is too long.\n");
                return 1;
            }
        } else if (argument[0] == '-') {
            might_print("wget: unsupported option: ");
            might_print(argument);
            might_print("\n");
            return 1;
        } else if (!url_input) {
            url_input = argument;
        } else if (!positional_output[0]) {
            if (!copy_text(positional_output, sizeof(positional_output), argument)) {
                might_print("wget: output path is too long.\n");
                return 1;
            }
        } else {
            might_print("wget: too many arguments.\n");
            return 1;
        }
    }
    if (!url_input || (output_option[0] && positional_output[0])) {
        might_print("Usage: wget [-O output] [-P directory] <url> [output-path-or-directory]\n");
        return 1;
    }

    char cwd[WGET_PATH_CAPACITY];
    char url[WGET_URL_CAPACITY];
    if (!normalize_path("/", cwd_input, cwd) || !is_directory(cwd)) {
        might_print("wget: working directory does not exist.\n");
        return 1;
    }
    if (!normalize_url(url_input, url)) {
        might_print("wget: URL is too long.\n");
        return 1;
    }

    char output_path[WGET_PATH_CAPACITY];
    if (!choose_output_path(url, cwd,
                            directory_input[0] ? directory_input : cwd,
                            output_option[0] ? output_option : 0,
                            positional_output[0] ? positional_output : 0,
                            output_path)) {
        might_print("wget: unable to derive a filename or resolve the output path.\n");
        return 1;
    }
    if (!valid_output_path(output_path)) {
        might_print("wget: output path has an invalid or overlong component.\n");
        return 1;
    }
    return download_url(url, output_path, 0) ? 0 : 1;
}
