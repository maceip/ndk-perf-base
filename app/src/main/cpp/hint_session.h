#pragma once

#include <android/performance_hint.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>

// Tells the system how long a repeating piece of work on the calling thread is
// allowed to take, and then how long it really took, so that it can pick CPU
// clocks and cores to match. Without this, a thread that sleeps between frames
// looks mostly idle and is slowed down.
//
//   HintSession session(8ms);
//   while (running) {
//     const auto start = std::chrono::steady_clock::now();
//     ...
//     session.report(std::chrono::steady_clock::now() - start);
//   }
//
// Does nothing on devices that don't support it, which includes everything
// before Android 13.
class HintSession {
 public:
  explicit HintSession(std::chrono::nanoseconds target) {
    if (__builtin_available(android 33, *)) {
      APerformanceHintManager* manager = APerformanceHint_getManager();
      if (manager == nullptr) return;
      const int32_t thread = gettid();
      session_ =
          APerformanceHint_createSession(manager, &thread, 1, target.count());
    }
  }

  ~HintSession() {
    if (__builtin_available(android 33, *)) {
      if (session_ != nullptr) APerformanceHint_closeSession(session_);
    }
  }

  HintSession(const HintSession&) = delete;
  HintSession& operator=(const HintSession&) = delete;

  // Whether the device accepted the session.
  bool active() const { return session_ != nullptr; }

  void set_target(std::chrono::nanoseconds target) {
    if (__builtin_available(android 33, *)) {
      if (session_ != nullptr) {
        APerformanceHint_updateTargetWorkDuration(session_, target.count());
      }
    }
  }

  // Returns false if there is no active session or the report was rejected.
  bool report(std::chrono::nanoseconds actual) {
    if (__builtin_available(android 33, *)) {
      return session_ != nullptr && APerformanceHint_reportActualWorkDuration(
                                        session_, actual.count()) == 0;
    }
    return false;
  }

 private:
  APerformanceHintSession* session_ = nullptr;
};
