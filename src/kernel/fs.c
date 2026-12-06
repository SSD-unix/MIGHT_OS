#include "fs.h"
#include "../drivers/ata.h"
#include "../drivers/screen.h"
#include "utils.h"

extern void kprint(const char* str);
extern void kprint_int(int n);

#define FS_MAX_LBA 65536
static uint8_t lba_bitmap[FS_MAX_LBA];
static uint32_t write_lba_list[FS_MAX_LBA];
static int lba_bitmap_valid;
static int read_cache_valid;
static int read_cache_inode_id;
static uint32_t read_cache_sector_index;
static uint32_t read_cache_lba;

static void memory_set(void* dest, uint8_t val, uint32_t len) {
    uint8_t* ptr = (uint8_t*)dest;
    for (uint32_t i = 0; i < len; i++) ptr[i] = val;
}

// Очистка от пробелов и переносов строк с гарантированным обнулением
static void trim_string(char* dest, const char* src, int max_len) {
    memory_set(dest, 0, max_len);
    int i = 0, j = 0;
    while (src[i] == ' ' || src[i] == '\t') i++;
    while (src[i] != '\0' && src[i] != ' ' && src[i] != '\n' && src[i] != '\r' && j < (max_len - 1)) {
        dest[j++] = src[i++];
    }
    dest[j] = '\0';
}

static int find_free_inode() {
    struct MightInode inodes[16];
    for (int s = 0; s < 8; s++) {
        read_sector(FS_INODE_TABLE_LBA + s, (uint8_t*)inodes);
        for (int i = 0; i < 16; i++) {
            if (!inodes[i].used) return (s * 16 + i);
        }
    }
    return -1;
}

static void write_inode(int inode_id, struct MightInode* in) {
    int s = inode_id / 16;
    int offset = inode_id % 16;
    struct MightInode inodes[16];

    read_sector(FS_INODE_TABLE_LBA + s, (uint8_t*)inodes);
    inodes[offset] = *in;
    write_sector(FS_INODE_TABLE_LBA + s, (uint8_t*)inodes);
}

static void read_inode(int inode_id, struct MightInode* out) {
    struct MightInode inodes[16];
    read_sector(FS_INODE_TABLE_LBA + inode_id / 16, (uint8_t*)inodes);
    *out = inodes[inode_id % 16];
}

static uint16_t inode_parent_id(const struct MightInode* inode) {
    return (uint16_t)inode->reserved[0] | ((uint16_t)inode->reserved[1] << 8);
}

static uint32_t inode_tail_lba(const struct MightInode* inode) {
    return (uint32_t)inode->reserved[2] |
           ((uint32_t)inode->reserved[3] << 8) |
           ((uint32_t)inode->reserved[4] << 16) |
           ((uint32_t)inode->reserved[5] << 24);
}

static void set_inode_tail_lba(struct MightInode* inode, uint32_t lba) {
    inode->reserved[2] = (uint8_t)lba;
    inode->reserved[3] = (uint8_t)(lba >> 8);
    inode->reserved[4] = (uint8_t)(lba >> 16);
    inode->reserved[5] = (uint8_t)(lba >> 24);
}

static int inode_name_equals(const struct MightInode* inode, const char* name) {
    for (int i = 0; i < (int)sizeof(inode->name); i++) {
        if (inode->name[i] != name[i]) return 0;
        if (name[i] == '\0') return 1;
    }
    return 0;
}

static int find_child_inode(uint16_t parent_id, const char* name) {
    struct MightInode inodes[16];
    for (int sector = 0; sector < 8; sector++) {
        read_sector(FS_INODE_TABLE_LBA + sector, (uint8_t*)inodes);
        for (int index = 0; index < 16; index++) {
            int inode_id = sector * 16 + index;
            if (inodes[index].used && inode_parent_id(&inodes[index]) == parent_id &&
                inodes[index].name[0] != '/' &&
                string_compare(inodes[index].name, (char*)name) == 0) {
                return inode_id;
            }
        }
    }
    return -1;
}

