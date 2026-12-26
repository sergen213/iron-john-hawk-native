#include "port/media_calls.h"
#include <algorithm>
#include <cstring>
#include "port/media_trial.h"
#include "port/script_engine.h"

namespace ijh::port::medium {
using namespace guest;
uint32_t call(addr function, const Registers& r, std::initializer_list<uint32_t> stack) {
    if constexpr (kReference) if (trial::on_paper()) return trial::ask(function, r, stack);
    return guest::call_with(function, r, stack);
}
#ifdef IJH_REFERENCE
uint32_t imported(addr entry, std::initializer_list<uint32_t> arguments) {
    return trial::on_paper() ? trial::ask_library(entry, arguments) : guest::call(ref<addr>(entry), arguments);
}
#endif
addr take_memory(uint32_t bytes) { return call(0x40b898, {.eax = bytes}); }
void give_back(addr& memory) { // through a cell of the guest, because the address may be a variable of ours
    const engine::Shared<addr> cell(memory);
    call(0x40b8f8, {.eax = cell.at()});
    memory = *cell;
}
void give_up(std::string_view why) {
    const engine::Scratch format(4), text(uint32_t(why.size()) + 1);
    std::strcpy(ptr<char>(format.at()), "%s");
    std::ranges::copy(why, ptr<char>(text.at()));
    ptr<char>(text.at())[why.size()] = 0;
    call(0x406a7c, {}, {format.at(), text.at()});
}
} // namespace ijh::port::medium
