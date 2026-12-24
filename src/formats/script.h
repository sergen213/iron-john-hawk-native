#pragma once
#include "formats/tokens.h"
#include <array>
#include <map>

namespace ijh::formats {
// A script module: up to 256 strings and 64 procedures. A procedure is a list of 16-bit words, instruction after instruction:
// source line, operation, then the arguments. Operations with a variable number of arguments store that number first.
struct ScriptModule {
    std::array<std::optional<std::string>, 256> strings;
    std::map<int, std::vector<uint16_t>> procedures;
};

struct Operation { std::string_view name; int min_args, max_args; };
constexpr int operation_count = 196;
const Operation& operation(int number); // 0 to operation_count - 1
enum : uint8_t { op_if = 0, op_jump = 1, op_goto = 2, op_globalproc = 25, op_event = 26, op_tgtevent = 27, op_objevent = 28, op_loadbmp = 80, op_loadsound = 102, op_loadvoice = 103, op_setcdtrack = 115, op_newlevel = 158,
    op_playmovie = 166, op_playratedmovie = 167 };

struct Instruction {
    size_t position = 0; // word index in the procedure, the unit of jump targets
    int line = 0;        // in the source file
    uint8_t op = 0;
    std::span<const uint16_t> args; // into the procedure
};
bool decode_procedure(std::span<const uint16_t> words, std::vector<Instruction>&, std::string& error);

// Compiled module, the .X files that the game runs.
std::optional<ScriptModule> parse_script(Bytes, std::string& error);

// Source text. Names that no #define explains are collected in `unknown` and count as 0, so that a file can be read even if one of
// its include files is not on the disc.
std::optional<ScriptModule> compile_script(std::string text, std::string name, IncludeLoader, std::vector<std::string>& unknown,
                                           std::string& error);

// Arguments below 20000 are plain numbers. Larger ones name a variable, given here in the language of the scripts: L0-L99 (object),
// P0-P9 (parameter), G0-G499 (game wide), and fields of the object or its target. Empty for plain numbers.
std::string variable_name(int argument);

// Names for a listing. Without a name the numbers are printed.
struct ScriptNames {
    std::map<int, std::string> variables, events, global_procedures;
};
// The module as source text with IF, ELSE, WHILE and labels, which compile_script turns into the same instructions again.
std::string list_script(const ScriptModule&, const ScriptNames& = {});

// Files and levels that a module names in its instructions. Texts with a % are patterns that the script fills in.
struct ScriptReference {
    enum class Kind : uint8_t { level, movie, sound, picture };
    Kind kind;
    std::string path; // as the script gives it; movies are in the folder VIDEOS
    int procedure = 0, line = 0;
};
std::vector<ScriptReference> script_references(const ScriptModule&);
} // namespace ijh::formats