static int find_legacy_path(const char* path) {
    struct MightInode inodes[16];
    for (int sector = 0; sector < 8; sector++) {
        read_sector(FS_INODE_TABLE_LBA + sector, (uint8_t*)inodes);
        for (int index = 0; index < 16; index++) {
            if (inodes[index].used && inode_parent_id(&inodes[index]) == 0 &&
                inodes[index].name[0] == '/' &&
                inode_name_equals(&inodes[index], path)) {
                return sector * 16 + index;
            }
        }
    }
    return -1;
}

static int resolve_absolute_path(const char* path) {
    if (string_compare((char*)path, "/") == 0) return 0;
    if (path[0] != '/') return -1;

    uint16_t parent_id = 0;
    const char* component = path + 1;
    while (*component) {
        char name[16];
        int length = 0;
        while (component[length] && component[length] != '/') {
            if (length >= (int)sizeof(name) - 1) return find_legacy_path(path);
            name[length] = component[length];
            length++;
        }
        if (length == 0) return find_legacy_path(path);
        name[length] = '\0';

        int inode_id = find_child_inode(parent_id, name);
        if (inode_id < 0) return find_legacy_path(path);
        component += length;
        if (*component == '/') {
            struct MightInode directory;
            read_inode(inode_id, &directory);
            if (directory.type != TYPE_DIR) return -1;
            parent_id = (uint16_t)inode_id;
            component++;
            if (!*component) return inode_id;
        } else {
            return inode_id;
        }
    }
    return -1;
}

static int resolve_file_path(const char* filename) {
    char name[MIGHT_FS_MAX_PATH];
    int length = 0;
    while (filename[length] && length < MIGHT_FS_MAX_PATH - 1) {
        char value = filename[length];
        name[length] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
        length++;
    }
    if (filename[length]) return -1;
    name[length] = '\0';

    if (name[0] == '/') return resolve_absolute_path(name);
    if (length >= MIGHT_FS_MAX_PATH - 1) return -1;

    char system_path[MIGHT_FS_MAX_PATH];
    const char prefix[] = "/SYS/";
    int prefix_length = sizeof(prefix) - 1;
    if (length + prefix_length < MIGHT_FS_MAX_PATH) {
        for (int i = 0; i < prefix_length; i++) system_path[i] = prefix[i];
        for (int i = 0; i <= length; i++) system_path[prefix_length + i] = name[i];
        int inode_id = resolve_absolute_path(system_path);
        if (inode_id >= 0) return inode_id;
    }

    char root_path[MIGHT_FS_MAX_PATH];
    root_path[0] = '/';
    for (int i = 0; i <= length; i++) root_path[i + 1] = name[i];
    return resolve_absolute_path(root_path);
}

static int canonicalize_mutation_path(const char* path, char output[MIGHT_FS_MAX_PATH]) {
    if (!path || !path[0]) return 0;
    uint32_t index = 0;
    if (path[0] != '/') output[index++] = '/';
    for (uint32_t i = 0; path[i]; i++) {
        if (index >= MIGHT_FS_MAX_PATH - 1) return 0;
        char value = path[i];
        output[index++] = value >= 'a' && value <= 'z' ? value - ('a' - 'A') : value;
    }
    output[index] = '\0';
    return 1;
}

static int split_parent_path(const char* path, char full_path[MIGHT_FS_MAX_PATH],
                             uint16_t* parent_id, char leaf[16]) {
    if (!canonicalize_mutation_path(path, full_path)) return 0;
    uint32_t length = 0;
    while (full_path[length]) length++;
    if (length <= 1 || full_path[length - 1] == '/') return 0;

    uint32_t slash = length - 1;
    while (slash > 0 && full_path[slash] != '/') slash--;
    uint32_t leaf_length = length - slash - 1;
    if (!leaf_length || leaf_length > 15) return 0;
    for (uint32_t i = 0; i < leaf_length; i++) leaf[i] = full_path[slash + 1 + i];
    leaf[leaf_length] = '\0';
    if ((leaf_length == 1 && leaf[0] == '.') ||
        (leaf_length == 2 && leaf[0] == '.' && leaf[1] == '.')) return 0;

    char parent_path[MIGHT_FS_MAX_PATH];
    if (slash == 0) {
        parent_path[0] = '/';
        parent_path[1] = '\0';
    } else {
        for (uint32_t i = 0; i < slash; i++) parent_path[i] = full_path[i];
        parent_path[slash] = '\0';
    }
    int id = resolve_absolute_path(parent_path);
    if (id < 0) return 0;
    struct MightInode parent;
    read_inode(id, &parent);
    if (!parent.used || parent.type != TYPE_DIR) return 0;
    *parent_id = (uint16_t)id;
    return 1;
}

