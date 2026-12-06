#define WIN32_LEAN_AND_MEAN
#include "camera_feature.h"
#include "camera_preferences.h"
#include "compatibility.h"
#include <bcrypt.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define SETTINGS_TABLE 0x2b2af0u
#define PANEL_TABLE 0x2b2ea0u
#define SETTINGS_GLOBAL 0x49cd80u
#define SETTINGS_VMT 0x3078f0u
#define APPLY_RVA 0xa6770u
#define DEFAULTS_RVA 0xa8af0u
#define CANCEL_RVA 0xa8390u
#define CLOSE_RVA 0xa8cf0u
static const char reviewed_sha[]="af9033c7857565ddf2e842a486b0a158b32375a8f95e18b69f4e171b919b6f70";
typedef struct GuiRecord GuiRecord;
typedef void (*ClickFn)(GuiRecord*);
struct GuiRecord {
    uint16_t type,id;
    int16_t x,y,width,height;
    uint32_t reserved;
    const char *caption;
    uint32_t flags,state;
    void *parent;
    ClickFn click;
    unsigned char remaining[56];
};
_Static_assert(sizeof(GuiRecord)==104,"Reviewed GUI record ABI");
_Static_assert(offsetof(GuiRecord,caption)==16 && offsetof(GuiRecord,state)==28 &&
               offsetof(GuiRecord,parent)==32 && offsetof(GuiRecord,click)==40,"Reviewed GUI fields");
typedef void (*LayoutFn)(void*,const GuiRecord*,int,unsigned char);
typedef void (*CreateFn)(void);
typedef void (*CloseFn)(void*);
static LayoutFn original_layout;
static CreateFn original_create;
static unsigned char *camera_image;
static ZhLogger camera_log;
static void (*native_update)(BOOL);
static ZhCameraPreferences preferences;
static wchar_t preference_path[MAX_PATH];
static BOOL feature_ready,creating,applying,closed_during_apply;
static void *settings_window,*settings_panel;
/* Complete FPC AnsiString header for native managed-record copying. */
static const struct {
    uint16_t codepage,element_size;uint32_t reserved;
    int64_t references,length;char text[19];
} caption={0,1,0,-1,18,"Auto Rotate Camera"};

