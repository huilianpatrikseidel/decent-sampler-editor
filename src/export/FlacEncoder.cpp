#include "FlacEncoder.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

#include "common/Md5.h"
#include "common/Utf8.h"
#include "miniaudio.h"

namespace {

constexpr int kBlockSize = 4096;
constexpr int kMaxPartitionOrder = 6;
constexpr int kMaxFixedOrder = 4;
constexpr int kMaxParamMethod0 = 14;
constexpr int kMaxParamMethod1 = 30;

class BitWriter {
public:
    void writeBits(uint32_t value, int bits) {
        while (bits > 0) {
            const int take = std::min(bits, 8 - m_pending);
            const int shift = bits - take;
            const uint32_t chunk = (value >> shift) & ((1u << take) - 1u);
            m_acc = static_cast<uint8_t>((m_acc << take) | chunk);
            m_pending += take;
            bits -= take;
            if (m_pending == 8) {
                m_data.push_back(m_acc);
                m_acc = 0;
                m_pending = 0;
            }
        }
    }

    void writeUnary(uint32_t quotient) {
        while (quotient >= 32) {
            writeBits(0, 32);
            quotient -= 32;
        }
        writeBits(1, static_cast<int>(quotient) + 1);
    }

    void writeRice(uint32_t folded, int k) {
        writeUnary(folded >> k);
        if (k > 0) writeBits(folded & ((1u << k) - 1u), k);
    }

    void alignToByte() {
        if (m_pending > 0) writeBits(0, 8 - m_pending);
    }

