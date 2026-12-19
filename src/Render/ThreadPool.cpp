/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#include "../../include/Render/ThreadPool.h"
#include "../../include/Render/ProfilerZones.h"
#include <chrono>
#include <iostream>

// Web sin hilos (Emscripten sin -pthread): no hay workers. Los trabajos se quedan en la cola y los ejecuta el hilo
// principal al principio de cada frame, en processMainThreadCallbacks(), con un presupuesto de tiempo para no congelar
// la pestaña. Así el orden (trabajo -> callback en el hilo principal) es el mismo que en escritorio.
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#define BZ_THREADPOOL_INLINE 1
#endif

bool ThreadPool::runOneQueuedTaskInline()
{
    std::shared_ptr<ThreadJobBase> job;
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        if (tasks.empty()) return false;
        job = std::move(tasks.front());
        tasks.pop();
    }
    cont++;
    activeTasks++;
    try {
        job->function();
        job->callback();
    } catch (const std::exception& e) {
        std::cerr << "[ThreadPool] Job exception: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << "[ThreadPool] Job unknown exception" << std::endl;
    }
    activeTasks--;
    return true;
}

void ThreadPool::spawnWorkers(size_t n)
{
#ifdef BZ_THREADPOOL_INLINE
    (void) n;
    return;
#endif
    for (size_t i = 0; i < n; ++i) {
        workers.emplace_back([this] {
            BZ_THREAD_NAME("ThreadPool worker");
            while (true) {
                std::shared_ptr<ThreadJobBase> job;

                {
                    std::unique_lock<std::mutex> lock(queueMutex);
                    condition.wait(lock, [this] {
                        return stop ||
                               (!tasks.empty() && activeTasks < (int)maxConcurrentTasks);
                    });

                    if (stop && tasks.empty())
                        return;

                    if (activeTasks >= (int)maxConcurrentTasks)
                        continue;

                    job = std::move(tasks.front());
                    tasks.pop();
                }

                cont++;
                activeTasks++;

                try {
                    BZ_ZONE_N("ThreadJob");
                    job->function();
                    job->callback();
                } catch (const std::exception& e) {
                    std::cerr << "[ThreadPool] Job exception: " << e.what() << std::endl;
                } catch (...) {
                    std::cerr << "[ThreadPool] Job unknown exception" << std::endl;
                }

                activeTasks--;
                condition.notify_one();
            }
        });
    }
}

ThreadPool::ThreadPool(size_t numThreads)
:
    stop(false),
    activeTasks(0),
    cont(0),
    epoch(0),
    maxCallbacksPerFrame(150),
    maxConcurrentTasks(4),
    maxEnqueuedTasks(4096),
    maxEnqueuedCallbacks(4096)
{
    spawnWorkers(numThreads);
}

ThreadPool::~ThreadPool() {
    stop = true;
    condition.notify_all();
    for (std::thread& worker : workers)
        worker.join();
}

void ThreadPool::enqueue(std::shared_ptr<ThreadJobBase> job) {
    {
        std::unique_lock<std::mutex> lock(queueMutex);

        // Prevenir saturación de cola
        if (tasks.size() >= maxEnqueuedTasks) {
            std::cerr << "[ThreadPool] Queue full (" << maxEnqueuedTasks
                      << "), dropping task" << std::endl;
            // O usar Logging::Warning si lo tienes
            return;
        }

        tasks.push(job);
    }
    condition.notify_one();
}

void ThreadPool::enqueueWithMainThreadCallback(std::shared_ptr<ThreadJobBase> job) {
    // Generacion vigente en el momento de encolar. Si un cancelPending() avanza epoch mientras
    // este job ya estaba EN EJECUCION (no cancelable por la cola), su callback se descarta solo
    // en vez de tocar un Object3D/estado Lua que el restart ya invalido -- ver ThreadPool.h.
    const uint64_t jobEpoch = epoch.load();

    {
        std::unique_lock<std::mutex> lock(queueMutex);

        // Prevenir saturación de cola
        if (tasks.size() >= maxEnqueuedTasks) {
            std::cerr << "[ThreadPool] Queue full (" << maxEnqueuedTasks
                      << "), dropping task" << std::endl;
            // O usar Logging::Warning si lo tienes
            return;
        }

        tasks.push(makeMainThreadCallbackWrapper(job, jobEpoch));
    }
    condition.notify_one();
}

