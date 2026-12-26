#include "port/levels.h"

namespace ijh::port {
Functions levels() {
    using namespace level;
    static const std::vector<Listed> all = [] {
        std::vector<Listed> list;
        for (const auto part : {folder_functions(), reader_functions(), geometry_functions(), world_functions(), script_functions(), state_functions(), save_functions(), play_functions()})
            list.insert(list.end(), part.begin(), part.end());
        return list;
    }();
    return all;
}
} // namespace ijh::port
