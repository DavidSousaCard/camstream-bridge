/* CamStream Bridge — canvas GPU D3D11 + shader HLSL proprio.
 *
 * Pipeline: textura NV12 do decoder (SRV Y + SRV UV) -> pixel
 * shader (letterbox via UV transform, amostragem BT.709 limited
 * sem conversao de range: valores passam crus) -> render target
 * NV12 1920x1080 -> staging -> copia de planos p/ RAM.
 *
 * NOTA DE BANCADA: este caminho so compila/roda no Windows com
 * FFmpeg D3D11VA; a validacao real (color bars, rotacao) e a
 * bancada do David. O fallback software cobre o resto.
 */
#if defined(_WIN32)
#include "d3d11-canvas.hpp"

/* d3d11.h ANTES do FFmpeg: hwcontext_d3d11va.h inclui d3d11.h,
 * e se isso acontecer dentro do extern "C" o MSVC rejeita os
 * operadores ==/!= do header (erro C2733, visto no CI). */
#define WIN32_LEAN_AND_MEAN
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext_d3d11va.h>
}

#include <cstring>

using Microsoft::WRL::ComPtr;

namespace bridge {
namespace {

// Vertex fullscreen + pixel com transform de letterbox.
// cbuffer: scale/offset UV (retangulo da fonte no canvas).
const char *kShader = R"HLSL(
cbuffer Transform : register(b0) {
	float2 uvScale;
	float2 uvOffset;
};
Texture2D<float> texY : register(t0);
Texture2D<float2> texUV : register(t1);
SamplerState samp : register(s0);
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut VSMain(uint id : SV_VertexID) {
	VSOut o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
// Saida Y (R8): fora do retangulo = preto limited (16/255).
float PSY(VSOut i) : SV_Target {
	float2 uv = i.uv * uvScale + uvOffset;
	if (any(uv < 0) || any(uv > 1))
		return 16.0 / 255.0;
	return texY.Sample(samp, uv);
}
// Saida UV (R8G8): fora = neutro (128/255).
float2 PSUV(VSOut i) : SV_Target {
	float2 uv = i.uv * uvScale + uvOffset;
	if (any(uv < 0) || any(uv > 1))
		return float2(128.0 / 255.0, 128.0 / 255.0);
	return texUV.Sample(samp, uv);
}
)HLSL";

struct Transform {
	float uvScale[2];
	float uvOffset[2];
};

} // namespace

struct D3d11Canvas::Impl {
	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	ComPtr<ID3D11VertexShader> vs;
	ComPtr<ID3D11PixelShader> psY;
	ComPtr<ID3D11PixelShader> psUV;
	ComPtr<ID3D11Buffer> cbuffer;
	ComPtr<ID3D11SamplerState> sampler;
	ComPtr<ID3D11Texture2D> targetY;
	ComPtr<ID3D11Texture2D> targetUV;
	ComPtr<ID3D11RenderTargetView> rtvY;
	ComPtr<ID3D11RenderTargetView> rtvUV;
	ComPtr<ID3D11Texture2D> stagingY;
	ComPtr<ID3D11Texture2D> stagingUV;
	bool ready = false;

