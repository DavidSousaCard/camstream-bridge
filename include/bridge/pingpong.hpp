/* CamStream Bridge — ping-pong buffer c/ propriedade explicita. */
#pragma once
#include <array>
#include <cstddef>

namespace bridge {

// Dois buffers alternados p/ envio assincrono (NDI): o buffer
// enviado continua sendo do receptor ate a PROXIMA chamada de
// envio (ou destruicao do sender). Nunca escrever no buffer
// "em voo"; sempre preencher o outro e so entao trocar.
template <typename T> class PingPong {
public:
	// Buffer livre p/ preencher agora.
	T &writeBuffer() { return buffers_[writeIdx_]; }
	// Marca o buffer preenchido como em voo e alterna.
	// Retorna o buffer a enviar nesta chamada.
	T &commit()
	{
		T &sent = buffers_[writeIdx_];
		inFlightIdx_ = writeIdx_;
		writeIdx_ ^= 1;
		return sent;
	}
	bool hasInFlight() const { return inFlightIdx_ >= 0; }
	// Destruicao do sender: libera a propriedade do em voo.
	void releaseInFlight() { inFlightIdx_ = -1; }
	int writeIndex() const { return writeIdx_; }
	int inFlightIndex() const { return inFlightIdx_; }

private:
	std::array<T, 2> buffers_;
	int writeIdx_ = 0;
	int inFlightIdx_ = -1;
};

} // namespace bridge
