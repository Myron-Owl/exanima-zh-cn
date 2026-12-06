/* Inspect file bytes and owned mapped test memory. Never execute the supplied EXE. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compatibility.h"
static uint32_t get32(const unsigned char *p) {uint32_t value;memcpy(&value,p,4);return value;}
static BOOL mapped_tests(const unsigned char *file,size_t size,const ZhEngineLayout *layout,const ZhMenuSites *sites) {
    (void)size;
    uint32_t nt=get32(file+0x3c),opt=nt+24,image_size=get32(file+opt+56);
    uint16_t count,optional_size;memcpy(&count,file+nt+6,2);memcpy(&optional_size,file+nt+20,2);
    unsigned char *base=VirtualAlloc(NULL,image_size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);if(!base) return FALSE;
    for(uint16_t n=0;n<count;n++) {
        const unsigned char *s=file+opt+optional_size+n*40;
        uint32_t rva=get32(s+12),raw_size=get32(s+16),raw=get32(s+20);
        if(raw_size) memcpy(base+rva,file+raw,raw_size);
    }
    char error[256];ZhMenuSites out={0};
    BOOL ok=zh_menu_detect(file,size,base,layout,&out,error,sizeof(error)) && !memcmp(&out,sites,sizeof(out));
    int32_t literal_disp;memcpy(&literal_disp,base+sites->draw_rva+155,4);
    uint32_t literal=(uint32_t)((int64_t)sites->draw_rva+159+literal_disp);
    const uint32_t changed[]={sites->draw_rva+100,sites->width_rva+70,literal};
    for(size_t i=0;i<sizeof(changed)/sizeof(changed[0]);i++) {
        base[changed[i]]^=1;
        ZhMenuSites sentinel={0x11111111,0x22222222,0x33333333};out=sentinel;
        BOOL refused=!zh_menu_detect(file,size,base,layout,&out,error,sizeof(error));
        ok=ok && refused && !memcmp(&out,&sentinel,sizeof(out));
        base[changed[i]]^=1;
    }
    VirtualFree(base,0,MEM_RELEASE);return ok;
}
int wmain(int argc,wchar_t **argv) {
    if(argc!=6 && (argc!=7 || wcscmp(argv[6],L"--mapped-test"))) {
        fprintf(stderr,"Usage: menu_detection_verify EXE BEGIN END UV VERTEX [--mapped-test]\n");return 2;
    }
    unsigned char *file=NULL;size_t size=0;char error[256]={0};
    if(!zh_read_file(argv[1],64*1024*1024,&file,&size)) {fprintf(stderr,"Input unavailable\n");return 2;}
    ZhEngineLayout layout={0};
    layout.begin=(uint32_t)wcstoul(argv[2],NULL,0);layout.end=(uint32_t)wcstoul(argv[3],NULL,0);
    layout.uv=(uint32_t)wcstoul(argv[4],NULL,0);layout.vertex=(uint32_t)wcstoul(argv[5],NULL,0);
    ZhMenuSites sentinel={0x11111111,0x22222222,0x33333333},sites=sentinel;
    BOOL ok=zh_menu_detect(file,size,NULL,&layout,&sites,error,sizeof(error));
    BOOL unchanged=!memcmp(&sites,&sentinel,sizeof(sites)),mapped=FALSE;
    if(ok && argc==7) {
        mapped=mapped_tests(file,size,&layout,&sites);
        if(!mapped) {ok=FALSE;snprintf(error,sizeof(error),"mapped menu verification failed");}
    }
    printf("{\"compatible\":%s,\"draw_rva\":%u,\"width_rva\":%u,\"params_rva\":%u,\"failure_output_unchanged\":%s,\"mapped_memory_checks\":%s,\"reason\":\"%s\"}\n",
           ok?"true":"false",ok?sites.draw_rva:0,ok?sites.width_rva:0,ok?sites.params_rva:0,
           unchanged?"true":"false",mapped?"true":"false",error);
    HeapFree(GetProcessHeap(),0,file);return ok?0:1;
}
