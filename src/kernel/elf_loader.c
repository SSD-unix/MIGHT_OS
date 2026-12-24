/* src/kernel/elf_loader.c - Loads ELF64 binaries into memory */
#include "elf_loader.h"
#include "utils.h"
#include "task.h"

extern void kprint(const char* str);
extern void kprint_int(int n);

#define PT_LOAD 1
#define PT_DYNAMIC 2
#define DT_NULL 0
#define DT_RELA 7
#define DT_RELASZ 8
#define DT_RELAENT 9
#define R_X86_64_NONE 0
#define R_X86_64_RELATIVE 8

typedef struct {
    int64_t tag;
    uint64_t value;
} __attribute__((packed)) Elf64_Dyn;

typedef struct {
    uint64_t offset;
    uint64_t info;
    int64_t addend;
} __attribute__((packed)) Elf64_Rela;

static int apply_relative_relocations(const Elf64_Phdr* phdr, uint16_t phnum,
                                      uint64_t min_vaddr, uint64_t image_size,
                                      uint8_t* load_destination) {
    const Elf64_Phdr* dynamic = NULL;
    for (uint16_t i = 0; i < phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            if (dynamic) return 0;
            dynamic = &phdr[i];
        }
    }
    if (!dynamic) return 1;
    if (image_size < sizeof(uint64_t)) return 0;
    if (dynamic->p_vaddr < min_vaddr ||
        dynamic->p_vaddr - min_vaddr > image_size ||
        dynamic->p_memsz > image_size - (dynamic->p_vaddr - min_vaddr) ||
        dynamic->p_memsz % sizeof(Elf64_Dyn)) return 0;

    uint64_t rela_vaddr = 0;
    uint64_t rela_size = 0;
    uint64_t rela_entry_size = 0;
    int has_rela = 0;
    int has_rela_size = 0;
    int has_rela_entry_size = 0;
    const Elf64_Dyn* entries =
        (const Elf64_Dyn*)(load_destination + dynamic->p_vaddr - min_vaddr);
    uint64_t entry_count = dynamic->p_memsz / sizeof(*entries);
    int terminated = 0;
    for (uint64_t i = 0; i < entry_count; i++) {
        if (entries[i].tag == DT_NULL) {
            terminated = 1;
            break;
        }
        if (entries[i].tag == DT_RELA) {
            rela_vaddr = entries[i].value;
            has_rela = 1;
        } else if (entries[i].tag == DT_RELASZ) {
            rela_size = entries[i].value;
            has_rela_size = 1;
        } else if (entries[i].tag == DT_RELAENT) {
            rela_entry_size = entries[i].value;
            has_rela_entry_size = 1;
        }
    }
    if (!terminated) return 0;
    if (!has_rela && !has_rela_size && !has_rela_entry_size) return 1;
    if (!has_rela || !has_rela_size || !has_rela_entry_size ||
        rela_entry_size != sizeof(Elf64_Rela) ||
        rela_size % sizeof(Elf64_Rela) || rela_vaddr < min_vaddr ||
        rela_vaddr - min_vaddr > image_size ||
        rela_size > image_size - (rela_vaddr - min_vaddr)) return 0;

    const Elf64_Rela* relocations =
        (const Elf64_Rela*)(load_destination + rela_vaddr - min_vaddr);
    uint64_t relocation_count = rela_size / sizeof(*relocations);
    for (uint64_t i = 0; i < relocation_count; i++) {
        uint32_t type = (uint32_t)relocations[i].info;
        uint32_t symbol = (uint32_t)(relocations[i].info >> 32);
        if (type == R_X86_64_NONE) continue;
        if (type != R_X86_64_RELATIVE || symbol != 0 ||
            relocations[i].offset < min_vaddr ||
            relocations[i].offset - min_vaddr > image_size - sizeof(uint64_t) ||
            relocations[i].addend < 0 ||
            (uint64_t)relocations[i].addend < min_vaddr ||
            (uint64_t)relocations[i].addend - min_vaddr > image_size) return 0;

        uint64_t relocated_value = USER_VADDR_BASE +
                                  (uint64_t)relocations[i].addend - min_vaddr;
        uint64_t* target = (uint64_t*)(load_destination +
                                       relocations[i].offset - min_vaddr);
        *target = relocated_value;
    }
    return 1;
}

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
        if (phdr[i].p_type == PT_LOAD) {
            if (phdr[i].p_memsz > UINT64_MAX - phdr[i].p_vaddr) return 0;
            uint64_t segment_end = phdr[i].p_vaddr + phdr[i].p_memsz;
            if (segment_end > max_vaddr) max_vaddr = segment_end;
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

    if (!apply_relative_relocations(phdr, ehdr->e_phnum, min_vaddr,
                                    max_vaddr - min_vaddr, load_destination)) {
        kprint("[ELF] Unsupported or invalid dynamic relocations.\n");
        return 0;
    }

    if (ehdr->e_entry < min_vaddr ||
        ehdr->e_entry - min_vaddr >= max_vaddr - min_vaddr) return 0;
    return USER_VADDR_BASE + (ehdr->e_entry - min_vaddr);
}

void elf64_apply_permissions(const uint8_t* elf_data, size_t elf_size, int task_id) {
    if (!elf_data || elf_size < sizeof(Elf64_Ehdr)) return;
    const Elf64_Ehdr* ehdr = (const Elf64_Ehdr*)elf_data;
    if (ehdr->e_phoff == 0 || ehdr->e_phnum == 0 ||
        ehdr->e_phentsize != sizeof(Elf64_Phdr) ||
        ehdr->e_phoff > elf_size ||
        (uint64_t)ehdr->e_phnum * ehdr->e_phentsize > elf_size - ehdr->e_phoff) {
        return;
    }

    const Elf64_Phdr* phdr = (const Elf64_Phdr*)(elf_data + ehdr->e_phoff);
    uint64_t min_vaddr = UINT64_MAX;
    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD && phdr[i].p_vaddr < min_vaddr) {
            min_vaddr = phdr[i].p_vaddr;
        }
    }
    if (min_vaddr == UINT64_MAX) return;

    for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
        if (phdr[i].p_type == PT_LOAD && phdr[i].p_memsz > 0) {
            uint64_t vaddr = USER_VADDR_BASE + (phdr[i].p_vaddr - min_vaddr);
            int writable = (phdr[i].p_flags & PF_W) != 0;
            int executable = (phdr[i].p_flags & PF_X) != 0;
            task_protect_user_range(task_id, vaddr, phdr[i].p_memsz, writable, executable);
        }
    }
}
