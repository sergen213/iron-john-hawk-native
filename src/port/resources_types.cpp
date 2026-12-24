// Types of objects, as the description of a level gives them: script, events, first values of variables and animations.
#include "port/resources.h"
#include <cstring>

namespace ijh::port::resource {
using namespace guest;
namespace {
// The original's list of keywords at 0x446808, for types and for objects.
enum KeywordInType : int8_t {
    EndHandle, Persistent, Script, EventLocal, EventGlobal, XControl, YControl, ShadowX, ShadowY,
    Action, ReversedAction, PartOfAction, EndAction, NormalBranch, Branched, Init,
};
constexpr addr kKeywords = 0x446808;
constexpr int32_t kKeywordCount = 28;
constexpr int kActions = 64, kDirections = 8, kFirstVariable = 20000, kVariables = 100;
constexpr uint8_t kNothing = 0xff;

int16_t read_short(LevelText& t) { return int16_t(read_number(t)); }
KeywordInType next(LevelText& t) { return KeywordInType(next_keyword(t)); }
bool load_script(addr name, uint32_t& number) {   // [0x41b324]
    static const addr place = alloc(4);
    ref<uint32_t>(place) = number;
    Regs r{};
    r.eax = name; r.edx = place;
    const bool loaded = call_with(0x41b324, r);
    number = ref<uint32_t>(place);
    return loaded;
}
// Nothing special follows a frame but the next one.
void clear_branches(AnimationFrame& frame, int action, int direction, int number) {
    std::memset(frame.branches, kNothing, sizeof frame.branches);
    frame.branches[0] = {uint8_t(action), uint8_t(direction), uint8_t(number + 1)};
}

struct TypeReader {
    LevelText& text;
    ObjectType& type;
    int action = 0;
    int32_t frames = -1;                          // of the present action

    bool fail(const char* message) const { complain(text, message); return false; }
    AnimationSet& animation(int n) const { return type.animations.get()[n]; }

    bool begin_action(bool own) {
        action = read_short(text);
        if (action >= kActions) return fail("Too many actions");
        AnimationSet& a = animation(action);
        if (a.used == 1) return fail("Action is defined twice");
        a.owns_pictures = own;
        return true;
    }
    bool file() {
        if (!begin_action(true)) return false;
        AnimationSet& a = animation(action);
        a.used = 1;
        char name[0x100];
        std::strcpy(name, ptr<char>(read_text(text)));
        load_animation(name, type, action);
        frames = int32_t(a.frame_count);
        for (int d = 0; d < kDirections; ++d) if (a.frames[d]) for (int n = 0; n != frames; ++n) clear_branches(a.frames[d].get()[n], action, d, n);
        return true;
    }
    static void share_pictures(AnimationSet& to, const AnimationSet& from) {
        to.palette = from.palette;
        to.picture_count = from.picture_count; to.pictures = from.pictures;
        to.shadow_count = from.shadow_count; to.shadows = from.shadows;
    }
    // Frames of their own for an action that shows the pictures of another one. source(n): which of its frames.
    template <class F> void copy_frames(AnimationSet& to, const AnimationSet& from, bool backwards, F source) {
        for (int d = 0; d < kDirections; ++d) {
            if (!from.frames[d]) continue;
            to.frames[d].value = allocate(uint32_t(frames) * uint32_t(sizeof(AnimationFrame)));
            if (from.shadow_numbers[d]) {
                to.shadow_numbers[d].value = allocate(uint32_t(frames) * 4);
                to.shadow_places[d].value = allocate(uint32_t(frames) * 6);
            }
            for (int n = 0; n < frames; ++n) {
                AnimationFrame& frame = to.frames[d].get()[n];
                const AnimationFrame& like = from.frames[d].get()[source(n)];
                clear_branches(frame, action, d, n);
                std::memcpy(frame.parts, like.parts, sizeof frame.parts);
                if (backwards) for (int k = 0; k < 3; ++k) frame.move[k] = int16_t(-like.move[k]); // a part of an action has none, as in the original
                if (!from.shadow_numbers[d]) continue;
                to.shadow_numbers[d].get()[n] = from.shadow_numbers[d].get()[source(n)];
                std::memcpy(to.shadow_places[d].get()[n], from.shadow_places[d].get()[source(n)], 6);
            }
        }
    }
    bool reversed() {
        if (!begin_action(false)) return false;
        AnimationSet& a = animation(action);
        const AnimationSet& from = animation(read_short(text));
        if (!from.used) return fail("Reversed action is not defined");
        a.used = 1;
        a.frame_count = from.frame_count;
        frames = int32_t(from.frame_count);
        share_pictures(a, from);
        copy_frames(a, from, true, [&](int n) { return frames - 1 - n; });
        return true;
    }
    bool part() {
        if (!begin_action(false)) return false;
        AnimationSet& a = animation(action);
        a.used = 1;
        const AnimationSet& from = animation(read_short(text));
        if (!from.used) return fail("Action is not defined");
        const int first = read_short(text);
        if (first < 0 || uint32_t(first) >= from.frame_count) return fail("First frame is out of range");
        frames = read_number(text);
        if (frames < -1) return fail("Number of frames is out of range");
        if (frames == -1) {
            if (first) return fail("All frames of an action begin with the first");
            frames = int32_t(from.frame_count);
        }
        a.frame_count = uint32_t(frames);
        if (from.frame_count < uint32_t(first + frames)) return fail("Too many frames");
        share_pictures(a, from);
        copy_frames(a, from, false, [&](int n) { return first + n; });
        return true;
    }

