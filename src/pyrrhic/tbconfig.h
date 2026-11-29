#pragma once

/*
 * Pyrrhic configuration for Belette.
 * Pyrrhic defines White as 1 and Black as 0, Belette the opposite.
 */

#include "../bitboard.h"

inline int pyrrhicPopLsb(uint64_t *b) {
    const int lsb = Belette::bitscan(*b);
    *b &= *b - 1;
    return lsb;
}

#define PYRRHIC_POPCOUNT(x) (Belette::popcount(x))
#define PYRRHIC_LSB(x) (int(Belette::bitscan(x)))
#define PYRRHIC_POPLSB(x) (pyrrhicPopLsb(x))

#define PYRRHIC_PAWN_ATTACKS(sq, c) (Belette::pawnAttacks((c) ? Belette::WHITE : Belette::BLACK, Belette::Square(sq)))
#define PYRRHIC_KNIGHT_ATTACKS(sq) (Belette::attacks<Belette::KNIGHT>(Belette::Square(sq)))
#define PYRRHIC_BISHOP_ATTACKS(sq, occ) (Belette::attacks<Belette::BISHOP>(Belette::Square(sq), occ))
#define PYRRHIC_ROOK_ATTACKS(sq, occ) (Belette::attacks<Belette::ROOK>(Belette::Square(sq), occ))
#define PYRRHIC_QUEEN_ATTACKS(sq, occ) (Belette::attacks<Belette::QUEEN>(Belette::Square(sq), occ))
#define PYRRHIC_KING_ATTACKS(sq) (Belette::attacks<Belette::KING>(Belette::Square(sq)))
