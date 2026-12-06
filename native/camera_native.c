#define WIN32_LEAN_AND_MEAN
#include "camera_native.h"
#include <bcrypt.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef void (*NativeProcedure)(void *);
typedef void (*NativeFollow)(const float *,void *);
typedef HWND (WINAPI *NativeForeground)(void);
typedef struct {uint32_t rva,size;const char *sha256;} NativeFunction;
typedef struct {
    const char *exe_sha256;
    NativeFunction functions[2]; /* complete behaviour update and yaw-only setter */
    uint32_t vmt_rva,input_rva,viewport_rva,keyboard_rva,mouse_rva,callback_rva,ui_rva,player_rva,hwnd_rva;
    uint32_t native_follow_rva,manual_rva,cursor_mode_rva,controller_mode_rva;
    unsigned char prefix[17];
} NativeModel;
static const NativeModel reviewed={
    "af9033c7857565ddf2e842a486b0a158b32375a8f95e18b69f4e171b919b6f70",
    {{0xc1cf0,4294,"754ddc45fc61e06d2e022de2611c9a7107ca661e1fbef99c3b36fe78884e4b3e"},
     {0xbf480,345,"99802aa57296a7cdc692aaa986a483ebe4b87c3ab8f09eb7582a80f57b825726"}},
    0x309da0,0x11ef40,0x4efc90,0x49a980,0x49aa60,0x499920,0x4efd70,0x4f0830,0x499570,
    0x4efcb0,0x4efd00,0x4efd10,0x49cd90,
    {0x55,0x48,0x89,0xe5,0x48,0x8d,0x64,0x24,0x80,0x48,0x89,0x5d,0xa0,0x48,0x89,0x4d,0xf8}
};
static unsigned char *native_image;
static NativeModel active_model;
static NativeProcedure original_step;
static NativeFollow native_follow;
static NativeForeground native_foreground=GetForegroundWindow;
static volatile LONG native_enabled;
static ZhLogger native_log;
static volatile LONG seen_reasons,entry_logged,allow_logged;

/* Read only committed readable ranges, including every crossed region. */
static BOOL accessible(const void *pointer,size_t bytes,BOOL executable,BOOL writable) {
    uintptr_t cursor=(uintptr_t)pointer;
    if(!cursor || !bytes || cursor>UINTPTR_MAX-bytes) return FALSE;
    uintptr_t end=cursor+bytes;
    while(cursor<end) {
        MEMORY_BASIC_INFORMATION info;
        if(VirtualQuery((void*)cursor,&info,sizeof(info))!=sizeof(info) || info.State!=MEM_COMMIT ||
           info.Protect&(PAGE_GUARD|PAGE_NOACCESS)) return FALSE;
        DWORD p=info.Protect&0xff;
        BOOL read=p==PAGE_READONLY || p==PAGE_READWRITE || p==PAGE_WRITECOPY ||
                  p==PAGE_EXECUTE_READ || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY;
        BOOL execute=p==PAGE_EXECUTE_READ || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY;
        BOOL write=p==PAGE_READWRITE || p==PAGE_WRITECOPY || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY;
        if(!read || (executable && !execute) || (writable && !write)) return FALSE;
        uintptr_t region=(uintptr_t)info.BaseAddress;
        if(region>UINTPTR_MAX-info.RegionSize || region+info.RegionSize<=cursor) return FALSE;
        cursor=region+info.RegionSize;
    }
    return TRUE;
}
static BOOL range_at(uintptr_t base,size_t offset,size_t size,BOOL executable) {
    return base && base<=UINTPTR_MAX-offset && accessible((void*)(base+offset),size,executable,FALSE);
}
static BOOL read_at(uintptr_t base,size_t offset,void *out,size_t size) {
    if(!range_at(base,offset,size,FALSE)) return FALSE;
    memcpy(out,(void*)(base+offset),size);return TRUE;
}
static BOOL sha256_hex(const unsigned char *data,size_t size,char hex[65]) {
    if(size>0xffffffffu) return FALSE;
    BCRYPT_ALG_HANDLE algorithm=NULL;BCRYPT_HASH_HANDLE hash=NULL;unsigned char digest[32];BOOL ok=FALSE;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0)<0) goto done;
    if(BCryptCreateHash(algorithm,&hash,NULL,0,NULL,0,0)<0 ||
       BCryptHashData(hash,(PUCHAR)data,(ULONG)size,0)<0 || BCryptFinishHash(hash,digest,32,0)<0) goto done;
    for(unsigned i=0;i<32;i++) sprintf(hex+i*2,"%02x",digest[i]);
    hex[64]=0;ok=TRUE;
