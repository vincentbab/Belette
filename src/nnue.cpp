#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <span>
#include "incbin.h"
#include "mantaray/MantaRay.h"
#include "nnue.h"
#include "position.h"

INCBIN(Network, EVALFILE);

namespace Belette::NNUE {

constexpr auto Architecture() {
    using namespace MantaRay;

    using Stack = MaterialCount<8>;

    auto [stm, ntm] = Input<KingBuckets<Mirrored({})>>();

    auto l0 = Affine(768, 1536, Weights<i16>(255, Clip(1.98)), Biases<i16>(255, Clip(1.98)));
    auto l1 = Affine(1536, 8 * 32, Weights<i08>(64, Clip(-128.0 / 64, 127.0 / 64)).RowMajor().Stored<f32>(), Biases<i32>(Ratio(65025, 512)).Stored<f32>(), ShiftRight(6));
    auto l2 = Affine(64, 8 * 32, Weights<i08>(64, Clip(-128.0 / 64, 127.0 / 64)).RowMajor().Stored<f32>(), Biases<i32>(Ratio(65025, 512)).Stored<f32>(), ShiftRight(6));
    auto l3 = Affine(128, 8, Weights<i08>(64, Clip(-128.0 / 64, 127.0 / 64)).RowMajor().Stored<f32>(), Biases<f32>(), Dequantize());

    auto ft = [&](const auto &x) { return Pairwise(ClippedReLU(l0(x))) >> 9; };

    constexpr f64 one = 65024.0 / 65025;

    auto y1 = Select<Stack>(l1(Concat(ft(stm), ft(ntm))));
    auto c1 = Clamp(y1, -one, one);
    auto h1 = Concat(ClippedReLU(y1, 0, one), Divide(MantaRay::Square(c1) << 9, 65025));
    auto y2 = Select<Stack>(l2(h1));
    auto c2 = Clamp(y2, -one, one);
    auto h2 = Concat(ClippedReLU(y2, 0, one), Divide(MantaRay::Square(c2) << 9, 65025));

    return Output(Select<Stack>(l3(Concat(h2, h1))), 400);
}

using Network = MantaRay::Network<Architecture>;
using Stack = MantaRay::AccumulatorStack<Architecture, MAX_PLY + 1>;

static std::unique_ptr<Network> network;

struct Board {
    const Position &pos;

    MantaRay::u64 Pieces(MantaRay::u08 side, MantaRay::Piece p) const { return pos.getPiecesBB(Side(side), PieceType(int(p) + 1)); }
    MantaRay::u08 King(MantaRay::u08 side) const { return MantaRay::u08(pos.getKingSquare(Side(side))); }
    MantaRay::u64 Occupied() const { return pos.getPiecesBB(); }
    MantaRay::u08 SideToMove() const { return MantaRay::u08(pos.getSideToMove()); }
};

static inline MantaRay::Piece pieceOf(Piece p) { return MantaRay::Piece(pieceType(p) - 1); }

void init() {
    network = std::make_unique<Network>();

    const auto result = network->Load(std::span(reinterpret_cast<const std::byte*>(gNetworkData), gNetworkSize));
    if (!result) {
        const auto message = result.Message();
        std::fprintf(stderr, "Invalid network file %s: %.*s\n", EVALFILE, int(message.size()), message.data());
        std::exit(EXIT_FAILURE);
    }
}

struct AccumulatorStack::Impl {
    Stack stack{*network};
};

AccumulatorStack::AccumulatorStack() : impl(std::make_unique<Impl>()) {}
AccumulatorStack::~AccumulatorStack() = default;

void AccumulatorStack::reset(const Position &pos) {
    impl->stack.Reset(Board{pos});
}

void AccumulatorStack::push(const DirtyPiece &dp) {
    MantaRay::PieceDelta delta;
    for (int i = 0; i < dp.nSub; i++) delta.Remove(pieceOf(dp.sub[i].p), MantaRay::u08(side(dp.sub[i].p)), MantaRay::u08(dp.sub[i].sq));
    for (int i = 0; i < dp.nAdd; i++) delta.Insert(pieceOf(dp.add[i].p), MantaRay::u08(side(dp.add[i].p)), MantaRay::u08(dp.add[i].sq));
    impl->stack.Push(delta);
}

void AccumulatorStack::pop() {
    impl->stack.Pop();
}

int AccumulatorStack::evaluate(const Position &pos) {
    return impl->stack.Evaluate(Board{pos});
}

int evaluate(const Position &pos) {
    static thread_local std::unique_ptr<Stack> stack;
    if (!stack) stack = std::make_unique<Stack>(*network);

    stack->Reset(Board{pos});
    return stack->Evaluate(Board{pos});
}

} /* namespace Belette::NNUE */
