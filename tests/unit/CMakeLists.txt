# Unit tests for server modules

# ==============================================================================
# Phase 2: World Collision System (4 test files)
# ==============================================================================

add_jk2mv_test(test_sv_world_sectors
  test_sv_world_sectors.cpp
)

add_jk2mv_test(test_sv_world_linking
  test_sv_world_linking.cpp
)

add_jk2mv_test(test_sv_world_area
  test_sv_world_area.cpp
)

add_jk2mv_test(test_sv_world_trace
  test_sv_world_trace.cpp
)

# the real world module and collision model, on maps built in memory
add_jk2mv_test(test_sv_world_clip
  test_sv_world_clip.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_world.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/cm_load.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/cm_patch.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/cm_polylib.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/cm_test.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/cm_trace.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
)

# ==============================================================================
# Phase 3: Client Management (8 test files)
# ==============================================================================

add_jk2mv_test(test_sv_client_challenge
  test_sv_client_challenge.cpp
)

add_jk2mv_test(test_sv_client_commands
  test_sv_client_commands.cpp
)

add_jk2mv_test(test_sv_client_connect
  test_sv_client_connect.cpp
)

add_jk2mv_test(test_sv_client_disconnect
  test_sv_client_disconnect.cpp
)

add_jk2mv_test(test_sv_client_download
  test_sv_client_download.cpp
)

add_jk2mv_test(test_sv_client_gamestate
  test_sv_client_gamestate.cpp
)

add_jk2mv_test(test_sv_client_usercmd
  test_sv_client_usercmd.cpp
)

add_jk2mv_test(test_sv_client_userinfo
  test_sv_client_userinfo.cpp
)

# usercmd accounting and sv_maxUsercmdRate (links the real engine source)
add_jk2mv_test(test_sv_usercmd_rate
  test_sv_usercmd_rate.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_usercmd_rate.cpp
)

# fragments of large messages at the client's rate (the real pacing and
# netchan sources)
add_jk2mv_test(test_sv_fragments
  test_sv_fragments.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_fragments.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/net_chan.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/msg.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
)

# ==============================================================================
# Phase 4: Snapshot System (5 test files)
# ==============================================================================

add_jk2mv_test(test_sv_snapshot_builder
  test_sv_snapshot_builder.cpp
)

add_jk2mv_test(test_sv_snapshot_delta
  test_sv_snapshot_delta.cpp
)

add_jk2mv_test(test_sv_snapshot_entities
  test_sv_snapshot_entities.cpp
)

add_jk2mv_test(test_sv_snapshot_sender
  test_sv_snapshot_sender.cpp
)

add_jk2mv_test(test_sv_snapshot_writer
  test_sv_snapshot_writer.cpp
)

# ==============================================================================
# Phase 5: Game VM Interface (5 test files)
# ==============================================================================

add_jk2mv_test(test_sv_game_api
  test_sv_game_api.cpp
)

add_jk2mv_test(test_sv_game_commands
  test_sv_game_commands.cpp
)

add_jk2mv_test(test_sv_game_entities
  test_sv_game_entities.cpp
)

add_jk2mv_test(test_sv_game_init
  test_sv_game_init.cpp
)

add_jk2mv_test(test_sv_game_shutdown
  test_sv_game_shutdown.cpp
)

# ==============================================================================
# Total: 22 test executables
# ==============================================================================

# ==============================================================================
# Renderer: alpha of the alpha to coverage images (links the real engine source)
# ==============================================================================

add_jk2mv_test(test_r_coverage
  test_r_coverage.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_coverage.cpp
)

# Renderer: what the post-process gamma pass shows (color grade under r_fbo)
add_jk2mv_test(test_r_gammapass
  test_r_gammapass.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_gammapass.cpp
)

# ==============================================================================
# Client: demo tools (links the real engine source)
# ==============================================================================

add_jk2mv_test(test_cl_campath
  test_cl_campath.cpp
  ${CMAKE_SOURCE_DIR}/src/client/cl_campath.cpp
)

add_jk2mv_test(test_cl_fov
  test_cl_fov.cpp
  ${CMAKE_SOURCE_DIR}/src/client/cl_fov.cpp
)

add_jk2mv_test(test_cl_videoclock
  test_cl_videoclock.cpp
)

add_jk2mv_test(test_cl_wav
  test_cl_wav.cpp
)

