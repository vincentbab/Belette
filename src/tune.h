#ifndef TUNE_H_INCLUDED
#define TUNE_H_INCLUDED

#ifdef TUNE
#include <string>
#include <vector>
#endif

namespace Belette {

#ifdef TUNE
struct TunableParam;

inline std::vector<TunableParam*>& tunableParams() {
    static std::vector<TunableParam*> params;
    return params;
}

struct TunableParam {
    TunableParam(const char *name_, int &value_, int min_, int max_, double step_)
    : name(name_), value(value_), defaultValue(value_), min(min_), max(max_), step(step_) {
        tunableParams().push_back(this);
    }

    std::string name;
    int &value;
    int defaultValue;
    int min;
    int max;
    double step;
};

#define TUNABLE(name, value, min, max, step) \
    inline int name = value; \
    inline TunableParam name##Param(#name, name, min, max, step);
#else
#define TUNABLE(name, value, min, max, step) \
    constexpr int name = value;
#endif

// History bonus
TUNABLE(BonusMainMult, 135, 48, 256, 10)
TUNABLE(BonusMainBase, 63, 0, 256, 12)
TUNABLE(BonusMainMax, 1212, 512, 3072, 128)
TUNABLE(BonusContMult, 132, 48, 256, 10)
TUNABLE(BonusContBase, 125, 0, 256, 12)
TUNABLE(BonusContMax, 1511, 512, 3072, 128)
TUNABLE(BonusPawnMult, 139, 48, 256, 10)
TUNABLE(BonusPawnBase, 81, 0, 256, 12)
TUNABLE(BonusPawnMax, 1384, 512, 3072, 128)
TUNABLE(BonusCaptMult, 100, 48, 256, 10)
TUNABLE(BonusCaptBase, 63, 0, 256, 12)
TUNABLE(BonusCaptMax, 1278, 512, 3072, 128)

// History malus
TUNABLE(MalusMainMult, 96, 48, 256, 10)
TUNABLE(MalusMainBase, 23, 0, 256, 12)
TUNABLE(MalusMainMax, 1491, 512, 3072, 128)
TUNABLE(MalusContMult, 212, 48, 256, 10)
TUNABLE(MalusContBase, 15, 0, 256, 12)
TUNABLE(MalusContMax, 495, 256, 3072, 128)
TUNABLE(MalusPawnMult, 106, 48, 256, 10)
TUNABLE(MalusPawnBase, 91, 0, 256, 12)
TUNABLE(MalusPawnMax, 1382, 512, 3072, 128)
TUNABLE(MalusCaptMult, 166, 48, 256, 10)
TUNABLE(MalusCaptBase, 23, 0, 256, 12)
TUNABLE(MalusCaptMax, 1117, 512, 3072, 128)

// History gravity, in units of 1024
TUNABLE(GravityCont, 11, 4, 24, 1)
TUNABLE(GravityCapt, 9, 4, 24, 1)

// Quiet ordering weights, in 1/1024
TUNABLE(OrderMain, 1878, 512, 4096, 200)
TUNABLE(OrderCont1, 1465, 256, 2560, 100)
TUNABLE(OrderCont2, 1772, 256, 2560, 100)
TUNABLE(OrderCont4, 1027, 256, 2560, 100)
TUNABLE(OrderPawn, 2772, 512, 4096, 200)

// Evasion ordering weight, in 1/1024
TUNABLE(EvasionCont, 957, 256, 2560, 100)

// statScore weights, in 1/1024
TUNABLE(StatMain, 368, 256, 4096, 200)
TUNABLE(StatCont1, 1286, 256, 2560, 100)
TUNABLE(StatCont2, 1157, 256, 2560, 100)

// Static eval difference history
TUNABLE(EvalDiffMin, -368, -2000, -16, 80)
TUNABLE(EvalDiffMax, 368, 16, 2000, 80)
TUNABLE(EvalDiffOffset, 204, 0, 800, 30)
TUNABLE(EvalDiffMult, 64, 16, 192, 10)

// Move picker
TUNABLE(GoodQuietThreshold, -1838, -16000, 8000, 1000)
TUNABLE(ThreatMinor, 12865, 0, 30000, 1500)
TUNABLE(ThreatRook, 27581, 0, 50000, 2500)
TUNABLE(ThreatQueen, 46877, 0, 100000, 5000)
TUNABLE(CheckBonus, 10717, 0, 20000, 1000)
TUNABLE(TacticalMvv, 10, 2, 20, 1)
TUNABLE(BadCaptureSee, 41, 0, 150, 8)
TUNABLE(BadCaptureHist, 37, 0, 128, 6)

// Reverse futility pruning (RFP)
TUNABLE(RfpDepth, 8, 4, 12, 0.5)
TUNABLE(RfpMargin, 105, 60, 200, 7)
TUNABLE(RfpMarginImproving, 51, 20, 120, 5)

// Razoring
TUNABLE(RazorDepth, 4, 1, 6, 0.5)
TUNABLE(RazorMargin, 340, 200, 700, 25)

// Null move pruning (NMP)
TUNABLE(NmpDepth, 4, 0, 7, 0.5)
TUNABLE(NmpBase, 5, 2, 8, 0.5)
TUNABLE(NmpDepthMult, 378, 128, 640, 32)
TUNABLE(NmpEvalDiv, 153, 100, 400, 15)
TUNABLE(NmpEvalMax, 4, 1, 8, 0.5)
TUNABLE(NmpNearMissMargin, 49, 10, 150, 6)
TUNABLE(NmpMarginBase, 53, 0, 400, 30)
TUNABLE(NmpMarginDepthMult, 2131, 0, 20480, 480)

// ProbCut
TUNABLE(ProbCutDepth, 3, 2, 8, 0.5)
TUNABLE(ProbCutMargin, 129, 40, 300, 10)
TUNABLE(ProbCutImproving, 43, 0, 120, 6)
TUNABLE(ProbCutTtDepth, 4, 1, 5, 0.5)

// Move count pruning, in 1/1024
TUNABLE(LmpBase, 5198, 1024, 6144, 256)
TUNABLE(LmpImproving, 1016, 512, 2048, 64)
TUNABLE(LmpNotImproving, 127, 32, 1024, 40)

// Futility pruning
TUNABLE(FpLmrDepth, 7, 3, 10, 0.5)
TUNABLE(FpBase, 69, 30, 200, 8)
TUNABLE(FpDepthMargin, 113, 60, 200, 7)

// Captures futility pruning
TUNABLE(CapFpDepth, 10, 4, 12, 0.5)
TUNABLE(CapFpMargin, 88, 50, 200, 8)

// SEE Pruning
TUNABLE(SeeDepth, 11, 4, 12, 0.5)
TUNABLE(SeeTacticalMargin, 100, 40, 200, 8)
TUNABLE(SeeQuietMargin, 50, 20, 120, 5)

// Futility pruning history weights, in 1/1024
TUNABLE(FpHistMult, 28, 0, 64, 2.5)
TUNABLE(CapFpHistMult, 102, 0, 192, 8)

// History pruning
TUNABLE(HpDepth, 9, 2, 10, 0.5)
TUNABLE(HpMargin, 638, 64, 2048, 100)
TUNABLE(PrunePawn, 1211, 0, 2048, 100)

// Aspiration window
TUNABLE(AspDepth, 3, 2, 8, 0.5)
TUNABLE(AspDelta, 5, 3, 32, 2)
TUNABLE(AspScoreDiv, 69, 40, 300, 10)
TUNABLE(AspGrowth, 369, 128, 1024, 40)

// Internal Iterative Reduction (IIR)
TUNABLE(IirDepth, 9, 2, 12, 0.5)

// Check extension
TUNABLE(CheckExtDepth, 1, 0, 5, 0.5)

// Singular extensions
TUNABLE(SeDepth, 6, 3, 10, 0.5)
TUNABLE(SeTtPvDepth, 1, 0, 3, 0.5)
TUNABLE(SeTtDepth, 3, 1, 6, 0.5)
TUNABLE(SeMargin, 1323, 256, 3072, 100)
TUNABLE(SeSearchDepth, 478, 256, 768, 30)
TUNABLE(SeDoubleCorrMult, 344, 0, 768, 30)
TUNABLE(SeTripleCorrMult, 344, 0, 768, 30)
TUNABLE(SeDepthIncMax, 11, 8, 18, 0.5)
TUNABLE(SeDepthIncMargin, 2, -20, 40, 3)
TUNABLE(SeDoubleMargin, 0, 0, 150, 6)
TUNABLE(SeTripleMargin, 53, 10, 150, 6)
TUNABLE(SeNegTt, 1, -2, 2, 0.5)
TUNABLE(SeNegCut, 2, -2, 2, 0.5)

// Quiescence search
TUNABLE(QsFpMargin, 104, 30, 200, 8)
TUNABLE(QsSeeMargin, 11, -50, 100, 6)

// Correction history weights, in 1/1024
TUNABLE(CorrPawn, 1808, 256, 2048, 80)
TUNABLE(CorrNonPawn, 1174, 256, 2048, 80)
TUNABLE(CorrMinor, 1172, 256, 2048, 80)
TUNABLE(CorrMajor, 1091, 256, 2048, 80)
TUNABLE(CorrContPly2, 1573, 0, 2560, 80)
TUNABLE(CorrContPly3, 1151, 0, 2560, 80)
TUNABLE(CorrContPly4, 1073, 0, 2560, 80)
TUNABLE(CorrContPly5, 1111, 0, 2560, 80)

// Correction history update
TUNABLE(CorrUpdateBase, 0, 0, 4, 0.5)
TUNABLE(CorrUpdateMax, 11, 8, 32, 1.5)
TUNABLE(CorrLimit, 42, 16, 64, 3)

// Late move reduction (LMR)
TUNABLE(LmrQuietBase, 1051, 250, 1250, 50)
TUNABLE(LmrQuietScale, 413, 250, 700, 22)
TUNABLE(LmrTacticalBase, 147, -200, 800, 50)
TUNABLE(LmrTacticalScale, 168, 100, 500, 20)
TUNABLE(LmrPv, 1669, 0, 2560, 120)
TUNABLE(LmrInCheck, 1317, 0, 2560, 120)
TUNABLE(LmrNoTtPv, 1366, 0, 2560, 120)
TUNABLE(LmrTtTactical, 1317, 0, 2560, 120)
TUNABLE(LmrCutNode, 2305, 512, 4096, 180)
TUNABLE(LmrNotImproving, 1196, 0, 2560, 120)
TUNABLE(LmrChildCutoffs, 1717, 0, 2560, 120)
TUNABLE(LmrDeeperMargin, 41, 10, 150, 6)
TUNABLE(LmrShallowerMargin, 13, 0, 50, 3)

// LMR history weights, in 1/1024
TUNABLE(LmrQuietHist, 155, 64, 1024, 24)
TUNABLE(LmrCaptHist, 388, 64, 1024, 24)

// Time management
TUNABLE(TmHorizon, 50, 20, 80, 4)
TUNABLE(TmOptBase, 212, 40, 400, 16)
TUNABLE(TmOptGrowth, 27, 5, 80, 4)
TUNABLE(TmOptCap, 199, 100, 400, 16)
TUNABLE(TmMaxScale, 641, 300, 1000, 40)
TUNABLE(TmHardFrac, 792, 500, 950, 25)
TUNABLE(TmStabBase, 1392, 900, 1800, 50)
TUNABLE(TmStabSlope, 57, 20, 120, 6)
TUNABLE(TmInstab, 445, 0, 3000, 150)
TUNABLE(TmEffortBase, 1340, 1100, 2000, 50)
TUNABLE(TmEffortMul, 1326, 900, 1800, 50)
TUNABLE(TmFallPrev, 10, 0, 50, 3)
TUNABLE(TmFallIter, 10, 0, 50, 3)
TUNABLE(TmFallMin, 640, 300, 1000, 40)
TUNABLE(TmFallMax, 1920, 1000, 2500, 80)

} /* namespace Belette */

#endif /* TUNE_H_INCLUDED */
