#include "core/engine.hpp"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int kWindowWidth = 960;
constexpr int kWindowHeight = 540;
constexpr double kFallbackFrameCapHz = 60.0;

double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}

void printUsage(const char* prog) {
    std::printf(
        "Usage: %s [options]\n"
        "\n"
        "Options:\n"
        "  --frames <N>   Exit cleanly after rendering N frames (useful for smoke tests)\n"
        "  --help         Show this help message\n"
        "\n"
        "Controls:\n"
        "  WASD / Arrows  Move square\n"
        "  R              Reset position\n"
        "  Esc            Quit\n",
        prog);
}

bool parseMaxFrames(const char* value, std::uint64_t& out) {
    if (!value || value[0] == '\0' || value[0] == '-') {
        return false;
    }
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(value, &end, 10);
    if (!end || *end != '\0' || parsed == 0) {
        return false;
    }
    out = static_cast<std::uint64_t>(parsed);
    return true;
}

// Interactive test game: smooth color cycling + interpolated keyboard-controlled square
// to prove the fixed-timestep loop, interpolation, input, and rendering path work.
class TestGame : public onengine::Game {
public:
    explicit TestGame(onengine::Engine& engine) : engine_(engine) {}

    ~TestGame() override { shutdown(); }

    bool init() override {
        renderer_ = SDL_CreateRenderer(engine_.window(), -1,
                                       SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!renderer_) {
            renderer_ = SDL_CreateRenderer(engine_.window(), -1, 0);
            if (renderer_) {
                // Prevent 100% CPU spin when running without vsync.
                engine_.setFrameCapHz(kFallbackFrameCapHz);
            }
        }
        if (!renderer_) {
            std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
            return false;
        }
        resetPlayer();
        return true;
    }

    void update(double dt) override {
        prevTime_ = time_;
        prevX_ = x_;
        prevY_ = y_;
        time_ += dt;

        const auto& input = engine_.input();
        if (input.wasPressed(SDL_SCANCODE_R)) {
            resetPlayer();
            return;
        }

        double dx = 0.0;
        double dy = 0.0;
        if (input.isDown(SDL_SCANCODE_A) || input.isDown(SDL_SCANCODE_LEFT)) dx -= 1.0;
        if (input.isDown(SDL_SCANCODE_D) || input.isDown(SDL_SCANCODE_RIGHT)) dx += 1.0;
        if (input.isDown(SDL_SCANCODE_W) || input.isDown(SDL_SCANCODE_UP)) dy -= 1.0;
        if (input.isDown(SDL_SCANCODE_S) || input.isDown(SDL_SCANCODE_DOWN)) dy += 1.0;

        if (dx != 0.0 && dy != 0.0) {
            constexpr double kInvSqrt2 = 0.7071067811865475;
            dx *= kInvSqrt2;
            dy *= kInvSqrt2;
        }

        int winW = kWindowWidth;
        int winH = kWindowHeight;
        SDL_GetWindowSize(engine_.window(), &winW, &winH);

        constexpr double kSpeed = 300.0;
        x_ = std::clamp(x_ + dx * kSpeed * dt, kHalfSize,
                        std::max(kHalfSize, static_cast<double>(winW) - kHalfSize));
        y_ = std::clamp(y_ + dy * kSpeed * dt, kHalfSize,
                        std::max(kHalfSize, static_cast<double>(winH) - kHalfSize));
    }

    void render(double alpha) override {
        const double t = lerp(prevTime_, time_, alpha);
        const auto toChannel = [](double v) -> Uint8 {
            return static_cast<Uint8>(std::clamp(std::lround(127.5 + 127.5 * std::sin(v)), 0L, 255L));
        };

        SDL_SetRenderDrawColor(renderer_, toChannel(t), toChannel(t + 2.0), toChannel(t + 4.0), 255);
        SDL_RenderClear(renderer_);

        const double drawX = lerp(prevX_, x_, alpha);
        const double drawY = lerp(prevY_, y_, alpha);
        const SDL_Rect rect{
            static_cast<int>(std::lround(drawX - kHalfSize)),
            static_cast<int>(std::lround(drawY - kHalfSize)),
            static_cast<int>(kHalfSize * 2.0),
            static_cast<int>(kHalfSize * 2.0),
        };
        SDL_SetRenderDrawColor(renderer_, 255, 255, 255, 255);
        SDL_RenderFillRect(renderer_, &rect);
        SDL_SetRenderDrawColor(renderer_, 20, 20, 20, 255);
        SDL_RenderDrawRect(renderer_, &rect);

        SDL_RenderPresent(renderer_);
    }

    void shutdown() override {
        if (renderer_) {
            SDL_DestroyRenderer(renderer_);
            renderer_ = nullptr;
        }
    }

    void onEvent(const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) {
            engine_.requestQuit();
        }
    }

private:
    static constexpr double kHalfSize = 24.0;

    void resetPlayer() {
        int winW = kWindowWidth;
        int winH = kWindowHeight;
        SDL_GetWindowSize(engine_.window(), &winW, &winH);
        x_ = static_cast<double>(winW) * 0.5;
        y_ = static_cast<double>(winH) * 0.5;
        prevX_ = x_;
        prevY_ = y_;
    }

    onengine::Engine& engine_;
    SDL_Renderer* renderer_ = nullptr;
    double prevTime_ = 0.0;
    double time_ = 0.0;
    double prevX_ = 0.0;
    double prevY_ = 0.0;
    double x_ = 0.0;
    double y_ = 0.0;
};

}  // namespace

int main(int argc, char* argv[]) {
    std::uint64_t maxFrames = 0;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            printUsage(argv[0]);
            return 0;
        }
        if (std::strcmp(argv[i], "--frames") == 0) {
            if (i + 1 >= argc || !parseMaxFrames(argv[++i], maxFrames)) {
                std::fprintf(stderr, "Error: --frames requires a positive integer.\n");
                return 2;
            }
        } else {
            std::fprintf(stderr, "Error: unknown option '%s'. Use --help for usage.\n", argv[i]);
            return 2;
        }
    }

    onengine::Engine engine("Ocarina Native Engine", kWindowWidth, kWindowHeight);
    engine.setMaxFrames(maxFrames);
    TestGame game(engine);
    return engine.run(game);
}
