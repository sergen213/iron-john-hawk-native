#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace ijh::formats {
using Bytes = std::span<const uint8_t>;

// Little-endian cursor. Reading past the end gives zeros and clears ok(), so a parser can check once per record.
class ByteReader {
public:
    explicit ByteReader(Bytes data) : data_(data) {}
    bool ok() const { return ok_; }
    size_t position() const { return position_; }
    size_t left() const { return data_.size() - position_; }
    template <class T> T get() {
        static_assert(std::is_arithmetic_v<T>);
        T value{};
        if (const Bytes raw = take(sizeof(T)); !raw.empty()) std::memcpy(&value, raw.data(), sizeof(T));
        return value;
    }
    Bytes take(size_t count) {
        if (count > left()) { ok_ = false; position_ = data_.size(); return {}; }
        const Bytes result = data_.subspan(position_, count);
        position_ += count;
        return result;
    }
    std::string_view tag() { return text(take(4)); }
    static std::string_view text(Bytes raw) { return {reinterpret_cast<const char*>(raw.data()), raw.size()}; }
    // Text up to the first NUL.
    static std::string c_string(Bytes raw) {
        const auto view = text(raw);
        return std::string(view.substr(0, view.find('\0')));
    }

private:
    Bytes data_;
    size_t position_ = 0;
    bool ok_ = true;
};

inline char to_lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
inline bool same_nocase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (to_lower(a[i]) != to_lower(b[i])) return false;
    return true;
}
} // namespace ijh::formats
