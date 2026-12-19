/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#define GL_GLEXT_PROTOTYPES

#include "../include/Render/UndoManager.h"
#include <algorithm>
#include <atomic>
#include <thread>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include "../imgui/imgui.h"
#include "../imgui/backends/imgui_impl_sdl2.h"
#include "../imgui/backends/imgui_impl_opengl3.h"
#include "../cxxxopts/cxxxopts.h"
#include "../include/Brakeza.h"
#include "../include/Components/Components.h"
#include "../include/GUI/Windows/FileSystemGUI.h"
#include "../include/Render/Profiler.h"
#include "../include/Render/ProfilerZones.h"
#include "../include/Render/EngineObserver.h"
#include "../include/Loaders/SceneLoader.h"
#include "../include/SceneObjectTypes.h"
#include "../include/Misc/cJSON.h"

Brakeza *Brakeza::instance = nullptr;

namespace {
    // Workers del pool de cómputo (carga de modelos/animaciones con Assimp). Antes fijo a 4 en una
    // CPU de 12 hilos: la carga de la partida esperaba en cola con núcleos libres (ver
    // .claude/memory/loading-profile-report.md). Se dejan 2 hilos al principal/driver, y tope 8:
    // cada parseo de un FBX de personaje (~32 MB) ocupa bastante memoria mientras dura.
    size_t computeWorkerCount()
    {
        const unsigned hw = std::thread::hardware_concurrency();
        if (hw == 0) return 4;
        return std::clamp<size_t>(hw > 2 ? hw - 2 : 1, 4, 8);
    }
}

Brakeza::Brakeza()
:
    pool(computeWorkerCount()),
    poolImages(4)
{
    componentsManager =
        Components::get();

    pool.setMaxCallbacksPerFrame(8);
    pool.setMaxConcurrentTasks(computeWorkerCount());

    poolImages.setMaxCallbacksPerFrame(8);
    poolImages.setMaxConcurrentTasks(4);
}

Brakeza *Brakeza::get()
{
    if (instance == nullptr) {
        instance = new Brakeza();
    }

    return instance;
}

void Brakeza::Start(int argc, char *argv[])
{
    if (ReadArgs(argc, argv)) return;
    RegisterComponents();
    PreMainLoop();
    MainLoop();
}

void Brakeza::RegisterComponents() const
{
    componentsManager->RegisterComponent(new ComponentWindow(), "Window");
    componentsManager->RegisterComponent(new ComponentScripting(), "Scripting");
    componentsManager->RegisterComponent(new ComponentCamera(), "Camera");
    componentsManager->RegisterComponent(new ComponentCollisions(), "Collisions");
    componentsManager->RegisterComponent(new ComponentInput(), "Input");
    componentsManager->RegisterComponent(new ComponentSound(), "Sound");
    componentsManager->RegisterComponent(new ComponentNetwork(), "Network");   // orden = ComponentID (Components.h)
    componentsManager->RegisterComponent(new ComponentRender(), "Render");
}

void Brakeza::PreMainLoop()
{
    timer.start();
    GUI()->OnStart();

    GUI::CLIWelcomeMessage();
    GUI::ShowLoadTime("Time until components initialization", timer);

    OnStartComponents();             // Starting componentes

    // EngineObserver::init() ANTES de AutoLoadProjectOrContinue(): con autoload, esa llamada ya
    // dispara ProjectLoader::LoadProject + PlayLUAScripts() (onStart de TODOS los scripts) -- si
    // init() corría después (como antes de este cambio), un crash durante esa carga ocurría con
    // eventsFile todavía sin abrir y brakeza_events.jsonl quedaba vacío, inútil para diagnosticar.
    EngineObserver::init(Config::get()->ROOT_FOLDER);
    AutoLoadProjectOrContinue();     // Parse CLI options

    // Profiler tags
    Profiler::InitMeasure(Profiler::get()->getComponentMeasures(), "LightPass");
    Profiler::InitMeasure(Profiler::get()->getComponentMeasures(), "CrowdStep");
    Profiler::InitMeasure(Profiler::get()->getComponentMeasures(), "FlipBuffersToGlobal");
    Profiler::InitMeasure(Profiler::get()->getComponentMeasures(), "PostProcessingShadersChain");
}

