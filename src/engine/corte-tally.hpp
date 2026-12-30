/* CamStream Bridge — parser puro do XML da API do Corte/vMix/SMIX (porta 8088)
 * e resolucao de tally independente por camera (sem dependencia de rede/UI). */
#pragma once

#include <camstream/protocol.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace bridge {

struct CorteInput {
	int number = -1;
	std::string title;
	std::string shortTitle;
	std::string innerText;
};

struct CorteApiState {
	bool reachable = false;
	int activeInput = -1;
	int previewInput = -1;
	std::vector<CorteInput> inputs;
};

struct CorteTallyResult {
	bool matchedInput = false;
	camstream::protocol::TallyState state =
		camstream::protocol::TallyState::Standby;
};

namespace detail {

inline std::string toLowerAscii(std::string s)
{
	for (char &c : s) {
		c = static_cast<char>(
			std::tolower(static_cast<unsigned char>(c)));
	}
	return s;
}

inline std::string unescapeXmlEntities(const std::string &in)
{
	std::string out;
	out.reserve(in.size());
	for (std::size_t i = 0; i < in.size(); ++i) {
		if (in[i] == '&') {
			if (in.compare(i, 5, "&amp;") == 0) {
				out.push_back('&');
				i += 4;
				continue;
			}
			if (in.compare(i, 4, "&lt;") == 0) {
				out.push_back('<');
				i += 3;
				continue;
			}
			if (in.compare(i, 4, "&gt;") == 0) {
				out.push_back('>');
				i += 3;
				continue;
			}
			if (in.compare(i, 6, "&quot;") == 0) {
				out.push_back('"');
				i += 5;
				continue;
			}
			if (in.compare(i, 6, "&apos;") == 0) {
				out.push_back('\'');
				i += 5;
				continue;
			}
		}
		out.push_back(in[i]);
	}
	return out;
}

inline std::string extractXmlAttr(const std::string &tag, const char *attrName)
{
	const std::string key = std::string(attrName) + "=\"";
	std::size_t pos = 0;
	while ((pos = tag.find(key, pos)) != std::string::npos) {
		if (pos > 0 &&
		    !std::isspace(static_cast<unsigned char>(tag[pos - 1]))) {
			pos += key.size();
			continue;
		}
		const std::size_t start = pos + key.size();
		const std::size_t end = tag.find('"', start);
		if (end == std::string::npos)
			return {};
		return unescapeXmlEntities(tag.substr(start, end - start));
	}
	return {};
}

inline bool isWordBoundaryChar(char c)
{
	return !std::isalnum(static_cast<unsigned char>(c));
}

inline bool containsBounded(const std::string &haystack,
			    const std::string &needle)
{
	if (needle.empty() || haystack.size() < needle.size())
		return false;
	std::size_t pos = 0;
	while ((pos = haystack.find(needle, pos)) != std::string::npos) {
		const bool leftOk =
			(pos == 0) || isWordBoundaryChar(haystack[pos - 1]);
		const std::size_t end = pos + needle.size();
		const bool rightOk =
			(end == haystack.size()) ||
			isWordBoundaryChar(haystack[end]);
		if (leftOk && rightOk)
			return true;
		pos += 1;
	}
	return false;
}

} // namespace detail

inline CorteApiState parseCorteApiXml(const std::string &xml)
{
	CorteApiState api;
	if (xml.empty())
		return api;

	auto tagInt = [&](const char *tag) -> int {
		const std::string open = std::string("<") + tag + ">";
		const auto p = xml.find(open);
		if (p == std::string::npos)
			return -1;
		return std::atoi(xml.c_str() + p + open.size());
	};

	api.activeInput = tagInt("active");
	api.previewInput = tagInt("preview");
	api.reachable = (xml.find("<vmix") != std::string::npos ||
			 xml.find("<inputs") != std::string::npos ||
			 api.activeInput >= 0 || api.previewInput >= 0);

	std::size_t pos = 0;
	while ((pos = xml.find("<input ", pos)) != std::string::npos) {
		const std::size_t end = xml.find('>', pos);
		if (end == std::string::npos)
			break;
		const std::string openTag = xml.substr(pos, end - pos + 1);
		const bool selfClosing =
			openTag.size() >= 2 && openTag[openTag.size() - 2] == '/';

		CorteInput inp;
		const std::string numStr =
			detail::extractXmlAttr(openTag, "number");
		if (!numStr.empty())
			inp.number = std::atoi(numStr.c_str());
		inp.title = detail::extractXmlAttr(openTag, "title");
		inp.shortTitle = detail::extractXmlAttr(openTag, "shortTitle");

		if (!selfClosing) {
			const std::size_t closePos = xml.find("</input>", end + 1);
			if (closePos != std::string::npos) {
				inp.innerText = detail::unescapeXmlEntities(
					xml.substr(end + 1, closePos - (end + 1)));
				pos = closePos + 8;
			} else {
				pos = end + 1;
			}
		} else {
			pos = end + 1;
		}

		if (inp.number >= 0)
			api.inputs.push_back(std::move(inp));
	}

	return api;
}

inline CorteTallyResult resolveCorteTallyForSource(
	const CorteApiState &api, const std::string &ndiSourceName,
	const std::string &fullNdiName)
{
	CorteTallyResult res;
	if (!api.reachable || ndiSourceName.empty())
		return res;

	const std::string fullLower = detail::toLowerAscii(fullNdiName);
	const std::string srcLower = detail::toLowerAscii(ndiSourceName);
	const std::string parenSrc = "(" + srcLower + ")";

	// Prioridade decrescente de correspondencia para evitar colisao entre
	// "Cam 1" e "Cam 10", ou "CamStream Bridge" e "CamStream Bridge - S22".
	int bestScore = 0;
	int bestNumber = -1;

	for (const auto &inp : api.inputs) {
		const std::string fields[3] = {
			detail::toLowerAscii(inp.title),
			detail::toLowerAscii(inp.shortTitle),
			detail::toLowerAscii(inp.innerText),
		};

		int score = 0;
		for (const auto &f : fields) {
			if (f.empty())
				continue;
			if (!fullLower.empty() &&
			    f.find(fullLower) != std::string::npos) {
				score = std::max(score, 4);
			} else if (f.find(parenSrc) != std::string::npos) {
				score = std::max(score, 3);
			} else if (f == srcLower) {
				score = std::max(score, 3);
			} else if (detail::containsBounded(f, srcLower)) {
				score = std::max(score, 2);
			}
		}

		if (score > bestScore) {
			bestScore = score;
			bestNumber = inp.number;
		}
	}

	if (bestNumber < 0)
		return res;

	res.matchedInput = true;
	if (api.activeInput == bestNumber)
		res.state = camstream::protocol::TallyState::Program;
	else if (api.previewInput == bestNumber)
		res.state = camstream::protocol::TallyState::Preview;
	else
		res.state = camstream::protocol::TallyState::Standby;
	return res;
}

} // namespace bridge
