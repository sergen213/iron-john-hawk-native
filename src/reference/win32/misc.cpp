// ole32: the game creates DirectDraw through COM.
#include "reference/win32/internal.h"

namespace ijh::win32 {
namespace {
uint32_t CoInitialize(uint32_t) { return 0; }
void CoUninitialize() {}
uint32_t CoCreateInstance(const uint32_t* clsid, uint32_t, uint32_t, const uint32_t*, uint32_t* out) {
    if (clsid[0] == 0xd7b70ee0) { *out = create_direct_draw(); return 0; }
    *out = 0;
    log::warn(Cat::Compat, "CoCreateInstance of unknown class {:08x}", clsid[0]);
    return 0x80040154; // REGDB_E_CLASSNOTREG
}
} // namespace

void register_misc() { IJH_EXPORT("ole32", CoInitialize); IJH_EXPORT("ole32", CoUninitialize); IJH_EXPORT("ole32", CoCreateInstance); }
} // namespace ijh::win32