static void DumpObserverState()
{
    auto *render  = Components::get()->Render();
    auto objects = Brakeza::get()->copySceneObjects();

    int lights = 0;
    for (auto *o : objects) {
        if (o->getTypeObject() == ObjectType::LightPoint ||
            o->getTypeObject() == ObjectType::LightSpot)
            lights++;
    }

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "frame",         EngineObserver::frameCount);
    cJSON_AddStringToObject(root, "scene",         EngineObserver::currentScene.c_str());
    cJSON_AddStringToObject(root, "pipeline_step", EngineObserver::pipelineStep.c_str());
    cJSON_AddNumberToObject(root, "fps",           render->getFps());
    cJSON_AddNumberToObject(root, "objects",       (int)objects.size());
    cJSON_AddNumberToObject(root, "lights",        lights);
    cJSON_AddBoolToObject(root,   "scene_loading", SceneLoader::isLoading);
    cJSON_AddBoolToObject(root,   "physics_on",    !Config::get()->BULLET_DEBUG_MODE);

    cJSON *errs = cJSON_AddArrayToObject(root, "recent_errors");
    for (const auto &e : EngineObserver::recentErrors)
        cJSON_AddItemToArray(errs, cJSON_CreateString(e.c_str()));

    char *s = cJSON_Print(root);
    std::ofstream f(EngineObserver::statePath);
    if (f.is_open()) { f << s; }
    free(s);
    cJSON_Delete(root);
}

void Brakeza::MainLoop()
{
    GUI::ShowLoadTime("Time until main loop starts", timer);

    BZ_THREAD_NAME("Main");
#ifdef __EMSCRIPTEN__
    // En el navegador no se puede bloquear el hilo principal: el navegador llama a un paso del bucle
    // por frame (requestAnimationFrame) y el bucle termina cuando el paso devuelve false
    emscripten_set_main_loop_arg([](void *arg) {
        auto *self = static_cast<Brakeza *>(arg);
        if (!self->MainLoopStep()) {
            emscripten_cancel_main_loop();
            self->onEndComponents();
        }
    }, this, 0, true);
#else
    while (MainLoopStep()) {}
    onEndComponents();
#endif
}

