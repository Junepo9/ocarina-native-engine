#include "core/engine.hpp"

#include <cstdio>

namespace onengine {

Engine::Engine(const char* title, int width, int height)
    : Engine(EngineConfig{title, width, height,
                          FixedTimestep::kDefaultFixedStep,
                          FixedTimestep::kDefaultMaxFrame}) {}

Engine::Engine(const EngineConfig& config)
    : timestep_(config.fixedStep, config.maxFrameTime) {
    initWindow(config);
}

void Engine::initWindow(const EngineConfig& config) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return;
    }
    sdlInitialized_ = true;

    const char* title = config.title ? config.title : "Ocarina Native Engine";
    const int width = config.width > 0 ? config.width : 960;
    const int height = config.height > 0 ? config.height : 540;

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
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    if (sdlInitialized_) {
        SDL_Quit();
        sdlInitialized_ = false;
    }
}

int Engine::run(Game& game) {
    if (!ok_) {
        return 1;
    }

    input_.reset();
    timestep_.reset();

    if (!game.init()) {
        return 1;
    }

    running_ = true;
    const Uint64 freq = SDL_GetPerformanceFrequency();
    if (freq == 0) {
        std::fprintf(stderr, "SDL_GetPerformanceFrequency returned 0\n");
        game.shutdown();
        return 1;
    }

    Uint64 last = SDL_GetPerformanceCounter();
    std::uint64_t frames = 0;

    while (running_) {
        const Uint64 frameStart = SDL_GetPerformanceCounter();
        const double frameSeconds =
            static_cast<double>(frameStart - last) / static_cast<double>(freq);
        last = frameStart;

        input_.beginFrame();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                running_ = false;
            }
            input_.handleEvent(e);
            game.onEvent(e);
        }

        timestep_.addFrameTime(frameSeconds);
        while (timestep_.consumeStep()) {
            game.update(timestep_.fixedStep());
        }

        game.render(timestep_.alpha());
        ++frames;

        if (maxFrames_ > 0 && frames >= maxFrames_) {
            running_ = false;
        } else if (running_ && frameCapHz_ > 0.0) {
            const double targetSeconds = 1.0 / frameCapHz_;
            const Uint64 frameEnd = SDL_GetPerformanceCounter();
            const double elapsed =
                static_cast<double>(frameEnd - frameStart) / static_cast<double>(freq);
            if (elapsed < targetSeconds) {
                const auto delayMs =
                    static_cast<Uint32>((targetSeconds - elapsed) * 1000.0);
                if (delayMs > 0) {
                    SDL_Delay(delayMs);
                }
            }
        }
    }

    game.shutdown();
    return 0;
}

}  // namespace onengine
