#include "builders.h"
#include <fstream>
#include <unistd.h>

using namespace ijh::formats;
namespace fs = std::filesystem;
namespace {
std::string text(std::optional<Bytes> data) { return data ? std::string(ByteReader::text(*data)) : "(nothing)"; }
std::vector<uint8_t> raw(std::string_view s) { return {s.begin(), s.end()}; }

TEST(Gob, FindsEntriesInAnyCase) {
    const auto data = build::gob({{"LEVEL.Y", raw("level")}, {"BLOB\\Atk.GAV", raw("blob")}});
    std::string error;
    const auto gob = Gob::parse(data, error);
    ASSERT_TRUE(gob) << error;
    EXPECT_EQ(gob->entries()[1].name, "BLOB\\Atk.GAV");
    ASSERT_TRUE(gob->find("blob/ATK.gav"));
    EXPECT_EQ(text(gob->read(*gob->find("blob/ATK.gav"))), "blob");
    EXPECT_FALSE(gob->find("ATK.GAV"));
}

TEST(Gob, ReadsNestedFolders) {
    build::Writer w;
    w.text("AGOB").u32(1).zeros(8).put<uint64_t>(26).text("in");
    w.put<uint64_t>(16 + 0x120).put<uint64_t>(1).u32(1).put<uint64_t>(26 + 16 + 0x120).zeros(16).padded("SUB", 260);
    w.put<uint64_t>(16 + 0x120).put<uint64_t>(1).u32(0).put<uint64_t>(24).put<uint64_t>(2).put<uint64_t>(2).padded("A.TXT", 260);
    std::string error;
    const auto gob = Gob::parse(w.data, error);
    ASSERT_TRUE(gob) << error;
    ASSERT_TRUE(gob->find("sub\\a.txt"));
    EXPECT_EQ(text(gob->read(*gob->find("sub\\a.txt"))), "in");
    // A folder that contains itself must not keep the reader busy.
    w.patch<uint64_t>(26 + 16 + 4, 26);
    EXPECT_FALSE(Gob::parse(w.data, error));
}

TEST(Gob, RejectsDataOutsideTheArchive) {
    auto data = build::gob({{"A", raw("abc")}});
    std::string error;
    const size_t record = 24 + 3 + 16;
    build::Writer w{data};
    w.patch<uint64_t>(record + 12, 1000);
    w.patch<uint64_t>(record + 20, 1000);
    EXPECT_FALSE(Gob::parse(w.data, error));
    EXPECT_NE(error.find("outside"), std::string::npos) << error;
    data.resize(data.size() - 1);
    EXPECT_FALSE(Gob::parse(data, error));
}

struct Folder {
    fs::path path = fs::temp_directory_path() / ("ijh-formats-" + std::to_string(::getpid()));
    Folder() { fs::create_directories(path); }
    ~Folder() { std::error_code code; fs::remove_all(path, code); }
    void add(const fs::path& name, const std::vector<uint8_t>& data) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
};

TEST(GameFiles, FollowsTheSearchOrderOfTheGame) {
    const Folder folder;
    folder.add("Levels/1Beach/BEACH.GOB", build::gob({{"LEVEL.Y", raw("deep")}, {"SUB\\A.TGA", raw("sub")}, {"B.TGA", raw("packed")}}));
    folder.add("levels/1Beach.gob", build::gob({{"BEACH\\B.TGA", raw("shallow")}, {"BEACH\\C.TGA", raw("c")}}));
    folder.add("LEVELS/1beach/Beach/b.tga", raw("loose"));
    folder.add("broken.gob", raw("AGOB and nothing that makes sense"));
    std::string error;
    const auto files = GameFiles::open(folder.path, error);
    ASSERT_TRUE(files) << error;
    EXPECT_EQ(text(files->read("LEVELS\\1BEACH\\BEACH\\B.TGA")), "loose");
    EXPECT_EQ(text(files->read("levels\\1beach\\beach\\sub\\a.tga")), "sub");
    EXPECT_EQ(text(files->read("levels\\1beach\\beach\\c.tga")), "c");
    EXPECT_EQ(text(files->read(GameFiles::compiled_name("levels\\1beach\\beach\\LEVEL.TXT"))), "deep");
    EXPECT_FALSE(files->contains("levels\\1beach\\beach\\d.tga"));
    ASSERT_EQ(files->problems().size(), 1u);
    EXPECT_EQ(files->problems()[0].file, "broken.gob");
}
} // namespace
