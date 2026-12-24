#include "formats/script.h"
#include <algorithm>
#include <format>
#include <set>

namespace ijh::formats {
namespace {
constexpr Operation operations[] = {
    {"IF", 4, 4}, {"IGOTO", 1, 1}, {"GOTO", 1, 1}, {"EXIT", 0, 0}, {"ERROR", 1, 11}, {"WARNING", 1, 11}, {"DEBUGOUT", 1, 11},
    {"DEBUGBREAK", 1, 1}, {"INC", 1, 1}, {"DEC", 1, 1}, {"MOVE", 2, 2}, {"ADD", 2, 2}, {"SUB", 2, 2}, {"MUL", 2, 2}, {"DIV", 2, 2},
    {"AND", 2, 2}, {"OR", 2, 2}, {"XOR", 2, 2}, {"SHL", 2, 2}, {"SHR", 2, 2}, {"SWAP", 2, 2}, {"ABS", 1, 1}, {"RAND", 2, 2},
    {"MOD", 2, 2}, {"LOCALPROC", 1, 11}, {"GLOBALPROC", 1, 11}, {"EVENT", 1, 11}, {"TGTEVENT", 1, 11}, {"OBJEVENT", 2, 12},
    {"ISOBJECTINAREA", 3, 3}, {"TGTDIST", 1, 1}, {"OBJDIST", 2, 2}, {"LINEDIST", 5, 5}, {"TGTDIR", 1, 1}, {"OBJDIR", 2, 2},
    {"LINEDIR", 5, 5}, {"TGTANGLE", 1, 1}, {"OBJANGLE", 2, 2}, {"LINEANGLE", 5, 5}, {"ANGLEDISTTOPOINT", 4, 4},
    {"FLATANGLEDISTTOPOINT", 4, 4}, {"TGTIDX", 1, 1}, {"TGTPOS", 3, 3}, {"SETTGT", 2, 6}, {"EVENTAREA", 2, 12}, {"TGTEVENTAREA", 2, 12},
    {"GETVEL", 2, 2}, {"SETVEL", 2, 2}, {"ADDVEL", 2, 2}, {"FLATSETVEL", 2, 2}, {"FLATADDVEL", 2, 2}, {"GETTGTVEL", 2, 2},
    {"SETTGTVEL", 2, 2}, {"FLATSETTGTVEL", 2, 2}, {"ADDTGTVEL", 2, 2}, {"FLATADDTGTVEL", 2, 2}, {"CLAMPSPEED", 1, 1},
    {"CLAMPSPEEDRELTOVEL", 3, 3}, {"COPYOBJECTVEL", 2, 2}, {"ADDOBJECTVEL", 2, 2}, {"SETFOCUS", 1, 1}, {"ADDFOCUS", 1, 1},
    {"DELFOCUS", 1, 1}, {"UPDATESCREENPOS", 0, 0}, {"SETTGTLVAR", 2, 2}, {"GETTGTLVAR", 2, 2}, {"MOVEADDR", 2, 2}, {"SETGVAR", 2, 2},
    {"GETGVAR", 2, 2}, {"SETTILE", 4, 4}, {"CREATEOBJ", 3, 3}, {"REMOVEOBJ", 1, 1}, {"GETFIRSTOBJ", 2, 2}, {"GETLASTOBJ", 2, 2},
    {"GETNEXTOBJ", 3, 3}, {"GETPREVOBJ", 3, 3}, {"LINEOFSIGHT", 3, 3}, {"LINEOFSIGHTXYZ", 5, 5}, {"LOCKSCREEN", 0, 0},
    {"UNLOCKSCREEN", 0, 0}, {"LOADBMP", 3, 13}, {"RELEASEBMP", 1, 1}, {"DRAWBMP", 3, 3}, {"FONTHEIGHT", 2, 2}, {"STRINGWIDTH", 2, 12},
    {"STRINGWIDTHF", 3, 13}, {"DRAWSTRING", 3, 13}, {"EASYSTRING", 2, 12}, {"DRAWSTRINGF", 4, 14}, {"CENTERSTRINGF", 4, 14},
    {"DRAWLINE", 5, 5}, {"DRAWBOX", 5, 5}, {"FLIP", 0, 0}, {"DRAWTOSCREEN", 0, 0}, {"CREATEOFFSCREENBUFFER", 2, 4},
    {"CREATEVISIBLEPAGECOPY", 2, 2}, {"DESTROYOFFSCREENBUFFER", 1, 1}, {"DRAWTOBUFFER", 1, 1}, {"DRAWBUFFERSCALED", 5, 5},
    {"PUSHDRAWCFG", 0, 0}, {"POPDRAWCFG", 0, 0}, {"DRAWBOSSBAR", 1, 1}, {"LOADSOUND", 3, 13}, {"LOADVOICE", 3, 13},
    {"RELEASESOUND", 1, 1}, {"PLAYSOUND", 1, 1}, {"PLAYSOUNDLOOP", 2, 2}, {"SETSOUNDPOS", 4, 4}, {"SETSOUNDVOLUME", 2, 2},
    {"GETSOUNDVOLUME", 2, 2}, {"ISSOUNDCLOSER", 5, 5}, {"STOPSOUND", 1, 1}, {"GETSOUNDSTATUS", 2, 2}, {"PAUSEALLSOUNDS", 0, 0},
    {"RESUMEALLSOUNDS", 0, 0}, {"SETCDTRACK", 1, 1}, {"GETCDTRACK", 1, 1}, {"CREATEAREAABS", 8, 24}, {"CREATEAREAREL", 8, 24},
    {"CREATEAREACOPY", 3, 3}, {"REMOVEAREA", 1, 1}, {"COPYAREA", 2, 2}, {"ENABLEAREA", 2, 2}, {"MOVEAREA", 4, 4}, {"ROTATEAREA", 4, 4},
    {"GETAREATOP", 2, 2}, {"GETAREABOT", 2, 2}, {"GETAREAATPOINT", 3, 3}, {"ISPOINTINAREA", 5, 5}, {"ISAREAENABLED", 2, 2},
    {"AREAIDTOINDEX", 2, 2}, {"GETAREAID", 2, 2}, {"GETFIRSTAREA", 2, 2}, {"GETLASTAREA", 2, 2}, {"GETNEXTAREA", 3, 3},
    {"GETPREVAREA", 3, 3}, {"GETAMBIENTRGB", 3, 3}, {"SETAMBIENTRGB", 3, 3}, {"CREATEPTLIGHT", 9, 9}, {"REMOVEPTLIGHT", 1, 1},
    {"MOVEPTLIGHT", 4, 4}, {"GETPTLIGHTRGB", 4, 4}, {"SETPTLIGHTRGB", 4, 4}, {"SETPTLIGHTRANGE", 2, 2}, {"CREATEAREALIGHT", 11, 27},
    {"REMOVEAREALIGHT", 1, 1}, {"ENABLEAREALIGHT", 2, 2}, {"MOVEAREALIGHT", 4, 4}, {"GETAREALIGHTRGB", 4, 4}, {"SETAREALIGHTRGB", 4, 4},
    {"AREALIGHTIDTOINDEX", 2, 2}, {"GETAREALIGHTID", 2, 2}, {"FINDPATHTOTGT", 1, 1}, {"FINDPATHTOOBJ", 2, 2}, {"FINDPATHTOPOS", 4, 4},
    {"REMOVEPATH", 0, 0}, {"GETPATHPOINT", 4, 4}, {"DIRECTPATH", 4, 4}, {"NEWLEVEL", 1, 11}, {"IOOPENFILE", 3, 3}, {"IOOPENBUFFER", 3, 3},
    {"IOCLOSE", 1, 1}, {"IOREAD", 2, 2}, {"IOWRITE", 2, 2}, {"DELETEFILE", 1, 1}, {"DELETEBUFFER", 1, 1}, {"PLAYMOVIE", 1, 1},
    {"PLAYRATEDMOVIE", 2, 2}, {"SAVEDIALOG", 2, 2}, {"RESTOREDIALOG", 2, 2}, {"OPTIONSDIALOG", 0, 0}, {"QUITGAME", 0, 0},
    {"SETMASKAREA", 1, 1}, {"SETTGTMASKAREA", 1, 1}, {"SETSHADOW", 1, 1}, {"FXLINE1", 7, 7}, {"UPDATEKEYS", 0, 0},
    {"STEADYPANHANDLE", 8, 8}, {"FLASHPANHANDLE", 8, 8}, {"READINIINT", 3, 3}, {"WRITEINIINT", 3, 3}, {"CLEARLOADTIME", 0, 0},
    {"SHOWLOADTIME", 0, 0}, {"CLEARLOADSIZE", 0, 0}, {"SHOWLOADSIZE", 0, 0}, {"DUMPLOADDATA", 0, 0}, {"DUMPHEAP", 0, 0},
    {"SHOWFRAMERATE", 0, 0}, {"GETFRAMERATE", 1, 1}, {"SCREENSHOT", 0, 0}, {"STARTSHOWMOUSEPOINTER", 0, 0},
    {"UPDATESHOWMOUSEPOINTER", 3, 3}, {"DRAWSHOWMOUSEPOINTER", 0, 0}, {"STOPSHOWMOUSEPOINTER", 0, 0}, {"HIDEMOUSEPOINTER", 0, 0},
    {"UNHIDEMOUSEPOINTER", 0, 0},
};
static_assert(std::size(operations) == operation_count);
constexpr int variables_start = 20000;
constexpr size_t max_words = 1 << 16;
constexpr int max_depth = 200; // for listings of damaged modules; the game's scripts stay below 20

// Object fields from 22000 (own) and 23000 (target); the scripts call them by these names.
constexpr std::string_view object_fields[] = {"X", "Y", "Z", "Dir", "Action", "DestAct", "Frame", "", "", "Handle", "VX", "VY", "VZ", "Radius",
    "Height", "AreaOn", "AreaHit", "ObjOn", "ObjHit", "Paused", "FrameDX", "FrameDY", "FrameDZ", "Red", "Green", "Blue", "Alpha", "ShadowX",
    "ShadowY", "ShadowOn", "PbMagnet", "RedScale", "GreenScale", "BlueScale", "DrawBlue", "BlueYOffset", "ShadowDisabled", "XOffset",
    "YOffset", "Selective"};
constexpr std::string_view screen_fields[] = {"ScrX", "ScrY", "ScrWidth", "ScrHeight", "Gravity", "SkipKeyPressed"};
constexpr std::string_view target_state[] = {"TgtPresent", "TgtIndex", "ObjIndex", "PathExists", "PathPoints"};
constexpr std::string_view joystick[] = {"JoyPresent", "JoyBtn1", "JoyBtn2", "JoyX", "JoyY"};
constexpr std::string_view mouse[] = {"MousePresent", "MouseX", "MouseY", "MouseDX", "MouseDY", "MouseBtn1", "MouseBtn2"};

// What the tool of 1998 wrote for a string that a module does not have: the length and text it found at address 0.
constexpr std::string_view missing_string = "\x9e\x0f\xc9";

class Compiler {
public:
    Compiler(std::string text, std::string name, IncludeLoader include, std::vector<std::string>& unknown)
        : in_(std::move(text), std::move(name), std::move(include)), unknown_(unknown) {}

