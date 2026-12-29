/* CamStream Bridge — canvas GPU D3D11 (Windows).
 * Shader HLSL proprio: escala/letterbox BT.709 limited
 * deterministico em Intel/AMD/NVIDIA (sem quirks do
 * ID3D11VideoProcessor). So compila no Windows. */
#pragma once
#if defined(_WIN32)
#include <bridge/canvas.hpp>

struct AVFrame;

namespace bridge {

class D3d11Canvas {
public:
	D3d11Canvas();
	~D3d11Canvas();
	// AVFrame D3D11VA (NV12) -> canvas 1920x1080 contiguo.
	// Copia planos Y/UV da staging respeitando RowPitch e a
	// altura alinhada (1088 vs 1080).
	bool render(AVFrame *hwFrame, Nv12Frame &out);

private:
	struct Impl;
	Impl *impl_ = nullptr;
};

} // namespace bridge
#endif
