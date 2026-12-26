#include "core/log.h"
#include "reference/runtime/internal.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace ijh::guest {
void patch(addr where, std::span<const uint8_t> expected, std::span<const uint8_t> bytes) {
    if (!std::equal(expected.begin(), expected.end(), ptr<uint8_t>(where))) {
        log::error(log::Cat::Compat, "patch at {:#x} skipped: the code there is not the verified build", where);
        return;
    }
    std::memcpy(ptr(where), bytes.data(), bytes.size());
}

namespace {
// How an instruction names its target: not at all, or by a distance from its own end.
enum class Relative : uint8_t { No, Short, Near, ShortOnly };    // ShortOnly: loop and jecxz have no longer form
struct Instruction { uint32_t bytes = 0; Relative relative = Relative::No; }; // 0 bytes: not known here
// As much of the instruction set as functions begin with.
Instruction decode(const uint8_t* code) {
    const uint8_t* p = code;
    bool half = false;                                           // 16-bit operands
    for (;; ++p) {
        if (*p == 0x66) half = true;
        else if (*p != 0x26 && *p != 0x2e && *p != 0x36 && *p != 0x3e && *p != 0x64 && *p != 0x65 && *p != 0xf2 && *p != 0xf3) break;
    }
    const uint32_t wide = half ? 2 : 4;
    const auto plain = [&](uint32_t more) { return Instruction{uint32_t(p - code) + 1 + more}; };
    const auto with_operand = [&](uint32_t more) {               // ModRM, SIB and displacement
        const uint8_t modrm = p[1], mode = modrm >> 6, base = modrm & 7;
        uint32_t n = 1;
        if (mode != 3 && base == 4) n += 1 + (mode == 0 && (p[2] & 7) == 5 ? 4 : 0);
        if (mode == 0 && base == 5) n += 4;
        if (mode == 1) n += 1;
        if (mode == 2) n += 4;
        return plain(n + more);
    };
    const uint8_t op = *p;
    if (op == 0x0f) {
        const uint8_t second = *++p;
        if ((second & 0xf0) == 0x80) return half ? Instruction{} : Instruction{uint32_t(p - code) + 5, Relative::Near};
        if ((second & 0xf0) == 0x40 || (second & 0xf0) == 0x90 || second == 0xaf || (second & 0xf6) == 0xb6) return with_operand(0);
        if (second == 0xa4 || second == 0xac || second == 0xba) return with_operand(1);
        return {};
    }
    if (op < 0x40) return (op & 7) < 4 ? with_operand(0) : (op & 7) == 4 ? plain(1) : (op & 7) == 5 ? plain(wide) : plain(0);
    if (op < 0x62) return plain(0);                              // inc, dec, push, pop, pusha, popa
    if (op == 0x68) return plain(wide);
    if (op == 0x69) return with_operand(wide);
    if (op == 0x6a) return plain(1);
    if (op == 0x6b) return with_operand(1);
    if ((op & 0xf0) == 0x70 || op == 0xeb) return {uint32_t(p - code) + 2, Relative::Short};
    if (op == 0x80 || op == 0x82 || op == 0x83 || op == 0xc0 || op == 0xc1 || op == 0xc6) return with_operand(1);
    if (op == 0x81 || op == 0xc7) return with_operand(wide);
    if ((op >= 0x84 && op < 0x90) || (op >= 0xd0 && op < 0xd4) || (op >= 0xd8 && op < 0xe0) || op >= 0xfe) return with_operand(0);
    if ((op >= 0x90 && op < 0x9a) || (op >= 0x9b && op < 0xa0) || (op >= 0xa4 && op < 0xa8) || (op >= 0xaa && op < 0xb0)) return plain(0);
    if (op >= 0xa0 && op < 0xa4) return plain(4);                // mov between eax and a fixed address
    if (op == 0xa8 || (op >= 0xb0 && op < 0xb8)) return plain(1);
    if (op == 0xa9 || (op >= 0xb8 && op < 0xc0)) return plain(wide);
    if (op == 0xc2) return plain(2);
    if (op == 0xc3 || op == 0xc9 || op == 0xcc || op == 0xf4 || op == 0xf5 || (op >= 0xf8 && op < 0xfe)) return plain(0);
    if (op >= 0xe0 && op < 0xe4) return {uint32_t(p - code) + 2, Relative::ShortOnly};
    if (op == 0xe8 || op == 0xe9) return half ? Instruction{} : Instruction{uint32_t(p - code) + 5, Relative::Near};
    if (op == 0xf6) return with_operand((p[1] & 0x38) < 0x10 ? 1 : 0);
    if (op == 0xf7) return with_operand((p[1] & 0x38) < 0x10 ? wide : 0);
    return {};
}

// The first instructions of a function, to be run elsewhere. Without relative ones it is a plain copy.
class Prologue {
public:
    // Nothing when these instructions cannot run elsewhere.
    static std::optional<Prologue> read(addr function, uint32_t bytes) {
        Prologue p(function, bytes);
        for (uint32_t at = 0; at < bytes;) {
            const Instruction i = decode(ptr<uint8_t>(function) + at);
            if (!i.bytes) break;                                 // the caller knows that whole instructions are copied
            if (i.relative != Relative::No) {
                const uint8_t* const end = ptr<uint8_t>(function) + at + i.bytes;
                int32_t distance = int8_t(end[-1]);
                if (i.relative == Relative::Near) std::memcpy(&distance, end - 4, 4);
                const addr target = function + at + i.bytes + uint32_t(distance);
                if (i.relative == Relative::ShortOnly || (target >= function && target < function + bytes)) return std::nullopt;
                const uint8_t op = i.relative == Relative::Near ? end[-5] : end[-2];
                Jump j{at, at + i.bytes, target, {}};
                if (op == 0xe8 || op == 0xe9) j.opcode = {op};
                else if (op == 0xeb) j.opcode = {0xe9};
                else j.opcode = {0x0f, uint8_t(0x80 | (op & 0xf))};
                p.jumps_.push_back(std::move(j));
            }
            at += i.bytes;
        }
        return p;
    }
    uint32_t moved_bytes() const {
        uint32_t n = bytes_;
        for (const Jump& j : jumps_) n = n - (j.end - j.begin) + uint32_t(j.opcode.size()) + 4;
        return n;
    }
    void write(addr to) const {
        uint32_t done = 0;
        const auto copy_until = [&](uint32_t end) { std::memcpy(ptr(to), ptr<uint8_t>(function_) + done, end - done); to += end - done; };
        for (const Jump& j : jumps_) {
            copy_until(j.begin);
            std::ranges::copy(j.opcode, ptr<uint8_t>(to));
            to += addr(j.opcode.size()) + 4;
            const uint32_t distance = j.target - to;
            std::memcpy(ptr(to - 4), &distance, 4);
            done = j.end;
        }
        copy_until(bytes_);
    }
private:
    struct Jump { uint32_t begin, end; addr target; std::vector<uint8_t> opcode; }; // begin, end: within the function
    Prologue(addr function, uint32_t bytes) : function_(function), bytes_(bytes) {}
    addr function_;
    uint32_t bytes_;
    std::vector<Jump> jumps_;
};
} // namespace

