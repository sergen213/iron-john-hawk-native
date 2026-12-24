#include "win32/fixture.h"

using namespace ijh::test;
namespace {
enum : uint32_t { Release = 0x08, CreateDevice = 0x0c, SetProperty = 0x18, Acquire = 0x1c, Unacquire = 0x20, GetDeviceState = 0x24, GetDeviceData = 0x28, SetEventNotification = 0x30 };
constexpr uint32_t kNotAcquired = 0x8007000c, kMouse = 0x6f1d2b60, kKeyboard = 0x6f1d2b61, kW = 0x11, kSpace = 0x39, kUp = 0xc8;
struct Event { uint32_t offset, data, time, sequence; };
struct MouseState { int32_t x, y, z; uint8_t buttons[4]; };

class DirectInput : public Win32 {
protected:
    static addr device(uint32_t kind) {
        const Block out(4), guid(16);
        import("dinput", "DirectInputCreateA", {0, 0x500, out, 0});
        const addr input = out.as();
        guid.as() = kind;
        EXPECT_EQ(method(input, CreateDevice, {guid, out, 0}), 0u);
        method(input, Release);
        return out.as();
    }
    static addr keyboard(uint32_t buffer) {
        const addr d = device(kKeyboard);
        const Block property(20);
        property.as(0) = 20; property.as(1) = 16; property.as(4) = buffer;
        method(d, SetProperty, {1, property});
        ijh::win32::release_all_input();
        method(d, Acquire);
        return d;
    }
    static std::vector<Event> read(addr d, uint32_t room = 64, uint32_t flags = 0, uint32_t* result = nullptr) {
        const Block events(room * sizeof(Event)), count(4);
        count.as() = room;
        const uint32_t r = method(d, GetDeviceData, {sizeof(Event), events, count, flags});
        if (result) *result = r;
        return {&events.as<Event>(), &events.as<Event>() + (r > 1 ? 0 : count.as())};
    }
};
} // namespace

