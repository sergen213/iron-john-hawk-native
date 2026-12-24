#define KERNELS kernels_base
#include "enhance/kernels.inc"

namespace ijh::enhance {
const Kernels& kernels() {
    static const bool wide = __builtin_cpu_supports("avx2");
    return wide ? kernels_avx2 : kernels_base;
}
} // namespace ijh::enhance