bool Brakeza::MainLoopStep()
{
    if (Config::get()->EXIT) return false;

    SDL_Event event;

    if (cliOptions.exitAfterSeconds > 0.0f && executionTime >= cliOptions.exitAfterSeconds) {
        LOG_MESSAGE("[Brakeza] --exit-after %.1fs reached, shutting down", cliOptions.exitAfterSeconds);
        requestExit(2); // 2 = watchdog timeout, distinguishable from a project-driven requestExit()
        return false;
    }

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::frameCount++;

    Profiler::get()->ResetTotalFrameTime();                              // Reset profiler measures
    ++frameIndex;

    // Tramos del bucle fuera de las fases de componente: cada uno con su propia medida
    // ("Loop_*", visibles en ProfilerLua.snapshot().cpu) para que el tiempo del frame se pueda atribuir
    auto &loopMeasures = Profiler::get()->getComponentMeasures();
    Profiler::StartMeasure(loopMeasures, "Loop_FrameRateControl");
    ControlFrameRate();                                                  // Control framerate based on SDL_Delay
    Profiler::EndMeasure(loopMeasures, "Loop_FrameRateControl");
    UpdateTimer();                                                       // Refresh main timer
    Profiler::StartMeasure(loopMeasures, "Loop_MainThreadCallbacks");
    PoolImages().processMainThreadCallbacks();                           // Main Thread pool images
    PoolCompute().processMainThreadCallbacks();                          // Main Thread pool compute
    Profiler::EndMeasure(loopMeasures, "Loop_MainThreadCallbacks");

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("PreUpdate");
    PreUpdateComponents();                                               // PreUpdate for componentes
    Profiler::StartMeasure(loopMeasures, "Loop_CaptureInput");
    CaptureInputEvents(event);                                        // Capture keyboard/mouse status
    Profiler::EndMeasure(loopMeasures, "Loop_CaptureInput");

    Profiler::StartMeasure(loopMeasures, "Loop_ImGuiFrame");
    if (Config::get()->ENABLE_IMGUI) {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        Components::get()->Render()->DrawSelectionRectFill();
        Brakeza::get()->GUI()->DrawGUI();
    }
    Profiler::EndMeasure(loopMeasures, "Loop_ImGuiFrame");

    Profiler::StartMeasure(loopMeasures, "Loop_ClearFramebuffers");
    Components::get()->Render()->UpdatePickingPassNeeded();             // picking a demanda (raton/camara/botones)
    Components::get()->Window()->ClearOGLFrameBuffers();                 // Clean video framebuffers
    Profiler::EndMeasure(loopMeasures, "Loop_ClearFramebuffers");

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("OnUpdate+ObjectShaders");
    OnUpdateComponents();                                                // OnUpdate for componentes

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("ShadowPass");
    Components::get()->Render()->RunShadowPass();                        // Centralised shadow pass (all casters × all lights)

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("LightPass");
    Components::get()->Render()->LightPass();                            // Deferred opaque objects light pass

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("PostUpdate");
    PostUpdateComponents();                                              // PostUpdate for componentes (transparent mainly)

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("FlipBuffersToGlobal");
    Components::get()->Render()->FlipBuffersToGlobal();                  // Buffers compositing

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("PostProcessingChain");
    ComponentRender::PostProcessingShadersChain();                       // Post-pass running for shaders

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("FlipToWindow");
    Profiler::get()->EndTotalFrameTime();                                // End frame time measures
    Profiler::StartMeasure(loopMeasures, "Loop_FlipToWindow");
    Components::get()->Window()->FlipGlobalToWindow();                   // Flip to screen (ImGui render + SwapWindow)
    Profiler::EndMeasure(loopMeasures, "Loop_FlipToWindow");

    if (Config::get()->OBSERVER_AI_ENABLED) EngineObserver::setPipelineStep("idle");

    BZ_FRAME_MARK();                                                     // Tracy: fin de frame

    if (Config::get()->OBSERVER_AI_ENABLED && EngineObserver::frameCount % 60 == 0)
        DumpObserverState();

    return true;
}

void Brakeza::CaptureInputEvents(SDL_Event &e) const
{
    // Con ImGui apagado (F5, botón de la barra o modo autoload) no se llama a ImGui::NewFrame(), que es quien vacía
    // la cola de eventos de ImGui. Si se siguieran enviando eventos, la cola crecía sin límite y, al volver a
    // encender ImGui, la versión con "trickling" los reproducía a razón de un cambio de botón o tecla por frame:
    // pasaban unos segundos antes de poder controlar la interfaz. Por eso, apagado, no se le envía nada, y al
    // encenderlo se parte de una cola y un estado de teclas vacíos.
    static bool imguiWasEnabled = true;
    const bool imguiEnabled = Config::get()->ENABLE_IMGUI;
    if (imguiEnabled && !imguiWasEnabled) {
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputKeys();
    }
    imguiWasEnabled = imguiEnabled;

    // Clic mas corto que un frame con el picking a demanda (ComponentRender::UpdatePickingPassNeeded): si la pulsacion y
    // la suelta llegan en el mismo frame y el frame anterior no dibujo el pase de picking, la suelta leeria una imagen de
    // picking de hasta PICKING_MAX_AGE_MS atras. Se aplaza esa suelta (y lo que venga detras de ella, para no desordenar)
    // al frame siguiente: la pulsacion de este frame fuerza el pase, y la suelta lee entonces la imagen del frame anterior,
    // como cualquier clic normal. Para el juego es un clic un frame mas largo.
    static std::vector<std::pair<SDL_Event, bool>> heldMouseEvents;   // evento, va tambien a ImGui
    std::vector<std::pair<SDL_Event, bool>> replay;
    replay.swap(heldMouseEvents);
    auto *render = Components::get()->Render();
    const bool pickingImageStale = render != nullptr && Config::get()->MOUSE_CLICK_SELECT_OBJECT3D && !render->isPickingPassThisFrame();
    uint32_t buttonsDownThisFrame = 0;
    auto shouldHold = [&](const SDL_Event &ev) -> bool {
        if (!heldMouseEvents.empty())
            return ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP || ev.type == SDL_MOUSEMOTION;
        if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button < 32) buttonsDownThisFrame |= 1u << ev.button.button;
        return ev.type == SDL_MOUSEBUTTONUP && pickingImageStale && ev.button.button < 32
               && (buttonsDownThisFrame & (1u << ev.button.button)) != 0;
    };
    const bool imguiOn = imguiEnabled;
    auto dispatchMouse = [&](SDL_Event &ev, bool toImGui) {
        if (shouldHold(ev)) { heldMouseEvents.emplace_back(ev, toImGui); return; }
        onUpdateSDLPollEventComponents(&ev);
        if (toImGui && imguiOn) ImGui_ImplSDL2_ProcessEvent(&ev);
    };
    for (auto &[ev, toImGui] : replay) { onUpdateSDLPollEventComponents(&ev); if (toImGui && imguiOn) ImGui_ImplSDL2_ProcessEvent(&ev); }

    // Entrada virtual (jugador automatico): sus eventos entran por el mismo camino que los de SDL y los reales de ratón y teclado se descartan
    auto *input = Components::get()->Input();
    const bool virtualInput = input != nullptr && input->isVirtualMode();
    if (virtualInput) {
        input->mergeRealCameraKeys();   // modo "mirar": WASD/QE/ZC/flechas reales mueven la camara (no-op si no esta activo)
        for (auto &ve : input->takeVirtualEvents()) dispatchMouse(ve, false);
    }

    while (SDL_PollEvent(&e)) {
        if (virtualInput) {
            switch (e.type) {
                case SDL_MOUSEWHEEL:
                    if (input->isMergeRealCamera()) { input->noteRealCameraInput(); break; }   // rueda real = zoom de camara en modo "mirar"
                    continue;
                case SDL_MOUSEMOTION: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
                case SDL_KEYDOWN: case SDL_KEYUP: case SDL_TEXTINPUT: continue;
                default: break;
            }
        }
        Components::get()->Window()->CheckForResizeOpenGLWindow(e);
        dispatchMouse(e, true);
    }
}

