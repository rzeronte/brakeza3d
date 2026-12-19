/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
#ifndef SDL2_3D_ENGINE_ENGINESETUP_H
#define SDL2_3D_ENGINE_ENGINESETUP_H

#include "3D/Vertex3D.h"
#include "Misc/ScriptLUA.h"
#include <GL/glew.h>
#include <map>

class Config {

public:
    static Config *get();

    static Config *instance;

    bool EXIT = false;

    // TITLE/VERSION
    std::string ENGINE_TITLE = "Brakeza3D - By Eduardo Rodriguez Alvarez";
    std::string ABOUT_ME = "By Eduardo Rodriguez Alvarez";
    std::string ENGINE_VERSION = "v0.26.12";

    std::string ENGINE_WEBSITE = "https://www.brakeza.com";
    std::string ENGINE_SOURCE_WEBSITE = "https://github.com/rzeronte/brakeza3d";

    // DEFAULT APP ICONS
    std::string iconApplication = "application.png";
    std::string mouseIcon = "mouse.png";
    std::string LOGO_BRAKEZA = "logo.png";

    // FOLDERS
    std::string ROOT_FOLDER           = "../";
    std::string CONFIG_FOLDER         = "../config/";
    std::string SHADERS_FOLDER        = "../GLSL/";
    std::string ASSETS_FOLDER         = "../assets/";    std::string DOCUMENTATION_FOLDER  = "../doc/GUI/";
    std::string SPRITES_FOLDER        = ASSETS_FOLDER + "sprites/";
    std::string MAPS_FOLDER           = ASSETS_FOLDER + "maps/";
    std::string IMAGES_FOLDER         = ASSETS_FOLDER + "images/";
    std::string VIDEOS_FOLDER         = ASSETS_FOLDER + "videos/";
    std::string SOUNDS_FOLDER         = ASSETS_FOLDER + "sounds/";
    std::string MODELS_FOLDER         = ASSETS_FOLDER + "models/";
    std::string LIGHTS_FOLDER         = MODELS_FOLDER + "lights/";
    std::string ANIMATIONS_FOLDER     = ASSETS_FOLDER + "animations/";
    std::string TEMPLATES_FOLDER      = ASSETS_FOLDER + "templates/";
    std::string FONTS_FOLDER          = ASSETS_FOLDER + "fonts/";
    std::string TEXTURES_FOLDER       = ASSETS_FOLDER + "textures/";
    std::string GRIDS_FOLDER          = ASSETS_FOLDER + "grids/";
    std::string ICONS_FOLDER          = ASSETS_FOLDER + "icons/";
    std::string SCRIPTS_FOLDER        = ASSETS_FOLDER + "scripts/";
    std::string PROJECTS_FOLDER       = ASSETS_FOLDER + "projects/";
    std::string SCENES_FOLDER         = ASSETS_FOLDER + "scenes/";
    std::string NET_LOGS_FOLDER       = ROOT_FOLDER + "logs/net/";      // volcados de desync y replays de red
    std::string CUSTOM_SHADERS_FOLDER = ASSETS_FOLDER + "shaders/";
    std::string UI_WIDGETS_FOLDER     = ASSETS_FOLDER + "ui/";
    std::string SCREENSHOTS_FOLDER    = ASSETS_FOLDER + "screenshots/";
    std::string DOWNLOADS_FOLDER      = ASSETS_FOLDER + "downloads/";
    std::string DEFAULT_SOUNDS_FILE   = "sounds.json";
    std::string DEFAULT_SCENE         = "brakeza.json";
    std::string DOCUMENTATION_CONFIG  = "documentation.json";
    std::string CAMERA_OBJECT_NAME    = "Camera";
    std::string GUI_ICON_SHEET        = "sheet.png";
    std::string SPLASH_FILENAME       = "splash.png";
    std::string ICONS_CONFIG          = "icons.json";

