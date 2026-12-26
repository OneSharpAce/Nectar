// fs.h on top of stdio (the 3DS's newlib has sdmc: mounted for .3dsx apps).

#include "nectar/platform/fs.h"

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

namespace nectar::fs {
namespace {

bool full_path(const char* path, char* out, std::size_t capacity) {
    // Each leading "../" takes the root's last folder off (resolved here:
    // the SD card's driver needn't know ".."), e.g. another app's folder
    // beside Nectar's.
    const char* r = root();
    std::size_t keep = std::strlen(r);
    while (std::strncmp(path, "../", 3) == 0) {
        if (keep < 2) return false; // (nothing above "/" or "")
        std::size_t k = keep - 1;   // (the root ends with '/')
        while (k > 0 && r[k - 1] != '/') --k;
        keep = k; // (0: a relative root's parent, the working folder)
        path += 3;
    }
    int n = std::snprintf(out, capacity, "%.*s%s", static_cast<int>(keep), r, path);
    return n > 0 && static_cast<std::size_t>(n) < capacity;
}

} // namespace

bool file_size(const char* path, std::uint32_t* size) {
    char full[512];
    if (!full_path(path, full, sizeof full)) return false;
    std::FILE* f = std::fopen(full, "rb");
    if (!f) return false;
    bool ok = std::fseek(f, 0, SEEK_END) == 0;
    long end = ok ? std::ftell(f) : -1;
    std::fclose(f);
    if (end < 0) return false;
    *size = static_cast<std::uint32_t>(end);
    return true;
}

bool open_file(const char* path, File* file) {
    char full[512];
    if (!full_path(path, full, sizeof full)) return false;
    std::FILE* f = std::fopen(full, "rb");
    if (!f) return false;
    long end = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1;
    if (end < 0 || std::fseek(f, 0, SEEK_SET) != 0) {
        std::fclose(f);
        return false;
    }
    file->handle = f;
    file->size = static_cast<std::uint32_t>(end);
    return true;
}

bool read_open_file(File* file, void* buffer) {
    std::FILE* f = static_cast<std::FILE*>(file->handle);
    return f && std::fread(buffer, 1, file->size, f) == file->size;
}

bool read_at(File* file, std::uint32_t offset, void* buffer, std::uint32_t size) {
    std::FILE* f = static_cast<std::FILE*>(file->handle);
    if (!f || offset > file->size || size > file->size - offset) return false;
    return std::fseek(f, static_cast<long>(offset), SEEK_SET) == 0 && std::fread(buffer, 1, size, f) == size;
}

void close_file(File* file) {
    if (file->handle) std::fclose(static_cast<std::FILE*>(file->handle));
    file->handle = nullptr;
}

bool read_file(const char* path, void* buffer, std::uint32_t capacity, std::uint32_t* size_read) {
    // One open, one lookup.
    File file;
    if (!open_file(path, &file)) return false;
    const bool ok = file.size <= capacity && read_open_file(&file, buffer);
    close_file(&file);
    if (!ok) return false;
    *size_read = file.size;
    return true;
}

namespace {
// The folders above a path, made where missing (a fresh SD card has no
// saves/ until something is saved).
void make_parents(const char* full) {
    char dir[512];
    std::snprintf(dir, sizeof dir, "%s", full);
    for (char* p = dir + 1; *p; ++p) {
        if (*p != '/') continue;
        if (p[-1] == ':') continue; // ("sdmc:/", a drive)
        *p = 0;
#ifdef _WIN32
        _mkdir(dir);
#else
        mkdir(dir, 0777);
#endif
        *p = '/';
    }
}
} // namespace

bool write_file(const char* path, const void* data, std::uint32_t size) {
    char full[512], temp[520];
    if (!full_path(path, full, sizeof full)) return false;
    std::snprintf(temp, sizeof temp, "%s.tmp", full);
    std::FILE* f = std::fopen(temp, "wb");
    if (!f) {
        make_parents(full);
        f = std::fopen(temp, "wb");
    }
    if (!f) return false;
    bool ok = std::fwrite(data, 1, size, f) == size;
    ok = std::fclose(f) == 0 && ok;
    if (!ok) {
        std::remove(temp);
        return false;
    }
    // rename doesn't replace on every platform (the SD card's, Windows'). A
    // power cut between the two leaves only the temporary file, complete:
    // finish_write puts it in place.
    std::remove(full);
    return std::rename(temp, full) == 0;
}

bool finish_write(const char* path) {
    char full[512], temp[520];
    if (!full_path(path, full, sizeof full)) return false;
    std::snprintf(temp, sizeof temp, "%s.tmp", full);
    struct stat st;
    if (stat(full, &st) == 0 || stat(temp, &st) != 0) return false; // (the file's there, or no write was stopped)
    // Only a temporary file: write_file had finished writing it (it deletes
    // the old file only after the new one is closed).
    return std::rename(temp, full) == 0;
}

bool remove_file(const char* path) {
    char full[512];
    if (!full_path(path, full, sizeof full)) return false;
    std::remove(full);
    std::uint32_t size = 0;
    return !file_size(path, &size);
}

} // namespace nectar::fs
