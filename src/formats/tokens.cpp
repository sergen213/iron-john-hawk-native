#include "formats/tokens.h"
#include <charconv>
#include <format>

namespace ijh::formats {
namespace {
constexpr uint32_t signature = 0xfefefefe, known_version = 2;

class BinaryTokens final : public TokenSource {
    enum Tag : uint16_t { keyword_tag = 0xfed1, string_tag = 0xfed3, optional_tag = 0xfed4, integer_tag = 0xfed5, real_tag = 0xfed7, boolean_tag = 0xfed9 };

public:
    explicit BinaryTokens(Bytes data) : in_(data) {
        const auto magic = in_.get<uint32_t>(), version = in_.get<uint32_t>();
        if (!in_.ok() || magic != signature) fail("no signature of a compiled file");
        else if (version != known_version) fail(std::format("version {} instead of {}", version, known_version));
    }
    int keyword(std::span<const std::string_view> table) override {
        while (ok()) {
            const auto tag = in_.get<uint16_t>();
            if (!in_.ok()) break;
            if (tag == keyword_tag) {
                const auto index = in_.get<int32_t>();
                if (!in_.ok()) break;
                if (index == -1) return end;
                if (index < 0 || static_cast<size_t>(index) >= table.size()) { fail(std::format("unknown keyword {}", index)); return end; }
                return index;
            }
            // Tags come in pairs: a plain value, and one that says first whether a value follows.
            const bool odd = tag & 1;
            if (tag < 0xfed2 || tag > boolean_tag) { fail(std::format("unknown tag {:#x}", tag)); return end; }
            if (!odd && in_.get<uint32_t>() == 0) continue;
            in_.take(tag == string_tag || tag == string_tag - 1 ? in_.get<uint32_t>() : 4);
        }
        if (ok()) fail("the file ends too early");
        return end;
    }
    int integer() override { return expect(integer_tag) ? value<int32_t>() : 0; }
    std::optional<int> optional_integer() override {
        if (!expect(optional_tag) || value<uint32_t>() == 0) return std::nullopt;
        const int result = value<int32_t>();
        return ok() ? std::optional(result) : std::nullopt;
    }
    double real() override { return expect(real_tag) ? value<float>() : 0; }
    bool boolean() override { return expect(boolean_tag) && value<uint32_t>() != 0; }
    std::string string() override {
        if (!expect(string_tag)) return {};
        const Bytes raw = in_.take(value<uint32_t>());
        if (!in_.ok()) fail("truncated string");
        return ByteReader::c_string(raw);
    }
    std::string tile_name() override {
        const Bytes raw = in_.take(64);
        if (!in_.ok()) fail("truncated tile name");
        return ByteReader::c_string(raw);
    }

protected:
    std::string where() const override { return std::format("offset {:#x}: ", in_.position()); }

private:
    bool expect(uint16_t tag) {
        if (!ok()) return false;
        const auto found = in_.get<uint16_t>();
        if (in_.ok() && found == tag) return true;
        fail(std::format("tag {:#x} instead of {:#x}", found, tag));
        return false;
    }
    template <class T> T value() {
        const T result = in_.get<T>();
        if (!in_.ok()) fail("the file ends too early");
        return result;
    }
    ByteReader in_;
};

class TextTokens final : public TokenSource {
public:
    TextTokens(std::string text, std::string name, IncludeLoader include) : reader_(std::move(text), std::move(name), std::move(include)) {}
    int keyword(std::span<const std::string_view> table) override {
        if (!ok()) return end;
        const auto word = next(reader_.word());
        if (!word) return end;
        for (size_t i = 0; i < table.size(); ++i)
            if (same_nocase(table[i], *word)) return static_cast<int>(i);
        fail("unknown keyword " + *word);
        return end;
    }
    int integer() override {
        const auto result = optional_integer();
        if (!result) fail("a number is missing");
        return result.value_or(0);
    }
    std::optional<int> optional_integer() override {
        if (!ok()) return std::nullopt;
        const auto result = reader_.number();
        take_error();
        return result;
    }
    double real() override {
        const std::string word = string();
        double result = 0;
        const auto parsed = std::from_chars(word.data(), word.data() + word.size(), result);
        if (ok() && (parsed.ec != std::errc{} || parsed.ptr != word.data() + word.size())) fail("bad number " + word);
        return result;
    }
    bool boolean() override {
        const std::string word = string();
        if (same_nocase(word, "true")) return true;
        if (same_nocase(word, "false")) return false;
        const auto value = reader_.value_of(word);
        if (!value) fail("bad truth value " + word);
        return value.value_or(0) != 0;
    }
    std::string string() override {
        if (!ok()) return {};
        auto word = next(reader_.same_line());
        if (!word) fail("a word is missing");
        return word.value_or("");
    }
    std::string tile_name() override {
        if (!ok()) return {};
        auto word = next(reader_.word());
        if (!word || same_nocase(*word, "ENDTILES")) fail("TILES has fewer entries than it says");
        return word.value_or("");
    }

protected:
    std::string where() const override { return reader_.where(); }

private:
    void take_error() { if (!reader_.error().empty()) fail(reader_.error()); }
    std::optional<std::string> next(std::optional<std::string> word) { take_error(); return word; }
    TextReader reader_;
};

std::string upper(std::string_view text) {
    std::string result(text);
    for (char& c : result)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return result;
}
bool is_blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v' || c == '\xad'; }
} // namespace

bool is_binary_tokens(Bytes data) { return ByteReader(data).get<uint32_t>() == signature; }
std::unique_ptr<TokenSource> binary_tokens(Bytes data) { return std::make_unique<BinaryTokens>(data); }
std::unique_ptr<TokenSource> text_tokens(std::string text, std::string name, IncludeLoader include) {
    return std::make_unique<TextTokens>(std::move(text), std::move(name), std::move(include));
}

struct TextReader::File {
    std::string text, name;
    size_t at = 0;
    int line = 1;
};

TextReader::TextReader(std::string text, std::string name, IncludeLoader include) : include_(std::move(include)) {
    files_.push_back({std::move(text), std::move(name)});
}
TextReader::~TextReader() = default;

std::string TextReader::where() const { return std::format("{}:{}: ", files_.back().name, files_.back().line); }
int TextReader::line() const { return files_.back().line; }
void TextReader::set_error(std::string message) { if (error_.empty()) error_ = std::move(message); }

std::optional<std::string> TextReader::same_line() {
    File& file = files_.back();
    const std::string& text = file.text;
    while (file.at < text.size() && is_blank(text[file.at])) ++file.at;
    if (file.at == text.size() || text[file.at] == '\n') return std::nullopt;
    if (text[file.at] == ';' || text[file.at] == '/') {
        file.at = std::min(text.find('\n', file.at), text.size());
        return std::nullopt;
    }
    if (text[file.at] == '"') {
        const size_t start = ++file.at;
        const size_t close = std::min(text.find('"', start), text.size());
        for (size_t i = start; i < close; ++i) file.line += text[i] == '\n';
        file.at = std::min(close + 1, text.size());
        return text.substr(start, std::min<size_t>(close - start, 127)); // the original keeps 127 characters
    }
    const size_t start = file.at;
    while (file.at < text.size() && !is_blank(text[file.at]) && text[file.at] != '\n' && text[file.at] != ';' && text[file.at] != '/') ++file.at;
    return text.substr(start, std::min<size_t>(file.at - start, 127));
}

std::optional<std::string> TextReader::word() {
    while (error_.empty()) {
        if (auto found = same_line()) {
            if (!found->starts_with('#')) return found;
            directive(*found);
            continue;
        }
        File& file = files_.back();
        if (file.at < file.text.size()) { ++file.at; ++file.line; continue; } // at a line end
        if (files_.size() == 1) return std::nullopt;
        files_.pop_back();
    }
    return std::nullopt;
}

void TextReader::directive(std::string_view name) {
    if (same_nocase(name, "#define")) {
        const auto word = same_line();
        if (!word) { set_error("#define without a name"); return; }
        const auto value = same_line();
        names_[upper(*word)] = {*word, value ? value_of(*value).value_or(0) : 0};
    } else if (same_nocase(name, "#include")) {
        const auto path = same_line();
        if (!path) { set_error("#include without a file"); return; }
        if (files_.size() == 16) { set_error("#include is nested too deeply"); return; }
        auto text = include_ ? include_(*path) : std::nullopt;
        if (!text) { set_error("missing file " + *path); return; }
        // The rest of the line stays for later, like in the original.
        files_.push_back({std::move(*text), *path});
    } else if (same_nocase(name, "#message") || same_nocase(name, "#memcheck")) {
        File& file = files_.back();
        file.at = std::min(file.text.find('\n', file.at), file.text.size());
    } else if (!same_nocase(name, "#memreset") && !same_nocase(name, "#memavail")) {
        set_error("unknown directive " + std::string(name));
    }
}

std::optional<int> TextReader::value_of(std::string_view word) const {
    if (const auto found = names_.find(upper(word)); found != names_.end()) return found->second.value;
    int value = 0;
    const auto parsed = std::from_chars(word.data(), word.data() + word.size(), value);
    if (word.empty() || parsed.ec != std::errc{} || parsed.ptr != word.data() + word.size()) return std::nullopt;
    return value;
}

std::optional<int> TextReader::number() {
    const auto word = same_line();
    if (!word) return std::nullopt;
    const auto value = value_of(*word);
    if (!value) set_error("unknown name " + *word);
    return value;
}
} // namespace ijh::formats
