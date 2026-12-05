#ifndef ENGINE_H_INCLUDED
#define ENGINE_H_INCLUDED

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <memory>
#include <thread>
#include <vector>
#include "chess.h"
#include "position.h"
#include "evaluate.h"
#include "movegen.h"
#include "correctionhistory.h"
#include "movehistory.h"
#include "movepicker.h"
#include "tt.h"
#include "utils.h"

namespace Belette {

struct SearchLimits {
    TimeMs timeLeft[NB_SIDE] = {0};
    TimeMs increment[NB_SIDE] = {0};
    int movesToGo = 0;
    int maxDepth = 0;
    int mate = 0;
    size_t maxNodes = 0;
    size_t softNodes = 0;
    TimeMs maxTime = 0;
    TimeMs moveOverhead = 0;
    bool ponder = false;
    bool infinite = false;
    int multiPv = 1;
    MoveList searchMoves;
};

constexpr int NODE_SENTINELS = std::max({CONT_HIST_MAX_PLY, CONT_CORR_MAX_PLY, CONT_CORR2_MAX_PLY});

struct Node {
    Score staticEval;
    PieceToHistory* contHist;
    PieceToHistory* contCorr;
    PieceToHistory* contCorr2;
    Piece movedPiece;
    Square movedTo;
    Move excludedMove = MOVE_NONE;
    int doubleExts = 0;
    int nbCutoffs = 0;
    PvList pv;
    //MovePicker mp;

    inline void setMove(MoveHistory& moveHistory, SharedCorrectionHistory& corrHistory, const Position& pos, Move move) {
        contHist = moveHistory.getContHistEntry(pos, move);
        contCorr = corrHistory.getContCorrEntry(pos, move);
        contCorr2 = corrHistory.getContCorr2Entry(pos, move);
        movedPiece = pos.getPieceAt(moveFrom(move));
        movedTo = moveTo(move);
    }

    inline void setNullMove(MoveHistory& moveHistory, SharedCorrectionHistory& corrHistory) {
        contHist = moveHistory.getDefaultContHist();
        contCorr = corrHistory.getDefaultContCorr();
        contCorr2 = corrHistory.getDefaultContCorr2();
        movedPiece = NO_PIECE;
        movedTo = SQ_FIRST;
    }
};

struct SearchData {
    SearchData(const Position& pos_, const SearchLimits& limits_, MoveHistory& moveHistory_, SharedCorrectionHistory& corrHistory_)
    : position(pos_), limits(limits_), nbNodes(0), pondering(limits_.ponder), moveHistory(moveHistory_), corrHistory(corrHistory_) {
        for (int i = 1; i <= NODE_SENTINELS; i++)
            node(-i).setNullMove(moveHistory, corrHistory);

        accumulators.reset(position);
        start();
    }

    template<Side Me, bool Frc>
    inline void doMove(Move m) {
        position.doMove<Me, Frc>(m);
        accumulators.push(position.dirtyPiece(), position, position.getKingSquare(WHITE), position.getKingSquare(BLACK));
    }

    template<Side Me, bool Frc>
    inline void undoMove(Move m) {
        position.undoMove<Me, Frc>(m);
        accumulators.pop();
    }

    void initAllocatedTime();

    inline TimeMs getElapsed() { return now() - startTime; }
    inline void start() {
        startTime = timeOrigin = now();
        initAllocatedTime();
    }
    
    inline bool useTournamentTime() { return !!(limits.timeLeft[WHITE] | limits.timeLeft[BLACK]); }
    inline bool useFixedTime() { return limits.maxTime > 0; }
    inline bool useTimeLimit() { return useTournamentTime() || useFixedTime(); }
    inline bool useNodeCountLimit() { return limits.maxNodes > 0; }

    inline bool shouldStop() {
        // Check time every 1024 nodes for performance reason
        if (nodeCount() % 1024 != 0)  return false;

        if (useNodeCountLimit() && nodeCount() >= limits.maxNodes)
            return true;

        if (pondering)
            return false;

        TimeMs elapsed = now() - timeOrigin;

        if (useTournamentTime() && elapsed >= hardTimeLimit)
            return true;
        if (useFixedTime() && (elapsed > std::max<TimeMs>(1, limits.maxTime - limits.moveOverhead)))
            return true;

        return false;
    }

    inline bool shouldStopSoft() {
        if (pondering)
            return false;

        TimeMs elapsed = now() - timeOrigin;

        if (useTournamentTime() && elapsed >= std::min<TimeMs>(hardTimeLimit, TimeMs(softTimeLimit * softScale)))
            return true;

        return false;
    }

    inline size_t nodeCount() const { return nbNodes.load(std::memory_order_relaxed); }
    inline void addNode() { nbNodes.store(nodeCount() + 1, std::memory_order_relaxed); }

    inline Node &node(int ply) { assert(ply >= -NODE_SENTINELS && ply < MAX_PLY); return nodes[ply + NODE_SENTINELS]; }

    inline ContCorrContext contCorrContext(int ply) {
        return {
            {
                node(ply-2).contCorr,
                node(ply-3).contCorr,
                node(ply-4).contCorr,
                node(ply-5).contCorr,
                node(ply-6).contCorr,
                node(ply-7).contCorr,
                node(ply-8).contCorr,
                node(ply-9).contCorr,
                node(ply-10).contCorr,
                node(ply-11).contCorr
            },
            {
                node(ply-3).contCorr2,
                node(ply-4).contCorr2,
                node(ply-5).contCorr2,
                node(ply-6).contCorr2,
                node(ply-7).contCorr2,
                node(ply-8).contCorr2,
                node(ply-9).contCorr2,
                node(ply-10).contCorr2,
                node(ply-11).contCorr2
            },
            node(ply-2).movedPiece,
            node(ply-2).movedTo
        };
    }

