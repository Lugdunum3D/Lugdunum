#pragma once

// Ordered image graph for the graphics submission between glow transfer and HDR.
// Physical images are supplied per frame. Only the access plan is shared.
namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {
namespace BloomGraph {

enum Image { Unused, Scene, Full, FullTemp, Half, HalfTemp, Blend, ImageCount };
enum class Op { Horizontal, Vertical, Composite, Export };

struct Pass {
    Op op;
    Image output;
    Image inputs[3];
};

constexpr Pass passes[] = {
    {Op::Horizontal, FullTemp, {Full}},
    {Op::Vertical, Full, {FullTemp}},
    {Op::Horizontal, HalfTemp, {Half}},
    {Op::Vertical, Half, {HalfTemp}},
    {Op::Composite, Blend, {Scene, Full, Half}},
    {Op::Export, Unused, {Blend}} // Sampled by the following HDR submission.
};
constexpr unsigned passCount = sizeof(passes) / sizeof(passes[0]);

// Fold the declared reads and writes into transitions. The two blits have
// already populated Full/Half and the transfer submission has cleared Blend.
struct Transitions {
    bool sample[3]{};
    bool color{false};
};

struct Plan {
    Transitions before[passCount]{};
    bool valid{false};
};

constexpr Plan compile(const Pass (&graph)[passCount]) {
    // Transfer leaves the two temporary targets and the cleared Blend in
    // attachment layout. The blits must be consumed before we overwrite them.
    enum State { Attachment, Blit, Color, Sampled };
    State state[ImageCount]{};
    state[Scene] = Color;
    state[Full] = state[Half] = Blit;
    Plan plan{};
    for (unsigned i = 0; i < passCount; ++i) {
        const auto& pass = graph[i];
        const bool exporting = pass.op == Op::Export;
        if (exporting != (i == passCount - 1) || exporting != (pass.output == Unused) ||
            pass.output == Scene || pass.output >= ImageCount || (exporting && pass.inputs[0] != Blend) ||
            (pass.op == Op::Composite) != (pass.output == Blend) ||
            (pass.op == Op::Composite && state[Blend] != Attachment)) {
            return {};
        }
        for (unsigned j = 0; j < 3; ++j) {
            const Image input = pass.inputs[j];
            if (j != 0 && pass.op != Op::Composite) {
                if (input != Unused) {
                    return {};
                }
                continue;
            }
            if (input == Unused || input >= ImageCount || state[input] == Attachment || input == pass.output ||
                (j > 0 && input == pass.inputs[0]) || (j == 2 && input == pass.inputs[1])) {
                return {};
            }
            plan.before[i].sample[j] = state[input] == Color;
            state[input] = Sampled;
        }
        if (!exporting) {
            // A second write before the previous result is consumed is a graph error.
            if (state[pass.output] == Color || state[pass.output] == Blit) {
                return {};
            }
            plan.before[i].color = state[pass.output] == Sampled;
            state[pass.output] = Color;
        }
    }

    // The existing next-frame transfer commands expect all six images sampled.
    for (unsigned i = Scene; i < ImageCount; ++i) {
        if (state[i] != Sampled) {
            return {};
        }
    }
    plan.valid = true;
    return plan;
}

constexpr Plan plan = compile(passes);
static_assert(plan.valid, "Invalid Bloom image dependencies or exit layouts");

} // BloomGraph
} // Render
} // Vulkan
} // Graphics
} // lug
