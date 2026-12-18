#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "incbin.h"
#include "nnue.h"
#include "position.h"

INCBIN(Network, EVALFILE);

namespace Belette::NNUE {

constexpr size_t NETWORK_SIZE = sizeof(int16_t) * (INPUT_SIZE * L1_SIZE + L1_SIZE)
                              + sizeof(float) * OUTPUT_BUCKETS * (L2_SIZE * L1_SIZE + L2_SIZE + L3_SIZE * 2 * L2_SIZE + L3_SIZE + L3_SIZE + 1);

constexpr float L2_SCALE = float(1 << PAIRWISE_SHIFT) / float(QA * QA * QB);

Network network;

static int packedNeuron(int p) {
#if defined(USE_SIMD)
    constexpr int BLOCK = 2 * VEC_SIZE;
    const int q = p % BLOCK;
    return p - q + (q / 8) % 2 * VEC_SIZE + (q / 16) * 8 + q % 8;
#else
    return p;
#endif
}

static float readFloat(const unsigned char *&data) {
    float f;
    std::memcpy(&f, data, sizeof(f));
    data += sizeof(f);
    return f;
}

void init() {
    if (gNetworkSize < NETWORK_SIZE) {
        std::fprintf(stderr, "Invalid network file: %s\n", EVALFILE);
        std::exit(EXIT_FAILURE);
    }

    const unsigned char *data = gNetworkData;

    std::memcpy(network.l1Weights, data, sizeof(network.l1Weights));
    data += sizeof(network.l1Weights);
    std::memcpy(network.l1Biases, data, sizeof(network.l1Biases));
    data += sizeof(network.l1Biases);

    std::vector<float> l2(OUTPUT_BUCKETS * L2_SIZE * L1_SIZE);
    for (float &w : l2)
        w = readFloat(data);

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        for (int c = 0; c < L2_CHUNKS; c++)
            for (int o = 0; o < L2_SIZE; o++)
                for (int k = 0; k < L2_CHUNK; k++) {
                    const float w = l2[(b * L2_SIZE + o) * L1_SIZE + packedNeuron(c * L2_CHUNK + k)];
                    network.l2Weights[b][c][o][k] = int8_t(std::clamp<float>(std::round(w * QB), -128, 127));
                }

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        for (int o = 0; o < L2_SIZE; o++)
            network.l2Biases[b][o] = readFloat(data);

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        for (int o = 0; o < L3_SIZE; o++)
            for (int i = 0; i < 2 * L2_SIZE; i++)
                network.l3Weights[b][i][o] = readFloat(data);

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        for (int o = 0; o < L3_SIZE; o++)
            network.l3Biases[b][o] = readFloat(data);

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        for (int i = 0; i < L3_SIZE; i++)
            network.outWeights[b][i] = readFloat(data);

    for (int b = 0; b < OUTPUT_BUCKETS; b++)
        network.outBias[b] = readFloat(data);
}

Accumulator computeAccumulator(const Position &pos) {
    Accumulator acc;
    acc.reset();
    acc.mirror[WHITE] = kingMirror(pos.getKingSquare(WHITE));
    acc.mirror[BLACK] = kingMirror(pos.getKingSquare(BLACK));
    Bitboard occupied = pos.getPiecesBB();

    bitscan_loop(occupied) {
        Square sq = bitscan(occupied);
        acc.add(pos.getPieceAt(sq), sq);
    }

    return acc;
}

#if defined(USE_SIMD)
constexpr int CHUNKS_PER_VEC = sizeof(Vec) / L2_CHUNK;
constexpr int L2_VECS = L2_SIZE * L2_CHUNK / sizeof(Vec);
static_assert((L1_SIZE / 2) % (2 * VEC_SIZE) == 0);
static_assert(L2_SIZE * L2_CHUNK % sizeof(Vec) == 0);

static inline Vec pairwiseVec(const int16_t *acc, int i) {
    const Vec zero = vecZero();
    const Vec qa = vecSet16(QA);
    const Vec a = vecMin16(vecMax16(vecLoad(&acc[i]), zero), qa);
    const Vec b = vecMin16(vecMax16(vecLoad(&acc[i + L1_SIZE / 2]), zero), qa);
    return vecMulhi16(vecSlli16<16 - PAIRWISE_SHIFT>(a), b);
}

static inline void pairwise(const int16_t *acc, uint8_t *out) {
    for (int i = 0; i < L1_SIZE / 2; i += 2 * VEC_SIZE)
        vecStore8(&out[i], vecPackus16(pairwiseVec(acc, i), pairwiseVec(acc, i + VEC_SIZE)));
}

static const auto NNZ_TABLE = [] {
    std::array<std::array<uint16_t, 8>, 256> table{};
    for (int m = 0; m < 256; m++)
        for (int bit = 0, k = 0; bit < 8; bit++)
            if (m & (1 << bit)) table[m][k++] = uint16_t(bit);
    return table;
}();

static inline int findNnz(const uint8_t *input, uint16_t *nnz) {
    int count = 0;
    Vec128 base = vec128Zero();
    const Vec128 step = vec128Set16(8);

    for (int i = 0; i < L1_SIZE; i += sizeof(Vec)) {
        unsigned mask = vecNonZero32(vecLoad8(&input[i]));
        for (int j = 0; j < CHUNKS_PER_VEC / 8; j++) {
            const unsigned m = mask & 0xFF;
            vec128StoreU(&nnz[count], vec128Add16(base, vec128LoadU(NNZ_TABLE[m].data())));
            count += std::popcount(m);
            base = vec128Add16(base, step);
            mask >>= 8;
        }
    }

    return count;
}

static inline void l2Sparse(const uint8_t *input, const int8_t *weights, int32_t *out) {
    alignas(16) uint16_t nnz[L2_CHUNKS + 8];
    const int count = findNnz(input, nnz);

    Vec sums[2][L2_VECS];
    for (int s = 0; s < 2; s++)
        for (int v = 0; v < L2_VECS; v++) sums[s][v] = vecZero();

    auto accumulate = [&](Vec (&sum)[L2_VECS], int c) {
        int32_t in;
        std::memcpy(&in, &input[c * L2_CHUNK], sizeof(in));
        const Vec vin = vecSet32(in);
        const int8_t *w = &weights[c * L2_SIZE * L2_CHUNK];
        for (int v = 0; v < L2_VECS; v++)
            sum[v] = vecDpbusd(sum[v], vin, vecLoad8(&w[v * sizeof(Vec)]));
    };

    int k = 0;
    for (; k + 1 < count; k += 2) {
        accumulate(sums[0], nnz[k]);
        accumulate(sums[1], nnz[k + 1]);
    }
    if (k < count)
        accumulate(sums[0], nnz[k]);

    for (int v = 0; v < L2_VECS; v++)
        vecStore8(&out[v * sizeof(Vec) / sizeof(int32_t)], vecAdd32(sums[0][v], sums[1][v]));
}
#else
static inline void pairwise(const int16_t *acc, uint8_t *out) {
    for (int i = 0; i < L1_SIZE / 2; i++) {
        const int a = std::clamp<int>(acc[i], 0, QA);
        const int b = std::clamp<int>(acc[i + L1_SIZE / 2], 0, QA);
        out[i] = uint8_t((a * b) >> PAIRWISE_SHIFT);
    }
}

static inline void l2Sparse(const uint8_t *input, const int8_t *weights, int32_t *out) {
    for (int o = 0; o < L2_SIZE; o++) out[o] = 0;

    for (int c = 0; c < L2_CHUNKS; c++) {
        const uint8_t *in = &input[c * L2_CHUNK];
        if (!(in[0] | in[1] | in[2] | in[3])) continue;

        const int8_t *w = &weights[c * L2_SIZE * L2_CHUNK];
        for (int o = 0; o < L2_SIZE; o++)
            for (int k = 0; k < L2_CHUNK; k++)
                out[o] += int(in[k]) * int(w[o * L2_CHUNK + k]);
    }
}
#endif

/*
static inline void screluDot(const int16_t *acc, const int16_t *weights, Vec (&sums)[NB_SUMS]) {
    const Vec zero = vecZero();
    const Vec qa = vecSet16(QA);

    for (int i = 0; i < L1_SIZE; i += NB_SUMS * VEC_SIZE) {
        for (int j = 0; j < NB_SUMS; j++) {
            const Vec v = vecMin16(vecMax16(vecLoad(&acc[i + j * VEC_SIZE]), zero), qa);
            const Vec vw = vecMullo16(v, vecLoad(&weights[i + j * VEC_SIZE]));
            sums[j] = vecAdd32(sums[j], vecMadd16(vw, v));
        }
    }
}

static inline int screluDot(const int16_t *acc, const int16_t *weights) {
    int sum = 0;
    for (int i = 0; i < L1_SIZE; i++) {
        const int16_t v = std::clamp<int16_t>(acc[i], 0, QA);
        const int16_t vw = int16_t(v * weights[i]);
        sum += int(vw) * int(v);
    }
    return sum;
}
*/

#if defined(USE_SIMD)
constexpr int VECF_SIZE = sizeof(VecF) / sizeof(float);
constexpr int L2_FVECS = L2_SIZE / VECF_SIZE;
constexpr int L3_FVECS = L3_SIZE / VECF_SIZE;
constexpr int OUT_SUMS = 16 / VECF_SIZE;
static_assert(L2_SIZE % VECF_SIZE == 0 && L3_SIZE % 16 == 0 && L2_SIZE % 2 == 0);

static inline float propagateFloat(const int32_t *l2Out, int bucket) {
    const VecF zero = vecfZero();
    const VecF one = vecfSet(1.0f);
    const VecF scale = vecfSet(L2_SCALE);

    alignas(64) float l2[2 * L2_SIZE];
    for (int v = 0; v < L2_FVECS; v++) {
        const VecF x = vecfFromInt(vecLoad8(&l2Out[v * VECF_SIZE]));
        const VecF c = vecfClamp(vecfFma(x, scale, vecfLoad(&network.l2Biases[bucket][v * VECF_SIZE])), zero, one);
        vecfStore(&l2[v * VECF_SIZE], c);
        vecfStore(&l2[L2_SIZE + v * VECF_SIZE], vecfMul(c, c));
    }

    VecF even[L3_FVECS], odd[L3_FVECS];
    for (int v = 0; v < L3_FVECS; v++) {
        even[v] = vecfLoad(&network.l3Biases[bucket][v * VECF_SIZE]);
        odd[v] = zero;
    }

    for (int i = 0; i < 2 * L2_SIZE; i += 2) {
        const VecF a = vecfSet(l2[i]);
        const VecF b = vecfSet(l2[i + 1]);
        for (int v = 0; v < L3_FVECS; v++) {
            even[v] = vecfFma(a, vecfLoad(&network.l3Weights[bucket][i][v * VECF_SIZE]), even[v]);
            odd[v] = vecfFma(b, vecfLoad(&network.l3Weights[bucket][i + 1][v * VECF_SIZE]), odd[v]);
        }
    }

    VecF sums[OUT_SUMS];
    for (int s = 0; s < OUT_SUMS; s++) sums[s] = zero;

    for (int v = 0; v < L3_FVECS; v++) {
        const VecF l3 = vecfClamp(vecfAdd(even[v], odd[v]), zero, one);
        sums[v % OUT_SUMS] = vecfFma(l3, vecfLoad(&network.outWeights[bucket][v * VECF_SIZE]), sums[v % OUT_SUMS]);
    }

    VecF sum = sums[0];
    for (int s = 1; s < OUT_SUMS; s++) sum = vecfAdd(sum, sums[s]);

    return vecfHsum(sum) + network.outBias[bucket];
}
#else
static inline float propagateFloat(const int32_t *l2Out, int bucket) {
    constexpr int OUT_LANES = 16;
    static_assert(L3_SIZE % OUT_LANES == 0 && L2_SIZE % 2 == 0);

    float l2[2 * L2_SIZE];
    for (int o = 0; o < L2_SIZE; o++) {
        l2[o] = std::clamp(std::fma(float(l2Out[o]), L2_SCALE, network.l2Biases[bucket][o]), 0.0f, 1.0f);
        l2[L2_SIZE + o] = l2[o] * l2[o];
    }

    float even[L3_SIZE], odd[L3_SIZE];
    for (int o = 0; o < L3_SIZE; o++) {
        even[o] = network.l3Biases[bucket][o];
        odd[o] = 0.0f;
    }

    for (int i = 0; i < 2 * L2_SIZE; i += 2)
        for (int o = 0; o < L3_SIZE; o++) {
            even[o] = std::fma(l2[i], network.l3Weights[bucket][i][o], even[o]);
            odd[o] = std::fma(l2[i + 1], network.l3Weights[bucket][i + 1][o], odd[o]);
        }

    float sums[OUT_LANES] = {};
    for (int i = 0; i < L3_SIZE; i += OUT_LANES)
        for (int j = 0; j < OUT_LANES; j++)
            sums[j] = std::fma(std::clamp(even[i + j] + odd[i + j], 0.0f, 1.0f), network.outWeights[bucket][i + j], sums[j]);

    for (int stride = OUT_LANES / 2; stride > 0; stride /= 2)
        for (int j = 0; j < stride; j++)
            sums[j] += sums[j + stride];

    return sums[0] + network.outBias[bucket];
}
#endif

int evaluate(const Accumulator &acc, Side stm, int bucket) {
    alignas(64) uint8_t l1Out[L1_SIZE];
    pairwise(acc.values[stm], l1Out);
    pairwise(acc.values[~stm], l1Out + L1_SIZE / 2);

    alignas(64) int32_t l2Out[L2_SIZE];
    l2Sparse(l1Out, &network.l2Weights[bucket][0][0][0], l2Out);

    return int(propagateFloat(l2Out, bucket) * EVAL_SCALE);
}

template<int NA, int NS>
static inline int updateAndEvaluate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket) {
    dst.updateFrom<NA, NS>(src, dp);
    return evaluate(dst, stm, bucket);
}

int evaluateUpdate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket) {
    if (dp.nAdd == 1 && dp.nSub == 1) return updateAndEvaluate<1, 1>(dst, src, dp, stm, bucket);
    if (dp.nAdd == 1) return updateAndEvaluate<1, 2>(dst, src, dp, stm, bucket);
    return updateAndEvaluate<2, 2>(dst, src, dp, stm, bucket);
}

} /* namespace Belette::NNUE */
