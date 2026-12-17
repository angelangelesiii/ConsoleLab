// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/asio_backend.hpp"
#include <cctype>
#include <string_view>

namespace lab::audio {
namespace {

bool splitTrailingDigits(const std::string& s, std::string_view& prefix, std::string_view& digits) {
    if (s.empty()) {
        return false;
    }
    size_t pos = s.size();
    while (pos > 0 && std::isdigit(static_cast<unsigned char>(s[pos - 1])) != 0) {
        --pos;
    }
    if (pos == s.size()) {
        return false;
    }
    prefix = std::string_view(s.data(), pos);
    digits = std::string_view(s.data() + pos, s.size() - pos);
    return !prefix.empty();
}

} // namespace

std::vector<ChannelPairInfo> buildStereoChannelPairs(const std::vector<std::string>& channelNames) {
    std::vector<ChannelPairInfo> pairs;
    pairs.reserve((channelNames.size() + 1) / 2);

    for (size_t i = 0; i < channelNames.size(); i += 2) {
        ChannelPairInfo info;
        info.index = static_cast<int>(i / 2);
        const std::string& a = channelNames[i];
        if (i + 1 >= channelNames.size()) {
            info.name = a.empty() ? ("Out " + std::to_string(i + 1)) : a;
            pairs.push_back(std::move(info));
            break;
        }
        const std::string& b = channelNames[i + 1];
        std::string_view prefA, numA, prefB, numB;
        if (splitTrailingDigits(a, prefA, numA) && splitTrailingDigits(b, prefB, numB) &&
            prefA == prefB) {
            info.name = std::string(prefA) + std::string(numA) + " + " + std::string(numB);
        } else {
            const std::string left = a.empty() ? ("Out " + std::to_string(i + 1)) : a;
            const std::string right = b.empty() ? ("Out " + std::to_string(i + 2)) : b;
            info.name = left + " + " + right;
        }
        pairs.push_back(std::move(info));
    }
    return pairs;
}

std::unique_ptr<AudioBackend> createDefaultAudioBackend() {
#if defined(_WIN32) && defined(CONSOLE_HAS_ASIO)
    std::vector<std::unique_ptr<AudioBackend>> drivers;
    drivers.push_back(std::make_unique<MiniaudioBackend>());
    drivers.push_back(std::make_unique<AsioBackend>());
    return std::make_unique<MultiDriverBackend>(std::move(drivers));
#else
    return std::make_unique<MiniaudioBackend>();
#endif
}

} // namespace lab::audio