    std::optional<ScriptModule> run(std::string& error) {
        while (const auto word = in_.word()) {
            if (same_nocase(*word, "PROC")) procedure();
            else if (same_nocase(*word, "STRING")) {
                const int index = argument();
                auto text = in_.same_line();
                if (index < 0 || index > 255) fail(std::format("string number {}", index));
                else module_.strings[static_cast<size_t>(index)] = text.value_or("");
            } // the original skips every other word outside of a procedure
            if (!error_.empty()) break;
        }
        if (error_.empty()) error_ = in_.error();
        if (!error_.empty()) { error = error_; return std::nullopt; }
        return std::move(module_);
    }

private:
    struct Block { bool loop; size_t start, patch; };
    struct Label { std::string name; std::optional<size_t> position; };

    void fail(std::string message) { if (error_.empty()) error_ = in_.where() + message; }

    int number(const std::string& word) {
        if (const auto value = in_.value_of(word)) return *value;
        if (!std::ranges::contains(unknown_, word)) unknown_.push_back(word);
        return 0;
    }
    int argument() {
        const auto word = in_.same_line();
        if (!word) { fail("an argument is missing"); return 0; }
        return number(*word);
    }
    void emit(int word) { words_.push_back(static_cast<uint16_t>(word)); }
    void begin(int op) { emit(in_.line()); emit(op); }
    size_t label(std::string_view name) {
        const auto found = std::ranges::find_if(labels_, [&](const Label& l) { return same_nocase(l.name, name); });
        if (found != labels_.end()) return static_cast<size_t>(found - labels_.begin());
        labels_.push_back({std::string(name), std::nullopt});
        return labels_.size() - 1;
    }