void Brakeza::ControlFrameRate() const
{
#ifdef __EMSCRIPTEN__
    return;     // en el navegador marca el ritmo requestAnimationFrame; SDL_Delay bloquearia la pestana
#endif
    if (!Config::get()->LIMIT_FRAMERATE) return;

    const float frameDelay = 1000.0f / static_cast<float>(Config::get()->FRAMERATE);
    if (realDeltaTime < frameDelay) {
        SDL_Delay(floor(frameDelay - realDeltaTime));
    }
}

void Brakeza::AddObject3D(Object3D *obj, const std::string &label)
{
    LOG_MESSAGE("[AddObject] Adding object '%s' to scene...", label.c_str());
    obj->setName(label);
    {
        std::unique_lock lock(objectsMutex);
        // ObjectFactory.* ya encola el alta del objeto (ThreadJobLoad*), así que un script que además
        // llame a AddObject3D lo añadiría dos veces: al borrarlo se liberaría dos veces (heap corrupto)
        if (objectsById.find(obj->getId()) != objectsById.end()) {
            LOG_MESSAGE("[AddObject] '%s' ya estaba en la escena, se ignora el alta duplicada", label.c_str());
            return;
        }
        objects.push_back(obj);
        objectsByName[label] = obj;
        objectsById[obj->getId()] = obj;
    }

    obj->ReloadScriptsEnvironment();
    if (componentsManager->Scripting()->isExecuting()) {
        obj->RunStartScripts();
    }
    UndoManager::get().onObjectAdded(obj);
}

void Brakeza::UpdateTimer()
{
    current_ticks = static_cast<float>(timer.getTicks());
    realDeltaTime = current_ticks - last_ticks;
    deltaTime = realDeltaTime * timeScale;
    last_ticks = current_ticks;
    executionTime += deltaTime / 1000.f;
}

void Brakeza::OnStartComponents() const
{
    for (auto &c : componentsManager->getComponents())
        c->onStart();

    Config::get()->ENABLE_LOGGING_STD = false;
    GUI::ShowLoadTime("Time until the components get ready", timer);
}

