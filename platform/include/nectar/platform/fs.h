#pragma once
// File access under the content root:
//   3DS:      sdmc:/3ds/<app>/ (platform::Options::app: nectar, nectar2)
//   headless: Options::root, else $NECTAR_SDROOT, else ./sdroot/
// Paths are relative to the root, with forward slashes; a leading "../"
// goes up a folder (another app's files beside Nectar's). Callers own every
// buffer; nothing here allocates.

#include <cstdint>

namespace nectar::fs {

const char* root();

bool file_size(const char* path, std::uint32_t* size);

// A file opened once (one directory lookup on the SD card: each lookup is
// slow there): its size, then its bytes, then close it.
struct File {
    void* handle = nullptr;
    std::uint32_t size = 0;
};
bool open_file(const char* path, File* file);
bool read_open_file(File* file, void* buffer); // all `file->size` bytes
// `size` bytes from `offset` (sound packs: a voice line, a music block).
bool read_at(File* file, std::uint32_t offset, void* buffer, std::uint32_t size);
void close_file(File* file);
// Reads the whole file. False if it is missing, unreadable or larger than
// `capacity`.
bool read_file(const char* path, void* buffer, std::uint32_t capacity, std::uint32_t* size_read);

// Replaces the file with `data` (written to a temporary file, then renamed,
// so a power cut can't leave half a file). For small files like settings.
bool write_file(const char* path, const void* data, std::uint32_t size);

// Finishes a write_file a power cut stopped between its last two steps (the
// old file deleted, the new one complete under its temporary name): puts the
// new one in place. Call before reading a file that must not go missing (a
// save, the settings). True if it did.
bool finish_write(const char* path);

// Deletes the file. True if it is gone afterwards (also if it never existed).
bool remove_file(const char* path);

} // namespace nectar::fs