    void procedure() {
        const int index = argument();
        if (index < 0 || index > 63) { fail(std::format("procedure number {}", index)); return; }
        words_.clear();
        labels_.clear();
        std::vector<Block> blocks;
        for (;;) {
            const auto word = in_.word();
            if (!word) { fail("ENDPROC is missing"); return; }
            if (same_nocase(*word, "ENDPROC")) break;
            if (same_nocase(*word, "GOTO")) {
                const auto name = in_.same_line();
                if (!name) { fail("GOTO without a label"); return; }
                begin(op_goto);
                emit(static_cast<int>(label(*name)));
            } else if (word->ends_with(':')) {
                labels_[label(std::string_view(*word).substr(0, word->size() - 1))].position = words_.size();
            } else if (same_nocase(*word, "IF") || same_nocase(*word, "WHILE")) {
                const size_t start = words_.size();
                begin(op_if);
                for (int i = 0; i < 3; ++i) emit(argument());
                blocks.push_back({same_nocase(*word, "WHILE"), start, words_.size()});
                emit(0);
            } else if (same_nocase(*word, "ELSE")) {
                if (blocks.empty()) { fail("ELSE without IF"); return; }
                begin(op_jump);
                words_[blocks.back().patch] = static_cast<uint16_t>(words_.size() + 1);
                blocks.back().patch = words_.size();
                emit(0);
            } else if (same_nocase(*word, "END")) {
                if (blocks.empty()) { fail("END without IF"); return; }
                if (blocks.back().loop) { begin(op_jump); emit(static_cast<int>(blocks.back().start)); }
                words_[blocks.back().patch] = static_cast<uint16_t>(words_.size());
                blocks.pop_back();
            } else statement(*word);
            if (words_.size() > max_words) fail("the procedure is too long");
            if (!error_.empty() || !in_.error().empty()) return;
        }
        std::vector<Instruction> code;
        if (std::string problem; !decode_procedure(words_, code, problem)) { fail(problem); return; }
        for (const Instruction& i : code) {
            if (i.op != op_goto) continue;
            const Label& target = labels_[i.args[0]];
            if (!target.position) { fail("there is no label " + target.name); return; }
            words_[i.position + 2] = static_cast<uint16_t>(*target.position);
        }
        module_.procedures[index] = words_;
    }