    std::string DOWNLOADS_SCRIPTS_FOLDER = SCRIPTS_FOLDER + "Downloads/";
    std::string DOWNLOADS_SHADERS_FOLDER = CUSTOM_SHADERS_FOLDER + "Downloads/";

    std::string SCRIPTS_EXT     = "json";
    std::string SCENES_EXT      = "json";
    std::string SHADERS_EXT     = "json";
    std::string PROJECTS_EXT    = "json";
    std::string IMAGES_EXT      = "png";
    std::string MESH3D_EXT      = "fbx";
    std::string SOUNDS_EXT      = "wav";

    // GLOBAL AXIS DIRECTIONS
    Vertex3D right = Vertex3D(1, 0, 0);
    Vertex3D up = Vertex3D(0, 1, 0);
    Vertex3D forward = Vertex3D(0, 0, 1);
    Vertex3D left = right.getInverse();
    Vertex3D down = up.getInverse();
    Vertex3D backward = forward.getInverse();

    // WINDOW RESOLUTION
    const int screenWidth = 1280;
    const int screenHeight = 720;

    // RENDER SIZE
    const int renderWidth = 800;
    const int renderHeight = 600;

    // SHEET ICONS SIZE
    int GUI_ICON_SHEET_W = 32;
    int GUI_ICON_SHEET_H = 32;

    // GRAVITY
    Vertex3D gravity = Vertex3D(0, -9.8f, 0);

    // Global ON/OFF Render settings
    bool ENABLE_SPLASH = true;
    bool ENABLE_FORWARD_RENDER = false;
    bool ENABLE_LIGHTS = true;
    bool ENABLE_SHADOW_MAPPING = true;
    bool ENABLE_DOF_BLUR = false;
    bool ENABLE_POST_PROCESSING_CHAIN = true;
    bool ENABLE_TRIANGLE_MODE_DEPTHMAP = false;
    bool ENABLE_GAMEPAD_CONTROLLER = true;
    bool ENABLE_FRUSTUM_CULLING = true;
    bool ENABLE_SOUND = true;
    // Log general (consola de ImGui + salida estándar + print de Lua). Apagado por defecto (coste por
    // línea: std::endl vacía el búfer); se activa con --log-console o desde el menú Logging. Los errores
    // salen siempre por la salida estándar (Logging::Error, forceSTD).
    bool ENABLE_LOGGING_CONSOLE = false;
    bool ENABLE_LOGGING_STD = true;
    // Logs por objeto de alta frecuencia (destructores de Object3D/Mesh3D/Collider). Apagado por
    // defecto: al volver al menú se destruyen ~1000 objetos y 2-3 líneas por objeto con
    // std::endl congelaban ~1 s el frame. Activar al perseguir un crash (el SEH handler imprime
    // la dirección y el log de ~Object3D la cruza con el objeto destruido).
    bool ENABLE_LOGGING_VERBOSE = false;
    // EngineObserver (brakeza_events.jsonl + estado cada 60 frames): diagnóstico para la IA. Apagado por
    // defecto; se activa con --observer-ai o desde el menú Logging.
    bool OBSERVER_AI_ENABLED = false;
    // Proyecto construido sin código fuente: los scripts Lua se leen de "<x>.luac" (bytecode) en vez de "<x>.lua".
    // Lo fija ProjectLoader::LoadProject desde la clave "precompiledScripts" del JSON del proyecto.
    bool PRECOMPILED_SCRIPTS = false;
    bool ENABLE_IMGUI = true;
    bool ENABLE_IMGUI_TOOLBAR = true;
    bool ENABLE_IMGUI_STATUSBAR = true;
    float STATUS_BAR_HEIGHT = 29.0f;
    float TOOL_BAR_HEIGHT = 40.0f;
    bool ENABLE_GRID_BACKGROUND = true;
    // Pasos que recuerda el undo/redo del editor (menú Edit). Se limita a [1, 1000]
    int UNDO_MAX_STEPS = 100;

