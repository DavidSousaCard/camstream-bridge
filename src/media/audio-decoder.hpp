/* CamStream Bridge — decode Opus + resample adaptativo. */
#pragma once
#include <bridge/audio-comp.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bridge {

// Opus 48kHz estereo -> PCM float planar 48kHz, com compensacao
// de drift via libswresample (swr_set_compensation +-0,3%).
class AudioDecoder {
public:
	// planar: [L...][R...], samples por canal.
	using PcmFn = std::function<void(const float *, int)>;
	using LogFn = std::function<void(const std::string &)>;

	explicit AudioDecoder(LogFn log);
	~AudioDecoder();
	bool decodeOpus(const std::vector<std::uint8_t> &packet,
			const PcmFn &onPcm);
	// Atualiza a compensacao (chamar ~1x/s com nivel do ring).
	void updateCompensation(double bufferMs, double skewPpm);

private:
	struct Impl;
	Impl *impl_ = nullptr;
	LogFn log_;
	AudioCompensator compensator_;
};

} // namespace bridge