TEST_F(DirectInput, KeysArriveInOrderAndOnce) {
    on_guest([] {
        const addr d = keyboard(32);
        const uint32_t happened = handles().add(new EventObject(false, false)), hs[] = {happened};
        method(d, SetEventNotification, {happened});
        EXPECT_TRUE(read(d).empty());
        using ijh::win32::feed_key;
        feed_key(kW, true); feed_key(kW, true);                       // the keyboard repeats, DirectInput does not
        feed_key(kUp, true); feed_key(kW, false); feed_key(kW, false);
        EXPECT_EQ(wait_objects(hs, false, 0), 0u);
        const Block state(256);
        ASSERT_EQ(method(d, GetDeviceState, {256, state}), 0u);
        EXPECT_EQ(state.as<uint8_t>(kUp), 0x80); EXPECT_EQ(state.as<uint8_t>(kW), 0);
        EXPECT_EQ(read(d, 64, 1).size(), 3u);                         // only looked at
        const auto two = read(d, 2), rest = read(d);
        ASSERT_EQ(two.size(), 2u); ASSERT_EQ(rest.size(), 1u);
        EXPECT_EQ(two[0].offset, kW); EXPECT_EQ(two[0].data, 0x80u);
        EXPECT_EQ(two[1].offset, kUp); EXPECT_EQ(two[1].data, 0x80u);
        EXPECT_EQ(rest[0].offset, kW); EXPECT_EQ(rest[0].data, 0u);
        EXPECT_LT(two[0].sequence, two[1].sequence); EXPECT_LT(two[1].sequence, rest[0].sequence);
        EXPECT_LE(two[0].time, rest[0].time);
        feed_key(999, true);                                          // no such key
        EXPECT_TRUE(read(d).empty());
        method(d, Release);
        handles().close(happened);
    });
}
TEST_F(DirectInput, LosingTheFocusReleasesEveryKey) {
    on_guest([] {
        const addr d = keyboard(32);
        ijh::win32::feed_key(kW, true); ijh::win32::feed_key(kSpace, true);
        read(d);
        ijh::win32::release_all_input();
        const auto events = read(d);
        ASSERT_EQ(events.size(), 2u);
        for (const Event& e : events) EXPECT_EQ(e.data, 0u);
        method(d, Release);
    });
}
TEST_F(DirectInput, FullBufferIsReportedOnce) {
    on_guest([] {
        const addr d = keyboard(4);
        for (uint32_t k = 1; k <= 6; ++k) ijh::win32::feed_key(k, true);
        uint32_t result = 0;
        EXPECT_EQ(read(d, 64, 0, &result).size(), 4u); EXPECT_EQ(result, 1u); // DI_BUFFEROVERFLOW
        read(d, 64, 0, &result); EXPECT_EQ(result, 0u);
        ijh::win32::release_all_input();
        method(d, Release);
    });
}
TEST_F(DirectInput, OnlyAnAcquiredDeviceIsRead) {
    on_guest([] {
        const addr d = keyboard(16);
        const Block state(256);
        ASSERT_EQ(method(d, Unacquire), 0u); EXPECT_EQ(method(d, Unacquire), 1u);
        ijh::win32::feed_key(kW, true);
        EXPECT_EQ(method(d, GetDeviceState, {256, state}), kNotAcquired);
        uint32_t result = 0;
        read(d, 8, 0, &result); EXPECT_EQ(result, kNotAcquired);
        ASSERT_EQ(method(d, Acquire), 0u); EXPECT_EQ(method(d, Acquire), 1u);
        EXPECT_TRUE(read(d).empty());                                 // what happened before does not come late
        method(d, GetDeviceState, {256, state}); EXPECT_EQ(state.as<uint8_t>(kW), 0x80); // but the key is still down
        ijh::win32::release_all_input();
        method(d, Release);
    });
}
TEST_F(DirectInput, MouseMotionIsConsumedByReading) {
    on_guest([] {
        const addr d = device(kMouse);
        ijh::win32::release_all_input();
        method(d, Acquire);
        const Block s(sizeof(MouseState));
        const auto read_state = [&] { EXPECT_EQ(method(d, GetDeviceState, {sizeof(MouseState), s}), 0u); return s.as<MouseState>(); };
        ijh::win32::feed_mouse_motion(5, -3); ijh::win32::feed_mouse_motion(10, 1);
        ijh::win32::feed_mouse_button(1, true);
        ijh::win32::feed_mouse_button(7, true);                       // no such button
        MouseState m = read_state();
        EXPECT_EQ(m.x, 15); EXPECT_EQ(m.y, -2); EXPECT_EQ(m.buttons[0], 0); EXPECT_EQ(m.buttons[1], 0x80);
        m = read_state();
        EXPECT_EQ(m.x, 0); EXPECT_EQ(m.y, 0); EXPECT_EQ(m.buttons[1], 0x80);
        ijh::win32::feed_mouse_motion(1, 4);
        EXPECT_EQ(ijh::win32::waiting_motion().x, 1); EXPECT_EQ(ijh::win32::waiting_motion().y, 4);
        m = read_state();
        EXPECT_EQ(m.x, 1); EXPECT_EQ(m.y, 4);
        EXPECT_EQ(ijh::win32::waiting_motion().x, 0); EXPECT_EQ(ijh::win32::waiting_motion().y, 0);
        ijh::win32::release_all_input();
        m = read_state();
        EXPECT_EQ(m.x, 0); EXPECT_EQ(m.buttons[1], 0);
        method(d, Release);
    });
}
TEST_F(DirectInput, OtherDevicesAreNotThere) {
    on_guest([] {
        const Block out(4), guid(16);
        import("dinput", "DirectInputCreateA", {0, 0x500, out, 0});
        const addr input = out.as();
        guid.as() = 0x6f1d2b70;                                       // the first joystick
        EXPECT_NE(method(input, CreateDevice, {guid, out, 0}), 0u);
        method(input, Release);
    });
}
