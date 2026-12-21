// Correlated colour temperature <-> chromaticity, and the sRGB coordinates of a
// black-body illuminant. Used to turn a temperature/tint slider into camera
// white-balance multipliers.
#pragma once

#include <array>

namespace lightspot {

// CIE 1931 xy of a Planckian radiator (Kim et al. cubic-spline fit, 1667-25000 K; clamped outside).
std::array<double, 2> planckianXy(double kelvin);

// Linear-sRGB coordinates (no chromatic adaptation) of an illuminant of the given xy with Y = 1.
std::array<double, 3> linearSrgbOfXy(double x, double y);

// McCamy's approximation; accurate to a few kelvin near the Planckian locus.
double kelvinFromXy(double x, double y);

}  // namespace lightspot
