/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host adapter for Windows qualification. The stress model and its oracle are
 * shared with the POSIX adapter; only filesystem and clock calls live here. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include "fsstress.h"
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

typedef struct {HANDLE file;char path[256];int live;} open_state;
static open_state open_files[FS_FILES+2];

static int error_errno(void)
{
    if(errno==ENOENT)return FS_MISSING;
    if(errno==EEXIST)return FS_EXISTS;
#ifdef ENOTEMPTY
    if(errno==ENOTEMPTY)return FS_NOTEMPTY;
#endif
    if(errno==ENOMEM)return -6;
    if(errno==ENOSPC)return -36;
    if(errno==EACCES || errno==EPERM || errno==EROFS)return -8;
    return FS_IO;
}

static int error_windows(DWORD error)
{
    switch(error) {
    case ERROR_FILE_NOT_FOUND:case ERROR_PATH_NOT_FOUND:case ERROR_INVALID_DRIVE:
        return FS_MISSING;
    case ERROR_FILE_EXISTS:case ERROR_ALREADY_EXISTS:
        return FS_EXISTS;
    case ERROR_DIR_NOT_EMPTY:
        return FS_NOTEMPTY;
    case ERROR_ACCESS_DENIED:case ERROR_WRITE_PROTECT:
        return -8;
    case ERROR_DISK_FULL:case ERROR_HANDLE_DISK_FULL:
        return -36;
    case ERROR_NOT_ENOUGH_MEMORY:case ERROR_OUTOFMEMORY:
        return -6;
    default:
        return FS_IO;
    }
}

static HANDLE native_handle(int64_t handle)
{
    if(handle<1 || handle>(int64_t)(sizeof(open_files)/sizeof(open_files[0])))return INVALID_HANDLE_VALUE;
    open_state *state=&open_files[handle-1];
    return state->live?state->file:INVALID_HANDLE_VALUE;
}

static int64_t encoded_handle(size_t slot)
{
    return (int64_t)slot+1;
}