    void statement(const std::string& word) {
        const auto found = std::ranges::find_if(operations, [&](const Operation& o) { return same_nocase(o.name, word); });
        if (found == std::end(operations)) { fail("unknown word " + word); return; }
        begin(static_cast<int>(found - std::begin(operations)));
        const size_t count_at = words_.size();
        const bool variable = found->min_args != found->max_args;
        if (variable) emit(0);
        int count = 0;
        for (; count < found->min_args; ++count) emit(argument());
        while (count < found->max_args) {
            const auto next = in_.same_line();
            if (!next) break;
            emit(number(*next));
            ++count;
        }
        if (variable) words_[count_at] = static_cast<uint16_t>(count);
        while (in_.same_line()) {} // INVEN.SCR has a surplus argument, which is not in the compiled module
    }

    TextReader in_;
    std::vector<std::string>& unknown_;
    ScriptModule module_;
    std::vector<uint16_t> words_;
    std::vector<Label> labels_;
    std::string error_;
};

class Lister {
public:
    Lister(const ScriptModule& module, const ScriptNames& names) : module_(module), names_(names) {}

    std::string run() {
        std::string body;
        for (const auto& [number, words] : module_.procedures) {
            out_.clear();
            std::string error;
            if (!decode_procedure(words, code_, error)) { body += std::format("\n; PROC {}: {}\n", number, error); continue; }
            size_ = words.size();
            labels_.clear();
            for (const Instruction& i : code_)
                if (i.op == op_goto) labels_.insert(i.args[0]);
            next_ = 0;
            while (next_ < code_.size()) {
                block(size_, 1);
                if (next_ < code_.size()) line(1, std::format("; jump to word {} outside of any IF", code_[next_++].args[0])); // hand-made code
            }
            label(size_);
            body += std::format("\nPROC {}{}\n{}ENDPROC\n", number, comment(names_.global_procedures, number, is_global()), out_);
        }
        std::string head;
        for (const int used : used_)
            if (const auto& name = names_.variables.at(used); !same_nocase(name, variable_name(used)))
                head += std::format("#define {:<24}{:<8}; {}\n", name, used, variable_name(used));
        if (!head.empty()) head += '\n';
        for (size_t i = 0; i < module_.strings.size(); ++i)
            if (module_.strings[i]) head += std::format("STRING {:<4}\"{}\"\n", i, *module_.strings[i]);
        return head + body;
    }

private:
    bool is_global() const { return module_.procedures.contains(40) && module_.procedures.contains(10); }
    static std::string comment(const std::map<int, std::string>& names, int number, bool wanted = true) {
        const auto found = names.find(number);
        return wanted && found != names.end() ? "    ; " + found->second : std::string{};
    }
    std::string argument(uint16_t raw) {
        if (names_.variables.contains(raw)) { used_.insert(raw); return names_.variables.at(raw); }
        // Compilers of the time kept 16 bits; numbers from 32768 on were negative.
        return raw < 0x8000 && raw >= variables_start && !variable_name(raw).empty() ? std::to_string(raw) : std::to_string(static_cast<int16_t>(raw));
    }
    void line(int depth, std::string_view text) { out_.append(static_cast<size_t>(depth) * 4, ' ').append(text) += '\n'; }
    void label(size_t position) { if (labels_.contains(position)) out_ += std::format("  at_{}:\n", position); }

