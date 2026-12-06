#ifndef EXANIMA_ZH_CAMERA_NATIVE_H
#define EXANIMA_ZH_CAMERA_NATIVE_H
#include "camera_feature.h"

/* Prepare only. The runtime installs the exact gameplay procedure hook with
 * the settings hooks, then applies the saved preference. No input import hook. */
BOOL zh_camera_native_prepare(unsigned char *image,const char *exe_sha256,ZhLogger logger,
    ZhCameraHookSpec *spec);
/* Changes only plugin-local policy; never writes game or Windows key state. */
void zh_camera_native_set(BOOL enabled);
#endif
