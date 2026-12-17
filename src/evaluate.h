#ifndef EVALUATE_H_INCLUDED
#define EVALUATE_H_INCLUDED

#include <array>
#include "chess.h"
#include "position.h"

namespace Belette {

constexpr Score PawnValueMg = 155;
constexpr Score PawnValueEg = 182;

constexpr Score KnightValueMg = 609;
constexpr Score KnightValueEg = 518;

constexpr Score BishopValueMg = 655;
constexpr Score BishopValueEg = 545;

constexpr Score RookValueMg = 827;
constexpr Score RookValueEg = 955;

constexpr Score QueenValueMg = 1864;
constexpr Score QueenValueEg = 1791;

constexpr Score PIECE_TYPE_VALUE[NB_PIECE_TYPE][NB_PHASE] = {
    {},
    {PawnValueMg, PawnValueEg},
    {KnightValueMg, KnightValueEg},
    {BishopValueMg, BishopValueEg},
    {RookValueMg, RookValueEg},
    {QueenValueMg, QueenValueEg},
};

constexpr Score PIECE_VALUE[NB_PIECE][NB_PHASE] = {
    {},
    {PawnValueMg, PawnValueEg}, {KnightValueMg, KnightValueEg}, {BishopValueMg, BishopValueEg}, {RookValueMg, RookValueEg}, {QueenValueMg, QueenValueEg},
    {}, {}, {},
    {PawnValueMg, PawnValueEg}, {KnightValueMg, KnightValueEg}, {BishopValueMg, BishopValueEg}, {RookValueMg, RookValueEg}, {QueenValueMg, QueenValueEg},
};

template <Phase P>
constexpr Score PieceValue(PieceType pt) { return PIECE_TYPE_VALUE[pt][P]; }

template <Phase P>
constexpr Score PieceValue(Piece p) { return PIECE_VALUE[p][P]; }

template<Side Me>
Score evaluate(const Position &pos, NNUE::AccumulatorStack &accumulators);

Score evaluate(const Position &pos);

} /* namespace Belette */

#endif /* EVALUATE_H_INCLUDED */
