#include "raw/color_temperature.h"

#include <algorithm>
#include <cmath>

namespace lightspot {

std::array<double, 2> planckianXy(double kelvin) {
  const double T = std::clamp(kelvin, 1667.0, 25000.0);
  const double T2 = T * T, T3 = T2 * T;
  double x;
  if (T <= 4000.0) x = -0.2661239e9 / T3 - 0.2343589e6 / T2 + 0.8776956e3 / T + 0.179910;
  else x = -3.0258469e9 / T3 + 2.1070379e6 / T2 + 0.2226347e3 / T + 0.240390;
  const double x2 = x * x, x3 = x2 * x;
  double y;
  if (T <= 2222.0) y = -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683;
  else if (T <= 4000.0) y = -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867;
  else y = 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
  return {x, y};
}

std::array<double, 3> linearSrgbOfXy(double x, double y) {
  const double X = x / y, Y = 1.0, Z = (1.0 - x - y) / y;
  return {3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z,
          -0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z,
          0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z};
}

double kelvinFromXy(double x, double y) {
  const double n = (x - 0.3320) / (0.1858 - y);
  return 449.0 * n * n * n + 3525.0 * n * n + 6823.3 * n + 5520.33;
}

}  // namespace lightspot
