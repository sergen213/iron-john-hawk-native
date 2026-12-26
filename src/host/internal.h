#pragma once
#include "core/log.h"
#include "host/host.h"

namespace ijh::host {
void open_picture();                      // forgets what an earlier game has left
int64_t monotonic_ns();
} // namespace ijh::host
