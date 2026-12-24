#pragma once
// The inner loops, compiled twice (kernels_base.cpp, kernels_avx2.cpp) from kernels.inc. Both give the same bits: no fused
// multiplication, no reordering. Everything works on rows of floats, one row per colour channel, values 0 to 1.
namespace ijh::enhance {
struct Row3 { const float* c[3]; };
struct Out3 { float* c[3]; };

struct Kernels {
    // One row of EASU at the phase (fx, fy) between the source pixels x and x + 1. rows[0..3] are the source rows y - 1 to y + 2,
    // luma[0..3] the same rows as 2 * luma. Reads x - 1 to x + 2.
    void (*easu)(const Row3 rows[4], const float* const luma[4], int n, float fx, float fy, Out3 out);
    void (*luma)(Row3 in, int n, float* out);
    // RCAS, limited to the values around the pixel. Reads x - 1 to x + 1 of `middle`.
    void (*rcas)(Row3 above, Row3 middle, Row3 below, int n, float sharpness, Out3 out);
    // Weighted sum of six inputs, limited to the range of the two in the middle.
    void (*lanczos)(const float* const in[6], const float weight[6], int n, float* out);
    // Adds the neighbour to the sum where it differs by less than `limit` in every channel and has weight.
    void (*sigma_tap)(Row3 centre, Row3 neighbour, const float* weight, int n, float limit, Out3 sum, float* total);
    // Moves the centre towards sum / total: no channel by more than `tint`, brightness by no more than `shade`.
    void (*sigma_end)(Row3 centre, Row3 sum, const float* total, int n, float shade, float tint, Out3 out);
    void (*weighted)(const float* const* in, const float* weight, int taps, int n, float* out);
    // Coverage of a contour field: 0.5 + field / |gradient|, the gradient per output pixel from the rows around.
    void (*coverage)(const float* above, const float* middle, const float* below, int n, float width, float* out);
};
const Kernels& kernels(); // for this processor
extern const Kernels kernels_base, kernels_avx2;
} // namespace ijh::enhance
