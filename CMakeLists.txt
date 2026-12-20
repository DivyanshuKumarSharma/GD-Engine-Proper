cmake_minimum_required(VERSION 3.16)

# Some vendored dependencies still declare pre-3.5 CMake compatibility.
# CMake 4 removed that compatibility unless a policy floor is provided.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

project (GameDevelopmentProject)

option(GD_SYSTEMS_ONLY "Build concurrency, algorithms and UDP tools without graphics dependencies" OFF)
include(cmake/Systems.cmake)
if(GD_SYSTEMS_ONLY)
  return()
endif()

# ---------------------------------------------------------------------------
# Shared runtime: the course/drill/target/weapon/player simulation. Both the
# standalone player (GameDevelopmentProject) and the editor (CourseMaker)
# compile this so a course plays back through exactly the same code that the
# editor authors.
# ---------------------------------------------------------------------------
set(COURSE_RUNTIME_SOURCES
  source/Player.h
  source/Player.cpp
  source/PlayerConfig.h
  source/PlayerConfig.cpp
  source/Bullet.h
  source/Bullet.cpp
  source/JumpPlatform.h
  source/JumpPlatform.cpp
  source/TestObject.h
  source/TestObject.cpp

  source/util/Signal.h
  source/util/Log.h
  source/util/Format.h
  source/util/Stopwatch.h
  source/util/Stopwatch.cpp

  source/stats/PlayerStats.h
  source/stats/ScoreCalculator.h
  source/stats/ScoreCalculator.cpp
  source/stats/HighScoreStore.h
  source/stats/HighScoreStore.cpp

  source/course/GameState.h
  source/course/GameEvent.h
  source/course/GameEvent.cpp
  source/course/DrillResult.h
  source/course/CourseDirector.h
  source/course/CourseDirector.cpp
  source/course/MusicPlayer.h
  source/course/MusicPlayer.cpp

  source/objectives/Objective.h
  source/objectives/Objective.cpp
  source/objectives/ShootObjective.h
  source/objectives/ShootObjective.cpp
  source/objectives/KnockObjective.h
  source/objectives/KnockObjective.cpp
  source/objectives/ReachZoneObjective.h
  source/objectives/ReachZoneObjective.cpp
  source/objectives/FinishDrillObjective.h
  source/objectives/FinishDrillObjective.cpp
  source/objectives/ObjectiveFactory.h
  source/objectives/ObjectiveFactory.cpp

  source/drills/DrillDefinition.h
  source/drills/DrillCatalog.h
  source/drills/DrillCatalog.cpp
  source/drills/DrillRunner.h
  source/drills/DrillRunner.cpp

  source/targets/TargetComponent.h
  source/targets/TargetComponent.cpp
  source/targets/MovingTargetComponent.h
  source/targets/MovingTargetComponent.cpp
  source/targets/PathMotion.h
  source/targets/PathMotion.cpp
  source/targets/KnockTargetComponent.h
  source/targets/KnockTargetComponent.cpp
  source/targets/ReachZoneComponent.h
  source/targets/ReachZoneComponent.cpp

  source/weapon/ShootingController.h
  source/weapon/ShootingController.cpp
  source/weapon/WeaponInventory.h
  source/weapon/WeaponInventory.cpp
  source/weapon/Tracer.h
  source/weapon/Tracer.cpp

  source/hud/CrosshairComponent.h
  source/hud/CrosshairComponent.cpp
  source/hud/HudPanelComponent.h
  source/hud/HudPanelComponent.cpp
  source/hud/HudView.h
  source/hud/HudView.cpp

  # --- Project / course document model (authored data, shared with the editor) ---
  source/project/SchemaVersion.h
  source/project/CourseProject.h
  source/project/CourseProject.cpp
  source/project/ProjectPaths.h
  source/project/ProjectPaths.cpp
  source/project/WeaponCatalog.h
  source/project/WeaponCatalog.cpp
  source/project/PlaySetup.h
  source/project/PlaySetup.cpp

  # --- Verified runs: deterministic recording, re-simulation, aim analysis ---
  source/replay/RunFile.h
  source/replay/RunFile.cpp
  source/replay/RunRuntime.h
  source/replay/RunRuntime.cpp
  source/analysis/AimMath.h
  source/analysis/Plausibility.h
  source/analysis/AimTracker.h
  source/analysis/AimTracker.cpp
  source/analysis/DrillAnalyzer.h
  source/analysis/DrillAnalyzer.cpp
)

