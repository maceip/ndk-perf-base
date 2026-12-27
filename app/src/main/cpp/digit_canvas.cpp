#include "digit_canvas.h"

#include <pthread.h>

#include <algorithm>
#include <utility>

#include "digit_network.h"
#include "rasterize.h"

namespace {

// ANativeWindow uses byte order RGBA. The SurfaceView is opaque.
uint32_t rgba(const Color& color) {
  const auto byte = [](float channel) {
    return static_cast<uint32_t>(channel * 255.0f + 0.5f);
  };
  return byte(color[0]) | (byte(color[1]) << 8) | (byte(color[2]) << 16) |
         0xff000000u;
}

void draw_software(ANativeWindow* window, std::span<const Segment> strokes,
                   float radius, const Color& background, const Color& ink) {
  ANativeWindow_Buffer buffer;
  if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return;
  if (buffer.format == WINDOW_FORMAT_RGBA_8888 ||
      buffer.format == WINDOW_FORMAT_RGBX_8888) {
    auto* pixels = static_cast<uint32_t*>(buffer.bits);
    const auto paper = rgba(background);
    const auto pen = rgba(ink);
    for (int y = 0; y < buffer.height; ++y) {
      std::fill_n(pixels + y * buffer.stride, buffer.width, paper);
    }
    const float x = buffer.width / 2.0f;
    const float y = buffer.height / 2.0f;
    for (const auto& s : strokes) {
      rasterize({s.x0 + x, s.y0 + y, s.x1 + x, s.y1 + y}, radius, buffer.width,
                buffer.height, [&](size_t row, size_t col, float coverage) {
                  auto& pixel = pixels[row * buffer.stride + col];
                  const float alpha = coverage * ink[3];
                  if (alpha >= 1.0f) {
                    pixel = pen;
                  } else {
                    Color blended{};
                    for (int i = 0; i < 3; ++i) {
                      const float old = ((pixel >> (i * 8)) & 255) / 255.0f;
                      blended[i] = old + alpha * (ink[i] - old);
                    }
                    pixel = rgba(blended);
                  }
                });
    }
  }
  ANativeWindow_unlockAndPost(window);
}

}  // namespace

using Clock = std::chrono::steady_clock;

DigitCanvas::DigitCanvas(Listener listener)
    : listener_(std::move(listener)), thread_([this] { run(); }) {}

DigitCanvas::~DigitCanvas() {
  {
    const std::lock_guard lock(mutex_);
    quit_ = true;
    changed();
  }
  thread_.join();
}

void DigitCanvas::set_window(Window window) {
  std::unique_lock lock(mutex_);
  const bool wait = window == nullptr;
  next_window_ = std::move(window);
  new_window_ = true;
  changed();
  if (wait) window_adopted_.wait(lock, [this] { return !new_window_; });
}

void DigitCanvas::set_style(float radius, const Color& background,
                            const Color& ink) {
  const std::lock_guard lock(mutex_);
  radius_ = radius;
  background_ = background;
  ink_ = ink;
  changed();
}

void DigitCanvas::add(const Segment& segment) {
  const std::lock_guard lock(mutex_);
  added_.push_back(segment);
  changed();
}

void DigitCanvas::clear() {
  const std::lock_guard lock(mutex_);
  clear_ = true;
  added_.clear();
  changed();
}

void DigitCanvas::changed() {
  dirty_ = true;
  // If the thread is still starting, it looks for changes once it's done.
  if (looper_ != nullptr) ALooper_wake(looper_);
}

void DigitCanvas::run() {
  pthread_setname_np(pthread_self(), "DigitCanvas");
  ALooper* looper = ALooper_prepare(0);
  choreographer_ = AChoreographer_getInstance();
#ifndef APP_SOFTWARE_RENDERER
  renderer_ = Renderer::create();
#endif

  // Until the refresh rate is known, aim for 60 Hz.
  hint_session_.emplace(std::chrono::nanoseconds(1'000'000'000 / 60));
  const AChoreographer_refreshRateCallback on_refresh_rate = [](int64_t period,
                                                                void* self) {
    static_cast<DigitCanvas*>(self)->hint_session_->set_target(
        std::chrono::nanoseconds(period));
  };
  if (__builtin_available(android 30, *)) {
    AChoreographer_registerRefreshRateCallback(choreographer_, on_refresh_rate,
                                               this);
  }

  std::unique_lock lock(mutex_);
  looper_ = looper;
  while (!quit_) {
    if (new_window_) {
      if (renderer_ != nullptr) renderer_->set_window(next_window_.get());
      window_ = std::move(next_window_);
      new_window_ = false;
      window_adopted_.notify_all();
    }
    if (dirty_ && window_ != nullptr) request_frame();
    lock.unlock();
    ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
    lock.lock();
  }
  looper_ = nullptr;
  lock.unlock();

  if (__builtin_available(android 30, *)) {
    AChoreographer_unregisterRefreshRateCallback(choreographer_,
                                                 on_refresh_rate, this);
  }
  hint_session_.reset();
  renderer_.reset();
}

void DigitCanvas::request_frame() {
  if (frame_requested_) return;
  frame_requested_ = true;
  if (__builtin_available(android 29, *)) {
    AChoreographer_postFrameCallback64(
        choreographer_,
        [](int64_t, void* self) {
          static_cast<DigitCanvas*>(self)->on_frame();
        },
        this);
  } else {
    AChoreographer_postFrameCallback(
        choreographer_,
        [](long, void* self) { static_cast<DigitCanvas*>(self)->on_frame(); },
        this);
  }
}

void DigitCanvas::on_frame() {
  frame_requested_ = false;
  // A callback can outlive the window it was scheduled for.
  if (!window_) return;
  if (renderer_ && !renderer_->begin_frame()) {
    // Release the Vulkan surface before connecting the CPU producer.
    renderer_.reset();
  }

  // Only time the work, not the wait above. This has to be after it anyway, to
  // draw the newest strokes.
  const Clock::time_point start = Clock::now();
  std::unique_lock lock(mutex_);
  dirty_ = false;
  const bool strokes_changed = clear_ || !added_.empty();
  if (clear_) strokes_.clear();
  clear_ = false;
  strokes_.insert(strokes_.end(), added_.begin(), added_.end());
  added_.clear();
  const float radius = radius_;
  const Color background = background_;
  const Color ink = ink_;
  lock.unlock();

  if (renderer_) {
    renderer_->draw_frame(strokes_, radius, background, ink);
  } else {
    draw_software(window_.get(), strokes_, radius, background, ink);
  }
  if (strokes_changed) recognize();
  hint_session_->report(Clock::now() - start);
}

void DigitCanvas::recognize() {
  std::optional<int> digit;
  if (!strokes_.empty()) {
    const DigitScores scores = score_digit(draw_digit_image(strokes_));
    digit = static_cast<int>(std::ranges::max_element(scores) - scores.begin());
  }
  if (digit != digit_) {
    digit_ = digit;
    listener_.on_digit_changed(digit);
  }
}
