#include "core/engine.hpp"
#include "core/input.hpp"
#include "core/timestep.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void check(bool condition, const char* expr, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++gFailures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testFixedTimestep() {
    onengine::FixedTimestep ts(1.0 / 30.0, 0.25);

    // Non-positive frame deltas are ignored.
    ts.addFrameTime(0.0);
    ts.addFrameTime(-0.5);
    CHECK(!ts.consumeStep());
    CHECK(ts.alpha() == 0.0);

    // Exact single step.
    ts.addFrameTime(1.0 / 30.0);
    CHECK(ts.consumeStep());
    CHECK(!ts.consumeStep());
    CHECK(std::fabs(ts.alpha()) < 1e-9);

    // Half step leaves alpha ~0.5.
    ts.addFrameTime(1.0 / 60.0);
    CHECK(!ts.consumeStep());
    CHECK(std::fabs(ts.alpha() - 0.5) < 1e-6);

    // Adding another half step produces a full step.
    ts.addFrameTime(1.0 / 60.0);
    CHECK(ts.consumeStep());
    CHECK(!ts.consumeStep());

    // Spiral-of-death clamping: huge delta clamped to maxFrame (0.25 s -> 7 steps at 30 Hz).
    ts.reset();
    ts.addFrameTime(5.0);
    int steps = 0;
    while (ts.consumeStep()) {
        ++steps;
    }
    CHECK(steps == 7);
    CHECK(ts.alpha() >= 0.0 && ts.alpha() < 1.0);
}

void testInputState() {
    onengine::InputState input;

    SDL_Event down{};
    down.type = SDL_KEYDOWN;
    down.key.keysym.scancode = SDL_SCANCODE_W;
    down.key.repeat = 0;

    input.beginFrame();
    input.handleEvent(down);
    CHECK(input.isDown(SDL_SCANCODE_W));
    CHECK(input.wasPressed(SDL_SCANCODE_W));
    CHECK(!input.wasReleased(SDL_SCANCODE_W));

    // Next frame with OS key repeat should keep isDown true, but not re-trigger wasPressed.
    SDL_Event repeat = down;
    repeat.key.repeat = 1;
    input.beginFrame();
    input.handleEvent(repeat);
    CHECK(input.isDown(SDL_SCANCODE_W));
    CHECK(!input.wasPressed(SDL_SCANCODE_W));

    // Release clears isDown and sets wasReleased.
    SDL_Event up{};
    up.type = SDL_KEYUP;
    up.key.keysym.scancode = SDL_SCANCODE_W;
    input.beginFrame();
    input.handleEvent(up);
    CHECK(!input.isDown(SDL_SCANCODE_W));
    CHECK(input.wasReleased(SDL_SCANCODE_W));

    // Next frame clears wasReleased.
    input.beginFrame();
    CHECK(!input.wasReleased(SDL_SCANCODE_W));
}

class MockGame : public onengine::Game {
public:
    explicit MockGame(bool initShouldSucceed) : initShouldSucceed_(initShouldSucceed) {}

    bool init() override {
        ++initCalls;
        return initShouldSucceed_;
    }

    void update(double dt) override {
        ++updateCalls;
        totalDt += dt;
    }

    void render(double alpha) override {
        ++renderCalls;
        alphas.push_back(alpha);
    }

    void shutdown() override { ++shutdownCalls; }

    int initCalls = 0;
    int updateCalls = 0;
    int renderCalls = 0;
    int shutdownCalls = 0;
    double totalDt = 0.0;
    std::vector<double> alphas;

private:
    bool initShouldSucceed_;
};

void testEngineLifecycle() {
    {
        onengine::Engine engine("Test Engine", 320, 240);
        CHECK(engine.isOk());
        engine.setMaxFrames(3);
        engine.setFrameCapHz(120.0);

        MockGame game(true);
        CHECK(engine.run(game) == 0);
        CHECK(game.initCalls == 1);
        CHECK(game.renderCalls == 3);
        CHECK(game.shutdownCalls == 1);
        for (double a : game.alphas) {
            CHECK(a >= 0.0 && a <= 1.0);
        }
    }

    {
        onengine::Engine engine("Test Engine Fail Init", 320, 240);
        CHECK(engine.isOk());

        MockGame game(false);
        CHECK(engine.run(game) == 1);
        CHECK(game.initCalls == 1);
        CHECK(game.renderCalls == 0);
        CHECK(game.shutdownCalls == 0);
    }
}

}  // namespace

int main() {
    testFixedTimestep();
    testInputState();
    testEngineLifecycle();

    if (gFailures == 0) {
        std::printf("All tests passed.\n");
        return 0;
    }
    std::fprintf(stderr, "%d check(s) failed.\n", gFailures);
    return 1;
}
