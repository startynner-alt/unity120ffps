#include <stdint.h>
#include <stdbool.h>

typedef struct objc_class *Class;
typedef struct objc_selector *SEL;
typedef struct objc_method *Method;
typedef void (*IMP)(void);

extern Class objc_getClass(const char *name);
extern SEL sel_registerName(const char *str);
extern Method class_getInstanceMethod(Class cls, SEL name);
extern IMP method_getImplementation(Method m);
extern IMP method_setImplementation(Method m, IMP imp);

typedef struct {
    float minimum;
    float maximum;
    float preferred;
} CAFrameRateRange;

static void (*orig_setPreferredFramesPerSecond)(void *self, SEL _cmd, long fps) = 0;
static void (*orig_setPreferredFrameRateRange)(void *self, SEL _cmd, CAFrameRateRange range) = 0;

static void my_setPreferredFramesPerSecond(void *self, SEL _cmd, long fps) {
    if (orig_setPreferredFramesPerSecond) {
        orig_setPreferredFramesPerSecond(self, _cmd, 120);
    }
}

static void my_setPreferredFrameRateRange(void *self, SEL _cmd, CAFrameRateRange range) {
    if (orig_setPreferredFrameRateRange) {
        CAFrameRateRange high = {120.0f, 120.0f, 120.0f};
        orig_setPreferredFrameRateRange(self, _cmd, high);
    }
}

__attribute__((constructor))
static void init_displaylink_120fps(void) {
    Class cls = objc_getClass("CADisplayLink");
    if (!cls) return;

    SEL selFPS = sel_registerName("setPreferredFramesPerSecond:");
    Method mFPS = class_getInstanceMethod(cls, selFPS);
    if (mFPS) {
        orig_setPreferredFramesPerSecond = (void (*)(void *, SEL, long))method_getImplementation(mFPS);
        method_setImplementation(mFPS, (IMP)my_setPreferredFramesPerSecond);
    }

    SEL selRange = sel_registerName("setPreferredFrameRateRange:");
    Method mRange = class_getInstanceMethod(cls, selRange);
    if (mRange) {
        orig_setPreferredFrameRateRange = (void (*)(void *, SEL, CAFrameRateRange))method_getImplementation(mRange);
        method_setImplementation(mRange, (IMP)my_setPreferredFrameRateRange);
    }
}