# Client: visual presets and cl_preset (the real source, fake cvars)
add_jk2mv_test(test_cl_presets
  test_cl_presets.cpp
  ${CMAKE_SOURCE_DIR}/src/client/cl_presets.cpp
)

# ==============================================================================
# Renderer: dynamic light selection (links the real engine source)
# ==============================================================================

add_jk2mv_test(test_tr_dlightselect
  test_tr_dlightselect.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_dlightselect.cpp
)

# the reach of the lights of r_dlightMode 2
add_jk2mv_test(test_tr_lightreach
  test_tr_lightreach.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_lightreach.cpp
)

# their shadow maps (r_dlightShadows)
add_jk2mv_test(test_tr_shadowcube
  test_tr_shadowcube.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_shadowcube.cpp
)

# ==============================================================================
# Renderer: render size of r_renderScale (links the real engine source)
# ==============================================================================

add_jk2mv_test(test_r_renderscale
  test_r_renderscale.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_renderscale.cpp
)

# Renderer: weight of each view in the motion blur of r_motionBlur (links the
# real engine source)
add_jk2mv_test(test_r_motionblur
  test_r_motionblur.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_motionblur.cpp
)

# Renderer: order of the frames read back in the background (r_captureAsync)
add_jk2mv_test(test_r_capturering
  test_r_capturering.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_capturering.cpp
)

# Renderer: where a mirror or portal is on the screen (its view's glow)
add_jk2mv_test(test_r_portalrect
  test_r_portalrect.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_portalrect.cpp
)

# ==============================================================================
# Server: snapshot entity ring (uses the real engine header)
# ==============================================================================

add_jk2mv_test(test_sv_snapshot_ring
  test_sv_snapshot_ring.cpp
)

# Server: frame statistics (links the real engine source)
add_jk2mv_test(test_sv_stats
  test_sv_stats.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_stats.cpp
)

# Server: sv_benchBotSnapshots and the snapshot sending it hooks into (links
# the real engine sources)
add_jk2mv_test(test_sv_snapshot_bench
  test_sv_snapshot_bench.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_snapshot.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_fragments.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_stats.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/msg.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
)

# ==============================================================================
# Server: server-side demos (links the real engine sources)
# ==============================================================================

add_jk2mv_test(test_sv_demo
  test_sv_demo.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_demo.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/msg.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
)

add_jk2mv_test(test_sv_demo_writer
  test_sv_demo_writer.cpp
  ${CMAKE_SOURCE_DIR}/src/server/sv_demo_writer.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
)

# Process spawning for video_mp4 (links the real engine source)
add_jk2mv_test(test_sys_spawn
  test_sys_spawn.cpp
  ${CMAKE_SOURCE_DIR}/src/sys/sys_spawn.cpp
)

if(WIN32)
  # the program the Windows tests start, which reports what it got
  add_executable(test_sys_spawn_helper test_sys_spawn_helper.cpp)
  target_link_libraries(test_sys_spawn_helper PRIVATE shell32)
  add_dependencies(test_sys_spawn test_sys_spawn_helper)

  # the same tests without the handle list, as on Windows XP
  add_jk2mv_test(test_sys_spawn_winxp
    test_sys_spawn.cpp
    ${CMAKE_SOURCE_DIR}/src/sys/sys_spawn.cpp
  )
  target_compile_definitions(test_sys_spawn_winxp PRIVATE SYS_SPAWN_NO_HANDLE_LIST)
  add_dependencies(test_sys_spawn_winxp test_sys_spawn_helper)
endif()

# ==============================================================================
# qcommon: netchan Huffman tables (links the real engine sources)
# ==============================================================================

add_jk2mv_test(test_qcommon_huffman
  test_qcommon_huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/msg.cpp
)

# The benchmarks of the same source: run bench_huffman by hand to time a
# change; ctest only runs them briefly so that they keep building and working
# (they never fail on a time)
add_executable(bench_huffman
  test_qcommon_huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/huffman.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/msg.cpp
)
target_link_libraries(bench_huffman PRIVATE GTest::gtest test_utils)
target_compile_definitions(bench_huffman PRIVATE ${GlobalDefines} ${DebugDefines} HUFFMAN_BENCHMARKS)
add_test(NAME bench_huffman_quick COMMAND bench_huffman --quick)

