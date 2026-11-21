/* src/kernel/elf_loader.c - Loads ELF64 binaries into memory */
#include "elf_loader.h"
#include "utils.h"
#include "task.h"

extern void kprint(const char* str);
extern void kprint_int(int n);

uint64_t elf64_load(const uint8_t* elf_data, size_t elf_size, uint8_t* load_destination) {
    if (!elf_data || elf_size < sizeof(Elf64_Ehdr)) {
        return 0;
    }

    const Elf64_Ehdr* ehdr = (const Elf64_Ehdr*)elf_data;

    // Check ELF magic: 0x7F, 'E', 'L', 'F'
    if (ehdr->e_ident[0] != 0x7F ||
        ehdr->e_ident[1] != 'E'  ||
        ehdr->e_ident[2] != 'L'  ||
        ehdr->e_ident[3] != 'F') {
        return 0;
    }

    // Must be 64-bit (class 2) and x86_64 (machine 0x3E)
    if (ehdr->e_ident[4] != 2 || ehdr->e_machine != 0x3E || ehdr->e_type != 3) {
        kprint("[ELF] Not a valid x86-64 ELF binary!\n");
        return 0;
    }

    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0 ||
        ehdr->e_phentsize != sizeof(Elf64_Phdr) ||
        ehdr->e_phoff > elf_size ||
        (uint64_t)ehdr->e_phnum * ehdr->e_phentsize > elf_size - ehdr->e_phoff) {
        return 0;
    }

    const Elf64_Phdr* phdr = (const Elf64_Phdr*)(elf_data + ehdr->e_phoff);
    uint64_t min_vaddr = UINT64_MAX;
    uint64_t max_vaddr = 0;
    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD && phdr[i].p_vaddr < min_vaddr) {
            min_vaddr = phdr[i].p_vaddr;
        }
        if (phdr[i].p_type == PT_LOAD &&
            phdr[i].p_vaddr + phdr[i].p_memsz > max_vaddr) {
            max_vaddr = phdr[i].p_vaddr + phdr[i].p_memsz;
        }
    }
    if (min_vaddr == UINT64_MAX || !load_destination ||
        max_vaddr < min_vaddr || max_vaddr - min_vaddr > USER_VADDR_SIZE) return 0;

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD) {
            uint64_t delta = phdr[i].p_vaddr - min_vaddr;
            if (phdr[i].p_filesz > phdr[i].p_memsz ||
                phdr[i].p_offset > elf_size ||
                phdr[i].p_filesz > elf_size - phdr[i].p_offset ||
                delta > USER_VADDR_SIZE ||
                phdr[i].p_memsz > USER_VADDR_SIZE - delta) return 0;
            uint8_t* dest = load_destination + delta;
            const uint8_t* src = elf_data + phdr[i].p_offset;
            uint64_t filesz = phdr[i].p_filesz;
            uint64_t memsz  = phdr[i].p_memsz;

            kprint("[ELF] Loading segment to vaddr ");
            kprint_int((int)(uint64_t)dest);
            kprint(" filesz=");
            kprint_int((int)filesz);
            kprint(" memsz=");
            kprint_int((int)memsz);
            kprint("\n");

            // Copy file contents
            for (uint64_t b = 0; b < filesz; b++) {
                dest[b] = src[b];
            }
            // Zero-fill BSS
            for (uint64_t b = filesz; b < memsz; b++) {
                dest[b] = 0;
            }
        }
    }

    if (ehdr->e_entry < min_vaddr || ehdr->e_entry - min_vaddr >= USER_VADDR_SIZE) return 0;
    return USER_VADDR_BASE + (ehdr->e_entry - min_vaddr);
}