static void mark_allocated_lbas(void) {
    if (lba_bitmap_valid) return;
    memory_set(lba_bitmap, 0, sizeof(lba_bitmap));
    struct MightInode inodes[16];
    uint8_t sector_buffer[512];
    for (int sector = 0; sector < 8; sector++) {
        read_sector(FS_INODE_TABLE_LBA + sector, (uint8_t*)inodes);
        for (int i = 0; i < 16; i++) {
            if (!inodes[i].used || !inodes[i].first_lba) continue;
            uint32_t current = inodes[i].first_lba;
            uint32_t steps = 0;
            while (current >= FS_DATA_START_LBA && current < FS_MAX_LBA &&
                   current != MIGHT_EOF && steps++ < FS_MAX_LBA) {
                if (lba_bitmap[current]) break;
                lba_bitmap[current] = 1;
                read_sector(current, sector_buffer);
                current = *(uint32_t*)sector_buffer;
            }
        }
        lba_bitmap_valid = 1;
    }
}

static int collect_free_lbas(uint32_t count) {
    uint32_t found = 0;
    for (uint32_t lba = FS_DATA_START_LBA; lba < FS_MAX_LBA && found < count; lba++) {
        if (lba_bitmap[lba]) continue;
        lba_bitmap[lba] = 1;
        write_lba_list[found++] = lba;
    }
    return found == count ? 1 : 0;
}

static uint32_t count_required_sectors(uint32_t size) {
    if (!size) return 1;
    return (size + SECTOR_DATA_SIZE - 1) / SECTOR_DATA_SIZE;
}

void format_disk() {
    lba_bitmap_valid = 0;
    read_cache_valid = 0;
    if (!ata_is_ready()) {
        kprint("[MIGHT FS] Error: Physical disk not found!\n");
        return;
    }

    uint8_t sector_buf[512];
    memory_set(sector_buf, 0, 512);

    struct MightSuperblock* sb = (struct MightSuperblock*)sector_buf;
    sb->magic = MIGHT_FS_MAGIC;
    sb->total_blocks = FS_MAX_LBA;
    sb->first_data_lba = FS_DATA_START_LBA;
    sb->total_inodes = 128;
    sb->free_blocks = FS_MAX_LBA - FS_DATA_START_LBA;
    write_sector(FS_SUPERBLOCK_LBA, sector_buf);

    memory_set(sector_buf, 0, 512);
    for (int i = 0; i < 8; i++) {
        write_sector(FS_INODE_TABLE_LBA + i, sector_buf);
    }

    struct MightInode root_inode;
    memory_set(&root_inode, 0, sizeof(struct MightInode));
    trim_string(root_inode.name, "/", 16);
    root_inode.size = 0;
    root_inode.first_lba = FS_DATA_START_LBA;
    root_inode.type = TYPE_DIR;
    root_inode.used = 1;

    // Записываем для корня пустой сектор с EOF
    memory_set(sector_buf, 0, 512);
    *(uint32_t*)sector_buf = MIGHT_EOF;
    write_sector(FS_DATA_START_LBA, sector_buf);

    write_inode(0, &root_inode);

    kprint("[MIGHT FS] Formatted with Root Directory.\n");
}

