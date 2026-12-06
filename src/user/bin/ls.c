#include "../lib/libmight.h"

int main(int argc, char** argv) {
    const char* path = argc > 1 && argv && argv[1] ? argv[1] : "/";
    might_print("MIGHT FS directory: ");
    might_print(path);
    might_print("\n");
    might_print("-------------------------------------------\n");

    struct might_file_entry entries[32];
    int count = might_list_directory(path, entries, 32);

    if (count < 0) {
        might_print("Unable to read directory.\n");
        return 1;
    }
    if (count == 0) {
        might_print("(directory is empty)\n");
        return 0;
    }

    for (int i = 0; i < count; i++) {
        if (!entries[i].used) continue;

        if (entries[i].type == 2) {
            might_print("[DIR]  ");
        } else {
            might_print("[FILE] ");
        }

        might_print(entries[i].name);

        int len = 0;
        while (entries[i].name[len]) len++;
        for (int s = 0; s < (16 - len); s++) might_print(" ");

        might_print(" | Size: ");
        might_print_int(entries[i].size);
        might_print(" bytes\n");
    }

    might_print("-------------------------------------------\n");
    return 0;
}
