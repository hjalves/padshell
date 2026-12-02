#include "qr.h"

#include <algorithm>
#include <cstdlib>

namespace qr {
namespace {

// Error correction level M, indexed by version (0 unused): codewords of error
// correction per block, and the number of blocks (ISO/IEC 18004, table 9).
constexpr int8_t kEccPerBlock[41] = {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
                                     26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28};
constexpr int8_t kBlocks[41] = {-1, 1,  1,  1,  2,  2,  4,  4,  4,  5,  5,  5,  8,  9,  9,  10, 10, 11, 13, 14, 16,
                                17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49};
constexpr int kFormatEcc = 0;  // level M in the format information

// Modules left for data and error correction once the function patterns are
// placed.
int rawModules(int ver) {
    int n = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        const int align = ver / 7 + 2;
        n -= (25 * align - 10) * align - 55;
        if (ver >= 7) n -= 36;
    }
    return n;
}

int dataCodewords(int ver) { return rawModules(ver) / 8 - kEccPerBlock[ver] * kBlocks[ver]; }

// GF(256) with the QR polynomial x^8 + x^4 + x^3 + x^2 + 1.
uint8_t gfMul(uint8_t a, uint8_t b) {
    int r = 0;
    for (int i = 7; i >= 0; --i) {
        r = (r << 1) ^ ((r >> 7) * 0x11D);
        r ^= ((b >> i) & 1) * a;
    }
    return (uint8_t)r;
}

// Reed-Solomon generator polynomial of the given degree (leading 1 left out).
std::vector<uint8_t> rsDivisor(int degree) {
    std::vector<uint8_t> d(degree, 0);
    d[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            d[j] = gfMul(d[j], root);
            if (j + 1 < degree) d[j] ^= d[j + 1];
        }
        root = gfMul(root, 0x02);
    }
    return d;
}

std::vector<uint8_t> rsRemainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& divisor) {
    std::vector<uint8_t> r(divisor.size(), 0);
    for (uint8_t b : data) {
        const uint8_t factor = b ^ r[0];
        r.erase(r.begin());
        r.push_back(0);
        for (size_t i = 0; i < r.size(); ++i) r[i] ^= gfMul(divisor[i], factor);
    }
    return r;
}

std::vector<int> alignmentPositions(int ver, int size) {
    if (ver == 1) return {};
    const int n = ver / 7 + 2;
    const int step = ver == 32 ? 26 : (ver * 4 + n * 2 + 1) / (n * 2 - 2) * 2;
    std::vector<int> pos(n);
    pos[0] = 6;
    for (int i = n - 1, p = size - 7; i >= 1; --i, p -= step) pos[i] = p;
    return pos;
}

bool maskBit(int mask, int x, int y) {
    switch (mask) {
        case 0: return (x + y) % 2 == 0;
        case 1: return y % 2 == 0;
        case 2: return x % 3 == 0;
        case 3: return (x + y) % 3 == 0;
        case 4: return (x / 3 + y / 2) % 2 == 0;
        case 5: return x * y % 2 + x * y % 3 == 0;
        case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
        default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

struct Grid {
    int size;
    std::vector<uint8_t> dark, function;
    explicit Grid(int s) : size(s), dark((size_t)s * s, 0), function((size_t)s * s, 0) {}
    void set(int x, int y, bool d) {
        dark[(size_t)y * size + x] = d;
        function[(size_t)y * size + x] = 1;
    }
    bool at(int x, int y) const { return dark[(size_t)y * size + x] != 0; }
    bool isFunction(int x, int y) const { return function[(size_t)y * size + x] != 0; }

    void finder(int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int x = cx + dx, y = cy + dy, dist = std::max(std::abs(dx), std::abs(dy));
                if (x >= 0 && x < size && y >= 0 && y < size) set(x, y, dist != 2 && dist != 4);
            }
    }
    void alignment(int cx, int cy) {
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) set(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
    }
    void format(int mask) {
        const int data = kFormatEcc << 3 | mask;
        int rem = data;
        for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
        const int bits = (data << 10 | rem) ^ 0x5412;
        auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
        for (int i = 0; i <= 5; ++i) set(8, i, bit(i));
        set(8, 7, bit(6));
        set(8, 8, bit(7));
        set(7, 8, bit(8));
        for (int i = 9; i < 15; ++i) set(14 - i, 8, bit(i));
        for (int i = 0; i < 8; ++i) set(size - 1 - i, 8, bit(i));
        for (int i = 8; i < 15; ++i) set(8, size - 15 + i, bit(i));
        set(8, size - 8, true);  // always dark
    }
    void version(int ver) {
        if (ver < 7) return;
        int rem = ver;
        for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
        const int bits = ver << 12 | rem;
        for (int i = 0; i < 18; ++i) {
            const bool b = ((bits >> i) & 1) != 0;
            const int a = size - 11 + i % 3, c = i / 3;
            set(a, c, b);
            set(c, a, b);
        }
    }
    void applyMask(int mask) {
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (!isFunction(x, y) && maskBit(mask, x, y)) dark[(size_t)y * size + x] ^= 1;
    }

    // The standard's penalty score: long runs, 2x2 blocks, finder-like
    // patterns and an uneven dark/light balance.
    long penalty() const {
        long score = 0;
        auto line = [&](auto get) {
            int run = 0;
            bool prev = false;
            uint32_t window = 0;  // the last 11 modules, newest in bit 0
            for (int i = 0; i < size; ++i) {
                const bool d = get(i);
                if (i > 0 && d == prev) {
                    if (++run == 5) score += 3;
                    else if (run > 5) score += 1;
                } else {
                    run = 1;
                }
                prev = d;
                window = ((window << 1) | d) & 0x7FF;
                if (i >= 10 && (window == 0x5D0 || window == 0x05D)) score += 40;  // 1011101 with 4 light
            }
        };
        for (int y = 0; y < size; ++y) line([&](int x) { return at(x, y); });
        for (int x = 0; x < size; ++x) line([&](int y) { return at(x, y); });
        for (int y = 0; y + 1 < size; ++y)
            for (int x = 0; x + 1 < size; ++x) {
                const bool d = at(x, y);
                if (d == at(x + 1, y) && d == at(x, y + 1) && d == at(x + 1, y + 1)) score += 3;
            }
        long darkCount = 0;
        for (uint8_t d : dark) darkCount += d;
        const long total = (long)size * size;
        const long k = (std::labs(darkCount * 20 - total * 10) + total - 1) / total - 1;
        return score + k * 10;
    }
};

}  // namespace

