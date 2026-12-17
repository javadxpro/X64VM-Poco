// JNI bridge: org.x64vm.X64Vm  <->  x64vm::VmRuntime / frame_sink.
// Thread model: all lifecycle calls enter from Kotlin; the frame poller runs
// on a native thread and delivers RGBA frames via the Java callback
// (byte[] rgba, int width, int height).
#include <jni.h>

#if defined(__ANDROID__)
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "x64vm", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "x64vm", __VA_ARGS__)
#else
#include <cstdio>
#define LOGI(...) do { std::printf("[x64vm] "); std::printf(__VA_ARGS__); std::printf("\n"); } while (0)
#define LOGE(...) LOGI(__VA_ARGS__)
#endif

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <unistd.h>
#include <thread>
#include <vector>

#include "platform/platform.h"
#include "vm/storage.h"
#include "render/frame_sink.h"
#include "vm/vm_config.h"
#include "vm/vm_runtime.h"

namespace {

using x64vm::RgbaFrame;
using x64vm::VmConfig;
using x64vm::VmRuntime;
using x64vm::VmState;

struct Session {
  std::unique_ptr<VmRuntime> runtime;
  VmConfig cfg;
  // frame delivery
  std::mutex cb_mu;
  jobject callback = nullptr;            // global ref to X64Vm.FrameCallback
  jmethodID on_frame = nullptr;
  std::thread frame_thread;
  std::atomic<bool> frame_exit{false};
  std::atomic<int> fps{4};
};

JavaVM* g_vm = nullptr;

JNIEnv* env_of(JavaVM* jvm, bool* attached) {
  *attached = false;
  if (!jvm) return nullptr;
  JNIEnv* env = nullptr;
  jint st = jvm->GetEnv((void**)&env, JNI_VERSION_1_6);
  if (st == JNI_EDETACHED) {
    if (jvm->AttachCurrentThread(&env, nullptr) != 0) return nullptr;
    *attached = true;
  } else if (st != JNI_OK) {
    return nullptr;
  }
  return env;
}

void frame_loop(Session* s) {
  int interval_ms = 1000 / (s->fps.load() > 0 ? s->fps.load() : 1);
  while (!s->frame_exit.load()) {
    if (s->runtime && s->runtime->status().state == VmState::Running) {
      std::string path, err;
      if (s->runtime->capture_frame(1000, &path, &err)) {
        RgbaFrame f;
        if (x64vm::load_ppm_as_rgba(path, &f, &err)) {
          bool attached = false;
          JNIEnv* env = env_of(g_vm, &attached);
          if (env) {
            std::lock_guard<std::mutex> l(s->cb_mu);
            if (s->callback && s->on_frame) {
              jbyteArray arr = env->NewByteArray((jsize)f.rgba.size());
              if (arr) {
                env->SetByteArrayRegion(arr, 0, (jsize)f.rgba.size(),
                                        (const jbyte*)f.rgba.data());
                env->CallVoidMethod(s->callback, s->on_frame, arr,
                                    (jint)f.width, (jint)f.height);
                if (env->ExceptionCheck()) env->ExceptionClear();
                env->DeleteLocalRef(arr);
              }
            }
          }
          if (attached && g_vm) g_vm->DetachCurrentThread();
        }
      }
    }
    // sleep in slices so stop() is responsive
    for (int slept = 0; slept < interval_ms && !s->frame_exit.load(); slept += 50)
      usleep(50 * 1000);
  }
}

Session* session_of(jlong handle) { return reinterpret_cast<Session*>(handle); }

}  // namespace

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
  g_vm = vm;
  return JNI_VERSION_1_6;
}