# --- Editor-only sources (Dear ImGui tool shell) ---
set(EDITOR_SOURCES
  source/editor/EditorMain.cpp
  source/editor/EditorApp.h
  source/editor/EditorApp.cpp
  source/editor/EditorCamera.h
  source/editor/EditorCamera.cpp
  source/editor/EditorLog.h
  source/editor/EditorLog.cpp
  source/editor/CommandStack.h
  source/editor/CommandStack.cpp
  source/editor/EditorCommands.h
  source/editor/EditorCommands.cpp
  source/editor/PlayController.h
  source/editor/PlayController.cpp
  source/editor/AssetLibrary.h
  source/editor/AssetLibrary.cpp
  source/editor/PrimitiveFactory.h
  source/editor/PrimitiveFactory.cpp
  source/editor/PlacementTool.h
  source/editor/PlacementTool.cpp
)

include_directories(engine/thirdparty/glew/include)
include_directories(engine/thirdparty/glm-1.0.1)
include_directories(source)

add_compile_definitions(GLEW_NO_GLU)
add_subdirectory(engine "${CMAKE_CURRENT_BINARY_DIR}/engine_build")
include_directories(engine/source)
include_directories(engine/thirdparty/stb_image)
include_directories(engine/thirdparty/json)

# ---------------------------------------------------------------------------
# Standalone player: opens a course project (or the bundled example) and plays.
# ---------------------------------------------------------------------------
add_executable(${PROJECT_NAME}
  source/main.cpp
  source/game.h
  source/game.cpp
  source/selftest/SelfTest.h
  source/selftest/SelfTest.cpp
  ${COURSE_RUNTIME_SOURCES}
)
target_link_libraries(${PROJECT_NAME} Engine)

# ---------------------------------------------------------------------------
# CourseMaker: the visual editor / authoring tool.
# ---------------------------------------------------------------------------
add_executable(CourseMaker ${EDITOR_SOURCES} ${COURSE_RUNTIME_SOURCES})
target_include_directories(CourseMaker PRIVATE source engine/source engine/thirdparty/imgui engine/thirdparty/imgui/backends)
target_link_libraries(CourseMaker Engine imgui)
target_compile_definitions(CourseMaker PRIVATE COURSEMAKER_EDITOR=1)
if(WIN32)
  target_link_libraries(CourseMaker shell32 ole32)
endif()

# Configure-time copy avoids nested cmd.exe post-build quoting failures when
# the checkout path contains '&' (as this development workspace does).
file(COPY "${CMAKE_SOURCE_DIR}/assets" DESTINATION "${CMAKE_BINARY_DIR}")

# --- Pure-logic tests for the course framework (no window / OpenGL) ---
set(COURSE_TEST_SOURCES
  tests/course_tests.cpp
  source/util/Stopwatch.cpp
  source/stats/ScoreCalculator.cpp
  source/stats/HighScoreStore.cpp
  source/course/GameEvent.cpp
  source/objectives/Objective.cpp
  source/objectives/ShootObjective.cpp
  source/objectives/KnockObjective.cpp
  source/objectives/ReachZoneObjective.cpp
  source/objectives/FinishDrillObjective.cpp
  source/objectives/ObjectiveFactory.cpp
  source/drills/DrillCatalog.cpp
)
add_executable(course_tests ${COURSE_TEST_SOURCES})
target_include_directories(course_tests PRIVATE source engine/source engine/thirdparty/json engine/thirdparty/glm-1.0.1)
target_link_libraries(course_tests Engine)

# --- Editor / project-model tests (no window / OpenGL) ---
add_executable(editor_tests
  tests/editor_tests.cpp
  source/project/CourseProject.cpp
  source/project/ProjectPaths.cpp
  source/project/WeaponCatalog.cpp
  source/editor/CommandStack.cpp
)
target_include_directories(editor_tests PRIVATE source engine/source engine/thirdparty/json engine/thirdparty/glm-1.0.1)
target_link_libraries(editor_tests Engine)

# --- Runtime gameplay logic tests: weapon timing, paths, bindings (no window) ---
add_executable(gameplay_tests
  tests/gameplay_tests.cpp
  source/targets/PathMotion.cpp
  source/weapon/WeaponInventory.cpp
  source/project/CourseProject.cpp
  source/project/ProjectPaths.cpp
)
target_include_directories(gameplay_tests PRIVATE source engine/source engine/thirdparty/json engine/thirdparty/glm-1.0.1)
target_link_libraries(gameplay_tests Engine)