    // Render options
    bool LIMIT_FRAMERATE = false;
    bool V_SYNC = true;
    int FRAMERATE = 60;

    float FRUSTUM_NEARPLANE_DISTANCE = 0.1f;
    float FRUSTUM_FARPLANE_DISTANCE = 1000;
    float HORIZONTAL_FOV = 90;

    // Draw axis
    bool RENDER_OBJECTS_AXIS = false;
    float OBJECT_AXIS_SIZE = 1.0f;

    // Render geometry modes
    bool TRIANGLE_MODE_PIXELS = false;
    bool TRIANGLE_MODE_WIREFRAME = false;
    bool TRIANGLE_MODE_SHADING = false;
    bool TRIANGLE_MODE_PICKING_COLORS = false;
    bool TRIANGLE_MODE_TEXTURIZED = true;

    // Avatar system (Show object icons in 3D world).
    // Lights enabled by default (they have no visible mesh); other types opt-in.
    bool SHOW_AVATARS = true;
    bool SHOW_AVATAR_OBJECT3D             = false;
    bool SHOW_AVATAR_MESH3D               = false;
    bool SHOW_AVATAR_MESH3D_ANIMATION     = false;
    bool SHOW_AVATAR_LIGHT_POINT          = true;
    bool SHOW_AVATAR_LIGHT_SPOT           = true;
    bool SHOW_AVATAR_PARTICLE_EMITTER     = true;
    bool SHOW_AVATAR_IMAGE3D_ANIMATION    = false;
    bool SHOW_AVATAR_IMAGE3D_ANIMATION360 = false;
    bool SHOW_AVATAR_IMAGE2D_ANIMATION    = false;
    bool SHOW_AVATAR_IMAGE3D              = false;
    bool SHOW_AVATAR_IMAGE2D              = false;
    bool SHOW_AVATAR_SWARM                = false;
    bool SHOW_AVATAR_SOUND3D              = false;

    // View options
    bool DRAW_ANIMATION_BONES = false;
    bool DRAW_MESH3D_AABB = false;
    bool DRAW_MESH3D_OCTREE = false;
    bool DRAW_MESH3D_GRID = false;
    bool DRAW_MESH3D_TEST_PASSED = true;
    bool DRAW_MESH3D_TEST_NOT_PASSED = false;
    bool DRAW_MESH3D_GRID_ASTAR = false;

    bool DRAW_LIGHTS_DIRECTION = false;
    bool FULLSCREEN = false;
    // FULLSCREEN a secas siempre usó SDL_WINDOW_FULLSCREEN_DESKTOP ("borderless") -- la ventana
    // sigue compuesta por DWM en Windows, que puede imponer su propio ritmo de presentación por
    // encima de lo que pida la app (vsync real u OFF). EXCLUSIVE_FULLSCREEN activa
    // SDL_WINDOW_FULLSCREEN de verdad (fuera de DWM) para poder comparar y descartar esa
    // interferencia. Solo tiene efecto si FULLSCREEN también está a true.
    bool EXCLUSIVE_FULLSCREEN = false;
    bool DRAW_FPS_RENDER = true;

    float FRUSTUM_CLIPPING_DISTANCE = 0.00075f;
    float SORT_OBJECTS_INTERVAL_MS = 150.0f;

    // ShadowMapping options
    bool SHADOW_MAPPING_DEBUG = false;
    float SHADOW_MAPPING_INTENSITY = 4.0f;
    bool SHADOW_MAPPING_ENABLE_DIRECTIONAL_LIGHT = true;
    float SHADOW_MAPPING_DEPTH_NEAR_PLANE = 1.0f;
    float SHADOW_MAPPING_DEPTH_FAR_PLANE = 200.0f;
    float SHADOW_MAPPING_FRUSTUM_SIZE = 30.0f;
    int SHADOW_MAP_RESOLUTION = 2048;
    int SHADOW_MAPPING_PCF_KERNEL_SIZE = 2;
    glm::vec3 SHADOW_MAPPING_FOCUS = glm::vec3(0.0f, 0.0f, 0.0f);