addr hook(addr function, const char* name, Handler handler, uint32_t arg_bytes, uint32_t prologue_bytes) {
    // Entry points that are already hooked: the new handler runs first and its original is the previous handler.
    static std::mutex mutex;
    static std::map<addr, addr> hooked;
    std::lock_guard lock(mutex);
    const addr thunk = make_thunk(name, handler, arg_bytes);
    if (const auto it = hooked.find(function); it != hooked.end() && thunk) {
        const addr previous = std::exchange(it->second, thunk);
        const uint32_t rel = thunk - (function + 5);
        std::memcpy(ptr<uint8_t>(function) + 1, &rel, 4);
        return previous;
    }
    const auto prologue = Prologue::read(function, prologue_bytes);
    if (!prologue) {
        log::error(log::Cat::Compat, "{:#x} ({}) cannot be hooked: its first {} bytes jump into themselves or in a way that has no long form", function, name, prologue_bytes);
        return 0;
    }
    const uint32_t moved = prologue->moved_bytes();
    const addr original = alloc_code(moved + 5);
    if (!original || !thunk || prologue_bytes < 5) return 0;
    hooked[function] = thunk;
    prologue->write(original);
    const auto jump = [](addr at, addr to) {
        uint8_t* p = ptr<uint8_t>(at);
        const uint32_t rel = to - (at + 5);
        p[0] = 0xe9;
        std::memcpy(p + 1, &rel, 4);
    };
    jump(original + moved, function + prologue_bytes);
    jump(function, thunk);
    std::memset(ptr<uint8_t>(function) + 5, 0x90, prologue_bytes - 5);
    return original;
}

addr make_vtable(std::span<const addr> methods) {
    const addr v = alloc(methods.size() * 4);
    std::copy(methods.begin(), methods.end(), ptr<addr>(v));
    return v;
}
addr make_com_object(addr vtable, void* host) {
    const addr o = alloc(sizeof(ComObject));
    ref<ComObject>(o) = {vtable, 1, uint64_t(reinterpret_cast<uintptr_t>(host))};
    return o;
}
} // namespace ijh::guest
