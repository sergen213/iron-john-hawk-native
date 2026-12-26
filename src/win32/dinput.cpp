// DirectInput 5 as the game uses it: a buffered keyboard with an event and a relative mouse.
// The application feeds all three through the functions in host.h; the original had no other way to receive input.
#include "win32/internal.h"
#include <algorithm>
#include <array>
#include <deque>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace ijh::win32 {
namespace {
constexpr uint32_t DI_OK = 0, DI_BUFFEROVERFLOW = 1, DIERR_UNSUPPORTED = 0x80004001, DIERR_DEVICENOTREG = 0x80040154,
                   DIERR_INVALIDPARAM = 0x80070057, DIERR_NOTACQUIRED = 0x8007000c;
enum class Kind { Keyboard, Mouse };
struct Event { uint32_t offset, data, time, sequence; }; // DIDEVICEOBJECTDATA
struct Device { Kind kind; bool acquired = false; uint32_t buffer = 0, event = 0; std::deque<Event> events; bool overflow = false; };

std::mutex g_mutex;                         // the devices and everything the application feeds
std::vector<Device*> g_devices;
std::array<uint8_t, 256> g_keys{};
std::array<uint8_t, 4> g_buttons{};
bool g_keeps_keys = false;                  // for keep_keys
std::vector<KeyChange> g_kept_keys;
int32_t g_dx = 0, g_dy = 0, g_wheel = 0;
uint32_t g_sequence = 0;
addr g_di_vtable = 0, g_device_vtable = 0;

Device& device(ComObject* o) { return *reinterpret_cast<Device*>(o->host); }
uint32_t add_ref(ComObject* o) { return ++o->refs; }

uint32_t dev_Query(ComObject* self, const uint32_t*, addr* out) { *out = to_guest(self); add_ref(self); return DI_OK; } // the newer interface only adds Poll
uint32_t dev_Release(ComObject* o) {
    if (--o->refs) return o->refs;
    { std::lock_guard l(g_mutex); std::erase(g_devices, &device(o)); }
    delete &device(o);
    guest::free(to_guest(o));
    return 0;
}
uint32_t dev_SetProperty(ComObject* self, uint32_t what, const uint32_t* header) {
    if (what == 1) { std::lock_guard l(g_mutex); device(self).buffer = header[4]; } // DIPROP_BUFFERSIZE; relative axes and the stick's range are fixed
    return DI_OK;
}
uint32_t dev_Acquire(ComObject* self) {
    std::lock_guard l(g_mutex);
    Device& d = device(self);
    if (std::exchange(d.acquired, true)) return 1; // S_FALSE
    d.events.clear(); d.overflow = false;
    if (d.kind == Kind::Mouse) g_dx = g_dy = g_wheel = 0;
    return DI_OK;
}
uint32_t dev_Unacquire(ComObject* self) { std::lock_guard l(g_mutex); return std::exchange(device(self).acquired, false) ? 0 : 1; }
uint32_t dev_GetDeviceState(ComObject* self, uint32_t size, void* out) {
    std::lock_guard l(g_mutex);
    const Device& d = device(self);
    if (!d.acquired) return DIERR_NOTACQUIRED;
    std::memset(out, 0, size);
    switch (d.kind) {
    case Kind::Keyboard: std::memcpy(out, g_keys.data(), std::min<size_t>(size, g_keys.size())); break;
    case Kind::Mouse: {
        struct { int32_t x, y, z; uint8_t b[4]; } s{std::exchange(g_dx, 0), std::exchange(g_dy, 0), std::exchange(g_wheel, 0), {}};
        std::ranges::copy(g_buttons, s.b);
        std::memcpy(out, &s, std::min<size_t>(size, sizeof s));
        break;
    }
    }
    return DI_OK;
}
uint32_t dev_GetDeviceData(ComObject* self, uint32_t item, Event* out, uint32_t* count, uint32_t flags) {
    std::lock_guard l(g_mutex);
    Device& d = device(self);
    if (!d.acquired) return DIERR_NOTACQUIRED;
    if (item < sizeof(Event)) return DIERR_INVALIDPARAM;
    const uint32_t n = std::min<uint32_t>(*count, uint32_t(d.events.size()));
    if (out) for (uint32_t i = 0; i < n; ++i) *reinterpret_cast<Event*>(reinterpret_cast<uint8_t*>(out) + i * item) = d.events[i];
    if (!(flags & 1)) d.events.erase(d.events.begin(), d.events.begin() + n); // DIGDD_PEEK
    *count = n;
    return std::exchange(d.overflow, false) ? DI_BUFFEROVERFLOW : DI_OK;
}
uint32_t dev_SetEventNotification(ComObject* self, uint32_t event) { std::lock_guard l(g_mutex); device(self).event = event; return DI_OK; }
uint32_t dev_ok1(ComObject*, uint32_t) { return DI_OK; }
uint32_t dev_ok2(ComObject*, uint32_t, uint32_t) { return DI_OK; }
uint32_t dev_Poll(ComObject*) { return DI_OK; }

uint32_t di_Query(ComObject* self, const uint32_t*, addr* out) { *out = to_guest(self); add_ref(self); return DI_OK; }
uint32_t di_Release(ComObject* o) { if (--o->refs) return o->refs; guest::free(to_guest(o)); return 0; }
uint32_t di_CreateDevice(ComObject*, const uint32_t* guid, addr* out, uint32_t) {
    Kind kind;
    switch (guid[0]) {
    case 0x6f1d2b60: kind = Kind::Mouse; break;     // GUID_SysMouse
    case 0x6f1d2b61: kind = Kind::Keyboard; break;  // GUID_SysKeyboard
    default: return DIERR_DEVICENOTREG;
    }
    auto* d = new Device;
    d->kind = kind;
    { std::lock_guard l(g_mutex); g_devices.push_back(d); }
    *out = make_com_object(g_device_vtable, d);
    return DI_OK;
}
uint32_t di_EnumDevices(ComObject*, uint32_t, addr, uint32_t, uint32_t) { return DI_OK; } // asks for joysticks only; controllers are mapped to keys (src/input)
uint32_t di_ok(ComObject*, uint32_t, uint32_t) { return DI_OK; }
uint32_t DirectInputCreateA(uint32_t, uint32_t, addr* out, uint32_t) { *out = make_com_object(g_di_vtable, nullptr); return DI_OK; }

void unsupported(Call& c) { log::warn(Cat::Input, "unsupported method {} from {}", c.name, describe(c.r.eip)); c.r.eax = DIERR_UNSUPPORTED; }

void queue(Device& d, uint32_t offset, uint32_t data) { // with the lock held
    if (!d.acquired || !d.buffer) return;
    if (d.events.size() >= d.buffer) { d.overflow = true; return; }
    d.events.push_back({offset, data, now_ms(), ++g_sequence});
    if (d.event) if (auto e = handles().as<EventObject>(d.event)) e->set();
}
} // namespace

