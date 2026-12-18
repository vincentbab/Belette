#ifndef NNUE_H_INCLUDED
#define NNUE_H_INCLUDED

#include <memory>
#include "chess.h"

namespace Belette { class Position; }

namespace Belette::NNUE {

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

void init();

int evaluate(const Position &pos);

class AccumulatorStack {
public:
    AccumulatorStack();
    ~AccumulatorStack();

    void reset(const Position &pos);
    void push(const DirtyPiece &dp);
    void pop();
    int evaluate(const Position &pos);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} /* namespace Belette::NNUE */

#endif /* NNUE_H_INCLUDED */
