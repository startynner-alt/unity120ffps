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
