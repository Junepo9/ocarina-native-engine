#pragma once

#include <algorithm>

namespace onengine {

// Accumulates variable frame times and emits fixed-size simulation ticks.
// Also computes an interpolation alpha in [0, 1) for smooth rendering between ticks.
class FixedTimestep {
public:
    static constexpr double kDefaultFixedStep = 1.0 / 30.0;  // 30 Hz simulation
    static constexpr double kDefaultMaxFrame = 0.25;         // clamp to avoid spiral of death

    explicit FixedTimestep(double fixedStep = kDefaultFixedStep,
                           double maxFrame = kDefaultMaxFrame)
        : fixedStep_(fixedStep > 0.0 ? fixedStep : kDefaultFixedStep),
          maxFrame_(maxFrame >= fixedStep_ ? maxFrame : fixedStep_) {}

    // Feeds a raw frame delta (in seconds) into the accumulator.
    // Non-positive values are ignored; large values are clamped to maxFrame_.
    void addFrameTime(double rawFrameSeconds) {
        if (rawFrameSeconds <= 0.0) {
            return;
        }
        accumulator_ += std::min(rawFrameSeconds, maxFrame_);
    }

    // Consumes one fixed simulation step if enough time has accumulated.
    bool consumeStep() {
        if (accumulator_ + 1e-12 < fixedStep_) {
            return false;
        }
        accumulator_ = std::max(0.0, accumulator_ - fixedStep_);
        return true;
    }

    // Interpolation factor in [0, 1) representing progress toward the next tick.
    double alpha() const {
        return std::clamp(accumulator_ / fixedStep_, 0.0, 1.0);
    }

    double fixedStep() const { return fixedStep_; }
    double maxFrame() const { return maxFrame_; }
    double accumulator() const { return accumulator_; }

    void reset() { accumulator_ = 0.0; }

private:
    double fixedStep_;
    double maxFrame_;
    double accumulator_ = 0.0;
};

}  // namespace onengine