void Brakeza::PreUpdateComponents() const
{
    for (auto &c : componentsManager->getComponents()) {
        Profiler::get()->setDrawScopeComponent(c->getLabel() + ProfilerConstants::SUFFIX_PRE);
        Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_PRE);
        c->preUpdate();
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_PRE);
    }
}

void Brakeza::OnUpdateComponents() const
{
    for (auto &c : componentsManager->getComponents()) {
        Profiler::get()->setDrawScopeComponent(c->getLabel() + ProfilerConstants::SUFFIX_UPDATE);
        Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_UPDATE);
        c->onUpdate();
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_UPDATE);
    }
}

void Brakeza::PostUpdateComponents() const
{
    for (auto &c: componentsManager->getComponents()) {
        Profiler::get()->setDrawScopeComponent(c->getLabel() + ProfilerConstants::SUFFIX_POST);
        Profiler::StartMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_POST);
        c->postUpdate();
        Profiler::EndMeasure(Profiler::get()->getComponentMeasures(), c->getLabel() + ProfilerConstants::SUFFIX_POST);
    }
    Profiler::get()->setDrawScopeComponent("after components");
}

void Brakeza::onEndComponents() const
{
    // Deliberately NOT deleting `objects` here. This function only runs once, right after
    // the main loop exits on Config::EXIT -- i.e. exclusively on a full app quit (Shutdown()
    // is the only thing that sets EXIT), never on in-scene transitions (those go through
    // removeAllObjects(), a completely separate deferred-removal path). exit(0) below tears
    // down the whole process anyway, so the OS reclaims GPU/audio/heap memory regardless of
    // whether we free it ourselves first. Deleting every live Object3D individually used to
    // do a per-object Bullet removeCollisionObject() (O(n) linear search each, O(n^2) total)
    // plus unbatched glDeleteBuffers/glDeleteTextures/logging per mesh -- with a busy RTS
    // scene (units/buildings/civilians/traffic/emitters) that made "Quit to desktop" take
    // several seconds. Component::onEnd() below still runs (cheap: closes the audio device
    // and destroys the window/renderer) so the app closes visibly clean.
    for (Component*& component : componentsManager->getComponents())
        component->onEnd();

    delete componentsManager;

    SDL_Quit();
    std::cout << "Exiting... good bye! ;)" << std::endl;
    exit(exitCode);
}

bool Brakeza::setCliParam(const std::string &key, const std::string &value)
{
    cliOptions.rawParams[key] = value;
    auto &params = Config::get()->cliParams;
    auto it = params.find(key);
    if (it == params.end()) {
        LOG_WARNING("[Brakeza] setCliParam: '%s' is not declared in the project's cli_params", key.c_str());
        return false;
    }
    auto &v = it->second;
    switch (v.type) {
        case Config::CliParamValue::Type::Bool:   v.b = !value.empty() && value != "false" && value != "0"; break;
        case Config::CliParamValue::Type::Number: v.n = std::atof(value.c_str()); break;
        default:                                  v.s = value; break;
    }
    LOG_MESSAGE("[Brakeza] cli param '%s' = '%s'", key.c_str(), value.c_str());
    return true;
}

void Brakeza::AutoLoadProjectOrContinue() const
{
    if (cliOptions.autoload) {
        printf("[Brakeza] ProjectLoader::LoadProject START\n"); fflush(stdout);
        ProjectLoader::LoadProject(Config::get()->PROJECTS_FOLDER + cliOptions.project);
        printf("[Brakeza] ProjectLoader::LoadProject DONE\n"); fflush(stdout);
        Config::get()->ENABLE_IMGUI = false;
        // El backend SDL2 de ImGui desactiva la captura automática del ratón de SDL al inicializarse
        // (imgui_impl_sdl2.cpp: SDL_HINT_MOUSE_AUTO_CAPTURE = "0") porque la hace él por frame con
        // SDL_CaptureMouse() en ImGui_ImplSDL2_NewFrame(). Con ImGui apagado ese NewFrame ya no corre,
        // así que nadie capturaba: soltar el botón fuera de la ventana no llegaba y el arrastre /
        // la selección por recuadro se quedaban "pegados" al volver. SDL relee este hint en caliente.
        SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE, "1");
        // Autoload runs have no ImGui/in-app console to look at, so mirror LOG_MESSAGE/Lua
        // print() (routed through Logging::Message) to stdout instead of the default
        // interactive-mode behaviour (silent after startup, GUI console only) -- otherwise a
        // headless/CI run (scenario runs) produces no visible output at all.
        Config::get()->ENABLE_LOGGING_STD = true;
        printf("[Brakeza] PlayLUAScripts START\n"); fflush(stdout);
        componentsManager->Scripting()->PlayLUAScripts();
        printf("[Brakeza] PlayLUAScripts DONE\n"); fflush(stdout);
        return;
    }

    SceneLoader::LoadScene(Config::get()->CONFIG_FOLDER + Config::get()->DEFAULT_SCENE);
    FileSystemGUI::autoExpandScene = false;
}

