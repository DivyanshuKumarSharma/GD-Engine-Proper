cmake_minimum_required(VERSION 3.10)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

project(Engine)

set(ASSETS_DIR "${CMAKE_SOURCE_DIR}/assets")

configure_file(
	${PROJECT_SOURCE_DIR}/config.h.in
	${PROJECT_BINARY_DIR}/config.h
)

set(PROJECT_SOURCE_FILES
	source/Engine.h
	source/Engine.cpp
	source/Application.h
	source/Application.cpp
	source/Input/InputManager.h
	source/Input/InputManager.cpp
	source/Graphics/ShaderProgram.h
	source/Graphics/ShaderProgram.cpp
	source/Graphics/GraphicsAPI.h
	source/Graphics/GraphicsAPI.cpp
	source/graphics/Texture.h
	source/graphics/Texture.cpp
	source/graphics/Framebuffer.h
	source/graphics/Framebuffer.cpp
	source/render/Material.h
	source/render/Material.cpp
	source/render/Mesh.h
	source/render/Mesh.cpp
	source/render/RenderQueue.h
	source/render/RenderQueue.cpp
	source/scene/GameObject.h
	source/scene/GameObject.cpp
	source/scene/Scene.h
	source/scene/Scene.cpp
	source/scene/Component.h
	source/scene/Component.cpp
	source/scene/components/MeshComponent.h
	source/scene/components/MeshComponent.cpp
	source/scene/components/CameraComponent.h
	source/scene/components/CameraComponent.cpp
	source/scene/components/PlayerControllerComponent.h
	source/scene/components/PlayerControllerComponent.cpp
	source/scene/components/LightComponent.h
	source/scene/components/LightComponent.cpp
	source/scene/components/AnimationComponent.h
	source/scene/components/AnimationComponent.cpp
	source/scene/components/PhysicsComponent.h
	source/scene/components/PhysicsComponent.cpp
	source/scene/components/AudioComponent.h
	source/scene/components/AudioComponent.cpp
	source/scene/components/AudioListenerComponent.h
	source/scene/components/AudioListenerComponent.cpp
	source/scene/components/SpriteComponent.h
	source/scene/components/SpriteComponent.cpp
	source/scene/components/ui/UIElementComponent.h
	source/scene/components/ui/UIElementComponent.cpp
	source/scene/components/ui/CanvasComponent.h
	source/scene/components/ui/CanvasComponent.cpp
	source/scene/components/ui/TextComponent.h
	source/scene/components/ui/TextComponent.cpp
	source/scene/components/ui/ButtonComponent.h
	source/scene/components/ui/ButtonComponent.cpp
	source/scene/components/ui/UIInputSystem.h
	source/scene/components/ui/UIInputSystem.cpp
	source/scene/components/ui/RectTransformComponent.h
	source/scene/components/ui/RectTransformComponent.cpp
	source/io/FileSystem.h
	source/io/FileSystem.cpp
	source/physics/PhysicsManager.h
	source/physics/PhysicsManager.cpp
	source/physics/Collider.h
	source/physics/Collider.cpp
	source/physics/RigidBody.h
	source/physics/RigidBody.cpp
	source/physics/KinematicCharacterController.h
	source/physics/KinematicCharacterController.cpp
	source/physics/CollisionObject.h
	source/physics/CollisionObject.cpp
	source/audio/AudioManager.h
	source/audio/AudioManager.cpp
	source/audio/Audio.h
	source/audio/Audio.cpp
	source/font/Font.h
	source/font/Font.cpp
	source/font/FontManager.h
	source/font/FontManager.cpp
	source/Common.h
)

# Group files according to files organization
foreach(FILE ${PROJECT_SOURCE_FILES}) 
    # Get the directory of the source file
    get_filename_component(PARENT_DIR "${FILE}" DIRECTORY)

    # Remove common directory prefix to make the group
    string(REPLACE "${CMAKE_CURRENT_SOURCE_DIR}" "" GROUP "${PARENT_DIR}")

    # Make sure we are using windows slashes
    string(REPLACE "/" "\\" GROUP "${GROUP}")

    source_group("${GROUP}" FILES "${FILE}")
endforeach()

include_directories(source)
add_library(${PROJECT_NAME} ${PROJECT_SOURCE_FILES})
target_link_libraries(${PROJECT_NAME} EngineSystems)

# Add GLFW library
add_subdirectory(thirdparty/glfw-3.4 "${CMAKE_CURRENT_BINARY_DIR}/glfw_build")
include_directories(thirdparty/glfw-3.4/include)

