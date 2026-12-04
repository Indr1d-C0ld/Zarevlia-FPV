// Generatore casuale del mondo: xoshiro256** con stato salvabile, deterministico per seme.
#pragma once
#include <cmath>
#include <cstdint>

namespace mel::world {

class Rng {
public:
    explicit Rng(uint64_t seed = 1) { reseed(seed); }
    void reseed(uint64_t seed) {
        uint64_t z = seed;
        for (auto& v : s_) {               // splitmix64 per riempire lo stato
            z += 0x9e3779b97f4a7c15ull;
            uint64_t x = z;
            x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
            x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
            v = x ^ (x >> 31);
        }
    }
    uint64_t next() {
        const uint64_t r = rotl(s_[1] * 5, 7) * 9, t = s_[1] << 17;
        s_[2] ^= s_[0]; s_[3] ^= s_[1]; s_[1] ^= s_[2]; s_[0] ^= s_[3]; s_[2] ^= t; s_[3] = rotl(s_[3], 45);
        return r;
    }
    double uniform() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }           // [0, 1)
    double uniform(double a, double b) { return a + (b - a) * uniform(); }
    double normal() {                                                                      // N(0, 1)
        const double u1 = uniform() + 1e-300, u2 = uniform();
        return std::sqrt(-2.0 * std::log(u1)) * std::cos(6.283185307179586 * u2);
    }
    double exponential(double mean) { return -mean * std::log(1.0 - uniform()); }
    int index(int n) { return static_cast<int>(uniform() * n); }
    uint64_t state(int i) const { return s_[i]; }
    void setState(int i, uint64_t v) { s_[i] = v; }

private:
    static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    uint64_t s_[4] = {};
};

}  // namespace mel::world
