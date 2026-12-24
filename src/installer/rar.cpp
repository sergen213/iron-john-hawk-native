// RAR 3 and 4 archives (format 1.5). libarchive cannot read what WinRAR's "best" method makes of them: filters inside PPM
// blocks and most combinations of filters. RAR 5 is left to libarchive.
//
// This file, rar_ppm.h and rar_ppm.cpp are ported from rardecode, https://github.com/nwaples/rardecode:
//
// Copyright (c) 2015, Nicholas Waples
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
// * Redistributions of source code must retain the above copyright notice, this
//   list of conditions and the following disclaimer.
//
// * Redistributions in binary form must reproduce the above copyright notice,
//   this list of conditions and the following disclaimer in the documentation
//   and/or other materials provided with the distribution.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
// FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
// DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
// SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
// CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
// OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <zlib.h>
#include "installer/internal.h"
#include "installer/rar_ppm.h"

namespace ijh::installer::detail {
namespace {
constexpr uint64_t kWindow = 4u << 20;       // the largest dictionary of the format
constexpr uint64_t kFlushAt = 1u << 20;
constexpr uint64_t kMaxFilterBlock = 0x40000; // the memory of WinRAR's filter machine
constexpr size_t kMaxFilters = 1024, kMaxQueue = 8192;

[[noreturn]] void damaged() { throw Failure(Error::InvalidData, "The archive is damaged: its packed data makes no sense."); }
uint32_t le16(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }
void put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i)); }

// ---- input -------------------------------------------------------------------------------------------------------
class FileInput final : public PackedInput {
public:
    void open(const ByteSource& source, uint64_t at, uint64_t size) { source_ = &source; at_ = at; left_ = size; used_ = have_ = 0; beyond_ = 0; clear(); }
private:
    uint32_t next32() override {
        if (have_ - used_ < 4) {
            std::memmove(buffer_, buffer_ + used_, have_ - used_);
            have_ -= used_;
            used_ = 0;
            const size_t n = size_t(std::min<uint64_t>(left_, sizeof buffer_ - have_));
            source_->read(at_, buffer_ + have_, n);
            at_ += n; left_ -= n; have_ += n;
            if (have_ < 4) {
                if (++beyond_ > 4) damaged();
                std::memset(buffer_ + have_, 0, 4 - have_);
                have_ = 4;
            }
        }
        const uint8_t* p = buffer_ + used_;
        used_ += 4;
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    }
    const ByteSource* source_ = nullptr;
    uint64_t at_ = 0, left_ = 0;
    size_t used_ = 0, have_ = 0;
    int beyond_ = 0;
    uint8_t buffer_[1u << 16];
};

class MemoryInput final : public PackedInput {
public:
    explicit MemoryInput(std::span<const uint8_t> d) : data_(d) {}
    uint32_t number() { // the format's variable-length integers
        switch (bits(2)) {
        case 0: return bits(4);
        case 1: {
            const uint32_t high = bits(4);
            return high == 0 ? 0xFFFFFF00u | bits(8) : high << 4 | bits(4);
        }
        case 2: return bits(16);
        default: return bits(32);
        }
    }
private:
    uint32_t next32() override {
        if (at_ > data_.size() + 8) damaged();
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i, ++at_) v = v << 8 | (at_ < data_.size() ? data_[at_] : 0);
        return v;
    }
    std::span<const uint8_t> data_;
    size_t at_ = 0;
};

