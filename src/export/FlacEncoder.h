#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "../transpilers/TranspilersLibExport.h"

namespace FlacEncoder {

[[nodiscard]] TRANSPILERSLIB_EXPORT bool canEncode(std::string_view wavPath);
[[nodiscard]] TRANSPILERSLIB_EXPORT bool encodeFile(std::string_view wavPath, std::vector<uint8_t>& out);

} // namespace FlacEncoder
