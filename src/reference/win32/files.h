#pragma once
#include <cstdint>

namespace ijh::win32 {
// The file functions behind CreateFileA, for Miles.
uint32_t file_open(const char* guest_name, uint32_t access, uint32_t disposition); // kInvalidHandle on failure
int64_t file_read(uint32_t handle, void* to, uint32_t bytes);                      // negative: an error
} // namespace ijh::win32