    Position position;
    NNUE::AccumulatorStack accumulators;
    SearchLimits limits;
    std::atomic<size_t> nbNodes;
    int selDepth;

    TimeMs startTime;
    std::atomic<TimeMs> timeOrigin;
    std::atomic<bool> pondering;
    TimeMs lastCheck;
    TimeMs softTimeLimit;
    TimeMs hardTimeLimit;
    double softScale = 1.0;
    Move lastBestMove = MOVE_NONE;
    int bestMoveStability = 0;
    int bestMoveChanges = 0;
    double bestMoveInstability = 0;
    int nmpMinPly = 0;
    int pvIdx = 0;
    MoveList rootExcluded;
    size_t rootMoveNodes[NB_SQUARE*NB_SQUARE] = {0};

    MoveHistory& moveHistory;
    SharedCorrectionHistory& corrHistory;

    Node nodes[MAX_PLY+1+NODE_SENTINELS];
};

struct SearchEvent {
    SearchEvent(int depth_, int selDepth_, const PvList &pv_, Score bestScore_, size_t nbNode_, TimeMs elapsed_, size_t hashfull_, int multiPv_ = 1):
        depth(depth_), selDepth(selDepth_), pv(pv_), bestScore(bestScore_), nbNodes(nbNode_), elapsed(elapsed_), hashfull(hashfull_), multiPv(multiPv_) { }

    int depth;
    int selDepth;
    const PvList &pv;
    Score bestScore;
    size_t nbNodes;
    TimeMs elapsed;
    size_t hashfull;
    int multiPv;
};

struct PvLine {
    PvList pv;
    Score score = SCORE_DRAW;
    int depth = 0;
    int selDepth = 0;
};

enum class NodeType {
    Root,
    PV,
    NonPV
};

// Number of threads sharing one correction history (0 = all threads)
constexpr int CORR_HIST_SHARED_THREADS = 32;

constexpr int VOTE_SCORE_BASE = 20;

constexpr int HARD_NODES_FACTOR = 8;

class Engine;

class SearchThread {
public:
    SearchThread(Engine &engine_, int id_, SharedCorrectionHistory &corrHistory_);
    ~SearchThread();

    inline bool isMain() const { return id == 0; }
    inline size_t nbNodes() const { return sd ? sd->nodeCount() : 0; }

    void prepare(const Position &pos, const SearchLimits &limits);
    void start();
    void wait();
    inline void newGame() { moveHistory.clear(); lastSearchScore = SCORE_NONE; }

private:
    friend class Engine;

    Engine &engine;
    const int id;
    MoveHistory moveHistory;
    SharedCorrectionHistory &corrHistory;
    std::unique_ptr<SearchData> sd;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable cv;
    bool running = true;
    bool exiting = false;
    Score lastSearchScore = SCORE_NONE;
    PvList resultPv;
    Score resultScore = SCORE_NONE;
    int resultDepth = 0;
    std::vector<PvLine> pvLines;

    void idleLoop();
    void reportLines();

    inline void stop();
    inline bool searchAborted() const;

    inline void idSearch() {
        if (Frc960::active)
            sd->position.getSideToMove() == WHITE ? idSearch<WHITE, true>() : idSearch<BLACK, true>();
        else
            sd->position.getSideToMove() == WHITE ? idSearch<WHITE, false>() : idSearch<BLACK, false>();
    }
    template<Side Me, bool Frc> void idSearch();

    template<Side Me, NodeType NT, bool Frc> Score pvSearch(Score alpha, Score beta, int depth, int ply, bool cutNode);

    template<Side Me, NodeType NT, bool Frc> Score qSearch(Score alpha, Score beta, int ply);
};

class Engine {
public:
    static void init();

    Engine() { setThreads(1); }
    virtual ~Engine();

    inline Position &position() { return rootPosition; }
    inline const Position &position() const { return rootPosition; }

    void search(const SearchLimits &limits);
    void stop();
    void waitForSearchFinish();
    void abortSearch();
    void ponderHit();
    void setThreads(int n);
    inline bool isSearching() { return searching; }
    inline bool searchAborted() const { return aborted; }
    inline const std::vector<PvLine> &pvLines() const { return threads[0]->pvLines; }
    inline void setHashSize(size_t size) { abortSearch(); tt.resize(size, threads.size()); }
    inline void newGame() {
        abortSearch();
        tt.clear(threads.size());
        for (auto &c : corrHistories) c->clear();
        for (auto &t : threads) t->newGame();
    }

protected:
    virtual void onSearchProgress(const SearchEvent &event) = 0;
    virtual void onSearchFinish(const SearchEvent &event) = 0;

private:
    friend class SearchThread;

    static int LMRTable[2][MAX_PLY][MAX_MOVE];

    std::vector<std::unique_ptr<SharedCorrectionHistory>> corrHistories;
    std::vector<std::unique_ptr<SearchThread>> threads;
    Position rootPosition;
    std::atomic<bool> aborted = true;
    std::atomic<bool> searching = false;

    inline SearchThread &mainThread() { return *threads[0]; }
    size_t nbNodes() const;
    void waitHelpers();
    SearchThread &bestThread();
};

inline void SearchThread::stop() { engine.stop(); }
inline bool SearchThread::searchAborted() const { return engine.searchAborted(); }

} /* namespace Belette */

#endif /* ENGINE_H_INCLUDED */
