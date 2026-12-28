#pragma once

#include <atomic>
#include <coroutine>
#include <exception>
#include <string>

struct SDL_Window;

namespace dao::runtime {

/// Signalled by the area coroutine on its worker thread when all CPU-side scene
/// loading is finished and it is about to touch SDL/Vulkan. The game shell keeps
/// animating the loading screen until this becomes true, joins the worker, and then
/// resumes the same coroutine on the main thread for presentation and the interactive
/// loop.
struct LoadingHandoff {
  std::atomic<bool> scene_ready{false};
};

/// Set when a script in the interactive session called ``DoAreaTransition``. The
/// host reloads ``area`` starting at the named waypoint instead of leaving the area.
struct AreaTransitionOutcome {
  bool requested = false;
  std::string area;
  std::string waypoint;
  /// Set by the in-game pause menu's Load Game entry: the host reloads the
  /// viewer at this save file instead of returning to the main menu.
  std::string load_save;
  /// Set by Exit Game -> Exit: the host returns to the main menu.
  bool return_to_menu = false;
  /// Video resolution applied in-game (0 = unchanged), so the host reuses the
  /// same back-buffer size for the next area/menu.
  int width = 0;
  int height = 0;
};

/// Coroutine handle for one interactive area-view run. It can be resumed on a worker
/// thread until the loading handoff and then resumed on the main thread, preserving
/// the loaded scene in its coroutine frame.
class AreaViewTask {
 public:
  struct promise_type {
    int result = 0;
    std::exception_ptr exception;
    AreaViewTask get_return_object() noexcept;
    std::suspend_always initial_suspend() noexcept { return {}; }
    std::suspend_always final_suspend() noexcept { return {}; }
    void return_value(int value) noexcept { result = value; }
    void unhandled_exception() noexcept { exception = std::current_exception(); }
  };

  AreaViewTask() = default;
  explicit AreaViewTask(std::coroutine_handle<promise_type> handle) : handle_(handle) {}
  ~AreaViewTask() {
    if (handle_) {
      handle_.destroy();
    }
  }
  AreaViewTask(const AreaViewTask&) = delete;
  AreaViewTask& operator=(const AreaViewTask&) = delete;
  AreaViewTask(AreaViewTask&& other) noexcept : handle_(other.handle_) {
    other.handle_ = {};
  }
  AreaViewTask& operator=(AreaViewTask&& other) noexcept {
    if (this != &other) {
      if (handle_) {
        handle_.destroy();
      }
      handle_ = other.handle_;
      other.handle_ = {};
    }
    return *this;
  }

  [[nodiscard]] bool done() const noexcept { return !handle_ || handle_.done(); }
  void resume() {
    if (handle_) {
      handle_.resume();
    }
  }
  [[nodiscard]] int result() const {
    if (!handle_) {
      return 0;
    }
    if (handle_.promise().exception) {
      std::rethrow_exception(handle_.promise().exception);
    }
    return handle_.promise().result;
  }

 private:
  std::coroutine_handle<promise_type> handle_;
};

inline AreaViewTask AreaViewTask::promise_type::get_return_object() noexcept {
  return AreaViewTask(std::coroutine_handle<promise_type>::from_promise(*this));
}

/// Entry point of the interactive area viewer. When ``shared_window`` is non-null,
/// the viewer renders into that existing window and leaves it alive on return, so
/// the game shell can show the menu and the world in the same OS window.
///
/// The returned coroutine is initially suspended. Resume it on a worker thread with
/// a non-null ``handoff`` to do CPU loading in the background; it suspends once at
/// the handoff point, and the main thread then resumes it for Vulkan/SDL work.
[[nodiscard]] AreaViewTask run_area_view(int argc, char** argv,
                                         SDL_Window* shared_window = nullptr,
                                         LoadingHandoff* handoff = nullptr,
                                         AreaTransitionOutcome* transition = nullptr);

}  // namespace dao::runtime
