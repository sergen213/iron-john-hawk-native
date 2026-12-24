// Situations that play does not reach, for the comparison only: each call goes to the original's address and is compared there.
// Afterwards all of it is taken back.
#include "port/resources_trial.h"
#include "port/data.h"
#include "port/resources.h"
#include "win32/host.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

namespace ijh::port::resource {
using namespace guest;
namespace {
uint32_t run(addr f, uint32_t eax = 0, uint32_t edx = 0, uint32_t ebx = 0, uint32_t ecx = 0) {
    Regs r{};
    r.eax = eax; r.edx = edx; r.ebx = ebx; r.ecx = ecx;
    return call_with(f, r);
}
int in(std::mt19937& random, int from, int to) { return int(random() % uint32_t(to - from + 1)) + from; }
addr text(const std::string& s, size_t room = 0x104) { const addr a = alloc(std::max(room, s.size() + 1)); std::strcpy(ptr<char>(a), s.c_str()); return a; }

// A file in memory with contents of our own; what is behind its end is 0.
addr make_file(const std::vector<uint8_t>& contents) {
    const addr f = alloc(sizeof(File)), data = alloc(contents.size() + 0x400);
    std::ranges::copy(contents, ptr<uint8_t>(data));
    File& to = ref<File>(f);
    to.magic = 0xe00ee00e; to.kind = File::InMemory; to.is_open = 1; to.data = data; to.bytes = uint32_t(contents.size());
    return f;
}
void free_file(addr f) { guest::free(ref<File>(f).data); guest::free(f); }
template <class T> void put(std::vector<uint8_t>& to, T v) { const auto* p = reinterpret_cast<const uint8_t*>(&v); to.insert(to.end(), p, p + sizeof v); }

std::vector<uint8_t> make_tga(std::mt19937& random, int type, int w, int h, bool keyed) {
    std::vector<uint8_t> f = {0, 0, uint8_t(type), 0, 0, 0, 0, 0};
    for (int v : {in(random, 0, 9), in(random, 0, 9), w, h}) put(f, uint16_t(v));
    f.push_back(16); f.push_back(0);
    const auto pixel = [&] { return uint16_t(random() & (keyed ? 0xffff : 0xfffe)); };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w;) {
        const int n = type == 2 ? 1 : in(random, 1, std::min(w - x, 128));
        const bool same = type == 10 && in(random, 0, 1);
        if (type == 10) f.push_back(uint8_t((n - 1) | (same ? 0x80 : 0)));
        for (int k = 0; k < (same ? 1 : n); ++k) put(f, pixel());
        x += n;
    }
    return f;
}
void sprite(std::vector<uint8_t>& f, std::mt19937& random, bool old) {
    const uint32_t bytes = uint32_t(in(random, 0, 200));
    for (uint32_t v : {uint32_t(in(random, 0, 6)), 20u, 10u, 3u, 4u, 0u}) put(f, v);
    if (!old) { put(f, uint32_t(random())); put(f, uint32_t(random())); }
    put(f, bytes);
    for (uint32_t k = 0; k < bytes; ++k) f.push_back(uint8_t(random()));
}
void chunk(std::vector<uint8_t>& f, const char* tag) { f.insert(f.end(), tag, tag + 4); put(f, 0u); }
// A GAV file of any version, with shadows of the kind that is in no file as well.
std::vector<uint8_t> make_gav(std::mt19937& random, uint32_t version, int shadows) {
    std::vector<uint8_t> f = {'G', 'A', 'V', uint8_t(in(random, 0, 1) ? 'F' : 0)};
    const int directions = in(random, 0, 2) ? in(random, 1, 8) : 16, frames = in(random, 1, 6);
    put(f, 0x7fffffffu); put(f, version); put(f, uint16_t(directions)); put(f, uint16_t(frames));
    for (int n = 0; n < directions * frames; ++n) {
        chunk(f, "FRAM");
        const int parts = in(random, 0, 3);
        for (int v : {parts, in(random, -9, 9), in(random, -9, 9), in(random, -9, 9)}) put(f, int16_t(v));
        for (int k = 0; k < parts; ++k) {
            chunk(f, "FREL");
            f.push_back(uint8_t(in(random, 0, 1) ? 1 : in(random, 3, 4)));
            for (int b = 0; b < 17; ++b) f.push_back(uint8_t(random()));
        }
    }
    if (in(random, 0, 1)) { chunk(f, "PALT"); for (int k = 0; k < 256; ++k) put(f, uint16_t(random())); }
    const auto pictures = [&](const char* tag, int count, bool old) { for (int n = 0; n < count; ++n) { chunk(f, tag); sprite(f, random, old); } };
    int count = in(random, 1, 5);
    chunk(f, "GRPH"); put(f, uint16_t(count));
    pictures("GRHD", count, version == 3);
    if (shadows == 1) {
        chunk(f, "SADW"); put(f, uint16_t(directions * frames));
        count = directions * frames; // with fewer pictures than frames the original frees what is behind them
        for (int n = 0; n < directions * frames; ++n) for (int v : {in(random, 0, 9), in(random, -50, 50), in(random, -50, 50), in(random, 0, count - 1)}) put(f, int16_t(v));
        chunk(f, "GRPH"); put(f, uint16_t(count));
        pictures("GRHD", count, false);
    } else if (shadows == 2) {
        chunk(f, "SHDW"); put(f, uint16_t(directions * frames));
        for (int n = 0; n < directions * frames; ++n) { pictures("SBMP", 1, false); for (int k = 0; k < 3; ++k) put(f, int16_t(in(random, -50, 50))); }
    }
    const auto bytes = uint32_t(f.size());
    std::memcpy(&f[4], &bytes, 4);
    return f;
}

// Opens loose files, reads and writes in every way.
void use_files(std::mt19937& random) {
    const addr buffer = alloc(0x400), rb = text("rb"), r = text("r"), wb = text("wb");
    for (const char* name : {"prog.fnt", "ironjohn.ico", "objects\\john\\john.x", "misc\\load2.tga", "no\\such.txt"}) for (const addr mode : {rb, r}) {
        const addr n = text(name);
        const addr f = run(0x418750, n, mode);
        if (f) {
            for (int k = 0; k < 60; ++k) switch (in(random, 0, 7)) {
            case 0: run(0x418c78, buffer, uint32_t(in(random, 1, 8)), uint32_t(in(random, 0, 40)), f); break;
            case 1: run(0x418c00, f, uint32_t(in(random, 0, 300)), 0); break;
            case 2: run(0x418c00, f, uint32_t(in(random, 0, 9)), 1); break;
            case 3: if (ref<File>(f).kind == File::Loose || in(random, 0, 1)) run(0x418c00, f, uint32_t(in(random, -20, 0)), 2); break;
            case 4: run(0x418c58, f); break;
            case 5: run(0x418e48, f); break;
            default: if (const uint32_t c = run(0x418d24, f); c != ~0u && in(random, 0, 1)) run(0x418ed4, c, f); break;
            }
            run(0x418b8c, f);
        }
        guest::free(n);
    }
    const addr name = text("IJDATA\\trial.lvl");
    if (const addr f = run(0x418750, name, wb)) {
        for (int k = 1; k < 20; ++k) { run(0x418d08, buffer, uint32_t(k), 3, f); run(0x418c58, f); }
        run(0x418b8c, f);
    }
    run(0x418b8c, 0);
    for (const addr a : {buffer, rb, r, wb, name}) guest::free(a);
}
// Reads a file directly from its archive, as when there is no memory for the whole.
void use_archives(std::mt19937& random) {
    const addr path = text(".\\MISC.GOB"), name = text("LOAD2.TGA"), wrong = text("ZZZ.TGA"), record = alloc(sizeof(ArchiveRecord)), bytes = alloc(4), header = alloc(0x18);
    const addr s = run(0x4079e4, path), again = run(0x4079e4, path);
    run(0x407c5c, s, header);
    run(0x407eb4, s); run(0x407eb4, 1);
    for (const addr n : {name, wrong, name}) {
        run(0x408474, record, s, n);
        ref<int32_t>(0x464c70) = in(random, -1, 5);           // the last one found
        run(0x4084b8, s, n, bytes);
    }
    const addr f = alloc(sizeof(File));
    File& file = ref<File>(f);
    file.kind = File::InArchive; file.stream = s; file.is_open = 1;
    std::memcpy(&file.record, ptr(record), sizeof file.record);
    file.start = int32_t(file.record.position);
    run(0x418c00, f, 0, 0);
    const auto characters = [&](int n) { while (n--) { const uint32_t c = run(0x418d24, f); run(0x418e48, f); if (!in(random, 0, 2)) run(0x418ed4, c, f); } };
    characters(40);
    file.position = int32_t(file.record.stored) - 10;
    run(0x418c00, f, uint32_t(file.position), 0);
    characters(30);
    run(0x418c58, f);
    run(0x407c1c, again); run(0x407c1c, s); run(0x407c1c, 1);
    run(0x407918);
    for (const addr a : {path, name, wrong, record, bytes, header, f}) guest::free(a);
}
// The disc is drive D, and its files are copied to IJDATA.
void use_copies(std::mt19937& random) {
    constexpr const char* kFiles[] = {"PROG.FNT", "COMICB.YAF", "COMICW.YAF", "IRONJOHN.ICO"};
    const addr path = alloc(0x104);
    const auto use = [&](const std::string& p) { std::strcpy(ptr<char>(path), p.c_str()); run(0x4063b4, path); };
    for (int k = 0; k < 24; ++k) {
        const std::string name = kFiles[in(random, 0, 3)];
        uint32_t &least_free = ref<uint32_t>(0x45a35c), &most_used = ref<uint32_t>(0x45a040);
        const uint32_t before_free = least_free, before_used = most_used;
        least_free = 1000;
        most_used = uint32_t(in(random, 0, 2) ? 200000 : in(random, 1000, 40000)); // our settings turn copying off with 0
        if (!in(random, 0, 7)) least_free = 0xf0000000;
        if (!in(random, 0, 5)) files::copy((std::string("D:\\") + kFiles[in(random, 0, 3)]).c_str(), ("IJDATA\\" + name).c_str()); // a damaged copy
        use((in(random, 0, 4) ? "D:\\" : ".\\") + name);
        run(0x4065bc, path);
        least_free = before_free; most_used = before_used;
        const addr catalogue = ref<addr>(0x45f8fc);
        run(0x406070, catalogue);
        if (ref<uint32_t>(catalogue + 4) && !in(random, 0, 3)) run(0x4060b8, catalogue, uint32_t(in(random, 0, int(ref<uint32_t>(catalogue + 4)) - 1)));
        run(0x406008, catalogue);
    }
    run(0x405b48);
    for (uint32_t drive = 0; drive < 8; ++drive) run(0x405c4c, drive);
    for (const char* t : {"", "a", "\\", "a\\b", "a\\b\\c", "abc", "\\abc"}) { std::strcpy(ptr<char>(path), t); run(0x405eb0, path, '\\'); }
    run(0x405a84);
    run(0x405990);
    guest::free(path);
}
void use_pictures(std::mt19937& random) {
    const addr s = alloc(sizeof(Surface)), other = alloc(sizeof(Surface)), colours = alloc(0x200);
    for (int k = 0; k < 60; ++k) {
        const int type = in(random, 0, 1) ? 2 : 10;
        const addr f = make_file(make_tga(random, type, in(random, 1, 40), in(random, 1, 20), in(random, 0, 1)));
        run(0x42f628, f, uint32_t(PictureKind::Tga), s);
        run(0x42f748, s, other);
        free_file(f);
        std::vector<uint8_t> old;
        sprite(old, random, true);
        const addr g = make_file(old);
        run(0x42f628, g, uint32_t(PictureKind::OldSprite), s);
        free_file(g);
        run(0x42f6ac, s, uint32_t(in(random, 1, 50)), uint32_t(in(random, 1, 50)));
        const addr p = make_file(std::vector<uint8_t>(0x200, uint8_t(random())));
        run(0x42f648, colours, p);
        free_file(p);
        if (ref<addr>(0x44704c)) run(0x42fcf8, uint32_t(in(random, -30, 700)), uint32_t(in(random, -30, 500)), random());
    }
    for (const char* n : {"A.TGA", "b.gav", "C\\D.RLE", ".\\E.TGA", "F.XYZ", "G"}) { const addr t = text(n); run(0x42f52c, t, colours); guest::free(t); }
    for (const addr a : {s, other, colours}) guest::free(a);
}
} // namespace

