#include "builders.h"

using namespace ijh::formats;
namespace {
constexpr uint32_t red = 0xff0000ff, green = 0xff00ff00, blue = 0xffff0000, half_black = 0x80000000;

TEST(Tga, TurnsRowsAroundAndKeepsFullBlueTransparent) {
    std::string error;
    const auto tga = parse_tga(build::tga(2, 2, {0x7c00, 0x03e0, 0x001f, 0x7fff}), error);
    ASSERT_TRUE(tga) << error;
    EXPECT_EQ(tga->to_image(true).rgba, (std::vector<uint32_t>{0, 0xffffffff, red, green}));
    EXPECT_EQ(tga->to_image(false).rgba[0], blue);
}

TEST(Tga, PacketsMayCrossRows) {
    build::Writer w;
    w.zeros(2).u8(10).zeros(9).u16(3).u16(2).u8(16).u8(0);
    w.u8(0x80 | 3).u16(1).u8(1).u16(2).u16(3);
    std::string error;
    const auto tga = parse_tga(w.data, error);
    ASSERT_TRUE(tga) << error;
    EXPECT_EQ(tga->pixels, (std::vector<uint16_t>{1, 2, 3, 1, 1, 1}));
    w.data.pop_back();
    EXPECT_FALSE(parse_tga(w.data, error));
}

TEST(Sprite, ReadsFramesAndParts) {
    const auto data = build::gav();
    std::string error;
    const auto sprite = parse_gav(data, error);
    ASSERT_TRUE(sprite) << error;
    ASSERT_EQ(sprite->directions, 2);
    ASSERT_EQ(sprite->frame_count, 1);
    const auto& frame = sprite->frame(1, 0);
    EXPECT_EQ(frame.move_x, 2);
    EXPECT_EQ(frame.move_y, -2);
    ASSERT_EQ(frame.parts.size(), 4u);
    EXPECT_TRUE(frame.parts[0].mirrored);
    EXPECT_EQ(frame.parts[1].sound, "bang.wav");
    EXPECT_EQ(frame.parts[2].radius, 20);
    EXPECT_EQ(frame.parts[2].height, 90);
    EXPECT_EQ(frame.parts[3].id, 7);
    EXPECT_EQ(frame.parts[3].x, -5);
    EXPECT_EQ(frame.parts[3].z, 40);
    std::vector<PixelRun> runs;
    ASSERT_TRUE(decode_runs(sprite->pictures[0], runs, error)) << error;
    ASSERT_EQ(runs.size(), 2u);
    EXPECT_EQ(runs[1].x, 1);
    EXPECT_EQ(runs[1].region, 3);
}

TEST(Sprite, SixteenDirectionsAreEightOfTwiceTheFrames) {
    const auto data = build::gav(16);
    std::string error;
    const auto sprite = parse_gav(data, error);
    ASSERT_TRUE(sprite) << error;
    EXPECT_EQ(sprite->directions, 8);
    EXPECT_EQ(sprite->frame_count, 2);
    EXPECT_EQ(sprite->frame(7, 1).move_x, 16);
}

TEST(Sprite, ComposesPicturesOverTheirShadow) {
    const auto data = build::gav();
    std::string error;
    const auto sprite = parse_gav(data, error);
    ASSERT_TRUE(sprite) << error;
    // The picture's origin 1,1 lies at -1,+1 from the object: its corner is at -2,0.
    const auto plain = compose_frame(*sprite, 0, 0, false, error);
    ASSERT_TRUE(plain) << error;
    EXPECT_EQ(plain->origin_x, 2);
    EXPECT_EQ(plain->origin_y, 0);
    EXPECT_EQ(plain->image.rgba, (std::vector<uint32_t>{red, green, blue, 0, green, green}));
    const auto mirrored = compose_frame(*sprite, 1, 0, false, error);
    ASSERT_TRUE(mirrored) << error;
    EXPECT_EQ(mirrored->image.rgba, (std::vector<uint32_t>{blue, green, red, green, green, 0}));
    const auto shadow = compose_frame(*sprite, 0, 0, true, error); // the shadow covers -1 and 0 of row 0, below the picture
    ASSERT_TRUE(shadow) << error;
    EXPECT_EQ(shadow->image.width, 4);
    EXPECT_EQ(shadow->image.rgba, (std::vector<uint32_t>{red, green, blue, 0, 0, green, green, 0}));
    EXPECT_FALSE(compose_frame(*sprite, 0, 1, false, error));
}

TEST(SpritePicture, SixteenBitRuns) {
    build::Writer rows;
    rows.u16(0).u16(1).u16(1).u16(1).u16(0x7c00).u16(0x29a);
    rows.u16(2).u16(2).u16(0).u16(0x29a);
    std::string error;
    const auto data = build::picture(3, 2, 2, 0, 0, rows.data).data;
    const auto picture = parse_rle(data, error);
    ASSERT_TRUE(picture) << error;
    const auto image = to_image(*picture, nullptr, error);
    ASSERT_TRUE(image) << error;
    EXPECT_EQ(image->rgba, (std::vector<uint32_t>{0, red, half_black, half_black}));
}

TEST(SpritePicture, ShadowsThatDoNotFitAreCut) {
    std::string error;
    const auto data = build::picture(5, 3, 2, 0, 0, {1, 5, 0, 1}).data;
    const auto picture = parse_rle(data, error);
    ASSERT_TRUE(picture) << error;
    EXPECT_FALSE(shadow_is_sound(*picture));
    const auto image = to_image(*picture, nullptr, error);
    ASSERT_TRUE(image) << error;
    EXPECT_EQ(image->rgba, (std::vector<uint32_t>{0, half_black, half_black, half_black, 0, 0}));
}

TEST(SpritePicture, EmptyFileIsAnEmptyPicture) {
    std::string error;
    const auto picture = parse_rle({}, error);
    ASSERT_TRUE(picture);
    EXPECT_EQ(picture->coding, Coding::empty);
}

TEST(SpritePicture, RunsMustFitTheWidth) {
    std::string error;
    std::vector<PixelRun> runs;
    const auto data = build::picture(4, 3, 1, 0, 0, {2, 4, 0, 0, 0, 0}).data;
    const auto picture = parse_rle(data, error);
    ASSERT_TRUE(picture) << error;
    EXPECT_FALSE(decode_runs(*picture, runs, error));
}

TEST(Font, StripAndBitmap) {
    std::string error;
    const auto font = parse_yaf(build::yaf(), error);
    ASSERT_TRUE(font) << error;
    EXPECT_EQ(font->text_width("AB\xe4"), 4);
    EXPECT_EQ(font->glyphs['A'].x, 1);
    EXPECT_EQ(font->to_image().rgba[0], 0u);
    EXPECT_NE(font->to_image().rgba[1], 0u);

    std::vector<uint8_t> bits(1024);
    bits['A' * 8 + 1] = 0x01; // lowest bit is the left pixel
    const auto program = parse_fnt(bits, error);
    ASSERT_TRUE(program) << error;
    const auto image = program->to_image();
    EXPECT_EQ(std::ranges::count_if(image.rgba, [](uint32_t c) { return c != 0; }), 1);
    EXPECT_EQ(image.rgba[1024 + 'A' * 8], 0xffffffffu);
}
} // namespace
