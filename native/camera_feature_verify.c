/* Owned GUI mocks only; optional explicit game EXE detection never executes it. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "camera_feature.c"

#define REQUIRE(value) do {if(!(value)) {fprintf(stderr,"Check failed at line %d: %s\n",__LINE__,#value);return 1;}} while(0)
static unsigned cases,native_updates,original_closes,original_defaults,layout_calls;
static BOOL last_native,engine_apply_succeeds=TRUE,bad_owner;
static unsigned char window_bytes[0x200],panel_bytes[0x200];
static const struct {int64_t refs,length;char text[32];} labels[]={
    {-1,8,"Defaults"},{-1,5,"Apply"},{-1,6,"Cancel"},{-1,17,"Early Checkpoints"}
};
static void passed(const char *name) {printf("CASE %s PASS\n",name);cases++;}
static void quiet(const char *format,...) {(void)format;}
static void update(BOOL enabled) {native_updates++;last_native=enabled;}
static GuiRecord *table(void *owner) {GuiRecord *value=NULL;memcpy(&value,(unsigned char*)owner+0x98,8);return value;}
static void release_table(void *owner) {GuiRecord *value=table(owner);free(value);value=NULL;memcpy((unsigned char*)owner+0x98,&value,8);}
static void mock_close(void *window) {
    (void)window;original_closes++;release_table(window_bytes);release_table(panel_bytes);
    void *empty=NULL;memcpy(camera_image+SETTINGS_GLOBAL,&empty,8);
}
static void invoke_close(void) {CloseFn callback;memcpy(&callback,window_bytes+0x108,8);callback(window_bytes);}
static void mock_apply(GuiRecord *record) {(void)record;if(engine_apply_succeeds) invoke_close();}
static void mock_defaults(GuiRecord *record) {(void)record;original_defaults++;}
static void mock_cancel(GuiRecord *record) {(void)record;invoke_close();}
static void thunk(unsigned char *at,void *target) {unsigned char data[14]={0xff,0x25,0,0,0,0};memcpy(data+6,&target,8);memcpy(at,data,sizeof(data));}
static void mock_layout(void *owner,const GuiRecord *records,int last,unsigned char borrowed) {
    (void)borrowed;layout_calls++;
    release_table(owner);GuiRecord *copy=malloc((size_t)(last+1)*sizeof(*copy));
    if(!copy) abort();memcpy(copy,records,(size_t)(last+1)*sizeof(*copy));
    for(int i=0;i<=last;i++) copy[i].parent=owner;
    memcpy((unsigned char*)owner+0x90,&last,4);memcpy((unsigned char*)owner+0x98,&copy,8);
}
static void mock_create(void) {
    memset(window_bytes,0,sizeof(window_bytes));memset(panel_bytes,0,sizeof(panel_bytes));
    void *vmt=camera_image+SETTINGS_VMT+(bad_owner?8:0),*panel=panel_bytes,*window=window_bytes;
    memcpy(window_bytes,&vmt,8);memcpy(window_bytes+0x158,&panel,8);
    int unknown_initial_result=123;memcpy(window_bytes+0x138,&unknown_initial_result,4);
    layout_hook(window,(const GuiRecord*)(camera_image+SETTINGS_TABLE),8,0);
    layout_hook(panel,(const GuiRecord*)(camera_image+PANEL_TABLE),26,0);
    // Original constructor assigns OnClose after SetLayout.
    CloseFn close_callback=(CloseFn)(camera_image+CLOSE_RVA);
    memcpy(window_bytes+0x108,&close_callback,8);memcpy(camera_image+SETTINGS_GLOBAL,&window,8);
}
static void click_pending(BOOL enabled) {
    GuiRecord *record=new_checkbox();if(!record) abort();
    record->state=(record->state&~0x60u)|(enabled?0x60u:0);record->click(record);
}
static BOOL fixture_path(const wchar_t *folder,const wchar_t *leaf) {
    wchar_t directory[MAX_PATH];
    if(_snwprintf(directory,MAX_PATH,L"%ls\\%ls",folder,leaf)<0 || !CreateDirectoryW(directory,NULL)) return FALSE;
    return _snwprintf(preference_path,MAX_PATH,L"%ls\\preferences.ini",directory)>0;
}
BOOL zh_read_file(const wchar_t *path,size_t limit,unsigned char **data,size_t *size) {
    *data=NULL;*size=0;HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    if(file==INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER length;DWORD got;BOOL ok=FALSE;
    if(GetFileSizeEx(file,&length) && length.QuadPart>0 && (uint64_t)length.QuadPart<=limit) {
        *data=HeapAlloc(GetProcessHeap(),0,(size_t)length.QuadPart);
        if(*data && ReadFile(file,*data,(DWORD)length.QuadPart,&got,NULL) && got==length.QuadPart) {*size=got;ok=TRUE;}
    }
    CloseHandle(file);if(!ok && *data) {HeapFree(GetProcessHeap(),0,*data);*data=NULL;}return ok;
}
static BOOL optional_detect(const wchar_t *path) {
    unsigned char *file=NULL;size_t size=0;if(!zh_read_file(path,64*1024*1024,&file,&size)) return FALSE;
    if(size<sizeof(IMAGE_DOS_HEADER)) {HeapFree(GetProcessHeap(),0,file);return FALSE;}
    IMAGE_DOS_HEADER *dos=(IMAGE_DOS_HEADER*)file;
    if(dos->e_lfanew<0 || (size_t)dos->e_lfanew>size-sizeof(IMAGE_NT_HEADERS64)) {HeapFree(GetProcessHeap(),0,file);return FALSE;}
    IMAGE_NT_HEADERS64 *nt=(IMAGE_NT_HEADERS64*)(file+dos->e_lfanew);
    size_t mapped_size=nt->OptionalHeader.SizeOfImage;
    if(mapped_size<0x500000 || mapped_size>64*1024*1024) {HeapFree(GetProcessHeap(),0,file);return FALSE;}
    unsigned char *mapped=VirtualAlloc((void*)(uintptr_t)nt->OptionalHeader.ImageBase,mapped_size,
        MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!mapped) {HeapFree(GetProcessHeap(),0,file);return FALSE;}
    memcpy(mapped,file,nt->OptionalHeader.SizeOfHeaders);
    IMAGE_SECTION_HEADER *sections=IMAGE_FIRST_SECTION(nt);
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++) {
        if((uint64_t)sections[i].PointerToRawData+sections[i].SizeOfRawData>size ||
           (uint64_t)sections[i].VirtualAddress+sections[i].SizeOfRawData>mapped_size) return FALSE;
        memcpy(mapped+sections[i].VirtualAddress,file+sections[i].PointerToRawData,sections[i].SizeOfRawData);
    }
    IMAGE_DATA_DIRECTORY reloc=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    uint32_t offset=0;
    while(offset<reloc.Size) {
        IMAGE_BASE_RELOCATION *block=(IMAGE_BASE_RELOCATION*)(mapped+reloc.VirtualAddress+offset);
        if(block->SizeOfBlock<8 || block->SizeOfBlock>reloc.Size-offset) return FALSE;
        uint16_t *entries=(uint16_t*)(block+1);
        for(uint32_t i=0;i<(block->SizeOfBlock-8)/2;i++) if((entries[i]>>12)==IMAGE_REL_BASED_DIR64) {
            uint64_t value;unsigned char *at=mapped+block->VirtualAddress+(entries[i]&4095);
            memcpy(&value,at,8);value+=(uintptr_t)mapped-nt->OptionalHeader.ImageBase;memcpy(at,&value,8);
        }
        offset+=block->SizeOfBlock;
    }
    BOOL valid=validate_image(file,size,mapped,TRUE);
    unsigned char *saved_image=camera_image;camera_image=mapped;
    valid=valid && window_shape((const GuiRecord*)(mapped+SETTINGS_TABLE)) && panel_shape((const GuiRecord*)(mapped+PANEL_TABLE));
    if(valid) {
        mapped[0x2b200+32]^=1;valid=!validate_image(file,size,mapped,TRUE);mapped[0x2b200+32]^=1;
        mapped[PANEL_TABLE+4]^=1;valid=valid && !validate_image(file,size,mapped,TRUE);mapped[PANEL_TABLE+4]^=1;
    }
    camera_image=saved_image;VirtualFree(mapped,0,MEM_RELEASE);HeapFree(GetProcessHeap(),0,file);return valid;
}
int wmain(int argc,wchar_t **argv) {
    REQUIRE(argc==2 || (argc==4 && !wcscmp(argv[2],L"--detect-exe")));
    camera_image=VirtualAlloc(NULL,0x500000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);REQUIRE(camera_image);
    GuiRecord *window=(GuiRecord*)(camera_image+SETTINGS_TABLE),*panel=(GuiRecord*)(camera_image+PANEL_TABLE);
    window[6]=(GuiRecord){.type=1,.caption=labels[0].text,.click=(ClickFn)(camera_image+DEFAULTS_RVA)};
    window[7]=(GuiRecord){.type=1,.caption=labels[1].text,.click=(ClickFn)(camera_image+APPLY_RVA)};
    window[8]=(GuiRecord){.type=1,.caption=labels[2].text,.click=(ClickFn)(camera_image+CANCEL_RVA)};
    panel[26]=(GuiRecord){.type=2,.id=17,.x=148,.y=(int16_t)0x8008,.width=100,.caption=labels[3].text,.click=(ClickFn)(camera_image+0xa8330)};
    unsigned char source_snapshot[27*sizeof(GuiRecord)];memcpy(source_snapshot,panel,sizeof(source_snapshot));
    thunk(camera_image+DEFAULTS_RVA,mock_defaults);thunk(camera_image+APPLY_RVA,mock_apply);
    thunk(camera_image+CANCEL_RVA,mock_cancel);thunk(camera_image+CLOSE_RVA,mock_close);
    original_layout=mock_layout;original_create=mock_create;camera_log=quiet;native_update=update;feature_ready=TRUE;
    REQUIRE(fixture_path(argv[1],L"transactions"));zh_camera_preferences_init(&preferences);
    REQUIRE(native_updates==0 && preferences.applied);
    create_hook();GuiRecord *box=new_checkbox();REQUIRE(box && (box->state&0x40) && box->x==228 && box->y==(int16_t)0x8000);
    REQUIRE(table(panel_bytes)[26].x==72 && !memcmp(source_snapshot,panel,sizeof(source_snapshot)));
    REQUIRE(native_updates==1 && last_native && preferences.dialog_open);
    passed("native_checkbox_default_checked_owned_copy_and_left_shift");

    unsigned updates=native_updates;click_pending(FALSE);
    REQUIRE(preferences.applied && !preferences.pending && native_updates==updates);
    invoke_close();REQUIRE(preferences.applied && !preferences.dialog_open && native_updates==updates);
    REQUIRE(GetFileAttributesW(preference_path)==INVALID_FILE_ATTRIBUTES);passed("close_x_cancels_pending_without_writing");
    create_hook();click_pending(FALSE);invoke_close();REQUIRE(preferences.applied && !preferences.dialog_open);
    passed("escape_close_cancels_pending");
    create_hook();click_pending(FALSE);table(window_bytes)[8].click(table(window_bytes)+8);
    REQUIRE(preferences.applied && !preferences.dialog_open);passed("original_cancel_callback_preserved");

    create_hook();click_pending(FALSE);table(window_bytes)[7].click(table(window_bytes)+7);
    REQUIRE(!preferences.applied && !preferences.dialog_open && !last_native);
    ZhCameraPreferences reloaded;DWORD error=0;
    REQUIRE(zh_camera_preferences_load(&reloaded,preference_path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("apply_commits_only_after_native_close_and_persists");
    create_hook();REQUIRE(!(new_checkbox()->state&0x40));click_pending(TRUE);
    engine_apply_succeeds=FALSE;updates=native_updates;table(window_bytes)[7].click(table(window_bytes)+7);
    REQUIRE(!preferences.applied && preferences.pending && preferences.dialog_open && native_updates==updates && settings_window);
    engine_apply_succeeds=TRUE;invoke_close();passed("native_apply_failure_keeps_pending_and_active_value");

    create_hook();table(window_bytes)[6].click(table(window_bytes)+6);
    REQUIRE(!preferences.applied && preferences.pending && (new_checkbox()->state&0x40) && !last_native);
    invoke_close();passed("settings_defaults_are_pending_until_apply");
    create_hook();int controls_tab=1;memcpy(window_bytes+0x168,&controls_tab,4);
    unsigned defaults_before=original_defaults;table(window_bytes)[6].click(table(window_bytes)+6);
    REQUIRE(!preferences.applied && !preferences.pending && original_defaults==defaults_before+1);
    invoke_close();passed("control_defaults_do_not_change_camera_preference");

    REQUIRE(fixture_path(argv[1],L"save-failure"));REQUIRE(CreateDirectoryW(preference_path,NULL));
    create_hook();click_pending(TRUE);updates=native_updates;table(window_bytes)[7].click(table(window_bytes)+7);
    REQUIRE(!preferences.applied && !preferences.dialog_open && native_updates==updates);
    passed("preference_save_failure_retains_active_value");
    bad_owner=TRUE;create_hook();REQUIRE(!preferences.dialog_open && !settings_window && !settings_panel);
    invoke_close();bad_owner=FALSE;passed("unexpected_dialog_owner_rejects_transaction");

    GuiRecord original_last=panel[26];panel[26].id=99;create_hook();
    REQUIRE(!preferences.dialog_open && !settings_panel && table(panel_bytes)[26].x==148);
    invoke_close();panel[26]=original_last;passed("mismatched_original_table_passthrough");
    creating=TRUE;unsigned calls=layout_calls;layout_hook(panel_bytes,panel,26,1);creating=FALSE;
    int last;memcpy(&last,panel_bytes+0x90,4);REQUIRE(last==26 && layout_calls==calls+1);release_table(panel_bytes);
    passed("borrowed_layout_passthrough");

    ZhCameraHookSpec specs[3],unchanged[3];memset(specs,0xa5,sizeof(specs));memcpy(unchanged,specs,sizeof(specs));
    size_t count=3;updates=native_updates;
    REQUIRE(!zh_camera_feature_prepare(GetModuleHandleW(NULL),camera_image,"unknown",quiet,update,specs,&count));
    REQUIRE(count==0 && !memcmp(specs,unchanged,sizeof(specs)) && native_updates==updates);
    count=1;REQUIRE(!zh_camera_feature_prepare(GetModuleHandleW(NULL),camera_image,reviewed_sha,quiet,update,specs,&count));
    REQUIRE(count==0 && native_updates==updates);passed("prepare_rejects_unknown_hash_and_capacity_without_game_writes");
    count=3;REQUIRE(!zh_camera_feature_prepare(GetModuleHandleW(NULL),camera_image,reviewed_sha,quiet,update,specs,&count));
    REQUIRE(count==0 && native_updates==updates);passed("claimed_g_hash_with_owned_exe_is_rejected");
    unsigned char malformed[512]={0};REQUIRE(!validate_image(malformed,sizeof(malformed),camera_image,FALSE));
    ((IMAGE_DOS_HEADER*)malformed)->e_magic=IMAGE_DOS_SIGNATURE;((IMAGE_DOS_HEADER*)malformed)->e_lfanew=500;
    REQUIRE(!validate_image(malformed,sizeof(malformed),camera_image,FALSE));
    REQUIRE(!validate_image(malformed,65,camera_image,FALSE));passed("malformed_pe_ranges_rejected");
    if(argc==4) {REQUIRE(optional_detect(argv[3]));passed("explicit_g_readonly_detection_and_loaded_mutations");}
    VirtualFree(camera_image,0,MEM_RELEASE);
    printf("CAMERA_FEATURE_CASES_PASSED=%u; owned GUI only; no game execution or input.\n",cases);return 0;
}
