#pragma once
// PPMd variant H as RAR 3 and 4 use it. Ported from rardecode; its licence is at the head of rar.cpp.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace ijh::installer::detail {
// Bits and bytes of one packed file, most significant bit first.
class PackedInput {
public:
    virtual ~PackedInput() = default;
    uint32_t bits(int n) { // up to 32
        if (have_ < n) refill();
        have_ -= n;
        return uint32_t(value_ >> have_ & ((uint64_t(1) << n) - 1));
    }
    uint32_t peek(int n) { if (have_ < n) refill(); return uint32_t(value_ >> (have_ - n) & ((uint64_t(1) << n) - 1)); }
    void skip(int n) { have_ -= n; }
    uint8_t byte() { return uint8_t(bits(8)); }
    void align() { have_ -= have_ % 8; }
protected:
    virtual uint32_t next32() = 0; // big-endian; zeros for a moment behind the end, then a Failure
    void clear() { have_ = 0; }
private:
    void refill() { value_ = value_ << 32 | next32(); have_ += 32; }
    uint64_t value_ = 0;
    int have_ = 0;
};

class PpmModel {
public:
    // The start of a PPM block. Without reset the model of the block before goes on.
    void start(PackedInput&, bool reset, int max_order, int megabytes);
    uint8_t decode(PackedInput&); // throws Failure on damaged data
private:
    // A successor is a context (positive: index of its first cell), a byte of the text heap (negative) or nothing.
    struct State { uint8_t symbol, freq; int32_t next; };
    struct States { State* at; int count; };
    struct See { uint16_t sum; uint8_t shift, count; };
    struct Free { void operator()(State* p) const { std::free(p); } };
    static constexpr int kIndexes = 39; // index 0 stands for no units at all
    using Ctx = int32_t; // 0 = none

    [[noreturn]] static void corrupt();
    static uint16_t word(const State& s) { return uint16_t(s.symbol | s.freq << 8); }
    static void set_word(State& s, uint32_t v) { s.symbol = uint8_t(v); s.freq = uint8_t(v >> 8); }

    // memory
    void allocate(int megabytes);
    void restart_memory();
    State& cell(int64_t i) const { if (i < 0 || i >= cells_) corrupt(); return memory_[size_t(i)]; }
    int32_t push_byte(uint8_t);
    uint8_t text_byte(int32_t next) const;
    int32_t take_free(int index);
    void give_free(int32_t at, int index);
    void free_units(int32_t at, int units);
    void glue_free_blocks();
    int32_t alloc_rare(int index);
    int32_t alloc_units(int index);
    Ctx new_context(State only, Ctx suffix);
    int count(Ctx c) const { return cell(c).symbol + 1; }
    Ctx suffix(Ctx c) const { return std::max(cell(c).next, 0); }
    uint16_t total(Ctx c) const { return word(cell(c + 1)); }
    void set_total(Ctx c, uint32_t v) { set_word(cell(c + 1), v); }
    States states(Ctx c) const;
    States shrink(Ctx c, States, int size);
    States expand(Ctx c);
    State* find(Ctx c, uint8_t symbol) const;

    // range decoder
    uint32_t current_count(uint32_t scale);
    void narrow(PackedInput&, uint32_t low, uint32_t high);

    // model
    void restart();
    State* rescale(Ctx, State*);
    State* decode_binary(PackedInput&, Ctx);
    State* decode_first(PackedInput&, Ctx);
    State* decode_masked(PackedInput&, Ctx, int masked);
    See* see_for(Ctx, int masked);
    Ctx create_successors(Ctx, State* s, State* ss);
    Ctx update(Ctx min, Ctx max, State*);

    std::unique_ptr<State[], Free> memory_;
    int64_t cells_ = 0;
    int glue_count_ = 0;
    int32_t text_max_ = 0, text_lo_ = 0, text_hi_ = 0, units_lo_ = 0, units_hi_ = 0; // text heap in bytes, unit heap in cells
    std::array<int32_t, kIndexes> free_{};
    uint32_t code_ = 0, low_ = 0, range_ = 0;
    int max_order_ = 2, order_fall_ = 0, initial_run_ = 0, run_ = 0;
    uint8_t success_ = 0, escape_count_ = 0, previous_ = 0, initial_escape_ = 0;
    Ctx context_ = 0;
    std::array<uint8_t, 256> masked_{};
    uint16_t binary_[128][64]{};
    See see_[25][16]{};
};
} // namespace ijh::installer::detail
