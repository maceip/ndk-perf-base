#pragma once

#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_window.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "digit_image.h"
#include "hint_session.h"
#include "renderer.h"

struct WindowReleaser {
  void operator()(ANativeWindow* window) const {
    ANativeWindow_release(window);
  }
};
using Window = std::unique_ptr<ANativeWindow, WindowReleaser>;

// Draws strokes and recognizes the digit they make, on a thread of its own. It
// draws at most once per screen refresh, and not at all if nothing changed.
class DigitCanvas {
 public:
  // These are called on the canvas's thread.
  struct Listener {
    // Has no value when the canvas is empty.
    std::function<void(std::optional<int>)> on_digit_changed;
    // The device doesn't have Vulkan 1.3, so nothing will be drawn.
    std::function<void()> on_unsupported;
  };

  explicit DigitCanvas(Listener listener);
  ~DigitCanvas();

  DigitCanvas(const DigitCanvas&) = delete;
  DigitCanvas& operator=(const DigitCanvas&) = delete;

  // With no window, waits until the canvas has stopped using the current one.
  void set_window(Window window);
  void set_style(float radius, const Color& background, const Color& ink);
  void add(const Segment& segment);
  void clear();

 private:
  void run();
  void on_frame();
  void request_frame();
  void recognize();
  // Tells the thread that something changed.
  void changed();

  const Listener listener_;

  std::mutex mutex_;
  std::condition_variable window_adopted_;
  // Everything down to the next blank line is guarded by mutex_, and is how the
  // other threads tell the canvas's thread what to do.
  ALooper* looper_ = nullptr;
  bool quit_ = false;
  bool dirty_ = false;
  bool new_window_ = false;
  Window next_window_;
  bool clear_ = false;
  std::vector<Segment> added_;
  float radius_ = 1.0f;
  Color background_ = {};
  Color ink_ = {};

  // The rest is only used by the canvas's thread.
  std::unique_ptr<Renderer> renderer_;
  Window window_;
  AChoreographer* choreographer_ = nullptr;
  bool frame_requested_ = false;
  std::vector<Segment> strokes_;
  std::optional<int> digit_;
  std::optional<HintSession> hint_session_;

  std::thread thread_;
};