void Brakeza::onUpdateSDLPollEventComponents(SDL_Event *event) const
{
    for (Component* &component : componentsManager->getComponents())
        component->onSDLPollEvent(event, Config::get()->EXIT);
}

unsigned int Brakeza::getNextUniqueObjectId()
{
    // atomic: AnimationData::cloneInto/ModelData::cloneInto llaman a esto desde
    // ThreadJobLoadMesh3DAnimation::fnProcess() (worker thread, hasta 4 en paralelo,
    // ver Brakeza::pool.setMaxConcurrentTasks(4)) cuando varios civiles spawnean a la vez
    // y comparten el mismo FBX de animacion en cache (cache-HIT -> clone). Un
    // 'static unsigned int' + '++' sin atomic es una data race real (UB) que puede hacer
    // que dos objetos distintos acaben con el mismo id.
    static std::atomic<unsigned int> counter{0};
    return ++counter;
}

std::string Brakeza::UniqueObjectLabel(const char *prefix)
{
    return prefix + std::string("_") + std::to_string(get()->getTimer()->getTicks());
}

Object3D *Brakeza::getObjectByName(const std::string &label) const
{
    std::shared_lock lock(objectsMutex);
    auto it = objectsByName.find(label);
    if (it != objectsByName.end()) return it->second;
    return nullptr;
}

void Brakeza::renameObject(Object3D *obj, const std::string &name)
{
    if (obj == nullptr || obj->getName() == name) return;
    std::unique_lock lock(objectsMutex);
    if (objectsById.find(obj->getId()) != objectsById.end()) {
        auto it = objectsByName.find(obj->getName());
        if (it != objectsByName.end() && it->second == obj) objectsByName.erase(it);
        objectsByName[name] = obj;
    }
    obj->setName(name);
}

void Brakeza::removeObjectFromIndex(Object3D *obj)
{
    auto it = objectsByName.find(obj->getName());
    if (it != objectsByName.end() && it->second == obj)
        objectsByName.erase(it);
    objectsById.erase(obj->getId());
}

Object3D *Brakeza::getObjectById(const unsigned int id) const
{
    std::shared_lock lock(objectsMutex);
    auto it = objectsById.find(id);
    return it != objectsById.end() ? it->second : nullptr;
}

Object3D *Brakeza::getObjectByIndex(int index) const
{
    std::shared_lock lock(objectsMutex);
    return objects[index];
}

Object3D *Brakeza::getObjectAtScreen(int rawX, int rawY) const
{
    auto *window = Components::get()->Window();
    int renderX = (int)((float)rawX / (float)window->getWidth()  * (float)window->getWidthRender());
    int renderY = (int)((float)rawY / (float)window->getHeight() * (float)window->getHeightRender());
    unsigned int id = window->getObjectIDByPickingColorFramebuffer(renderX, renderY);
    Object3D *obj = getObjectById(id);
    if (obj == nullptr) {
        obj = Components::get()->Render()->hitTestAvatar(rawX, rawY);
    }
    return obj;
}