void list_files() {
    if (!ata_is_ready()) return;

    struct MightInode inodes[16];
    int found = 0;

    kprint("\n--- MIGHT FS Directory Listing ---\n");

    for (int s = 0; s < 8; s++) {
        read_sector(FS_INODE_TABLE_LBA + s, (uint8_t*)inodes);
        for (int i = 0; i < 16; i++) {
            if (inodes[i].used) {
                if (inodes[i].type == TYPE_DIR) {
                    kprint("[DIR]  ");
                } else {
                    kprint("[FILE] ");
                }

                kprint(inodes[i].name);

                int name_len = 0;
                while (inodes[i].name[name_len] != '\0' && name_len < 16) name_len++;
                for (int sp = 0; sp < (16 - name_len); sp++) kprint(" ");

                kprint(" | Size: ");
                kprint_int(inodes[i].size);
                kprint(" B | First LBA: ");
                kprint_int(inodes[i].first_lba);
                kprint("\n");

                found = 1;
            }
        }
    }
    if (!found) kprint("[MIGHT FS] No files or directories found.\n");
    kprint("----------------------------------\n\n");
}

int fs_get_entries(struct MightInode* out_inodes, int max_entries) {
    return fs_get_directory_entries("/", out_inodes, max_entries);
}

int fs_get_directory_entries(char* path, struct MightInode* out_inodes, int max_entries) {
    if (!ata_is_ready() || !out_inodes || max_entries <= 0) return 0;
    if (!path || !path[0]) return -1;

    int directory_id = resolve_file_path(path);
    if (directory_id < 0) return -1;
    struct MightInode directory;
    read_inode(directory_id, &directory);
    if (!directory.used || directory.type != TYPE_DIR) return -1;

    struct MightInode inodes[16];
    int count = 0;

    for (int s = 0; s < 8; s++) {
        read_sector(FS_INODE_TABLE_LBA + s, (uint8_t*)inodes);
        for (int i = 0; i < 16; i++) {
            int inode_id = s * 16 + i;
            if (inodes[i].used && inodes[i].name[0] != '\0' &&
                inode_id != directory_id &&
                inode_parent_id(&inodes[i]) == (uint16_t)directory_id) {
                if (count < max_entries) {
                    out_inodes[count] = inodes[i];
                    count++;
                }
            }
        }
    }
    return count;
}

int fs_make_directory(char* dirname) {
    if (!ata_is_ready()) return -1;
    char full_path[MIGHT_FS_MAX_PATH];
    char leaf[16];
    uint16_t parent_id;
    if (!split_parent_path(dirname, full_path, &parent_id, leaf) ||
        find_child_inode(parent_id, leaf) >= 0) return -1;

    int inode_id = find_free_inode();
    if (inode_id < 0) return -1;
    struct MightInode directory;
    memory_set(&directory, 0, sizeof(directory));
    for (uint32_t i = 0; leaf[i]; i++) directory.name[i] = leaf[i];
    directory.first_lba = 0;
    directory.type = TYPE_DIR;
    directory.used = 1;
    directory.reserved[0] = (uint8_t)parent_id;
    directory.reserved[1] = (uint8_t)(parent_id >> 8);
    write_inode(inode_id, &directory);
    return 0;
}

void make_directory(char* dirname) {
    if (fs_make_directory(dirname) < 0) kprint("[MIGHT FS] Unable to create directory.\n");
}