static BOOL readable(const void *pointer,size_t size) {
    uintptr_t start=(uintptr_t)pointer,end=start+size;
    if(!pointer || !size || end<start) return FALSE;
    while(start<end) {
        MEMORY_BASIC_INFORMATION info;
        if(!VirtualQuery((void*)start,&info,sizeof(info)) || info.State!=MEM_COMMIT ||
           (info.Protect&(PAGE_NOACCESS|PAGE_GUARD))) return FALSE;
        uintptr_t next=(uintptr_t)info.BaseAddress+info.RegionSize;
        if(next<=start) return FALSE;
        start=next;
    }
    return TRUE;
}
static BOOL static_caption(const char *value,const char *expected) {
    size_t length=strlen(expected);
    return readable(value,length+1) && !memcmp(value,expected,length+1);
}
static BOOL window_shape(const GuiRecord *records) {
    return readable(records,9*sizeof(*records)) &&
        records[6].type==1 && static_caption(records[6].caption,"Defaults") &&
        records[7].type==1 && static_caption(records[7].caption,"Apply") &&
        records[8].type==1 && static_caption(records[8].caption,"Cancel") &&
        records[6].click==(ClickFn)(camera_image+DEFAULTS_RVA) &&
        records[7].click==(ClickFn)(camera_image+APPLY_RVA) &&
        records[8].click==(ClickFn)(camera_image+CANCEL_RVA);
}
static BOOL panel_shape(const GuiRecord *records) {
    return readable(records,27*sizeof(*records)) && records[26].type==2 && records[26].id==17 &&
        records[26].x==148 && records[26].y==(int16_t)0x8008 && records[26].width==100 &&
        static_caption(records[26].caption,"Early Checkpoints") &&
        records[26].click==(ClickFn)(camera_image+0xa8330);
}
static GuiRecord *new_checkbox(void) {
    if(!settings_panel || !readable(settings_panel,0xa0)) return NULL;
    int last;GuiRecord *records;
    memcpy(&last,(unsigned char*)settings_panel+0x90,4);
    memcpy(&records,(unsigned char*)settings_panel+0x98,8);
    if(last!=27 || !readable(records,28*sizeof(*records))) return NULL;
    GuiRecord *record=records+27;
    return record->type==2 && record->id==18 && record->caption==caption.text &&
        record->parent==settings_panel?record:NULL;
}
static void sync_checkbox(void) {
    GuiRecord *record=new_checkbox();if(!record) return;
    record->state=(record->state&~0x60u)|(preferences.pending?0x60u:0);
}
void zh_camera_feature_sync_native(void) {
    if(feature_ready && native_update) native_update(preferences.applied);
}
static void camera_clicked(GuiRecord *record) {
    if(record!=new_checkbox() || !preferences.dialog_open) return;
    zh_camera_preferences_set_pending(&preferences,(record->state&0x40)!=0);
    if(camera_log) camera_log("Camera option pending: %s; active setting unchanged until Apply.",preferences.pending?"enabled":"disabled");
}
static void defaults_clicked(GuiRecord *record) {
    void *parent=record?record->parent:NULL;int tab=-1;
    if(parent==settings_window && readable(parent,0x16c)) memcpy(&tab,(unsigned char*)parent+0x168,4);
    ((ClickFn)(camera_image+DEFAULTS_RVA))(record);
    if(parent==settings_window && tab==0 && preferences.dialog_open) {
        zh_camera_preferences_defaults(&preferences);sync_checkbox();
        zh_camera_feature_sync_native();
    }
}
static void closed(void *window) {
    if(window==settings_window) {
        if(applying) closed_during_apply=TRUE;
        else zh_camera_preferences_cancel(&preferences);
        settings_window=NULL;settings_panel=NULL;
    }
    ((CloseFn)(camera_image+CLOSE_RVA))(window);
}
static void apply_clicked(GuiRecord *record) {
    BOOL owned=record && record->parent==settings_window && preferences.dialog_open;
    if(owned) {applying=TRUE;closed_during_apply=FALSE;}
    ((ClickFn)(camera_image+APPLY_RVA))(record);
    if(!owned) return;
    applying=FALSE;
    if(closed_during_apply) {
        DWORD error=0;
        if(zh_camera_preferences_apply(&preferences,preference_path,&error)) {
            zh_camera_feature_sync_native();
            if(camera_log) camera_log("Camera option applied and saved: %s.",preferences.applied?"enabled":"disabled");
        } else if(camera_log) camera_log("Camera option could not be saved (Win32 %lu); previous active preference retained.",error);
        zh_camera_preferences_cancel(&preferences);
    }
}
static void layout_hook(void *window,const GuiRecord *records,int last,unsigned char borrowed) {
    if(!feature_ready || !creating || borrowed) {original_layout(window,records,last,borrowed);return;}
    if(records==(const GuiRecord*)(camera_image+SETTINGS_TABLE) && last==8 && window_shape(records)) {
        GuiRecord copy[9];memcpy(copy,records,sizeof(copy));
        copy[6].click=defaults_clicked;copy[7].click=apply_clicked;
        settings_window=window;
        original_layout(window,copy,8,0);return;
    }
    if(records==(const GuiRecord*)(camera_image+PANEL_TABLE) && last==26 && settings_window && panel_shape(records)) {
        GuiRecord copy[28];memcpy(copy,records,27*sizeof(*copy));
        copy[26].x=72;copy[27]=copy[26];
        copy[27].id=18;copy[27].x=228;copy[27].y=(int16_t)0x8000;copy[27].width=128;
        copy[27].caption=caption.text;copy[27].click=camera_clicked;
        copy[27].state=(copy[27].state&~0x60u)|(preferences.pending?0x60u:0);
        settings_panel=window;original_layout(window,copy,27,0);return;
    }
    original_layout(window,records,last,borrowed);
}
static void create_hook(void) {
    if(!feature_ready || creating) {original_create();return;}
    creating=TRUE;settings_window=NULL;settings_panel=NULL;
    zh_camera_preferences_open(&preferences);original_create();creating=FALSE;
    void *root=NULL,*panel=NULL,*vmt=NULL;CloseFn close_callback=NULL;
    if(readable(camera_image+SETTINGS_GLOBAL,8)) memcpy(&root,camera_image+SETTINGS_GLOBAL,8);
    if(root && root==settings_window && readable(root,0x16c)) {
        memcpy(&vmt,root,8);memcpy(&panel,(unsigned char*)root+0x158,8);
        memcpy(&close_callback,(unsigned char*)root+0x108,8);
    }
    if(root==settings_window && root && vmt==camera_image+SETTINGS_VMT && panel==settings_panel &&
       close_callback==(CloseFn)(camera_image+CLOSE_RVA) && new_checkbox()) {
        close_callback=closed;memcpy((unsigned char*)root+0x108,&close_callback,8);sync_checkbox();
        zh_camera_feature_sync_native();
        if(camera_log) camera_log("Native settings checkbox ready: Auto Rotate Camera, pending=%u.",preferences.pending!=FALSE);
    } else {
        zh_camera_preferences_cancel(&preferences);settings_window=NULL;settings_panel=NULL;
        if(camera_log) camera_log("Camera settings dialog did not match reviewed ownership; preference transaction cancelled.");
    }
}