    [[nodiscard]] const std::vector<uint8_t>& bytes() const noexcept { return m_data; }

private:
    std::vector<uint8_t> m_data;
    uint8_t m_acc = 0;
    int m_pending = 0;
};

uint8_t crc8(const uint8_t* data, size_t len) noexcept {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80u) ? static_cast<uint8_t>((crc << 1) ^ 0x07u)
                                : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

uint16_t crc16(const uint8_t* data, size_t len) noexcept {
    uint16_t crc = 0;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(static_cast<uint16_t>(data[i]) << 8);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000u) ? static_cast<uint16_t>((crc << 1) ^ 0x8005u)
                                  : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

inline uint32_t fold(int32_t residual) noexcept {
    return (static_cast<uint32_t>(residual) << 1) ^ static_cast<uint32_t>(residual >> 31);
}

inline int ilog2(uint64_t value) noexcept {
    int bits = 0;
    while (value > 0) { ++bits; value >>= 1; }
    return bits;
}

void fixedResidual(const int32_t* x, int n, int order, int32_t* out, uint64_t& sumAbs) noexcept {
    sumAbs = 0;
    for (int i = order; i < n; ++i) {
        int64_t v = x[i];
        switch (order) {
            case 1: v -= x[i - 1]; break;
            case 2: v -= 2LL * x[i - 1] - x[i - 2]; break;
            case 3: v -= 3LL * x[i - 1] - 3LL * x[i - 2] + x[i - 3]; break;
            case 4: v -= 4LL * x[i - 1] - 6LL * x[i - 2] + 4LL * x[i - 3] - x[i - 4]; break;
            default: break;
        }
        out[i - order] = static_cast<int32_t>(v);
        sumAbs += static_cast<uint64_t>(v < 0 ? -v : v);
    }
}

int64_t partitionBits(const uint32_t* u, int count, int k) noexcept {
    int64_t bits = 0;
    for (int i = 0; i < count; ++i) {
        bits += static_cast<int64_t>(u[i] >> k) + 1 + k;
    }
    return bits;
}

int bestRiceParam(const uint32_t* u, int count, int64_t& outBits) noexcept {
    uint64_t sum = 0;
    for (int i = 0; i < count; ++i) sum += u[i];

    int k = 0;
    while (k < kMaxParamMethod1 && (static_cast<uint64_t>(count) << k) < sum) ++k;

    int best = k;
    int64_t bestBits = partitionBits(u, count, k);
    for (int candidate : {k - 1, k + 1}) {
        if (candidate < 0 || candidate > kMaxParamMethod1) continue;
        const int64_t bits = partitionBits(u, count, candidate);
        if (bits < bestBits) {
            bestBits = bits;
            best = candidate;
        }
    }
    outBits = bestBits;
    return best;
}

struct RicePlan {
    int partitionOrder = 0;
    int method = 0;
    std::vector<int> params;
    int64_t bits = -1;
};

RicePlan planResidual(const uint32_t* u, int blockSize, int order) {
    RicePlan best;
    for (int p = 0; p <= kMaxPartitionOrder; ++p) {
        const int partitions = 1 << p;
        if (blockSize % partitions != 0) continue;

        const int perPartition = blockSize >> p;
        if (perPartition <= order) continue;

        RicePlan plan;
        plan.partitionOrder = p;
        plan.params.resize(static_cast<size_t>(partitions));

        int64_t residualBits = 0;
        int maxParam = 0;
        int index = 0;
        for (int j = 0; j < partitions; ++j) {
            const int count = perPartition - (j == 0 ? order : 0);
            int64_t bits = 0;
            const int k = bestRiceParam(u + index, count, bits);
            plan.params[static_cast<size_t>(j)] = k;
            maxParam = std::max(maxParam, k);
            residualBits += bits;
            index += count;
        }

        plan.method = (maxParam <= kMaxParamMethod0) ? 0 : 1;
        plan.bits = 2 + 4
                  + static_cast<int64_t>(partitions) * (plan.method == 0 ? 4 : 5)
                  + residualBits;

        if (best.bits < 0 || plan.bits < best.bits) best = std::move(plan);
    }
    return best;
}

struct Scratch {
    std::vector<int32_t> residual;
    std::vector<uint32_t> folded;
};

void writeVerbatim(BitWriter& bw, const int32_t* x, int n, int bps) {
    bw.writeBits(0, 1);
    bw.writeBits(0b000001u, 6);
    bw.writeBits(0, 1);
    const uint32_t mask = (bps >= 32) ? 0xFFFFFFFFu : ((1u << bps) - 1u);
    for (int i = 0; i < n; ++i) {
        bw.writeBits(static_cast<uint32_t>(x[i]) & mask, bps);
    }
}

void encodeSubframe(BitWriter& bw, const int32_t* x, int n, int bps, Scratch& scratch) {
    const uint32_t mask = (bps >= 32) ? 0xFFFFFFFFu : ((1u << bps) - 1u);

    bool constant = true;
    for (int i = 1; i < n && constant; ++i) constant = (x[i] == x[0]);
    if (constant) {
        bw.writeBits(0, 1);
        bw.writeBits(0b000000u, 6);
        bw.writeBits(0, 1);
        bw.writeBits(static_cast<uint32_t>(x[0]) & mask, bps);
        return;
    }

    scratch.residual.resize(static_cast<size_t>(n));
    int bestOrder = -1;
    uint64_t bestSum = 0;
    for (int order = 0; order <= kMaxFixedOrder; ++order) {
        if (n <= order) break;
        uint64_t sumAbs = 0;
        fixedResidual(x, n, order, scratch.residual.data(), sumAbs);
        if (bestOrder < 0 || sumAbs < bestSum) {
            bestSum = sumAbs;
            bestOrder = order;
        }
    }

    RicePlan plan;
    if (bestOrder >= 0) {
        uint64_t ignored = 0;
        fixedResidual(x, n, bestOrder, scratch.residual.data(), ignored);

        const int count = n - bestOrder;
        scratch.folded.resize(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) scratch.folded[static_cast<size_t>(i)] = fold(scratch.residual[static_cast<size_t>(i)]);
        plan = planResidual(scratch.folded.data(), n, bestOrder);
    }

    const int64_t verbatimBits = 8 + static_cast<int64_t>(n) * bps;
    const int64_t fixedBits = (plan.bits < 0)
        ? -1
        : 8 + static_cast<int64_t>(bestOrder) * bps + plan.bits;

    if (fixedBits < 0 || fixedBits >= verbatimBits) {
        writeVerbatim(bw, x, n, bps);
        return;
    }

    bw.writeBits(0, 1);
    bw.writeBits(static_cast<uint32_t>(0b001000 | bestOrder), 6);
    bw.writeBits(0, 1);
    for (int i = 0; i < bestOrder; ++i) {
        bw.writeBits(static_cast<uint32_t>(x[i]) & mask, bps);
    }

    bw.writeBits(static_cast<uint32_t>(plan.method), 2);
    bw.writeBits(static_cast<uint32_t>(plan.partitionOrder), 4);

    const int partitions = 1 << plan.partitionOrder;
    const int perPartition = n >> plan.partitionOrder;
    int index = 0;
    for (int j = 0; j < partitions; ++j) {
        const int count = perPartition - (j == 0 ? bestOrder : 0);
        const int k = plan.params[static_cast<size_t>(j)];
        bw.writeBits(static_cast<uint32_t>(k), plan.method == 0 ? 4 : 5);
        for (int i = 0; i < count; ++i) {
            bw.writeRice(scratch.folded[static_cast<size_t>(index + i)], k);
        }
        index += count;
    }
}

int64_t estimateChannelBits(const int32_t* x, int n, std::vector<int32_t>& scratch) {
    scratch.resize(static_cast<size_t>(n));
    uint64_t bestSum = 0;
    bool have = false;
    for (int order = 0; order <= kMaxFixedOrder; ++order) {
        if (n <= order) break;
        uint64_t sumAbs = 0;
        fixedResidual(x, n, order, scratch.data(), sumAbs);
        if (!have || sumAbs < bestSum) {
            bestSum = sumAbs;
            have = true;
        }
    }
    if (!have || n == 0) return 0;
    const uint64_t mean = bestSum / static_cast<uint64_t>(n);
    return static_cast<int64_t>(n) * (ilog2(mean) + 1);
}

uint32_t readLe32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0])
         | (static_cast<uint32_t>(p[1]) << 8)
         | (static_cast<uint32_t>(p[2]) << 16)
         | (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readLe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8);
}