void rehearse_files(std::mt19937& random) { use_files(random); use_archives(random); use_copies(random); }
void rehearse_pictures(std::mt19937& random) { use_pictures(random); }
void rehearse_cache(std::mt19937& random) {
    const uint32_t count = ref<uint32_t>(0x459c10);
    const auto entry = [](uint32_t n) -> Picture& { return ref<Picture>(ref<addr>(0x459c18) + n * uint32_t(sizeof(Picture))); };
    std::vector<uint32_t> used;
    for (uint32_t n = 0; n < count; ++n) if (entry(n).users) used.push_back(n);
    if (used.empty()) return;
    const auto stack_call = [](addr f, uint32_t n) { Regs r{}; call_with(f, r, {n}); };
    for (int k = 0; k < 200; ++k) {
        const uint32_t n = used[random() % used.size()];
        if (!in(random, 0, 9)) run(0x404450, uint32_t(in(random, 0, 4000000)));
        if (!in(random, 0, 9)) for (uint32_t m = 0; m < count; ++m) entry(m).marked = random() & 1;
        run(0x403f80, 0x459b20);
        const uint32_t times = uint32_t(in(random, 1, 2));    // the second finds it locked
        for (uint32_t m = 0; m < times; ++m) stack_call(0x4044f0, n);
        if (in(random, 0, 5)) for (uint32_t m = 0; m < times; ++m) stack_call(0x4046e4, n);
    }
    for (const uint32_t n : used) if (in(random, 0, 1)) run(0x404378, n);
    run(0x404450, 5000000);
}
void rehearse_animations(std::mt19937& random) {
    constexpr uint32_t kType = 63;                            // no level has so many
    if (object_type(kType).used) return;
    const addr name = text("IJDATA\\TRIAL.GAV");
    const auto file = win32::host_path(ptr<char>(name), true);
    for (int k = 0; k < 60; ++k) {
        ObjectType& type = object_type(kType);
        type = {};
        type.used = 1;
        type.animations.value = allocate(64 * sizeof(AnimationSet));
        const uint32_t version = uint32_t(in(random, 3, 5));
        const std::vector<uint8_t> gav = make_gav(random, version, version == 5 ? in(random, 0, 2) : 0);
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(gav.data()), std::streamsize(gav.size()));
        run(0x411704, name, to_guest(&type), uint32_t(in(random, 0, 63)));
        for (AnimationSet& a : std::span(type.animations.get(), 64)) if (a.used) a.owns_pictures = 1;
        run(0x40ca80, to_guest(&type));
    }
    std::filesystem::remove(file);
    guest::free(name);
}
} // namespace ijh::port::resource