// ---- Huffman codes -----------------------------------------------------------------------------------------------
class Huffman {
public:
    void build(std::span<const uint8_t> lengths) {
        uint32_t count[kMax + 2]{}, next[kMax + 2]{};
        for (const uint8_t n : lengths) if (n) ++count[n];
        for (int i = 1; i <= kMax; ++i) {
            limit_[i] = limit_[i - 1] + (count[i] << (kMax - i));
            next[i] = first_[i] = first_[i - 1] + (i > 1 ? count[i - 1] : 0);
        }
        size_ = uint32_t(lengths.size());
        std::fill_n(symbols_, size_, uint16_t(0));
        for (uint32_t i = 0; i < size_; ++i) if (lengths[i]) symbols_[next[lengths[i]]++] = uint16_t(i);
        for (uint32_t i = 0; i < 1u << kQuick; ++i) {
            const uint32_t v = i << (kMax - kQuick);
            int bits = 1;
            while (bits <= kQuick && v >= limit_[bits]) ++bits;
            if (bits > kQuick) { quick_[i] = {}; continue; }
            quick_[i] = {symbol(v, bits), uint8_t(bits)};
        }
    }
    uint32_t read(PackedInput& in) const {
        const uint32_t v = in.peek(kMax);
        if (const Quick q = quick_[v >> (kMax - kQuick)]; q.bits) { in.skip(q.bits); return q.symbol; }
        for (int bits = kQuick + 1; bits <= kMax; ++bits)
            if (v < limit_[bits]) { in.skip(bits); return symbol(v, bits); }
        damaged();
    }
private:
    static constexpr int kMax = 15, kQuick = 10;
    struct Quick { uint16_t symbol = 0; uint8_t bits = 0; };
    uint16_t symbol(uint32_t v, int bits) const {
        const uint32_t at = first_[bits] + ((v - limit_[bits - 1]) >> (kMax - bits));
        return at < size_ ? symbols_[at] : uint16_t(0);
    }
    uint32_t limit_[kMax + 1]{}, first_[kMax + 1]{}, size_ = 0;
    uint16_t symbols_[300]{};
    Quick quick_[1u << kQuick];
};

// ---- filters -----------------------------------------------------------------------------------------------------
enum class Filter : uint8_t { E8, E8E9, Itanium, Delta, Rgb, Audio };

// Filters are programs for a small machine, but WinRAR has only ever written these six.
Filter known_filter(std::span<const uint8_t> code) {
    static constexpr struct { uint32_t crc; size_t size; Filter filter; } kKnown[] = {
        {0xad576887, 53, Filter::E8}, {0x3cd7e57e, 57, Filter::E8E9}, {0x3769893f, 120, Filter::Itanium},
        {0x0e06077d, 29, Filter::Delta}, {0x1c2c5dc8, 149, Filter::Rgb}, {0xbc85e701, 216, Filter::Audio}};
    const auto crc = uint32_t(::crc32(0, code.data(), uInt(code.size())));
    for (const auto& k : kKnown) if (k.crc == crc && k.size == code.size()) return k.filter;
    throw Failure(Error::InvalidData, "The archive uses a RAR filter that is not supported. Unpack it first and choose the folder.");
}

void filter_calls(std::span<uint8_t> d, uint32_t offset, bool jumps) {
    constexpr int32_t kFile = 0x1000000;
    for (size_t i = 0; i + 5 <= d.size();) {
        const uint8_t op = d[i++];
        if (op != 0xE8 && !(jumps && op == 0xE9)) continue;
        const auto at = int32_t(offset + uint32_t(i)), address = int32_t(le32(&d[i]));
        if (address < 0) {
            if (int64_t(address) + at >= 0) put32(&d[i], uint32_t(address) + kFile);
        } else if (address < kFile) put32(&d[i], uint32_t(address) - uint32_t(at));
        i += 4;
    }
}

void filter_itanium(std::span<uint8_t> d, uint32_t offset) {
    static constexpr uint8_t kMasks[16] = {4, 4, 6, 6, 0, 0, 7, 7, 4, 4, 0, 0, 4, 4, 0, 0};
    offset >>= 4;
    for (size_t i = 0; i + 21 < d.size(); i += 16, ++offset) {
        const int kind = (d[i] & 0x1F) - 0x10;
        if (kind < 0) continue;
        for (unsigned slot = 0; slot < 3; ++slot) {
            if (!(kMasks[kind] >> slot & 1)) continue;
            const unsigned bit = slot * 41 + 18;
            if ((le32(&d[i + (bit + 24) / 8]) >> ((bit + 24) % 8) & 15) != 5) continue;
            uint8_t* const p = &d[i + bit / 8];
            const uint32_t v = le32(p), mask = 0xFFFFFu << (bit % 8);
            put32(p, (v & ~mask) | ((((v & mask) >> (bit % 8)) - offset) << (bit % 8) & mask));
        }
    }
}

void filter_delta(std::span<const uint8_t> in, std::span<uint8_t> out, uint32_t channels) {
    if (channels == 0) damaged();
    size_t i = 0;
    for (size_t c = 0; c < std::min<size_t>(channels, out.size()); ++c) {
        uint8_t v = 0;
        for (size_t k = c; k < out.size(); k += channels) out[k] = v = uint8_t(v - in[i++]);
    }
}

