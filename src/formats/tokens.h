#pragma once
#include "formats/bytes.h"
#include <functional>
#include <memory>
#include <optional>
#include <map>
#include <vector>

namespace ijh::formats {
// Gives the text of a file named by #include, or nothing if there is none.
using IncludeLoader = std::function<std::optional<std::string>(std::string_view path)>;

// Level files exist as text and in a compiled binary form that keeps the same sequence of keywords and values. Both are read
// through this interface. The first failure is kept in error(); after it every call returns a neutral value.
class TokenSource {
public:
    static constexpr int end = -1;
    virtual ~TokenSource() = default;
    // Index of the next keyword in `table`, or `end`. Values that nobody asked for are skipped, as in the original.
    virtual int keyword(std::span<const std::string_view> table) = 0;
    virtual int integer() = 0;
    virtual std::optional<int> optional_integer() = 0;
    virtual double real() = 0;
    virtual bool boolean() = 0;
    virtual std::string string() = 0;
    virtual std::string tile_name() = 0; // entries of a TILES block have their own form

    const std::string& error() const { return error_; }
    bool ok() const { return error_.empty(); }
    void fail(std::string_view message) { if (error_.empty()) error_ = where() + std::string(message); }

protected:
    virtual std::string where() const = 0;

private:
    std::string error_;
};

bool is_binary_tokens(Bytes); // has the signature of a compiled file
std::unique_ptr<TokenSource> binary_tokens(Bytes); // the data must outlive the source

// The text syntax of levels and scripts: words separated by blanks, "quoted strings", comments from ';' or '/' to the end of the
// line, and the directives #define, #include and #message. Case does not matter.
class TextReader {
public:
    struct Definition { std::string name; int value = 0; };
    TextReader(std::string text, std::string name, IncludeLoader);
    ~TextReader();
    std::optional<std::string> word();       // next word, on any line; directives are handled here. Nothing at the end or on an error
    std::optional<std::string> same_line();  // next word if the line has one
    std::optional<int> number();             // next word of the line as a number or defined name. Nothing if the line ends
    std::string where() const;               // "file:line: "
    int line() const;
    const std::string& error() const { return error_; }
    std::optional<int> value_of(std::string_view word) const; // number or defined name
    const std::map<std::string, Definition>& definitions() const { return names_; }

private:
    struct File;
    void directive(std::string_view);
    void set_error(std::string message);
    std::vector<File> files_;
    std::map<std::string, Definition> names_; // by the name in capital letters
    IncludeLoader include_;
    std::string error_;
};
std::unique_ptr<TokenSource> text_tokens(std::string text, std::string name, IncludeLoader);
} // namespace ijh::formats