static int stat_handle(HANDLE handle,fs_info *out)
{
    BY_HANDLE_FILE_INFORMATION info;
    if(!GetFileInformationByHandle(handle,&info))return error_windows(GetLastError());
    uint64_t size=((uint64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;
    uint64_t identity=((uint64_t)info.nFileIndexHigh<<32)|info.nFileIndexLow;
    uint32_t type=(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)?0U:
        (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?2U:1U;
    *out=(fs_info){type,size,identity};
    return FS_OK;
}

int io_native(void){return 0;}
int io_enter(const char *root){(void)root;return FS_OK;}

int io_open(const char *path,int64_t *handle)
{
    size_t slot=0;
    while(slot<sizeof(open_files)/sizeof(open_files[0]) && open_files[slot].live)slot++;
    if(slot==sizeof(open_files)/sizeof(open_files[0]))return -6;
    if(strlen(path)>=sizeof(open_files[slot].path))return -10;
    HANDLE file=CreateFileA(path,GENERIC_READ|GENERIC_WRITE,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return error_windows(GetLastError());
    open_files[slot].file=file;
    strcpy(open_files[slot].path,path);
    open_files[slot].live=1;
    *handle=encoded_handle(slot);
    return FS_OK;
}

int io_close(int64_t handle)
{
    if(handle<1 || handle>(int64_t)(sizeof(open_files)/sizeof(open_files[0])))return FS_IO;
    open_state *state=&open_files[handle-1];
    if(!state->live)return FS_IO;
    HANDLE file=native_handle(handle);
    if(file==INVALID_HANDLE_VALUE)return FS_IO;
    if(!CloseHandle(file))return error_windows(GetLastError());
    memset(state,0,sizeof(*state));
    return FS_OK;
}

int io_create(const char *path)
{
    HANDLE file=CreateFileA(path,GENERIC_READ|GENERIC_WRITE,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return error_windows(GetLastError());
    return CloseHandle(file)?FS_OK:error_windows(GetLastError());
}

int io_mkdir(const char *path)
{
    return CreateDirectoryA(path,NULL)?FS_OK:error_windows(GetLastError());
}

int io_remove(const char *path,int directory)
{
    BOOL ok=directory?RemoveDirectoryA(path):DeleteFileA(path);
    return ok?FS_OK:error_windows(GetLastError());
}

int io_move(const char *source,const char *destination)
{
    size_t source_length=strlen(source),destination_length=strlen(destination);
    DWORD attributes=GetFileAttributesA(source);
    if(attributes==INVALID_FILE_ATTRIBUTES)return error_windows(GetLastError());
    int directory=(attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
    size_t slots[FS_FILES+2],affected=0;
    char moved_paths[FS_FILES+2][256];LARGE_INTEGER positions[FS_FILES+2];
    for(size_t i=0;i<sizeof(open_files)/sizeof(open_files[0]);i++) {
        open_state *state=&open_files[i];
        if(!state->live)continue;
        int match=!strncmp(state->path,source,source_length) &&
            (state->path[source_length]=='/' || state->path[source_length]==0);
        if(!match)continue;
        if(!directory && state->path[source_length]!=0)continue;
        if(destination_length+strlen(state->path+source_length)>=sizeof(moved_paths[0]))return -10;
        snprintf(moved_paths[affected],sizeof(moved_paths[affected]),"%s%s",destination,state->path+source_length);
        slots[affected]=i;
        if(directory) {
            if(!SetFilePointerEx(state->file,(LARGE_INTEGER){.QuadPart=0},&positions[affected],FILE_CURRENT))return error_windows(GetLastError());
        }
        affected++;
    }

    /* Win32 refuses to rename a directory while a descendant is open even
     * when each handle shares delete access. Preserve POSIX open-file identity
     * by suspending those handles for the namespace move and reopening the same
     * file IDs at their new paths with the original offsets. */
    if(directory && affected) {
        for(size_t i=0;i<affected;i++) {
            open_state *state=&open_files[slots[i]];
            if(!CloseHandle(state->file))return error_windows(GetLastError());
            state->file=INVALID_HANDLE_VALUE;
        }
    }
    if(!MoveFileA(source,destination)) {
        DWORD move_error=GetLastError();
        for(size_t i=0;i<affected && directory;i++) {
            open_state *state=&open_files[slots[i]];
            HANDLE file=CreateFileA(state->path,GENERIC_READ|GENERIC_WRITE,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,NULL);
            if(file==INVALID_HANDLE_VALUE){state->live=0;continue;}
            state->file=file;
            SetFilePointerEx(file,positions[i],NULL,FILE_BEGIN);
        }
        return error_windows(move_error);
    }
    for(size_t i=0;i<affected;i++) {
        open_state *state=&open_files[slots[i]];
        strcpy(state->path,moved_paths[i]);
        if(directory) {
            HANDLE file=CreateFileA(state->path,GENERIC_READ|GENERIC_WRITE,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL,NULL);
            if(file==INVALID_HANDLE_VALUE){state->live=0;return error_windows(GetLastError());}
            state->file=file;
            if(!SetFilePointerEx(file,positions[i],NULL,FILE_BEGIN))return error_windows(GetLastError());
        }
    }
    return FS_OK;
}

int io_stat(const char *path,fs_info *out)
{
    HANDLE file=CreateFileA(path,FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if(file==INVALID_HANDLE_VALUE)return error_windows(GetLastError());
    int result=stat_handle(file,out);
    CloseHandle(file);
    return result;
}

int io_seek(int64_t handle,uint32_t offset)
{
    HANDLE file=native_handle(handle);
    LARGE_INTEGER position;position.QuadPart=offset;
    return file==INVALID_HANDLE_VALUE?FS_IO:
        SetFilePointerEx(file,position,NULL,FILE_BEGIN)?FS_OK:error_windows(GetLastError());
}

fs_result io_read(int64_t handle,void *data,uint32_t count)
{
    HANDLE file=native_handle(handle);DWORD amount=0;
    if(file==INVALID_HANDLE_VALUE)return (fs_result){FS_IO,0};
    if(!ReadFile(file,data,count,&amount,NULL))return (fs_result){error_windows(GetLastError()),0};
    return (fs_result){FS_OK,(uint32_t)amount};
}

fs_result io_write(int64_t handle,const void *data,uint32_t count)
{
    HANDLE file=native_handle(handle);DWORD amount=0;
    if(file==INVALID_HANDLE_VALUE)return (fs_result){FS_IO,0};
    if(!WriteFile(file,data,count,&amount,NULL))return (fs_result){error_windows(GetLastError()),0};
    return (fs_result){FS_OK,(uint32_t)amount};
}

int io_resize(int64_t handle,uint32_t size)
{
    HANDLE file=native_handle(handle);
    if(file==INVALID_HANDLE_VALUE)return FS_IO;
    LARGE_INTEGER zero={0},saved,end;int result=FS_OK;
    if(!SetFilePointerEx(file,zero,&saved,FILE_CURRENT))return error_windows(GetLastError());
    end.QuadPart=size;
    if(!SetFilePointerEx(file,end,NULL,FILE_BEGIN))result=error_windows(GetLastError());
    else if(!SetEndOfFile(file))result=error_windows(GetLastError());
    if(!SetFilePointerEx(file,saved,NULL,FILE_BEGIN) && result==FS_OK)result=error_windows(GetLastError());
    return result;
}

int io_list(const char *path,fs_entry *out,uint32_t capacity,uint32_t *count)
{
    char pattern[256];
    int length=snprintf(pattern,sizeof(pattern),"%s/*",path);
    if(length<0 || (size_t)length>=sizeof(pattern))return -10;
    WIN32_FIND_DATAA item;
    HANDLE search=FindFirstFileA(pattern,&item);
    if(search==INVALID_HANDLE_VALUE)return error_windows(GetLastError());
    *count=0;
    int result=FS_OK;
    do {
        if(!strcmp(item.cFileName,".") || !strcmp(item.cFileName,".."))continue;
        size_t name_length=strlen(item.cFileName);
        if(*count==capacity || name_length>=sizeof(out[0].name)) {result=-10;break;}
        uint32_t type=(item.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)?0U:
            (item.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?2U:1U;
        memcpy(out[*count].name,item.cFileName,name_length+1);
        out[(*count)++].type=type;
    } while(FindNextFileA(search,&item));
    DWORD saved=GetLastError();
    if(result==FS_OK && saved!=ERROR_NO_MORE_FILES)result=error_windows(saved);
    if(!FindClose(search) && result==FS_OK)result=error_windows(GetLastError());
    return result;
}

int io_snapshot(int64_t h,unsigned char *p,uint32_t n,fs_version *v)
{(void)h;(void)p;(void)n;(void)v;return FS_UNSUPPORTED;}
int io_replace(int64_t h,const unsigned char *p,uint32_t n)
{(void)h;(void)p;(void)n;return FS_UNSUPPORTED;}
int io_contents(const char *p,const unsigned char *data,uint32_t n,int64_t *h)
{(void)p;(void)data;(void)n;(void)h;return FS_UNSUPPORTED;}

int io_trace_save(const char *path,const unsigned char *data,uint32_t count)
{
    int fd=_open(path,_O_CREAT|_O_EXCL|_O_WRONLY|_O_BINARY,_S_IREAD|_S_IWRITE);
    if(fd<0)return error_errno();
    int amount=_write(fd,data,count);
    int result=amount==(int)count?FS_OK:amount<0?error_errno():FS_IO;
    if(result==FS_OK && _commit(fd))result=error_errno();
    int closed=_close(fd);
    return result?result:closed?error_errno():FS_OK;
}

int io_trace_load(const char *path,unsigned char *data,uint32_t capacity,uint32_t *count)
{
    int fd=_open(path,_O_RDONLY|_O_BINARY);
    if(fd<0)return error_errno();
    intptr_t native=_get_osfhandle(fd);
    fs_info info={0};
    int result=native==-1?-10:stat_handle((HANDLE)native,&info);
    if(!result && (info.type!=1 || info.size>capacity))result=-10;
    if(!result) {
        int amount=_read(fd,data,(unsigned)info.size);
        if(amount<0)result=error_errno();
        else if((uint64_t)amount!=info.size)result=FS_IO;
        else *count=(uint32_t)amount;
    }
    int closed=_close(fd);
    return result?result:closed?error_errno():FS_OK;
}

uint64_t io_milliseconds(void){return GetTickCount64();}
