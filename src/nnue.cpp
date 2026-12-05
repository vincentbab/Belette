#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "incbin.h"
#include "nnue.h"
#include "position.h"

INCBIN(Network, EVALFILE);

namespace Belette::NNUE {

constexpr size_t NETWORK_SIZE = sizeof(int16_t) * (INPUT_SIZE * HIDDEN_SIZE + HIDDEN_SIZE + OUTPUT_BUCKETS * 2 * HIDDEN_SIZE + OUTPUT_BUCKETS);

Network network;

void init() {
    if (gNetworkSize < NETWORK_SIZE) {
        std::fprintf(stderr, "Invalid network file: %s\n", EVALFILE);
        std::exit(EXIT_FAILURE);
    }

    const unsigned char *data = gNetworkData;

    std::memcpy(network.ftWeights, data, sizeof(network.ftWeights));
    data += sizeof(network.ftWeights);
    std::memcpy(network.ftBiases, data, sizeof(network.ftBiases));
    data += sizeof(network.ftBiases);
    std::memcpy(network.outWeights, data, sizeof(network.outWeights));
    data += sizeof(network.outWeights);
    std::memcpy(network.outBias, data, sizeof(network.outBias));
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
constexpr int NB_SUMS = 4;
static_assert(HIDDEN_SIZE % (NB_SUMS * VEC_SIZE) == 0);

static inline void screluDot(const int16_t *acc, const int16_t *weights, Vec (&sums)[NB_SUMS]) {
    const Vec zero = vecZero();
    const Vec qa = vecSet16(QA);

    for (int i = 0; i < HIDDEN_SIZE; i += NB_SUMS * VEC_SIZE) {
        for (int j = 0; j < NB_SUMS; j++) {
            const Vec v = vecMin16(vecMax16(vecLoad(&acc[i + j * VEC_SIZE]), zero), qa);
            const Vec vw = vecMullo16(v, vecLoad(&weights[i + j * VEC_SIZE]));
            sums[j] = vecAdd32(sums[j], vecMadd16(vw, v));
        }
    }
}

template<int NA, int NS>
static inline void updateScreluDot(int16_t *dst, const int16_t *src, const int16_t *const *wa, const int16_t *const *ws,
                                   const int16_t *weights, Vec (&sums)[NB_SUMS]) {
    const Vec zero = vecZero();
    const Vec qa = vecSet16(QA);

    for (int i = 0; i < HIDDEN_SIZE; i += NB_SUMS * VEC_SIZE) {
        for (int j = 0; j < NB_SUMS; j++) {
            const int o = i + j * VEC_SIZE;
            Vec a = vecLoad(&src[o]);
            for (int k = 0; k < NA; k++) a = vecAdd16(a, vecLoad(&wa[k][o]));
            for (int k = 0; k < NS; k++) a = vecSub16(a, vecLoad(&ws[k][o]));
            vecStore(&dst[o], a);

            const Vec v = vecMin16(vecMax16(a, zero), qa);
            const Vec vw = vecMullo16(v, vecLoad(&weights[o]));
            sums[j] = vecAdd32(sums[j], vecMadd16(vw, v));
        }
    }
}

static inline int output(Vec (&sums)[NB_SUMS], int bucket) {
    for (int j = 1; j < NB_SUMS; j++) sums[0] = vecAdd32(sums[0], sums[j]);

    int out = vecHsum32(sums[0]) / QA + network.outBias[bucket];
    return out * EVAL_SCALE / (QA * QB);
}

int evaluate(const Accumulator &acc, Side stm, int bucket) {
    Vec sums[NB_SUMS];
    for (int j = 0; j < NB_SUMS; j++) sums[j] = vecZero();

    const int16_t *weights = network.outWeights[bucket];
    screluDot(acc.values[stm], weights, sums);
    screluDot(acc.values[~stm], weights + HIDDEN_SIZE, sums);

    return output(sums, bucket);
}

template<int NA, int NS>
static inline int updateAndEvaluate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket) {
    Vec sums[NB_SUMS];
    for (int j = 0; j < NB_SUMS; j++) sums[j] = vecZero();

    for (Side s : {stm, ~stm}) {
        const int16_t *wa[NA], *ws[NS];
        dst.mirror[s] = src.mirror[s];
        for (int k = 0; k < NA; k++) wa[k] = featureWeights(s, dp.add[k], src.mirror[s]);
        for (int k = 0; k < NS; k++) ws[k] = featureWeights(s, dp.sub[k], src.mirror[s]);

        updateScreluDot<NA, NS>(dst.values[s], src.values[s], wa, ws, network.outWeights[bucket] + (s == stm ? 0 : HIDDEN_SIZE), sums);
    }

    return output(sums, bucket);
}
#else
static inline int screluDot(const int16_t *acc, const int16_t *weights) {
    int sum = 0;
    for (int i = 0; i < HIDDEN_SIZE; i++) {
        const int16_t v = std::clamp<int16_t>(acc[i], 0, QA);
        const int16_t vw = int16_t(v * weights[i]);
        sum += int(vw) * int(v);
    }
    return sum;
}

int evaluate(const Accumulator &acc, Side stm, int bucket) {
    const int16_t *weights = network.outWeights[bucket];
    int output = screluDot(acc.values[stm], weights)
               + screluDot(acc.values[~stm], weights + HIDDEN_SIZE);

    output = output / QA + network.outBias[bucket];
    return output * EVAL_SCALE / (QA * QB);
}

template<int NA, int NS>
static inline int updateAndEvaluate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket) {
    dst.updateFrom<NA, NS>(src, dp);
    return evaluate(dst, stm, bucket);
}
#endif

int evaluateUpdate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket) {
    if (dp.nAdd == 1 && dp.nSub == 1) return updateAndEvaluate<1, 1>(dst, src, dp, stm, bucket);
    if (dp.nAdd == 1) return updateAndEvaluate<1, 2>(dst, src, dp, stm, bucket);
    return updateAndEvaluate<2, 2>(dst, src, dp, stm, bucket);
}

} /* namespace Belette::NNUE */
