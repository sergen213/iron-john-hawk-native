#include "port/media.h"

namespace ijh::port {
std::span<const Function> media() {
    static const std::vector<Function> all = [] {
        std::vector<Function> v;
        for (const auto& part : {medium::start_functions(), medium::sound_functions(), medium::music_functions(), medium::film_functions(), medium::keyboard_functions(), medium::store_functions()})
            v.insert(v.end(), part.begin(), part.end());
        return v;
    }();
    return all;
}
} // namespace ijh::port
