#ifndef NNUE_H_INCLUDED
#define NNUE_H_INCLUDED

#include <cassert>
#include <cstdint>
#include "chess.h"
#include "simd.h"

namespace Belette { class Position; }

namespace Belette::NNUE {

constexpr int INPUT_SIZE = 768;
constexpr int L1_SIZE = 1024;
constexpr int L2_SIZE = 16;
constexpr int L3_SIZE = 32;
constexpr int OUTPUT_BUCKETS = 8;

constexpr int QA = 255;
constexpr int QB = 64;
constexpr int PAIRWISE_SHIFT = 9;
constexpr int EVAL_SCALE = 400;

#if defined(USE_SIMD)
static_assert((L1_SIZE / 2) % VEC_SIZE == 0);
#endif

constexpr int L2_CHUNK = 4;
constexpr int L2_CHUNKS = L1_SIZE / L2_CHUNK;

struct Network {
    alignas(64) int16_t l1Weights[INPUT_SIZE * L1_SIZE];
    alignas(64) int16_t l1Biases[L1_SIZE];
    alignas(64) int8_t l2Weights[OUTPUT_BUCKETS][L2_CHUNKS][L2_SIZE][L2_CHUNK];
    alignas(64) float l2Biases[OUTPUT_BUCKETS][L2_SIZE];
    alignas(64) float l3Weights[OUTPUT_BUCKETS][2 * L2_SIZE][L3_SIZE];
    alignas(64) float l3Biases[OUTPUT_BUCKETS][L3_SIZE];
    alignas(64) float outWeights[OUTPUT_BUCKETS][L3_SIZE];
    float outBias[OUTPUT_BUCKETS];
};

extern Network network;

constexpr int outputBucket(int pieceCount) {
    return (pieceCount - 2) / ((32 + OUTPUT_BUCKETS - 1) / OUTPUT_BUCKETS);
}

void init();

constexpr bool kingMirror(Square ksq) {
    return fileOf(ksq) >= FILE_E;
}

constexpr int featureIndex(Side perspective, Piece p, Square sq, bool mirror) {
    return (side(p) != perspective) * 384
         + (pieceType(p) - 1) * 64
         + ((perspective == WHITE ? int(sq) : int(sq) ^ 56) ^ (mirror ? 7 : 0));
}

struct Feature {
    Piece p;
    Square sq;
};

struct DirtyPiece {
    int nAdd, nSub;
    Feature add[2], sub[2];

    inline void set(Feature a, Feature s) { nAdd = 1; nSub = 1; add[0] = a; sub[0] = s; }
    inline void set(Feature a, Feature s1, Feature s2) { nAdd = 1; nSub = 2; add[0] = a; sub[0] = s1; sub[1] = s2; }
    inline void set(Feature a1, Feature a2, Feature s1, Feature s2) { nAdd = 2; nSub = 2; add[0] = a1; add[1] = a2; sub[0] = s1; sub[1] = s2; }
};

inline const int16_t *featureWeights(Side perspective, Feature f, bool mirror) {
    return &network.l1Weights[featureIndex(perspective, f.p, f.sq, mirror) * L1_SIZE];
}

struct Accumulator {
    alignas(64) int16_t values[NB_SIDE][L1_SIZE];
    bool mirror[NB_SIDE];

    inline void reset() {
        for (Side s : {WHITE, BLACK})
            for (int i = 0; i < L1_SIZE; i++)
                values[s][i] = network.l1Biases[i];
    }

    inline void add(Piece p, Square sq) {
        for (Side s : {WHITE, BLACK}) {
            const int16_t *w = featureWeights(s, {p, sq}, mirror[s]);
            for (int i = 0; i < L1_SIZE; i++)
                values[s][i] += w[i];
        }
    }

