// iaus/Curves.cpp -- the curve library's constructors (the contract and Eval: kernel/KTypes.h, kernel/KScore.h). PURE: no engine header is used here.
#include "iaus/Core.h"

#include <algorithm>
#include <cmath>

namespace MFO::Iaus {

    // Eval (the curve's value) is in kernel/KScore.h (GPU slice G3): one body for the DLL, the CPU sim and the GPU sim.

    Curve Lin(float m, float b, float floor) { Curve c; c.kind = CurveKind::Lin; c.a = m; c.b = b; c.floor = floor; return c; }
    Curve Pow(float k, float floor) { Curve c; c.kind = CurveKind::Pow; c.a = k; c.floor = floor; return c; }
    Curve Logi(float k, float x0, float floor) { Curve c; c.kind = CurveKind::Logi; c.a = k; c.b = x0; c.floor = floor; return c; }
    Curve Inv(float k, float floor) { Curve c; c.kind = CurveKind::Inv; c.a = k; c.floor = floor; return c; }
    Curve Bin(float lo, float hi) { Curve c; c.kind = CurveKind::Bin; c.a = lo; c.b = hi; return c; }

    Curve Piece(std::span<const std::array<float, 2>> pts) {
        Curve c;
        c.kind = CurveKind::Piece;
        const std::size_t n = (std::min)(pts.size(), std::size(c.px));
        for (std::size_t i = 0; i < n; ++i) { c.px[i] = pts[i][0]; c.py[i] = pts[i][1]; }
        c.np = static_cast<std::uint8_t>(n);
        return c;
    }

    Curve VetoAbove(Curve c, float t) { c.zeroAbove = t; return c; }
    Curve VetoBelow(Curve c, float t) { c.zeroBelow = t; return c; }

}