done:
    if(hash) BCryptDestroyHash(hash);
    if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
    return ok;
}
typedef enum {
    CAMERA_ALLOW,CAMERA_DISABLED,CAMERA_CALLBACK,CAMERA_GUI,CAMERA_UI,CAMERA_PAUSED,CAMERA_PLAYER,
    CAMERA_CONTROLLER,CAMERA_SCENE,CAMERA_TARGET,CAMERA_MANUAL,CAMERA_NATIVE,CAMERA_DIRECTION,CAMERA_FOREGROUND
} CameraReason;
typedef struct {
    uintptr_t camera,player,controller,scene,ui;
    float body[3],forward[3],yaw[2];
    unsigned char paused,suspended,disabled,native_option,interaction,cursor_mode;
    BOOL keyboard_match,mouse_match,owner_match;
} CameraSample;
/* Native 19f00 reads components +0 and +8 for yaw (the X/Z plane). */
static BOOL valid_direction(const float value[3]) {
    float plane=value[0]*value[0]+value[2]*value[2];
    return isfinite(value[0]) && isfinite(value[1]) && isfinite(value[2]) && isfinite(plane) && plane>=1e-12f;
}
static CameraReason camera_policy(void *self,HWND foreground,BOOL query_foreground,CameraSample *sample) {
    uintptr_t image=(uintptr_t)native_image,viewport=0,keyboard=0,mouse=0,callback=0,ui=0,player=0,controller=0;
    uintptr_t actor=0,scene=0,ui_scene=0,scene_camera=0,camera_scene=0;HWND window=NULL;
    unsigned char preview=0,manual=0,controller_mode=0,compensating=0;DWORD df4=0,df8=0;
    if(!InterlockedCompareExchange(&native_enabled,0,0)) return CAMERA_DISABLED;
    if(!read_at(image,active_model.callback_rva,&callback,sizeof(callback)) || callback!=image+active_model.input_rva)
        return CAMERA_CALLBACK;
    if(!read_at(image,active_model.viewport_rva,&viewport,sizeof(viewport)) || !viewport ||
       !read_at(image,active_model.keyboard_rva,&keyboard,sizeof(keyboard)) || keyboard!=viewport) return CAMERA_GUI;
    sample->keyboard_match=TRUE;
    /* Hover target is diagnostic only; keyboard focus and native suspension
     * are the reviewed modal-UI guards. Never capture or recenter the mouse. */
    if(read_at(image,active_model.mouse_rva,&mouse,sizeof(mouse))) sample->mouse_match=mouse==viewport;
    if(!read_at(image,active_model.ui_rva,&ui,sizeof(ui)) || !ui ||
       !read_at(ui,0xac,&sample->paused,1) || !read_at(ui,0xaf,&sample->suspended,1) ||
       !read_at(ui,0xb0,&preview,1)) return CAMERA_UI;
    if(sample->paused || sample->suspended || preview) return CAMERA_PAUSED;
    if(!read_at(image,active_model.player_rva,&player,sizeof(player)) || !player ||
       !read_at(player,0xd40,&controller,sizeof(controller)) || !controller || controller!=(uintptr_t)self ||
       !read_at(controller,0x28,&actor,sizeof(actor)) || actor!=player) return CAMERA_PLAYER;
    if(!read_at(controller,0x58,&sample->disabled,1) || sample->disabled) return CAMERA_CONTROLLER;
    uintptr_t vmt=0,method=0;
    if(!read_at(controller,0,&vmt,sizeof(vmt)) || vmt!=image+active_model.vmt_rva ||
       !read_at(vmt,0xf0,&method,sizeof(method)) || method!=image+active_model.functions[0].rva) return CAMERA_CONTROLLER;
    if(!read_at(player,0xdf4,&df4,sizeof(df4)) || !read_at(player,0xdf8,&df8,sizeof(df8)) ||
       (df4&0x800u) || (df8&0x100u)) return CAMERA_PLAYER;
    if(!read_at(controller,0x898,&scene,sizeof(scene)) || !scene ||
       !read_at(ui,0x60,&ui_scene,sizeof(ui_scene)) || ui_scene!=scene) return CAMERA_SCENE;
    if(!read_at(ui,0x48,&sample->camera,sizeof(sample->camera)) || !sample->camera ||
       !read_at(scene,0x1f8,&scene_camera,sizeof(scene_camera)) || scene_camera!=sample->camera ||
       !read_at(sample->camera,0x128,&camera_scene,sizeof(camera_scene)) || camera_scene!=scene ||
       sample->camera>UINTPTR_MAX-0xb0 ||
       !accessible((void*)(sample->camera+0xb0),8,FALSE,TRUE) ||
       !read_at(sample->camera,0xf8,sample->forward,sizeof(sample->forward)) || !valid_direction(sample->forward) ||
       !read_at(sample->camera,0xb0,sample->yaw,sizeof(sample->yaw)) ||
       !isfinite(sample->yaw[0]) || !isfinite(sample->yaw[1])) return CAMERA_TARGET;
    sample->owner_match=TRUE;
    sample->player=player;sample->controller=controller;sample->scene=scene;sample->ui=ui;
    if(!read_at(image,active_model.manual_rva,&manual,1) || !read_at(image,active_model.cursor_mode_rva,&sample->cursor_mode,1) ||
       !read_at(image,active_model.controller_mode_rva,&controller_mode,1) ||
       !read_at(sample->camera,0x223,&compensating,1) || manual || controller_mode || compensating)
        return CAMERA_MANUAL;
    /* Native option, interaction and cursor submode are diagnostic only.
     * Whether the original update changed yaw is observed, never inferred
     * from a mode flag or from reaching an optional inner procedure. */
    if(!read_at(image,active_model.native_follow_rva,&sample->native_option,1) ||
       !read_at(controller,0x96e,&sample->interaction,1)) return CAMERA_CONTROLLER;
    if(!read_at(player,0xa08,sample->body,sizeof(sample->body)) || !valid_direction(sample->body)) return CAMERA_DIRECTION;
    if(!read_at(image,active_model.hwnd_rva,&window,sizeof(window)) || !window) return CAMERA_FOREGROUND;
    if(query_foreground) foreground=native_foreground?native_foreground():NULL;
    return foreground==window?CAMERA_ALLOW:CAMERA_FOREGROUND;
}
static void step_with_camera(void *self,uintptr_t caller,HWND foreground,BOOL query_foreground) {
    if(native_log && !InterlockedCompareExchange(&entry_logged,TRUE,FALSE))
        native_log("Automatic camera body hook reached; caller=%x vmt_f0=%x.",
            native_image && caller>=(uintptr_t)native_image?(unsigned)(caller-(uintptr_t)native_image):0,
            active_model.functions[0].rva);
    CameraSample before={0},sample={0};
    CameraReason before_reason=CAMERA_DISABLED;
    if(native_image && native_follow && original_step) before_reason=camera_policy(self,foreground,query_foreground,&before);
    /* Preserve the complete reviewed VMT+f0 behaviour procedure exactly once,
     * including its normal 12fe==0 early-return path through bfea0. */
    if(original_step) original_step(self);
    if(native_image && native_follow && original_step) {
        CameraReason reason=camera_policy(self,foreground,query_foreground,&sample);
        if(reason==CAMERA_ALLOW && before_reason!=CAMERA_ALLOW) reason=before_reason;
        if(reason==CAMERA_ALLOW && (before.player!=sample.player || before.controller!=sample.controller ||
           before.scene!=sample.scene || before.ui!=sample.ui || before.camera!=sample.camera)) reason=CAMERA_TARGET;
        /* Compare exact bytes. Any native yaw change has priority. If the
         * original setter produced the same bytes, another call is idempotent:
         * bf480 derives yaw from body/current-forward, not from the old target. */
        if(reason==CAMERA_ALLOW && memcmp(before.yaw,sample.yaw,sizeof(sample.yaw))) reason=CAMERA_NATIVE;
        if(native_log && !(InterlockedOr(&seen_reasons,1L<<reason)&(1L<<reason)))
            native_log("Automatic camera body policy=%u; keyboard=%u mouse=%u owner=%u paused=%u suspended=%u disabled=%u native=%u interaction=%u cursor_latch=%u.",
                (unsigned)reason,(unsigned)sample.keyboard_match,(unsigned)sample.mouse_match,(unsigned)sample.owner_match,
                (unsigned)sample.paused,(unsigned)sample.suspended,(unsigned)sample.disabled,
                (unsigned)sample.native_option,(unsigned)sample.interaction,(unsigned)sample.cursor_mode);
        if(reason==CAMERA_NATIVE && native_log && !(InterlockedOr(&seen_reasons,1L<<14)&(1L<<14)))
            native_log("Automatic camera original yaw priority: (%.6f,%.6f)->(%.6f,%.6f); custom update skipped.",
                (double)before.yaw[0],(double)before.yaw[1],(double)sample.yaw[0],(double)sample.yaw[1]);
        if(reason==CAMERA_ALLOW) {
            native_follow(sample.body,(void*)sample.camera);
            if(native_log && !InterlockedCompareExchange(&allow_logged,TRUE,FALSE)) {
                float after[2]={0};read_at(sample.camera,0xb0,after,sizeof(after));
                native_log("Automatic camera body first update: owner=%u body=(%.6f,%.6f,%.6f) yaw=(%.6f,%.6f)->(%.6f,%.6f).",
                    (unsigned)sample.owner_match,(double)sample.body[0],(double)sample.body[1],(double)sample.body[2],
                    (double)sample.yaw[0],(double)sample.yaw[1],(double)after[0],(double)after[1]);
            }
        }
    }
}
__declspec(noinline) static void step_hook(void *self) {
    step_with_camera(self,(uintptr_t)__builtin_return_address(0),NULL,TRUE);
}
static BOOL prepare_model(unsigned char *image,const char *exe_sha256,ZhLogger logger,
    ZhCameraHookSpec *spec,const NativeModel *model) {
    if(!image || !exe_sha256 || !spec || !model || strcmp(exe_sha256,model->exe_sha256)) return FALSE;
    uintptr_t base=(uintptr_t)image;char digest[65];
    for(unsigned i=0;i<2;i++) {
        const NativeFunction *fn=&model->functions[i];
        if(!range_at(base,fn->rva,fn->size,TRUE) ||
           !sha256_hex((unsigned char*)(base+fn->rva),fn->size,digest) || strcmp(digest,fn->sha256)) return FALSE;
    }
    if(memcmp(image+model->functions[0].rva,model->prefix,sizeof(model->prefix))) return FALSE;
    uintptr_t method=0;
    if(!read_at(base,(size_t)model->vmt_rva+0xf0,&method,sizeof(method)) || method!=base+model->functions[0].rva) return FALSE;
    const uint32_t slots[]={model->viewport_rva,model->keyboard_rva,model->mouse_rva,model->callback_rva,
        model->ui_rva,model->player_rva,model->hwnd_rva,model->native_follow_rva,model->manual_rva,
        model->cursor_mode_rva,model->controller_mode_rva};
    for(unsigned i=0;i<sizeof(slots)/sizeof(slots[0]);i++)
        if(!range_at(base,slots[i],i<7?sizeof(void*):1,FALSE)) return FALSE;
    ZhCameraHookSpec candidate={.rva=model->functions[0].rva,.size=sizeof(model->prefix),
        .replacement=step_hook,.original=(void**)&original_step};
    memcpy(candidate.signature,model->prefix,sizeof(model->prefix));
    original_step=NULL;native_follow=(NativeFollow)(base+model->functions[1].rva);
    native_foreground=GetForegroundWindow;
    native_image=image;active_model=*model;native_log=logger;
    InterlockedExchange(&seen_reasons,0);InterlockedExchange(&entry_logged,FALSE);InterlockedExchange(&allow_logged,FALSE);
    InterlockedExchange(&native_enabled,FALSE);*spec=candidate;
    if(native_log) native_log("Automatic camera body contract verified: step=%x vmt=%x slot=f0 yaw=%x; complete update, no input hook or native flag writes.",
        model->functions[0].rva,model->vmt_rva,model->functions[1].rva);
    return TRUE;
}
BOOL zh_camera_native_prepare(unsigned char *image,const char *exe_sha256,ZhLogger logger,ZhCameraHookSpec *spec) {
    return prepare_model(image,exe_sha256,logger,spec,&reviewed);
}
void zh_camera_native_set(BOOL enabled) {
    LONG value=enabled?TRUE:FALSE;
    if(InterlockedExchange(&native_enabled,value)!=value && native_log)
        native_log("Automatic camera body policy applied=%u; original input and cursor behavior retained.",(unsigned)value);
}
