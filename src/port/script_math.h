#pragma once
// Trigonometry of the x87 as the original uses it. Its results keep 64 bits until the next operation rounds to 53, so each function here includes that
// operation: the library's sin() followed by a product differs in the last bit.
#include <cmath>
#include <cstdint>

namespace ijh::port::x87 {
constexpr uint16_t kRoundTo53 = 0x27f;
#define IJH_X87(CODE, ...) \
    double result; uint16_t before; const uint16_t rounding = kRoundTo53; \
    asm volatile("fnstcw %[before]\n fldcw %[rounding]\n" CODE "\n fstpl %[result]\n fldcw %[before]" \
        : [result] "=m"(result), [before] "=m"(before) : [rounding] "m"(rounding), __VA_ARGS__ \
        : "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)", "cc"); \
    return result
inline double sine_times(double angle, double factor) { IJH_X87("fldl %[angle]\n fsin\n fmull %[factor]", [angle] "m"(angle), [factor] "m"(factor)); }
inline double cosine_times(double angle, double factor) { IJH_X87("fldl %[angle]\n fcos\n fmull %[factor]", [angle] "m"(angle), [factor] "m"(factor)); }
inline double by_sine(double value, double angle) { IJH_X87("fldl %[angle]\n fsin\n fdivrl %[value]", [angle] "m"(angle), [value] "m"(value)); }
inline double by_cosine(double value, double angle) { IJH_X87("fldl %[angle]\n fcos\n fdivrl %[value]", [angle] "m"(angle), [value] "m"(value)); }
inline double square_of_cosine(double angle) { IJH_X87("fldl %[angle]\n fcos\n fmul %%st(0), %%st", [angle] "m"(angle)); }
inline double atan2_times(double y, double x, double factor) {
    IJH_X87("fldl %[y]\n fldl %[x]\n fpatan\n fmull %[factor]", [y] "m"(y), [x] "m"(x), [factor] "m"(factor));
}
inline double atan2_plus(double y, double x, double more) {
    IJH_X87("fldl %[y]\n fldl %[x]\n fpatan\n faddl %[more]", [y] "m"(y), [x] "m"(x), [more] "m"(more));
}
inline double acos_of_positive(double x) {
    if (x == 1) return 0;
    const double y = std::sqrt(1 - x * x);
    static constexpr double right_angle = 1.5707963267948966;
    IJH_X87("fldl %[right_angle]\n fldl %[x]\n fldl %[y]\n fpatan\n fsubrp %%st, %%st(1)", [right_angle] "m"(right_angle), [x] "m"(x), [y] "m"(y));
}
#undef IJH_X87
} // namespace ijh::port::x87
