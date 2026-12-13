cmake_minimum_required(VERSION 3.10)
project(Brakeza3D)

if(WIN32)
    enable_language(RC)   # windres (MinGW) para resources/windows/brakeza3d.rc
endif()

set(CMAKE_CXX_STANDARD 17)

# GCC 14+ checks template bodies when they are parsed: sol2 3.2.3 (sol/sol.hpp) has a dead
# sol::optional<T&>::emplace that calls a member which does not exist, and it stops compiling
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 14)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-template-body")
endif ()

# glm >= 1.0 (Ubuntu 26.04) refuses the gtx extensions (euler_angles...) without this
add_compile_definitions(GLM_ENABLE_EXPERIMENTAL)

# SDL
set(SDL2_LIBRARY "SDL2")
set(SDL2_IMAGE_LIBRARY "SDL2_image")
set(SDL2_TTF_LIBRARY "SDL2_ttf")

# Bullet
set(BULLET_SOFTBODY_LIBRARY "BulletSoftBody")
set(BULLET_DYNAMICS_LIBRARY "BulletDynamics")
set(BULLET_COLLISION_LIBRARY "BulletCollision")
set(BULLET_LINEARMATH_LIBRARY "LinearMath")

# Assimp
set(ASSIMP_LIBRARY "assimp")

# Lua
if(WIN32)
    set(LUA_LIBRARY "lua52")
else()
    set(LUA_LIBRARY "lua5.2")
endif()

# LuaJIT (rama luajit): estatica, compilada con LUAJIT_ENABLE_LUA52COMPAT; cabeceras y .a en third_party/luajit.
# -DUSE_LUAJIT=OFF vuelve a Lua 5.2 del sistema.
option(USE_LUAJIT "Use the bundled LuaJIT instead of system Lua 5.2" ON)