typedef struct {uint32_t rva,size;} CheckedRange;
static const CheckedRange checked_functions[]={
    {0x2b200,356},{0xa94d0,851},{0xa83d0,777},{0xa6770,1259},{0xa8390,59},
    {0xa8af0,248},{0xa8cf0,51},{0xa8330,26},{0x2c410,712},{0x2c8f0,225},{0x32860,212}
};
static const unsigned char *file_rva(const unsigned char *file,size_t size,const IMAGE_NT_HEADERS64 *nt,uint32_t rva,size_t length) {
    const IMAGE_SECTION_HEADER *sections=IMAGE_FIRST_SECTION(nt);
    if((const unsigned char*)(sections+nt->FileHeader.NumberOfSections)>file+size) return NULL;
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++) {
        uint32_t start=sections[i].VirtualAddress,bytes=sections[i].SizeOfRawData;
        if(rva>=start && length<=bytes && (uint64_t)rva-start<=bytes-length) {
            uint64_t offset=(uint64_t)sections[i].PointerToRawData+rva-start;
            return offset<=size && length<=size-offset?file+offset:NULL;
        }
    }
    return NULL;
}
static BOOL digest_matches(const unsigned char *file,size_t size) {
    if(size>UINT32_MAX) return FALSE;
    BCRYPT_ALG_HANDLE algorithm=NULL;BCRYPT_HASH_HANDLE hash=NULL;unsigned char digest[32];BOOL ok=FALSE;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,NULL,0)<0) goto done;
    if(BCryptCreateHash(algorithm,&hash,NULL,0,NULL,0,0)<0 ||
       BCryptHashData(hash,(PUCHAR)file,(ULONG)size,0)<0 || BCryptFinishHash(hash,digest,32,0)<0) goto done;
    char hex[65];for(unsigned i=0;i<32;i++) {static const char digits[]="0123456789abcdef";hex[2*i]=digits[digest[i]>>4];hex[2*i+1]=digits[digest[i]&15];}
    hex[64]=0;ok=!strcmp(hex,reviewed_sha);
