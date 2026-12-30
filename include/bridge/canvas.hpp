/* CamStream Bridge — canvas fixo e copia NV12 (logica pura). */
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace bridge {

inline constexpr int kCanvasW = 1920;
inline constexpr int kCanvasH = 1080;
// BT.709 limited: preto Y=16, neutro UV=128.
inline constexpr std::uint8_t kBlackY = 16;
inline constexpr std::uint8_t kNeutralUV = 128;

struct Rect { int x = 0, y = 0, w = 0, h = 0; };

// Letterbox/pillarbox: maior retangulo com o aspecto da fonte
// dentro do canvas, dimensoes pares (NV12 exige), centralizado.
inline Rect letterboxRect(int srcW, int srcH, int canvasW = kCanvasW,
			  int canvasH = kCanvasH)
{
	if (srcW <= 0 || srcH <= 0)
		return {};
	const double scale = std::min(static_cast<double>(canvasW) / srcW,
				      static_cast<double>(canvasH) / srcH);
	int w = static_cast<int>(srcW * scale) & ~1;
	int h = static_cast<int>(srcH * scale) & ~1;
	w = std::max(2, std::min(w, canvasW & ~1));
	h = std::max(2, std::min(h, canvasH & ~1));
	return {(canvasW - w) / 2 & ~1, (canvasH - h) / 2 & ~1, w, h};
}

// Frame NV12 contiguo do canvas: Y (W*H) + UV intercalado (W*H/2).
struct Nv12Frame {
	int width = kCanvasW;
	int height = kCanvasH;
	std::vector<std::uint8_t> data;
	std::int64_t ptsUs = 0; // linha do tempo do PC

	void allocate(int w = kCanvasW, int h = kCanvasH)
	{
		width = w;
		height = h;
		data.assign(static_cast<std::size_t>(w) * h * 3 / 2, 0);
	}
	std::uint8_t *yPlane() { return data.data(); }
	std::uint8_t *uvPlane()
	{
		return data.data() + static_cast<std::size_t>(width) * height;
	}
	const std::uint8_t *yPlane() const { return data.data(); }
	const std::uint8_t *uvPlane() const
	{
		return data.data() + static_cast<std::size_t>(width) * height;
	}
	void fillBlack()
	{
		std::memset(yPlane(), kBlackY,
			    static_cast<std::size_t>(width) * height);
		std::memset(uvPlane(), kNeutralUV,
			    static_cast<std::size_t>(width) * height / 2);
	}
};

// Copia planos NV12 de origem com stride/altura alinhada proprios
// (ex.: D3D11VA entrega pitch>=largura e UV em pitch*1088 p/ 1080)
// para buffer contiguo largura*altura. Nunca assume pitch==largura
// nem UV logo apos Y visivel: quem chama passa os ponteiros reais.
inline bool copyNv12Planes(const std::uint8_t *srcY, int srcStrideY,
			   const std::uint8_t *srcUV, int srcStrideUV,
			   int width, int height, Nv12Frame &dst)
{
	if (!srcY || !srcUV || width <= 0 || height <= 0 || (height & 1))
		return false;
	if (srcStrideY < width || srcStrideUV < width)
		return false;
	dst.allocate(width, height);
	for (int row = 0; row < height; row++)
		std::memcpy(dst.yPlane() + static_cast<std::size_t>(row) * width,
			    srcY + static_cast<std::size_t>(row) * srcStrideY,
			    width);
	for (int row = 0; row < height / 2; row++)
		std::memcpy(dst.uvPlane() + static_cast<std::size_t>(row) * width,
			    srcUV + static_cast<std::size_t>(row) * srcStrideUV,
			    width);
	return true;
}

// Escala nearest-neighbor NV12 da fonte p/ o retangulo do canvas
// (caminho software; no Windows o shader HLSL faz isso na GPU).
// Qualidade suficiente p/ fallback; nao e o caminho principal.
inline void blitNv12Scaled(const std::uint8_t *srcY, int srcStrideY,
			   const std::uint8_t *srcUV, int srcStrideUV,
			   int srcW, int srcH, Nv12Frame &canvas)
{
	canvas.fillBlack();
	const Rect r = letterboxRect(srcW, srcH, canvas.width, canvas.height);
	if (r.w <= 0)
		return;
	for (int y = 0; y < r.h; y++) {
		const int sy = y * srcH / r.h;
		std::uint8_t *dstRow = canvas.yPlane() +
			static_cast<std::size_t>(r.y + y) * canvas.width + r.x;
		const std::uint8_t *srcRow =
			srcY + static_cast<std::size_t>(sy) * srcStrideY;
		for (int x = 0; x < r.w; x++)
			dstRow[x] = srcRow[x * srcW / r.w];
	}
	for (int y = 0; y < r.h / 2; y++) {
		const int sy = y * (srcH / 2) / (r.h / 2);
		std::uint8_t *dstRow = canvas.uvPlane() +
			static_cast<std::size_t>(r.y / 2 + y) * canvas.width + r.x;
		const std::uint8_t *srcRow =
			srcUV + static_cast<std::size_t>(sy) * srcStrideUV;
		for (int x = 0; x < r.w; x += 2) {
			const int sx = (x * srcW / r.w) & ~1;
			dstRow[x] = srcRow[sx];
			dstRow[x + 1] = srcRow[sx + 1];
		}
	}
}

// Placeholder visivel: barras de cor (sinal de "sem camera",
// inconfundivel com tela preta/freeze).
inline Nv12Frame makePlaceholder()
{
	Nv12Frame f;
	f.allocate();
	// Barras BT.709 limited aproximadas (Y,U,V):
	static constexpr std::uint8_t bars[7][3] = {
		{180, 128, 128}, {162, 44, 142}, {131, 156, 44},
		{112, 72, 58},	 {84, 184, 198}, {65, 100, 212},
		{35, 212, 114},
	};
	for (int y = 0; y < f.height; y++) {
		std::uint8_t *row = f.yPlane() +
				    static_cast<std::size_t>(y) * f.width;
		for (int x = 0; x < f.width; x++)
			row[x] = bars[x * 7 / f.width][0];
	}
	for (int y = 0; y < f.height / 2; y++) {
		std::uint8_t *row = f.uvPlane() +
				    static_cast<std::size_t>(y) * f.width;
		for (int x = 0; x < f.width; x += 2) {
			const auto &b = bars[x * 7 / f.width];
			row[x] = b[1];
			row[x + 1] = b[2];
		}
	}
	return f;
}

} // namespace bridge
