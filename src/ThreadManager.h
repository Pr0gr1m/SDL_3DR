#ifndef SDL1_THREADMANAGER_H
#define SDL1_THREADMANAGER_H
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <SDL3/SDL.h>

/**
 * @file ThreadManager.h
 * @brief File containing fully-static class, that has access to global made _XYZ threads
 */

typedef void (*GenericFn)(); //generic function typedef

//since these threads need to be managed everywhere, they couldnt be in any existing class

struct ThreadManager {
    inline static std::vector<GenericFn> _200msFunctions{};
    inline static std::mutex _200msMutex{};
    inline static std::condition_variable_any _200msCv{};
    inline static std::jthread _200msThread{};
    inline static std::atomic<bool> _200msThreadOperational{false};

    static void Initialize_200msThread(const std::vector<GenericFn> &functions = {}) {
        for (GenericFn fn: functions) {
            if (fn == nullptr) {
                SDL_Log("Initialize_200msThread: A null function was passed");
                continue;
            }
            if (std::find(_200msFunctions.begin(), _200msFunctions.end(), fn)
                == _200msFunctions.end()) {
                _200msFunctions.push_back(fn);
            }
        }

        if (_200msFunctions.empty()) {
            return;
        }

        //Check, immediately store
        if (_200msThreadOperational.load(std::memory_order_acquire)) {
            return;
        }
        _200msThreadOperational.store(true, std::memory_order_release);

        _200msThread = std::jthread([](std::stop_token st) {
            constexpr auto period = std::chrono::milliseconds(200);

            while (!st.stop_requested()) {
                //Snapshot, makes sure that functions can be added at runtime (they couldnt be when f.e iterated through)
                std::vector<GenericFn> snapshot;
                {
                    std::scoped_lock snapshotLock(_200msMutex);
                    snapshot = _200msFunctions;
                }

                auto tick_start = std::chrono::steady_clock::now();

                for (GenericFn fn: snapshot) {
                    try {
                        fn();
                    } catch (const std::exception &e) {
                        SDL_Log("200ms callback threw std::exception: %s", e.what());
                    } catch (...) {
                        SDL_Log("200ms callback threw unknown exception");
                    }
                }

                // Interruptible wait until the deadline.
                std::unique_lock<std::mutex> lk(_200msMutex);
                if (_200msCv.wait_until(lk, st, tick_start + period,
                                        [&] { return st.stop_requested(); })) {
                    break; // stop was requested → wake early
                }
            }
        });
    }

    //Optional, but recommended: explicit, deterministic shutdown.
    static void Shutdown_200msThread() {
        {
            std::scoped_lock lk(_200msMutex);
            _200msThreadOperational.store(false, std::memory_order_release);
        }
        _200msCv.notify_all();
        if (_200msThread.joinable()) {
            _200msThread.join();
        }
    }
};

#endif