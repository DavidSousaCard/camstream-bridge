#pragma once
#include "bridge/canvas.hpp"

namespace bridge {
// Arte placeholder decodificada (cache) + spinner animado
// identico ao CamStream Link: 12 bolinhas laranja abaixo do
// STANDBY, 1 volta/s. nowMs = relogio monotonico em ms.
Nv12Frame makePlaceholderArt(long long nowMs);
} // namespace bridge
