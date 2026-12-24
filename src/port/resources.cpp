#include "port/resources.h"

namespace ijh::port {
std::span<const Function> resources() {
    using namespace resource;
    static const std::vector<Function> all = [] {
        std::vector<Function> list;
        for (const auto part : {memory_functions(), archive_functions(), disc_functions(), file_functions(), picture_functions(),
                                animation_functions(), level_functions(), type_functions()}) list.insert(list.end(), part.begin(), part.end());
        return list;
    }();
    return all;
}
} // namespace ijh::port