    // Lists instructions up to word `end` and stops in front of a jump, which belongs to the IF or WHILE around it.
    void block(size_t end, int depth) {
        if (depth > max_depth) { line(depth, "; blocks are nested too deeply"); next_ = code_.size(); return; }
        while (next_ < code_.size() && code_[next_].position < end) {
            const Instruction& i = code_[next_];
            if (i.op == op_jump) return;
            label(i.position);
            ++next_;
            if (i.op == op_goto) { line(depth, std::format("GOTO at_{}", i.args[0])); continue; }
            if (i.op != op_if) { statement(i, depth); continue; }
            static constexpr std::string_view compare[] = {"?", "<", ">", "==", "!=", "<=", ">="};
            const std::string condition =
                std::format("{} {} {}", argument(i.args[0]), i.args[1] < std::size(compare) ? std::string(compare[i.args[1]]) : argument(i.args[1]),
                            argument(i.args[2]));
            const size_t start_of_text = out_.size();
            block(i.args[3], depth + 1);
            if (next_ < code_.size() && code_[next_].op == op_jump && code_[next_].position + 3 == i.args[3]) {
                const size_t target = code_[next_].args[0];
                label(code_[next_].position);
                ++next_;
                if (target == i.position) {
                    out_.insert(start_of_text, std::string(static_cast<size_t>(depth) * 4, ' ') + "WHILE " + condition + '\n');
                    line(depth, "END");
                    continue;
                }
                line(depth, "ELSE");
                block(target, depth + 1);
            }
            out_.insert(start_of_text, std::string(static_cast<size_t>(depth) * 4, ' ') + "IF " + condition + '\n');
            line(depth, "END");
        }
    }

    void statement(const Instruction& i, int depth) {
        std::string text(operations[i.op].name);
        for (const uint16_t a : i.args) text += ' ' + argument(a);
        switch (i.op) {
        case op_globalproc: text += comment(names_.global_procedures, i.args[0]); break;
        case op_event: case op_tgtevent: text += comment(names_.events, i.args[0]); break;
        case op_objevent: text += comment(names_.events, i.args[1]); break;
        case op_newlevel: case op_playmovie: case op_playratedmovie: strings(text, i, 0); break;
        case op_loadbmp: case op_loadsound: case op_loadvoice: strings(text, i, 2); break;
        default: break;
        }
        line(depth, text);
    }
    void strings(std::string& text, const Instruction& i, size_t argument) const {
        const size_t index = i.args[argument];
        if (index < module_.strings.size() && module_.strings[index]) text += "    ; " + *module_.strings[index];
    }