Code encode(std::string_view data) {
    int ver = 1;
    for (; ver <= 40; ++ver) {
        const int bits = 4 + (ver <= 9 ? 8 : 16) + 8 * (int)data.size();
        if (bits <= dataCodewords(ver) * 8) break;
    }
    if (ver > 40) return {};

    // Bit stream: byte mode, count, the bytes, a terminator, then padding.
    const int capacity = dataCodewords(ver) * 8;
    std::vector<uint8_t> bits;
    auto put = [&](uint32_t v, int n) {
        for (int i = n - 1; i >= 0; --i) bits.push_back((v >> i) & 1);
    };
    put(0x4, 4);
    put((uint32_t)data.size(), ver <= 9 ? 8 : 16);
    for (char c : data) put((uint8_t)c, 8);
    put(0, std::min(4, capacity - (int)bits.size()));
    put(0, (8 - (int)bits.size() % 8) % 8);
    for (uint8_t pad = 0xEC; (int)bits.size() < capacity; pad ^= 0xEC ^ 0x11) put(pad, 8);
    std::vector<uint8_t> codewords(bits.size() / 8, 0);
    for (size_t i = 0; i < bits.size(); ++i) codewords[i >> 3] |= bits[i] << (7 - (i & 7));

    // Split into blocks, add error correction to each, then interleave.
    const int blocks = kBlocks[ver], eccLen = kEccPerBlock[ver];
    const int raw = rawModules(ver) / 8, shortBlocks = blocks - raw % blocks, shortLen = raw / blocks;
    const std::vector<uint8_t> divisor = rsDivisor(eccLen);
    std::vector<std::vector<uint8_t>> all;
    for (int i = 0, k = 0; i < blocks; ++i) {
        const int n = shortLen - eccLen + (i < shortBlocks ? 0 : 1);
        std::vector<uint8_t> b(codewords.begin() + k, codewords.begin() + k + n);
        k += n;
        const std::vector<uint8_t> ecc = rsRemainder(b, divisor);
        if (i < shortBlocks) b.push_back(0);  // placeholder, skipped below
        b.insert(b.end(), ecc.begin(), ecc.end());
        all.push_back(std::move(b));
    }
    std::vector<uint8_t> stream;
    for (int i = 0; i <= shortLen; ++i)
        for (int j = 0; j < blocks; ++j)
            if (i != shortLen - eccLen || j >= shortBlocks) stream.push_back(all[j][i]);

    // Function patterns, then the data in the zigzag order.
    const int size = ver * 4 + 17;
    Grid g(size);
    for (int i = 0; i < size; ++i) {
        g.set(6, i, i % 2 == 0);
        g.set(i, 6, i % 2 == 0);
    }
    g.finder(3, 3);
    g.finder(size - 4, 3);
    g.finder(3, size - 4);
    const std::vector<int> align = alignmentPositions(ver, size);
    const int na = (int)align.size();
    for (int i = 0; i < na; ++i)
        for (int j = 0; j < na; ++j)
            if (!((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0))) g.alignment(align[i], align[j]);
    g.format(0);  // reserves the format areas; redrawn with the chosen mask
    g.version(ver);

    size_t i = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < size; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? size - 1 - vert : vert;
                if (!g.isFunction(x, y) && i < stream.size() * 8) {
                    g.dark[(size_t)y * size + x] = (stream[i >> 3] >> (7 - (i & 7))) & 1;
                    ++i;
                }
            }
    }

    // Try every mask and keep the one with the lowest penalty.
    int best = 0;
    long bestScore = -1;
    for (int m = 0; m < 8; ++m) {
        g.applyMask(m);
        g.format(m);
        const long s = g.penalty();
        if (bestScore < 0 || s < bestScore) {
            bestScore = s;
            best = m;
        }
        g.applyMask(m);  // undo
    }
    g.applyMask(best);
    g.format(best);
    return {size, std::move(g.dark)};
}

}  // namespace qr
