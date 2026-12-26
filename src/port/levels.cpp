#include "port/levels.h"

namespace ijh::port {
std::span<const Function> levels() {
    using namespace level;
    static const std::vector<Function> all = [] {
        std::vector<Function> list;
        for (const auto part : {folder_functions(), reader_functions(), geometry_functions(), world_functions(), script_functions(), state_functions(), save_functions(), play_functions()})
            list.insert(list.end(), part.begin(), part.end());
        return list;
    }();
    return all;
}
} // namespace ijh::port
