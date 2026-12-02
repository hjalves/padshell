// QR codes, for links the browser can't open (http, https): shown on the
// page so a phone can open them. Byte mode at error correction level M, the
// smallest version (1 to 40) that fits, and the mask with the lowest penalty
// as the standard scores it. Pure logic, unit tested.
#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace qr {

struct Code {
    int size = 0;                  // modules per side (21 to 177); 0 if the data didn't fit
    std::vector<uint8_t> modules;  // size * size, row by row; 1 is dark
    bool dark(int x, int y) const { return modules[(size_t)y * size + x] != 0; }
};

Code encode(std::string_view data);

}  // namespace qr