int fs_write_file_sized(char* filename, const uint8_t* data, uint32_t size, uint32_t flags) {
    const uint32_t valid_flags = MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE |
                                 MIGHT_WRITE_EXCLUSIVE | MIGHT_WRITE_APPEND;
    if (!ata_is_ready() || (size && !data) || (flags & ~valid_flags) ||
        ((flags & MIGHT_WRITE_APPEND) && (flags & MIGHT_WRITE_TRUNCATE)) ||
        size > (FS_MAX_LBA - FS_DATA_START_LBA) * SECTOR_DATA_SIZE) return -1;

    char full_path[MIGHT_FS_MAX_PATH];
    char leaf[16];
    uint16_t parent_id;
    if (!split_parent_path(filename, full_path, &parent_id, leaf)) return -1;

    int target_inode = find_child_inode(parent_id, leaf);
    int replacing_existing = target_inode >= 0;
    struct MightInode inode;
    if (target_inode >= 0) {
        read_inode(target_inode, &inode);
        if (inode.type != TYPE_FILE || (flags & MIGHT_WRITE_EXCLUSIVE)) return -1;
        if (!(flags & MIGHT_WRITE_APPEND) && !(flags & MIGHT_WRITE_TRUNCATE)) return -1;
    } else {
        if (!(flags & MIGHT_WRITE_CREATE)) return -1;
        target_inode = find_free_inode();
        if (target_inode < 0) return -1;
        memory_set(&inode, 0, sizeof(inode));
        for (uint32_t i = 0; leaf[i]; i++) inode.name[i] = leaf[i];
        inode.type = TYPE_FILE;
        inode.used = 1;
        inode.reserved[0] = (uint8_t)parent_id;
        inode.reserved[1] = (uint8_t)(parent_id >> 8);
    }

    int append = (flags & MIGHT_WRITE_APPEND) && inode.first_lba;
    if (append && !size) return 0;
    if (append && size > UINT32_MAX - inode.size) return -1;

    uint32_t tail_lba = 0;
    uint32_t tail_used = 0;
    uint32_t tail_available = 0;
    uint32_t additional_sectors = 0;
    if (append) {
        uint8_t tail_sector[512];
        tail_lba = inode_tail_lba(&inode);
        int tail_found = 0;
        if (tail_lba >= FS_DATA_START_LBA && tail_lba < FS_MAX_LBA) {
            read_sector(tail_lba, tail_sector);
            tail_found = *(uint32_t*)tail_sector == MIGHT_EOF;
        }
        if (!tail_found) {
            tail_lba = inode.first_lba;
            uint32_t steps = 0;
            while (tail_lba >= FS_DATA_START_LBA && tail_lba < FS_MAX_LBA &&
                   steps++ < FS_MAX_LBA) {
                read_sector(tail_lba, tail_sector);
                uint32_t next = *(uint32_t*)tail_sector;
                if (next == MIGHT_EOF) {
                    tail_found = 1;
                    break;
                }
                tail_lba = next;
            }
            if (!tail_found) return -1;
        }
        if (inode.size == 0) tail_used = 0;
        else {
            tail_used = inode.size % SECTOR_DATA_SIZE;
            if (!tail_used) tail_used = SECTOR_DATA_SIZE;
        }
        tail_available = SECTOR_DATA_SIZE - tail_used;
        if (size > tail_available) {
            additional_sectors = count_required_sectors(size - tail_available);
        }
    } else {
        additional_sectors = count_required_sectors(size);
    }

    mark_allocated_lbas();
    if (!collect_free_lbas(additional_sectors)) {
        lba_bitmap_valid = 0;
        return -1;
    }

    if (append) {
        uint8_t sector_buffer[512];
        read_sector(tail_lba, sector_buffer);
        uint32_t consumed = 0;
        if (tail_available) {
            uint32_t amount = size < tail_available ? size : tail_available;
            for (; consumed < amount; consumed++) {
                sector_buffer[4 + tail_used + consumed] = data[consumed];
            }
        }
        uint32_t next_lba = additional_sectors ? write_lba_list[0] : MIGHT_EOF;
        *(uint32_t*)sector_buffer = next_lba;
        write_sector(tail_lba, sector_buffer);

        while (consumed < size) {
            uint32_t sector_index = (consumed - tail_available) / SECTOR_DATA_SIZE;
            uint32_t lba = write_lba_list[sector_index];
            uint8_t new_sector[512];
            memory_set(new_sector, 0, sizeof(new_sector));
            *(uint32_t*)new_sector = sector_index + 1 < additional_sectors ?
                                    write_lba_list[sector_index + 1] : MIGHT_EOF;
            uint32_t amount = size - consumed;
            if (amount > SECTOR_DATA_SIZE) amount = SECTOR_DATA_SIZE;
            for (uint32_t i = 0; i < amount; i++) new_sector[4 + i] = data[consumed + i];
            write_sector(lba, new_sector);
            consumed += amount;
        }
        inode.size += size;
        set_inode_tail_lba(&inode, additional_sectors ?
                           write_lba_list[additional_sectors - 1] : tail_lba);
        write_inode(target_inode, &inode);
        return 0;
    }

    uint32_t sectors = additional_sectors;
    uint32_t consumed = 0;
    for (uint32_t index = 0; index < sectors; index++) {
        uint8_t sector_buffer[512];
        memory_set(sector_buffer, 0, sizeof(sector_buffer));
        *(uint32_t*)sector_buffer = index + 1 < sectors ? write_lba_list[index + 1] : MIGHT_EOF;
        uint32_t amount = size - consumed;
        if (amount > SECTOR_DATA_SIZE) amount = SECTOR_DATA_SIZE;
        for (uint32_t i = 0; i < amount; i++) sector_buffer[4 + i] = data[consumed + i];
        write_sector(write_lba_list[index], sector_buffer);
        consumed += amount;
    }
    inode.size = size;
    inode.first_lba = write_lba_list[0];
    set_inode_tail_lba(&inode, write_lba_list[sectors - 1]);
    inode.type = TYPE_FILE;
    inode.used = 1;
    inode.reserved[0] = (uint8_t)parent_id;
    inode.reserved[1] = (uint8_t)(parent_id >> 8);
    write_inode(target_inode, &inode);
    if (replacing_existing) {
        lba_bitmap_valid = 0;
        if (read_cache_valid && read_cache_inode_id == target_inode) read_cache_valid = 0;
    }
    return 0;
}