    template<int NA, int NS>
    inline void updateFrom(const Accumulator &src, const DirtyPiece &dp) {
        for (Side s : {WHITE, BLACK}) {
            mirror[s] = src.mirror[s];
            const int16_t *wa[NA], *ws[NS];
            for (int k = 0; k < NA; k++) wa[k] = featureWeights(s, dp.add[k], mirror[s]);
            for (int k = 0; k < NS; k++) ws[k] = featureWeights(s, dp.sub[k], mirror[s]);

#if defined(USE_SIMD)
            for (int i = 0; i < L1_SIZE; i += VEC_SIZE) {
                Vec v = vecLoad(&src.values[s][i]);
                for (int k = 0; k < NA; k++) v = vecAdd16(v, vecLoad(&wa[k][i]));
                for (int k = 0; k < NS; k++) v = vecSub16(v, vecLoad(&ws[k][i]));
                vecStore(&values[s][i], v);
            }
#else
            for (int i = 0; i < L1_SIZE; i++) {
                int16_t v = src.values[s][i];
                for (int k = 0; k < NA; k++) v += wa[k][i];
                for (int k = 0; k < NS; k++) v -= ws[k][i];
                values[s][i] = v;
            }
#endif
        }
    }

    inline void update(const Accumulator &src, const DirtyPiece &dp) {
        if (dp.nAdd == 1 && dp.nSub == 1) updateFrom<1, 1>(src, dp);
        else if (dp.nAdd == 1) updateFrom<1, 2>(src, dp);
        else updateFrom<2, 2>(src, dp);
    }

    inline bool operator==(const Accumulator &other) const {
        for (Side s : {WHITE, BLACK})
            for (int i = 0; i < L1_SIZE; i++)
                if (values[s][i] != other.values[s][i]) return false;
        return true;
    }
};

Accumulator computeAccumulator(const Position &pos);

int evaluate(const Accumulator &acc, Side stm, int bucket);
int evaluateUpdate(Accumulator &dst, const Accumulator &src, const DirtyPiece &dp, Side stm, int bucket);

class AccumulatorStack {
public:
    inline void reset(const Position &pos) {
        idx = 0;
        accs[0] = computeAccumulator(pos);
        computed[0] = true;
        for (Side s : {WHITE, BLACK}) mirrored[0][s] = accs[0].mirror[s];
    }

    inline void push(const DirtyPiece &dp, const Position &pos, Square wksq, Square bksq) {
        assert(idx < MAX_PLY);
        idx++;
        dirty[idx] = dp;
        mirrored[idx][WHITE] = kingMirror(wksq);
        mirrored[idx][BLACK] = kingMirror(bksq);
        computed[idx] = false;
        if (mirrored[idx][WHITE] != mirrored[idx - 1][WHITE] || mirrored[idx][BLACK] != mirrored[idx - 1][BLACK]) {
            accs[idx] = computeAccumulator(pos);
            computed[idx] = true;
        }
    }
    inline void pop() { assert(idx > 0); idx--; }

    inline const Accumulator &current() {
        if (!computed[idx]) {
            int i = idx;
            while (!computed[i - 1]) i--;

            for (; i <= idx; i++) {
                accs[i].update(accs[i - 1], dirty[i]);
                computed[i] = true;
            }
        }

        return accs[idx];
    }

    inline int evaluate(Side stm, int bucket) {
        if (computed[idx])
            return NNUE::evaluate(accs[idx], stm, bucket);

        int i = idx;
        while (!computed[i - 1]) i--;

        for (; i < idx; i++) {
            accs[i].update(accs[i - 1], dirty[i]);
            computed[i] = true;
        }

        computed[idx] = true;
        return evaluateUpdate(accs[idx], accs[idx - 1], dirty[idx], stm, bucket);
    }

private:
    Accumulator accs[MAX_PLY + 1];
    DirtyPiece dirty[MAX_PLY + 1];
    bool computed[MAX_PLY + 1];
    bool mirrored[MAX_PLY + 1][NB_SIDE];
    int idx = 0;
};

} /* namespace Belette::NNUE */

#endif /* NNUE_H_INCLUDED */
