#include <cassert>
#include <algorithm>
#include <ctime>
#include "uci.h"
#include "movegen.h"
#include "test.h"
#include "perft.h"
#include "utils.h"
#include "movepicker.h"
#include "bench.h"
#include "datagen.h"
#include "tune.h"

namespace Belette {

Console console;

Console::~Console() {
    if (file != nullptr) delete file;
}

std::istream& Console::getline(std::string& x) {
    std::getline(std::cin, x);
    console.log(x, true).log('\n');
    return std::cin;
}

void Console::setLogFile(const std::string &filename) {
    if (file != nullptr) delete file;
    file = new std::ofstream(filename, std::ios::app);
}

Uci::Uci()  {
    console << "Belette " << VERSION << " by Vincent Bab" << std::endl;
    
    options["Debug Log File"] = UciOption("", [&] (const UciOption &opt) { console.setLogFile(opt); });
    options["Hash"] = UciOption(TT_DEFAULT_SIZE / (1024*1024), 1, 1048576, [&] (const UciOption &opt) { 
        engine.setHashSize(int64_t(opt)*1024*1024);
    });
    options["Clear Hash"] = UciOption([&] (const UciOption &) { engine.newGame(); });
    options["Threads"] = UciOption(1, 1, 1024, [&] (const UciOption &opt) { engine.setThreads(int(int64_t(opt))); });
    options["Ponder"] = UciOption(false);
    options["MultiPV"] = UciOption(1, 1, MAX_MOVE);
    options["Move Overhead"] = UciOption(10, 0, 5000);
    options["SoftNodes"] = UciOption(false);
    options["UCI_Chess960"] = UciOption(false, [&] (const UciOption &opt) { Frc960::uciFormat = bool(opt); });

#ifdef TUNE
    for (auto p : tunableParams()) {
        options[p->name] = UciOption(p->defaultValue, p->min, p->max, [p] (const UciOption &opt) {
            p->value = int(int64_t(opt));
            Engine::init();
        });
    }
#endif

    commands["uci"] = &Uci::cmdUci;
    commands["isready"] = &Uci::cmdIsReady;
    commands["ucinewgame"] = &Uci::cmdUciNewGame;
    commands["setoption"] = &Uci::cmdSetOption;
    commands["position"] = &Uci::cmdPosition;
    commands["go"] = &Uci::cmdGo;
    commands["stop"] = &Uci::cmdStop;
    commands["ponderhit"] = &Uci::cmdPonderHit;
    commands["quit"] = &Uci::cmdQuit;

    commands["debug"] = &Uci::cmdDebug;
    commands["d"] = &Uci::cmdDebug;
    commands["eval"] = &Uci::cmdEval;
    commands["perft"] = &Uci::cmdPerft;
    commands["perftmp"] = &Uci::cmdPerftmp;
    commands["test"] = &Uci::cmdTest;
    commands["bench"] = &Uci::cmdBench;
    commands["genfens"] = &Uci::cmdGenfens;
    commands["selfgen"] = &Uci::cmdSelfgen;
#ifdef TUNE
    commands["spsa"] = &Uci::cmdSpsa;
#endif
}

Square Uci::parseSquare(std::string str) {
    if (str.length() < 2) return SQ_NONE;

    char col = str[0], row = str[1];
    if ( col < 'a' || col > 'h') return SQ_NONE;
    if ( row < '1' || row > '8') return SQ_NONE;

    return square(File(col - 'a'), Rank(row - '1'));
}

std::string Uci::formatSquare(Square sq) {
    std::string str;
    str += 'a'+fileOf(sq);
    str += '1'+rankOf(sq);

    return str;
}

std::string Uci::formatScore(Score score) {
    std::stringstream ss;

    if (abs(score) >= SCORE_MATE_MAX_PLY) {
        ss << "mate " << (score > 0 ? SCORE_MATE - score + 1 : -SCORE_MATE - score) / 2;
    } else {
        ss << "cp " << score;
    }
    
    return ss.str();
}

std::string Uci::formatMove(Move m) {
    if (m == MOVE_NONE) {
        return "(none)";
    } else if (m == MOVE_NULL) {
        return "(null)";
    }
    
    Square to = moveTo(m);

    if (moveType(m) == CASTLING && (Frc960::uciFormat || Frc960::active)) {
        const Side side = rankOf(moveFrom(m)) == RANK_1 ? WHITE : BLACK;
        to = Frc960::rookFrom[side & (fileOf(to) == FILE_G ? KING_SIDE : QUEEN_SIDE)];
    }

    std::string str = formatSquare(moveFrom(m)) + formatSquare(to);

    if (moveType(m) == PROMOTION) {
        str += " pnbrqk"[movePromotionType(m)];
    }

    return str;
}

Move Uci::parseMove(std::string str) const {
    if (str.length() == 5) str[4] = char(tolower(str[4]));

    Move move = MOVE_NONE;
    enumerateCurrentVariantMoves(engine.position(), [&](Move m) {
        if (str == formatMove(m)) {
            move = m;
            return false;
        }

        return true;
    });

    return move;
}

void Uci::loop(int argc, char* argv[]) {
    if (argc > 1 && std::string(argv[1]) == "bench") {
        int depth = DEFAULT_BENCH_DEPTH;
        if (argc > 2) depth = parseInt(std::string(argv[2]));

        bench(depth);

        return;
    }

    if (argc > 1 && std::string(argv[1]) == "selfgen") {
        std::string cmd;
        for (int i = 1; i < argc; i++) cmd += std::string(i > 1 ? " " : "") + argv[i];
        execute(cmd);

        return;
    }

    if (argc > 1) {
        for (int i = 1; i < argc && execute(argv[i]); i++);

        return;
    }

    std::string line;

    while(console.getline(line)) {
        if (!execute(line)) {
            break;
        }
    }

    // cleanup
    console << "Exiting UCI loop" << std::endl;
}

bool Uci::execute(const std::string &line) {
    std::istringstream parser(line);
    std::string token;

    if (line.empty()) return true;

    parser >> std::skipws >> token;

    auto it = commands.find(token);
    if (it == commands.end()) {
        console << "Unknow command '" << token << "'" << std::endl;
        return true;
    }

    return (this->*(it->second))(parser);
}

bool Uci::cmdUci(std::istringstream &is) {
    console << "id name Belette " << VERSION << std::endl;
    console << "id author Vincent Bab" << std::endl;

    console << std::endl;

    for (auto const& [name, option] : options) {
        console << "option name " << name << " " << option << std::endl;
    }

    console << "uciok" << std::endl;

    return true;
}

bool Uci::cmdIsReady(std::istringstream& is) {
    console << "readyok" << std::endl;

    return true;
}

bool Uci::cmdUciNewGame(std::istringstream& is) {
    engine.newGame();
    return true;
}

bool Uci::cmdSetOption(std::istringstream& is) {
    std::string token, name, value;

    // name
    is >> token;
    while (is >> token && token != "value") {
        name += (name.empty() ? "" : " ") + token;
    }

    while (is >> token) {
        value += (value.empty() ? "" : " ") + token;
    }

    if (!options.count(name)) {
        console << "Unknow option '" << name << "'" << std::endl;
        return true;
    }

    options[name] = value;

    return true;
}

bool Uci::cmdPosition(std::istringstream& is) {
    std::string token, fen;

    is >> token;

    if (token == "startpos") {
        fen = STARTPOS_FEN;
    } else if (token == "kiwipete") {
        fen = KIWIPETE_FEN;
    } else if (token == "fen") {
        while (is >> token && token != "moves") {
            fen += token + " ";
        }
    } else {
        return true;
    }

    engine.abortSearch();

    if (!engine.position().setFromFEN(fen)) {
        console << "Invalid FEN position" << std::endl;
        return true;
    }

    while (is >> token) {
        Move m = parseMove(token);

        if (m == MOVE_NONE) continue;

        if (engine.position().historySize() >= MAX_HISTORY - MAX_PLY - 8)
            engine.position().setFromFEN(engine.position().fen());

        engine.position().doMove(m);
    }

    return true;
}

bool Uci::cmdGo(std::istringstream& is) {
    std::string token;
    SearchLimits params;
    params.moveOverhead = int64_t(options["Move Overhead"]);
    params.multiPv = int(int64_t(options["MultiPV"]));

    bool inSearchMoves = false;

    while (is >> token) {
        if (inSearchMoves) {
            Move m = Uci::parseMove(token);
            if (m != MOVE_NONE) {
                params.searchMoves.push_back(m);
                continue;
            }
            inSearchMoves = false;
        }

        if (token == "perft") {
            return cmdPerft(is);
        } else if (token == "perftmp") {
            return cmdPerftmp(is);
        } else if (token == "searchmoves") {
            inSearchMoves = true;
        } else if (token == "ponder") {
            params.ponder = true;
        } else if (token == "wtime") {
            is >> token;
            params.timeLeft[WHITE] = parseInt(token);
        } else if (token == "btime") {
            is >> token;
            params.timeLeft[BLACK] = parseInt(token);
        } else if (token == "winc") {
            is >> token;
            params.increment[WHITE] = parseInt(token);
        } else if (token == "binc") {
            is >> token;
            params.increment[BLACK] = parseInt(token);
        } else if (token == "movestogo") {
            is >> token;
            params.movesToGo = parseInt(token);
        } else if (token == "depth") {
            is >> token;
            params.maxDepth = parseInt(token);
        } else if (token == "nodes") {
            is >> token;
            params.maxNodes = parseInt64(token);
        } else if (token == "mate") {
            is >> token;
            params.mate = parseInt(token);
        } else if (token == "movetime") {
            is >> token;
            params.maxTime = parseInt(token);
        } else if (token == "infinite") {
            params.infinite = true;
        }
    }

    if (bool(options["SoftNodes"]) && params.maxNodes > 0) {
        params.softNodes = params.maxNodes;
        params.maxNodes *= HARD_NODES_FACTOR;
    }

    engine.search(params);
    return true;
}

bool Uci::cmdDebug(std::istringstream& is) {
    std::string token;
    is >> token;

    if (token == "moves") {
        enumerateCurrentVariantMoves(engine.position(), [&] (Move m) {
            console << Uci::formatMove(m) << std::endl;
            return true;
        });
    } else if (token == "movepicker") {
        MovePicker mp(engine.position());

        mp.enumerate<MAIN>([&] (Move m, bool& skipQuiets) {
            console << Uci::formatMove(m) << std::endl;
            return true;
        });
    } else if (token == "see") {
        is >> token;
        Move m = Uci::parseMove(token);

        if (m == MOVE_NONE) {
            console << "Invalid move " << token << std::endl;
            return true;
        }

        is >> token;
        int threshold = parseInt(token);

        console << Uci::formatMove(m) << "/" << threshold << " => " << (engine.position().see(m, threshold) ? "PASS" : "FAIL") << std::endl;
    } else {
        console << engine.position() << std::endl;
    }
    
    return true;
}

bool Uci::cmdEval(std::istringstream& is) {
    console << "Static eval: " << evaluate(engine.position()) << std::endl;
    return true;
}

bool Uci::cmdPerft(std::istringstream& is) {
    int depth = 1;
    is >> depth;

    perft(engine.position(), depth);

    return true;
}

bool Uci::cmdPerftmp(std::istringstream& is) {
    int depth = 1;
    is >> depth;

    perftmp(engine.position(), depth);

    return true;
}

bool Uci::cmdStop(std::istringstream& is) {
    engine.stop();
    return true;
}

bool Uci::cmdPonderHit(std::istringstream& is) {
    engine.ponderHit();
    return true;
}

bool Uci::cmdQuit(std::istringstream& is) {
    engine.abortSearch();
    return false;
}

bool Uci::cmdTest(std::istringstream& is) {
    const std::string fen = engine.position().fen();

    Test::run();

    engine.position().setFromFEN(fen);

    return true;
}

bool Uci::cmdBench(std::istringstream& is) {
    int depth = DEFAULT_BENCH_DEPTH;
    is >> depth;

    const std::string fen = engine.position().fen();

    bench(depth);

    engine.position().setFromFEN(fen);

    return true;
}

bool Uci::cmdGenfens(std::istringstream& is) {
    std::string token, book;
    int count = 0;
    uint64_t seed = 0;
    GenfensParams params;

    is >> count;

    while (is >> token) {
        if (token == "seed") is >> seed;
        else if (token == "book") is >> book;
        else if (token == "plies") is >> params.plies;
        else if (token == "multipvMin") is >> params.multiPvMin;
        else if (token == "multipvMax") is >> params.multiPvMax;
        else if (token == "multipvStep") is >> params.multiPvStep;
        else if (token == "margin") is >> params.margin;
        else if (token == "nodes") is >> params.nodes;
        else if (token == "minScore") is >> params.minScore;
        else if (token == "maxScore") is >> params.maxScore;
        else if (token == "scoreNodes") is >> params.scoreNodes;
    }

    engine.abortSearch();
    const std::string fen = engine.position().fen();

    genfens(count, seed, book, params);

    engine.position().setFromFEN(fen);

    return true;
}

bool Uci::cmdSelfgen(std::istringstream& is) {
    std::string token;
    SelfgenParams params;

    while (is >> token) {
        if (token == "output") is >> params.output;
        else if (token == "book") is >> params.book;
        else if (token == "seed") is >> params.seed;
        else if (token == "games") is >> params.games;
        else if (token == "nodes") is >> params.nodes;
        else if (token == "hash") is >> params.hash;
        else if (token == "plies") is >> params.opening.plies;
        else if (token == "multipvMin") is >> params.opening.multiPvMin;
        else if (token == "multipvMax") is >> params.opening.multiPvMax;
        else if (token == "multipvStep") is >> params.opening.multiPvStep;
        else if (token == "margin") is >> params.opening.margin;
        else if (token == "openingNodes") is >> params.opening.nodes;
        else if (token == "minScore") is >> params.opening.minScore;
        else if (token == "maxScore") is >> params.opening.maxScore;
        else if (token == "scoreNodes") is >> params.opening.scoreNodes;
        else if (token == "resignMoves") is >> params.resignMoves;
        else if (token == "resignScore") is >> params.resignScore;
        else if (token == "drawMoveNumber") is >> params.drawMoveNumber;
        else if (token == "drawMoves") is >> params.drawMoves;
        else if (token == "drawScore") is >> params.drawScore;
        else if (token == "syzygy") is >> params.syzygy;
        else if (token == "syzygyPieces") is >> params.syzygyPieces;
        else if (token == "syzygyPlies") is >> params.syzygyPlies;
        else if (token == "sequentialBook") is >> params.sequentialBook;
        else if (token == "flush") is >> params.flushGames;
    }

    engine.abortSearch();
    selfgen(params);

    return true;
}

#ifdef TUNE
bool Uci::cmdSpsa(std::istringstream& is) {
    for (auto p : tunableParams()) {
        console << p->name << ", int, " << p->defaultValue << ", " << p->min << ", " << p->max << ", " << p->step << ", 0.002" << std::endl;
    }

    return true;
}
#endif

void UciEngine::onSearchProgress(const SearchEvent &event) {
    console << "info"
        << " depth " << event.depth 
        << " seldepth " << event.selDepth 
        << " multipv " << event.multiPv
        << " score " << Uci::formatScore(event.bestScore)
        << " nodes " << event.nbNodes
        << " nps " << (int)((float)event.nbNodes / std::max<std::common_type_t<int, TimeMs>>(1, event.elapsed) * 1000.0f)
        << " time " << event.elapsed
        << " hashfull " << event.hashfull
        << " tbhits " << 0;

    if (!event.pv.empty()) 
        console << " pv " << event.pv;
    
    console << std::endl;
}

void UciEngine::onSearchFinish(const SearchEvent &event) {
    Move bestMove = MOVE_NONE;
    if (!event.pv.empty()) {
        bestMove = event.pv.front();
    } else { // Fallback on first legal move
        enumerateCurrentVariantMoves(position(), [&](Move m) {
            bestMove = m;
            return false;
        });
    }

    console << "bestmove " << Uci::formatMove(bestMove);

    if (event.pv.size() >= 2)
        console << " ponder " << Uci::formatMove(event.pv[1]);

    console << std::endl;
}



} /* namespace Belette */
