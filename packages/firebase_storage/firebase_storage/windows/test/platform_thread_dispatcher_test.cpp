// Copyright 2026, the Chromium project authors. Please see the AUTHORS file.
// Standalone Windows check: cl /EHsc /std:c++17
// platform_thread_dispatcher_test.cpp user32.lib
#include "../platform_thread_dispatcher.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

using firebase_storage_windows::PlatformThreadDispatcher;

void Check(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void PumpUntil(const std::function<bool()>& finished) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (!finished()) {
    Check(std::chrono::steady_clock::now() < deadline,
          "message delivery timed out");
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
    std::this_thread::yield();
  }
}

int main() {
  try {
    const DWORD main_thread = GetCurrentThreadId();
    auto dispatcher = std::make_shared<PlatformThreadDispatcher>();
    int received = 0;
    bool wrong_thread = false;
    std::vector<int> next(8, 0);
    std::vector<std::thread> senders;
    for (int sender = 0; sender < 8; ++sender) {
      senders.emplace_back([&, sender] {
        for (int index = 0; index < 1000; ++index) {
          Check(dispatcher->Post([&, sender, index] {
            wrong_thread |= GetCurrentThreadId() != main_thread;
            Check(next[sender]++ == index, "callback order changed");
            ++received;
          }),
                "active dispatcher rejected a callback");
        }
      });
    }
    PumpUntil([&] { return received == 8000; });
    for (auto& sender : senders) sender.join();
    Check(!wrong_thread, "callback ran on a worker thread");

    bool after_stop = false;
    dispatcher->Post([&] { after_stop = true; });
    dispatcher->Stop();
    Check(!dispatcher->Post([&] { after_stop = true; }),
          "post accepted after shutdown");
    auto other = std::make_shared<PlatformThreadDispatcher>();
    bool other_received = false;
    other->Post([&] { other_received = true; });
    PumpUntil([&] { return other_received; });
    Check(!after_stop, "queued callback ran after shutdown");

    std::atomic<bool> stop{false};
    auto racing = std::make_shared<PlatformThreadDispatcher>();
    std::thread late_sender([racing, &stop] {
      while (!stop.load()) racing->Post([] {});
      Check(!racing->Post([] {}), "late callback accepted after shutdown");
    });
    racing->Stop();
    stop.store(true);
    late_sender.join();
    racing.reset();
    other->Stop();
    std::cout << "PASS: 8000 ordered callbacks, independent dispatchers, "
                 "queued/late shutdown callbacks\n";
    return 0;
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
}
