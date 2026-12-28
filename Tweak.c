#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

extern int strcmp(const char *s1, const char *s2);
extern size_t strnlen(const char *s, size_t maxlen);
extern void _dyld_register_func_for_add_image(void (*func)(const void *mh, intptr_t vmaddr_slide));

struct mach_header_64 {
    uint32_t magic;
    int32_t cputype;
    int32_t cpusubtype;
    uint32_t filetype;
    uint32_t ncmds;
    uint32_t sizeofcmds;
    uint32_t flags;
    uint32_t reserved;
};

struct load_command {
    uint32_t cmd;
    uint32_t cmdsize;
};

struct segment_command_64 {
    uint32_t cmd;
    uint32_t cmdsize;
    char segname[16];
    uint64_t vmaddr;
    uint64_t vmsize;
    uint64_t fileoff;
    uint64_t filesize;
    int32_t maxprot;
    int32_t initprot;
    uint32_t nsects;
    uint32_t flags;
};

struct section_64 {
    char sectname[16];
    char segname[16];
    uint64_t addr;
    uint64_t size;
    uint32_t offset;
    uint32_t align;
    uint32_t reloff;
    uint32_t nreloc;
    uint32_t flags;
    uint32_t reserved1;
    uint32_t reserved2;
    uint32_t reserved3;
};

struct symtab_command {
    uint32_t cmd;
    uint32_t cmdsize;
    uint32_t symoff;
    uint32_t nsyms;
    uint32_t stroff;
    uint32_t strsize;
};

struct dysymtab_command {
    uint32_t cmd;
    uint32_t cmdsize;
    uint32_t ilocalsym;
    uint32_t nlocalsym;
    uint32_t iextdefsym;
    uint32_t nextdefsym;
    uint32_t iundefsym;
    uint32_t nundefsym;
    uint32_t tocoff;
    uint32_t ntoc;
    uint32_t modtaboff;
    uint32_t nmodtab;
    uint32_t extrefsymoff;
    uint32_t nextrefsyms;
    uint32_t indirectsymoff;
    uint32_t nindirectsyms;
    uint32_t extreloff;
    uint32_t nextrel;
    uint32_t locreloff;
    uint32_t nlocrel;
};

struct nlist_64 {
    uint32_t n_strx;
    uint8_t n_type;
    uint8_t n_sect;
    uint16_t n_desc;
    uint64_t n_value;
};

struct rebinding {
    const char *name;
    void *replacement;
    void **replaced;
};

static void perform_rebinding_with_section(struct rebinding rebindings[], size_t rebindings_nel, struct section_64 *section, intptr_t slide, struct nlist_64 *symtab, char *strtab, uint32_t *indirect_symtab) {
    uint32_t *indirect_symbol_indices = indirect_symtab + section->reserved1;
    void **indirect_symbol_bindings = (void **)((uintptr_t)slide + section->addr);
    for (uint32_t i = 0; i < section->size / sizeof(void *); i++) {
        uint32_t symtab_index = indirect_symbol_indices[i];
        if (symtab_index == 0x80000000 || symtab_index == 0x40000000 || symtab_index == 0xC0000000) continue;
        uint32_t strtab_offset = symtab[symtab_index].n_strx;
        char *symbol_name = strtab + strtab_offset;
        if (strnlen(symbol_name, 2) < 2) continue;
        for (size_t j = 0; j < rebindings_nel; j++) {
            if (strcmp(&symbol_name[1], rebindings[j].name) == 0) {
                if (rebindings[j].replaced != NULL && indirect_symbol_bindings[i] != rebindings[j].replacement) {
                    *(rebindings[j].replaced) = indirect_symbol_bindings[i];
                }
                indirect_symbol_bindings[i] = rebindings[j].replacement;
                break;
            }
        }
    }
}

