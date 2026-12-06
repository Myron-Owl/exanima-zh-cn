/* Owned files only. No game process, configuration, registry or input APIs. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "camera_preferences.h"

#define REQUIRE(test) do {if(!(test)) {fprintf(stderr,"Check failed at line %d: %s (Win32 %lu)\n",__LINE__,#test,GetLastError());return 1;}} while(0)
static unsigned cases;
static void passed(const char *name) {printf("CASE %s PASS\n",name);cases++;}
static BOOL path_for(const wchar_t *root,const wchar_t *name,wchar_t path[MAX_PATH]) {
    wchar_t folder[MAX_PATH];
    if(_snwprintf(folder,MAX_PATH,L"%ls\\%ls",root,name)<0 || !CreateDirectoryW(folder,NULL)) return FALSE;
    return _snwprintf(path,MAX_PATH,L"%ls\\preferences.ini",folder)>0;
}
static BOOL put_bytes(const wchar_t *path,const void *data,DWORD length) {
    HANDLE file=CreateFileW(path,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE) return FALSE;
    DWORD wrote=0;BOOL ok=WriteFile(file,data,length,&wrote,NULL) && wrote==length;
    CloseHandle(file);return ok;
}
static BOOL put(const wchar_t *path,const char *text) {return put_bytes(path,text,(DWORD)strlen(text));}
static char *get(const wchar_t *path,DWORD *length) {
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(file==INVALID_HANDLE_VALUE) return NULL;
    *length=GetFileSize(file,NULL);char *data=malloc((size_t)*length+1);DWORD got=0;
    if(!data || !ReadFile(file,data,*length,&got,NULL) || got!=*length) {free(data);data=NULL;}
    else data[got]=0;
    CloseHandle(file);return data;
}
int wmain(int argc,wchar_t **argv) {
    REQUIRE(argc==2);
    wchar_t path[MAX_PATH];ZhCameraPreferences state,reloaded;DWORD error=123;
    REQUIRE(path_for(argv[1],L"first-run",path));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_MISSING);
    REQUIRE(error==ERROR_SUCCESS && state.applied && state.pending && !state.dialog_open);
    REQUIRE(GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES);
    passed("first_run_defaults_without_creating_file");

    zh_camera_preferences_open(&state);
    REQUIRE(zh_camera_preferences_toggle(&state));
    REQUIRE(state.applied && !state.pending);
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(!state.applied && !state.pending && error==ERROR_SUCCESS && state.dialog_open);
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED);
    REQUIRE(!reloaded.applied && !reloaded.pending);
    passed("apply_disabled_persists_after_restart");

    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_toggle(&state));
    REQUIRE(state.pending && !state.applied);
    zh_camera_preferences_cancel(&state);
    REQUIRE(!state.dialog_open && !state.pending && !state.applied);
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("cancel_discards_pending_without_writing");

    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_defaults(&state));
    REQUIRE(state.pending && !state.applied);
    zh_camera_preferences_cancel(&state);
    REQUIRE(!state.pending && !state.applied);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_defaults(&state));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(state.applied && state.pending);
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && reloaded.applied);
    passed("defaults_are_staged_until_applied");

    REQUIRE(path_for(argv[1],L"unrelated-fields",path));
    const char *unrelated="; existing comment\r\n[Other]\r\nMusic=7\r\n[ Camera ]\r\n AutoRotateCamera = 1 \r\n[Next]\r\nValue=keep\r\n";
    REQUIRE(put(path,unrelated));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_LOADED && state.applied);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    DWORD length;char *saved=get(path,&length);REQUIRE(saved);
    const char *expected="; existing comment\r\n[Other]\r\nMusic=7\r\n[ Camera ]\r\n AutoRotateCamera = 0 \r\n[Next]\r\nValue=keep\r\n";
    REQUIRE(length==strlen(expected) && !memcmp(saved,expected,length));free(saved);
    passed("only_owned_value_changes_other_fields_preserved");

    REQUIRE(path_for(argv[1],L"missing-key",path));
    REQUIRE(put(path,"[Other]\nKeep=unchanged"));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_MISSING && state.applied);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    saved=get(path,&length);REQUIRE(saved);
    REQUIRE(strstr(saved,"[Other]\nKeep=unchanged\r\n[Camera]\r\nAutoRotateCamera=0\r\n"));free(saved);
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("missing_key_default_and_append_preserve_existing_data");

    REQUIRE(path_for(argv[1],L"malformed-value",path));
    REQUIRE(put(path,"[Camera]\r\nAutoRotateCamera=banana\r\n"));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_INVALID);
    REQUIRE(state.applied && state.pending && !state.dialog_open && error==ERROR_INVALID_DATA);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("malformed_value_reports_default_and_can_be_replaced");

    REQUIRE(path_for(argv[1],L"duplicate-key",path));
    const char *duplicate="[Camera]\nAutoRotateCamera=0\nAutoRotateCamera=1\n";
    REQUIRE(put(path,duplicate));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_INVALID && state.applied);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(!zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(error==ERROR_INVALID_DATA && state.applied && !state.pending && state.dialog_open);
    saved=get(path,&length);REQUIRE(saved && length==strlen(duplicate) && !memcmp(saved,duplicate,length));free(saved);
    passed("ambiguous_duplicate_rejected_without_rewriting");

    REQUIRE(path_for(argv[1],L"locked-write",path));
    REQUIRE(put(path,"[Camera]\nAutoRotateCamera=1\n"));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_LOADED);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    HANDLE lock=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
    REQUIRE(lock!=INVALID_HANDLE_VALUE);
    REQUIRE(!zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(error!=ERROR_SUCCESS && state.applied && !state.pending && state.dialog_open);
    REQUIRE(CloseHandle(lock));
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && reloaded.applied);
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("atomic_replace_failure_preserves_file_and_state_then_retry_succeeds");

    REQUIRE(_snwprintf(path,MAX_PATH,L"%ls\\parent-not-created\\preferences.ini",argv[1])>0);
    zh_camera_preferences_init(&state);zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(!zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(error==ERROR_PATH_NOT_FOUND && state.applied && !state.pending && state.dialog_open);
    passed("missing_parent_failure_not_committed");

    REQUIRE(zh_camera_preferences_load(&state,L"preferences.ini",&error)==ZH_CAMERA_PREFS_DEFAULT_BAD_PATH);
    REQUIRE(state.applied && error==ERROR_BAD_PATHNAME);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(!zh_camera_preferences_apply(&state,L"C:\\elsewhere.ini",&error));
    REQUIRE(error==ERROR_BAD_PATHNAME && state.applied && !state.pending);
    REQUIRE(!zh_camera_preferences_apply(&state,L"C:\\folder/..\\preferences.ini",&error));
    REQUIRE(error==ERROR_BAD_PATHNAME);
    passed("relative_other_filename_and_traversal_rejected");

    REQUIRE(path_for(argv[1],L"utf8-bom",path));
    REQUIRE(put(path,"\xef\xbb\xbf; preserve BOM\n[camera]\nautorotatecamera=0\n"));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_LOADED && !state.applied);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_defaults(&state));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    saved=get(path,&length);REQUIRE(saved && !memcmp(saved,"\xef\xbb\xbf",3));free(saved);
    passed("utf8_bom_and_case_insensitive_key");

    REQUIRE(path_for(argv[1],L"unsupported-encoding",path));
    const unsigned char utf16[]={0xff,0xfe,'[',0,'C',0,']',0};
    REQUIRE(put_bytes(path,utf16,sizeof(utf16)));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_INVALID && state.applied);
    const char embedded[]="[Camera]\nAutoRotateCamera=0\0ignored";
    REQUIRE(put_bytes(path,embedded,sizeof(embedded)-1));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_INVALID && state.applied);
    REQUIRE(put(path,"[Camera\nAutoRotateCamera=0\n"));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_INVALID && state.applied);
    passed("nul_unsupported_encoding_and_broken_syntax_rejected");

    REQUIRE(path_for(argv[1],L"too-large",path));
    char *large=malloc(65537);REQUIRE(large);memset(large,' ',65537);
    REQUIRE(put_bytes(path,large,65537));free(large);
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_IO_ERROR);
    REQUIRE(error==ERROR_FILE_TOO_LARGE && state.applied);
    passed("bounded_config_read");

    REQUIRE(path_for(argv[1],L"directory-instead",path));
    REQUIRE(CreateDirectoryW(path,NULL));
    REQUIRE(zh_camera_preferences_load(&state,path,&error)==ZH_CAMERA_PREFS_DEFAULT_IO_ERROR);
    REQUIRE(state.applied && error!=ERROR_SUCCESS);
    zh_camera_preferences_open(&state);REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(!zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(error==ERROR_DIRECTORY && state.applied && !state.pending);
    passed("directory_is_not_overwritten");

    REQUIRE(path_for(argv[1],L"unicode-\x6d4b\x8bd5",path));
    zh_camera_preferences_init(&state);zh_camera_preferences_open(&state);
    REQUIRE(zh_camera_preferences_set_pending(&state,FALSE));
    REQUIRE(zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(zh_camera_preferences_load(&reloaded,path,&error)==ZH_CAMERA_PREFS_LOADED && !reloaded.applied);
    passed("unicode_absolute_path");

    zh_camera_preferences_init(&state);
    REQUIRE(!zh_camera_preferences_toggle(&state) && !zh_camera_preferences_defaults(&state));
    REQUIRE(!zh_camera_preferences_apply(&state,path,&error));
    REQUIRE(error==ERROR_INVALID_PARAMETER && state.applied && state.pending && !state.dialog_open);
    passed("closed_dialog_operations_do_not_commit");
    printf("CAMERA_PREFERENCES_CASES_PASSED=%u\n",cases);return 0;
}