// ---- lifecycle -----------------------------------------------------------
JNIEXPORT jlong JNICALL
Java_org_x64vm_X64Vm_nativeCreate(
    JNIEnv* env, jclass, jstring jQemu, jstring jFwCode, jstring jFwVars,
    jstring jWorkDir, jstring jQemuImg, jstring jDisk, jstring jDiskFormat,
    jstring jIso, jstring jBootFrom, jint ramMb, jint smp, jint maxFps) {
  auto s = std::make_unique<Session>();
  {
    struct Pick { jstring js; std::string* dst; };
    Pick picks[] = {
      {jQemu, &s->cfg.qemu_binary}, {jFwCode, &s->cfg.fw_code},
      {jFwVars, &s->cfg.fw_vars},   {jWorkDir, &s->cfg.work_dir},
      {jQemuImg, &s->cfg.qemu_img_binary}, {jDisk, &s->cfg.disk_image},
      {jDiskFormat, &s->cfg.disk_format},  {jIso, &s->cfg.iso_image},
      {jBootFrom, &s->cfg.boot_from},
    };
    for (auto& p : picks) {
      const char* c = p.js ? env->GetStringUTFChars(p.js, nullptr) : nullptr;
      *p.dst = c ? c : "";
      if (c && p.js) env->ReleaseStringUTFChars(p.js, c);
    }
  }
  s->cfg.ram_mb      = ramMb;
  s->cfg.smp         = smp;
  s->cfg.max_frame_fps = maxFps;
  s->fps = maxFps > 0 ? maxFps : 1;
  s->runtime = std::make_unique<VmRuntime>(s->cfg);
  s->runtime->set_logger([](const std::string& m) { LOGI("%s", m.c_str()); });
  LOGI("session created ram=%dMB smp=%d fps=%d disk=%s iso=%s",
       (int)ramMb, (int)smp, (int)maxFps,
       s->cfg.disk_image.c_str(), s->cfg.iso_image.c_str());
  return reinterpret_cast<jlong>(s.release());
}