# Zonas de profiling para Tracy (ver include/Render/ProfilerZones.h)
option(BRAKEZA_TRACY "Enable Tracy profiler instrumentation" OFF)
if(WIN32 AND USE_LUAJIT AND EXISTS "${CMAKE_SOURCE_DIR}/third_party/luajit/lib/libluajit.a")
    set(LUA_LIBRARY "${CMAKE_SOURCE_DIR}/third_party/luajit/lib/libluajit.a")
    set(LUAJIT_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/third_party/luajit/include")
endif()

# OpenGL
if(WIN32)
    set(OPENGL_LIBRARY "opengl32")
else()
    set(OPENGL_LIBRARY "GL")
endif()

# GLEW
if(WIN32)
    set(GLEW_LIBRARY "glew32")
else()
    set(GLEW_LIBRARY "GLEW")
endif()

# cURL (same name on all platforms)
set(CURL_LIBRARY "curl")

# FFmpeg
set(AVCODEC_LIBRARY "avcodec")
set(AVFORMAT_LIBRARY "avformat")
set(AVUTIL_LIBRARY "avutil")
set(SWSCALE_LIBRARY "swscale")
set(SWRESAMPLE_LIBRARY "swresample")

# Include directories
if(WIN32)
    set(SDL2_INCLUDE_DIRS "${CMAKE_CXX_COMPILER}/../../include/SDL2")
    set(BULLET_INCLUDE_DIRS "${CMAKE_CXX_COMPILER}/../../include/bullet")
    set(ASSIMP_INCLUDE_DIRS "${CMAKE_CXX_COMPILER}/../../include/assimp")
    set(LUA_INCLUDE_DIR "${CMAKE_CXX_COMPILER}/../../include/")
    set(OPENGL_INCLUDE_DIR "${CMAKE_CXX_COMPILER}/../../include/")
    set(GLEW_INCLUDE_DIRS "${CMAKE_CXX_COMPILER}/../../include/")
    set(CURL_INCLUDE_DIRS "${CMAKE_CXX_COMPILER}/../../include/")
endif()

if(UNIX AND NOT APPLE)
    set(SDL2_INCLUDE_DIRS "/usr/include/SDL2")
    set(BULLET_INCLUDE_DIRS "/usr/include/bullet")
    set(ASSIMP_INCLUDE_DIRS "/usr/include/assimp")
    set(LUA_INCLUDE_DIR "/usr/include/")
    set(OPENGL_INCLUDE_DIR "/usr/include/")
    set(GLEW_INCLUDE_DIRS "/usr/include/")
    set(CURL_INCLUDE_DIRS "/usr/include/")
endif()

set(DEARIMGUI_INCLUDE_DIRS imgui)
set(IMGUI_NODE_EDITOR_INCLUDE_DIRS include/GUI/imgui-node-editor-master)

add_executable(Brakeza3D
        # Main
        main.cpp

        # Root
        src/Brakeza.cpp include/Brakeza.h
        src/Config.cpp include/Config.h
        src/Loaders/ProjectLoader.cpp include/Loaders/ProjectLoader.h
        src/Loaders/ProjectBuilder.cpp include/Loaders/ProjectBuilder.h
        src/Loaders/SceneLoader.cpp include/Loaders/SceneLoader.h
        src/Loaders/Scene.cpp include/Loaders/Scene.h
        src/Loaders/FBXLightLoader.cpp include/Loaders/FBXLightLoader.h
        include/LUA/BrakezaLuaBridge.h
        include/SceneObjectTypes.h

        # 2D
        src/Misc/Button.cpp include/Misc/Button.h
        src/2D/Image2D.cpp include/2D/Image2D.h
        src/2D/Image2DAnimation.cpp include/2D/Image2DAnimation.h
        src/2D/Point2D.cpp include/Render/Point2D.h
        src/2D/TextureAnimated.cpp include/Render/TextureAnimated.h
        src/2D/TextureAnimatedDirectional.cpp include/Render/TextureAnimatedDirectional.h
        src/2D/TextWriter.cpp include/Render/TextWriter.h
        include/Misc/ButtonsCallbacks.h

        # Collision
        src/Render/Collider.cpp include/Render/Collider.h
        src/Render/ColliderMesh3DAnimation.cpp include/Render/AssimpAnimationService.h
        src/Render/CollisionInfo.cpp include/Render/CollisionInfo.h
        src/Render/Mesh3DShaderChain.cpp include/Render/Mesh3DShaderChain.h
        src/Render/UndoManager.cpp include/Render/UndoManager.h

        # Components
        src/Components/Component.cpp include/Components/Component.h
        src/Components/ComponentCamera.cpp include/Components/ComponentCamera.h
        src/Components/ComponentCollisions.cpp include/Components/ComponentCollisions.h
        src/Components/ComponentInput.cpp include/Components/ComponentInput.h
        src/Components/ComponentRender.cpp include/Components/ComponentRender.h
        src/Render/SelectionManager.cpp include/Render/SelectionManager.h
        src/Render/UI/UIManager.cpp include/Render/UI/UIManager.h
        src/Components/ComponentScripting.cpp include/Components/ComponentScripting.h
        src/Components/Components.cpp include/Components/Components.h
        src/Components/ComponentSound.cpp include/Components/ComponentSound.h
        src/Audio/miniaudio.cpp
        src/Components/ComponentWindow.cpp include/Components/ComponentWindow.h
        include/Components/Camera3D.h

        # cxxxopts
        cxxxopts/cxxxopts.h

        # GUI
        src/GUI/GUIManager.cpp include/GUI/GUIManager.h
        include/GUI/AddOns/GUIAddonMenu.h
        include/GUI/AddOns/GUIAddonObject3DProperties.h
        include/GUI/AddOns/GUIAddonObjects3D.h
        include/GUI/AddOns/GUIAddonProjectSetup.h
        include/GUI/AddOns/GUIAddonToolbar.h
        include/GUI/AddOns/GUIConsole.h

        # GUI/Inspectors, Windows, Widgets
        include/GUI/Inspectors/Image2DAnimationGUI.h
        include/GUI/Inspectors/Image3DAnimation360GUI.h
        include/GUI/Inspectors/Image3DAnimationGUI.h
        include/GUI/Inspectors/Image3DGUI.h
        include/GUI/Inspectors/LightSpotGUI.h
        include/GUI/Inspectors/Mesh3DAnimationGUI.h
        include/GUI/Inspectors/Object3DGUI.h
        include/GUI/Windows/ScriptLuaGUI.h
        include/GUI/Inspectors/SwarmGUI.h

        # imgui
        imgui/imgui.cpp imgui/imgui.h
        imgui/imgui_demo.cpp
        imgui/imgui_draw.cpp
        imgui/imgui_tables.cpp
        imgui/imgui_widgets.cpp
        imgui/ImGuizmo.cpp imgui/ImGuizmo.h
        imgui/imconfig.h
        imgui/imgui_internal.h
        imgui/imstb_rectpack.h
        imgui/imstb_textedit.h
        imgui/imstb_truetype.h

        # imgui/backends
        imgui/backends/imgui_impl_opengl3.cpp imgui/backends/imgui_impl_opengl3.h
        imgui/backends/imgui_impl_sdl2.cpp imgui/backends/imgui_impl_sdl2.h

        # Cache
        src/Cache/ResourceCacheBase.cpp include/Cache/ResourceCacheBase.h
        src/Cache/ImageCache.cpp include/Cache/ImageCache.h
        src/Cache/ModelData.cpp include/Cache/ModelData.h
        src/Render/GeometryLOD.cpp include/Render/GeometryLOD.h
        third_party/meshoptimizer/simplifier.cpp third_party/meshoptimizer/indexgenerator.cpp
        third_party/meshoptimizer/vcacheoptimizer.cpp third_party/meshoptimizer/allocator.cpp
        src/Cache/ModelDataCache.cpp include/Cache/ModelDataCache.h
        src/Cache/AnimationData.cpp include/Cache/AnimationData.h
        src/Cache/AnimationDataCache.cpp include/Cache/AnimationDataCache.h
        src/Cache/ScriptDataCache.cpp include/Cache/ScriptDataCache.h
        src/Cache/ScriptTypeCache.cpp include/Cache/ScriptTypeCache.h
        src/Cache/SceneCache.cpp include/Cache/SceneCache.h
        src/Cache/TextureAnimatedCache.cpp include/Cache/TextureAnimatedCache.h

        # Misc
        src/Misc/cJSON.c include/Misc/cJSON.h
        src/Misc/VideoPlayer.cpp include/Misc/VideoPlayer.h
        src/Render/Color.cpp include/Render/Color.h
        src/Misc/Counter.cpp include/Misc/Counter.h
        src/Render/Grid3D.cpp include/Render/Grid3D.h
        src/Render/Octree.cpp include/Render/Octree.h
        src/Misc/SpatialIndex.cpp include/Misc/SpatialIndex.h
        src/Misc/CrowdSolver.cpp include/Misc/CrowdSolver.h
        src/Misc/SoundPackage.cpp include/Misc/SoundPackage.h
        src/Misc/TextureAtlas.cpp include/Misc/TextureAtlas.h
        src/Render/GlyphAtlas.cpp include/Render/GlyphAtlas.h
        src/Misc/TexturePackage.cpp include/Misc/TexturePackage.h
        src/Misc/Timer.cpp include/Misc/Timer.h
        src/Misc/AssetPaths.cpp include/Misc/AssetPaths.h
        src/Misc/Tools.cpp include/Misc/Tools.h
        src/Misc/ToolsJSON.cpp include/Misc/ToolsJSON.h
        include/Misc/PathFinding.h

        # Objects
        src/3D/Camera3D.cpp include/Components/Camera3D.h
        src/3D/Cube3D.cpp include/3D/Cube3D.h
        src/3D/Image3D.cpp include/3D/Image3D.h
        src/3D/Image3DAnimation.cpp include/3D/Image3DAnimation.h
        src/3D/Image3DAnimation360.cpp include/3D/Image3DAnimation360.h
        src/3D/LightPoint.cpp include/3D/LightPoint.h
        src/3D/LightSpot.cpp include/3D/LightSpot.h
        src/3D/Mesh3D.cpp include/3D/Mesh3D.h
        src/3D/MeshInstances.cpp include/3D/MeshInstances.h
        src/3D/Mesh3DAnimation.cpp include/3D/Mesh3DAnimation.h
        src/3D/Object3D.cpp include/3D/Object3D.h
        src/3D/ParticleEmitter.cpp include/3D/ParticleEmitter.h
        src/Misc/ScriptLUA.cpp include/Misc/ScriptLUA.h
        src/3D/Swarm.cpp include/3D/Swarm.h
        src/3D/Sound3D.cpp include/3D/Sound3D.h
        src/Render/Triangle3D.cpp include/Render/Triangle3D.h
        src/Render/Vector3D.cpp include/3D/Vector3D.h
        src/Render/Vertex3D.cpp include/3D/Vertex3D.h
        include/Render/ParticlesContext.h

        # OpenGL
        src/OpenGL/Base/ShaderBaseOpenGL.cpp include/OpenGL/Base/ShaderBaseOpenGL.h
        src/OpenGL/Base/ShaderBaseCompute.cpp include/OpenGL/Base/ShaderBaseCompute.h
        src/OpenGL/ShaderOGLComputeParticles.cpp include/OpenGL/ShaderOGLComputeParticles.h
        src/OpenGL/ShaderOGLGPUParticles.cpp include/OpenGL/ShaderOGLGPUParticles.h
        src/OpenGL/Code/ShaderBaseCustomOGLCode.cpp include/OpenGL/Code/ShaderBaseCustomOGLCode.h
        src/OpenGL/Base/ShaderBaseOpenGLQuad.cpp include/OpenGL/Base/ShaderBaseOpenGLQuad.h
        src/OpenGL/ShaderOGLBonesTransforms.cpp include/OpenGL/ShaderOGLBonesTransforms.h
        src/OpenGL/ShaderOGLColor.cpp include/OpenGL/ShaderOGLColor.h
        src/OpenGL/ShaderOGLSurfaceMask.cpp include/OpenGL/ShaderOGLSurfaceMask.h
        src/OpenGL/ShaderOGLGroundCircle.cpp include/OpenGL/ShaderOGLGroundCircle.h
        src/OpenGL/ShaderOGLGroundCircles.cpp include/OpenGL/ShaderOGLGroundCircles.h
        src/OpenGL/ShaderOGLGroundDecal.cpp include/OpenGL/ShaderOGLGroundDecal.h
        src/OpenGL/ShaderOGLAxisQuad.cpp include/OpenGL/ShaderOGLAxisQuad.h
        src/OpenGL/ShaderOGLRect.cpp include/OpenGL/ShaderOGLRect.h
        src/OpenGL/ShaderOGLCircle2D.cpp include/OpenGL/ShaderOGLCircle2D.h
        src/OpenGL/Code/ShaderOGLCustomCodeMesh3D.cpp include/OpenGL/Code/ShaderOGLCustomCodeMesh3D.h
        src/OpenGL/Code/ShaderOGLCustomCodePostprocessing.cpp include/OpenGL/Code/ShaderOGLCustomCodePostprocessing.h
        src/OpenGL/Quad/ShaderOGLDepthMap.cpp include/OpenGL/Quad/ShaderOGLDepthMap.h
        src/OpenGL/ShaderOGLImage.cpp include/OpenGL/ShaderOGLImage.h
        src/OpenGL/ShaderOGLUIBatch.cpp include/OpenGL/ShaderOGLUIBatch.h
        src/OpenGL/Quad/ShaderOGLLightPass.cpp include/OpenGL/Quad/ShaderOGLLightPass.h
        src/OpenGL/Quad/ShaderOGLLine.cpp include/OpenGL/Quad/ShaderOGLLine.h
        src/OpenGL/ShaderOGLLine3D.cpp include/OpenGL/ShaderOGLLine3D.h
        src/OpenGL/Quad/ShaderOGLOutline.cpp include/OpenGL/Quad/ShaderOGLOutline.h
        src/OpenGL/ShaderOGLParticles.cpp include/OpenGL/ShaderOGLParticles.h
        src/OpenGL/ShaderOGLPoints.cpp include/OpenGL/ShaderOGLPoints.h
        src/OpenGL/ShaderOGLRenderDeferred.cpp include/OpenGL/ShaderOGLRenderDeferred.h
        src/OpenGL/ShaderOGLRenderForward.cpp include/OpenGL/ShaderOGLRenderForward.h
        src/OpenGL/ShaderOGLShading.cpp include/OpenGL/ShaderOGLShading.h
        src/OpenGL/ShaderOGLShadowPass.cpp include/OpenGL/ShaderOGLShadowPass.h
        src/OpenGL/Quad/ShaderOGLShadowPassDebugLight.cpp include/OpenGL/Quad/ShaderOGLShadowPassDebugLight.h
        src/OpenGL/Quad/ShaderOGLTint.cpp include/OpenGL/Quad/ShaderOGLTint.h
        src/OpenGL/ShaderOGLWire.cpp include/OpenGL/ShaderOGLWire.h
        include/OpenGL/Code/ShaderCustomOGLCodeTypes.h

        # Persistence
        src/Serializers/Image2DAnimationSerializer.cpp include/Serializers/Image2DAnimationSerializer.h
        src/Serializers/Image2DSerializer.cpp include/Serializers/Image2DSerializer.h
        src/Serializers/Image3DAnimation360Serializer.cpp include/Serializers/Image3DAnimation360Serializer.h
        src/Serializers/Image3DAnimationSerializer.cpp include/Serializers/Image3DAnimationSerializer.h
        src/Serializers/Image3DSerializer.cpp include/Serializers/Image3DSerializer.h
        src/Render/JSONSerializerRegistry.cpp include/Render/JSONSerializerRegistry.h
        src/Serializers/LightPointSerializer.cpp include/Serializers/LightPointSerializer.h
        src/Serializers/LightSpotSerializer.cpp include/Serializers/LightSpotSerializer.h
        src/Serializers/Mesh3DAnimationSerializer.cpp include/Serializers/Mesh3DAnimationSerializer.h
        src/Serializers/Mesh3DSerializer.cpp include/Serializers/Mesh3DSerializer.h
        src/Serializers/Object3DSerializer.cpp include/Serializers/Object3DSerializer.h
        src/Serializers/ParticleEmmitterSerializer.cpp include/Serializers/ParticleEmmitterSerializer.h
        src/Serializers/SwarmSerializer.cpp include/Serializers/SwarmSerializer.h
        src/Serializers/Sound3DSerializer.cpp include/Serializers/Sound3DSerializer.h
        include/Render/JSONSerializer.h

        # Physics
        src/3D/Projectile.cpp include/3D/Projectile.h

        # Render
        src/Render/Drawable.cpp include/Render/Drawable.h
        src/Render/Frustum.cpp include/Render/Frustum.h
        src/Render/Image.cpp include/Render/Image.h
        src/Misc/Logging.cpp include/Misc/Logging.h
        src/Render/M3.cpp include/Render/M3.h
        src/Misc/ToolsMaths.cpp include/Misc/ToolsMaths.h
        src/Render/PhysicsDebugDraw.cpp include/Render/PhysicsDebugDraw.h
        src/Render/Plane.cpp include/Render/Plane.h
        src/Render/Transforms.cpp include/Render/Transforms.h
        include/Render/AABB3D.h
        include/Render/EngineObserver.h
        src/GUI/Inspectors/Mesh3DGUI.cpp
        src/GUI/Inspectors/Object3DGUI.cpp
        src/GUI/Windows/ScriptLuaGUI.cpp
        src/GUI/Windows/ShadersGUI.cpp include/GUI/Windows/ShadersGUI.h
        src/GUI/Windows/FileSystemGUI.cpp include/GUI/Windows/FileSystemGUI.h
        src/3D/Cone3D.cpp include/3D/Cone3D.h
        src/Render/Profiler.cpp include/Render/Profiler.h
        src/GUI/AddOns/GUIAddonMenu.cpp
        src/GUI/AddOns/GUIAddonToolbar.cpp
        include/GUI/GUI.h src/GUI/GUI.cpp
        include/GUI/Widgets/IconsGUI.h
        src/GUI/AddOns/GUIAddonObject3DProperties.cpp
        src/GUI/AddOns/GUIAddonProjectSetup.cpp
        src/GUI/AddOns/GUIAddonObjects3D.cpp
        src/GUI/AddOns/GUIConsole.cpp
        src/GUI/Inspectors/Mesh3DGUIAnimation.cpp
        src/OpenGL/Quad/ShaderOGLGrid.cpp include/OpenGL/Quad/ShaderOGLGrid.h
        src/Render/ThreadPool.cpp include/Render/ThreadPool.h
        include/Threads/ThreadJobBase.h
        include/Threads/ThreadJobReadFileScene.h
        include/Threads/ThreadJobReadSceneScript.h
        include/Threads/ThreadJobReadSceneShaders.h
        include/Threads/ThreadJobLoadMesh3D.h
        include/Threads/ThreadJobLoadObject.h
        include/Threads/ThreadJobLoadImage.h
        include/Threads/ThreadJobLoadMesh3DAnimation.h
        include/Threads/ThreadJobLoadImage3D.h
        include/Threads/ThreadJobLoadLightPoint.h
        include/Threads/ThreadJobLoadLightSpot.h
        include/Threads/ThreadJobLoadParticleEmitter.h
        include/Threads/ThreadJobLoadSwarm.h
        include/Threads/ThreadJobLoadSound3D.h
        include/Threads/ThreadJobResolveSwarms.h
        include/Threads/ThreadJobLoadImage2D.h
        include/Threads/ThreadJobLoadImage3DAnimation360.h
        include/Threads/ThreadJobLoadImage2DAnimation.h
        include/Threads/ThreadJobLoadImage3DAnimation.h
        include/Threads/ThreadJobRegisterImage3DAnimation.h
        include/LUA/ObjectFactory.h
        include/Threads/ThreadJobClearWorld.h
        src/Render/PostProcessingManager.cpp include/Render/PostProcessingManager.h
        imgui/ImGuiColorTextEdit/TextEditor.h
        imgui/ImGuiColorTextEdit/TextEditor.cpp
        include/GUI/Editable/EditableOpenFile.h
        include/GUI/Editable/EditableOpenScriptFile.h
        include/GUI/Editable/EditableOpenShaderFile.h
        src/GUI/Editable/EditableOpenScriptFile.cpp
        src/GUI/Editable/EditableOpenShaderFile.cpp
        include/GUI/AddOns/GUIAddonDocumentation.h
        src/LUA/ObjectFactory.cpp
        src/LUA/BrakezaLuaBridge.cpp src/LUA/BrakezaLuaBridge_Basics.cpp src/LUA/BrakezaLuaBridge_Components.cpp
        src/LUA/BrakezaLuaBridge_Brakeza.cpp src/LUA/BrakezaLuaBridge_Meshes.cpp src/LUA/BrakezaLuaBridge_Lights.cpp
        src/LUA/BrakezaLuaBridge_Shaders.cpp src/LUA/BrakezaLuaBridge_Tables.cpp
        src/LUA/PluginManager.cpp include/LUA/PluginManager.h include/LUA/BrakezaPlugin.h
        include/Threads/ThreadJobMakeRigidBody.h
        src/Loaders/SceneChecker.cpp include/Loaders/SceneChecker.h
        include/OpenGL/ShaderPreProcessor.h
        include/GUI/imgui-node-editor-master/imgui_node_editor.cpp
        include/GUI/imgui-node-editor-master/imgui_canvas.cpp
        include/GUI/imgui-node-editor-master/crude_json.cpp
        include/GUI/imgui-node-editor-master/imgui_node_editor_api.cpp
        include/GUI/NodeEditorManager.h
        src/GUI/ShaderNodeEditorManager.cpp
        src/GUI/NodeEditorManager.cpp
        include/GUI/ShaderNodeEditorManager.h
        src/GUI/NodeTypes/ColorNode.h
        src/GUI/NodeTypes/ImageNode.h
        src/GUI/NodeTypes/TimeNode.h
        src/GUI/NodeTypes/UVCoordsNode.h
        src/GUI/NodeTypes/MixNode.h
        src/GUI/NodeTypes/MultiplyNode.h
        src/GUI/NodeTypes/AddNode.h
        src/GUI/NodeTypes/SubtractNode.h
        src/GUI/NodeTypes/SinNode.h
        src/GUI/NodeTypes/CosNode.h
        src/GUI/NodeTypes/GradientNode.h
        src/GUI/NodeTypes/SmoothstepNode.h
        src/GUI/NodeTypes/UVOffsetNode.h
        src/GUI/NodeTypes/UVScaleNode.h
        src/GUI/NodeTypes/UVRotateNode.h
        src/GUI/NodeTypes/OutputNode.h
        src/GUI/NodeTypes/NodeType.h
        src/OpenGL/Base/ShaderBaseCustom.cpp include/OpenGL/Base/ShaderBaseCustom.h
        include/OpenGL/Code/ShaderCustomOGLCodeTypes.h
        src/OpenGL/Code/ShaderCustomOGLCodeTypes.cpp
        include/GUI/Editable/EditableOpenBaseResource.h
        src/GUI/Editable/EditableOpenFileGUI.cpp include/GUI/Editable/EditableOpenFileGUI.h
        src/GUI/Editable/EditableOpenFile.cpp
        src/OpenGL/Nodes/ShaderBaseNodes.cpp include/OpenGL/Nodes/ShaderBaseNodes.h
        src/OpenGL/Nodes/ShaderNodesMesh3D.cpp include/OpenGL/Nodes/ShaderNodesMesh3D.h
        src/OpenGL/Nodes/ShaderNodesPostProcessing.cpp include/OpenGL/Nodes/ShaderNodesPostProcessing.h
        src/GUI/Editable/EditableOpenNode.cpp include/GUI/Editable/EditableOpenNode.h
        src/GUI/NodeTypes/InternalTextureNode.h
        src/GUI/NodeTypes/MeshTextureNode.h
        include/GUI/Widgets/ImGuiLayoutHelpers.h
        src/Loaders/ProjectChecker.cpp include/Loaders/ProjectChecker.h
        include/HttpClient/ResourceHubClient.h
        src/HttpClient/ResourceHubClient.cpp
        include/GUI/AddOns/GUIAddonResourceHub.h
        src/GUI/AddOns/GUIAddonResourceHub.cpp
        src/GUI/Windows/ThreadGUI.cpp include/GUI/Windows/ThreadGUI.h
        src/GUI/Windows/UIManagerGUI.cpp include/GUI/Windows/UIManagerGUI.h
        src/GUI/Windows/StatusBarGUI.cpp include/GUI/Windows/StatusBarGUI.h
        include/Loaders/Scene.h
        include/Loaders/Project.h
        include/GUI/AddOns/CustomTreeNode.h
        src/GUI/AddOns/CustomTreeNode.cpp
        include/Threads/ThreadJobCleanWorld.h
        include/GUI/Inspectors/ColliderGUI.h
        src/GUI/Inspectors/ColliderGUI.cpp
)

# Suppress warnings in third-party sources
set_source_files_properties(
    imgui/ImGuiColorTextEdit/TextEditor.cpp
    include/GUI/imgui-node-editor-master/imgui_node_editor.cpp
    include/GUI/imgui-node-editor-master/imgui_node_editor_api.cpp
    include/GUI/imgui-node-editor-master/imgui_canvas.cpp
    include/GUI/imgui-node-editor-master/crude_json.cpp
    src/Audio/miniaudio.cpp
    PROPERTIES COMPILE_OPTIONS "-w"
)

if (WIN32)
    set_source_files_properties(
        src/Components/ComponentScripting.cpp
        PROPERTIES COMPILE_OPTIONS "-Wa,-mbig-obj"
    )
endif ()

target_include_directories(Brakeza3D PRIVATE
        ${SDL2_INCLUDE_DIRS}
        ${BULLET_INCLUDE_DIRS}
        ${ASSIMP_INCLUDE_DIRS}
        ${DEARIMGUI_INCLUDE_DIRS}
        ${OPENGL_INCLUDE_DIR}
        ${GLEW_INCLUDE_DIRS}
        ${LUA_INCLUDE_DIR}
        ${IMGUI_NODE_EDITOR_INCLUDE_DIRS}
        ${CMAKE_SOURCE_DIR}/third_party/miniaudio
)

if(LUAJIT_INCLUDE_DIR)
    target_include_directories(Brakeza3D BEFORE PRIVATE ${LUAJIT_INCLUDE_DIR} ${LUAJIT_INCLUDE_DIR}/lua5.2)
    # sol.hpp incluye <lua5.2/lua.h>: las cabeceras de LuaJIT viven en include/lua5.2 para que ese include las encuentre
    target_compile_definitions(Brakeza3D PRIVATE SOL_LUAJIT=1)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(Brakeza3D PRIVATE -O0 -Wall -g)
elseif(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(Brakeza3D PRIVATE -O3 -w -g)
endif()

target_compile_definitions(Brakeza3D PRIVATE ENABLE_LOGGING_BUILD)

# Plugins C++ (plugins/): el exe exporta sus simbolos (Lua, sol2, tipos del motor) y genera libBrakeza3D.dll.a, contra la que enlazan
# las DLL de plugins/bin/ (plugins/build_plugin.ps1). Con ~28k simbolos queda lejos del limite de 65535 exports de PE.
option(BRAKEZA_PLUGINS "Export engine symbols so C++ plugins (DLLs) can link against the executable" ON)
if(BRAKEZA_PLUGINS)
    set_target_properties(Brakeza3D PROPERTIES ENABLE_EXPORTS ON)
    if(WIN32)
        # ENABLE_EXPORTS solo pide --out-implib en ejecutables MinGW: sin esto la libreria de importacion lleva unicamente los
        # simbolos con dllexport (~700) y las DLL no encuentran lua_*; con ello exporta todo el ejecutable (Lua, sol2, motor)
        target_link_options(Brakeza3D PRIVATE -Wl,--export-all-symbols)
    endif()
endif()

target_link_libraries(Brakeza3D
        pthread
        ${SDL2_LIBRARY}
        ${SDL2_IMAGE_LIBRARY}
        ${SDL2_TTF_LIBRARY}
        ${BULLET_SOFTBODY_LIBRARY}
        ${BULLET_DYNAMICS_LIBRARY}
        ${BULLET_COLLISION_LIBRARY}
        ${BULLET_LINEARMATH_LIBRARY}
        ${ASSIMP_LIBRARY}
        ${LUA_LIBRARY}
        ${OPENGL_LIBRARY}
        ${GLEW_LIBRARY}
        ${CURL_LIBRARY}
        ${AVCODEC_LIBRARY}
        ${AVFORMAT_LIBRARY}
        ${AVUTIL_LIBRARY}
        ${SWSCALE_LIBRARY}
        ${SWRESAMPLE_LIBRARY}
)

# Profiler externo Tracy (third_party/tracy). Cliente en modo "on demand": no mide ni abre red
# hasta que la aplicación Tracy se conecta. Con la opción OFF las macros de ProfilerZones.h quedan vacías.
if(BRAKEZA_TRACY)
    target_sources(Brakeza3D PRIVATE third_party/tracy/TracyClient.cpp)
    target_include_directories(Brakeza3D PRIVATE ${CMAKE_SOURCE_DIR}/third_party/tracy)
    target_compile_definitions(Brakeza3D PRIVATE BZ_TRACY TRACY_ENABLE TRACY_ON_DEMAND)
    if(WIN32)
        target_compile_definitions(Brakeza3D PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
        target_link_libraries(Brakeza3D ws2_32 wsock32 secur32)
    endif()
    message(STATUS "Tracy profiler: ON")
endif()

if(WIN32)
    target_link_libraries(Brakeza3D dbghelp)
    # Icono embebido en el .exe (explorador + icono de clase de ventana desde el primer frame)
    target_sources(Brakeza3D PRIVATE resources/windows/brakeza3d.rc)
endif()