bool readWavFormat(std::string_view path, int& bitsPerSample, int& channels, int& sampleRate) {
    std::ifstream file(ds::pathFromUtf8(path), std::ios::binary);
    if (!file.is_open()) return false;

    uint8_t riff[12];
    if (!file.read(reinterpret_cast<char*>(riff), 12)) return false;
    if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return false;

    for (;;) {
        uint8_t head[8];
        if (!file.read(reinterpret_cast<char*>(head), 8)) return false;
        const uint32_t chunkSize = readLe32(head + 4);

        if (std::memcmp(head, "fmt ", 4) == 0) {
            if (chunkSize < 16) return false;
            const size_t readLen = std::min<size_t>(chunkSize, 40);
            uint8_t fmt[40]{};
            if (!file.read(reinterpret_cast<char*>(fmt), static_cast<std::streamsize>(readLen))) return false;

            uint16_t format = readLe16(fmt);
            channels = readLe16(fmt + 2);
            sampleRate = static_cast<int>(readLe32(fmt + 4));
            bitsPerSample = readLe16(fmt + 14);

            if (format == 0xFFFEu) {
                if (readLen < 26) return false;
                format = readLe16(fmt + 24);
            }
            return format == 1u;
        }

        const std::streamoff skip = static_cast<std::streamoff>(chunkSize + (chunkSize & 1u));
        file.seekg(skip, std::ios::cur);
        if (!file) return false;
    }
}

bool decodeToSamples(const std::vector<uint8_t>& fileData, int bps, int expectedChannels,
                     std::vector<int32_t>& samples, ma_uint64& frameCount) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_s32, 0, 0);
    ma_decoder decoder{};
    if (ma_decoder_init_memory(fileData.data(), fileData.size(), &config, &decoder) != MA_SUCCESS) {
        return false;
    }

    const int channels = static_cast<int>(decoder.outputChannels);
    if (channels != expectedChannels) {
        ma_decoder_uninit(&decoder);
        return false;
    }

    ma_uint64 total = 0;
    if (ma_decoder_get_length_in_pcm_frames(&decoder, &total) != MA_SUCCESS || total == 0) {
        ma_decoder_uninit(&decoder);
        return false;
    }

    samples.resize(static_cast<size_t>(total) * static_cast<size_t>(channels));

    ma_uint64 done = 0;
    while (done < total) {
        ma_uint64 read = 0;
        const ma_result result = ma_decoder_read_pcm_frames(
            &decoder, samples.data() + done * static_cast<ma_uint64>(channels), total - done, &read);
        if (read == 0) break;
        done += read;
        if (result != MA_SUCCESS) break;
    }
    ma_decoder_uninit(&decoder);

    if (done == 0) return false;
    samples.resize(static_cast<size_t>(done) * static_cast<size_t>(channels));
    frameCount = done;

    const int shift = 32 - bps;
    for (int32_t& sample : samples) sample >>= shift;
    return true;
}

