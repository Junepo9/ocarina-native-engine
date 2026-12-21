#pragma once

#include "core/input.hpp"
#include "core/timestep.hpp"

#include <SDL.h>

#include <cstdint>

namespace onengine {

// Configuration for Engine construction.
struct EngineConfig {
    const char* title = "Ocarina Native Engine";
    int width = 960;
    int height = 540;
    double fixedStep = FixedTimestep::kDefaultFixedStep;
    double maxFrameTime = FixedTimestep::kDefaultMaxFrame;
};

// Core engine: owns the window, tracks input, and runs a fixed-timestep loop.
// Game code plugs in through the Game interface below.
class Game {
public:
    virtual ~Game() = default;

    // Called once before the main loop starts. If init() returns false,
    // init() must release any partial resources it allocated; shutdown() is not called.
    virtual bool init() = 0;

    // Called at a fixed rate (default 30 Hz) with dt == Engine::fixedStep().
    virtual void update(double dt) = 0;

    // Called once per rendered frame. alpha is in [0, 1) and represents progress
    // between the previous and next fixed update for smooth interpolation.
    virtual void render(double alpha) = 0;

    // Called once after the main loop ends (only if init() succeeded).
    virtual void shutdown() = 0;

    virtual void onEvent(const SDL_Event& e) { (void)e; }
};

class Engine {
public:
    Engine(const char* title, int width, int height);
    explicit Engine(const EngineConfig& config);
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;

    // Runs until quit is requested (or maxFrames is reached). Returns process exit code.
    int run(Game& game);

    void requestQuit() { running_ = false; }
    void setMaxFrames(std::uint64_t maxFrames) { maxFrames_ = maxFrames; }

    // Software frame cap in Hz used when no vsync is active (0 disables sleeping).
    void setFrameCapHz(double hz) { frameCapHz_ = hz > 0.0 ? hz : 0.0; }

    bool isOk() const { return ok_; }
    double fixedStep() const { return timestep_.fixedStep(); }
    SDL_Window* window() const { return window_; }
    const InputState& input() const { return input_; }

private:
    void initWindow(const EngineConfig& config);

    SDL_Window* window_ = nullptr;
    FixedTimestep timestep_;
    InputState input_;
    std::uint64_t maxFrames_ = 0;
    double frameCapHz_ = 0.0;
    bool sdlInitialized_ = false;
    bool running_ = false;
    bool ok_ = false;
};

}  // namespace onengine
