// Exercise the actual artwork loader/quad builder against owned engine and GL mocks.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <GL/gl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
static GLint mock_active=0x84c1,mock_bound[2]={77,88};
static GLint mock_pbo=17,mock_unpack=8,mock_row=123,mock_skip_rows=4,mock_skip_pixels=7;
static GLint mock_width[4][8],mock_height[4][8],mock_min_filter[4],mock_max_level[4];
static int mock_fail_level=-1,mock_alloc_budget=-1,mock_alloc_fail_call=-1,mock_alloc_calls;
static unsigned mock_uploads;
static BOOL mock_upload_state_error,mock_premultiplied_error;
static HGLRC WINAPI mock_context(void) {return (HGLRC)(uintptr_t)1;}
static void APIENTRY mock_get(GLenum key,GLint *out) {
    switch(key) {
    case 0x84e0:*out=mock_active;break;
    case 0x88ef:*out=mock_pbo;break;
    case GL_UNPACK_ALIGNMENT:*out=mock_unpack;break;
    case GL_UNPACK_ROW_LENGTH:*out=mock_row;break;
    case GL_UNPACK_SKIP_ROWS:*out=mock_skip_rows;break;
    case GL_UNPACK_SKIP_PIXELS:*out=mock_skip_pixels;break;
    default:*out=mock_bound[mock_active-0x84c0];break;
    }
}
static void APIENTRY mock_bind(GLenum kind,GLuint value) {(void)kind;mock_bound[mock_active-0x84c0]=(GLint)value;}
static void APIENTRY mock_active_texture(GLenum unit) {mock_active=(GLint)unit;}
static void APIENTRY mock_bind_buffer(GLenum target,GLuint value) {(void)target;mock_pbo=(GLint)value;}
static void APIENTRY mock_pixel_store(GLenum key,GLint value) {
    switch(key) {
    case GL_UNPACK_ALIGNMENT:mock_unpack=value;break;
    case GL_UNPACK_ROW_LENGTH:mock_row=value;break;
    case GL_UNPACK_SKIP_ROWS:mock_skip_rows=value;break;
    case GL_UNPACK_SKIP_PIXELS:mock_skip_pixels=value;break;
    }
}
static PROC WINAPI mock_proc(LPCSTR name) {
    if(!strcmp(name,"glBindBuffer")) return (PROC)(void*)mock_bind_buffer;
    if(!strcmp(name,"glActiveTexture")) return (PROC)(void*)mock_active_texture;
    return NULL;
}
static void APIENTRY mock_gen(GLsizei count,GLuint *out) {for(GLsizei i=0;i<count;i++) out[i]=100+(GLuint)i;}
static void APIENTRY mock_parameter(GLenum target,GLenum key,GLint value) {
    (void)target;unsigned texture=(unsigned)(mock_bound[0]-100);
    if(texture>=4) return;
    if(key==GL_TEXTURE_MIN_FILTER) mock_min_filter[texture]=value;
    if(key==0x813d) mock_max_level[texture]=value;
}
static void APIENTRY mock_image(GLenum target,GLint level,GLint format,GLsizei width,GLsizei height,
                               GLint border,GLenum layout,GLenum type,const GLvoid *pixels) {
    (void)target;(void)format;(void)border;(void)layout;(void)type;
    if(mock_active!=0x84c0 || mock_pbo || mock_unpack!=1 || mock_row || mock_skip_rows || mock_skip_pixels || !pixels)
        mock_upload_state_error=TRUE;
    if(pixels && width>0 && height>0) {
        const unsigned char *rgba=pixels;
        for(size_t i=0;i<(size_t)width*height;i++) for(unsigned c=0;c<3;c++)
            if(rgba[i*4+c]>rgba[i*4+3]) mock_premultiplied_error=TRUE;
    }
    unsigned texture=(unsigned)(mock_bound[0]-100);mock_uploads++;
    if(texture>=4 || level<0 || level>=8) return;
    if(mock_fail_level!=level) {mock_width[texture][level]=width;mock_height[texture][level]=height;}
}
static void APIENTRY mock_level(GLenum target,GLint level,GLenum key,GLint *out) {
    (void)target;unsigned texture=(unsigned)(mock_bound[0]-100);*out=0;
    if(texture<4 && level>=0 && level<8) *out=key==GL_TEXTURE_WIDTH?mock_width[texture][level]:mock_height[texture][level];
}
static void *mock_malloc(size_t size) {
    mock_alloc_calls++;
    if(mock_alloc_calls==mock_alloc_fail_call) return NULL;
    if(mock_alloc_budget==0) return NULL;
    if(mock_alloc_budget>0) mock_alloc_budget--;
    return malloc(size);
}
#define wglGetCurrentContext mock_context
#define wglGetProcAddress mock_proc
#define glGetIntegerv mock_get
#define glBindTexture mock_bind
#define glPixelStorei mock_pixel_store
#define glGenTextures mock_gen
#define glTexParameteri mock_parameter
#define glTexImage2D mock_image
#define glGetTexLevelParameteriv mock_level
#define malloc mock_malloc
#include "unicode.c"
#undef malloc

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
static BOOL verify_premultiplied_samples(void) {
    const unsigned char source[]={255,255,255,1,200,100,50,128,17,201,30,255,255,93,57,0};
    const unsigned char expected[]={1,1,1,1,100,50,25,128,17,201,30,255,0,0,0,0};
    unsigned char *out=menu_premultiply(source,4,1);
    if(!out || memcmp(out,expected,sizeof(expected))) {free(out);return FALSE;}free(out);
    unsigned char ramp[256*4];const unsigned char colors[3][3]={{255,255,255},{19,143,231},{200,100,50}};
    const unsigned backgrounds[]={0,19,67,128,231,255};
    for(unsigned color=0;color<3;color++) {
        for(unsigned alpha=0;alpha<256;alpha++) {
            memcpy(ramp+alpha*4,colors[color],3);ramp[alpha*4+3]=(unsigned char)alpha;
        }
        out=menu_premultiply(ramp,256,1);if(!out) return FALSE;
        for(unsigned alpha=0;alpha<256;alpha++) for(unsigned b=0;b<6;b++) for(unsigned c=0;c<3;c++) {
            // GPU ONE / ONE_MINUS_SRC_ALPHA must match ordinary straight-alpha
            // compositing on dark and light backgrounds within RGBA8 rounding.
            int actual=(out[alpha*4+c]*255+backgrounds[b]*(255-alpha)+127)/255;
            int ideal=(colors[color][c]*alpha+backgrounds[b]*(255-alpha)+127)/255;
            if(out[alpha*4+3]!=alpha || out[alpha*4+c]>alpha || abs(actual-ideal)>1) {free(out);return FALSE;}
        }
        free(out);
    }
    if(menu_premultiply(NULL,1,1) || menu_premultiply(source,0,1) || menu_premultiply(source,4097,1)) return FALSE;
    mock_alloc_budget=0;out=menu_premultiply(source,4,1);mock_alloc_budget=-1;
    if(out) {free(out);return FALSE;}
    return TRUE;
}
static BOOL verify_mip_samples(void) {
    const unsigned char hidden[]={17,93,201,255,255,0,255,0,0,255,0,0,255,255,0,0};
    unsigned char *out=menu_downsample(hidden,2,2);
    if(!out || memcmp(out,(unsigned char[]){17,93,201,64},4)) {free(out);return FALSE;}free(out);
    unsigned char transparent[16];memset(transparent,255,sizeof(transparent));
    for(unsigned i=3;i<16;i+=4) transparent[i]=0;
    out=menu_downsample(transparent,2,2);
    if(!out || memcmp(out,(unsigned char[]){0,0,0,0},4)) {free(out);return FALSE;}free(out);
    unsigned char checker[16*16*4];
    for(unsigned y=0;y<16;y++) for(unsigned x=0;x<16;x++) {
        unsigned char *p=checker+(y*16+x)*4;p[0]=255;p[1]=p[2]=((x+y)&1)?0:255;p[3]=((x+y)&1)?0:255;
    }
    const unsigned char *previous=checker;unsigned char *owned=NULL;uint32_t dimension=16;
    for(unsigned level=0;level<4;level++) {
        out=menu_downsample(previous,dimension,dimension);free(owned);owned=out;previous=out;dimension/=2;
        if(!out) return FALSE;
        for(uint32_t i=0;i<dimension*dimension;i++)
            if(memcmp(out+i*4,(unsigned char[]){255,255,255,128},4)) {free(owned);return FALSE;}
    }
    free(owned);
    unsigned char odd[3*5*4];memset(odd,0,sizeof(odd));
    for(unsigned i=0;i<3*5;i++) odd[i*4]=255;odd[14*4]=0;odd[14*4+2]=odd[14*4+3]=255;
    out=menu_downsample(odd,3,5);
    if(!out || memcmp(out,(unsigned char[]){0,0,0,0,0,0,255,34},8)) {free(out);return FALSE;}free(out);
    const unsigned char narrow[]={255,0,0,0,255,0,0,0,11,22,33,255};
    out=menu_downsample(narrow,1,3);
    if(!out || memcmp(out,(unsigned char[]){11,22,33,85},4)) {free(out);return FALSE;}free(out);
    if(menu_downsample(NULL,2,2) || menu_downsample(hidden,0,2) || menu_downsample(hidden,4097,2) ||
       menu_downsample(hidden,1,1)) return FALSE;
    mock_alloc_budget=0;out=menu_downsample(hidden,2,2);mock_alloc_budget=-1;
    if(out) {free(out);return FALSE;}
    return TRUE;
}
static BOOL upload_state_restored(void) {
    return mock_active==0x84c1 && mock_bound[0]==77 && mock_bound[1]==88 && mock_pbo==17 &&
           mock_unpack==8 && mock_row==123 && mock_skip_rows==4 && mock_skip_pixels==7;
}
static BOOL verify_upload_case(unsigned mode) {
    memset(mock_width,0,sizeof(mock_width));memset(mock_height,0,sizeof(mock_height));
    memset(mock_min_filter,0,sizeof(mock_min_filter));memset(mock_max_level,0,sizeof(mock_max_level));
    memset(menu_textures,0,sizeof(menu_textures));menu_context=NULL;menu_texture_failure=FALSE;
    texture_context=mock_context();active_texture=mock_active_texture;mock_uploads=0;mock_upload_state_error=FALSE;
    mock_premultiplied_error=FALSE;mock_alloc_calls=0;
    mock_active=0x84c1;mock_bound[0]=77;mock_bound[1]=88;mock_pbo=17;mock_unpack=8;
    mock_row=123;mock_skip_rows=4;mock_skip_pixels=7;
    mock_alloc_budget=-1;mock_alloc_fail_call=mode==1?2:mode==5?1:mode==6?3:-1;
    mock_fail_level=mode==2?2:mode==4?0:-1;
    uint32_t saved_ink[MENU_LABEL_COUNT];
    for(uint32_t i=0;i<menu_count;i++) {saved_ink[i]=menu_sprites[i].ink_x;if(mode==3) menu_sprites[i].ink_x=0;}
    BOOL result=upload_menu_texture(),valid=upload_state_restored() && !mock_upload_state_error && !mock_premultiplied_error;
    if(mode==4 || mode==5) {
        valid=valid && !result && menu_texture_failure && !texture_failure;
        // Core text must still render after a menu-only upload/allocation failure.
        unsigned char text[128];source_text(text,"SETTINGS");float right=-1;
        expected_texture=200;wrong_texture=FALSE;textures[0]=200;
        valid=valid && zh_draw((char*)text+16,0,0,FALSE,&right) && right>0 && !wrong_texture && upload_state_restored();
    }
    else {
        valid=valid && result && !menu_texture_failure && menu_context==mock_context();
        for(uint32_t i=0;i<menu_page_count;i++) {
            uint32_t limit=(mode==0 || ((mode==1 || mode==6) && i>0))?menu_mip_limit(i):0;
            valid=valid && mock_min_filter[i]==(limit?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR) && mock_max_level[i]==(GLint)limit;
            for(uint32_t level=0;level<=limit;level++)
                valid=valid && mock_width[i][level]==(GLint)(menu_pages[i].width>>level) &&
                      mock_height[i][level]==(GLint)(menu_pages[i].height>>level);
        }
        unsigned uploads=mock_uploads;
        valid=valid && upload_menu_texture() && mock_uploads==uploads && upload_state_restored();
    }
    for(uint32_t i=0;i<menu_count;i++) menu_sprites[i].ink_x=saved_ink[i];
    mock_alloc_budget=-1;mock_alloc_fail_call=-1;mock_fail_level=-1;return valid;
}
int main(int argc,char **argv) {
    BOOL fallback=argc==2 && !strcmp(argv[1],"--expect-fallback");
    unsigned char *memory=VirtualAlloc(NULL,0x600000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    if(!memory) return 1;
    ZhEngineLayout layout={.font_slot=0x4000,.begin=0x1000,.end=0x1100,.uv=0x1200,.vertex=0x1300,
        .color=0x1400,.batch_count=0x3000,.gui_slot=0x5000,.current_color=0x3010};
    zh_set_layout(&layout);
    thunk(memory+layout.begin,engine_begin);thunk(memory+layout.end,engine_end);
    thunk(memory+layout.uv,engine_uv);thunk(memory+layout.vertex,engine_vertex);
    *(void**)(memory+layout.font_slot)=memory+0x6000;((int*)(memory+0x6000))[4]=32;
    if(!zh_load(GetModuleHandleW(NULL),memory,quiet)) return 2;
    unsigned char source[128];source_text(source,"SETTINGS");
    if(!zh_has_translation((char*)source+16)) return 3;
    // Decorative UNKNOWN is scoped to menu artwork, never a global body-text term.
    source_text(source,"UNKNOWN");float text_right=-1;
    if(zh_has_translation((char*)source+16) || zh_draw((char*)source+16,0,0,FALSE,&text_right)) return 26;
    if(fallback) {
        const char *labels[]={"SETTINGS","VILLAGER","UNKNOWN"};
        for(size_t i=0;i<sizeof(labels)/sizeof(labels[0]);i++) {
            source_text(source,labels[i]);
            if(zh_menu_art_ready() || zh_menu_has_label((char*)source+16) ||
               zh_draw_menu((char*)source+16,0,0,320,72)) return 4;
        }
        puts("OPTIONAL_MENU_FALLBACK_WITH_CORE_TEXT_PASSED");return 0;
    }
    if(!zh_menu_art_ready() || menu_count!=MENU_LABEL_COUNT || menu_page_count!=3) return 5;
    if(strcmp(menu_sprites[14].source,"VILLAGER") || strcmp(menu_sprites[15].source,"UNKNOWN") ||
       menu_sprites[14].page!=2 || menu_sprites[15].page!=2) return 27;
    if(!verify_premultiplied_samples()) return 25;
    if(!verify_mip_samples()) return 17;
    for(unsigned mode=0;mode<7;mode++) if(!verify_upload_case(mode)) return 18+(int)mode;
    if(!verify_upload_case(0)) return 23;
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
        float scale=(height*(84.f/128.f))/s->ink_height;
        float center=positions[0][0]+(s->ink_x+s->ink_width*.5f)*scale;
        float vertical=positions[0][1]+(s->ink_y+s->ink_height*.5f)*scale;
        if(!nearly_equal(center,260) || !nearly_equal(vertical,600-height*(62.5f/128.f))) return 10;
        if(!nearly_equal((positions[2][0]-positions[0][0])/s->width,scale) ||
           !nearly_equal((positions[2][1]-positions[0][1])/s->height,scale)) return 11;
        for(unsigned j=0;j<4;j++) if(coords[j][0]<0 || coords[j][0]>1 || coords[j][1]<0 || coords[j][1]>1) return 12;
        draws++;
    }
    const char *unknown[]={"EXIT NOW","continue","NEW CAREER!","Villager","villager","VILLAGER!","VILLAGER[","Unknown","unknown","UNKNOWN!","UNKNOWN[",""};
    for(size_t i=0;i<sizeof(unknown)/sizeof(unknown[0]);i++) {
        source_text(source,unknown[i]);if(zh_menu_has_label((char*)source+16) || zh_draw_menu((char*)source+16,0,0,320,72)) return 13;
    }
    source_text(source,"BEGIN");const char *text=(char*)source+16;
    if(zh_draw_menu(text,NAN,0,320,72) || zh_draw_menu(text,0,INFINITY,320,72) ||
       zh_draw_menu(text,0,0,0,72) || zh_draw_menu(text,0,0,320,0) || zh_draw_menu(text,0,0,320,1025)) return 14;
    menu_texture_failure=TRUE;if(zh_draw_menu(text,0,0,320,72)) return 15;
    const char *titles[]={"VILLAGER","UNKNOWN"};
    for(size_t i=0;i<sizeof(titles)/sizeof(titles[0]);i++) {
        source_text(source,titles[i]);
        if(zh_draw_menu((char*)source+16,0,0,320,72)) return 28;
    }
    source_text(source,"SETTINGS");if(!zh_has_translation((char*)source+16) || texture_failure) return 16;
    printf("MENU_ART_DRAW_CASES_PASSED=%u; TINT_TEXTURE_ASPECT_CENTER_AND_FALLBACK_PASSED; "
           "ALPHA_AWARE_MIP_SAMPLE_CASES_PASSED=7; MENU_UPLOAD_STATE_AND_FALLBACK_CASES_PASSED=7; "
           "PREMULTIPLIED_PIXEL_CASES_PASSED=6; ONE_BLEND_CHANNEL_CHECKS_PASSED=13824; "
           "BACKGROUND_TITLE_EXACT_KEYS_AND_FALLBACK_PASSED; UNKNOWN_BODY_TEXT_UNTRANSLATED_PASSED\n",draws);
    return 0;
}
