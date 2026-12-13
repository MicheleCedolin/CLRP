// pyrt.hpp -- bit-exact C++ re-implementations of the pieces of the CPython 3.12+ runtime that the CLRP kit depends on:
//   * random.Random (MT19937 seeding by init_by_array, random(), getrandbits, _randbelow, randrange, randint, choice, sample, shuffle, uniform)
//   * built-in sum() of floats (Neumaier-compensated since 3.12)
//   * math.hypot (vector_norm with double-length arithmetic), math.ceil
// They let the C++ port reproduce the Python kit run by run (tests/golden fingerprints).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cfloat>
#include <stdexcept>
#include <vector>

namespace pyrt {

struct PyError : std::runtime_error {            // ValueError / IndexError of the Python code
    explicit PyError(const char* m) : std::runtime_error(m) {}
    explicit PyError(const std::string& m) : std::runtime_error(m) {}
};

// ----------------------------------------------------------------------------------------------- random.Random
class Random {
public:
    explicit Random(uint64_t seed = 0) { this->seed(seed); }

    void seed(uint64_t s) {
        uint32_t key[2]; int len = 0;
        if (s == 0) { key[0] = 0; len = 1; }
        else { while (s) { key[len++] = (uint32_t)(s & 0xffffffffu); s >>= 32; } }
        init_by_array(key, len);
    }

    uint32_t genrand_uint32() {
        uint32_t y;
        if (index_ >= N) {
            int kk;
            for (kk = 0; kk < N - M; kk++) {
                y = (mt_[kk] & UPPER) | (mt_[kk + 1] & LOWER);
                mt_[kk] = mt_[kk + M] ^ (y >> 1) ^ ((y & 1u) ? MATRIX_A : 0u);
            }
            for (; kk < N - 1; kk++) {
                y = (mt_[kk] & UPPER) | (mt_[kk + 1] & LOWER);
                mt_[kk] = mt_[kk + (M - N)] ^ (y >> 1) ^ ((y & 1u) ? MATRIX_A : 0u);
            }
            y = (mt_[N - 1] & UPPER) | (mt_[0] & LOWER);
            mt_[N - 1] = mt_[M - 1] ^ (y >> 1) ^ ((y & 1u) ? MATRIX_A : 0u);
            index_ = 0;
        }
        y = mt_[index_++];
        y ^= (y >> 11);
        y ^= (y << 7) & 0x9d2c5680u;
        y ^= (y << 15) & 0xefc60000u;
        y ^= (y >> 18);
        return y;
    }

    double random() {                                   // genrand_res53
        uint32_t a = genrand_uint32() >> 5, b = genrand_uint32() >> 6;
        return (a * 67108864.0 + b) * (1.0 / 9007199254740992.0);
    }

    // getrandbits(k) for 1 <= k <= 64
    uint64_t getrandbits(int k) {
        if (k <= 32) return (uint64_t)(genrand_uint32() >> (32 - k));
        uint64_t r = 0; int shift = 0;
        for (int words = (k - 1) / 32 + 1; words > 0; --words) {
            uint32_t w = genrand_uint32();
            if (k < 32) w >>= (32 - k);
            r |= (uint64_t)w << shift;
            shift += 32; k -= 32;
        }
        return r;
    }

    // Random._randbelow_with_getrandbits(n)
    uint64_t randbelow(uint64_t n) {
        if (!n) return 0;
        int k = 64 - __builtin_clzll(n);                // n.bit_length()
        uint64_t r = getrandbits(k);
        while (r >= n) r = getrandbits(k);
        return r;
    }

    long long randrange(long long stop) {              // randrange(stop)
        if (stop <= 0) throw PyError("empty range for randrange()");
        return (long long)randbelow((uint64_t)stop);
    }
    long long randrange(long long start, long long stop) {
        long long width = stop - start;
        if (width <= 0) throw PyError("empty range for randrange()");
        return start + (long long)randbelow((uint64_t)width);
    }
    long long randint(long long a, long long b) { return randrange(a, b + 1); }
    double uniform(double a, double b) { return a + (b - a) * random(); }

    // choice(seq): index of the chosen element
    size_t choice_index(size_t len) {
        if (!len) throw PyError("Cannot choose from an empty sequence");
        return (size_t)randbelow(len);
    }
    template <class T> const T& choice(const std::vector<T>& v) { return v[choice_index(v.size())]; }

    // sample(population, k) returns the chosen INDICES into the population (population = range(n) gives the values themselves)
    std::vector<size_t> sample_idx(size_t n, size_t k) {
        if (k > n) throw PyError("Sample larger than population or is negative");
        std::vector<size_t> result(k);
        size_t setsize = 21;
        if (k > 5) setsize += (size_t)std::pow(4.0, std::ceil(std::log((double)(k * 3)) / std::log(4.0)));
        if (n <= setsize) {
            std::vector<size_t> pool(n);
            for (size_t i = 0; i < n; i++) pool[i] = i;
            for (size_t i = 0; i < k; i++) {
                size_t j = (size_t)randbelow(n - i);
                result[i] = pool[j];
                pool[j] = pool[n - i - 1];
            }
        } else {
            std::vector<char> selected(n, 0);
            for (size_t i = 0; i < k; i++) {
                size_t j = (size_t)randbelow(n);
                while (selected[j]) j = (size_t)randbelow(n);
                selected[j] = 1;
                result[i] = j;
            }
        }
        return result;
    }