void filter_rgb(std::span<const uint8_t> in, std::span<uint8_t> out, uint32_t stride, uint32_t red) {
    if (stride < 3 || stride > kMaxFilterBlock || red > 2) damaged();
    const size_t width = stride - 3;
    size_t next = 0;
    for (size_t c = 0; c < 3; ++c) {
        int before = 0;
        for (size_t i = c; i < out.size(); i += 3) {
            int guess = before;
            if (i >= width + 3) {
                const int up = out[i - width], corner = out[i - width - 3];
                guess = before + up - corner;
                const int a = std::abs(guess - before), b = std::abs(guess - up), d = std::abs(guess - corner);
                guess = a <= b && a <= d ? before : b <= d ? up : corner;
            }
            out[i] = uint8_t(before = (guess - in[next++]) & 0xFF);
        }
    }
    for (size_t i = red; i + 2 < out.size(); i += 3) { out[i] = uint8_t(out[i] + out[i + 1]); out[i + 2] = uint8_t(out[i + 2] + out[i + 1]); }
}

void filter_audio(std::span<const uint8_t> in, std::span<uint8_t> out, uint32_t channels) {
    if (channels == 0) damaged();
    size_t next = 0;
    for (size_t c = 0; c < std::min<size_t>(channels, out.size()); ++c) {
        int before = 0, bytes = 0, sums[7]{}, d[3]{}, k[3]{};
        for (size_t i = c; i < out.size(); i += channels) {
            const int packed = int8_t(in[next++]);
            const int value = int8_t((before * 8 + k[0] * d[0] + k[1] * d[1] + k[2] * d[2]) >> 3) - packed;
            out[i] = uint8_t(value);
            const int e = packed * 8;
            const int errors[7] = {e, e - d[0], e + d[0], e - d[1], e + d[1], e - d[2], e + d[2]};
            for (int j = 0; j < 7; ++j) sums[j] += std::abs(errors[j]);
            const int delta = int8_t(value - before);
            before = value;
            d[2] = d[1];
            d[1] = delta - d[0];
            d[0] = delta;
            if (bytes++ % 32 == 0) {
                const auto best = int(std::ranges::min_element(sums) - sums);
                std::ranges::fill(sums, 0);
                if (best > 0) {
                    int& weight = k[(best - 1) / 2];
                    if (best % 2 == 1) { if (weight >= -16) --weight; }
                    else if (weight < 16) ++weight;
                }
            }
        }
    }
}

// ---- unpacking ---------------------------------------------------------------------------------------------------
using Out = std::function<void(std::span<const uint8_t>)>;

class Unpacker {
public:
    // Without `solid` everything known from the files before is forgotten.
    void unpack(const ByteSource& source, uint64_t at, uint64_t size, bool solid, const Out& out) {
        in_.open(source, at, size);
        if (!solid) {
            std::ranges::fill(window_, uint8_t(0));
            filters_.clear();
            queue_.clear();
            std::ranges::fill(old_, 0u);
            std::ranges::fill(lengths_, uint8_t(0));
            length_ = 0;
            escape_ = 2;
            have_tables_ = false;
        }
        file_start_ = position_;
        written_ = position_;
        for (bool more = true; more;) {
            if (!have_tables_) block_header();
            more = ppm_block_ ? ppm_block(out) : lz_block(out);
        }
        flush(out);
        if (written_ != position_) damaged();
    }
private:
    struct KnownFilter { Filter filter; uint32_t block = 0; };
    struct Pending { uint64_t at; uint32_t size; Filter filter; uint32_t regs[2]; };
    static constexpr uint64_t kMask = kWindow - 1;
    static constexpr size_t kMain = 299, kOffsets = 60, kLow = 17, kLengths = 28;

    void literal(uint8_t c) { window_[position_++ & kMask] = c; }
    void copy(uint32_t length, uint32_t distance) {
        uint64_t to = position_ & kMask, from = (position_ - distance) & kMask;
        position_ += length;
        if (to + length <= kWindow && from + length <= kWindow && (from + length <= to || to + length <= from)) { std::memcpy(&window_[to], &window_[from], length); return; }
        for (; length > 0; --length) window_[to++ & kMask] = window_[from++ & kMask];
    }

