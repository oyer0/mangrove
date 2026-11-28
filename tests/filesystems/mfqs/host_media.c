/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host-only bounded regular-file transport used by the filesystem fixtures. */
#include "host_media.h"

#define IMAGE_LIMIT (64U * 1024U * 1024U)

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static HANDLE media_handle(const mfqs_media_file_t *file)
{
    return (HANDLE)file->handle;
}

static bool image_path(const char *path)
{
    /* Reject DOS device and UNC namespaces; tests only pass ordinary paths to
     * disposable regular files under the artifact workspace. */
    return path && !(path[0] == '\\' && path[1] == '\\') &&
           !(path[0] == '/' && path[1] == '/');
}

bool mfqs_media_file_open(mfqs_media_file_t *file, const char *path,
                          uint64_t *size)
{
    if (!file || !size || !image_path(path)) return false;
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                                    NULL, 0);
    if (!count || count > 32768) return false;
    wchar_t *wide_path = malloc((size_t)count * sizeof(*wide_path));
    if (!wide_path) return false;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                             wide_path, count)) {
        free(wide_path);
        return false;
    }

    HANDLE handle = CreateFileW(wide_path, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ, NULL, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    free(wide_path);
    if (handle == INVALID_HANDLE_VALUE || GetFileType(handle) != FILE_TYPE_DISK) {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        return false;
    }
    BY_HANDLE_FILE_INFORMATION information;
    if (!GetFileInformationByHandle(handle, &information) ||
        (information.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT |
                                         FILE_ATTRIBUTE_DIRECTORY))) {
        CloseHandle(handle);
        return false;
    }
    uint64_t length = ((uint64_t)information.nFileSizeHigh << 32) |
                      information.nFileSizeLow;
    if (!length || length > IMAGE_LIMIT || length % 4096) {
        CloseHandle(handle);
        return false;
    }
    file->handle = (intptr_t)handle;
    *size = length;
    return true;
}

void mfqs_media_file_close(mfqs_media_file_t *file)
{
    if (file && file->handle != -1) {
        CloseHandle(media_handle(file));
        file->handle = -1;
    }
}

bool mfqs_media_file_flush(mfqs_media_file_t *file)
{
    return file && file->handle != -1 && FlushFileBuffers(media_handle(file));
}

static bool transfer(mfqs_media_file_t *file, void *buffer, size_t size,
                     uint64_t offset, bool write)
{
    if (!file || file->handle == -1 || size > UINT32_MAX ||
        offset > INT64_MAX) return false;
    LARGE_INTEGER position;
    position.QuadPart = (LONGLONG)offset;
    if (!SetFilePointerEx(media_handle(file), position, NULL, FILE_BEGIN))
        return false;
    DWORD transferred = 0;
    BOOL ok = write ? WriteFile(media_handle(file), buffer, (DWORD)size,
                                &transferred, NULL) :
                      ReadFile(media_handle(file), buffer, (DWORD)size,
                               &transferred, NULL);
    return ok && transferred == size;
}

bool mfqs_media_file_read(mfqs_media_file_t *file, void *buffer, size_t size,
                          uint64_t offset)
{ return transfer(file, buffer, size, offset, false); }

bool mfqs_media_file_write(mfqs_media_file_t *file, const void *buffer,
                           size_t size, uint64_t offset)
{ return transfer(file, (void *)buffer, size, offset, true); }

#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

bool mfqs_media_file_open(mfqs_media_file_t *file, const char *path,
                          uint64_t *size)
{
    if (!file || !path || !size) return false;
    int descriptor = open(path, O_RDWR | O_NOFOLLOW);
    if (descriptor < 0) return false;
    struct stat status;
    if (fstat(descriptor, &status) || !S_ISREG(status.st_mode) ||
        status.st_size <= 0 || (uint64_t)status.st_size > IMAGE_LIMIT ||
        status.st_size % 4096) {
        close(descriptor);
        return false;
    }
    file->handle = descriptor;
    *size = (uint64_t)status.st_size;
    return true;
}

void mfqs_media_file_close(mfqs_media_file_t *file)
{
    if (file && file->handle != -1) {
        close((int)file->handle);
        file->handle = -1;
    }
}

bool mfqs_media_file_flush(mfqs_media_file_t *file)
{ return file && file->handle != -1 && fsync((int)file->handle) == 0; }

bool mfqs_media_file_read(mfqs_media_file_t *file, void *buffer, size_t size,
                          uint64_t offset)
{ return file && file->handle != -1 && pread((int)file->handle, buffer, size,
                                            (off_t)offset) == (ssize_t)size; }

bool mfqs_media_file_write(mfqs_media_file_t *file, const void *buffer,
                           size_t size, uint64_t offset)
{ return file && file->handle != -1 && pwrite((int)file->handle, buffer, size,
                                              (off_t)offset) == (ssize_t)size; }
#endif