    const ScriptModule& module_;
    const ScriptNames& names_;
    std::vector<Instruction> code_;
    std::set<size_t> labels_;
    std::set<int> used_;
    std::string out_;
    size_t next_ = 0, size_ = 0;
};

template <size_t N> std::string_view pick(const std::string_view (&names)[N], int index) {
    return index >= 0 && static_cast<size_t>(index) < N ? names[index] : std::string_view{};
}
} // namespace

const Operation& operation(int number) { return operations[number]; }

bool decode_procedure(std::span<const uint16_t> words, std::vector<Instruction>& out, std::string& error) {
    out.clear();
    for (size_t at = 0; at < words.size();) {
        const size_t start = at;
        const auto fail = [&](std::string_view reason) { error = std::format("{} at word {}", reason, start); return false; };
        if (words.size() - at < 2) return fail("truncated instruction");
        const int line = words[at], op = words[at + 1] & 0xff;
        at += 2;
        if (op >= operation_count) return fail("unknown operation");
        const Operation& info = operations[op];
        int count = info.min_args;
        if (info.min_args != info.max_args) {
            if (at == words.size()) return fail("truncated instruction");
            count = words[at++];
            if (count < info.min_args || count > info.max_args) return fail("wrong number of arguments");
        }
        if (static_cast<size_t>(count) > words.size() - at) return fail("truncated instruction");
        out.push_back({start, line, static_cast<uint8_t>(op), words.subspan(at, static_cast<size_t>(count))});
        at += static_cast<size_t>(count);
    }
    return true;
}

std::optional<ScriptModule> parse_script(Bytes data, std::string& error) {
    ByteReader in(data);
    ScriptModule module;
    for (auto& text : module.strings) {
        const auto length = in.get<uint32_t>();
        if (length == 0xffffffff) continue;
        const Bytes raw = in.take(length);
        if (!in.ok()) { error = "truncated strings"; return std::nullopt; }
        if (ByteReader::text(raw) != missing_string) text = ByteReader::text(raw);
    }
    std::vector<Instruction> code;
    for (int i = 0; i < 64; ++i) {
        const auto used = in.get<uint32_t>();
        const auto count = used ? in.get<uint32_t>() : 0;
        const Bytes raw = in.take(size_t{count} * 2);
        if (!in.ok()) { error = "truncated procedures"; return std::nullopt; }
        if (!used) continue;
        auto& words = module.procedures[i];
        words.resize(count);
        if (count) std::memcpy(words.data(), raw.data(), raw.size());
        if (!decode_procedure(words, code, error)) { error = std::format("procedure {}: {}", i, error); return std::nullopt; }
    }
    if (in.left()) { error = std::format("{} bytes after the last procedure", in.left()); return std::nullopt; }
    return module;
}

std::optional<ScriptModule> compile_script(std::string text, std::string name, IncludeLoader include, std::vector<std::string>& unknown,
                                           std::string& error) {
    return Compiler(std::move(text), std::move(name), std::move(include), unknown).run(error);
}

std::string variable_name(int n) {
    const auto range = [n](int first, int count) { return n >= first && n < first + count; };
    if (range(20000, 100)) return std::format("L{}", n - 20000);
    if (range(20100, 10)) return std::format("P{}", n - 20100);
    if (n == 20150) return "NumParams";
    if (range(20400, 50)) return std::string(pick(joystick, n - 20400));
    if (range(20450, 50)) return std::string(pick(mouse, n - 20450));
    if (range(21000, 500)) return std::format("G{}", n - 21000);
    if (range(22100, 3)) return std::format("Dest{}", "XYZ"[n - 22100]);
    if (range(23100, 3)) return std::format("TgtDest{}", "XYZ"[n - 23100]);
    if (range(22000, 100)) return std::string(pick(object_fields, n - 22000));
    if (range(23200, 100)) return std::string(pick(screen_fields, n - 23200));
    if (range(23000, 100)) {
        const auto field = pick(object_fields, n - 23000);
        return field.empty() ? std::string{} : "Tgt" + std::string(field);
    }
    if (range(24000, 100)) return std::string(pick(target_state, n - 24000));
    return {};
}

std::string list_script(const ScriptModule& module, const ScriptNames& names) { return Lister(module, names).run(); }

std::vector<ScriptReference> script_references(const ScriptModule& module) {
    std::vector<ScriptReference> result;
    std::vector<Instruction> code;
    std::string error;
    for (const auto& [number, words] : module.procedures) {
        if (!decode_procedure(words, code, error)) continue;
        for (const Instruction& i : code) {
            const auto add = [&](ScriptReference::Kind kind, size_t argument) {
                if (argument >= i.args.size() || i.args[argument] >= variables_start) return; // chosen while the game runs
                const size_t index = i.args[argument];
                if (index < module.strings.size() && module.strings[index]) result.push_back({kind, *module.strings[index], number, i.line});
            };
            switch (i.op) {
            case op_newlevel: add(ScriptReference::Kind::level, 0); break;
            case op_playmovie: add(ScriptReference::Kind::movie, 0); break;
            case op_playratedmovie: // one of the two, depending on the violence setting
                add(ScriptReference::Kind::movie, 0);
                add(ScriptReference::Kind::movie, 1);
                break;
            case op_loadsound: case op_loadvoice: add(ScriptReference::Kind::sound, 2); break;
            case op_loadbmp: add(ScriptReference::Kind::picture, 2); break;
            default: break;
            }
        }
    }
    return result;
}
} // namespace ijh::formats