std::shared_ptr<ThreadJobBase> ThreadPool::makeMainThreadCallbackWrapper(
    std::shared_ptr<ThreadJobBase> job, uint64_t jobEpoch)
{
    // Compartido entre function y callback del wrapper: si el job se aplaza, el callback del
    // wrapper (que spawnWorkers ejecuta justo después de function) no debe encolar nada.
    auto wasDeferred = std::make_shared<bool>(false);

    return std::make_shared<ThreadJobBase>(
            [this, job, jobEpoch, wasDeferred]() {
                job->function();

                if (job->deferred) {
                    // El job no podía avanzar sin bloquear este worker (otro hilo carga el mismo
                    // recurso). Se reencola al final para que el worker quede libre para otro
                    // trabajo. Pausa corta para no girar en vacío si solo quedan aplazados.
                    job->deferred = false;
                    *wasDeferred = true;
                    if (jobEpoch != epoch.load()) return; // escena reiniciada: descartar
#ifndef BZ_THREADPOOL_INLINE
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
#endif
                    {
                        std::unique_lock<std::mutex> lock(queueMutex);
                        if (jobEpoch != epoch.load()) return;
                        tasks.push(makeMainThreadCallbackWrapper(job, jobEpoch));
                    }
                    condition.notify_one();
                }
            },
            [this, job, jobEpoch, wasDeferred]() {
                if (*wasDeferred) return;             // reencolado, su callback llegará más tarde
                if (jobEpoch != epoch.load()) return; // escena ya reiniciada, descartar

                // Descartar el callback dejaria el objeto sin finalizar (subida a GPU, AddObject3D...)
                // para siempre. Si la cola esta llena, este worker espera a que el hilo principal
                // drene: asi la carga se frena sola en lugar de perder trabajo ya hecho.
                bool warned = false;
                for (;;) {
                    if (stop.load() || jobEpoch != epoch.load()) return;

                    std::unique_lock<std::mutex> callbackLock(callbackMutex);
#ifdef BZ_THREADPOOL_INLINE
                    if (true) {     // sin hilos nadie más drenaría la cola: esperar aquí sería un bloqueo
#else
                    if (mainThreadCallbacks.size() < maxEnqueuedCallbacks) {
#endif
                        mainThreadCallbacks.push([this, job, jobEpoch]() {
                            if (jobEpoch != epoch.load()) return; // comprobacion final justo antes de ejecutar
                            job->callback();
                        });
                        return;
                    }
                    callbackLock.unlock();

                    if (!warned) {
                        warned = true;
                        std::cerr << "[ThreadPool] Callback queue full (" << maxEnqueuedCallbacks
                                  << "), worker waiting for the main thread to drain" << std::endl;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            }
        );
}

void ThreadPool::processMainThreadCallbacks() {
#ifdef BZ_THREADPOOL_INLINE
    // Hasta ~12 ms de trabajos por frame (los aplazados se reencolan solos y salen en otro frame)
    {
        const auto start = std::chrono::steady_clock::now();
        size_t budget = getPendingTasks();
        while (budget-- > 0 && runOneQueuedTaskInline()) {
            if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(12)) break;
        }
    }
#endif
    std::unique_lock<std::mutex> lock(callbackMutex);

    size_t processed = 0;

    // Procesar solo maxCallbacksPerFrame callbacks por frame
    while (!mainThreadCallbacks.empty() && processed < maxCallbacksPerFrame) {
        auto callback = mainThreadCallbacks.front();
        mainThreadCallbacks.pop();

        // Liberar lock antes de ejecutar callback (puede ser lento)
        lock.unlock();

        try {
            callback();
        } catch (const std::exception& e) {
            std::cerr << "[ThreadPool] Callback exception: " << e.what() << std::endl;
        } catch (...) {
            std::cerr << "[ThreadPool] Callback unknown exception" << std::endl;
        }

        lock.lock();
        processed++;
    }

    // Debug opcional: avisar si quedan callbacks pendientes
    if (!mainThreadCallbacks.empty()) {
        // std::cout << "[ThreadPool] " << mainThreadCallbacks.size()
        //           << " callbacks pending for next frame" << std::endl;
    }
}

size_t ThreadPool::getPendingTasks() const {
    std::unique_lock<std::mutex> lock(queueMutex);
    return tasks.size();
}

size_t ThreadPool::getPendingCallbacks() const {
    std::unique_lock<std::mutex> lock(callbackMutex);
    return mainThreadCallbacks.size();
}

int ThreadPool::getActiveTasks() const {
    return activeTasks;
}

void ThreadPool::waitAll() {
#ifdef BZ_THREADPOOL_INLINE
    while (runOneQueuedTaskInline()) {}
    return;
#endif
    while (getPendingTasks() > 0 || getActiveTasks() > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void ThreadPool::cancelPending() {
    epoch.fetch_add(1);
    {
        std::unique_lock<std::mutex> lock(queueMutex);
        std::queue<std::shared_ptr<ThreadJobBase>> empty;
        std::swap(tasks, empty);
    }
    {
        std::unique_lock<std::mutex> lock(callbackMutex);
        std::queue<std::function<void()>> empty;
        std::swap(mainThreadCallbacks, empty);
    }
}

int ThreadPool::getCont()
{
    return (int)cont;
}

void ThreadPool::resize(size_t newNumThreads)
{
    if (newNumThreads == 0) newNumThreads = 1;

    waitAll();

    {
        std::unique_lock<std::mutex> lock(queueMutex);
        stop = true;
    }
    condition.notify_all();

    for (std::thread& worker : workers)
        worker.join();

    workers.clear();
    stop = false;

    spawnWorkers(newNumThreads);
}