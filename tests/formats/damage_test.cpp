// Damaged files must give an error or odd content, never a crash. Run with ASan and UBSan to see more than crashes.
#include "builders.h"
#include <random>

using namespace ijh::formats;
namespace {
using Reader = void (*)(const std::vector<uint8_t>&);

void use(const SpritePicture& picture, const Palette* palette) {
    std::string error;
    std::vector<PixelRun> runs;
    if (decode_runs(picture, runs, error)) {
        for (const PixelRun& run : runs)
            ASSERT_TRUE(run.x >= 0 && run.count > 0 && run.x + run.count <= picture.width && run.y >= 0 && run.y < picture.height);
    }
    shadow_is_sound(picture);
    if (picture.width * picture.height < 1 << 16) to_image(picture, palette, error);
}

void read_gob(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto gob = Gob::parse(data, error))
        for (const auto& entry : gob->entries()) {
            const Bytes view = gob->read(entry);
            if (!view.empty()) { volatile uint8_t sink = view.front(); sink = view.back(); (void)sink; }
        }
}
void read_tga(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto tga = parse_tga(data, error)) tga->to_image(true);
}
void read_gav(const std::vector<uint8_t>& data) {
    std::string error;
    const auto sprite = parse_gav(data, error);
    if (!sprite) { EXPECT_FALSE(error.empty()); return; }
    for (const auto& picture : sprite->pictures) use(picture, sprite->colors());
    for (const auto& picture : sprite->shadows) use(picture, nullptr);
    compose_frame(*sprite, 0, 0, true, error);
}
void read_rle(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto picture = parse_rle(data, error)) use(*picture, nullptr);
}
void read_font(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto font = parse_yaf(data, error)) font->to_image();
    parse_fnt(data, error);
}
void read_arm(const std::vector<uint8_t>& data) {
    std::string error;
    std::vector<MaskRun> runs;
    if (const auto file = parse_arm(data, error))
        for (const Area& area : file->areas) decode_mask(area.mask, runs);
}
void read_level(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto level = parse_level(data, error, build::level_include))
        for (const LevelMap& map : level->maps) map_edges(map);
}
void read_script(const std::vector<uint8_t>& data) {
    std::string error;
    if (const auto module = parse_script(data, error)) { list_script(*module); script_references(*module); }
}
void read_script_text(const std::vector<uint8_t>& data) {
    std::string error;
    std::vector<std::string> unknown;
    if (const auto module = compile_script(std::string(ByteReader::text(data)), "x", build::level_include, unknown, error)) list_script(*module);
}
void read_save(const std::vector<uint8_t>& data) {
    std::string error;
    parse_level_state(data, error);
    parse_saved_game_header(data, error);
}

struct Sample { const char* name; Reader read; std::vector<uint8_t> data; };
std::vector<Sample> samples() {
    const auto bytes = [](std::string_view s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    constexpr std::string_view script = "STRING 1 \"a\"\nPROC 0\nWHILE 1 1 2\nIF 20000 1 2\nMOVE 20000 1\nELSE\nGOTO X\nEND\nEND\nX:\nERROR 1 2 3\nENDPROC\n";
    std::vector<std::string> unknown;
    std::string error;
    const auto module = compile_script(std::string(script), "x", {}, unknown, error);
    EXPECT_TRUE(module) << error;
    build::Writer packed;
    packed.zeros(2).u8(10).zeros(9).u16(3).u16(2).u8(16).u8(0).u8(0x83).u16(1).u8(1).u16(2).u16(3);
    build::Writer runs;
    runs.u16(0).u16(1).u16(1).u16(1).u16(9).u16(0x29a).u16(2).u16(2).u16(0).u16(0x29a);
    return {{"gob", read_gob, build::gob({{"A.TGA", {1, 2, 3}}, {"B\\C", {4}}})},
            {"tga", read_tga, build::tga(2, 2, {1, 2, 3, 4})},
            {"packed tga", read_tga, packed.data},
            {"gav", read_gav, build::gav()},
            {"rle", read_rle, build::picture(3, 2, 2, 0, 0, runs.data).data},
            {"shadow", read_rle, build::picture(5, 3, 2, 0, 0, {1, 1, 1, 0, 0, 3}).data},
            {"font", read_font, build::yaf()},
            {"arm", read_arm, build::arm({{1, false, false, true}, {2, true}, {0, false, true}})},
            {"level", read_level, build::level_y()},
            {"level text", read_level, bytes(build::level_text)},
            {"script", read_script, build::script_x(*module)},
            {"script text", read_script_text, bytes(script)},
            {"state", read_save, build::level_state()}};
}

TEST(Damage, TruncatedFiles) {
    for (const auto& sample : samples()) {
        SCOPED_TRACE(sample.name);
        const size_t step = std::max<size_t>(1, sample.data.size() / 500);
        for (size_t size = 0; size <= sample.data.size(); size += step) sample.read({sample.data.begin(), sample.data.begin() + static_cast<std::ptrdiff_t>(size)});
    }
}

TEST(Damage, ChangedBytes) {
    std::mt19937 random(1998); // the same files in every run
    static constexpr uint32_t odd[] = {0, 1, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff};
    for (const auto& sample : samples()) {
        SCOPED_TRACE(sample.name);
        for (int round = 0; round < 3000; ++round) {
            auto data = sample.data;
            for (uint32_t changes = 1 + random() % 4; changes; --changes) {
                const size_t at = random() % data.size();
                switch (random() % 4) {
                case 0: data[at] = static_cast<uint8_t>(random()); break;
                case 1: data[at] ^= static_cast<uint8_t>(1u << random() % 8); break;
                case 2: {
                    const uint32_t value = odd[random() % std::size(odd)];
                    std::memcpy(&data[at], &value, std::min<size_t>(random() % 2 ? 4 : 2, data.size() - at));
                    break;
                }
                default: data.insert(data.begin() + static_cast<std::ptrdiff_t>(at), data.begin(), data.begin() + static_cast<std::ptrdiff_t>(random() % std::min<size_t>(data.size(), 16))); break;
                }
            }
            sample.read(data);
            if (HasFatalFailure()) return;
        }
    }
}
} // namespace