    // SpriteDirectional3D Default size
    float BILLBOARD_WIDTH_DEFAULT = 100.f;
    float BILLBOARD_HEIGHT_DEFAULT = 100.f;

    // SOUND
    float SOUND_VOLUME_MUSIC = 40;
    float SOUND_VOLUME_FX = 50;

    // KEYBOARD
    float WALKING_SPEED = 0.25f;
    float STRAFE_SPEED = 0.25f;
    // Shift + cursores arriba/abajo (subir/bajar). Aparte de WALKING_SPEED para poder equilibrarlo con el lateral
    float VERTICAL_SPEED = 0.175f;

    // MOUSE
    float MOUSE_SENSITIVITY = 0.075;
    // Multiplicador de la sensibilidad en vertical (pitch) respecto a la horizontal (yaw); 1 = igual
    float MOUSE_PITCH_RATIO = 0.7f;
    // Multiplicador del pan vertical (Shift + botón central) respecto al horizontal; 1 = igual
    float MOUSE_PAN_VERTICAL_RATIO = 0.7f;
    // Pan (Shift + botón central): 1 = la escena sigue al cursor píxel a píxel (como Blender), a la
    // distancia del objeto seleccionado o, sin selección, del punto de enfoque de la cámara
    float MOUSE_PAN_SENSITIVITY = 1.0f;
    // Rueda del ratón: acercarse/alejarse hacia donde apunta el cursor en vez de hacia delante
    bool ZOOM_TO_CURSOR = false;
    bool MOUSE_CLICK_SELECT_OBJECT3D = true;

    // COLLISION SYSTEM
    int BULLET_MAX_SUBSTEPS = 4;
    int BULLET_FIXED_TIME_STEPS = 60;
    bool BULLET_DEBUG_MODE = false;
    bool BULLET_CHECK_ALL_PAIRS = true;
    bool LOG_COLLISION_OBJECTS = false;

    float PLAYER_CAPSULE_RADIUS = 0.5f;
    float PLAYER_CAPSULE_HEIGHT = 1.8f;

    //LIGHTNING EFFECT
    float LIGHTNING_GENERATIONS = 5;
    float LIGHTNING_OFFSET_REDUCTION = 650.f;
    float LIGHTNING_PROBABILITY_BRANCH = 1.5f;
    float LIGHTNING_SEGMENT_SHIFT = 2.5f;
    float SPLASH_COUNTDOWN_TIME = 4.0f;
    bool SHOW_ABOUT_ME_MODAL = false;

    // CUSTOM SHADER TEMPLATES
    std::string TEMPLATE_SHADER_POSTPROCESSING_VS = TEMPLATES_FOLDER + "shader-postprocessing-template.vs";
    std::string TEMPLATE_SHADER_POSTPROCESSING_FS = TEMPLATES_FOLDER + "shader-postprocessing-template.fs";
    std::string TEMPLATE_SHADER_OBJECT_VS = TEMPLATES_FOLDER + "shader-object-template.vs";
    std::string TEMPLATE_SHADER_OBJECT_FS = TEMPLATES_FOLDER + "shader-object-template.fs";

    // SCRIPT TEMPLATE
    std::string TEMPLATE_SCRIPT = TEMPLATES_FOLDER + "script-template.lua";

    // API ENDPOINT
    std::string URL_ASSETS_HUB_API = "https://api.brakeza.com";
    std::string URL_ASSETS_HUB_URL = "https://hub.brakeza.com";

    std::string MODAL_CREATE_PROJECT_TITLE_ID = "Create project dialog";
    std::string MODAL_CREATE_SCRIPT_TITLE_ID = "Create script dialog";
    std::string MODAL_CREATE_SHADER_TITLE_ID = "Create shader dialog";
    std::string MODAL_CREATE_SCENE_TITLE_ID = "Create scene dialog";

