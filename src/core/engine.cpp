#include "core/engine.hpp"

#include <algorithm>
#include <cstdio>

namespace onengine {

namespace {
constexpr double kFixedStep = 1.0 / 30.0;   // 30 updates per second
constexpr double kMaxFrame = 0.25;          // clamp to avoid spiral of death
}

Engine::Engine(const char* title, int width, int height) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return;
    }

    window_ = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                               width, height,
                               SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!window_) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return;
    }

    ok_ = true;
}

Engine::~Engine() {
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
}

int Engine::run(Game& game) {
    if (!ok_) return 1;
    if (!game.init()) return 1;

    running_ = true;
    Uint64 freq = SDL_GetPerformanceFrequency();
    Uint64 last = SDL_GetPerformanceCounter();
    double accumulator = 0.0;

    while (running_) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) running_ = false;
            game.onEvent(e);
        }

        Uint64 now = SDL_GetPerformanceCounter();
        double frame = static_cast<double>(now - last) / static_cast<double>(freq);
        last = now;
        accumulator += std::min(frame, kMaxFrame);

        while (accumulator >= kFixedStep) {
            game.update(kFixedStep);
            accumulator -= kFixedStep;
        }

        game.render();
    }

    game.shutdown();
    return 0;
}

}  // namespace onengine
