#pragma once

#include <SDL.h>

namespace onengine {

// Core engine: owns the window and runs a fixed-timestep loop.
// Game code plugs in through the Game interface below.
class Game {
public:
    virtual ~Game() = default;
    virtual bool init() = 0;
    virtual void update(double dt) = 0;
    virtual void render() = 0;
    virtual void shutdown() = 0;
    virtual void onEvent(const SDL_Event& e) { (void)e; }
};

class Engine {
public:
    Engine(const char* title, int width, int height);
    ~Engine();

    // Runs until quit is requested. Returns process exit code.
    int run(Game& game);

    void requestQuit() { running_ = false; }
    SDL_Window* window() const { return window_; }

private:
    SDL_Window* window_ = nullptr;
    SDL_GLContext glContext_ = nullptr;
    bool running_ = false;
    bool ok_ = false;
};

}  // namespace onengine