static void rebind_symbols_for_image(struct rebinding rebindings[], size_t rebindings_nel, const void *mh, intptr_t slide) {
    const struct mach_header_64 *header = (const struct mach_header_64 *)mh;
    if (!header || header->magic != 0xfeedfacf) return;
    struct load_command *cur_seg_cmd;
    struct segment_command_64 *linkedit_segment = NULL;
    struct symtab_command *symtab_cmd = NULL;
    struct dysymtab_command *dysymtab_cmd = NULL;
    uintptr_t cur = (uintptr_t)header + sizeof(struct mach_header_64);
    for (uint32_t i = 0; i < header->ncmds; i++, cur += cur_seg_cmd->cmdsize) {
        cur_seg_cmd = (struct load_command *)cur;
        if (cur_seg_cmd->cmd == 0x19) {
            struct segment_command_64 *seg = (struct segment_command_64 *)cur;
            if (strcmp(seg->segname, "__LINKEDIT") == 0) linkedit_segment = seg;
        } else if (cur_seg_cmd->cmd == 0x2) {
            symtab_cmd = (struct symtab_command *)cur;
        } else if (cur_seg_cmd->cmd == 0xb) {
            dysymtab_cmd = (struct dysymtab_command *)cur;
        }
    }
    if (!symtab_cmd || !dysymtab_cmd || !linkedit_segment || !dysymtab_cmd->nindirectsyms) return;
    uintptr_t linkedit_base = (uintptr_t)slide + linkedit_segment->vmaddr - linkedit_segment->fileoff;
    struct nlist_64 *symtab = (struct nlist_64 *)(linkedit_base + symtab_cmd->symoff);
    char *strtab = (char *)(linkedit_base + symtab_cmd->stroff);
    uint32_t *indirect_symtab = (uint32_t *)(linkedit_base + dysymtab_cmd->indirectsymoff);
    cur = (uintptr_t)header + sizeof(struct mach_header_64);
    for (uint32_t i = 0; i < header->ncmds; i++, cur += cur_seg_cmd->cmdsize) {
        cur_seg_cmd = (struct load_command *)cur;
        if (cur_seg_cmd->cmd == 0x19) {
            struct segment_command_64 *seg = (struct segment_command_64 *)cur;
            if (strcmp(seg->segname, "__DATA") != 0 && strcmp(seg->segname, "__DATA_CONST") != 0) continue;
            for (uint32_t j = 0; j < seg->nsects; j++) {
                struct section_64 *sect = (struct section_64 *)(cur + sizeof(struct segment_command_64)) + j;
                uint32_t flag = sect->flags & 0xff;
                if (flag == 0x7 || flag == 0x6) {
                    perform_rebinding_with_section(rebindings, rebindings_nel, sect, slide, symtab, strtab, indirect_symtab);
                }
            }
        }
    }
}

typedef void (*set_int_t)(int);
static set_int_t orig_set_targetFrameRate = NULL;
static set_int_t orig_set_vSyncCount = NULL;

static void my_set_targetFrameRate(int value) {
    if (orig_set_targetFrameRate) {
        orig_set_targetFrameRate(120);
    }
}

static void my_set_vSyncCount(int value) {
    if (orig_set_vSyncCount) {
        orig_set_vSyncCount(0);
    }
}

typedef void* (*resolve_icall_t)(const char*);
static resolve_icall_t orig_il2cpp_resolve_icall = NULL;

static void* my_il2cpp_resolve_icall(const char* name) {
    void* res = orig_il2cpp_resolve_icall ? orig_il2cpp_resolve_icall(name) : NULL;
    if (res && name) {
        if (strcmp(name, "UnityEngine.Application::set_targetFrameRate(System.Int32)") == 0) {
            orig_set_targetFrameRate = (set_int_t)res;
            return (void*)my_set_targetFrameRate;
        }
        if (strcmp(name, "UnityEngine.QualitySettings::set_vSyncCount(System.Int32)") == 0) {
            orig_set_vSyncCount = (set_int_t)res;
            return (void*)my_set_vSyncCount;
        }
    }
    return res;
}

static void image_added(const void *mh, intptr_t slide) {
    struct rebinding r[] = {{"il2cpp_resolve_icall", (void *)my_il2cpp_resolve_icall, (void **)&orig_il2cpp_resolve_icall}};
    rebind_symbols_for_image(r, 1, mh, slide);
}

__attribute__((constructor))
static void init_fps_unlocker(void) {
    _dyld_register_func_for_add_image(image_added);
}
