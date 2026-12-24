#include "builders.h"

using namespace ijh::formats;
namespace {
constexpr std::string_view source = R"(#define == 3
#define L0 20000
STRING 1 "levels\2\level.txt"
STRING 2 "kid.smk"
STRING 3 "sound\a.wav"
PROC 5
  LoadSound L0 L0 3 7
  While L0 == 1
    If L0 3 -1
      Dec L0
    Else
      If L0 1 5
        Goto Out
      End
    End
  End
  NewLevel 1
  PlayMovie 2
  PlayMovie L0
Out:
  Exit
ENDPROC
)";

std::vector<std::vector<uint16_t>> code_of(const ScriptModule& module) { // without line numbers
    std::vector<std::vector<uint16_t>> result;
    std::vector<Instruction> code;
    std::string error;
    for (const auto& [number, words] : module.procedures) {
        EXPECT_TRUE(decode_procedure(words, code, error)) << error;
        for (const Instruction& i : code) {
            result.push_back({i.op});
            result.back().insert(result.back().end(), i.args.begin(), i.args.end());
        }
    }
    return result;
}

ScriptModule compile(std::string_view text) {
    std::vector<std::string> unknown;
    std::string error;
    auto module = compile_script(std::string(text), "test.scr", {}, unknown, error);
    EXPECT_TRUE(module) << error;
    EXPECT_TRUE(unknown.empty());
    return module.value_or(ScriptModule{});
}

TEST(Script, CompilesBlocksToJumps) {
    const auto module = compile(source);
    ASSERT_TRUE(module.procedures.contains(5));
    EXPECT_EQ(code_of(module), (std::vector<std::vector<uint16_t>>{
                                   {102, 20000, 20000, 3, 7},
                                   {0, 20000, 3, 1, 37},     // WHILE, out behind the loop
                                   {0, 20000, 3, 0xffff, 25},
                                   {9, 20000},
                                   {1, 34},                  // over the ELSE part
                                   {0, 20000, 1, 5, 34},
                                   {2, 47},
                                   {1, 7},                   // back to the WHILE
                                   {158, 1},
                                   {166, 2},
                                   {166, 20000},
                                   {3}}));
}

TEST(Script, ListingCompilesToTheSameCode) {
    const auto module = compile(source);
    ScriptNames names;
    names.variables[20000] = "Speed";
    const auto listing = list_script(module, names);
    EXPECT_NE(listing.find("WHILE Speed == 1"), std::string::npos) << listing;
    EXPECT_NE(listing.find("ELSE"), std::string::npos) << listing;
    const auto again = compile("#define == 3\n#define < 1\n" + listing);
    EXPECT_EQ(code_of(again), code_of(module)) << listing;
    EXPECT_EQ(again.strings, module.strings);
}

TEST(Script, CompiledFileKeepsStringsAndProcedures) {
    const auto module = compile(source);
    auto data = build::script_x(module);
    std::string error;
    const auto read = parse_script(data, error);
    ASSERT_TRUE(read) << error;
    EXPECT_EQ(read->strings, module.strings);
    EXPECT_EQ(read->procedures, module.procedures);
    data.push_back(0);
    EXPECT_FALSE(parse_script(data, error));
}

TEST(Script, FindsReferencesThatAreFixed) {
    const auto refs = script_references(compile(source));
    ASSERT_EQ(refs.size(), 3u); // the movie in L0 is only known while the game runs
    EXPECT_EQ(refs[0].path, "sound\\a.wav");
    EXPECT_EQ(refs[1].kind, ScriptReference::Kind::level);
    EXPECT_EQ(refs[1].line, 17);
    EXPECT_EQ(refs[2].path, "kid.smk");
}

TEST(Script, UnknownNamesAreCollected) {
    std::vector<std::string> unknown;
    std::string error;
    const auto module = compile_script("PROC 0\nMOVE Thing 1\nENDPROC", "a", {}, unknown, error);
    ASSERT_TRUE(module) << error;
    EXPECT_EQ(unknown, std::vector<std::string>{"Thing"});
    EXPECT_FALSE(compile_script("PROC 0\nGOTO Nowhere\nENDPROC", "a", {}, unknown, error));
    EXPECT_NE(error.find("Nowhere"), std::string::npos) << error;
    EXPECT_FALSE(compile_script("PROC 0\nEND\nENDPROC", "a", {}, unknown, error));
}

TEST(Script, VariablesHaveTheNamesOfTheScripts) {
    EXPECT_EQ(variable_name(20009), "L9");
    EXPECT_EQ(variable_name(21154), "G154");
    EXPECT_EQ(variable_name(22002), "Z");
    EXPECT_EQ(variable_name(23000), "TgtX");
    EXPECT_EQ(variable_name(44), "");
    EXPECT_EQ(variable_name(22008), "");
}
} // namespace