	bool init(ID3D11Device *dev)
	{
		if (ready && device.Get() == dev)
			return true;
		device = dev;
		device->GetImmediateContext(&context);
		auto compile = [](const char *entry, const char *profile,
				  ComPtr<ID3DBlob> &blob) {
			return SUCCEEDED(D3DCompile(
				kShader, std::strlen(kShader), nullptr,
				nullptr, nullptr, entry, profile, 0, 0,
				&blob, nullptr));
		};
		ComPtr<ID3DBlob> blob;
		if (!compile("VSMain", "vs_5_0", blob) ||
		    FAILED(device->CreateVertexShader(
			    blob->GetBufferPointer(), blob->GetBufferSize(),
			    nullptr, &vs)))
			return false;
		if (!compile("PSY", "ps_5_0", blob) ||
		    FAILED(device->CreatePixelShader(
			    blob->GetBufferPointer(), blob->GetBufferSize(),
			    nullptr, &psY)))
			return false;
		if (!compile("PSUV", "ps_5_0", blob) ||
		    FAILED(device->CreatePixelShader(
			    blob->GetBufferPointer(), blob->GetBufferSize(),
			    nullptr, &psUV)))
			return false;
		D3D11_BUFFER_DESC bd{};
		bd.ByteWidth = sizeof(Transform);
		bd.Usage = D3D11_USAGE_DYNAMIC;
		bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(device->CreateBuffer(&bd, nullptr, &cbuffer)))
			return false;
		D3D11_SAMPLER_DESC sd{};
		sd.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
		sd.AddressU = sd.AddressV = sd.AddressW =
			D3D11_TEXTURE_ADDRESS_CLAMP;
		if (FAILED(device->CreateSamplerState(&sd, &sampler)))
			return false;
		auto makeTarget = [&](int w, int h, DXGI_FORMAT fmt,
				      ComPtr<ID3D11Texture2D> &tex,
				      ComPtr<ID3D11RenderTargetView> &rtv,
				      ComPtr<ID3D11Texture2D> &staging) {
			D3D11_TEXTURE2D_DESC td{};
			td.Width = w;
			td.Height = h;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = fmt;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_RENDER_TARGET;
			if (FAILED(device->CreateTexture2D(&td, nullptr, &tex)))
				return false;
			if (FAILED(device->CreateRenderTargetView(
				    tex.Get(), nullptr, &rtv)))
				return false;
			td.Usage = D3D11_USAGE_STAGING;
			td.BindFlags = 0;
			td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			return SUCCEEDED(
				device->CreateTexture2D(&td, nullptr, &staging));
		};
		if (!makeTarget(kCanvasW, kCanvasH, DXGI_FORMAT_R8_UNORM,
				targetY, rtvY, stagingY))
			return false;
		if (!makeTarget(kCanvasW / 2, kCanvasH / 2,
				DXGI_FORMAT_R8G8_UNORM, targetUV, rtvUV,
				stagingUV))
			return false;
		ready = true;
		return true;
	}
};

D3d11Canvas::D3d11Canvas() : impl_(new Impl()) {}
D3d11Canvas::~D3d11Canvas() { delete impl_; }