    void block_header() {
        in_.align();
        ppm_block_ = in_.bits(1);
        have_tables_ = true;
        if (ppm_block_) {
            const uint32_t flags = in_.bits(7);
            const int megabytes = flags & 0x20 ? in_.byte() + 1 : 0;
            if (flags & 0x40) escape_ = in_.byte();
            int order = int(flags & 0x1F) + 1;
            if (order > 16) order = 16 + (order - 16) * 3;
            ppm_.start(in_, flags & 0x20, order, megabytes);
            return;
        }
        low_offset_ = low_repeats_ = 0;
        const bool add = in_.bits(1);
        uint8_t code[20]{};
        for (size_t i = 0; i < 20; ++i) {
            const uint32_t n = in_.bits(4);
            if (n == 15) if (const uint32_t zeros = in_.bits(4)) { i += zeros + 1; continue; }
            code[i] = uint8_t(n);
        }
        Huffman table;
        table.build(code);
        for (size_t i = 0; i < lengths_.size();) {
            const uint32_t n = table.read(in_);
            if (n < 16) { lengths_[i] = uint8_t(add ? (lengths_[i] + n) & 15 : n); ++i; continue; }
            size_t repeat = n % 2 == 0 ? in_.bits(3) + 3 : in_.bits(7) + 11;
            if (n < 18 && i == 0) damaged();
            const uint8_t value = n < 18 ? lengths_[i - 1] : uint8_t(0);
            for (; repeat > 0 && i < lengths_.size(); --repeat) lengths_[i++] = value;
        }
        const std::span<const uint8_t> all = lengths_;
        main_.build(all.subspan(0, kMain));
        offsets_.build(all.subspan(kMain, kOffsets));
        low_.build(all.subspan(kMain + kOffsets, kLow));
        repeats_.build(all.subspan(kMain + kOffsets + kLow, kLengths));
    }

    // Both return whether the file goes on.
    bool ppm_block(const Out& out) {
        for (;;) {
            flush_if_due(out);
            const uint8_t c = ppm_.decode(in_);
            if (c != escape_) { literal(c); continue; }
            switch (ppm_.decode(in_)) {
            case 0: have_tables_ = false; return true;
            case 2: have_tables_ = false; return false;
            case 3: read_filter([&] { return ppm_.decode(in_); }); break;
            case 4: {
                uint32_t distance = 0;
                for (int i = 0; i < 3; ++i) distance = distance << 8 | ppm_.decode(in_);
                copy(ppm_.decode(in_) + 32u, distance + 2);
                break;
            }
            case 5: copy(ppm_.decode(in_) + 4u, 1); break;
            default: literal(escape_);
            }
        }
    }

