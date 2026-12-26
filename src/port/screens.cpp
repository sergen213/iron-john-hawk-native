#include "port/screens.h"

namespace ijh::port {
Functions screens() {
    static const std::vector<Listed> all = [] {
        using namespace screen;
        std::vector<Listed> v;
        for (const auto list : {canvas_functions(), drawing_functions(), pointer_functions(), dialog_functions(), loading_functions(), start_functions(), file_functions()}) v.insert(v.end(), list.begin(), list.end());
#ifdef IJH_REFERENCE
        effects();
        if (rehearsal::comparing()) for (const Function& f : v) if (f.prove && f.prove != not_compared) rehearsal::check_on_the_way(f);
#endif
        return v;
    }();
    return all;
}
} // namespace ijh::port
