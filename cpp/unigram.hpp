#ifndef UG_UNIGRAM_HPP
#define UG_UNIGRAM_HPP

#include <array>
#include <climits>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace unigram {

struct Result {
    std::vector<std::uint16_t> ids;
    std::uint64_t score = 0;
};

class Model {
    static_assert(CHAR_BIT == 8, "UG1 requires 8-bit bytes");
    static constexpr std::size_t input_limit = 262144;
    struct Piece { std::string bytes; std::uint32_t cost; };
    std::uint32_t fallback_ = 0;
    std::vector<Piece> pieces_;
    std::map<std::string, std::uint16_t, std::less<>> lookup_;
    std::array<std::size_t, 256> longest_{};
    Model() = default;

    static std::uint32_t number(std::string_view s) {
        if (s.empty() || s.size() > 10 || (s.size() > 1 && s.front() == '0'))
            throw std::invalid_argument("invalid cost");
        std::uint64_t n = 0;
        for (char c : s) {
            if (c < '0' || c > '9') throw std::invalid_argument("invalid cost");
            n = 10 * n + static_cast<unsigned>(c - '0');
        }
        if (n > 1000000000) throw std::invalid_argument("cost out of range");
        return static_cast<std::uint32_t>(n);
    }

    static int hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + c - 'a';
        throw std::invalid_argument("invalid hex");
    }

public:
    std::size_t size() const noexcept { return 256 + pieces_.size(); }

    static Model load(std::string_view wire) {
        if (wire.size() > 1048576) throw std::length_error("vocabulary too large");
        if (wire.substr(0, 4) != "UG1\t" || wire.back() != '\n')
            throw std::invalid_argument("invalid UG1 header or end");
        Model m;
        auto end = wire.find('\n');
        m.fallback_ = number(wire.substr(4, end - 4));
        wire.remove_prefix(end + 1);
        while (!wire.empty()) {
            if (m.size() >= 65536) throw std::length_error("too many pieces");
            end = wire.find('\n');
            auto row = wire.substr(0, end);
            wire.remove_prefix(end + 1);
            const auto tab = row.find('\t');
            if (tab == row.npos) throw std::invalid_argument("missing tab");
            const auto cost = number(row.substr(0, tab));
            row.remove_prefix(tab + 1);
            if (row.empty() || row.size() % 2 || row.size() > 64)
                throw std::invalid_argument("bad piece length");
            std::string bytes;
            for (std::size_t i = 0; i < row.size(); i += 2)
                bytes.push_back(static_cast<char>(16 * hex(row[i]) + hex(row[i+1])));
            if (!m.lookup_.emplace(bytes, static_cast<std::uint16_t>(m.size())).second)
                throw std::invalid_argument("duplicate piece");
            auto &length = m.longest_[static_cast<unsigned char>(bytes.front())];
            if (length < bytes.size()) length = bytes.size();
            m.pieces_.push_back({bytes, cost});
        }
        return m;
    }

    Result encode(std::string_view data) const {
        if (data.size() > input_limit) throw std::length_error("input too large");
        std::vector<std::uint64_t> cost(data.size() + 1, 0);
        std::vector<std::uint16_t> choice(data.size());
        for (std::size_t pos = data.size(); pos-- > 0;) {
            const auto byte = static_cast<unsigned char>(data[pos]);
            choice[pos] = byte;
            cost[pos] = fallback_ + cost[pos + 1];
            for (std::size_t n = 1; n <= longest_[byte] && n <= data.size()-pos; ++n) {
                const auto hit = lookup_.find(data.substr(pos, n));
                if (hit == lookup_.end()) continue;
                const auto id = hit->second;
                const auto candidate = pieces_[id - 256].cost + cost[pos + n];
                if (candidate < cost[pos] || (candidate == cost[pos] && id < choice[pos])) {
                    cost[pos] = candidate;
                    choice[pos] = id;
                }
            }
        }
        Result result;
        result.score = cost[0];
        for (std::size_t pos = 0; pos < data.size();) {
            const auto id = choice[pos];
            result.ids.push_back(id);
            pos += id < 256 ? 1 : pieces_[id - 256].bytes.size();
        }
        return result;
    }

    std::string decode(const std::vector<std::uint16_t> &ids) const {
        if (ids.size() > input_limit) throw std::length_error("too many IDs");
        std::string result;
        for (auto id : ids) {
            if (id >= size()) throw std::invalid_argument("unknown ID");
            if (id < 256) result.push_back(static_cast<char>(id));
            else result += pieces_[id - 256].bytes;
        }
        return result;
    }
};

} // namespace unigram
#endif
