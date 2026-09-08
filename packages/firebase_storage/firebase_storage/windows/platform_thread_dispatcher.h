// Copyright 2026, the Chromium project authors.  Please see the AUTHORS file
// for details. All rights reserved. Use of this source code is governed by a
// BSD-style license that can be found in the LICENSE file.

#ifndef FLUTTER_PLUGIN_FIREBASE_STORAGE_PLATFORM_THREAD_DISPATCHER_H_
#define FLUTTER_PLUGIN_FIREBASE_STORAGE_PLATFORM_THREAD_DISPATCHER_H_

#include <windows.h>

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace firebase_storage_windows {

// Created and stopped on Flutter's platform thread. A message-only window also
// works without an app window and does not depend on the runner forwarding
// messages.
class PlatformThreadDispatcher {
 public:
  PlatformThreadDispatcher() {
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = WindowProc;
    window_class.hInstance = GetModuleHandle(nullptr);
    window_class.lpszClassName = L"FlutterFireStorageCallbacks";
    if (!RegisterClassW(&window_class) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      throw std::runtime_error(
          "Could not register the Storage callback window");
    }
    window_ =
        CreateWindowExW(0, window_class.lpszClassName, L"", 0, 0, 0, 0, 0,
                        HWND_MESSAGE, nullptr, window_class.hInstance, this);
    if (!window_) {
      throw std::runtime_error("Could not create the Storage callback window");
    }
  }

  ~PlatformThreadDispatcher() { Stop(); }

  bool Post(std::function<void()> callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!window_) return false;
    callbacks_.push_back(std::move(callback));
    if (callbacks_.size() == 1 && !PostMessageW(window_, WM_APP, 0, 0)) {
      callbacks_.clear();
      return false;
    }
    return true;
  }

  void Stop() {
    HWND window;
    std::deque<std::function<void()>> discarded;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      window = window_;
      window_ = nullptr;
      discarded.swap(callbacks_);
    }
    if (window) DestroyWindow(window);
  }

 private:
  static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam,
                                     LPARAM lparam) {
    if (message == WM_NCCREATE) {
      auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
      SetWindowLongPtrW(window, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    } else if (message == WM_APP) {
      auto dispatcher = reinterpret_cast<PlatformThreadDispatcher*>(
          GetWindowLongPtrW(window, GWLP_USERDATA));
      dispatcher->RunPending();
      return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
  }

  void RunPending() {
    std::deque<std::function<void()>> callbacks;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      callbacks.swap(callbacks_);
    }
    for (auto& callback : callbacks) {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!window_) return;
      }
      callback();
    }
  }

  std::mutex mutex_;
  HWND window_ = nullptr;
  std::deque<std::function<void()>> callbacks_;
};

}  // namespace firebase_storage_windows

#endif  // FLUTTER_PLUGIN_FIREBASE_STORAGE_PLATFORM_THREAD_DISPATCHER_H_
