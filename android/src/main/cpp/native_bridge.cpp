#include "armgt/renderer_bridge.hpp"

#include <jni.h>
#include <android/log.h>

#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>

namespace {

constexpr char kLogTag[] = "armGT";
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, kLogTag, __VA_ARGS__)
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, kLogTag, __VA_ARGS__)

class ScopedUtfChars {
public:
    ScopedUtfChars(JNIEnv* env, jstring value) noexcept
        : env_(env), value_(value), chars_(value ? env->GetStringUTFChars(value, nullptr) : nullptr) {}

    ~ScopedUtfChars() {
        if (chars_) {
            env_->ReleaseStringUTFChars(value_, chars_);
        }
    }

    ScopedUtfChars(const ScopedUtfChars&) = delete;
    ScopedUtfChars& operator=(const ScopedUtfChars&) = delete;

    const char* get() const noexcept { return chars_; }
    explicit operator bool() const noexcept { return chars_ != nullptr; }

private:
    JNIEnv* env_;
    jstring value_;
    const char* chars_;
};

class AndroidRuntime final {
public:
    AndroidRuntime() = default;
    ~AndroidRuntime() { Stop(); }

    AndroidRuntime(const AndroidRuntime&) = delete;
    AndroidRuntime& operator=(const AndroidRuntime&) = delete;

    bool Start(const std::string& shared_memory_path) noexcept {
        std::lock_guard lock(mutex_);
        if (started_ || shared_memory_path.empty()) {
            return false;
        }

        armgt::DaemonConfig config{};
        config.shm_path = shared_memory_path;
        // The current Android target is the real command/memory bridge in headless mode.
        // A Vulkan IRendererTarget is a separate integration milestone.
        config.backend = "headless";

        try {
            const auto status = bridge_.Start(config);
            if (status != armgt::Status::Ok) {
                ALOGE("RendererBridge::Start failed (status=%d)", static_cast<int>(status));
                return false;
            }

            stop_requested_.store(false, std::memory_order_release);
            // Publish the running state before the thread can exit. Otherwise a
            // fast RunLoop failure could store false and then be overwritten by
            // this caller's post-construction store(true).
            running_.store(true, std::memory_order_release);
            worker_ = std::thread([this] {
                ALOGI("RendererBridge worker started");
                try {
                    bridge_.RunLoop(stop_requested_);
                } catch (const std::exception& e) {
                    ALOGE("RendererBridge worker exception: %s", e.what());
                } catch (...) {
                    ALOGE("RendererBridge worker failed with unknown exception");
                }
                running_.store(false, std::memory_order_release);
                ALOGI("RendererBridge worker stopped");
            });
            started_ = true;
            return true;
        } catch (const std::exception& e) {
            running_.store(false, std::memory_order_release);
            ALOGE("Unable to start RendererBridge worker: %s", e.what());
            bridge_.Stop();
            return false;
        } catch (...) {
            running_.store(false, std::memory_order_release);
            ALOGE("Unable to start RendererBridge worker: unknown exception");
            bridge_.Stop();
            return false;
        }
    }

    void Stop() noexcept {
        std::lock_guard lock(mutex_);
        stop_requested_.store(true, std::memory_order_release);
        if (worker_.joinable()) {
            try {
                worker_.join();
            } catch (const std::exception& e) {
                ALOGE("Joining RendererBridge worker failed: %s", e.what());
            } catch (...) {
                ALOGE("Joining RendererBridge worker failed");
            }
        }
        bridge_.Stop();
        running_.store(false, std::memory_order_release);
        started_ = false;
    }

    bool IsRunning() const noexcept {
        return running_.load(std::memory_order_acquire);
    }

private:
    armgt::RendererBridge bridge_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> running_{false};
    std::mutex mutex_;
    std::thread worker_;
    bool started_ = false;
};

AndroidRuntime* FromHandle(jlong handle) noexcept {
    return reinterpret_cast<AndroidRuntime*>(static_cast<std::uintptr_t>(handle));
}

} // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM*, void*) {
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_armgt_android_NativeBridge_nativeCreate(JNIEnv*, jclass) {
    auto* runtime = new (std::nothrow) AndroidRuntime();
    if (!runtime) {
        ALOGE("Unable to allocate AndroidRuntime");
        return 0;
    }
    return static_cast<jlong>(reinterpret_cast<std::uintptr_t>(runtime));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_armgt_android_NativeBridge_nativeStart(JNIEnv* env, jclass, jlong handle,
                                                jstring shared_memory_path) {
    auto* runtime = FromHandle(handle);
    if (!runtime || !shared_memory_path) {
        return JNI_FALSE;
    }

    ScopedUtfChars path(env, shared_memory_path);
    if (!path) {
        return JNI_FALSE;
    }
    return runtime->Start(path.get()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_org_armgt_android_NativeBridge_nativeStop(JNIEnv*, jclass, jlong handle) {
    if (auto* runtime = FromHandle(handle)) {
        runtime->Stop();
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_armgt_android_NativeBridge_nativeIsRunning(JNIEnv*, jclass, jlong handle) {
    const auto* runtime = FromHandle(handle);
    return runtime && runtime->IsRunning() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_org_armgt_android_NativeBridge_nativeDestroy(JNIEnv*, jclass, jlong handle) {
    delete FromHandle(handle);
}
