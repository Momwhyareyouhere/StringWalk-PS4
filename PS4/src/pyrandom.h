#pragma once
// Exact copy of Python's random.Random (MT19937) for integer seeds and randint().
// The PC game builds its terrain with random.Random(chunk_x).randint(1, 6) and places
// entities with random.Random(seed): matching it bit for bit means a PS4 and a PC player
// in the same LAN lobby walk through the same world.
#include <stdint.h>
#include <vector>

class PyRandom {
public:
    explicit PyRandom(long long seed) { seedInt(seed); }

    void seedInt(long long seed) {
        unsigned long long n = seed < 0 ? (unsigned long long)(-(seed + 1)) + 1 : (unsigned long long)seed;  // abs()
        std::vector<uint32_t> key;
        while (n) { key.push_back((uint32_t)(n & 0xffffffffu)); n >>= 32; }
        if (key.empty()) key.push_back(0);
        initByArray(key);
    }

    uint32_t genrand() {
        static const uint32_t mag01[2] = {0x0u, 0x9908b0dfu};
        uint32_t y;
        if (mti >= N) {
            int kk;
            for (kk = 0; kk < N - M; kk++) {
                y = (mt[kk] & UPPER) | (mt[kk + 1] & LOWER);
                mt[kk] = mt[kk + M] ^ (y >> 1) ^ mag01[y & 1u];
            }
            for (; kk < N - 1; kk++) {
                y = (mt[kk] & UPPER) | (mt[kk + 1] & LOWER);
                mt[kk] = mt[kk + (M - N)] ^ (y >> 1) ^ mag01[y & 1u];
            }
            y = (mt[N - 1] & UPPER) | (mt[0] & LOWER);
            mt[N - 1] = mt[M - 1] ^ (y >> 1) ^ mag01[y & 1u];
            mti = 0;
        }
        y = mt[mti++];
        y ^= (y >> 11);
        y ^= (y << 7) & 0x9d2c5680u;
        y ^= (y << 15) & 0xefc60000u;
        y ^= (y >> 18);
        return y;
    }

    // getrandbits(k) for 1 <= k <= 32
    uint32_t getrandbits(int k) { return genrand() >> (32 - k); }

    // _randbelow_with_getrandbits(n), n < 2**32
    uint32_t randbelow(uint32_t n) {
        if (n == 0) return 0;
        int k = 0;
        for (uint32_t v = n; v; v >>= 1) k++;  // n.bit_length()
        uint32_t r = getrandbits(k);
        while (r >= n) r = getrandbits(k);
        return r;
    }

    long long randint(long long a, long long b) { return a + (long long)randbelow((uint32_t)(b - a + 1)); }

private:
    static const int N = 624, M = 397;
    static const uint32_t UPPER = 0x80000000u, LOWER = 0x7fffffffu;
    uint32_t mt[N];
    int mti = N + 1;

    void initGenrand(uint32_t s) {
        mt[0] = s;
        for (mti = 1; mti < N; mti++) mt[mti] = 1812433253u * (mt[mti - 1] ^ (mt[mti - 1] >> 30)) + (uint32_t)mti;
    }

    void initByArray(const std::vector<uint32_t>& key) {
        initGenrand(19650218u);
        int i = 1, j = 0;
        int len = (int)key.size();
        for (int k = (N > len ? N : len); k; k--) {
            mt[i] = (mt[i] ^ ((mt[i - 1] ^ (mt[i - 1] >> 30)) * 1664525u)) + key[j] + (uint32_t)j;
            i++; j++;
            if (i >= N) { mt[0] = mt[N - 1]; i = 1; }
            if (j >= len) j = 0;
        }
        for (int k = N - 1; k; k--) {
            mt[i] = (mt[i] ^ ((mt[i - 1] ^ (mt[i - 1] >> 30)) * 1566083941u)) - (uint32_t)i;
            i++;
            if (i >= N) { mt[0] = mt[N - 1]; i = 1; }
        }
        mt[0] = 0x80000000u;
        mti = N;
    }
};
