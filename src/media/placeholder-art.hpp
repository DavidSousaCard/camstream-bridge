#pragma once
#include "bridge/canvas.hpp"

namespace bridge {
// Arte placeholder decodificada (cache) + spinner animado (12 bolinhas, 1 volta/s)
// abaixo do badge em (960, 765).
// noSignal=false: slate STANDBY (#E89611) + spinner tungstênio.
// noSignal=true:  slate NO SIGNAL (#E5352B) + spinner vermelho (queda em transmissao).
Nv12Frame makePlaceholderArt(long long nowMs, bool noSignal = false);
} // namespace bridge
