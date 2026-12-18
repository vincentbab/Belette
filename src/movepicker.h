#ifndef MOVEPICKER_H_INCLUDED
#define MOVEPICKER_H_INCLUDED

#include <cstdint>
#include <algorithm>
#include "fixed_vector.h"
#include "chess.h"
#include "position.h"
#include "movegen.h"
#include "movehistory.h"
#include "evaluate.h"
#include "tt.h"

namespace Belette {

inline MoveScore pieceThreatenedValue(PieceType pt) {
    const MoveScore values[NB_PIECE_TYPE] = {0, 0, ThreatMinor, ThreatMinor, ThreatRook, ThreatQueen, 0};
    return values[pt];
}

struct ScoredMove {
    ScoredMove() = default;

    inline ScoredMove(Move move_, MoveScore score_) 
    : score(score_), move(move_) { }

    MoveScore score;
    Move move;
};

using ScoredMoveList = fixed_vector<ScoredMove, MAX_MOVE, uint8_t>;

inline void pickBest(ScoredMove* first, ScoredMove* last) {
    ScoredMove* best = first;
    for (ScoredMove* p = first + 1; p != last; p++)
        if (p->score > best->score)
            best = p;

    std::rotate(first, best, best + 1);
}

enum MovePickerType {
    MAIN,
    QUIESCENCE
};

class MovePicker {
public:
    MovePicker(): pos(nullptr), moveHistory(nullptr) { }

    // Simple
    MovePicker(const Position &pos_, Move ttMove_ = MOVE_NONE, const MoveHistory* moveHistory_ = nullptr)
    : pos(&pos_),  moveHistory(moveHistory_), ttMove(ttMove_), tacticalKiller(MOVE_NONE), refutations{}, contHist(nullptr)
    { }

    // Quiescence
    MovePicker(const Position &pos_, Move ttMove_, const MoveHistory* moveHistory_,
               const PieceToHistory* const* contHist_)
    : pos(&pos_), moveHistory(moveHistory_), ttMove(ttMove_), tacticalKiller(MOVE_NONE), refutations{}, contHist(contHist_)
    {
        assert(contHist != nullptr);
    }

    // Main
    MovePicker(const Position &pos_, Move ttMove_, const MoveHistory* moveHistory_, int ply_,
               const PieceToHistory* const* contHist_)
    : pos(&pos_), moveHistory(moveHistory_), ttMove(ttMove_), tacticalKiller(moveHistory->getTacticalKiller(ply_)),
      refutations{moveHistory->getKiller<0>(ply_), moveHistory->getKiller<1>(ply_), moveHistory->getCounter(pos_)},
      contHist(contHist_)
    {
        assert(refutations[0] != refutations[1] || refutations[0] == MOVE_NONE);
        assert(contHist != nullptr);
    }

    template<MovePickerType Type, Side Me, bool Frc = false, typename Handler>
    inline bool enumerate(const Handler &handler);

    template<MovePickerType Type, typename Handler>
    inline bool enumerate(const Handler &handler) {
        if (Frc960::active)
            return pos->getSideToMove() == WHITE ? enumerate<Type, WHITE, true, Handler>(handler) : enumerate<Type, BLACK, true, Handler>(handler);

        return pos->getSideToMove() == WHITE ? enumerate<Type, WHITE, false, Handler>(handler) : enumerate<Type, BLACK, false, Handler>(handler);
    }

private:
    const Position* const pos;
    const MoveHistory* const moveHistory;
    Move ttMove;
    Move tacticalKiller;
    Move refutations[3];
    const PieceToHistory* const* contHist;