bool Brakeza::ReadArgs(int argc, char **argv)
{
    cxxopts::Options options(
        "Brakeza3D",
        "Thanks for using Brakeza3D!. Here you can see argument's options:"
    );

    options.add_options()
        ("p,project", "Project file", cxxopts::value<std::string>())
        ("set", "Generic key=value CLI param, repeatable. Meaning is defined entirely by the "
                "loaded project's own 'cli_params' declaration -- the engine never interprets it.",
                cxxopts::value<std::vector<std::string>>())
        ("exit-after", "Force-quit N seconds after startup (safety watchdog for headless/automated runs)",
                cxxopts::value<float>())
        ("log-console", "Enable the general log (ImGui console, stdout, Lua print). Off by default")
        ("observer-ai", "Enable EngineObserver (brakeza_events.jsonl + periodic state dump). Off by default")
        ("no-profiler", "Disable all profiler time measurements (frame, components, loop sections, scripts, GPU) for the lowest overhead")
        ("no-vsync", "Start with V-Sync off (A/B tests of the buffer-swap wait; the menu toggle still works)")
        ("no-frame-limit", "Start without the frame-rate limiter (SDL_Delay), for performance measurements")
        ("net-lag", "Network conditioner: added round-trip latency in ms (testing)", cxxopts::value<float>())
        ("net-jitter", "Network conditioner: random latency variation in ms (testing)", cxxopts::value<float>())
        ("net-loss", "Network conditioner: packet loss percentage 0-100 (testing)", cxxopts::value<float>())
        ("h,help", "Help")
    ;

    auto result = options.parse(argc, argv);

    if (result.count("log-console")) Config::get()->ENABLE_LOGGING_CONSOLE = true;
    if (result.count("observer-ai")) Config::get()->OBSERVER_AI_ENABLED = true;
    if (result.count("no-profiler")) Profiler::setMeasuring(false);
    if (result.count("no-vsync")) Config::get()->V_SYNC = false;
    if (result.count("no-frame-limit")) Config::get()->LIMIT_FRAMERATE = false;

    if (result.count("help")) {
        std::cout << options.help() << std::endl;
        return true;
    }

    cliOptions.autoload = false;

    if (result.count("p")) {
        cliOptions.autoload = true;
        cliOptions.project = result["p"].as<std::string>();
        LOG_MESSAGE("[Brakeza] Autoload project: %s", cliOptions.project.c_str());
    }

    // Juego construido (ProjectBuilder): sin "-p", "config/runtime.json" indica el proyecto a arrancar directamente
    if (!cliOptions.autoload) {
        const std::string runtimeFile = Config::get()->CONFIG_FOLDER + "runtime.json";
        if (Tools::FileExists(runtimeFile.c_str())) {
            if (char *raw = Tools::ReadFile(runtimeFile)) {
                cJSON *json = cJSON_Parse(raw);
                free(raw);
                const cJSON *proj = json ? cJSON_GetObjectItemCaseSensitive(json, "project") : nullptr;
                if (cJSON_IsString(proj) && proj->valuestring != nullptr && proj->valuestring[0] != '\0') {
                    cliOptions.autoload = true;
                    cliOptions.project = proj->valuestring;
                    LOG_MESSAGE("[Brakeza] Runtime project: %s", cliOptions.project.c_str());
                }
                if (json) cJSON_Delete(json);
            }
        }
    }

    cliOptions.exitAfterSeconds = result.count("exit-after") ? result["exit-after"].as<float>() : 0.0f;
    cliOptions.netLagMs    = result.count("net-lag")    ? std::max(0.0f, result["net-lag"].as<float>()) : 0.0f;
    cliOptions.netJitterMs = result.count("net-jitter") ? std::max(0.0f, result["net-jitter"].as<float>()) : 0.0f;
    cliOptions.netLossPct  = result.count("net-loss")   ? std::min(100.0f, std::max(0.0f, result["net-loss"].as<float>())) : 0.0f;

    cliOptions.rawParams.clear();
    if (result.count("set")) {
        for (auto &kv : result["set"].as<std::vector<std::string>>()) {
            auto pos = kv.find('=');
            if (pos == std::string::npos) {
                LOG_WARNING("[Brakeza] --set ignored, expected key=value: '%s'", kv.c_str());
                continue;
            }
            cliOptions.rawParams[kv.substr(0, pos)] = kv.substr(pos + 1);
            LOG_MESSAGE("[Brakeza] --set %s=%s", kv.substr(0, pos).c_str(), kv.substr(pos + 1).c_str());
        }
    }

    return false;
}

Brakeza::~Brakeza()
{
    ImGui::DestroyContext();

    for (const auto o : objects)
        delete o;
}
