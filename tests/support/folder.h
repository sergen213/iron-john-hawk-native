#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ijh::test {
// A folder of its own for a test, with a name that is not plain ASCII.
class Folder {
public:
    Folder() {
        std::string name = (std::filesystem::temp_directory_path() / "ijh-ğüß test XXXXXX").string();
        if (!::mkdtemp(name.data())) throw std::runtime_error("no temporary folder");
        path_ = name;
    }
    Folder(const Folder&) = delete;
    ~Folder() { std::error_code ec; std::filesystem::remove_all(path_, ec); }
    operator const std::filesystem::path&() const { return path_; }
    std::filesystem::path operator/(std::string_view name) const { return path_ / name; }
    const std::filesystem::path& path() const { return path_; }
    std::filesystem::path put(std::string_view name, std::string_view text) const { // makes the folders on the way
        const auto file = path_ / name;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
        return file;
    }
private:
    std::filesystem::path path_;
};
inline std::string contents(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
} // namespace ijh::test