    template <class T> void shuffle(std::vector<T>& x) {
        for (size_t i = x.size(); i-- > 1;) {            // for i in reversed(range(1, len(x)))
            size_t j = (size_t)randbelow(i + 1);
            std::swap(x[i], x[j]);
        }
    }

private:
    static constexpr int N = 624, M = 397;
    static constexpr uint32_t MATRIX_A = 0x9908b0dfu, UPPER = 0x80000000u, LOWER = 0x7fffffffu;
    uint32_t mt_[N];
    int index_ = N + 1;

    void init_genrand(uint32_t s) {
        mt_[0] = s;
        for (int i = 1; i < N; i++) mt_[i] = 1812433253u * (mt_[i - 1] ^ (mt_[i - 1] >> 30)) + (uint32_t)i;
        index_ = N;
    }
    void init_by_array(const uint32_t* key, int key_length) {
        init_genrand(19650218u);
        int i = 1, j = 0, k = (N > key_length ? N : key_length);
        for (; k; k--) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1664525u)) + key[j] + (uint32_t)j;
            i++; j++;
            if (i >= N) { mt_[0] = mt_[N - 1]; i = 1; }
            if (j >= key_length) j = 0;
        }
        for (k = N - 1; k; k--) {
            mt_[i] = (mt_[i] ^ ((mt_[i - 1] ^ (mt_[i - 1] >> 30)) * 1566083941u)) - (uint32_t)i;
            i++;
            if (i >= N) { mt_[0] = mt_[N - 1]; i = 1; }
        }
        mt_[0] = 0x80000000u;
        index_ = N;
    }
};

// ----------------------------------------------------------------------------------------------- sum() of floats
// CPython >= 3.12 builtin sum(): the start value 0 plus the first float gives that float; the remaining floats are added with
// Neumaier's improved Kahan-Babuska compensation; the compensation is added at the end if it is non-zero and finite.
inline double pysum(const double* a, size_t n) {
    if (n == 0) return 0.0;
    double f = 0.0 + a[0], c = 0.0;                      // 0 + x normalises -0.0 to +0.0 exactly like int 0 + float
    for (size_t i = 1; i < n; i++) {
        double x = a[i], t = f + x;
        if (std::fabs(f) >= std::fabs(x)) c += (f - t) + x;
        else c += (x - t) + f;
        f = t;
    }
    if (c != 0.0 && std::isfinite(c)) f += c;
    return f;
}
inline double pysum(const std::vector<double>& v) { return pysum(v.data(), v.size()); }

// ----------------------------------------------------------------------------------------------- math.hypot(x, y)
namespace detail {
struct DL { double hi, lo; };
inline DL dl_mul(double x, double y) { double z = x * y; return {z, std::fma(x, y, -z)}; }
inline DL dl_fast_sum(double a, double b) { double hi = a + b; double lo = (a - hi) + b; return {hi, lo}; }
inline double vector_norm(int n, double* vec, double max, bool found_nan) {
    if (std::isinf(max)) return max;
    if (found_nan) return std::nan("");
    if (max == 0.0 || n <= 1) return max;
    int max_e; std::frexp(max, &max_e);
    if (max_e < -1023) {
        for (int i = 0; i < n; i++) vec[i] /= DBL_MIN;
        return DBL_MIN * vector_norm(n, vec, max / DBL_MIN, found_nan);
    }
    double scale = std::ldexp(1.0, -max_e), csum = 1.0, frac1 = 0.0, frac2 = 0.0;
    for (int i = 0; i < n; i++) {
        double x = vec[i] * scale;
        DL pr = dl_mul(x, x);
        DL sm = dl_fast_sum(csum, pr.hi);
        csum = sm.hi; frac1 += pr.lo; frac2 += sm.lo;
    }
    double h = std::sqrt(csum - 1.0 + (frac1 + frac2));
    DL pr = dl_mul(-h, h);
    DL sm = dl_fast_sum(csum, pr.hi);
    csum = sm.hi; frac1 += pr.lo; frac2 += sm.lo;
    double x = csum - 1.0 + (frac1 + frac2);
    h += x / (2.0 * h);
    return h / scale;
}
}  // namespace detail

inline double hypot2(double x, double y) {
    double v[2] = {std::fabs(x), std::fabs(y)};
    bool nan = std::isnan(v[0]) || std::isnan(v[1]);
    double mx = v[0] > v[1] ? v[0] : v[1];
    return detail::vector_norm(2, v, mx, nan);
}

}  // namespace pyrt