    // GLOBAL ENUMS
    enum SoundChannels {
        SND_GLOBAL = -1,
    };

    typedef enum {
        LUA_STOP = 0,
        LUA_PLAY = 1,
    } LuaStateScripts;

    enum collisionGroups {
        Player = 1,
        Enemy = 2,
        Projectile = 4,
        ProjectileEnemy = 8,
        Health = 16,
        Weapon = 32,
        StaticWorld = 64,
        AllFilter = -1  //all bits sets: DefaultFilter | StaticFilter | KinematicFilter | DebrisFilter | SensorTrigger
    };

    struct DragDropCustomShaderData {
        const char* folder;
        const char* file;
    };

    enum ShaderSystemVariables {
        deltaTime = 0,
        executionTime = 1,
        diffuse = 2,
        specular = 3
    };

    enum CollisionSource {
        OBJECT_COLLIDER = 1,
        BONE_COLLIDER = 2
    };

    enum class ImGUIConfigs {
        DEFAULT,
        DESIGN,
        CODING
    };

    // DEV TESTING PURPOSE
    float TESTING_INT1 = 0.1f;
    float TESTING_INT2 = 0.03f;
    float TESTING_INT3 = 1;

    static int FindBlendModeIndex(GLenum mode) {
        for (int i = 0; i < 15; i++) {
            if (blend_values[i] == mode)
                return i;
        }
        return 0;
    }

    static inline const char* blend_modes[] = {
        "GL_ZERO",
        "GL_ONE",
        "GL_SRC_COLOR",
        "GL_ONE_MINUS_SRC_COLOR",
        "GL_DST_COLOR",
        "GL_ONE_MINUS_DST_COLOR",
        "GL_SRC_ALPHA",
        "GL_ONE_MINUS_SRC_ALPHA",
        "GL_DST_ALPHA",
        "GL_ONE_MINUS_DST_ALPHA",
        "GL_SRC_ALPHA_SATURATE",
        "GL_CONSTANT_COLOR",
        "GL_ONE_MINUS_CONSTANT_COLOR",
        "GL_CONSTANT_ALPHA",
        "GL_ONE_MINUS_CONSTANT_ALPHA"
    };

    static inline GLenum blend_values[] = {
        GL_ZERO,
        GL_ONE,
        GL_SRC_COLOR,
        GL_ONE_MINUS_SRC_COLOR,
        GL_DST_COLOR,
        GL_ONE_MINUS_DST_COLOR,
        GL_SRC_ALPHA,
        GL_ONE_MINUS_SRC_ALPHA,
        GL_DST_ALPHA,
        GL_ONE_MINUS_DST_ALPHA,
        GL_SRC_ALPHA_SATURATE,
        GL_CONSTANT_COLOR,
        GL_ONE_MINUS_CONSTANT_COLOR,
        GL_CONSTANT_ALPHA,
        GL_ONE_MINUS_CONSTANT_ALPHA
    };

    struct LineCommandOptions {
        bool autoload = false;
        std::string project;
        float exitAfterSeconds = 0.0f; // <= 0 => disabled. Generic watchdog, no project semantics.
        std::map<std::string, std::string> rawParams; // from repeated --set key=value, unvalidated
        float netLagMs = 0.0f;      // --net-lag: latencia añadida al RTT por el NetConditioner (0 = nada)
        float netJitterMs = 0.0f;   // --net-jitter
        float netLossPct = 0.0f;    // --net-loss: 0..100
    };

    // Resolved value of one project-declared "cli_params" entry (assets/projects/*.json).
    // The engine only knows name/type/default here -- it never interprets what the name means,
    // that lives entirely in the project's own Lua (see AutoRun.lua in the RTS project).
    struct CliParamValue {
        enum class Type { String, Bool, Number } type = Type::String;
        std::string s;
        bool b = false;
        double n = 0;
    };

    std::map<std::string, CliParamValue> cliParams;
};

#endif //SDL2_3D_ENGINE_ENGINESETUP_H