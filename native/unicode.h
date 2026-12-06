#ifndef EXANIMA_ZH_UNICODE_H
#define EXANIMA_ZH_UNICODE_H
#include <windows.h>
#include <stdint.h>
#include <stddef.h>
typedef struct { uint32_t legacy_rva,current_rva; } ZhScopeRva;
typedef struct {
    uint32_t font_slot,begin,end,uv,vertex,color,batch_count,gui_slot,current_color;
    const ZhScopeRva *scopes;
    size_t scope_count;
    BOOL remap_scopes;
} ZhEngineLayout;
typedef void (*ZhLogger)(const char*,...);
/* Copy before the first zh_load; scopes must outlive the loaded dictionary. */
void zh_set_layout(const ZhEngineLayout *layout);
BOOL zh_load(HMODULE module, unsigned char *image, ZhLogger logger);
int zh_width(const char *source, void *font);
BOOL zh_draw(const char *source, float x, float y, BOOL batched, float *right);
BOOL zh_draw_clipped(const char *source,float x,float y,float width,BOOL centered,float *right);
BOOL zh_measure_text(void *renderer,const char *source,int x,int y);
BOOL zh_draw_text(void *renderer,const char *source,int x,int y,int skip,const void *selection);
BOOL zh_has_translation(const char *source);
int zh_draw_block(const char *source,int length,float x,float y,int width,int height,int skip,BOOL centered);
int zh_block_lines(const char *source,int length,int width,void *font);
BOOL zh_menu_art_ready(void);
BOOL zh_menu_has_label(const char *source);
BOOL zh_draw_menu(const char *source,float x,float y,int original_width,int original_quad_height);
#endif
