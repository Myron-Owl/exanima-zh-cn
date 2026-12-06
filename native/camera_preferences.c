#define WIN32_LEAN_AND_MEAN
#include "camera_preferences.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define PREFS_MAX_BYTES 65536u
typedef struct {
    BOOL found, value_valid, value;
    size_t value_begin, value_end;
} ParsedPreference;
static LONG temporary_sequence;

static void failure(DWORD *error, DWORD value) {if(error) *error=value;}
static BOOL space(char c) {return c==' ' || c=='\t';}
static unsigned char lower(unsigned char c) {return c>='A' && c<='Z'?(unsigned char)(c+32):c;}
static BOOL equal(const unsigned char *bytes,size_t length,const char *literal) {
    if(strlen(literal)!=length) return FALSE;
    for(size_t i=0;i<length;i++) if(lower(bytes[i])!=lower((unsigned char)literal[i])) return FALSE;
    return TRUE;
}
static BOOL checked_path(const wchar_t *path,wchar_t full[MAX_PATH],DWORD *error) {
    if(!path || wcslen(path)>=MAX_PATH-48 ||
       !((path[0]>=L'A' && path[0]<=L'Z') || (path[0]>=L'a' && path[0]<=L'z')) ||
       path[1]!=L':' || (path[2]!=L'\\' && path[2]!=L'/')) {
        failure(error,ERROR_BAD_PATHNAME);return FALSE;
    }
    DWORD length=GetFullPathNameW(path,MAX_PATH,full,NULL);
    wchar_t *name=length && length<MAX_PATH?wcsrchr(full,L'\\'):NULL;
    if(!name || length>=MAX_PATH-48 || _wcsicmp(name+1,L"preferences.ini")) {
        failure(error,ERROR_BAD_PATHNAME);return FALSE;
    }
    // No alternate data streams or traversal segments, including mixed slashes.
    if(wcschr(path+2,L':')) {
        failure(error,ERROR_BAD_PATHNAME);return FALSE;
    }
    for(const wchar_t *part=path+3;*part;) {
        const wchar_t *end=part;while(*end && *end!=L'\\' && *end!=L'/') end++;
        if((end-part==1 && part[0]==L'.') || (end-part==2 && part[0]==L'.' && part[1]==L'.')) {
            failure(error,ERROR_BAD_PATHNAME);return FALSE;
        }
        part=*end?end+1:end;
    }
    failure(error,ERROR_SUCCESS);return TRUE;
}
static BOOL read_preference(const wchar_t *path,unsigned char **bytes,size_t *size,BOOL *missing,DWORD *error) {
    *bytes=NULL;*size=0;*missing=FALSE;
    HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL);
    if(file==INVALID_HANDLE_VALUE) {
        DWORD value=GetLastError();
        if(value==ERROR_FILE_NOT_FOUND || value==ERROR_PATH_NOT_FOUND) {
            *missing=TRUE;failure(error,ERROR_SUCCESS);return TRUE;
        }
        failure(error,value);return FALSE;
    }
    LARGE_INTEGER length;DWORD got=0;BOOL ok=FALSE;
    if(!GetFileSizeEx(file,&length)) failure(error,GetLastError());
    else if(length.QuadPart<0 || length.QuadPart>PREFS_MAX_BYTES) failure(error,ERROR_FILE_TOO_LARGE);
    else {
        *bytes=malloc((size_t)length.QuadPart+1);
        if(!*bytes) failure(error,ERROR_NOT_ENOUGH_MEMORY);
        else if(!ReadFile(file,*bytes,(DWORD)length.QuadPart,&got,NULL)) failure(error,GetLastError());
        else if(got!=(DWORD)length.QuadPart) failure(error,ERROR_READ_FAULT);
        else {*size=got;(*bytes)[got]=0;ok=TRUE;failure(error,ERROR_SUCCESS);}
    }
    CloseHandle(file);
    if(!ok) {free(*bytes);*bytes=NULL;*size=0;}
    return ok;
}
static BOOL parse_preference(const unsigned char *bytes,size_t size,ParsedPreference *parsed) {
    memset(parsed,0,sizeof(*parsed));BOOL camera=FALSE;
    if(size && (!bytes || memchr(bytes,0,size))) return FALSE;
    size_t position=size>=3 && !memcmp(bytes,"\xef\xbb\xbf",3)?3:0;
    if(size>=2 && ((bytes[0]==0xff && bytes[1]==0xfe) || (bytes[0]==0xfe && bytes[1]==0xff))) return FALSE;
    while(position<size) {
        size_t begin=position,end=position;
        while(end<size && bytes[end]!='\r' && bytes[end]!='\n') end++;
        position=end;
        if(position<size && bytes[position]=='\r') position++;
        if(position<size && bytes[position]=='\n') position++;
        while(begin<end && space((char)bytes[begin])) begin++;
        while(end>begin && space((char)bytes[end-1])) end--;
        if(begin==end || bytes[begin]==';' || bytes[begin]=='#') continue;
        if(bytes[begin]=='[') {
            size_t close=begin+1;
            while(close<end && bytes[close]!=']') close++;
            if(close==end) return FALSE;
            size_t tail=close+1;
            while(tail<end && space((char)bytes[tail])) tail++;
            if(tail<end && bytes[tail]!=';' && bytes[tail]!='#') return FALSE;
            size_t left=begin+1,right=close;
            while(left<right && space((char)bytes[left])) left++;
            while(right>left && space((char)bytes[right-1])) right--;
            if(left==right) return FALSE;
            camera=equal(bytes+left,right-left,"Camera");continue;
        }
        size_t separator=begin;
        while(separator<end && bytes[separator]!='=') separator++;
        if(separator==end) return FALSE;
        size_t key_end=separator;
        while(key_end>begin && space((char)bytes[key_end-1])) key_end--;
        if(key_end==begin) return FALSE;
        if(!camera || !equal(bytes+begin,key_end-begin,"AutoRotateCamera")) continue;
        if(parsed->found) return FALSE;
        size_t value_begin=separator+1;
        while(value_begin<end && space((char)bytes[value_begin])) value_begin++;
        parsed->found=TRUE;parsed->value_begin=value_begin;parsed->value_end=end;
        parsed->value_valid=end==value_begin+1 && (bytes[value_begin]=='0' || bytes[value_begin]=='1');
        parsed->value=parsed->value_valid && bytes[value_begin]=='1';
    }
    return TRUE;
}
static BOOL save_preference(const wchar_t *path,BOOL enabled,DWORD *error) {
    wchar_t full[MAX_PATH];if(!checked_path(path,full,error)) return FALSE;
    wchar_t parent[MAX_PATH];wcscpy(parent,full);wchar_t *slash=wcsrchr(parent,L'\\');
    if(slash==parent+2) slash[1]=0;else *slash=0;
    DWORD attributes=GetFileAttributesW(parent);
    if(attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_DIRECTORY)) {
        failure(error,ERROR_PATH_NOT_FOUND);return FALSE;
    }
    attributes=GetFileAttributesW(full);
    if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_DIRECTORY)) {
        failure(error,ERROR_DIRECTORY);return FALSE;
    }
    unsigned char *original=NULL;size_t original_size=0;BOOL missing=FALSE;
    if(!read_preference(full,&original,&original_size,&missing,error)) return FALSE;
    (void)missing;
    ParsedPreference parsed;
    if(!parse_preference(original,original_size,&parsed)) {
        free(original);failure(error,ERROR_INVALID_DATA);return FALSE;
    }
    const char *suffix="[Camera]\r\nAutoRotateCamera=";
    BOOL newline=original_size && original[original_size-1]!='\n' && original[original_size-1]!='\r';
    size_t length=parsed.found?original_size-(parsed.value_end-parsed.value_begin)+1:
        original_size+(newline?2:0)+strlen(suffix)+3;
    if(length>PREFS_MAX_BYTES) {free(original);failure(error,ERROR_FILE_TOO_LARGE);return FALSE;}
    unsigned char *output=malloc(length);
    if(!output) {free(original);failure(error,ERROR_NOT_ENOUGH_MEMORY);return FALSE;}
    if(parsed.found) {
        memcpy(output,original,parsed.value_begin);output[parsed.value_begin]=enabled?'1':'0';
        memcpy(output+parsed.value_begin+1,original+parsed.value_end,original_size-parsed.value_end);
    } else {
        size_t at=0;if(original_size) {memcpy(output,original,original_size);at=original_size;}
        if(newline) {output[at++]='\r';output[at++]='\n';}
        memcpy(output+at,suffix,strlen(suffix));at+=strlen(suffix);
        output[at++]=enabled?'1':'0';output[at++]='\r';output[at++]='\n';
    }
    free(original);
    wchar_t temporary[MAX_PATH];HANDLE file=INVALID_HANDLE_VALUE;
    for(unsigned attempt=0;attempt<16;attempt++) {
        LONG sequence=InterlockedIncrement(&temporary_sequence);
        _snwprintf(temporary,MAX_PATH,L"%ls.tmp-%lu-%ld",full,GetCurrentProcessId(),sequence);
        file=CreateFileW(temporary,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
        if(file!=INVALID_HANDLE_VALUE) break;
        DWORD value=GetLastError();
        if(value!=ERROR_FILE_EXISTS && value!=ERROR_ALREADY_EXISTS) {free(output);failure(error,value);return FALSE;}
    }
    if(file==INVALID_HANDLE_VALUE) {free(output);failure(error,ERROR_FILE_EXISTS);return FALSE;}
    DWORD wrote=0;BOOL ok=WriteFile(file,output,(DWORD)length,&wrote,NULL);
    DWORD value=ok && wrote==length?ERROR_SUCCESS:ok?ERROR_WRITE_FAULT:GetLastError();
    if(value==ERROR_SUCCESS && !FlushFileBuffers(file)) value=GetLastError();
    if(!CloseHandle(file) && value==ERROR_SUCCESS) value=GetLastError();
    free(output);
    if(value!=ERROR_SUCCESS) {failure(error,value);return FALSE;}
    if(!MoveFileExW(temporary,full,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        failure(error,GetLastError());return FALSE;
    }
    failure(error,ERROR_SUCCESS);return TRUE;
}

void zh_camera_preferences_init(ZhCameraPreferences *state) {
    if(state) *state=(ZhCameraPreferences){TRUE,TRUE,FALSE};
}
ZhCameraPreferencesLoad zh_camera_preferences_load(ZhCameraPreferences *state,const wchar_t *path,DWORD *error) {
    if(!state) {failure(error,ERROR_INVALID_PARAMETER);return ZH_CAMERA_PREFS_DEFAULT_BAD_PATH;}
    zh_camera_preferences_init(state);
    wchar_t full[MAX_PATH];if(!checked_path(path,full,error)) return ZH_CAMERA_PREFS_DEFAULT_BAD_PATH;
    unsigned char *bytes=NULL;size_t size=0;BOOL missing=FALSE;
    if(!read_preference(full,&bytes,&size,&missing,error)) return ZH_CAMERA_PREFS_DEFAULT_IO_ERROR;
    if(missing) return ZH_CAMERA_PREFS_DEFAULT_MISSING;
    ParsedPreference parsed;BOOL valid=parse_preference(bytes,size,&parsed);free(bytes);
    if(!valid || (parsed.found && !parsed.value_valid)) {
        failure(error,ERROR_INVALID_DATA);return ZH_CAMERA_PREFS_DEFAULT_INVALID;
    }
    if(!parsed.found) {failure(error,ERROR_SUCCESS);return ZH_CAMERA_PREFS_DEFAULT_MISSING;}
    state->applied=state->pending=parsed.value;
    failure(error,ERROR_SUCCESS);return ZH_CAMERA_PREFS_LOADED;
}
void zh_camera_preferences_open(ZhCameraPreferences *state) {
    if(state) {state->pending=state->applied;state->dialog_open=TRUE;}
}
BOOL zh_camera_preferences_set_pending(ZhCameraPreferences *state,BOOL enabled) {
    if(!state || !state->dialog_open) return FALSE;
    state->pending=enabled!=FALSE;return TRUE;
}
BOOL zh_camera_preferences_toggle(ZhCameraPreferences *state) {
    return state && zh_camera_preferences_set_pending(state,!state->pending);
}
BOOL zh_camera_preferences_defaults(ZhCameraPreferences *state) {
    return zh_camera_preferences_set_pending(state,TRUE);
}
void zh_camera_preferences_cancel(ZhCameraPreferences *state) {
    if(state) {state->pending=state->applied;state->dialog_open=FALSE;}
}
BOOL zh_camera_preferences_apply(ZhCameraPreferences *state,const wchar_t *path,DWORD *error) {
    if(!state || !state->dialog_open) {failure(error,ERROR_INVALID_PARAMETER);return FALSE;}
    if(!save_preference(path,state->pending,error)) return FALSE;
    state->applied=state->pending;failure(error,ERROR_SUCCESS);return TRUE;
}
