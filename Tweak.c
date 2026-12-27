#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>
#include <stdlib.h>

struct rebinding {
    const char *name;
    void *replacement;
    void **replaced;
};

#ifdef __LP64__
typedef struct mach_header_64 mach_header_t;
typedef struct segment_command_64 segment_command_t;
typedef struct section_64 section_t;
typedef struct nlist_64 nlist_t;
#define LC_SEGMENT_ARCH_DEPENDENT LC_SEGMENT_64
#else
typedef struct mach_header mach_header_t;
typedef struct segment_command segment_command_t;
typedef struct section section_t;
typedef struct nlist nlist_t;
#define LC_SEGMENT_ARCH_DEPENDENT LC_SEGMENT
#endif

static void perform_rebinding_with_section(struct rebinding rebindings[], size_t rebindings_nel, section_t *section, intptr_t slide, nlist_t *symtab, char *strtab, uint32_t *indirect_symtab) {
    uint32_t *indirect_symbol_indices = indirect_symtab + section->reserved1;
    void **indirect_symbol_bindings = (void **)((uintptr_t)slide + section->addr);
    for (uint i = 0; i < section->size / sizeof(void *); i++) {
        uint32_t symtab_index = indirect_symbol_indices[i];
        if (symtab_index == INDIRECT_SYMBOL_ABS || symtab_index == INDIRECT_SYMBOL_LOCAL || symtab_index == (INDIRECT_SYMBOL_LOCAL | INDIRECT_SYMBOL_ABS)) continue;
        uint32_t strtab_offset = symtab[symtab_index].n_un.n_strx;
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

static void rebind_symbols_for_image(struct rebinding rebindings[], size_t rebindings_nel, const struct mach_header *header, intptr_t slide) {
    Dl_info info;
    if (dladdr(header, &info) == 0) return;
    segment_command_t *cur_seg_cmd;
    segment_command_t *linkedit_segment = NULL;
    struct symtab_command* symtab_cmd = NULL;
    struct dysymtab_command* dysymtab_cmd = NULL;
    uintptr_t cur = (uintptr_t)header + sizeof(mach_header_t);
    for (uint i = 0; i < header->ncmds; i++, cur += cur_seg_cmd->cmdsize) {
        cur_seg_cmd = (segment_command_t *)cur;
        if (cur_seg_cmd->cmd == LC_SEGMENT_ARCH_DEPENDENT) {
            if (strcmp(cur_seg_cmd->segname, SEG_LINKEDIT) == 0) linkedit_segment = cur_seg_cmd;
        } else if (cur_seg_cmd->cmd == LC_SYMTAB) {
            symtab_cmd = (struct symtab_command*)cur_seg_cmd;
        } else if (cur_seg_cmd->cmd == LC_DYSYMTAB) {
            dysymtab_cmd = (struct dysymtab_command*)cur_seg_cmd;
        }
    }
    if (!symtab_cmd || !dysymtab_cmd || !linkedit_segment || !dysymtab_cmd->nindirectsyms) return;
    uintptr_t linkedit_base = (uintptr_t)slide + linkedit_segment->vmaddr - linkedit_segment->fileoff;
    nlist_t *symtab = (nlist_t *)(linkedit_base + symtab_cmd->symoff);
    char *strtab = (char *)(linkedit_base + symtab_cmd->stroff);
    uint32_t *indirect_symtab = (uint32_t *)(linkedit_base + dysymtab_cmd->indirectsymoff);
    cur = (uintptr_t)header + sizeof(mach_header_t);
    for (uint i = 0; i < header->ncmds; i++, cur += cur_seg_cmd->cmdsize) {
        cur_seg_cmd = (segment_command_t *)cur;
        if (cur_seg_cmd->cmd == LC_SEGMENT_ARCH_DEPENDENT) {
            if (strcmp(cur_seg_cmd->segname, SEG_DATA) != 0 && strcmp(cur_seg_cmd->segname, "__DATA_CONST") != 0) continue;
            for (uint j = 0; j < cur_seg_cmd->nsects; j++) {
                section_t *sect = (section_t *)(cur + sizeof(segment_command_t)) + j;
                if ((sect->flags & SECTION_TYPE) == S_LAZY_SYMBOL_POINTERS || (sect->flags & SECTION_TYPE) == S_NON_LAZY_SYMBOL_POINTERS) {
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

static void image_added(const struct mach_header *header, intptr_t slide) {
    struct rebinding r[] = {{"il2cpp_resolve_icall", (void *)my_il2cpp_resolve_icall, (void **)&orig_il2cpp_resolve_icall}};
    rebind_symbols_for_image(r, 1, header, slide);
}

__attribute__((constructor))
static void init_fps_unlocker(void) {
    _dyld_register_func_for_add_image(image_added);
}
