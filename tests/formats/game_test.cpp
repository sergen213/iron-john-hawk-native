// Checks against the user's own copy of the game. Skipped without IJH_GAME_DIR.
#include "builders.h"
#include <cstdlib>
#include <format>
#include <utility>

using namespace ijh::formats;
namespace {
class Game : public testing::Test {
protected:
    void SetUp() override {
        const char* folder = std::getenv("IJH_GAME_DIR");
        if (!folder) GTEST_SKIP() << "IJH_GAME_DIR is not set";
        std::string error;
        files = GameFiles::open(folder, error);
        ASSERT_TRUE(files) << error;
    }
    std::optional<GameFiles> files;
};

TEST_F(Game, EveryResourceIsUnderstood) {
    std::vector<std::string> notes;
    for (const Resource& resource : list_resources(*files)) {
        const auto error = check_resource(*files, resource, notes);
        EXPECT_FALSE(error) << resource.path << ": " << error.value_or("");
    }
}

TEST_F(Game, ListingsCompileToTheOriginalCode) {
    constexpr std::string_view comparisons = "#define < 1\n#define > 2\n#define == 3\n#define != 4\n#define <= 5\n#define >= 6\n";
    const ScriptNames names = load_script_names(*files);
    int count = 0;
    for (const Resource& resource : list_resources(*files)) {
        if (resource.type != ResourceType::script) continue;
        SCOPED_TRACE(resource.path);
        std::string error;
        const auto module = load_script(*files, resource.path, error);
        ASSERT_TRUE(module) << error;
        std::string text(comparisons);
        for (const auto& [value, name] : names.variables) text += std::format("#define {} {}\n", name, value);
        std::vector<std::string> unknown;
        const auto again = compile_script(text + list_script(*module, names), resource.path, {}, unknown, error);
        ASSERT_TRUE(again) << error;
        EXPECT_TRUE(unknown.empty()) << unknown.front();
        ASSERT_EQ(again->procedures.size(), module->procedures.size());
        std::vector<Instruction> code, code_again;
        for (const auto& [number, words] : module->procedures) {
            ASSERT_TRUE(decode_procedure(words, code, error));
            ASSERT_TRUE(decode_procedure(again->procedures.at(number), code_again, error));
            ASSERT_EQ(code.size(), code_again.size()) << "procedure " << number;
            for (size_t i = 0; i < code.size(); ++i)
                ASSERT_TRUE(code[i].op == code_again[i].op && std::ranges::equal(code[i].args, code_again[i].args)) << "procedure " << number << " line " << code[i].line;
        }
        ++count;
    }
    EXPECT_GT(count, 0);
}

TEST_F(Game, SavedMapsHaveTheComputedCameraEdges) {
    int count = 0;
    for (const Resource& resource : list_resources(*files)) {
        if (resource.type != ResourceType::level_state) continue;
        std::string error;
        const auto state = parse_level_state(files->read(resource.path).value_or(Bytes{}), error);
        ASSERT_TRUE(state) << error;
        for (size_t i = 0; i < state->maps.size(); ++i) {
            const auto edges = map_edges(state->maps[i]);
            ASSERT_EQ(edges.size(), state->edges[i].size()) << resource.path;
            for (size_t n = 0; n < edges.size(); ++n) {
                const MapEdge &a = edges[n], &b = state->edges[i][n];
                EXPECT_TRUE(a.side == b.side && a.from == b.from && a.to == b.to && a.at == b.at) << resource.path << " edge " << n;
            }
            ++count;
        }
    }
    if (!count) GTEST_SKIP() << "this copy has no saved games";
}

TEST_F(Game, LevelsAreConnected) {
    const auto levels = find_levels(*files);
    std::vector<std::string> open = {"levels\\1beach\\beach\\level.txt"};
    std::map<std::string, bool> reached;
    while (!open.empty()) {
        const std::string path = open.back();
        open.pop_back();
        if (std::exchange(reached[path], true)) continue;
        std::string error;
        const auto level = load_level(*files, path, error);
        ASSERT_TRUE(level) << error;
        std::vector<std::string> problems;
        EXPECT_FALSE(compose_map(*files, level->level, problems).rgba.empty());
        EXPECT_TRUE(problems.empty()) << problems.front();
        for (const LevelExit& exit : level->exits) open.push_back(exit.level);
    }
    EXPECT_EQ(reached.size(), levels.size());
}
} // namespace