# the limits of the protocol in use (qcommon/mv_limits.h, docs/PROTOCOL-1.05.md step 1)
add_jk2mv_test(test_mv_limits
  test_mv_limits.cpp
)

# the bound of sv_maxclients before the version is chosen (the real engine header)
add_jk2mv_test(test_sv_init_clients
  test_sv_init_clients.cpp
)

# the entity arrays of a game module (the real engine header)
add_jk2mv_test(test_sv_game_data
  test_sv_game_data.cpp
)

# the numbers a game module passes to the bots (links the real engine sources:
# the server's side and the whole bot library)
file(GLOB BotlibSources CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/botlib/*.cpp)
add_jk2mv_test(test_sv_bot
  test_sv_bot.cpp
  ${BotlibSources}
  ${CMAKE_SOURCE_DIR}/src/server/sv_bot.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
)

# ==============================================================================
# Ghoul2 reference tests and micro-benchmarks (FE-16): the engine's skeleton,
# bolt, collision and skinning code on synthetic GLA/GLM models, compiled with
# the engine's definitions and language level, compared bit for bit
# ==============================================================================

add_library(ghoul2_harness STATIC
  ghoul2_harness.cpp
  ghoul2_harness.h
  ghoul2_synth.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/tr_ghoul2.cpp
  ${CMAKE_SOURCE_DIR}/src/renderer/matcomp.c
  ${CMAKE_SOURCE_DIR}/src/ghoul2/G2_API.cpp
  ${CMAKE_SOURCE_DIR}/src/ghoul2/G2_bolts.cpp
  ${CMAKE_SOURCE_DIR}/src/ghoul2/G2_bones.cpp
  ${CMAKE_SOURCE_DIR}/src/ghoul2/G2_misc.cpp
  ${CMAKE_SOURCE_DIR}/src/ghoul2/G2_surfaces.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_math.cpp
  ${CMAKE_SOURCE_DIR}/src/qcommon/q_shared.cpp
)
mv_apply_common_target_definitions(ghoul2_harness)
set_target_properties(ghoul2_harness PROPERTIES CXX_STANDARD 11)
target_include_directories(ghoul2_harness
  PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
  PRIVATE ${MINIZIP_INCLUDE_DIRS} ${ZLIB_INCLUDE_DIRS}
)
target_link_libraries(ghoul2_harness PUBLIC ${MINIZIP_LIBRARIES} ${ZLIB_LIBRARIES})

add_executable(test_ghoul2 test_ghoul2.cpp)
mv_apply_common_target_definitions(test_ghoul2)
target_link_libraries(test_ghoul2 PRIVATE ghoul2_harness GTest::gtest)
gtest_discover_tests(test_ghoul2 DISCOVERY_MODE POST_BUILD DISCOVERY_TIMEOUT 60)

# FE-3: when the Ghoul2 caches are reused and when they are rebuilt
add_executable(test_ghoul2_cache test_ghoul2_cache.cpp)
mv_apply_common_target_definitions(test_ghoul2_cache)
target_link_libraries(test_ghoul2_cache PRIVATE ghoul2_harness GTest::gtest)
gtest_discover_tests(test_ghoul2_cache DISCOVERY_MODE POST_BUILD DISCOVERY_TIMEOUT 60)

# Marks on the world (R_MarkFragments): the quick rejects against the plain
# algorithm, bit for bit. The harness brings tr and the math library.
add_executable(test_tr_marks test_tr_marks.cpp ${CMAKE_SOURCE_DIR}/src/renderer/tr_marks.cpp)
mv_apply_common_target_definitions(test_tr_marks)
target_link_libraries(test_tr_marks PRIVATE ghoul2_harness GTest::gtest_main)
gtest_discover_tests(test_tr_marks DISCOVERY_MODE POST_BUILD DISCOVERY_TIMEOUT 60)

# The micro-benchmarks: run bench_ghoul2 by hand to time a change; ctest only
# runs it briefly so that it keeps building and working (it never fails on
# a time)
add_executable(bench_ghoul2 bench_ghoul2.cpp)
mv_apply_common_target_definitions(bench_ghoul2)
set_target_properties(bench_ghoul2 PROPERTIES CXX_STANDARD 11)
target_link_libraries(bench_ghoul2 PRIVATE ghoul2_harness)
add_test(NAME bench_ghoul2_quick COMMAND bench_ghoul2 --quick)