Motion waiting_motion() { std::lock_guard l(g_mutex); return {g_dx, g_dy}; }
void feed_key(uint32_t dik, bool down) {
    if (dik >= 256) return;
    std::lock_guard l(g_mutex);
    const uint8_t v = down ? 0x80 : 0;
    if (std::exchange(g_keys[dik], v) == v) return; // DirectInput does not repeat
    for (Device* d : g_devices) if (d->kind == Kind::Keyboard) queue(*d, dik, v);
    if (g_keeps_keys) g_kept_keys.push_back({uint8_t(dik), down});
}
void keep_keys(bool on) { std::lock_guard l(g_mutex); g_keeps_keys = on; g_kept_keys.clear(); }
std::vector<KeyChange> take_keys() { std::lock_guard l(g_mutex); return std::exchange(g_kept_keys, {}); }
std::array<uint8_t, 256> held_keys() { std::lock_guard l(g_mutex); return g_keys; }
void feed_mouse_motion(int dx, int dy) { std::lock_guard l(g_mutex); g_dx += dx; g_dy += dy; }
void feed_mouse_button(int button, bool down) { std::lock_guard l(g_mutex); if (button >= 0 && button < 4) g_buttons[size_t(button)] = down ? 0x80 : 0; }
void release_all_input() {
    for (uint32_t k = 0; k < 256; ++k) feed_key(k, false);
    std::lock_guard l(g_mutex);
    g_buttons = {}; g_dx = g_dy = 0;
}

void register_dinput() {
#define M(fn) stdcall_thunk<fn>(#fn)
    const auto table = [](const char* what, std::span<const uint32_t> argc, std::initializer_list<std::pair<uint32_t, addr>> known) {
        std::vector<addr> v(argc.size());
        for (auto [offset, thunk] : known) v[offset / 4] = thunk;
        for (size_t i = 0; i < v.size(); ++i)
            if (!v[i]) v[i] = make_thunk(::strdup(std::format("{}+{:#x}", what, i * 4).c_str()), &unsupported, argc[i] * 4); // lives as long as the table
        return make_vtable(v);
    };
    constexpr uint32_t di[] = {3, 1, 1, 4, 5, 2, 3, 3}, dev[] = {3, 1, 1, 2, 4, 3, 3, 1, 1, 3, 5, 2, 2, 3, 4, 2, 3, 4, 5, 4, 2, 2, 2, 4, 2, 1};
    g_di_vtable = table("IDirectInput", di, {{0x00, M(di_Query)}, {0x04, M(add_ref)}, {0x08, M(di_Release)}, {0x0c, M(di_CreateDevice)}, {0x10, M(di_EnumDevices)}, {0x1c, M(di_ok)}});
    g_device_vtable = table("IDirectInputDevice", dev, {{0x00, M(dev_Query)}, {0x04, M(add_ref)}, {0x08, M(dev_Release)}, {0x18, M(dev_SetProperty)}, {0x1c, M(dev_Acquire)}, {0x20, M(dev_Unacquire)},
        {0x24, M(dev_GetDeviceState)}, {0x28, M(dev_GetDeviceData)}, {0x2c, M(dev_ok1)}, {0x30, M(dev_SetEventNotification)}, {0x34, M(dev_ok2)}, {0x64, M(dev_Poll)}});
#undef M
    IJH_EXPORT("dinput", DirectInputCreateA);
}
} // namespace ijh::win32
