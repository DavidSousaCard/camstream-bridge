/* CamStream Bridge — compensacao adaptativa de audio (pura). */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bridge {

// Controlador do resample adaptativo: mantem o ring de PCM perto
// do alvo ajustando a taxa em +-0,1..0,3% (inaudivel), guiado pelo
// nivel do buffer + skew estimado do relogio do celular.
// Saida: amostras a compensar por segundo (swr_set_compensation
// recebe delta de amostras e distancia; ver audio-decoder.cpp).
struct AudioCompensator {
	double targetMs = 60.0;	  // nivel alvo do ring PCM
	double maxRate = 0.003;	  // teto 0,3%
	double minRate = 0.001;	  // piso quando atuando

	// rate > 0: consumir mais rapido (buffer cheio / celular
	// adiantando). skewPpm: relogio do celular vs PC.
	double rate(double bufferMs, double skewPpm) const
	{
		const double errMs = bufferMs - targetMs;
		double r = skewPpm / 1e6; // compensa o drift na fonte
		// Proporcional suave: 100ms de erro -> teto.
		r += std::clamp(errMs / 100.0, -1.0, 1.0) * maxRate;
		if (std::fabs(r) < minRate && std::fabs(errMs) > 10.0)
			r = std::copysign(minRate, r == 0 ? errMs : r);
		return std::clamp(r, -maxRate, maxRate);
	}

	// Parametros p/ swr_set_compensation(ctx, delta, distance):
	// espalha a correcao por 1 segundo de audio.
	struct SwrParams { int deltaSamples; int distanceSamples; };
	SwrParams swrParams(double bufferMs, double skewPpm,
			    int sampleRate = 48000) const
	{
		const double r = rate(bufferMs, skewPpm);
		// delta positivo = inserir amostras (alongar) quando
		// precisamos desacelerar o consumo (buffer vazio).
		return {static_cast<int>(std::llround(-r * sampleRate)),
			sampleRate};
	}
};

// Lip-sync: atraso a aplicar no audio p/ alinhar com o caminho
// real do video (decode+canvas+saida), em ms, limitado a [0,300].
inline double lipSyncDelayMs(double videoPathMs, double audioPathMs)
{
	return std::clamp(videoPathMs - audioPathMs, 0.0, 300.0);
}

} // namespace bridge