void appendUint24(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>((value >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
}

void writeUtf8Number(BitWriter& bw, uint32_t value) {
    if (value < 0x80u) {
        bw.writeBits(value, 8);
        return;
    }
    int extra = 0;
    uint32_t lead = 0;
    if (value < 0x800u)          { extra = 1; lead = 0xC0u; }
    else if (value < 0x10000u)   { extra = 2; lead = 0xE0u; }
    else if (value < 0x200000u)  { extra = 3; lead = 0xF0u; }
    else if (value < 0x4000000u) { extra = 4; lead = 0xF8u; }
    else                         { extra = 5; lead = 0xFCu; }

    bw.writeBits(lead | (value >> (6 * extra)), 8);
    for (int i = extra - 1; i >= 0; --i) {
        bw.writeBits(0x80u | ((value >> (6 * i)) & 0x3Fu), 8);
    }
}

} // namespace

namespace FlacEncoder {

bool canEncode(std::string_view wavPath) {
    if (ds::extensionLowerOf(wavPath) != "wav") return false;

    int bits = 0, channels = 0, sampleRate = 0;
    if (!readWavFormat(wavPath, bits, channels, sampleRate)) return false;
    if (bits != 8 && bits != 16 && bits != 24) return false;
    if (channels < 1 || channels > 8) return false;
    if (sampleRate < 1 || sampleRate >= (1 << 20)) return false;
    return true;
}

bool encodeFile(std::string_view wavPath, std::vector<uint8_t>& out) {
    int bps = 0, channels = 0, sampleRate = 0;
    if (!readWavFormat(wavPath, bps, channels, sampleRate)) return false;
    if (bps != 8 && bps != 16 && bps != 24) return false;
    if (channels < 1 || channels > 8) return false;
    if (sampleRate < 1 || sampleRate >= (1 << 20)) return false;

    std::vector<uint8_t> fileData;
    if (!ds::readFileBytes(wavPath, fileData)) return false;

    std::vector<int32_t> samples;
    ma_uint64 frameCount = 0;
    if (!decodeToSamples(fileData, bps, channels, samples, frameCount)) return false;

    const int bytesPerSample = bps / 8;
    ds::Md5 md5;

    std::vector<std::vector<int32_t>> planar(static_cast<size_t>(channels), std::vector<int32_t>(kBlockSize));
    std::vector<int32_t> mid(kBlockSize), side(kBlockSize);
    std::vector<int32_t> estimateScratch;
    Scratch scratch;

    std::vector<uint8_t> frames;
    uint32_t minBlock = 0xFFFFu, maxBlock = 0;
    uint32_t minFrame = 0xFFFFFFu, maxFrame = 0;
    uint32_t frameNumber = 0;

    std::vector<uint8_t> pcm;
    for (ma_uint64 start = 0; start < frameCount; start += kBlockSize) {
        const int n = static_cast<int>(std::min<ma_uint64>(kBlockSize, frameCount - start));
        const int32_t* block = samples.data() + static_cast<size_t>(start) * static_cast<size_t>(channels);

        pcm.clear();
        pcm.reserve(static_cast<size_t>(n) * static_cast<size_t>(channels) * static_cast<size_t>(bytesPerSample));
        for (int i = 0; i < n * channels; ++i) {
            const uint32_t v = static_cast<uint32_t>(block[i]);
            for (int b = 0; b < bytesPerSample; ++b) {
                pcm.push_back(static_cast<uint8_t>((v >> (8 * b)) & 0xFFu));
            }
        }
        md5.update(pcm.data(), pcm.size());

        for (int c = 0; c < channels; ++c) {
            for (int i = 0; i < n; ++i) {
                planar[static_cast<size_t>(c)][static_cast<size_t>(i)] = block[i * channels + c];
            }
        }

        int assignment = channels - 1;
        if (channels == 2) {
            for (int i = 0; i < n; ++i) {
                const int32_t l = planar[0][static_cast<size_t>(i)];
                const int32_t r = planar[1][static_cast<size_t>(i)];
                mid[static_cast<size_t>(i)] = (l + r) >> 1;
                side[static_cast<size_t>(i)] = l - r;
            }
            const int64_t costL = estimateChannelBits(planar[0].data(), n, estimateScratch);
            const int64_t costR = estimateChannelBits(planar[1].data(), n, estimateScratch);
            const int64_t costM = estimateChannelBits(mid.data(), n, estimateScratch);
            const int64_t costS = estimateChannelBits(side.data(), n, estimateScratch);

            const int64_t options[4] = {costL + costR, costL + costS, costS + costR, costM + costS};
            const int codes[4] = {0, 8, 9, 10};
            int bestOption = 0;
            for (int i = 1; i < 4; ++i) {
                if (options[i] < options[bestOption]) bestOption = i;
            }
            assignment = codes[bestOption];
        }

        BitWriter frame;
        frame.writeBits(0x3FFEu, 14);
        frame.writeBits(0, 1);
        frame.writeBits(0, 1);
        const bool fullBlock = (n == kBlockSize);
        frame.writeBits(fullBlock ? 0b1100u : 0b0111u, 4);
        frame.writeBits(0, 4);
        frame.writeBits(static_cast<uint32_t>(assignment), 4);
        frame.writeBits(0, 3);
        frame.writeBits(0, 1);
        writeUtf8Number(frame, frameNumber);
        if (!fullBlock) frame.writeBits(static_cast<uint32_t>(n - 1), 16);

        const auto& headerBytes = frame.bytes();
        frame.writeBits(crc8(headerBytes.data(), headerBytes.size()), 8);

        if (channels == 2 && assignment != 0) {
            switch (assignment) {
                case 8:
                    encodeSubframe(frame, planar[0].data(), n, bps, scratch);
                    encodeSubframe(frame, side.data(), n, bps + 1, scratch);
                    break;
                case 9:
                    encodeSubframe(frame, side.data(), n, bps + 1, scratch);
                    encodeSubframe(frame, planar[1].data(), n, bps, scratch);
                    break;
                default:
                    encodeSubframe(frame, mid.data(), n, bps, scratch);
                    encodeSubframe(frame, side.data(), n, bps + 1, scratch);
                    break;
            }
        } else {
            for (int c = 0; c < channels; ++c) {
                encodeSubframe(frame, planar[static_cast<size_t>(c)].data(), n, bps, scratch);
            }
        }

        frame.alignToByte();
        const auto& body = frame.bytes();
        frame.writeBits(crc16(body.data(), body.size()), 16);

        const auto& encoded = frame.bytes();
        frames.insert(frames.end(), encoded.begin(), encoded.end());

        const uint32_t sz = static_cast<uint32_t>(encoded.size());
        minFrame = std::min(minFrame, sz);
        maxFrame = std::max(maxFrame, sz);
        minBlock = std::min(minBlock, static_cast<uint32_t>(n));
        maxBlock = std::max(maxBlock, static_cast<uint32_t>(n));
        ++frameNumber;
    }

    if (frameNumber == 0) return false;

    out.clear();
    out.insert(out.end(), {'f', 'L', 'a', 'C'});
    out.push_back(0x80u);
    appendUint24(out, 34);

    BitWriter info;
    info.writeBits(minBlock, 16);
    info.writeBits(maxBlock, 16);
    info.writeBits(minFrame, 24);
    info.writeBits(maxFrame, 24);
    info.writeBits(static_cast<uint32_t>(sampleRate), 20);
    info.writeBits(static_cast<uint32_t>(channels - 1), 3);
    info.writeBits(static_cast<uint32_t>(bps - 1), 5);
    info.writeBits(static_cast<uint32_t>((frameCount >> 32) & 0xFu), 4);
    info.writeBits(static_cast<uint32_t>(frameCount & 0xFFFFFFFFull), 32);

    const auto& infoBytes = info.bytes();
    out.insert(out.end(), infoBytes.begin(), infoBytes.end());
    const auto md5Bytes = md5.finalize();
    out.insert(out.end(), md5Bytes.begin(), md5Bytes.end());
    out.insert(out.end(), frames.begin(), frames.end());
    return true;
}

} // namespace FlacEncoder