JNIEXPORT void JNICALL
Java_org_x64vm_X64Vm_nativeDestroy(JNIEnv*, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return;
  s->frame_exit = true;
  if (s->frame_thread.joinable()) s->frame_thread.join();
  {
    std::lock_guard<std::mutex> l(s->cb_mu);
    if (s->callback && g_vm) {
      JNIEnv* env = nullptr; bool attached = false;
      env = env_of(g_vm, &attached);
      if (env) env->DeleteGlobalRef(s->callback);
      if (attached) g_vm->DetachCurrentThread();
    }
    s->callback = nullptr;
  }
  s->runtime.reset();
  delete s;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeStart(JNIEnv* env, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  std::string err;
  if (!s->runtime->start(&err)) {
    LOGE("start failed: %s", err.c_str());
    return JNI_FALSE;
  }
  // kick off frame capture thread
  s->frame_exit = false;
  if (s->frame_thread.joinable()) s->frame_thread.join();
  s->frame_thread = std::thread(frame_loop, s);
  // vCPU/TCG worker affinity (best-effort; ignored if denied)
  x64vm::platform::set_thread_affinity(
      x64vm::platform::preferred_tcg_cores(s->cfg.smp));
  return JNI_TRUE;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativePause(JNIEnv*, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  std::string err;
  return s->runtime->pause(&err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeResume(JNIEnv*, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  std::string err;
  return s->runtime->resume(&err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeStop(JNIEnv*, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  s->frame_exit = true;
  if (s->frame_thread.joinable()) s->frame_thread.join();
  std::string err;
  return s->runtime->stop(&err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_org_x64vm_X64Vm_nativeStatus(JNIEnv* env, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return env->NewStringUTF("{}");
  auto st = s->runtime->status();
  const char* name = "stopped";
  switch (st.state) {
    case VmState::Starting: name = "starting"; break;
    case VmState::Running:  name = "running";  break;
    case VmState::Paused:   name = "paused";   break;
    case VmState::Failed:   name = "failed";   break;
    case VmState::Stopped:  name = "stopped";  break;
  }
  std::string json = std::string("{\"state\":\"") + name +
                     "\",\"pid\":" + std::to_string(st.pid) +
                     ",\"thermalLevel\":" + std::to_string(st.thermal_level) +
                     ",\"thermalPaused\":" + (st.thermal_pause_active ? "true" : "false") +
                     ",\"error\":\"" + st.last_error + "\"}";
  return env->NewStringUTF(json.c_str());
}

JNIEXPORT jstring JNICALL
Java_org_x64vm_X64Vm_nativeFirmwareLog(JNIEnv* env, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return env->NewStringUTF("");
  return env->NewStringUTF(s->runtime->firmware_log_tail().c_str());
}

JNIEXPORT void JNICALL
Java_org_x64vm_X64Vm_nativeSetThermalLevel(JNIEnv*, jclass, jlong handle, jint level) {
  Session* s = session_of(handle);
  if (!s) return;
  s->runtime->set_thermal_level((int)level);
}

JNIEXPORT void JNICALL
Java_org_x64vm_X64Vm_nativeSetFrameRate(JNIEnv*, jclass, jlong handle, jint fps) {
  Session* s = session_of(handle);
  if (!s) return;
  s->fps = fps;
}

JNIEXPORT void JNICALL
Java_org_x64vm_X64Vm_nativeSetFrameCallback(JNIEnv* env, jclass, jlong handle,
                                            jobject cb) {
  Session* s = session_of(handle);
  if (!s) return;
  std::lock_guard<std::mutex> l(s->cb_mu);
  if (s->callback) env->DeleteGlobalRef(s->callback);
  s->callback = cb ? env->NewGlobalRef(cb) : nullptr;
  if (s->callback) {
    jclass cls = env->GetObjectClass(s->callback);
    s->on_frame = env->GetMethodID(cls, "onFrame", "([BII)V");
    env->DeleteLocalRef(cls);
    if (!s->on_frame) LOGE("FrameCallback.onFrame([BII)V not found");
  }
}

// ---- M2: storage ---------------------------------------------------------
JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeCreateQcow2(JNIEnv* env, jclass,
                                       jstring jQemuImg, jstring jPath,
                                       jint sizeGb) {
  const char* qi = env->GetStringUTFChars(jQemuImg, nullptr);
  const char* pa = env->GetStringUTFChars(jPath, nullptr);
  std::string err;
  bool ok = x64vm::storage::create_qcow2(qi ? qi : "", pa ? pa : "", (int)sizeGb, &err);
  if (!ok) LOGE("create_qcow2: %s", err.c_str());
  else LOGI("qcow2 created: %s (%d GB)", pa ? pa : "", (int)sizeGb);
  if (qi) env->ReleaseStringUTFChars(jQemuImg, qi);
  if (pa) env->ReleaseStringUTFChars(jPath, pa);
  return ok ? JNI_TRUE : JNI_FALSE;
}

// ---- M2: input -----------------------------------------------------------
JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeSendKey(JNIEnv* env, jclass, jlong handle,
                                   jstring jQcode, jboolean down) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  const char* q = env->GetStringUTFChars(jQcode, nullptr);
  std::string err;
  bool ok = s->runtime->send_key(q ? q : "", down == JNI_TRUE, &err);
  if (!ok) LOGE("send_key: %s", err.c_str());
  if (q) env->ReleaseStringUTFChars(jQcode, q);
  return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeSendMouseRel(JNIEnv*, jclass, jlong handle,
                                        jint dx, jint dy) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  std::string err;
  return s->runtime->send_mouse_rel((int)dx, (int)dy, &err) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_org_x64vm_X64Vm_nativeSendMouseButton(JNIEnv*, jclass, jlong handle,
                                           jint button, jboolean down) {
  Session* s = session_of(handle);
  if (!s) return JNI_FALSE;
  std::string err;
  return s->runtime->send_mouse_button((int)button, down == JNI_TRUE, &err)
             ? JNI_TRUE : JNI_FALSE;
}

// ---- M2: block devices ---------------------------------------------------
JNIEXPORT jstring JNICALL
Java_org_x64vm_X64Vm_nativeBlockStatus(JNIEnv* env, jclass, jlong handle) {
  Session* s = session_of(handle);
  if (!s) return env->NewStringUTF("[]");
  std::string err;
  std::string js = s->runtime->block_status_json(&err);
  if (js.empty()) js = "[]";
  return env->NewStringUTF(js.c_str());
}

}  // extern "C"