void touch_file(char* filename) {
    if (fs_write_file_sized(filename, 0, 0,
                            MIGHT_WRITE_CREATE | MIGHT_WRITE_EXCLUSIVE) < 0) {
        struct MightInode inode;
        if (fs_get_file_info(filename, &inode) < 0 || inode.type != TYPE_FILE) {
            kprint("[MIGHT FS] Unable to touch file.\n");
        }
    }
}

void write_file(char* filename, char* data) {
    if (!data) return;
    uint32_t size = 0;
    while (data[size]) size++;
    if (fs_write_file_sized(filename, (const uint8_t*)data, size,
                            MIGHT_WRITE_CREATE | MIGHT_WRITE_TRUNCATE) < 0) {
        kprint("[MIGHT FS] Unable to write file.\n");
    }
}

int fs_get_file_info(char* path, struct MightInode* out_inode) {
    if (!ata_is_ready() || !path || !out_inode) return -1;
    int inode_id = resolve_file_path(path);
    if (inode_id < 0) return -1;
    read_inode(inode_id, out_inode);
    return out_inode->used ? 0 : -1;
}

int fs_read_file_range(char* filename, char* buffer, uint32_t capacity, uint32_t offset) {
    if (!ata_is_ready() || !filename || (!buffer && capacity)) return -1;
    if (!capacity) return 0;

    struct MightInode inode;
    int inode_id = resolve_file_path(filename);
    if (inode_id < 0) return -1;
    read_inode(inode_id, &inode);
    if (!inode.used || inode.type != TYPE_FILE) return -1;
    if (offset >= inode.size) return 0;
    uint32_t remaining = inode.size - offset;
    uint32_t requested = remaining < capacity ? remaining : capacity;
    uint32_t target_sector = offset / SECTOR_DATA_SIZE;
    uint32_t current_sector = 0;
    uint32_t current = inode.first_lba;
    uint32_t skip_bytes = offset % SECTOR_DATA_SIZE;
    uint8_t sector_buffer[512];

    if (read_cache_valid && read_cache_inode_id == inode_id &&
        read_cache_sector_index <= target_sector) {
        current = read_cache_lba;
        current_sector = read_cache_sector_index;
    }
    while (current_sector < target_sector) {
        if (current < FS_DATA_START_LBA || current >= FS_MAX_LBA || current == MIGHT_EOF) return -1;
        read_sector(current, sector_buffer);
        current = *(uint32_t*)sector_buffer;
        current_sector++;
    }

    uint32_t copied = 0;
    uint32_t last_lba = current;
    uint32_t last_sector = current_sector;
    while (copied < requested) {
        if (current < FS_DATA_START_LBA || current >= FS_MAX_LBA || current == MIGHT_EOF) return -1;
        last_lba = current;
        last_sector = current_sector;
        read_sector(current, sector_buffer);
        uint32_t available = SECTOR_DATA_SIZE - skip_bytes;
        uint32_t amount = requested - copied;
        if (amount > available) amount = available;
        for (uint32_t i = 0; i < amount; i++) {
            buffer[copied + i] = (char)sector_buffer[4 + skip_bytes + i];
        }
        copied += amount;
        skip_bytes = 0;
        current = *(uint32_t*)sector_buffer;
        current_sector++;
    }
    read_cache_valid = 1;
    read_cache_inode_id = inode_id;
    read_cache_sector_index = last_sector;
    read_cache_lba = last_lba;
    if (copied < capacity) buffer[copied] = '\0';
    return (int)copied;
}

