#include "core/engine.hpp"

#include <SDL.h>
#include <cmath>

// Minimal game: a screen that cycles color over time, to prove
// the core loop, events and rendering path work.
class TestGame : public onengine::Game {
public:
    explicit TestGame(onengine::Engine& engine) : engine_(engine) {}

    bool init() override {
        renderer_ = SDL_CreateRenderer(engine_.window(), -1,
                                       SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
        if (!renderer_) {
            renderer_ = SDL_CreateRenderer(engine_.window(), -1, 0);
        }
        return renderer_ != nullptr;
    }

    void update(double dt) override { time_ += dt; }

    void render() override {
        Uint8 r = static_cast<Uint8>(127 + 127 * std::sin(time_));
        Uint8 g = static_cast<Uint8>(127 + 127 * std::sin(time_ + 2.0));
        Uint8 b = static_cast<Uint8>(127 + 127 * std::sin(time_ + 4.0));
        SDL_SetRenderDrawColor(renderer_, r, g, b, 255);
        SDL_RenderClear(renderer_);
        SDL_RenderPresent(renderer_);
    }

    void shutdown() override {
        if (renderer_) SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }

    void onEvent(const SDL_Event& e) override {
        if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) {
            engine_.requestQuit();
        }
    }

private:
    onengine::Engine& engine_;
    SDL_Renderer* renderer_ = nullptr;
    double time_ = 0.0;
};

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    onengine::Engine engine("Ocarina Native Engine", 960, 540);
    TestGame game(engine);
    return engine.run(game);
}