    bool lz_block(const Out& out) {
        static constexpr uint8_t kLengthBase[28] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224};
        static constexpr uint8_t kLengthBits[28] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5};
        static constexpr uint8_t kShortBase[8] = {0, 4, 8, 16, 32, 64, 128, 192}, kShortBits[8] = {2, 2, 3, 4, 5, 6, 6, 6};
        static constexpr auto kOffsetBits = [] {
            std::array<uint8_t, 60> b{};
            for (int i = 0; i < 60; ++i) b[size_t(i)] = uint8_t(i < 4 ? 0 : i < 36 ? i / 2 - 1 : i < 48 ? 16 : 18);
            return b;
        }();
        static constexpr auto kOffsetBase = [] {
            std::array<uint32_t, 60> b{};
            for (size_t i = 1; i < 60; ++i) b[i] = b[i - 1] + (1u << kOffsetBits[i - 1]);
            return b;
        }();
        static_assert(kOffsetBase[35] == 196608 && kOffsetBase[48] == 1048576 && kOffsetBase[59] == 3932160);
        const auto extra = [&](int n) { return n ? in_.bits(n) : 0u; };
        for (;;) {
            flush_if_due(out);
            const uint32_t s = main_.read(in_);
            if (s < 256) { literal(uint8_t(s)); continue; }
            if (s >= 271) {
                length_ = kLengthBase[s - 271] + 3u + extra(kLengthBits[s - 271]);
                const uint32_t o = offsets_.read(in_);
                const int n = kOffsetBits[o];
                uint32_t distance = kOffsetBase[o] + 1;
                if (n < 4) distance += extra(n);
                else {
                    distance += extra(n - 4) << 4;
                    if (low_repeats_ > 0) --low_repeats_;
                    else if (const uint32_t low = low_.read(in_); low == 16) low_repeats_ = 15;
                    else low_offset_ = low;
                    distance += low_offset_;
                }
                length_ += (distance >= 0x2000) + (distance >= 0x40000);
                remember(distance, 3);
            } else if (s >= 263) {
                remember(kShortBase[s - 263] + 1u + in_.bits(kShortBits[s - 263]), 3);
                length_ = 2;
            } else if (s >= 259) {
                remember(old_[s - 259], int(s - 259));
                const uint32_t l = repeats_.read(in_);
                length_ = kLengthBase[l] + 2u + extra(kLengthBits[l]);
            } else if (s == 257) {
                read_filter([&] { return in_.byte(); });
                continue;
            } else if (s == 256) {
                if (in_.bits(1)) { have_tables_ = false; return true; }
                have_tables_ = !in_.bits(1);
                return false;
            }
            copy(length_, old_[0]); // 258 repeats the last one
        }
    }
    // Moves the distances before `from` back by one and puts this one first.
    void remember(uint32_t distance, int from) {
        for (; from > 0; --from) old_[size_t(from)] = old_[size_t(from) - 1];
        old_[0] = distance;
    }

    template <class Next> void read_filter(Next&& next) {
        const uint8_t flags = next();
        size_t n = (flags & 7u) + 1;
        if (n == 7) n = next() + 7u;
        else if (n == 8) { n = size_t(next()) << 8; n |= next(); }
        std::vector<uint8_t> d(n);
        for (auto& b : d) b = next();
        MemoryInput in(d);
        if (flags & 0x80) {
            const uint32_t number = in.number();
            if (number == 0) filters_.clear();
            filter_ = number ? number - 1 : 0;
        }
        if (filter_ > filters_.size() || filter_ >= kMaxFilters || queue_.size() >= kMaxQueue) damaged();
        const uint32_t offset = in.number() + (flags & 0x40 ? 258 : 0);
        const bool fresh = filter_ == filters_.size();
        uint32_t block = fresh ? 0 : filters_[filter_].block;
        if (flags & 0x20) block = in.number();
        Pending p{position_ + (offset & kMask), block, {}, {}};
        if (flags & 0x10) {
            const uint32_t given = in.bits(7);
            for (int r = 0; r < 7; ++r)
                if (given >> r & 1) if (const uint32_t v = in.number(); r < 2) p.regs[r] = v;
        }
        if (fresh) {
            const uint32_t size = in.number();
            if (size == 0 || size > 0x10000) damaged();
            std::vector<uint8_t> code(size);
            for (auto& b : code) b = in.byte();
            filters_.push_back({known_filter(code)});
        }
        // What may follow is global data, which none of the known filters reads.
        filters_[filter_].block = block;
        p.filter = filters_[filter_].filter;
        if (block > kMaxFilterBlock || (!queue_.empty() && p.at < queue_.back().at)) damaged();
        if (block > 0) queue_.push_back(p);
    }

    void flush_if_due(const Out& out) { if (position_ - written_ >= kFlushAt) flush(out); }
    // Everything up to the first filter whose block is not complete yet.
    void flush(const Out& out) {
        while (!queue_.empty()) {
            const Pending first = queue_.front();
            if (first.at >= position_) break;
            plain(first.at, out);
            if (first.at != written_) damaged(); // overlapping blocks
            if (first.at + first.size > position_) return;
            block_.resize(first.size);
            for (uint32_t i = 0; i < first.size; ++i) block_[i] = window_[(first.at + i) & kMask];
            const auto offset = uint32_t(first.at - file_start_);
            while (!queue_.empty() && queue_.front().at == first.at) {
                if (queue_.front().size != first.size) damaged();
                apply(queue_.front(), offset);
                queue_.pop_front();
            }
            out(block_);
            written_ += first.size;
        }
        plain(position_, out);
    }
    void plain(uint64_t to, const Out& out) {
        while (written_ < to) {
            const uint64_t at = written_ & kMask, n = std::min(to - written_, kWindow - at);
            out({&window_[at], size_t(n)});
            written_ += n;
        }
    }
    void apply(const Pending& p, uint32_t offset) {
        switch (p.filter) {
        case Filter::E8: return filter_calls(block_, offset, false);
        case Filter::E8E9: return filter_calls(block_, offset, true);
        case Filter::Itanium: return filter_itanium(block_, offset);
        case Filter::Delta: other_.resize(block_.size()); filter_delta(block_, other_, p.regs[0]); break;
        case Filter::Rgb: other_.resize(block_.size()); filter_rgb(block_, other_, p.regs[0], p.regs[1]); break;
        case Filter::Audio: other_.resize(block_.size()); filter_audio(block_, other_, p.regs[0]); break;
        }
        std::swap(block_, other_);
    }

    FileInput in_;
    std::vector<uint8_t> window_ = std::vector<uint8_t>(kWindow);
    uint64_t position_ = 0, written_ = 0, file_start_ = 0; // counted over all files
    std::vector<KnownFilter> filters_;
    size_t filter_ = 0;
    std::deque<Pending> queue_;
    std::vector<uint8_t> block_, other_;
    bool have_tables_ = false, ppm_block_ = false;
    uint8_t escape_ = 2;
    PpmModel ppm_;
    std::array<uint8_t, kMain + kOffsets + kLow + kLengths> lengths_{};
    Huffman main_, offsets_, low_, repeats_;
    uint32_t old_[4]{}, length_ = 0, low_offset_ = 0;
    int low_repeats_ = 0;
};

