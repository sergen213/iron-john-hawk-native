#pragma once
// Runs test code where the program's imports run: on a guest thread, called through a thunk.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <gtest/gtest.h>
#include <initializer_list>
#include <string_view>
#include <vector>
#include "runtime/guest.h"
#include "reference/runtime/internal.h"
#include "reference/runtime/sync.h"

namespace ijh::test {
using namespace ijh::guest;
namespace guest = ijh::guest;
constexpr uint32_t kPatience = 120'000; // ms; only a hang takes that long, however busy the machine is

inline void prepare_guest() { ASSERT_TRUE(init_memory()); init_thunks(); install_signal_handlers(); }

inline uint32_t exit_code_of(uint32_t thread) {
    const uint32_t hs[] = {thread};
    EXPECT_EQ(wait_objects(hs, false, kPatience), 0u) << "the guest thread does not end";
    const uint32_t code = handles().as<ThreadObject>(thread)->exit_code();
    handles().close(thread);
    return code;
}
// The handle of a guest thread that runs `body`. It must stay alive until the thread has ended.
inline uint32_t start_on_guest(const std::function<void()>& body) {
    prepare_guest();
    static const addr entry = make_thunk("test body", [](Call& c) {
        const addr slot = c.args[0];
        const auto* f = reinterpret_cast<const std::function<void()>*>(ref<uint64_t>(slot));
        guest::free(slot);
        (*f)();
        c.r.eax = 0;
    }, 4);
    const addr slot = alloc(8);
    ref<uint64_t>(slot) = uint64_t(reinterpret_cast<uintptr_t>(&body));
    return create_thread(entry, slot, 0x100000, false, nullptr);
}
inline void on_guest(const std::function<void()>& body) { EXPECT_EQ(exit_code_of(start_on_guest(body)), 0u); }

inline addr code(std::initializer_list<uint8_t> bytes) { // machine code written by hand for a test
    prepare_guest();
    const addr a = alloc_code(bytes.size());
    std::copy(bytes.begin(), bytes.end(), ptr<uint8_t>(a));
    return a;
}
// One of our exports, called the way the program does it. Only on a guest thread.
inline uint32_t import(std::string_view dll, std::string_view name, std::initializer_list<uint32_t> args = {}) {
    const addr f = find_export(dll, name);
    EXPECT_NE(f, 0u) << dll << "!" << name;
    return f ? call(f, args) : 0;
}
inline uint32_t method(addr object, uint32_t offset, std::initializer_list<uint32_t> args = {}) { // of a COM object
    std::vector<uint32_t> all{object};
    all.insert(all.end(), args);
    const addr f = ref<addr>(ref<addr>(object) + offset);
    switch (all.size()) { // call() takes a braced list
    case 1: return call(f, {all[0]});
    case 2: return call(f, {all[0], all[1]});
    case 3: return call(f, {all[0], all[1], all[2]});
    case 4: return call(f, {all[0], all[1], all[2], all[3]});
    case 5: return call(f, {all[0], all[1], all[2], all[3], all[4]});
    case 6: return call(f, {all[0], all[1], all[2], all[3], all[4], all[5]});
    }
    ADD_FAILURE() << all.size() << " arguments";
    return ~0u;
}

// Guest memory that lives as long as the scope.
class Block {
public:
    explicit Block(size_t bytes) : at_(alloc(bytes)) {}
    explicit Block(std::string_view text) : at_(guest::strdup(text)) {}
    Block(const Block&) = delete;
    ~Block() { guest::free(at_); }
    operator addr() const { return at_; }
    template <class T = uint32_t> T& as(size_t index = 0) const { return ptr<T>(at_)[index]; }
private:
    addr at_;
};
} // namespace ijh::test