    bool add_branch(int direction, int frame, bool normal, FrameBranch to) {
        FrameBranch (&branches)[16] = animation(action).frames[direction].get()[frame].branches;
        int k = normal ? 0 : 1;
        if (!normal) while (k < 16 && branches[k].frame != kNothing) ++k;
        if (k == 16) return fail("Too many branches");
        branches[k] = to;
        return true;
    }
    bool branch(bool normal) {
        const int direction = read_short(text);
        if (direction >= kDirections || direction < -1) return fail("Direction is out of range");
        int frame = read_short(text);
        if (frame < 0) frame = int16_t(frames + frame); // from the end
        if (frame >= frames || frame < 0) return fail("Frame is out of range");
        const int to_action = read_short(text), to_direction = read_short(text);
        if (to_direction >= kDirections) return fail("Direction is out of range");
        int to_frame = read_short(text);
        const AnimationSet& to = animation(to_action);
        if (!to.used) { if (to_frame < 0) return fail("Frame of an unknown action counts from the end"); }
        else {
            if (to_frame < 0) to_frame = int16_t(int(to.frame_count) + to_frame);
            if (uint32_t(to_frame) >= to.frame_count) return fail("Frame is out of range");
        }
        if (direction >= 0) {
            if (!animation(action).frames[direction]) return fail("Action does not have this direction");
            return add_branch(direction, frame, normal, {uint8_t(to_action), uint8_t(to_direction), uint8_t(to_frame)});
        }
        for (int d = 0; d < kDirections; ++d) // all of them, and each keeps its direction
            if (animation(action).frames[d] && !add_branch(d, frame, normal, {uint8_t(to_action), uint8_t(d), uint8_t(to_frame)})) return false;
        return true;
    }
    bool branches() {
        for (;;) switch (next(text)) {
        case EndAction: return true;
        case NormalBranch: if (!branch(true)) return false; break;
        case Branched: if (!branch(false)) return false; break;
        default: return fail("Unexpected keyword in an action");
        }
    }

    void event(ObjectType::EventKind kind) {
        const int n = read_short(text);
        const int procedure = read_short(text);
        type.events[n].kind = kind;
        type.events[n].procedure = procedure;
    }
    void variable() {
        const int n = read_short(text) - kFirstVariable, value = read_short(text);
        if (n >= 0 && n < kVariables) type.variables[n] = int16_t(value);
    }
    void script() {
        const addr name = read_text(text);
        uint32_t number = type.script;
        if (!load_script(name, number)) complain(text, std::string("Unable to load script ") + ptr<char>(name));
        type.script = number;
    }
    bool read() {
        type.used = 1;
        type.animations.value = allocate(kActions * sizeof(AnimationSet));
        type.palette_count = 0;
        for (;;) switch (next(text)) {
        case EndHandle: return true;
        case Persistent: type.persistent = uint32_t(read_truth(text)); if (type.persistent) type.wanted = 1; break;
        case Script: script(); type.has_script = 1; break;
        case EventLocal: event(ObjectType::InOwn); break;
        case EventGlobal: event(ObjectType::InAll); break;
        case XControl: case YControl: read_number(text); break;
        case ShadowX: type.shadow_x = read_short(text); break;
        case ShadowY: type.shadow_y = read_short(text); break;
        case Init: variable(); break;
        case Action: if (!file() || !branches()) return false; break;
        case ReversedAction: if (!reversed() || !branches()) return false; break;
        case PartOfAction: if (!part() || !branches()) return false; break;
        default: return fail("Unexpected keyword in a handle");
        }
    }
    // The type is still there from the level before. Its script may be another one.
    void skip() {
        const auto numbers = [&](int n) { while (n--) read_number(text); };
        for (;;) {
            switch (const KeywordInType k = next(text)) {
            case EndHandle: return;
            case Persistent: read_truth(text); break;
            case Script: script(); break;
            case EventLocal: case EventGlobal: case Init: numbers(2); break;
            case XControl: case YControl: case ShadowX: case ShadowY: numbers(1); break;
            case Action: case ReversedAction: case PartOfAction:
                numbers(k == Action ? 1 : k == ReversedAction ? 2 : 4);
                if (k == Action) read_text(text);
                for (KeywordInType b; (b = next(text)) != EndAction;) {
                    if (b == NormalBranch || b == Branched) numbers(5);
                    else complain(text, "Unexpected keyword in an action");
                }
                break;
            default: complain(text, "Unexpected keyword in a handle");
            }
        }
    }
};
bool read_type(LevelText& text, ObjectType& type) {
    use_keywords(text, kKeywords, kKeywordCount);
    TypeReader reader{text, type};
    if (type.used) {
        if (type.persistent) { type.wanted = 1; reader.skip(); return true; }
        complain(text, "Handle is defined twice");
    }
    return reader.read();
}

void reader(const Call& c, Outputs& out) {
    const LevelText& t = ref<LevelText>(c.r.eax);
    out.push_back({c.r.eax, sizeof t});
    out.push_back(sounds());
    if (t.compiled) out.push_back({t.in.value, sizeof(File)});
}
// As if the type were still there from the level before.
void vary(std::mt19937&, Regs& r) { ObjectType& type = ref<ObjectType>(r.edx); type.used = type.persistent = 1; }
constexpr Function kFunctions[] = {
    {.where = 0x413478, .name = "read a type of objects", .run = [](Call& c) { c.r.eax = read_type(ref<LevelText>(c.r.eax), ref<ObjectType>(c.r.edx)); }, .prologue = 5, .outputs = reader, .vary = vary, .variations = 1},
    {.where = 0x4147cc, .name = "skip a type of objects", .run = [](Call& c) { TypeReader{ref<LevelText>(c.r.eax), ref<ObjectType>(c.r.edx)}.skip(); }, .prologue = 5, .result = 0, .outputs = reader},
};
} // namespace
std::span<const Function> type_functions() { return kFunctions; }
} // namespace ijh::port::resource