// ---- headers -----------------------------------------------------------------------------------------------------
void add_utf8(std::string& out, uint32_t c) {
    if (c < 0x80) out += char(c);
    else if (c < 0x800) { out += char(0xC0 | c >> 6); out += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { out += char(0xE0 | c >> 12); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
    else { out += char(0xF0 | c >> 18); out += char(0x80 | (c >> 12 & 63)); out += char(0x80 | (c >> 6 & 63)); out += char(0x80 | (c & 63)); }
}

// "plain name, 0, packed UTF-16": the second part says how the first one differs.
std::string unicode_name(std::span<const uint8_t> raw) {
    const size_t zero = size_t(std::ranges::find(raw, uint8_t(0)) - raw.begin());
    const auto plain = raw.first(zero);
    if (zero == raw.size()) return {raw.begin(), raw.end()}; // UTF-8
    auto in = raw.subspan(zero + 1);
    const auto next = [&]() -> uint32_t { if (in.empty()) return 0; const uint8_t c = in[0]; in = in.subspan(1); return c; };
    const uint32_t high = next() << 8;
    uint32_t flags = 0;
    int left = 0;
    std::vector<uint32_t> units;
    while (units.size() < plain.size() && !in.empty()) {
        if (left == 0) { flags = next(); left = 8; if (in.empty()) break; }
        switch (flags >> 6 & 3) {
        case 0: units.push_back(next()); break;
        case 1: units.push_back(next() | high); break;
        case 2: { const uint32_t low = next(); units.push_back(low | next() << 8); break; }
        case 3: {
            const uint32_t n = next(), add = n & 0x80 ? next() : 0;
            for (uint32_t i = 0; i < (n & 0x7F) + 2 && units.size() < plain.size(); ++i) units.push_back(n & 0x80 ? ((plain[units.size()] + add) & 0xFF) | high : plain[units.size()]);
        }
        }
        flags <<= 2;
        left -= 2;
    }
    std::string out;
    for (size_t i = 0; i < units.size(); ++i) {
        uint32_t c = units[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < units.size() && units[i + 1] >= 0xDC00 && units[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00);
        add_utf8(out, c);
    }
    return out;
}
} // namespace

bool is_rar4(const ByteSource& source) {
    uint8_t m[7];
    if (source.size() < sizeof m) return false;
    source.read(0, m, sizeof m);
    return std::memcmp(m, "Rar!\x1A\x07\0", 7) == 0;
}

struct RarArchive::State { Unpacker unpacker; size_t next = 0; };

RarArchive::RarArchive(Source source) : source_(std::move(source)) {
    constexpr uint8_t kArchive = 0x73, kFile = 0x74, kEnd = 0x7B;
    size_t blocks = 0;
    for (uint64_t at = 7; at + 7 <= source_->size();) {
        if (++blocks > 4 * kMaxEntries) throw Failure(Error::InvalidData, "The archive has far too many files.");
        uint8_t head[7];
        source_->read(at, head, sizeof head);
        const uint32_t type = head[2], flags = le16(head + 3), size = le16(head + 5);
        if (size < 7 || size > source_->size() - at) throw Failure(Error::InvalidData, "The archive is damaged or incomplete.");
        std::vector<uint8_t> h(size);
        source_->read(at, h.data(), size);
        const bool commented = type == kArchive && flags & 2; // an old comment lies inside this header and is not covered
        if (type >= kArchive && type <= kEnd && type != 0x75 && uint16_t(::crc32(0, h.data() + 2, commented ? 11 : size - 2)) != le16(h.data())) throw Failure(Error::InvalidData, flags & 0x80 && type == kArchive ? "The archive is damaged." : "The archive is damaged or protected with a password.");
        uint64_t data = 0;
        if (flags & 0x8000 || type == kFile) {
            if (size < 11) throw Failure(Error::InvalidData, "The archive is damaged.");
            data = le32(&h[7]);
        }
        const bool file_like = type == kFile || type == 0x7A, large = file_like && flags & 0x100;
        if (file_like && size < (large ? 40u : 32u)) throw Failure(Error::InvalidData, "The archive is damaged.");
        if (large) data |= uint64_t(le32(&h[32])) << 32;
        at += size;
        if (type == kArchive) {
            if (flags & 0x80) throw Failure(Error::InvalidData, "The archive is protected with a password. Unpack it first and choose the folder.");
            if (flags & 1) throw Failure(Error::MissingCompanion, "This archive has several parts, which cannot be read directly. Unpack it first and choose the folder.");
        }
        if (type == kEnd) break;
        if (data > source_->size() - at) throw Failure(Error::InvalidData, "The archive is incomplete: its end is missing.");
        if (type == kFile && (flags & 0xE0) != 0xE0) {
            RarFile f;
            f.at = at;
            f.packed = data;
            f.size = le32(&h[11]) | (large ? uint64_t(le32(&h[36])) << 32 : 0);
            f.crc = le32(&h[16]);
            f.version = h[24];
            f.stored = h[25] == 0x30;
            f.solid = flags & 0x10;
            f.encrypted = flags & 4;
            f.link = h[15] == 3 && (le32(&h[28]) & 0xF000) == 0xA000;
            const size_t name = large ? 40 : 32, length = le16(&h[26]);
            if (length > size - name) throw Failure(Error::InvalidData, "The archive is damaged.");
            const std::span<const uint8_t> raw(h.data() + name, length);
            f.name = flags & 0x200 ? unicode_name(raw) : std::string(raw.begin(), raw.end());
            files_.push_back(std::move(f));
        }
        at += data;
    }
}
RarArchive::~RarArchive() = default;

void RarArchive::extract(size_t index, const Sink& sink) {
    const auto usable = [](const RarFile& f) {
        if (f.encrypted) throw Failure(Error::InvalidData, "The archive is protected with a password. Unpack it first and choose the folder.");
        if (!f.stored && f.version != 29) throw Failure(Error::InvalidData, "The archive was made by a very old version of WinRAR. Unpack it first and choose the folder.");
    };
    const auto one = [&](const RarFile& f, const Sink* to) {
        usable(f);
        uint64_t size = 0;
        uLong crc = 0;
        const auto out = [&](std::span<const uint8_t> d) {
            if (d.size() > f.size - size) damaged();
            size += d.size();
            crc = ::crc32(crc, d.data(), uInt(d.size()));
            if (to) (*to)(d);
        };
        if (f.stored) {
            if (f.packed != f.size) damaged();
            std::vector<uint8_t> buffer(size_t(std::min<uint64_t>(f.size, 1u << 18)));
            for (uint64_t at = 0; at < f.size;) {
                const size_t n = size_t(std::min<uint64_t>(buffer.size(), f.size - at));
                source_->read(f.at + at, buffer.data(), n);
                out({buffer.data(), n});
                at += n;
            }
        } else if (f.packed > 0) state_->unpacker.unpack(*source_, f.at, f.packed, f.solid, out);
        if (size != f.size || uint32_t(crc) != f.crc) throw Failure(Error::InvalidData, std::format("The archive is damaged: \"{}\" has a wrong checksum.", f.name));
    };
    const RarFile& wanted = files_.at(index);
    if (wanted.stored || !wanted.solid) {
        if (!wanted.stored && !state_) state_ = std::make_unique<State>();
        if (!wanted.stored) state_->next = files_.size(); // valid again only when this one is complete
        one(wanted, &sink);
        if (!wanted.stored) state_->next = index + 1;
        return;
    }
    // A solid file goes on where the one before it ended.
    if (!state_) state_ = std::make_unique<State>();
    size_t from = index;
    while (from > 0 && files_[from].solid && from != state_->next) --from;
    for (; from <= index; ++from) {
        state_->next = files_.size();
        if (from == index || !files_[from].stored) one(files_[from], from == index ? &sink : nullptr);
        state_->next = from + 1;
    }
}
} // namespace ijh::installer::detail
