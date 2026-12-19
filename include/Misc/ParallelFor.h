/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#ifndef BRAKEZA3D_PARALLELFOR_H
#define BRAKEZA3D_PARALLELFOR_H

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Reparto de trabajo por frame entre hilos fijos (no es el ThreadPool de carga: ese lleva colas de jobs y su
// propio ritmo). run(count, fn) llama a fn(i) para i en [0, count) desde los hilos de trabajo y el que llama,
// y vuelve cuando han terminado todos. fn no puede tocar OpenGL, Lua ni nada compartido sin protegerlo.
// Con menos de minCount elementos lo hace todo el hilo que llama (repartir cuesta más que lo que ahorra).
class ParallelFor
{
public:
    static ParallelFor &get()
    {
        static ParallelFor instance;
        return instance;
    }

    void run(int count, const std::function<void(int)> &fn, int minCount = 16)
    {
        if (count <= 0) return;
        if (threads.empty() || count < minCount) {
            for (int i = 0; i < count; i++) fn(i);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mtx);
            job = &fn;
            jobCount = count;
            next.store(0);
            busy = static_cast<int>(threads.size());
            ++generation;
        }
        cvWork.notify_all();
        drain(fn, count);
        std::unique_lock<std::mutex> lock(mtx);
        cvDone.wait(lock, [this] { return busy == 0; });
        job = nullptr;
    }

    [[nodiscard]] int workerCount() const { return static_cast<int>(threads.size()); }

    ParallelFor(const ParallelFor &) = delete;
    ParallelFor &operator=(const ParallelFor &) = delete;

private:
    ParallelFor()
    {
        const unsigned hw = std::thread::hardware_concurrency();
        const int n = std::clamp(static_cast<int>(hw) - 1, 0, 7);   // el hilo principal también trabaja
        for (int i = 0; i < n; i++) threads.emplace_back([this] { workerLoop(); });
    }

    ~ParallelFor()
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            quit = true;
        }
        cvWork.notify_all();
        for (auto &t : threads) if (t.joinable()) t.join();
    }

    void drain(const std::function<void(int)> &fn, int count)
    {
        for (;;) {
            const int i = next.fetch_add(1);
            if (i >= count) break;
            fn(i);
        }
    }

    void workerLoop()
    {
        uint64_t seen = 0;
        for (;;) {
            const std::function<void(int)> *fn = nullptr;
            int count = 0;
            {
                std::unique_lock<std::mutex> lock(mtx);
                cvWork.wait(lock, [&] { return quit || generation != seen; });
                if (quit) return;
                seen = generation;
                fn = job;
                count = jobCount;
            }
            if (fn != nullptr) drain(*fn, count);
            {
                std::lock_guard<std::mutex> lock(mtx);
                if (--busy == 0) cvDone.notify_one();
            }
        }
    }

    std::vector<std::thread> threads;
    std::mutex mtx;
    std::condition_variable cvWork;
    std::condition_variable cvDone;
    const std::function<void(int)> *job = nullptr;
    int jobCount = 0;
    int busy = 0;
    uint64_t generation = 0;
    std::atomic<int> next{0};
    bool quit = false;
};

#endif //BRAKEZA3D_PARALLELFOR_H
