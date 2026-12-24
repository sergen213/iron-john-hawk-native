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
#include <bit>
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
                const uint32_t l = s - 271, o = offsets_.read(in_);
                // The extra bits of the length come before the code of the offset.
                (void)l; (void)o;
            }
        }
    }