# Add Glew library
set(BUILD_UTILS OFF CACHE BOOL "utilities" FORCE)
add_subdirectory(thirdparty/glew/build/cmake "${CMAKE_CURRENT_BINARY_DIR}/glew_build")
include_directories(thirdparty/glew/include)
set_property(TARGET glew_s PROPERTY FOLDER GLEW)
set_property(TARGET glew PROPERTY FOLDER GLEW)
# Only glew_s is linked. Do not build the vendor's unused DLL target: its
# /NODEFAULTLIB flags fail with newer MSVC optimizations that emit memset.
set_target_properties(glew PROPERTIES EXCLUDE_FROM_ALL TRUE EXCLUDE_FROM_DEFAULT_BUILD TRUE)

# Add GLM library
add_subdirectory(thirdparty/glm-1.0.1/glm)
include_directories(thirdparty/glm-1.0.1)

include_directories(thirdparty/stb_image)

include_directories(thirdparty/json)

include_directories(thirdparty/cgltf)

target_include_directories(${PROJECT_NAME} PRIVATE ${PROJECT_BINARY_DIR})

# Add freetype
add_subdirectory(thirdparty/freetype-2.14.1 "${CMAKE_CURRENT_BINARY_DIR}/freetype_build")
include_directories(thirdparty/freetype-2.14.1/include)
target_link_libraries(${PROJECT_NAME} freetype)

# --- Dear ImGui (docking) + ImGuizmo: editor-only UI, never linked by the runtime ---
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/imgui")
add_library(imgui STATIC
	${IMGUI_DIR}/imgui.cpp
	${IMGUI_DIR}/imgui_draw.cpp
	${IMGUI_DIR}/imgui_tables.cpp
	${IMGUI_DIR}/imgui_widgets.cpp
	${IMGUI_DIR}/imgui_demo.cpp
	${IMGUI_DIR}/ImGuizmo.cpp
	${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
	${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
	${IMGUI_DIR}
	${IMGUI_DIR}/backends
	${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/glfw-3.4/include
)
target_link_libraries(imgui PUBLIC glfw)
if(WIN32)
	target_link_libraries(imgui PUBLIC opengl32)
elseif(APPLE)
	find_library(OPENGL_FRAMEWORK OpenGL)
	target_link_libraries(imgui PUBLIC ${OPENGL_FRAMEWORK})
else()
	target_link_libraries(imgui PUBLIC GL ${CMAKE_DL_LIBS})
endif()
set_property(TARGET imgui PROPERTY FOLDER ThirdParty)

add_library(miniaudio INTERFACE)
target_include_directories(miniaudio INTERFACE thirdparty/miniaudio)

if(UNIX AND NOT APPLE)
  target_link_libraries(miniaudio INTERFACE dl pthread m)
endif()

if(WIN32)
  target_link_libraries(miniaudio INTERFACE winmm user32 ole32)
endif()

if(APPLE)
  find_library(COREAUDIO_FRAMEWORK CoreAudio)
  find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox)
  find_library(AUDIOUNIT_FRAMEWORK AudioUnit)
  find_library(COREFOUNDATION_FRAMEWORK CoreFoundation)
  target_link_libraries(miniaudio INTERFACE
    ${COREAUDIO_FRAMEWORK}
    ${AUDIOUNIT_FRAMEWORK}
    ${AUDIOTOOLBOX_FRAMEWORK}
    ${COREFOUNDATION_FRAMEWORK}
  )
endif()

# Include Bullet as a subdirectory
option(BUILD_UNIT_TESTS OFF)
option(BUILD_BULLET2_DEMOS OFF)
option(BUILD_EXTRAS OFF)
option(BUILD_SHARED_LIBS OFF)
# Verified runs need bit-exact physics. Bullet defaults to /fp:fast on MSVC,
# which lets the optimiser reassociate float maths differently per build
# configuration (a Debug-recorded run diverged in Release by tick 19).
set(USE_MSVC_FAST_FLOATINGPOINT OFF CACHE BOOL "Use MSVC /fp:fast option" FORCE)
add_subdirectory(thirdparty/bullet3-3.25)
target_include_directories(${PROJECT_NAME} PRIVATE thirdparty/bullet3-3.25/src)

# Link all thirdparty libraries
target_link_libraries(${PROJECT_NAME} 
    glfw 
    glew_s
    glm
    BulletDynamics
    BulletCollision
    LinearMath
	miniaudio
)
