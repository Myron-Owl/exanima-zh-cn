/* Exercise the real initialization transaction against an owned mapped PE fixture. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "camera_feature.h"
#include "camera_native.h"
static unsigned camera_settings_prepare_calls,camera_behavior_prepare_calls,camera_sync_calls,camera_set_calls;
static BOOL probe_camera_settings(HMODULE module,unsigned char *image,const char *hash,ZhLogger logger,
    void (*update)(BOOL),ZhCameraHookSpec *specs,size_t *count) {
    (void)module;(void)image;(void)hash;(void)logger;(void)update;(void)specs;(void)count;
    camera_settings_prepare_calls++;return FALSE;
}
static BOOL probe_camera_behavior(unsigned char *image,const char *hash,ZhLogger logger,ZhCameraHookSpec *spec) {
    (void)image;(void)hash;(void)logger;(void)spec;camera_behavior_prepare_calls++;return FALSE;
}
static void probe_camera_sync(void) {camera_sync_calls++;}
static void probe_camera_set(BOOL enabled) {(void)enabled;camera_set_calls++;}
static wchar_t fixture_path[MAX_PATH];
static unsigned char *fixture_base;
static DWORD test_filename(HMODULE module,wchar_t *path,DWORD capacity) {
    if(module) return GetModuleFileNameW(NULL,path,capacity);
    size_t size=wcslen(fixture_path);
    if(size>=capacity) return 0;
    memcpy(path,fixture_path,(size+1)*sizeof(wchar_t));return (DWORD)size;
}
static HMODULE test_module(const wchar_t *name) {return name?GetModuleHandleW(name):(HMODULE)fixture_base;}
#define GetModuleFileNameW test_filename
#define GetModuleHandleW test_module
#define zh_camera_feature_prepare probe_camera_settings
#define zh_camera_native_prepare probe_camera_behavior
#define zh_camera_feature_sync_native probe_camera_sync
#define zh_camera_native_set probe_camera_set
#include "runtime.c"
#undef GetModuleFileNameW
#undef GetModuleHandleW
#undef zh_camera_feature_prepare
#undef zh_camera_native_prepare
#undef zh_camera_feature_sync_native
#undef zh_camera_native_set
int zh_test_translate(const char *source,int length,char *out,int capacity);
static uint32_t get32(const unsigned char *p) {uint32_t value;memcpy(&value,p,4);return value;}
static int owned_camera_replacement(void) {return 42;}
static int owned_camera_second_replacement(void) {return 84;}
static int verify_camera_code_transaction(void) {
    unsigned char *region=VirtualAlloc(NULL,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!region) return 30;
    memset(region,0xa5,4096);
    const unsigned char code[16]={0xb8,37,0,0,0,0xc3,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90,0x90};
    memcpy(region+0x100,code,sizeof(code));
    memcpy(region+0x210,code,sizeof(code));region[0x211]=73;
    unsigned char before[4096];memcpy(before,region,sizeof(before));
    DWORD old;if(!VirtualProtect(region,4096,PAGE_EXECUTE_READ,&old) ||
                 !FlushInstructionCache(GetCurrentProcess(),region,4096)) return 31;
    Hook hooks[2]={{.entry=region+0x100,.replacement=owned_camera_replacement,.size=16},
        {.entry=region+0x210,.replacement=owned_camera_second_replacement,.size=16}};
    memcpy(hooks[0].signature,code,sizeof(code));memcpy(hooks[1].signature,region+0x210,sizeof(code));
    if(!prepare_hook(hooks) || !prepare_hook(hooks+1)) return 32;
    hooks[1].signature[0]^=1;
    if(install_hooks(hooks,2) || memcmp(before,region,4096)) return 33;
    MEMORY_BASIC_INFORMATION info;
    if(!VirtualQuery(region,&info,sizeof(info)) || info.Protect!=PAGE_EXECUTE_READ) return 34;
    hooks[1].signature[0]^=1;
    if(!install_hooks(hooks,2)) return 35;
    int (*patched)(void)=(void*)(region+0x100),(*trampoline)(void)=hooks[0].trampoline;
    int (*second)(void)=(void*)(region+0x210),(*second_trampoline)(void)=hooks[1].trampoline;
    if(patched()!=42 || trampoline()!=37 || second()!=84 || second_trampoline()!=73) return 36;
    for(size_t i=0;i<4096;i++) if(!((i>=0x100 && i<0x110) || (i>=0x210 && i<0x220)) && region[i]!=before[i]) return 37;
    if(!VirtualQuery(region,&info,sizeof(info)) || info.Protect!=PAGE_EXECUTE_READ) return 38;
    puts("{\"passed\":true,\"code_hook_transaction\":true,\"signature_rejection_writes_nothing\":true,\"originals_called_through_trampolines\":true,\"neighbors_and_page_protection_preserved\":true}");
    return 0;
}
static BOOL camera_entry_untouched(void) {
    return !camera_settings_prepare_calls && !camera_behavior_prepare_calls && !camera_sync_calls && !camera_set_calls;
}
static int verify_camera_disabled_entry(void) {
    /* Use the real reviewed hash, with intentionally unusable game pointers.
     * The disabled entry must return before parsing preferences, preparing a
     * UI/camera contract, dereferencing game objects or installing any hook. */
    self=(HMODULE)(uintptr_t)1;base=(unsigned char*)(uintptr_t)1;
    strcpy(verified_exe_sha256,"af9033c7857565ddf2e842a486b0a158b32375a8f95e18b69f4e171b919b6f70");
    for(unsigned i=0;i<3;i++) install_optional_camera();
    BOOL passed=camera_entry_untouched() && !verify_prepared_hooks && !verify_install_transactions;
    printf("{\"passed\":%s,\"settings_prepare_calls\":%u,\"camera_prepare_calls\":%u,\"camera_sync_calls\":%u,\"camera_set_calls\":%u,\"prepared_hooks\":%zu,\"install_transactions\":%zu,\"settings_ui_disabled\":true,\"automatic_camera_disabled\":true}\n",
        passed?"true":"false",camera_settings_prepare_calls,camera_behavior_prepare_calls,camera_sync_calls,camera_set_calls,
        verify_prepared_hooks,verify_install_transactions);
    return passed?0:40;
}
int wmain(int argc,wchar_t **argv) {
    if(argc==2 && !wcscmp(argv[1],L"--camera-code-transaction")) return verify_camera_code_transaction();
    if(argc==2 && !wcscmp(argv[1],L"--camera-disabled-entry")) return verify_camera_disabled_entry();
    if(argc!=3) return 2;
    BOOL expect_success=!wcscmp(argv[2],L"accept"),change_loaded=!wcscmp(argv[2],L"changed-loaded");
    if(!expect_success && !change_loaded && wcscmp(argv[2],L"reject")) return 3;
    if(wcslen(argv[1])>=MAX_PATH) return 4;
    wcscpy(fixture_path,argv[1]);unsigned char *file=NULL;size_t size=0;
    if(!zh_read_file(fixture_path,64*1024*1024,&file,&size) || size<0x300) return 5;
    uint32_t nt=get32(file+0x3c),opt=nt+24,image_size=get32(file+opt+56);uint64_t preferred;
    uint16_t count,optional_size;memcpy(&count,file+nt+6,2);memcpy(&optional_size,file+nt+20,2);memcpy(&preferred,file+opt+24,8);
    fixture_base=VirtualAlloc(NULL,image_size,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    unsigned char *before=HeapAlloc(GetProcessHeap(),0,image_size);if(!fixture_base || !before) return 6;
    for(uint16_t n=0;n<count;n++) {
        const unsigned char *s=file+opt+optional_size+n*40;uint32_t rva=get32(s+12),raw_size=get32(s+16),raw=get32(s+20),flags=get32(s+36);
        if(raw_size) memcpy(fixture_base+rva,file+raw,raw_size);
        if(!(flags&0x20000000)) for(uint32_t pos=0;pos+8<=raw_size;pos+=8) {
            uint64_t value;memcpy(&value,fixture_base+rva+pos,8);
            if(value>=preferred && value-preferred<image_size) {
                value=(uintptr_t)fixture_base+value-preferred;memcpy(fixture_base+rva+pos,&value,8);
            }
        }
    }
    if(change_loaded) fixture_base[0x1100+24]^=1;
    memcpy(before,fixture_base,image_size);
    DllMain(GetModuleHandleW(NULL),DLL_PROCESS_ATTACH,NULL);
    BOOL initialized_ok=ExanimaZhInitialize();
    size_t prepared_before=verify_prepared_hooks,transactions_before=verify_install_transactions;
    install_optional_camera();
    BOOL camera_disabled=camera_entry_untouched() && prepared_before==verify_prepared_hooks &&
        transactions_before==verify_install_transactions;
    BOOL text_unchanged=!memcmp(before,fixture_base,image_size);
    BOOL hooks=TRUE;
    BOOL only_text_sites_changed=TRUE;
    if(initialized_ok) {
        if(version!=&auto_version.version || auto_version.function_count!=22) return 7;
        for(unsigned n=0;n<11;n++) {
            const unsigned char *at=fixture_base+version->hooks[n].rva;
            if(at[0]!=0xff || at[1]!=0x25) hooks=FALSE;
        }
        for(uint32_t pos=0;pos<image_size;pos++) {
            BOOL text_site=FALSE;
            for(unsigned n=0;n<11;n++) if(pos>=version->hooks[n].rva &&
                pos-version->hooks[n].rva<version->hooks[n].size) {text_site=TRUE;break;}
            if(!text_site && fixture_base[pos]!=before[pos]) only_text_sites_changed=FALSE;
        }
        if(verify_prepared_hooks!=ZH_HOOK_COUNT || verify_install_transactions!=1) return 10;
        const char *back=(const char*)fixture_base+version->layout.scopes[0].current_rva;
        char output[256];
        if(zh_test_translate(back,4,output,sizeof(output))!=6 || memcmp(output,"\xe5\x90\x8e\xe9\x80\x80",6)) return 8;
        struct {int64_t refs,length;char text[128];} future={-1,0,"Future content that is absent from the localization dictionary."};
        future.length=(int64_t)strlen(future.text);
        if(zh_test_translate(future.text,(int)future.length,output,sizeof(output))!=-1) return 9;
    }
    BOOL passed=(expect_success?(initialized_ok && hooks && !text_unchanged):(!initialized_ok && text_unchanged)) &&
        camera_disabled && only_text_sites_changed;
    printf("{\"passed\":%s,\"initialized\":%s,\"text_unchanged\":%s,\"automatic_profile\":%s,\"future_english_fallback\":%s,\"settings_ui_disabled\":%s,\"automatic_camera_disabled\":%s,\"camera_prepare_and_sync_calls\":%u,\"prepared_hooks\":%zu,\"install_transactions\":%zu,\"only_text_sites_changed\":%s}\n",
           passed?"true":"false",initialized_ok?"true":"false",text_unchanged?"true":"false",
           initialized_ok?"true":"false",initialized_ok?"true":"false",camera_disabled?"true":"false",camera_disabled?"true":"false",
           camera_settings_prepare_calls+camera_behavior_prepare_calls+camera_sync_calls+camera_set_calls,
           verify_prepared_hooks,verify_install_transactions,only_text_sites_changed?"true":"false");
    return passed?0:1;
}
