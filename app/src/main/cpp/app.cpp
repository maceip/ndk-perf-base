#include <android/native_window_jni.h>
#include <jni.h>

#include <iterator>
#include <memory>
#include <optional>

#include "digit_canvas.h"

namespace {

JavaVM* java_vm;
jmethodID on_digit_changed;
jmethodID on_unsupported;

// Attaches the calling thread to the JVM until the thread exits.
JNIEnv* attach_thread() {
  struct Attachment {
    JNIEnv* env = nullptr;
    Attachment() { java_vm->AttachCurrentThread(&env, nullptr); }
    ~Attachment() { java_vm->DetachCurrentThread(); }
  };
  thread_local const Attachment attachment;
  return attachment.env;
}

Color to_color(jint argb) {
  const auto channel = [argb](int shift) {
    return static_cast<float>((argb >> shift) & 0xff) / 255.0f;
  };
  return {channel(16), channel(8), channel(0), channel(24)};
}

DigitCanvas& to_canvas(jlong handle) {
  return *reinterpret_cast<DigitCanvas*>(handle);
}

jlong create(JNIEnv* env, jclass, jobject listener) {
  // Released along with the canvas, which holds the only copies of this.
  const std::shared_ptr<_jobject> shared(
      env->NewGlobalRef(listener), [](jobject object) {
        JNIEnv* current;
        java_vm->GetEnv(reinterpret_cast<void**>(&current), JNI_VERSION_1_6);
        current->DeleteGlobalRef(object);
      });
  return reinterpret_cast<jlong>(new DigitCanvas({
      .on_digit_changed =
          [shared](std::optional<int> digit) {
            attach_thread()->CallVoidMethod(shared.get(), on_digit_changed,
                                            digit.value_or(-1));
          },
      .on_unsupported =
          [shared] {
            attach_thread()->CallVoidMethod(shared.get(), on_unsupported);
          },
  }));
}

void destroy(JNIEnv*, jclass, jlong handle) { delete &to_canvas(handle); }

void set_surface(JNIEnv* env, jclass, jlong handle, jobject surface) {
  to_canvas(handle).set_window(Window(
      surface == nullptr ? nullptr : ANativeWindow_fromSurface(env, surface)));
}

void set_style(JNIEnv*, jclass, jlong handle, jfloat radius, jint background,
               jint ink) {
  to_canvas(handle).set_style(radius, to_color(background), to_color(ink));
}

void add_segment(JNIEnv*, jclass, jlong handle, jfloat x0, jfloat y0, jfloat x1,
                 jfloat y1) {
  to_canvas(handle).add({x0, y0, x1, y1});
}

void clear(JNIEnv*, jclass, jlong handle) { to_canvas(handle).clear(); }

}  // namespace

JNIEXPORT jint JNI_OnLoad(JavaVM* vm, [[maybe_unused]] void* reserved) {
  java_vm = vm;
  JNIEnv* env;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    return JNI_ERR;
  }

  jclass c = env->FindClass("com/example/myapplication/DigitCanvas");
  if (c == nullptr) return JNI_ERR;
  on_digit_changed = env->GetMethodID(c, "onDigitChanged", "(I)V");
  on_unsupported = env->GetMethodID(c, "onUnsupported", "()V");
  if (on_digit_changed == nullptr || on_unsupported == nullptr) return JNI_ERR;

  // Register your class' native methods.
  static const JNINativeMethod methods[] = {
      {"create", "(Lcom/example/myapplication/DigitCanvas;)J",
       reinterpret_cast<void*>(create)},
      {"destroy", "(J)V", reinterpret_cast<void*>(destroy)},
      {"setSurface", "(JLandroid/view/Surface;)V",
       reinterpret_cast<void*>(set_surface)},
      {"setStyle", "(JFII)V", reinterpret_cast<void*>(set_style)},
      {"addSegment", "(JFFFF)V", reinterpret_cast<void*>(add_segment)},
      {"clear", "(J)V", reinterpret_cast<void*>(clear)},
  };
  int rc = env->RegisterNatives(c, methods, std::size(methods));
  if (rc != JNI_OK) return rc;

  return JNI_VERSION_1_6;
}