bool D3d11Canvas::render(AVFrame *hwFrame, Nv12Frame &out)
{
	if (!hwFrame || hwFrame->format != AV_PIX_FMT_D3D11)
		return false;
	auto *surface = reinterpret_cast<ID3D11Texture2D *>(hwFrame->data[0]);
	const int index = static_cast<int>(
		reinterpret_cast<std::intptr_t>(hwFrame->data[1]));
	if (!surface)
		return false;
	ComPtr<ID3D11Device> device;
	surface->GetDevice(&device);
	if (!impl_->init(device.Get()))
		return false;
	auto *ctx = impl_->context.Get();

	// SRVs dos planos da textura NV12 do decoder.
	D3D11_TEXTURE2D_DESC srcDesc{};
	surface->GetDesc(&srcDesc);
	auto makeSrv = [&](DXGI_FORMAT fmt, int plane,
			   ComPtr<ID3D11ShaderResourceView> &srv) {
		D3D11_SHADER_RESOURCE_VIEW_DESC d{};
		d.Format = fmt;
		d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
		d.Texture2DArray.MostDetailedMip = 0;
		d.Texture2DArray.MipLevels = 1;
		d.Texture2DArray.FirstArraySlice = index;
		d.Texture2DArray.ArraySize = 1;
		// Plano via formato tipado: Y=R8, UV=R8G8 no mesmo
		// recurso NV12 (views por plano exigem o formato do
		// plano; se o driver recusar, caller cai p/ software).
		(void)plane;
		return SUCCEEDED(impl_->device->CreateShaderResourceView(
			surface, &d, &srv));
	};
	ComPtr<ID3D11ShaderResourceView> srvY, srvUV;
	if (!makeSrv(DXGI_FORMAT_R8_UNORM, 0, srvY) ||
	    !makeSrv(DXGI_FORMAT_R8G8_UNORM, 1, srvUV))
		return false;

	// Transform de letterbox: uv do canvas -> uv da fonte.
	const Rect r = letterboxRect(hwFrame->width, hwFrame->height);
	Transform t;
	t.uvScale[0] = static_cast<float>(kCanvasW) / r.w;
	t.uvScale[1] = static_cast<float>(kCanvasH) / r.h;
	t.uvOffset[0] = -static_cast<float>(r.x) / r.w;
	t.uvOffset[1] = -static_cast<float>(r.y) / r.h;
	D3D11_MAPPED_SUBRESOURCE mapped{};
	if (FAILED(ctx->Map(impl_->cbuffer.Get(), 0,
			    D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
		return false;
	std::memcpy(mapped.pData, &t, sizeof(t));
	ctx->Unmap(impl_->cbuffer.Get(), 0);

	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx->VSSetShader(impl_->vs.Get(), nullptr, 0);
	ctx->PSSetConstantBuffers(0, 1, impl_->cbuffer.GetAddressOf());
	ctx->PSSetSamplers(0, 1, impl_->sampler.GetAddressOf());

	auto pass = [&](ID3D11PixelShader *ps,
			ID3D11ShaderResourceView *srv,
			ID3D11RenderTargetView *rtv, int w, int h) {
		D3D11_VIEWPORT vp{0, 0, static_cast<float>(w),
				  static_cast<float>(h), 0, 1};
		ctx->RSSetViewports(1, &vp);
		ctx->OMSetRenderTargets(1, &rtv, nullptr);
		ctx->PSSetShader(ps, nullptr, 0);
		ctx->PSSetShaderResources(0, 1, &srv);
		ctx->Draw(3, 0);
		ID3D11ShaderResourceView *nullSrv = nullptr;
		ctx->PSSetShaderResources(0, 1, &nullSrv);
	};
	pass(impl_->psY.Get(), srvY.Get(), impl_->rtvY.Get(), kCanvasW,
	     kCanvasH);
	pass(impl_->psUV.Get(), srvUV.Get(), impl_->rtvUV.Get(),
	     kCanvasW / 2, kCanvasH / 2);

	ctx->CopyResource(impl_->stagingY.Get(), impl_->targetY.Get());
	ctx->CopyResource(impl_->stagingUV.Get(), impl_->targetUV.Get());

	// Readback respeitando RowPitch (pode ser > largura).
	out.allocate();
	auto readback = [&](ID3D11Texture2D *staging, std::uint8_t *dst,
			    int width, int height) {
		D3D11_MAPPED_SUBRESOURCE m{};
		if (FAILED(ctx->Map(staging, 0, D3D11_MAP_READ, 0, &m)))
			return false;
		for (int row = 0; row < height; row++)
			std::memcpy(dst + static_cast<std::size_t>(row) * width,
				    static_cast<const std::uint8_t *>(m.pData) +
					    static_cast<std::size_t>(row) *
						    m.RowPitch,
				    width);
		ctx->Unmap(staging, 0);
		return true;
	};
	// UV do canvas: linhas de kCanvasW bytes (pares intercalados),
	// altura kCanvasH/2 — a textura R8G8 tem metade da largura em
	// texels, o dobro em bytes por linha.
	return readback(impl_->stagingY.Get(), out.yPlane(), kCanvasW,
			kCanvasH) &&
	       readback(impl_->stagingUV.Get(), out.uvPlane(), kCanvasW,
			kCanvasH / 2);
}

} // namespace bridge
#endif
