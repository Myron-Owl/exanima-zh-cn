// Exercise the actual artwork loader/quad builder against owned engine and GL mocks.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
static GLint mock_active=0x84c1,mock_bound[2]={77,88};
static HGLRC WINAPI mock_context(void) {return (HGLRC)(uintptr_t)1;}
static void APIENTRY mock_get(GLenum key,GLint *out) {*out=key==0x84e0?mock_active:mock_bound[mock_active-0x84c0];}
static void APIENTRY mock_bind(GLenum kind,GLuint value) {(void)kind;mock_bound[mock_active-0x84c0]=(GLint)value;}
static void APIENTRY mock_active_texture(GLenum unit) {mock_active=(GLint)unit;}
#define wglGetCurrentContext mock_context
#define glGetIntegerv mock_get
#define glBindTexture mock_bind
#include "unicode.c"

static unsigned begins,ends,vertices,uvs;
static float positions[4][2],coords[4][2];
static int expected_texture;
static BOOL wrong_texture;
static void quiet(const char *format,...) {(void)format;}
static void engine_begin(void) {begins++;*(int*)(image_base+engine_layout.batch_count)=0;}
static void engine_end(void) {ends++;if(mock_bound[0]!=expected_texture) wrong_texture=TRUE;}
static void engine_uv(float u,float v) {if(uvs<4) {coords[uvs][0]=u;coords[uvs][1]=v;}uvs++;}
static void engine_vertex(float x,float y) {if(vertices<4) {positions[vertices][0]=x;positions[vertices][1]=y;}vertices++;}
static void thunk(unsigned char *at,void *function) {
    unsigned char code[14]={0xff,0x25,0,0,0,0};memcpy(code+6,&function,8);memcpy(at,code,14);
}
static void source_text(void *memory,const char *text) {
    int64_t refs=-1,length=(int64_t)strlen(text);
    memcpy(memory,&refs,8);memcpy((char*)memory+8,&length,8);strcpy((char*)memory+16,text);
}
static BOOL nearly_equal(float a,float b) {return fabsf(a-b)<.002f;}
int main(int argc,char **argv) {
    BOOL fallback=argc==2 && !strcmp(argv[1],"--expect-fallback");
    unsigned char *memory=VirtualAlloc(NULL,0x600000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    if(!memory) return 1;
    ZhEngineLayout layout={.font_slot=0x4000,.begin=0x1000,.end=0x1100,.uv=0x1200,.vertex=0x1300,
        .color=0x1400,.batch_count=0x3000,.gui_slot=0x5000,.current_color=0x3010};
    zh_set_layout(&layout);
    thunk(memory+layout.begin,engine_begin);thunk(memory+layout.end,engine_end);
    thunk(memory+layout.uv,engine_uv);thunk(memory+layout.vertex,engine_vertex);
    if(!zh_load(GetModuleHandleW(NULL),memory,quiet)) return 2;
    unsigned char source[128];source_text(source,"SETTINGS");
    if(!zh_has_translation((char*)source+16)) return 3;
    if(fallback) {
        if(zh_menu_art_ready() || zh_draw_menu((char*)source+16,0,0,320,72)) return 4;
        puts("OPTIONAL_MENU_FALLBACK_WITH_CORE_TEXT_PASSED");return 0;
    }
    if(!zh_menu_art_ready() || menu_count!=14 || menu_page_count!=2) return 5;
    menu_context=mock_context();active_texture=mock_active_texture;
    for(uint32_t i=0;i<menu_page_count;i++) menu_textures[i]=100+i;
    uint32_t color=0x80402010;memcpy(memory+layout.current_color,&color,4);
    unsigned draws=0;
    for(uint32_t i=0;i<menu_count;i++) for(int height=48;height<=120;height+=36) {
        const MenuSprite *s=menu_sprites+i;
        source_text(source,s->source);const char *text=(char*)source+16;
        begins=ends=vertices=uvs=0;wrong_texture=FALSE;expected_texture=100+(int)s->page;
        mock_active=0x84c1;mock_bound[0]=77;mock_bound[1]=88;
        if(!zh_menu_has_label(text) || !zh_draw_menu(text,100,600,320,height)) return 6;
        if(begins!=1 || ends!=1 || vertices!=4 || uvs!=4 || wrong_texture) return 7;
        if(mock_active!=0x84c1 || mock_bound[0]!=77 || mock_bound[1]!=88) return 8;
        if(memcmp(memory+layout.current_color,&color,4)) return 9;
        float scale=(height*(73.f/128.f))/s->ink_height;
        float center=positions[0][0]+(s->ink_x+s->ink_width*.5f)*scale;
        float vertical=positions[0][1]+(s->ink_y+s->ink_height*.5f)*scale;
        if(!nearly_equal(center,260) || !nearly_equal(vertical,600-height*(62.5f/128.f))) return 10;
        if(!nearly_equal((positions[2][0]-positions[0][0])/s->width,scale) ||
           !nearly_equal((positions[2][1]-positions[0][1])/s->height,scale)) return 11;
        for(unsigned j=0;j<4;j++) if(coords[j][0]<0 || coords[j][0]>1 || coords[j][1]<0 || coords[j][1]>1) return 12;
        draws++;
    }
    const char *unknown[]={"UNKNOWN","EXIT NOW","continue","NEW CAREER!",""};
    for(size_t i=0;i<sizeof(unknown)/sizeof(unknown[0]);i++) {
        source_text(source,unknown[i]);if(zh_menu_has_label((char*)source+16) || zh_draw_menu((char*)source+16,0,0,320,72)) return 13;
    }
    source_text(source,"BEGIN");const char *text=(char*)source+16;
    if(zh_draw_menu(text,NAN,0,320,72) || zh_draw_menu(text,0,INFINITY,320,72) ||
       zh_draw_menu(text,0,0,0,72) || zh_draw_menu(text,0,0,320,0) || zh_draw_menu(text,0,0,320,1025)) return 14;
    menu_texture_failure=TRUE;if(zh_draw_menu(text,0,0,320,72)) return 15;
    source_text(source,"SETTINGS");if(!zh_has_translation((char*)source+16) || texture_failure) return 16;
    printf("MENU_ART_DRAW_CASES_PASSED=%u; TINT_TEXTURE_ASPECT_CENTER_AND_FALLBACK_PASSED\n",draws);
    return 0;
}