int read_file_bounded(char* filename, char* buffer, uint32_t capacity) {
    int result = fs_read_file_range(filename, buffer, capacity, 0);
    if (result < 0) {
        if (buffer && capacity) buffer[0] = '\0';
        kprint("[MIGHT FS] File not found or unreadable.\n");
        return 0;
    }
    return result;
}

void read_file(char* filename, char* buffer) {
    read_file_bounded(filename, buffer, 8 * 1024 * 1024);
}

int fs_remove_path(char* path) {
    if (!ata_is_ready() || !path) return -1;
    char full_path[MIGHT_FS_MAX_PATH];
    if (!canonicalize_mutation_path(path, full_path) ||
        string_compare(full_path, "/") == 0 || string_compare(full_path, "/SYS") == 0) return -1;
    int inode_id = resolve_absolute_path(full_path);
    if (inode_id <= 0) return -1;

    struct MightInode inode;
    read_inode(inode_id, &inode);
    if (!inode.used) return -1;
    if (inode.type == TYPE_DIR) {
        struct MightInode inodes[16];
        for (int sector = 0; sector < 8; sector++) {
            read_sector(FS_INODE_TABLE_LBA + sector, (uint8_t*)inodes);
            for (int i = 0; i < 16; i++) {
                if (inodes[i].used && inode_parent_id(&inodes[i]) == (uint16_t)inode_id) return -1;
            }
        }
    }
    memory_set(&inode, 0, sizeof(inode));
    write_inode(inode_id, &inode);
    lba_bitmap_valid = 0;
    read_cache_valid = 0;
    return 0;
}

int fs_rename_path(char* source, char* destination) {
    if (!ata_is_ready() || !source || !destination) return -1;
    char source_path[MIGHT_FS_MAX_PATH];
    char destination_path[MIGHT_FS_MAX_PATH];
    char destination_parent_path[MIGHT_FS_MAX_PATH];
    char leaf[16];
    uint16_t parent_id;
    if (!canonicalize_mutation_path(source, source_path) ||
        !canonicalize_mutation_path(destination, destination_path) ||
        string_compare(source_path, "/") == 0 || string_compare(source_path, "/SYS") == 0) return -1;
    if (string_compare(source_path, destination_path) == 0) return 0;

    int source_id = resolve_absolute_path(source_path);
    if (source_id <= 0) return -1;
    struct MightInode inode;
    read_inode(source_id, &inode);
    if (!inode.used ||
        !split_parent_path(destination_path, destination_parent_path, &parent_id, leaf)) return -1;

    int destination_id = find_child_inode(parent_id, leaf);
    if (destination_id >= 0) return destination_id == source_id ? 0 : -1;

    if (inode.type == TYPE_DIR) {
        uint16_t ancestor = parent_id;
        int reached_root = 0;
        for (int depth = 0; depth < 128; depth++) {
            if (ancestor == source_id) return -1;
            if (ancestor == 0) {
                reached_root = 1;
                break;
            }
            struct MightInode parent;
            read_inode(ancestor, &parent);
            if (!parent.used || parent.type != TYPE_DIR) return -1;
            ancestor = inode_parent_id(&parent);
        }
        if (!reached_root) return -1;
    }

    memory_set(inode.name, 0, sizeof(inode.name));
    for (uint32_t i = 0; leaf[i]; i++) inode.name[i] = leaf[i];
    inode.reserved[0] = (uint8_t)parent_id;
    inode.reserved[1] = (uint8_t)(parent_id >> 8);
    write_inode(source_id, &inode);
    read_cache_valid = 0;
    return 0;
}

void remove_file(char* filename) {
    if (fs_remove_path(filename) < 0) kprint("[MIGHT FS] Unable to remove path.\n");
}