    template<Side Me, int NbContHist> inline MoveScore scoreEvasion(Move m);
    template<Side Me> inline MoveScore scoreTactical(Move m);
    template<Side Me> inline MoveScore scoreQuiet(Move m);
};

template<MovePickerType Type, Side Me, bool Frc, typename Handler>
bool MovePicker::enumerate(const Handler &handler) {
    assert(pos != nullptr);
    assert(pos->getSideToMove() == Me);
    
    bool skipQuiets = false;

    if (isValidMove(ttMove))
        tt.prefetch(pos->getHashAfter(ttMove));

    // TT Move
    if (pos->isLegal<Me, Frc>(ttMove)) {
        CALL_HANDLER(ttMove, skipQuiets);
    }
    
    ScoredMoveList moves;
    ScoredMove *current, *endBadTacticals, *beginQuiets, *endGoodQuiets;

    auto compare = [](const ScoredMove& a, const ScoredMove& b) { return a.score > b.score; };

    // Evasions
    if (pos->inCheck()) {
        enumerateLegalMoves<Me, ALL_MOVES, Frc>(*pos, [&](Move m) {
            if (m == ttMove) return true; // continue;

            tt.prefetch(pos->getHashAfter(m));

            ScoredMove newMove = ScoredMove(m, scoreEvasion<Me, Type == QUIESCENCE ? QSEARCH_CONT_HIST_PLIES : 2>(m));
            moves.insert_sorted(newMove, compare);
            
            return true;
        });

        for (auto m : moves) {
            CALL_HANDLER(m.move, skipQuiets);
        }

        return true;
    }

    // Tactical killer
    if (Type == MAIN && tacticalKiller != ttMove && pos->isTactical<Frc>(tacticalKiller) && pos->isLegal<Me, Frc>(tacticalKiller)) {
        tt.prefetch(pos->getHashAfter(tacticalKiller));
        CALL_HANDLER(tacticalKiller, skipQuiets);
    }

    // Tacticals
    enumerateLegalMoves<Me, TACTICAL_MOVES, Frc>(*pos, [&](Move m) {
        if (m == ttMove || m == tacticalKiller) return true; // continue;
        
        if (moves.size() < 16)
            tt.prefetch(pos->getHashAfter(m));

        ScoredMove newMove = ScoredMove(m, scoreTactical<Me>(m));
        moves.insert_sorted(newMove, compare);

        return true;
    });

    for (current = endBadTacticals = moves.begin(); current != moves.end(); current++) {
        if constexpr(Type == MAIN) { // For quiescence prunning of bad captures is done in search
            // Bad captures threshold with capture history
            MoveScore captHist = moveHistory != nullptr ? moveHistory->getCaptureHistory(*pos, current->move) : 0;
            if (!pos->see(current->move, -BadCaptureSee - captHist*BadCaptureHist/1024)) {
                *endBadTacticals++ = *current;
                continue;
            }
        }

        CALL_HANDLER(current->move, skipQuiets);
    }

    // Stop here for Quiescence
    if constexpr(Type == QUIESCENCE) return true;

    if (moveHistory != nullptr) [[likely]] {
        if (isValidMove(refutations[0])) tt.prefetch(pos->getHashAfter(refutations[0]));
        if (isValidMove(refutations[1])) tt.prefetch(pos->getHashAfter(refutations[1]));
        if (isValidMove(refutations[2])) tt.prefetch(pos->getHashAfter(refutations[2]));
        
        // Killer 1
        if (refutations[0] != ttMove && !pos->isTactical<Frc>(refutations[0]) && pos->isLegal<Me, Frc>(refutations[0])) {
            CALL_HANDLER(refutations[0], skipQuiets);
        }

        // Killer 2
        if (refutations[1] != ttMove && !pos->isTactical<Frc>(refutations[1]) && pos->isLegal<Me, Frc>(refutations[1])) {
            CALL_HANDLER(refutations[1], skipQuiets);
        }

        // Counter
        if (refutations[2] != ttMove && !pos->isTactical<Frc>(refutations[2]) && refutations[2] != refutations[0] && refutations[2] != refutations[1] && pos->isLegal<Me, Frc>(refutations[2])) {
            CALL_HANDLER(refutations[2], skipQuiets);
        }
    }

    // Quiets
    moves.resize(endBadTacticals - moves.begin()); // Keep only bad tacticals
    beginQuiets = endBadTacticals;

    enumerateLegalMoves<Me, QUIET_MOVES, Frc>(*pos, [&](Move m) {
        if (m == ttMove) return true; // continue;
        if (refutations[0] == m || refutations[1] == m || refutations[2] == m) return true; // continue

        if (moves.size() < 48)
            tt.prefetch(pos->getHashAfter(m));

        moves.emplace_back(m, scoreQuiet<Me>(m));
        
        return true;
    });

    // Good quiets
    for (current = beginQuiets; current != moves.end() && !skipQuiets; current++) {
        pickBest(current, moves.end());
        if (current->score < GoodQuietThreshold)
            break;

        CALL_HANDLER(current->move, skipQuiets);
    }
    endGoodQuiets = current;

    // Bad tacticals
    for (current = moves.begin(); current != endBadTacticals; current++) {
        tt.prefetch(pos->getHashAfter(current->move));
        CALL_HANDLER(current->move, skipQuiets);
    }

    // Bad quiets
    for (current = endGoodQuiets; current != moves.end() && !skipQuiets; current++) {
        pickBest(current, moves.end());
        tt.prefetch(pos->getHashAfter(current->move));
        CALL_HANDLER(current->move, skipQuiets);
    }

    return true;
}

template<Side Me, int NbContHist>
MoveScore MovePicker::scoreEvasion(Move m) {
    if (pos->isTactical(m)) {
        return scoreTactical<Me>(m) + 1000000;
    } else {
        if (contHist != nullptr) [[likely]]
            return moveHistory->getEvasionHistory<Me, NbContHist>(*pos, m, contHist);
    }

    return 0;
}

template<Side Me>
MoveScore MovePicker::scoreTactical(Move m) {
    MoveScore score = TacticalMvv*PieceValue<MG>(pos->getPieceAt(moveTo(m))) / 1024 - (int)pieceType(pos->getPieceAt(moveFrom(m))); // MVV-LVA

    // Capture history
    if (moveHistory != nullptr) [[likely]]
        score += moveHistory->getCaptureHistory(*pos, m);

    return score;
}

template<Side Me>
MoveScore MovePicker::scoreQuiet(Move m) {
    assert(movePromotionType(m) != QUEEN);

    Square from = moveFrom(m), to = moveTo(m);
    PieceType pt = pieceType(pos->getPieceAt(from));
    MoveScore score = NB_PIECE_TYPE-(int)pt;

    if (moveType(m) == PROMOTION) [[unlikely]]
        return -40000;

    Bitboard threatened = pos->threatsFor(pt);
    score += ((threatened & from) && !(threatened & to)) * pieceThreatenedValue(pt);

    if (moveHistory != nullptr) [[likely]]
        score += moveHistory->getQuietHistory<Me>(*pos, m, contHist);

    // TODO: refactor this!
    switch (pt) {
        case PAWN:
            if (pawnAttacks<Me>(bb(to)) & pos->getPiecesBB(~Me, KING)) {
                score += CheckBonus;
            }
            break;
        case KNIGHT:
            if (attacks<KNIGHT>(to, pos->getPiecesBB()) & pos->getPiecesBB(~Me, KING)) {
                score += CheckBonus;
            }
            break;
        case BISHOP:
            if (attacks<BISHOP>(to, pos->getPiecesBB()) & pos->getPiecesBB(~Me, KING)) {
                score += CheckBonus;
            }
            break;
        case ROOK:
            if (attacks<ROOK>(to, pos->getPiecesBB()) & pos->getPiecesBB(~Me, KING)) {
                score += CheckBonus;
            }
            break;
        case QUEEN:
            if (attacks<QUEEN>(to, pos->getPiecesBB()) & pos->getPiecesBB(~Me, KING)) {
                score += CheckBonus;
            }
            break;
        default:
            break;
    }

    return score;
}

} /* namespace Belette */

#endif /* MOVEPICKER_H_INCLUDED */
