/* CamStream Bridge — escritor ZIP padrao (metodo STORE + CRC-32 IEEE)
 * em C++17 puro, sem dependencias externas, para exportar diagnostico (.zip). */
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace bridge {

struct ZipEntry {
	std::string name;
	std::string content;
};

inline std::uint32_t crc32Ieee(const std::uint8_t *data, std::size_t size)
{
	std::uint32_t crc = 0xFFFFFFFFu;
	for (std::size_t i = 0; i < size; ++i) {
		crc ^= static_cast<std::uint32_t>(data[i]);
		for (int bit = 0; bit < 8; ++bit) {
			const std::uint32_t mask =
				static_cast<std::uint32_t>(-(static_cast<std::int32_t>(crc & 1u)));
			crc = (crc >> 1) ^ (0xEDB88320u & mask);
		}
	}
	return ~crc;
}

inline void appendU16LE(std::vector<std::uint8_t> &out, std::uint16_t v)
{
	out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
	out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
}

inline void appendU32LE(std::vector<std::uint8_t> &out, std::uint32_t v)
{
	out.push_back(static_cast<std::uint8_t>(v & 0xFFu));
	out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
	out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
	out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
}

inline std::vector<std::uint8_t> buildZipArchive(const std::vector<ZipEntry> &entries)
{
	struct CentralMeta {
		std::string name;
		std::uint32_t crc = 0;
		std::uint32_t size = 0;
		std::uint32_t localOffset = 0;
	};

	std::vector<std::uint8_t> buf;
	std::vector<CentralMeta> metas;
	metas.reserve(entries.size());

	for (const auto &e : entries) {
		const auto *bytes = reinterpret_cast<const std::uint8_t *>(e.content.data());
		const auto size = static_cast<std::uint32_t>(e.content.size());
		const std::uint32_t crc = crc32Ieee(bytes, e.content.size());
		const auto nameLen = static_cast<std::uint16_t>(e.name.size());
		const auto localOffset = static_cast<std::uint32_t>(buf.size());

		// Local File Header (PK\x03\x04)
		appendU32LE(buf, 0x04034B50u);
		appendU16LE(buf, 20); // version needed
		appendU16LE(buf, 0x0800u); // UTF-8 filename flag
		appendU16LE(buf, 0); // compression method: STORE
		appendU16LE(buf, 0); // mod time
		appendU16LE(buf, 0); // mod date
		appendU32LE(buf, crc);
		appendU32LE(buf, size);
		appendU32LE(buf, size);
		appendU16LE(buf, nameLen);
		appendU16LE(buf, 0); // extra len
		buf.insert(buf.end(), e.name.begin(), e.name.end());
		buf.insert(buf.end(), bytes, bytes + size);

		metas.push_back(CentralMeta{e.name, crc, size, localOffset});
	}

	const auto cdOffset = static_cast<std::uint32_t>(buf.size());
	for (const auto &m : metas) {
		const auto nameLen = static_cast<std::uint16_t>(m.name.size());
		// Central Directory Header (PK\x01\x02)
		appendU32LE(buf, 0x02014B50u);
		appendU16LE(buf, 20); // version made by
		appendU16LE(buf, 20); // version needed
		appendU16LE(buf, 0x0800u); // UTF-8 flag
		appendU16LE(buf, 0); // STORE
		appendU16LE(buf, 0);
		appendU16LE(buf, 0);
		appendU32LE(buf, m.crc);
		appendU32LE(buf, m.size);
		appendU32LE(buf, m.size);
		appendU16LE(buf, nameLen);
		appendU16LE(buf, 0); // extra len
		appendU16LE(buf, 0); // comment len
		appendU16LE(buf, 0); // disk number
		appendU16LE(buf, 0); // internal attrs
		appendU32LE(buf, 0); // external attrs
		appendU32LE(buf, m.localOffset);
		buf.insert(buf.end(), m.name.begin(), m.name.end());
	}

	const auto cdSize = static_cast<std::uint32_t>(buf.size()) - cdOffset;
	const auto count = static_cast<std::uint16_t>(metas.size());

	// End of Central Directory (PK\x05\x06)
	appendU32LE(buf, 0x06054B50u);
	appendU16LE(buf, 0);
	appendU16LE(buf, 0);
	appendU16LE(buf, count);
	appendU16LE(buf, count);
	appendU32LE(buf, cdSize);
	appendU32LE(buf, cdOffset);
	appendU16LE(buf, 0);

	return buf;
}

inline bool writeZipArchiveToFile(const std::string &path,
				  const std::vector<ZipEntry> &entries)
{
	const auto data = buildZipArchive(entries);
	std::ofstream out(std::filesystem::u8path(path),
			  std::ios::binary | std::ios::trunc);
	if (!out.is_open())
		return false;
	out.write(reinterpret_cast<const char *>(data.data()),
		  static_cast<std::streamsize>(data.size()));
	return out.good();
}

} // namespace bridge
