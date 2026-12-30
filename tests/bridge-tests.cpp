/* Testes locais da Etapa 2 (sem Windows/NDI runtime/FFmpeg). */
#include <bridge/audio-comp.hpp>
#include <bridge/canvas.hpp>
#include <bridge/pingpong.hpp>
#include "../src/engine/bridge-engine.hpp"
#include "../src/engine/diag-archive.hpp"
#ifdef CAMSTREAM_ENABLE_NDI
#include "../src/outputs/ndi/ndi-output.hpp"
#endif

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

int main()
{
	// Letterbox: paisagem 16:9 enche; retrato pillarbox; 4:3.
	auto r = bridge::letterboxRect(1920, 1080);
	assert(r.x == 0 && r.y == 0 && r.w == 1920 && r.h == 1080);
	r = bridge::letterboxRect(1080, 1920);
	assert(r.h == 1080 && r.w == 606 && r.x > 600);
	r = bridge::letterboxRect(1440, 1080);
	assert(r.h == 1080 && r.w == 1440 && r.x == 240);
	assert(bridge::letterboxRect(0, 0).w == 0);

	// Copia NV12 com stride e altura alinhada 1088 vs 1080:
	// UV comeca em stride*1088, nao stride*1080.
	{
		const int W = 1920, H = 1080, stride = 2048, alignedH = 1088;
		std::vector<std::uint8_t> src(
			static_cast<std::size_t>(stride) * alignedH * 3 / 2, 0xEE);
		auto *srcY = src.data();
		auto *srcUV = src.data() +
			      static_cast<std::size_t>(stride) * alignedH;
		for (int row = 0; row < H; row++)
			std::memset(srcY + static_cast<std::size_t>(row) * stride,
				    row & 0xFF, W);
		for (int row = 0; row < H / 2; row++)
			std::memset(srcUV + static_cast<std::size_t>(row) * stride,
				    0x80, W);
		bridge::Nv12Frame dst;
		assert(bridge::copyNv12Planes(srcY, stride, srcUV, stride, W,
					      H, dst));
		assert(dst.data.size() ==
		       static_cast<std::size_t>(W) * H * 3 / 2);
		assert(dst.yPlane()[0] == 0);
		assert(dst.yPlane()[static_cast<std::size_t>(1079) * W] ==
		       (1079 & 0xFF));
		assert(dst.uvPlane()[0] == 0x80);
		assert(!bridge::copyNv12Planes(srcY, W - 2, srcUV, stride, W,
					       H, dst));
	}

	// Blit retrato no canvas: barras pretas limited nas laterais.
	{
		const int W = 1080, H = 1920;
		std::vector<std::uint8_t> y(W * H, 100), uv(W * H / 2, 128);
		bridge::Nv12Frame canvas;
		canvas.allocate();
		bridge::blitNv12Scaled(y.data(), W, uv.data(), W, W, H,
				       canvas);
		assert(canvas.yPlane()[0] == bridge::kBlackY);
		assert(canvas.yPlane()[960] == 100);
	}

	// Compensacao: teto/piso, sinal e parametros swr.
	{
		bridge::AudioCompensator c;
		assert(std::fabs(c.rate(60, 0)) < 1e-9);
		assert(c.rate(200, 0) == 0.003);
		assert(c.rate(0, 0) < -0.001 && c.rate(0, 0) > -0.003);
		assert(c.rate(60, 100) > 0); // celular adiantando 100ppm
		auto p = c.swrParams(200, 0);
		assert(p.deltaSamples == -144); // -0,3% de 48000
		assert(p.distanceSamples == 48000);
		assert(bridge::lipSyncDelayMs(150, 40) == 110);
		assert(bridge::lipSyncDelayMs(30, 90) == 0);
	}

	// Ping-pong: nunca escreve no buffer em voo.
	{
		bridge::PingPong<int> pp;
		pp.writeBuffer() = 1;
		int &sent1 = pp.commit();
		assert(sent1 == 1 && pp.hasInFlight());
		pp.writeBuffer() = 2;
		assert(sent1 == 1); // em voo intacto
		int &sent2 = pp.commit();
		assert(sent2 == 2 && &sent1 != &sent2);
		pp.releaseInFlight();
		assert(!pp.hasInFlight());
	}

	// Nome NDI desambiguado.
#ifdef CAMSTREAM_ENABLE_NDI
	assert(bridge::ndi::Output::disambiguate("CAM 1", {}) == "CAM 1");
	assert(bridge::ndi::Output::disambiguate("CAM 1", {"CAM 1"}) ==
	       "CAM 1 (2)");
	assert(bridge::ndi::Output::disambiguate(
		       "CAM 1", {"CAM 1", "CAM 1 (2)"}) == "CAM 1 (3)");

#endif

	// Placeholder visivel (barras): primeira barra cinza.
	auto ph = bridge::makePlaceholder();
	assert(ph.yPlane()[0] == 180 && ph.uvPlane()[0] == 128);

	// Helpers puros do BridgeEngine (Fase 1: dB, ganho e status geral).
	assert(bridge::linearPeakToDb(0.0f) == -60.0f);
	assert(bridge::linearPeakToDb(1.0f) == 0.0f);
	assert(bridge::linearPeakToDb(0.5f) < -5.9f &&
	       bridge::linearPeakToDb(0.5f) > -6.1f);
	assert(std::fabs(bridge::dbToLinearGain(0.0f) - 1.0f) < 1e-4f);
	assert(bridge::dbToLinearGain(18.0f) > 7.9f &&
	       bridge::dbToLinearGain(18.0f) < 8.0f);
	assert(bridge::computeOverallStatus(true, true, false, 1) ==
	       bridge::OverallStatus::OnAir);
	assert(bridge::computeOverallStatus(false, true, true, 1) ==
	       bridge::OverallStatus::NoSignal);
	assert(bridge::computeOverallStatus(false, false, true, 0) ==
	       bridge::OverallStatus::Waiting);

	// Escritor ZIP puro (CRC-32 IEEE + estrutura PK\x03\x04 / PK\x01\x02 / PK\x05\x06).
	{
		const char *vec = "123456789";
		const auto crc = bridge::crc32Ieee(
			reinterpret_cast<const std::uint8_t *>(vec), 9);
		assert(crc == 0xCBF43926u);

		const auto zip = bridge::buildZipArchive({
			{"diagnostico.txt", "ok=1\n"},
			{"logs/bridge-20261230.log", "[12:00:00] teste\n"},
		});
		assert(zip.size() > 64);
		assert(zip[0] == 0x50 && zip[1] == 0x4B && zip[2] == 0x03 &&
		       zip[3] == 0x04);
		const std::size_t n = zip.size();
		assert(zip[n - 22] == 0x50 && zip[n - 21] == 0x4B &&
		       zip[n - 20] == 0x05 && zip[n - 19] == 0x06);
	}

	// Fase 3: nome NDI padrao por camera + parser XML multicamera do Corte/vMix.
	{
		assert(bridge::buildDefaultCameraNdiName("CamStream Bridge",
							 "Galaxy S23 Ultra") ==
		       "CamStream - Galaxy S23 Ultra");
		assert(bridge::buildDefaultCameraNdiName("Igreja", "S22 Ultra") ==
		       "Igreja - S22 Ultra");
		assert(bridge::buildDefaultCameraNdiName("CamStream Bridge",
							 "CamStream Altar") ==
		       "CamStream Altar");
		assert(bridge::buildDefaultCameraNdiName("CamStream Bridge",
							 "Manual") ==
		       "CamStream Bridge");

		const std::string xml =
			"<vmix>"
			"<inputs>"
			"<input key=\"a\" number=\"1\" type=\"NDI\" "
			"title=\"NDI - DAVID-EVE (CamStream - S23 Ultra)\" "
			"shortTitle=\"CamStream - S23 Ultra\">NDI - DAVID-EVE (CamStream - S23 Ultra)</input>"
			"<input key=\"b\" number=\"2\" type=\"NDI\" "
			"title=\"NDI - DAVID-EVE (CamStream - S22 Ultra)\" "
			"shortTitle=\"CamStream - S22 Ultra\">NDI - DAVID-EVE (CamStream - S22 Ultra)</input>"
			"<input key=\"c\" number=\"3\" type=\"NDI\" "
			"title=\"NDI - DAVID-EVE (Cam 10)\" shortTitle=\"Cam 10\" />"
			"<input key=\"d\" number=\"4\" type=\"NDI\" "
			"title=\"Altar &amp; Som\">Altar &amp; Som</input>"
			"</inputs>"
			"<preview>2</preview>"
			"<active>1</active>"
			"</vmix>";

		const auto api = bridge::parseCorteApiXml(xml);
		assert(api.reachable);
		assert(api.activeInput == 1);
		assert(api.previewInput == 2);
		assert(api.inputs.size() == 4);

		const auto rS23 = bridge::resolveCorteTallyForSource(
			api, "CamStream - S23 Ultra",
			"DAVID-EVE (CamStream - S23 Ultra)");
		assert(rS23.matchedInput &&
		       rS23.state == camstream::protocol::TallyState::Program);

		const auto rS22 = bridge::resolveCorteTallyForSource(
			api, "CamStream - S22 Ultra",
			"DAVID-EVE (CamStream - S22 Ultra)");
		assert(rS22.matchedInput &&
		       rS22.state == camstream::protocol::TallyState::Preview);

		// Nao pode confundir "Cam 1" com "Cam 10".
		const auto rCam1 = bridge::resolveCorteTallyForSource(
			api, "Cam 1", "DAVID-EVE (Cam 1)");
		assert(!rCam1.matchedInput);

		const auto rCam10 = bridge::resolveCorteTallyForSource(
			api, "Cam 10", "DAVID-EVE (Cam 10)");
		assert(rCam10.matchedInput &&
		       rCam10.state == camstream::protocol::TallyState::Standby);

		// Entidade XML &amp; decodificada corretamente.
		const auto rAltar = bridge::resolveCorteTallyForSource(
			api, "Altar & Som", "DAVID-EVE (Altar & Som)");
		assert(rAltar.matchedInput &&
		       rAltar.state == camstream::protocol::TallyState::Standby);

		// Atributos alternativos (aspas simples / source= / fallback pelo nome da camera).
		const std::string xmlAlt =
			"<vmix><inputs>"
			"<input number='1' source='DAVID-EVE (CamStream - Galaxy S23)' name='Camera Principal' />"
			"<input number='2' title='Galaxy S22' />"
			"</inputs><active>1</active><preview>2</preview></vmix>";
		const auto apiAlt = bridge::parseCorteApiXml(xmlAlt);
		assert(apiAlt.reachable && apiAlt.inputs.size() == 2);
		const auto rAlt1 = bridge::resolveCorteTallyForSource(
			apiAlt, "CamStream - Galaxy S23",
			"DAVID-EVE (CamStream - Galaxy S23)", "Galaxy S23");
		assert(rAlt1.matchedInput &&
		       rAlt1.state == camstream::protocol::TallyState::Program);
		const auto rAlt2 = bridge::resolveCorteTallyForSource(
			apiAlt, "CamStream - Galaxy S22",
			"DAVID-EVE (CamStream - Galaxy S22)", "Galaxy S22");
		assert(rAlt2.matchedInput &&
		       rAlt2.state == camstream::protocol::TallyState::Preview);

		// Formato real medido no Corte 0.3.59 (sem hifen apos NDI):
		// 1a camera = 'CamStream Bridge', 2a camera = 'CamStream - Galaxy S22'.
		const std::string xmlCorteReal =
			"<vmix><inputs>"
			"<input number=\"1\" title=\"NDI DAVID-EVE (CamStream Bridge)\">NDI DAVID-EVE (CamStream Bridge)</input>"
			"<input number=\"2\" title=\"NDI DAVID-EVE (CamStream - Galaxy S22)\">NDI DAVID-EVE (CamStream - Galaxy S22)</input>"
			"</inputs><active>1</active><preview>2</preview></vmix>";
		const auto apiCorteReal = bridge::parseCorteApiXml(xmlCorteReal);
		const auto rReal1 = bridge::resolveCorteTallyForSource(
			apiCorteReal, "CamStream Bridge",
			"DAVID-EVE (CamStream Bridge)", "Galaxy S23");
		const auto rReal2 = bridge::resolveCorteTallyForSource(
			apiCorteReal, "CamStream - Galaxy S22",
			"DAVID-EVE (CamStream - Galaxy S22)", "Galaxy S22");
		assert(rReal1.matchedInput &&
		       rReal1.state == camstream::protocol::TallyState::Program);
		assert(rReal2.matchedInput &&
		       rReal2.state == camstream::protocol::TallyState::Preview);
	}

	std::printf("bridge-tests: OK\n");
	return 0;
}