done:
    if(hash) BCryptDestroyHash(hash);if(algorithm) BCryptCloseAlgorithmProvider(algorithm,0);return ok;
}
static BOOL validate_image(const unsigned char *file,size_t size,unsigned char *image,BOOL exact_digest) {
    if(size<sizeof(IMAGE_NT_HEADERS64) || !image || (exact_digest && !digest_matches(file,size))) return FALSE;
    const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)file;
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || (size_t)dos->e_lfanew>size-sizeof(IMAGE_NT_HEADERS64)) return FALSE;
    const IMAGE_NT_HEADERS64 *nt=(const IMAGE_NT_HEADERS64*)(file+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC || !nt->FileHeader.NumberOfSections ||
       nt->FileHeader.NumberOfSections>96 || nt->OptionalHeader.SizeOfImage<SETTINGS_GLOBAL+8) return FALSE;
    for(size_t i=0;i<sizeof(checked_functions)/sizeof(*checked_functions);i++) {
        const CheckedRange *range=checked_functions+i;
        const unsigned char *source=file_rva(file,size,nt,range->rva,range->size);
        if(!source || !readable(image+range->rva,range->size) || memcmp(source,image+range->rva,range->size)) return FALSE;
    }
    const uint32_t locations[]={SETTINGS_TABLE,PANEL_TABLE};const size_t lengths[]={9*sizeof(GuiRecord),27*sizeof(GuiRecord)};
    const IMAGE_DATA_DIRECTORY *directory=nt->OptionalHeader.DataDirectory+IMAGE_DIRECTORY_ENTRY_BASERELOC;
    for(unsigned table=0;table<2;table++) {
        const unsigned char *source=file_rva(file,size,nt,locations[table],lengths[table]);
        if(!source || !readable(image+locations[table],lengths[table])) return FALSE;
        unsigned char expected[27*sizeof(GuiRecord)];memcpy(expected,source,lengths[table]);
        uint32_t at=0;
        while(at<directory->Size) {
            if(directory->Size-at<8) return FALSE;
            const unsigned char *block=file_rva(file,size,nt,directory->VirtualAddress+at,8);
            if(!block) return FALSE;
            uint32_t page,bytes;memcpy(&page,block,4);memcpy(&bytes,block+4,4);
            if(bytes<8 || bytes>directory->Size-at || (bytes&1)) return FALSE;
            block=file_rva(file,size,nt,directory->VirtualAddress+at,bytes);if(!block) return FALSE;
            for(uint32_t j=8;j<bytes;j+=2) {
                uint16_t entry;memcpy(&entry,block+j,2);uint32_t rva=page+(entry&4095);
                if(!(entry>>12)) continue;
                if(rva>=locations[table] && rva<locations[table]+lengths[table]) {
                    if((entry>>12)!=IMAGE_REL_BASED_DIR64 || rva-locations[table]>lengths[table]-8) return FALSE;
                    uint64_t pointer;memcpy(&pointer,expected+rva-locations[table],8);
                    pointer+=(uintptr_t)image-nt->OptionalHeader.ImageBase;
                    memcpy(expected+rva-locations[table],&pointer,8);
                }
            }
            at+=bytes;
        }
        if(memcmp(expected,image+locations[table],lengths[table])) return FALSE;
    }
    return TRUE;
}
BOOL zh_camera_feature_prepare(HMODULE module,unsigned char *image,const char *sha,ZhLogger logger,
    void (*update)(BOOL),ZhCameraHookSpec *specs,size_t *count) {
    size_t capacity=count?*count:0;if(count) *count=0;feature_ready=FALSE;
    if(!count || capacity<2 || !specs || !image || !sha || strcmp(sha,reviewed_sha) || !update) return FALSE;
    wchar_t executable[MAX_PATH];DWORD n=GetModuleFileNameW(NULL,executable,MAX_PATH);
    if(!n || n>=MAX_PATH) return FALSE;
    unsigned char *file=NULL;size_t size=0;
    BOOL valid=zh_read_file(executable,64*1024*1024,&file,&size) && validate_image(file,size,image,TRUE);
    if(file) HeapFree(GetProcessHeap(),0,file);
    if(!valid) {if(logger) logger("Camera settings refused: exact g image/full loaded functions/layout tables mismatch.");return FALSE;}
    camera_image=image;
    if(!window_shape((const GuiRecord*)(image+SETTINGS_TABLE)) || !panel_shape((const GuiRecord*)(image+PANEL_TABLE))) return FALSE;
    n=GetModuleFileNameW(module,preference_path,MAX_PATH);
    wchar_t *slash=n && n<MAX_PATH?wcsrchr(preference_path,L'\\'):NULL;
    if(!slash || slash-preference_path>MAX_PATH-40) return FALSE;
    wcscpy(slash+1,L"ExanimaZh\\preferences.ini");
    DWORD error=0;ZhCameraPreferencesLoad loaded=zh_camera_preferences_load(&preferences,preference_path,&error);
    native_update=update;camera_log=logger;feature_ready=TRUE;
    specs[0]=(ZhCameraHookSpec){.rva=0x2b200,.size=16,.replacement=layout_hook,.original=(void**)&original_layout,
        .signature={0x53,0x57,0x56,0x41,0x54,0x48,0x8d,0x64,0x24,0xd8,0x48,0x89,0xcb,0x48,0x89,0xd6}};
    specs[1]=(ZhCameraHookSpec){.rva=0xa94d0,.size=17,.replacement=create_hook,.original=(void**)&original_create,
        .signature={0x55,0x48,0x89,0xe5,0x48,0x8d,0x64,0x24,0xb0,0x48,0x89,0x5d,0xd8,0x48,0x89,0x7d,0xe0}};
    *count=2;
    if(logger) logger("Camera settings prepared: exact Steam g; native checkbox, default=%u preference_status=%u win32=%lu.",
        preferences.applied!=FALSE,(unsigned)loaded,error);
    return TRUE;
}
