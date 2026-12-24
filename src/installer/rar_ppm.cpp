// Ported from rardecode; its licence is at the head of rar.cpp.
#include <algorithm>
#include <cstring>
#include <new>
#include "installer/internal.h"
#include "installer/rar_ppm.h"

namespace ijh::installer::detail {
namespace {
constexpr uint32_t kBottom = 1u << 15, kTop = 1u << 24;
constexpr int kMaxFreq = 124, kPeriodBits = 7, kIntBits = 7, kBinScale = 1 << (kIntBits + kPeriodBits);
constexpr int kUnit = 12;      // bytes of a unit: one context or two states
constexpr int kStateBytes = 6; // what a state takes in the text heap
constexpr int32_t kFreeMark = -1;
constexpr uint8_t kExpEscape[16] = {25, 14, 9, 7, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2};
constexpr uint16_t kInitBinEsc[8] = {0x3CDD, 0x1F3F, 0x59BF, 0x48F3, 0x64A1, 0x5ABC, 0x6632, 0x6051};

struct Tables {
    uint8_t ns_index[256]{}, bs_index[256]{}, index_of_units[129]{};
    int32_t units_of_index[39]{};
    constexpr Tables() {
        for (int i = 0; i < 256; ++i) bs_index[i] = i == 0 ? 0 : i == 1 ? 2 : i < 11 ? 4 : 6;
        int n = 0, left = 0;
        for (int i = 0; i < 256; ++i) {
            ns_index[i] = uint8_t(n);
            if (left <= 3) left = ++n;
            else --left;
        }
        constexpr int kCounts[] = {1, 4, 4, 4, 26}; // blocks growing by 0, 1, 2, 3 and 4 units
        static_assert(kCounts[4] == (128 + 3 - 1 * 4 - 2 * 4 - 3 * 4) / 4);
        int index = 0, u = 0, units = 0;
        for (int step = 0; step < 5; ++step)
            for (int j = 0; j < kCounts[step]; ++j, ++index) {
                units += step;
                units_of_index[index] = units;
                while (u <= units && u <= 128) index_of_units[u++] = uint8_t(index);
            }
    }
};
constexpr Tables kTables;
} // namespace

void PpmModel::corrupt() { throw Failure(Error::InvalidData, "The archive is damaged: its packed data makes no sense."); }

// ---- memory ----------------------------------------------------------------------------------------------------
void PpmModel::allocate(int megabytes) {
    const int32_t bytes = megabytes << 20, unit_heap = bytes / 8 / kUnit * 7;
    text_max_ = bytes - unit_heap * kUnit;
    const int64_t cells = int64_t(1 + text_max_ / kUnit + 1 + unit_heap) * 2; // the first unit is reserved, so that 0 can mean none
    if (cells == cells_) return;
    memory_.reset(static_cast<State*>(std::calloc(size_t(cells), sizeof(State))));
    if (!memory_) { cells_ = 0; throw std::bad_alloc(); }
    cells_ = cells;
}

void PpmModel::restart_memory() {
    text_lo_ = kUnit + (kUnit - text_max_ % kUnit); // no gap between the end of the text heap and the unit heap
    text_hi_ = kUnit + (text_max_ / kUnit + 1) * kUnit;
    units_lo_ = text_hi_ / kUnit * 2;
    units_hi_ = int32_t(cells_);
    glue_count_ = 0;
    free_.fill(0);
}

int32_t PpmModel::push_byte(uint8_t c) {
    State& s = cell(text_lo_ / kStateBytes);
    const int at = text_lo_ % kStateBytes;
    if (at == 0) s.symbol = c;
    else if (at == 1) s.freq = c;
    else {
        const int shift = (at - 2) * 8;
        s.next = int32_t((uint32_t(s.next) & ~(0xFFu << shift)) | uint32_t(c) << shift);
    }
    return ++text_lo_ >= text_hi_ ? 0 : -text_lo_;
}

uint8_t PpmModel::text_byte(int32_t next) const {
    const int64_t i = -int64_t(next);
    const State& s = cell(i / kStateBytes);
    const int at = int(i % kStateBytes);
    return at == 0 ? s.symbol : at == 1 ? s.freq : uint8_t(uint32_t(s.next) >> ((at - 2) * 8));
}

int32_t PpmModel::take_free(int index) {
    const int32_t at = free_[size_t(index)];
    if (at != 0) {
        free_[size_t(index)] = cell(at).next;
        cell(at) = {};
    }
    return at;
}

void PpmModel::give_free(int32_t at, int index) {
    cell(at).next = free_[size_t(index)];
    free_[size_t(index)] = at;
}

void PpmModel::free_units(int32_t at, int units) {
    int i = kTables.index_of_units[units];
    if (units != kTables.units_of_index[i]) {
        --i;
        give_free(at, i);
        units -= kTables.units_of_index[i];
        at += kTables.units_of_index[i] * 2;
        i = kTables.index_of_units[units];
    }
    give_free(at, i);
}

void PpmModel::glue_free_blocks() {
    int32_t first = 0;
    for (int i = 0; i < kIndexes; ++i) {
        for (int32_t n = free_[size_t(i)]; n != 0;) {
            cell(n + 1).next = first;
            first = n;
            State& s = cell(n);
            n = s.next;
            s.next = kFreeMark;
            set_word(s, uint32_t(kTables.units_of_index[i]));
        }
        free_[size_t(i)] = 0;
    }
    if (units_lo_ < units_hi_) cell(units_lo_).next = 0; // a mark left from before the restart would mislead
    for (int32_t i = first; i != 0; i = cell(i + 1).next) {
        if (cell(i).next != kFreeMark) continue;
        uint32_t units = word(cell(i));
        for (int64_t after = i + int64_t(units) * 2; after < cells_ && cell(after).next == kFreeMark; after = i + int64_t(units) * 2) {
            units += word(cell(after));
            if (units > 0xFFFF) break;
            cell(after).next = 0;
            set_word(cell(i), units);
        }
    }
    for (int32_t n = first; n != 0;) {
        const int32_t following = cell(n + 1).next; // freeing a unit does not touch it, but a split block may
        if (cell(n).next == kFreeMark) {
            cell(n).next = 0;
            int units = word(cell(n));
            int32_t at = n;
            for (; units > 128; units -= 128, at += 256) give_free(at, kIndexes - 1);
            free_units(at, units);
        }
        n = following;
    }
}

int32_t PpmModel::alloc_rare(int index) {
    if (glue_count_ == 0) {
        glue_count_ = 255;
        glue_free_blocks();
        if (const int32_t n = take_free(index)) return n;
    }
    const int32_t wanted = kTables.units_of_index[index];
    for (int i = index + 1; i < kIndexes; ++i)
        if (const int32_t n = take_free(i)) {
            free_units(n + wanted * 2, kTables.units_of_index[i] - wanted);
            return n;
        }
    --glue_count_;
    const int32_t n = text_hi_ - wanted * kUnit;
    if (n <= text_lo_) return 0;
    text_hi_ = n;
    return text_hi_ / kUnit * 2;
}

int32_t PpmModel::alloc_units(int index) {
    if (const int32_t n = take_free(index)) return n;
    const int32_t cells = kTables.units_of_index[index] * 2;
    if (units_lo_ + cells <= units_hi_) { units_lo_ += cells; return units_lo_ - cells; }
    return alloc_rare(index);
}

PpmModel::Ctx PpmModel::new_context(State only, Ctx suffix) {
    int32_t n;
    if (units_lo_ < units_hi_) n = units_hi_ -= 2;
    else if (!(n = take_free(1)) && !(n = alloc_rare(1))) return 0;
    cell(n) = {0, 0, suffix};
    cell(n + 1) = only;
    return n;
}

PpmModel::States PpmModel::states(Ctx c) const {
    const int n = count(c);
    if (n == 1) return {&cell(c + 1), 1};
    const int32_t at = cell(c + 1).next;
    cell(int64_t(at) + n - 1);
    return {&cell(at), n};
}

PpmModel::States PpmModel::shrink(Ctx c, States s, int size) {
    const int i1 = kTables.index_of_units[(s.count + 1) / 2], i2 = kTables.index_of_units[(size + 1) / 2];
    const int32_t old = cell(c + 1).next;
    if (size == 1) {
        cell(c + 1) = s.at[0];
        s.at = &cell(c + 1);
        give_free(old, i1);
    } else if (i1 != i2) {
        if (const int32_t n = take_free(i2)) {
            std::copy_n(s.at, size, &cell(n));
            s.at = &cell(n);
            give_free(old, i1);
            cell(c + 1).next = n;
        } else free_units(old + kTables.units_of_index[i2] * 2, kTables.units_of_index[i1] - kTables.units_of_index[i2]);
    }
    cell(c).symbol = uint8_t(size - 1);
    return {s.at, size};
}

// One more state, with undefined content; at == nullptr when the memory is full.
PpmModel::States PpmModel::expand(Ctx c) {
    States s = states(c);
    if (s.count == 256) corrupt();
    if (s.count == 1) {
        const State only = s.at[0];
        const int32_t n = alloc_units(1);
        if (n == 0) return {nullptr, 0};
        cell(c + 1).next = n;
        s.at = &cell(n);
        s.at[0] = only;
    } else if (s.count % 2 == 0) {
        const int i1 = kTables.index_of_units[s.count / 2], i2 = kTables.index_of_units[s.count / 2 + 1];
        if (i1 != i2) {
            const int32_t n = alloc_units(i2);
            if (n == 0) return {nullptr, 0};
            std::copy_n(s.at, s.count, &cell(n));
            give_free(cell(c + 1).next, i1);
            cell(c + 1).next = n;
            s.at = &cell(n);
        }
    }
    cell(c).symbol = uint8_t(s.count);
    return {s.at, s.count + 1};
}

PpmModel::State* PpmModel::find(Ctx c, uint8_t symbol) const {
    const States s = states(c);
    for (int i = 0; i < s.count; ++i) if (s.at[i].symbol == symbol) return &s.at[i];
    corrupt();
}

// ---- range decoder -----------------------------------------------------------------------------------------------
uint32_t PpmModel::current_count(uint32_t scale) {
    if (scale == 0 || (range_ /= scale) == 0) corrupt();
    return (code_ - low_) / range_;
}

void PpmModel::narrow(PackedInput& in, uint32_t low, uint32_t high) {
    low_ += range_ * low;
    range_ *= high - low;
    for (;;) {
        if ((low_ ^ (low_ + range_)) >= kTop) {
            if (range_ >= kBottom) return;
            range_ = -low_ & (kBottom - 1);
        }
        code_ = code_ << 8 | in.byte();
        range_ <<= 8;
        low_ <<= 8;
    }
}

// ---- model -------------------------------------------------------------------------------------------------------
void PpmModel::start(PackedInput& in, bool reset, int max_order, int megabytes) {
    low_ = 0;
    range_ = ~0u;
    for (int i = 0; i < 4; ++i) code_ = code_ << 8 | in.byte();
    if (!reset) return;
    if (max_order == 1) corrupt();
    allocate(megabytes);
    max_order_ = max_order;
    previous_ = 0;
    context_ = 0;
}

void PpmModel::restart() {
    if (cells_ == 0) allocate(1);
    masked_.fill(0);
    escape_count_ = 1;
    initial_run_ = -std::min(max_order_, 12) - 1;
    order_fall_ = max_order_;
    run_ = initial_run_;
    success_ = 0;
    previous_ = 0; // the model forgets the last symbol too; rardecode does not, WinRAR does
    restart_memory();
    context_ = new_context({}, 0);
    cell(context_).symbol = 255;
    const int32_t at = alloc_units(kTables.index_of_units[128]);
    cell(context_ + 1).next = at;
    set_total(context_, 257);
    for (int i = 0; i < 256; ++i) cell(at + i) = {uint8_t(i), 1, 0};
    for (int i = 0; i < 128; ++i)
        for (int k = 0; k < 64; ++k) binary_[i][k] = uint16_t(kBinScale - kInitBinEsc[k % 8] / (i + 2));
    for (int i = 0; i < 25; ++i)
        for (See& s : see_[i]) s = {uint16_t((5 * i + 10) << (kPeriodBits - 4)), kPeriodBits - 4, 4};
}

PpmModel::State* PpmModel::rescale(Ctx c, State* s) {
    if (s->freq <= kMaxFreq) return s;
    s->freq = uint8_t(s->freq + 4);
    States all = states(c);
    uint16_t sum = 0, escape = uint16_t(total(c) + 4);
    for (int i = 0; i < all.count; ++i) {
        State t = all.at[i];
        escape = uint16_t(escape - t.freq);
        t.freq = uint8_t((t.freq + (order_fall_ != 0)) >> 1);
        sum = uint16_t(sum + t.freq);
        int j = i;
        for (; j > 0 && t.freq > all.at[j - 1].freq; --j) all.at[j] = all.at[j - 1];
        all.at[j] = t;
    }
    int last = all.count - 1;
    for (; last > 0 && all.at[last].freq == 0; --last) ++escape;
    if (last != all.count - 1) all = shrink(c, all, last + 1);
    s = &all.at[0];
    if (last == 0) {
        do { s->freq = uint8_t(s->freq - (s->freq >> 1)); escape >>= 1; } while (escape > 1);
        return s;
    }
    set_total(c, uint32_t(sum + escape - (escape >> 1)));
    return s;
}

PpmModel::State* PpmModel::decode_binary(PackedInput& in, Ctx c) {
    State* const s = &cell(c + 1);
    if (s->freq == 0 || s->freq > 128) corrupt();
    const int i = success_ + kTables.bs_index[count(suffix(c)) - 1] + ((run_ >> 26) & 0x20) + (previous_ >= 64 ? 8 : 0) + (s->symbol >= 64 ? 16 : 0);
    uint16_t& chance = binary_[s->freq - 1][i];
    const int mean = (chance + (1 << (kPeriodBits - 2))) >> kPeriodBits;
    if (current_count(kBinScale) < chance) {
        narrow(in, 0, chance);
        if (s->freq < 128) ++s->freq;
        chance = uint16_t(chance + (1 << kIntBits) - mean);
        success_ = 1;
        ++run_;
        return s;
    }
    narrow(in, chance, kBinScale);
    chance = uint16_t(chance - mean);
    initial_escape_ = kExpEscape[chance >> 10 & 15];
    masked_[s->symbol] = escape_count_;
    success_ = 0;
    return nullptr;
}

PpmModel::State* PpmModel::decode_first(PackedInput& in, Ctx c) {
    const States all = states(c);
    const uint32_t scale = total(c), wanted = current_count(scale);
    success_ = 0;
    uint32_t n = 0;
    for (int i = 0; i < all.count; ++i) {
        State* s = &all.at[i];
        n += s->freq;
        if (n <= wanted) continue;
        narrow(in, n - s->freq, n);
        s->freq = uint8_t(s->freq + 4);
        set_total(c, scale + 4);
        if (i == 0) {
            if (2 * n > scale) { success_ = 1; ++run_; }
        } else {
            if (s->freq <= s[-1].freq) return s;
            std::swap(s[-1], s[0]);
            --s;
        }
        return rescale(c, s);
    }
    if (wanted >= scale || n >= scale) corrupt();
    for (int i = 0; i < all.count; ++i) masked_[all.at[i].symbol] = escape_count_;
    narrow(in, n, scale);
    return nullptr;
}

PpmModel::See* PpmModel::see_for(Ctx c, int masked) {
    const int n = count(c);
    if (n == 256) return nullptr;
    const int left = n - masked;
    const int i = (previous_ >= 64 ? 8 : 0) + (left < count(suffix(c)) - n) + (total(c) < 11 * n ? 2 : 0) + (masked > left ? 4 : 0);
    return &see_[kTables.ns_index[left - 1]][i];
}

PpmModel::State* PpmModel::decode_masked(PackedInput& in, Ctx c, int masked) {
    const States all = states(c);
    if (all.count <= masked) corrupt();
    See* const see = see_for(c, masked);
    uint32_t mean = 1;
    if (see) {
        mean = uint32_t(see->sum >> see->shift);
        if (mean == 0) mean = 1;
        else see->sum = uint16_t(see->sum - mean);
    }
    State* open[256];
    int n = 0;
    uint32_t high = 0;
    for (int i = 0; i < all.count; ++i)
        if (masked_[all.at[i].symbol] != escape_count_) { open[n++] = &all.at[i]; high += all.at[i].freq; }
    const uint32_t scale = mean + high, wanted = current_count(scale);
    if (wanted >= scale) corrupt();
    if (wanted >= high) {
        narrow(in, high, scale);
        if (see) see->sum = uint16_t(see->sum + scale);
        for (int i = 0; i < n; ++i) masked_[open[i]->symbol] = escape_count_;
        return nullptr;
    }
    int i = 0;
    uint32_t sum = open[0]->freq;
    while (sum <= wanted) sum += open[++i]->freq;
    State* const s = open[i];
    narrow(in, sum - s->freq, sum);
    if (see && see->shift < kPeriodBits && --see->count == 0) {
        see->sum = uint16_t(see->sum * 2);
        see->count = uint8_t(3 << see->shift++);
    }
    ++escape_count_;
    run_ = initial_run_;
    s->freq = uint8_t(s->freq + 4);
    set_total(c, uint32_t(total(c) + 4));
    return rescale(c, s);
}

PpmModel::Ctx PpmModel::create_successors(Ctx c, State* s, State* ss) {
    State* chain[256];
    int n = 0;
    if (order_fall_ != 0) chain[n++] = s;
    for (Ctx up = suffix(c); up > 0; up = suffix(c)) {
        c = up;
        if (!ss) ss = find(c, s->symbol);
        if (ss->next != s->next) { c = std::max(ss->next, 0); break; }
        if (n == 256) corrupt();
        chain[n++] = ss;
        ss = nullptr;
    }
    if (n == 0) return c;
    State up{text_byte(s->next), 0, s->next - 1};
    const States all = states(c);
    if (all.count > 1) {
        const int cf = find(c, up.symbol)->freq - 1, s0 = uint16_t(total(c) - all.count - cf);
        if (2 * cf <= s0) up.freq = 5 * cf > s0 ? 2 : 1;
        else if (s0 == 0) corrupt();
        else up.freq = uint8_t(1 + (2 * cf + 3 * s0 - 1) / (2 * s0));
    } else up.freq = all.at[0].freq;
    while (n > 0) {
        if ((c = new_context(up, c)) == 0) return 0;
        chain[--n]->next = c;
    }
    return c;
}

PpmModel::Ctx PpmModel::update(Ctx min, Ctx max, State* s) {
    if (order_fall_ == 0 && s->next > 0) return s->next;
    if (escape_count_ == 0) { escape_count_ = 1; masked_.fill(0); }

    State* ss = nullptr; // the same symbol in the suffix of min
    if (const Ctx c = suffix(min); s->freq < kMaxFreq / 4 && c > 0) {
        const States all = states(c);
        if (all.count > 1) {
            ss = find(c, s->symbol);
            if (ss != all.at && ss->freq >= ss[-1].freq) { std::swap(ss[-1], ss[0]); --ss; }
            if (ss->freq < kMaxFreq - 9) { ss->freq = uint8_t(ss->freq + 2); set_total(c, uint32_t(total(c) + 2)); }
        } else {
            ss = all.at;
            if (ss->freq < 32) ++ss->freq;
        }
    }
    if (order_fall_ == 0) return s->next = create_successors(min, s, ss);

    int32_t next = push_byte(s->symbol);
    if (next == 0) return 0;
    Ctx fresh;
    if (s->next == 0) { s->next = next; fresh = min; }
    else {
        fresh = s->next > 0 ? s->next : create_successors(min, s, ss);
        if (fresh == 0) return 0;
        if (--order_fall_ == 0) {
            next = fresh;
            if (max != min) --text_lo_;
        }
    }

    const State symbol = *s; // expanding can move other states, but never those of min
    const int n = count(min), s0 = total(min) - n - (symbol.freq - 1);
    for (Ctx c = max; c != min; c = suffix(c)) {
        if (c <= 0) corrupt();
        const States all = expand(c);
        if (!all.at) return 0;
        uint32_t sum;
        if (const int before = all.count - 1; before != 1) {
            sum = total(c);
            if (4 * before <= n && int(sum) <= 8 * before) sum += 2;
            if (2 * before < n) ++sum;
        } else {
            State& p = all.at[0];
            p.freq = uint8_t(p.freq < kMaxFreq / 4 - 1 ? p.freq * 2 : kMaxFreq - 4);
            sum = uint32_t(p.freq + initial_escape_ + (n > 3));
        }
        const int cf = 2 * symbol.freq * int(sum + 6), sf = s0 + int(sum);
        uint8_t freq;
        if (cf >= 6 * sf) {
            freq = cf >= 15 * sf ? 7 : cf >= 12 * sf ? 6 : cf >= 9 * sf ? 5 : 4;
            sum += freq;
        } else {
            freq = cf >= 4 * sf ? 3 : cf > sf ? 2 : 1;
            sum += 3;
        }
        all.at[all.count - 1] = {symbol.symbol, freq, next};
        set_total(c, sum);
    }
    return fresh;
}

uint8_t PpmModel::decode(PackedInput& in) {
    if (context_ == 0) restart();
    Ctx min = context_;
    const Ctx max = min;
    State* s = count(min) == 1 ? decode_binary(in, min) : decode_first(in, min);
    while (!s) {
        const int n = count(min);
        do {
            ++order_fall_;
            if ((min = suffix(min)) == 0) corrupt();
        } while (count(min) == n);
        s = decode_masked(in, min, n);
    }
    const uint8_t symbol = s->symbol;
    context_ = update(min, max, s);
    return previous_ = symbol;
}
} // namespace ijh::installer::detail
