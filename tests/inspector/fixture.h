#pragma once
// A made-up game folder with one resource of every kind, and helpers for the window.
#include "formats/builders.h"
#include "inspector/main_window.h"
#include <QTest>
#include <fstream>

namespace ijh::inspector::test {
namespace fs = std::filesystem;

inline void put(const fs::path& path, const std::vector<uint8_t>& data) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
}
inline std::vector<uint8_t> bytes(std::string_view s) { return {s.begin(), s.end()}; }
inline std::string slurp(const fs::path& path) { std::ifstream f(path, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

// A second of a tone that gets louder, 8 bits.
inline std::vector<uint8_t> wav() {
    constexpr int rate = 11025;
    build::Writer w;
    w.text("RIFF").u32(36 + rate).text("WAVEfmt ").u32(16).u16(1).u16(1).u32(rate).u32(rate).u16(1).u16(8).text("data").u32(rate);
    for (int i = 0; i < rate; ++i) w.u8(128 + (i / 10 % 2 ? 1 : -1) * i * 100 / rate);
    return w.data;
}
inline std::vector<uint8_t> script(std::string_view source) {
    std::vector<std::string> unknown;
    std::string error, names = "#define < 1\n#define > 2\n#define == 3\n#define != 4\n#define <= 5\n#define >= 6\n#define PrevLevelExit 21307\n";
    for (int v = 20000; v < 24000; ++v) if (const auto name = formats::variable_name(v); !name.empty()) names += "#define " + name + ' ' + std::to_string(v) + '\n';
    const auto module = formats::compile_script(names + std::string(source), "test.scr", {}, unknown, error);
    EXPECT_TRUE(module && unknown.empty()) << error << (unknown.empty() ? "" : unknown.front());
    return module ? build::script_x(*module) : std::vector<uint8_t>{};
}
// The level script: area 77 leads to another level, and the hero arrives at 70, 60, 5 when he left the other one through its area 12.
constexpr std::string_view door_script = R"(
STRING 0 "levels\one\other\level.txt"
STRING 1 "gone.smk"
STRING 2 "sound\tone.wav"
PROC 0
    LOADSOUND L1 L2 2
    PLAYMOVIE 1
ENDPROC
PROC 3
    GETAREAID L0 TgtAreaHit
    IF L0 == 77
        NEWLEVEL 0
    END
    IF PrevLevelExit == 12
        MOVE TgtX 70
        MOVE TgtY 60
        MOVE TgtZ 5
    END
ENDPROC
)";

// The level of tests/formats/builders.h with its files. Object 0 stands inside of the masked solid area, object 1 is at 0, 0.
struct World {
    fs::path root = fs::temp_directory_path() / ("ijh-inspector-" + std::to_string(getpid()) + "-" + std::to_string(++count)), game = root / "game folder";
    World() {
        put(game / "LEVELS/ONE/TEST.GOB", build::gob({{"LEVEL.Y", build::level_y()}, {"LEVEL.SIZ", {0, 4, 0, 0}}, {"BIG.TGA", build::tga(2, 2, {1, 2, 0x001f, 0x7fff})}, {"DOT.RLE", build::picture(5, 4, 1, 2, 0, {1, 2, 1, 0}).data}}));
        put(game / "T0.TGA", build::tga(64, 40, std::vector<uint16_t>(64 * 40, 0x3def)));
        put(game / "T1.TGA", build::tga(64, 40, std::vector<uint16_t>(64 * 40, 0x1ce7)));
        put(game / "A/B.TGA", build::tga(1, 1, {0x7c00}));
        put(game / "X.ARM", build::arm({{0, false, false, true}, {77, true}, {0, false, true}}));
        put(game / "Y.ARM", build::arm({{5}}));
        put(game / "M.GAV", build::gav());
        put(game / "M.X", script(door_script));
        put(game / "P.X", script("PROC 1\n EXIT\nENDPROC\n"));
        put(game / "SCRIPT/IDENT.TXT", bytes("#define PrevLevelExit 21307\n#define HeroName 21001\n"));
        put(game / "SCRIPT/HELP.SCR", bytes("PROC 0\n EXIT\nENDPROC\n"));
        put(game / "FONT.YAF", build::yaf());
        put(game / "SOUND/TONE.WAV", wav());
        put(game / "VIDEOS/BAD.SMK", bytes("SMK2 but nothing else"));
        put(game / "SAVE/00000/SAVE.SAV", build::saved_game());
        put(game / "SAVE/00000/00101.LVL", build::level_state());
        put(game / "TOOL.EXE", bytes("MZ and more"));
        put(game / "README.DOC", bytes("a note"));
        paths.data = root / "data"; paths.config = root / "config"; paths.cache = root / "cache"; paths.state = root / "state";
    }
    ~World() { std::error_code code; fs::remove_all(root, code); }
    World(const World&) = delete;
    Paths paths;
    static inline int count = 0;
};

inline bool idle(MainWindow& window, int ms = 60000) { return QTest::qWaitFor([&] { return !window.session().busy(); }, ms); }
inline bool scanned(MainWindow& window, int ms = 120000) { return QTest::qWaitFor([&] { return window.session().report() != nullptr && !window.session().busy(); }, ms); }
template <class W = QWidget> W* part(MainWindow& window, const char* name = nullptr) { return window.page(window.current())->findChild<W*>(name ? QString(name) : QString()); }
inline QString fact(QWidget* where, const QString& name) { // from the lists of details that can be seen or not
    for (auto* view : where->findChildren<FactView*>())
        for (int i = 0; i < view->topLevelItemCount(); ++i) if (view->topLevelItem(i)->text(0) == name) return view->topLevelItem(i)->text(1);
    return "(no such fact)";
}
} // namespace ijh::inspector::test