# --- Run files, input frames, simulation clock (no window) ---
add_executable(replay_tests
  tests/replay_tests.cpp
  source/replay/RunFile.cpp
  source/util/Stopwatch.cpp
)
target_include_directories(replay_tests PRIVATE source engine/source engine/thirdparty/json engine/thirdparty/glm-1.0.1)
target_link_libraries(replay_tests Engine)

# --- Drill difficulty analyzer / aim model (no window) ---
add_executable(analysis_tests
  tests/analysis_tests.cpp
  source/analysis/DrillAnalyzer.cpp
  source/course/GameEvent.cpp
  source/targets/PathMotion.cpp
  source/project/CourseProject.cpp
  source/project/ProjectPaths.cpp
)
target_include_directories(analysis_tests PRIVATE source engine/source engine/thirdparty/json engine/thirdparty/glm-1.0.1)
target_link_libraries(analysis_tests Engine)
target_compile_definitions(analysis_tests PRIVATE GD_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

enable_testing()
add_test(NAME course_tests COMMAND course_tests)
add_test(NAME editor_tests COMMAND editor_tests)
add_test(NAME gameplay_tests COMMAND gameplay_tests)
add_test(NAME replay_tests COMMAND replay_tests)
add_test(NAME analysis_tests COMMAND analysis_tests)

# Verified runs, end to end with the real game (needs a GL context; the
# windows stay hidden). An input-only bot plays the bundled course and its run
# is recorded; a fresh process re-simulates it and must reproduce every claim
# and checkpoint; then the same file is tampered with in two ways and both
# must be rejected - the input edit at the tick where it diverges.
set(GD_TEST_RUN "${CMAKE_BINARY_DIR}/ctest_bot_run.gdrun")
add_test(NAME run_bot_record COMMAND ${PROJECT_NAME} --bot-record "${GD_TEST_RUN}" --bot-seconds 70)
set_tests_properties(run_bot_record PROPERTIES
  PASS_REGULAR_EXPRESSION "Run recorded"
  FIXTURES_SETUP recorded_run
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME run_verify COMMAND ${PROJECT_NAME} --verify "${GD_TEST_RUN}")
set_tests_properties(run_verify PROPERTIES
  PASS_REGULAR_EXPRESSION "RUN VERIFIED"
  FAIL_REGULAR_EXPRESSION "RUN REJECTED"
  FIXTURES_REQUIRED recorded_run
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The bot's inputs are valid but not human: the verifier must say so.
add_test(NAME run_flag_automated_inputs COMMAND ${PROJECT_NAME} --verify "${GD_TEST_RUN}")
set_tests_properties(run_flag_automated_inputs PROPERTIES
  PASS_REGULAR_EXPRESSION "REVIEW: [0-9]+ plausibility flag"
  FAIL_REGULAR_EXPRESSION "RUN REJECTED"
  FIXTURES_REQUIRED recorded_run
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME run_reject_tampered_claims COMMAND ${PROJECT_NAME} --verify "${GD_TEST_RUN}" --tamper claims)
set_tests_properties(run_reject_tampered_claims PROPERTIES
  PASS_REGULAR_EXPRESSION "score: claimed [0-9]+, simulated [0-9]+"
  FAIL_REGULAR_EXPRESSION "RUN VERIFIED"
  FIXTURES_REQUIRED recorded_run
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
add_test(NAME run_reject_tampered_input COMMAND ${PROJECT_NAME} --verify "${GD_TEST_RUN}" --tamper input)
set_tests_properties(run_reject_tampered_input PROPERTIES
  PASS_REGULAR_EXPRESSION "diverged from the recording at checkpoint tick"
  FAIL_REGULAR_EXPRESSION "RUN VERIFIED"
  FIXTURES_REQUIRED recorded_run
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# End-to-end editor workflow: opens the example project, adds targets, undo/redo,
# save, play, stop, verifies the authored scene is restored. Needs a GL context.
add_test(NAME editor_workflow COMMAND CourseMaker --demo)
set_tests_properties(editor_workflow PROPERTIES
  PASS_REGULAR_EXPRESSION "DEMO WORKFLOW PASSED"
  FAIL_REGULAR_EXPRESSION "DEMO WORKFLOW FAILED"
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
