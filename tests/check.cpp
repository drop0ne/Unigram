// Private test adapter. Each request carries a LE32 model length, LE32 data
// length, then both byte strings. No user code or file names are interpreted.
#include "../c/unigram.h"
#include "../cpp/unigram.hpp"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using unigram::Model;
using namespace std::chrono;

static auto bytes(const std::string &s) {
    return reinterpret_cast<const std::uint8_t *>(s.data());
}

static void invalid_calls() {
    ug_model *m = nullptr;
    assert(ug_load(nullptr, 0, &m) == UG_INVALID && !m);
    assert(ug_load(nullptr, 20, nullptr) == UG_INVALID);
    const std::string data = "UG1\t100\n";
    assert(ug_load(bytes(data), data.size(), &m) == UG_OK);
    std::uint16_t *ids = nullptr;
    std::uint8_t *out = nullptr;
    std::uint64_t score = 0;
    std::size_t n = 0;
    assert(ug_encode(m, nullptr, 1, &ids, &n, &score) == UG_INVALID);
    assert(ug_encode(m, nullptr, 0, &ids, &n, &score) == UG_OK && !ids && !n);
    assert(ug_decode(m, nullptr, 1, &out, &n) == UG_INVALID);
    const std::uint16_t id = 256;
    assert(ug_decode(m, &id, 1, &out, &n) == UG_INVALID && !out && !n);
    assert(ug_decode(m, &id, 262145, &out, &n) == UG_LIMIT);
    ug_free(m);
    const auto cpp = Model::load(data);
    try { cpp.decode({256}); std::abort(); } catch (const std::invalid_argument &) {}
    try { cpp.decode(std::vector<std::uint16_t>(262145)); std::abort(); }
    catch (const std::length_error &) {}
}

static void check(const std::string &wire, const std::string &data) {
    ug_model *m = nullptr;
    auto status = ug_load(bytes(wire), wire.size(), &m);
    std::uint16_t *ids = nullptr;
    std::size_t count = 0;
    std::uint64_t score = 0;
    if (status == UG_OK)
        status = ug_encode(m, bytes(data), data.size(), &ids, &count, &score);
    try {
        const auto cpp = Model::load(wire);
        const auto result = cpp.encode(data);
        assert(status == UG_OK && cpp.size() == ug_size(m));
        assert(result.score == score && result.ids.size() == count);
        for (std::size_t i = 0; i < count; ++i) assert(ids[i] == result.ids[i]);
        std::uint8_t *out = nullptr;
        std::size_t n = 0;
        assert(ug_decode(m, ids, count, &out, &n) == UG_OK);
        assert(n == data.size() && (!n || std::memcmp(out, data.data(), n) == 0));
        assert(cpp.decode(result.ids) == data);
        std::free(out);
        std::cout << score;
        for (auto id : result.ids) std::cout << ' ' << id;
        std::cout << '\n';
    } catch (const std::logic_error &) {
        assert(status == UG_INVALID || status == UG_LIMIT);
        std::cout << "ERR\n";
    }
    std::free(ids);
    ug_free(m);
}

static void bench() {
    const std::string wire = "UG1\t100\n1\t6162\n1\t616263\n1\t6364\n";
    std::string data;
    for (int i = 0; i < 65536; ++i) data += "abcd";
    ug_model *m = nullptr;
    assert(ug_load(bytes(wire), wire.size(), &m) == UG_OK);
    const auto cpp = Model::load(wire);
    std::size_t count = 0;
    std::uint16_t *ids = nullptr;
    std::uint64_t score = 0;
    const auto t0 = steady_clock::now();
    assert(ug_encode(m, bytes(data), data.size(), &ids, &count, &score) == UG_OK);
    const auto t1 = steady_clock::now();
    const auto result = cpp.encode(data);
    const auto t2 = steady_clock::now();
    assert(count == 131072 && score == 131072 && result.score == score);
    assert(result.ids.size() == count && cpp.decode(result.ids) == data);
    for (std::size_t i = 0; i < count; ++i)
        assert(ids[i] == result.ids[i] && ids[i] == (i % 2 ? 258 : 256));
    std::cout << "C " << duration<double>(t1 - t0).count()
              << " s, C++ " << duration<double>(t2 - t1).count() << " s\n";
    ug_free(m);
    std::free(ids);
}

static std::uint32_t read32() {
    std::uint32_t v = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        int c = std::cin.get();
        if (c == EOF) throw std::runtime_error("truncated test frame");
        v |= static_cast<std::uint32_t>(c) << shift;
    }
    return v;
}

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--bench") {
        bench();
        return 0;
    }
    invalid_calls();
    while (std::cin.peek() != EOF) {
        auto m = read32(), n = read32();
        if (m > 1048577 || n > 262145) return 2;
        std::string wire(m, '\0'), data(n, '\0');
        if (!std::cin.read(wire.data(), m) || !std::cin.read(data.data(), n)) return 2;
        check(wire, data);
    }
    return std::cin.bad() || !std::cout.flush();
}
