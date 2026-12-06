#ifndef EXANIMA_ZH_CAMERA_FEATURE_H
#define EXANIMA_ZH_CAMERA_FEATURE_H
#include "unicode.h"

/* The runtime prepares code trampolines, fills
 * *original, then installs every optional hook as one paused-thread transaction.
 * Preparing does not write game data. */
typedef struct {
    uint32_t rva;
    size_t size;
    unsigned char signature[24];
    void *replacement;
    void **original;
} ZhCameraHookSpec;

/* *count is available capacity on entry, returned hook count on success (2),
 * and zero on failure. Only the exact reviewed Steam g image is admitted. */
BOOL zh_camera_feature_prepare(HMODULE module,unsigned char *image,const char *exe_sha256,
    ZhLogger logger,void (*update_native)(BOOL),ZhCameraHookSpec *specs,size_t *count);
/* Call only after the entire optional hook transaction succeeds. Apply/Cancel
 * keep the adapter's enabled state consistent with the saved preference. */
void zh_camera_feature_sync_native(void);
#endif
