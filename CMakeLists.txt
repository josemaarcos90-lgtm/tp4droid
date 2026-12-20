cmake_minimum_required(VERSION 3.20)
project(topgear_pc C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(TG_BUILD_FRONTEND "Build the SDL3 game executable" ON)
option(TG_FETCH_SDL "Download and statically link SDL3 if it is not installed" ON)
set(TG_TEST_ROM "" CACHE FILEPATH "Your Top Gear (USA) ROM, for ROM-dependent tests")

if(MSVC)
  add_compile_options(/W3 /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall)
endif()

# Reference emulator (LakeSnes, MIT). Runs the original ROM: today as the whole game,
# later as the fallback for untranslated routines and as the lockstep referee.
file(GLOB LAKESNES_SOURCES third_party/lakesnes/*.c)
add_library(lakesnes STATIC ${LAKESNES_SOURCES})
target_include_directories(lakesnes PUBLIC third_party/lakesnes)
if(NOT MSVC)
  target_compile_options(lakesnes PRIVATE -w)
endif()

add_library(tgcore STATIC
  src/coverage.c
  src/fiber.c
  src/game.c
  src/input_script.c
  src/lockstep.c
  src/md/z80.c
  src/md/m68k.c
  src/md/md.c
  src/md/md_vdp.c
  src/md/md_tg2.c
  src/md/md_lang.c
  src/md/md_lang_art.c
  src/md/md_race.c
  src/md/md_draw.c
  src/md/md_lockstep.c
  src/md/port/registry.c src/md/port/road.c src/md/port/horizon.c src/md/port/stripes.c src/md/port/scenery.c src/md/port/roadside.c src/md/port/hud.c src/md/port/sprites.c src/md/port/messages.c src/md/port/weather.c src/md/port/effects.c src/md/port/structures.c src/md/port/carcases.c src/md/port/frame.c src/md/port/upload.c src/md/port/interrupts.c src/md/port/control.c src/md/port/car.c src/md/port/opponents.c src/md/port/logic.c src/md/port/collisions.c src/md/port/notices.c src/md/port/race_loop.c
  src/port/port.c
  src/port2/registry.c
  src/port3/registry.c
  src/port3/dsp_objects.c
  src/port3/solo_view.c
  src/port3/engine.c
  src/port3/player_setup.c
  src/port3/track_position.c
  src/port3/road_ahead.c
  src/port3/road_edges.c
  src/port3/camera_follow.c
  src/port3/sprite_finish.c
  src/port3/tile_scroll.c
  src/port3/countdown.c
  src/port3/player_record.c
  src/port3/road_pieces.c
  src/port3/engine_sound.c
  src/port3/horizon_scroll.c
  src/port3/player_frame.c
  src/port3/car_stats.c
  src/port3/text.c
  src/port3/oam_pack.c
  src/port3/setup_headings.c
  src/port3/shop_row.c
  src/port3/starfield.c
  src/port3/title_sprites.c
  src/port3/title_text.c
  src/port3/copyright_text.c
  src/port3/ending_text.c
  src/port3/credits_text.c
  src/port3/vs_text.c
  src/port3/big_text.c
  src/port3/race_text.c
  src/port3/results_text.c
  src/port3/teletype.c
  src/port3/lang3.c
  src/port3/race_pace.c
  src/port3/irq_wait.c
  src/port3/ghost.c
  src/port3/objects.c
  src/port3/road.c
  src/port3/windows.c
  src/port3/scenery.c
  src/port3/positions.c
  src/port3/bars.c
  src/port3/splits.c
  src/port3/hdma_tables.c
  src/port3/race_order.c
  src/port3/scenery_loop.c
  src/port2/video.c
  src/port2/road.c
  src/port2/objects.c
  src/port2/solo_view.c
  src/port2/objpass.c
  src/port2/ghost.c
  src/port2/colours.c
  src/port2/drive.c
  src/port2/cars.c
  src/port2/stream.c
  src/port2/windows.c
  src/port2/nmi.c
  src/port2/race.c
  src/port2/setup.c
  src/port2/decomp.c
  src/port2/load.c
  src/port2/menu.c
  src/port2/lang2.c
  src/port2/menu_flow.c
  src/port2/sprites.c
  src/port/cars.c
  src/port/decompress.c
  src/port/drive.c
  src/port/render.c
  src/port/ghost.c
  src/port/best_times.c
  src/port/setup.c
  src/port/tilecache.c
  src/port/hud.c
  src/port/lang.c
  src/port/menu_leaves.c
  src/port/menu_text.c
  src/port/menu_results.c
  src/port/menu_flow.c
  src/port/messages.c
  src/port/irq.c
  src/port/program.c
  src/port/race.c
  src/port/registry.c
  src/port/sprites.c
  src/port/uploads.c
  src/port/visible.c
  src/port/waits.c
  src/port/vectors.c
  src/rom.c
  src/sha256.c
  src/md/ym2612.c
  src/md/psg.c
  src/md/md_music.c
)
# RetroAchievements (rcheevos, MIT): the achievement sets of the original games, casual mode.
file(GLOB RCHEEVOS_SOURCES
  third_party/rcheevos/src/*.c third_party/rcheevos/src/rapi/*.c third_party/rcheevos/src/rcheevos/*.c)
list(FILTER RCHEEVOS_SOURCES EXCLUDE REGEX "rc_libretro\\.c$|rc_client_raintegration\\.c$")
add_library(rcheevos STATIC ${RCHEEVOS_SOURCES} third_party/rcheevos/src/rhash/md5.c)
target_include_directories(rcheevos PUBLIC third_party/rcheevos/include)
if(NOT MSVC)
  target_compile_options(rcheevos PRIVATE -w)
endif()

target_include_directories(tgcore PUBLIC src)
target_link_libraries(tgcore PUBLIC lakesnes)
if(NOT WIN32)
  target_link_libraries(tgcore PUBLIC m)
endif()

if(ANDROID AND ANDROID_ABI STREQUAL "armeabi-v7a")
  # 32-bit ARM boxes (Cortex-A53 and the like) run the emulator with little to spare: more
  # optimisation, and instruction scheduling for the A53. No -ffast-math: the games' frames must
  # stay bit-exact. -mtune only schedules, it adds no instructions, so other ARMv7 CPUs run it too.
  add_compile_options(-O3 -mtune=cortex-a53)
endif()

if(ANDROID)
  # Android (android/ Gradle project): SDLActivity loads libSDL3.so and libmain.so.
  include(FetchContent)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.24/SDL3-3.2.24.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_MakeAvailable(SDL3)
  add_library(main SHARED src/main.c src/netplay.c src/cheevos.c src/romzip.c)
  target_link_libraries(main PRIVATE tgcore SDL3::SDL3 z rcheevos)
  return()
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  include(ios/ios.cmake)  # iPhone / iPad: the TP4Droid app (ios/README.md)
  return()
endif()

add_executable(md_music_wav tools/md_music_wav.c)
target_link_libraries(md_music_wav PRIVATE tgcore)
add_executable(md_headless tools/md/md_headless.c)
target_link_libraries(md_headless PRIVATE tgcore)
add_executable(md_wide tools/md/md_wide.c)
target_link_libraries(md_wide PRIVATE tgcore)
add_executable(md_trace tools/md/md_trace.c)
target_link_libraries(md_trace PRIVATE tgcore)
add_executable(md_watch tools/md/md_watch.c)
target_link_libraries(md_watch PRIVATE tgcore)
add_executable(md_lockstep tools/md/md_lockstep.c)
target_link_libraries(md_lockstep PRIVATE tgcore)
add_executable(md_c_verify tools/md/md_c_verify.c)
target_link_libraries(md_c_verify PRIVATE tgcore)
add_executable(md_wide_shot tools/md/md_wide_shot.c)
target_link_libraries(md_wide_shot PRIVATE tgcore)
add_executable(m68k_dis tools/md/m68k_dis.c)
target_link_libraries(m68k_dis PRIVATE tgcore)
add_executable(tg_headless tools/tg_headless.c)
target_link_libraries(tg_headless PRIVATE tgcore)

if(TG_BUILD_FRONTEND)
  find_package(SDL3 CONFIG QUIET)
  if(NOT SDL3_FOUND)
    if(NOT TG_FETCH_SDL)
      message(FATAL_ERROR "SDL3 not found; install it or enable TG_FETCH_SDL")
    endif()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
      URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.24/SDL3-3.2.24.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(SDL3)
  endif()
  include(cmake/ui_assets.cmake)  # the menus' look (src/ui.c), fonts and pictures
  add_executable(topgear WIN32 src/main.c src/netplay.c src/cheevos.c)
  # zlib: the launcher takes a ROM inside a .zip (src/romzip.c). Without it, .zip stays off.
  find_package(ZLIB QUIET)
  target_link_libraries(topgear PRIVATE tgcore SDL3::SDL3 rcheevos)
  tg_ui_sources(topgear)
  # The launcher: choose the ROM and the options, then start topgear.exe.
  add_executable(topgear-launcher WIN32 src/launcher.c src/rom.c src/sha256.c src/steam_shortcut.c src/cheevos.c src/netplay.c)
  target_include_directories(topgear-launcher PRIVATE src)
  target_link_libraries(topgear-launcher PRIVATE SDL3::SDL3 rcheevos)
  if(ZLIB_FOUND)
    foreach(t topgear topgear-launcher)
      target_sources(${t} PRIVATE src/romzip.c)
      target_link_libraries(${t} PRIVATE ZLIB::ZLIB)
      target_compile_definitions(${t} PRIVATE TG_HAVE_ZLIB)
    endforeach()
  endif()
  tg_ui_sources(topgear-launcher)
  find_package(CURL QUIET)
  if(CURL_FOUND)  # RetroAchievements' server calls (without it, achievements stay off)
    foreach(t topgear topgear-launcher)
      target_link_libraries(${t} PRIVATE CURL::libcurl)
      target_compile_definitions(${t} PRIVATE TG_HAVE_CURL)
    endforeach()
  endif()
  # The launcher's icon (assets/launcher-icon.ico, made by tools/gen_launcher_icon.py from the
  # box art).
  set(TG_LAUNCHER_ICON "${CMAKE_SOURCE_DIR}/assets/launcher-icon.ico" CACHE FILEPATH "Icon (.ico) for topgear-launcher.exe")
  if(WIN32 AND EXISTS "${TG_LAUNCHER_ICON}")
    file(WRITE ${CMAKE_BINARY_DIR}/launcher_icon.rc "1 ICON \"${TG_LAUNCHER_ICON}\"\n")
    target_sources(topgear-launcher PRIVATE ${CMAKE_BINARY_DIR}/launcher_icon.rc)
    set_source_files_properties(${CMAKE_BINARY_DIR}/launcher_icon.rc PROPERTIES OBJECT_DEPENDS "${TG_LAUNCHER_ICON}")
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Linux: the launcher is built into the game too (TG_LAUNCHER_INPROCESS): with no
    # arguments the game opens it first and then plays in its window (the AppImage's program).
    target_sources(topgear PRIVATE src/launcher.c src/steam_shortcut.c)
    target_include_directories(topgear PRIVATE src ${CMAKE_BINARY_DIR}/gen)
    target_compile_definitions(topgear PRIVATE TG_LAUNCHER_INPROCESS)
  endif()
  if(MINGW)
    target_link_options(topgear PRIVATE -static -static-libgcc)
    target_link_options(topgear-launcher PRIVATE -static -static-libgcc)
  endif()
endif()

enable_testing()
add_executable(test_core tests/test_core.c)
target_link_libraries(test_core PRIVATE tgcore)
add_test(NAME core COMMAND test_core)
add_executable(rear_warning_test tests/rear_warning_test.c)
target_include_directories(rear_warning_test PRIVATE src)
if(UNIX)
  target_link_libraries(rear_warning_test PRIVATE m)
endif()
add_test(NAME rear_warning COMMAND rear_warning_test)
if(UNIX)
  # Network races need the same TP4Droid on both devices; each says which one to update.
  add_executable(net_version_test tests/net_version_test.c src/netplay.c)
  target_link_libraries(net_version_test PRIVATE tgcore)
  add_test(NAME net_version COMMAND net_version_test)
endif()
add_executable(z80_test tests/md/z80_test.c)
target_link_libraries(z80_test PRIVATE tgcore)
add_test(NAME z80 COMMAND z80_test)
add_executable(ym2612_test tests/md/ym2612_test.c)
target_link_libraries(ym2612_test PRIVATE tgcore)
add_test(NAME ym2612 COMMAND ym2612_test)
add_executable(m68k_test tests/md/m68k_test.c)
target_link_libraries(m68k_test PRIVATE tgcore)
add_test(NAME m68k COMMAND m68k_test)
add_executable(md_test tests/md/md_test.c)
target_link_libraries(md_test PRIVATE tgcore)
add_test(NAME md COMMAND md_test)
add_executable(md_wide_test tests/md/md_wide_test.c)
target_link_libraries(md_wide_test PRIVATE tgcore)
add_test(NAME md_wide_off COMMAND md_wide_test "${TG2_MD_TEST_ROM}")
add_executable(md_native_test tests/md/md_native_test.c)
target_link_libraries(md_native_test PRIVATE tgcore)
add_test(NAME md_native COMMAND md_native_test "${TG2_MD_TEST_ROM}")
add_executable(md_two_test tests/md/md_two_test.c)
target_link_libraries(md_two_test PRIVATE tgcore)
add_test(NAME md_two COMMAND md_two_test "${TG2_MD_TEST_ROM}")
add_executable(md_two_sky_test tests/md/md_two_sky_test.c)
target_link_libraries(md_two_sky_test PRIVATE tgcore)
add_test(NAME md_two_sky COMMAND md_two_sky_test "${TG2_MD_TEST_ROM}")
add_executable(md_solo_view_test tests/md/md_solo_view_test.c)
target_link_libraries(md_solo_view_test PRIVATE tgcore)
add_test(NAME md_solo_view COMMAND md_solo_view_test "${TG2_MD_TEST_ROM}")
add_executable(md_solo_p2_test tests/md/md_solo_p2_test.c)
target_link_libraries(md_solo_p2_test PRIVATE tgcore)
add_test(NAME md_solo_p2 COMMAND md_solo_p2_test "${TG2_MD_TEST_ROM}")
add_executable(md_two_cars_test tests/md/md_two_cars_test.c)
target_link_libraries(md_two_cars_test PRIVATE tgcore)
add_test(NAME md_two_cars COMMAND md_two_cars_test "${TG2_MD_TEST_ROM}")
add_executable(md_net_p2_pose_test tests/md/md_net_p2_pose_test.c)
target_link_libraries(md_net_p2_pose_test PRIVATE tgcore)
add_test(NAME md_net_p2_pose COMMAND md_net_p2_pose_test "${TG2_MD_TEST_ROM}"
  ${CMAKE_SOURCE_DIR}/tests/inputs/megadrive/net_p2_tunnel.txt)
add_executable(md_draw_test tests/md/md_draw_test.c)
target_link_libraries(md_draw_test PRIVATE tgcore)
add_test(NAME md_draw COMMAND md_draw_test "${TG2_MD_TEST_ROM}")
add_executable(md_between_test tests/md/md_between_test.c)
target_link_libraries(md_between_test PRIVATE tgcore)
add_test(NAME md_between COMMAND md_between_test "${TG2_MD_TEST_ROM}")
add_executable(md_rumble_test tests/md/md_rumble_test.c)
target_link_libraries(md_rumble_test PRIVATE tgcore)
add_test(NAME md_rumble COMMAND md_rumble_test "${TG2_MD_TEST_ROM}")
add_executable(md_save_test tests/md/md_save_test.c)
target_link_libraries(md_save_test PRIVATE tgcore)
add_test(NAME md_save COMMAND md_save_test "${TG2_MD_TEST_ROM}")
add_executable(md_season_test tests/md/md_season_test.c)
target_link_libraries(md_season_test PRIVATE tgcore)
add_test(NAME md_season COMMAND md_season_test "${TG2_MD_TEST_ROM}")
add_executable(md_smooth_test tests/md/md_smooth_test.c)
target_link_libraries(md_smooth_test PRIVATE tgcore)
add_test(NAME md_smooth COMMAND md_smooth_test "${TG2_MD_TEST_ROM}")
add_executable(md_lang_test tests/md/md_lang_test.c)
target_link_libraries(md_lang_test PRIVATE tgcore)
add_test(NAME md_lang COMMAND md_lang_test "${TG2_MD_TEST_ROM}")
if(UNIX)
  add_executable(md_net_test tests/md/md_net_test.c src/netplay.c)
  target_link_libraries(md_net_test PRIVATE tgcore)
  add_test(NAME md_net COMMAND md_net_test "${TG2_MD_TEST_ROM}")
  add_executable(net_wide_test tests/net_wide_test.c)
  target_link_libraries(net_wide_test PRIVATE tgcore)
  # Network races with two widths: the same game on both (skipped without the ROMs, which are
  # read here as the options further down set them).
  foreach(spec "TG|race_2p_native|14000" "TG2|topgear2/race_2p|14000" "TG2|topgear2/first_race|5000" "TG3|topgear3000/race_2p|14000")
    string(REPLACE "|" ";" spec "${spec}")
    list(GET spec 0 rom)
    list(GET spec 1 input)
    list(GET spec 2 frames)
    string(REPLACE "/" "_" name "${input}")
    foreach(smooth 0 1)
      add_test(NAME net_wide_${name}_${smooth} COMMAND net_wide_test "${${rom}_TEST_ROM}"
        ${CMAKE_SOURCE_DIR}/tests/inputs/${input}.txt ${frames} 0 43 ${smooth} 1 0)
    endforeach()
  endforeach()
  # ...and each showing only its own player's view.
  foreach(smooth 0 1)
    add_test(NAME net_solo_${smooth} COMMAND net_wide_test "${TG_TEST_ROM}"
      ${CMAKE_SOURCE_DIR}/tests/inputs/race_2p_native.txt 14000 0 43 ${smooth} 1 0 1)
    add_test(NAME net_solo_tg2_${smooth} COMMAND net_wide_test "${TG2_TEST_ROM}"
      ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2/race_2p.txt 14000 0 43 ${smooth} 1 0 1)
    add_test(NAME net_solo_tg3_${smooth} COMMAND net_wide_test "${TG3_TEST_ROM}"
      ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/race_2p.txt 14000 0 43 ${smooth} 1 0 1)
  endforeach()
endif()
if(TG_TEST_ROM)
  # Recording tests run with --port verify: every call to a translated routine is checked
  # against the original (src/lockstep.h), and any difference fails the test.
  add_test(NAME rom_boot COMMAND test_core --rom ${TG_TEST_ROM})
  # Two minutes of the untouched attract sequence, ending in the split-screen demo race.
  # Pinned hashes catch any change in game behaviour or rendering.
  add_test(NAME attract_demo COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames 7200
    --expect-wram eb074942bd3f6b5efa7402979c2d6e56e4373739112cc711cfe448f4a8291cba
    --expect-frame fc8fc8246cc971806acc2607897b4d99093d1b48884d9aa682271d1036f81eca)
  # Menus, a full scripted 1-player race and the results screen.
  add_test(NAME race_1p COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames 11000
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/race_1p.txt
    --expect-wram 08f94c7b56cb0b8ac33b9c557c5c0fdd25c7ab80ee479d374a45a6253b5b2a8a
    --expect-frame 94766e6c901d25c1fdb0f14cf24d3b8c78be1e25318146f0f3905f6d904537c9)
  # Chris's 15-minute session recorded on Windows. Slow, so labelled "long":
  # ctest -L long to run it, ctest -LE long to skip it.
  add_test(NAME chris_session_01 COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames 54853
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/chris_session_01.txt
    --expect-wram 4ff4ffc25d58655992eaa28e1c404ff7f3a73e815903af5e62361bd135f76cd8)
  set_tests_properties(chris_session_01 PROPERTIES LABELS long TIMEOUT 1800)
  # Chris's later sessions, recorded on Windows: a 5-minute one with a race, and an
  # 85-minute one with about twenty races.
  add_test(NAME chris_session_02 COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames 17047
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/chris_session_02.txt
    --expect-wram a7367821082e64bf84eee43439ddcc1dc23bea23a99d868e25e1acecd714b908)
  add_test(NAME chris_session_03 COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames 304552
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/chris_session_03.txt
    --expect-wram bc050a7e61dd3e96502383ceb71374eba269ceea30be1c99ccbc89c726722056)
  set_tests_properties(chris_session_02 PROPERTIES LABELS long TIMEOUT 1800)
  set_tests_properties(chris_session_03 PROPERTIES LABELS long TIMEOUT 7200)
  # Scripted recordings that reach the other game modes: a 2-player race, and the first
  # race of each country unlocked with its password, and a race on each harder skill level. Each takes a while, so labelled "long".
  foreach(rec IN ITEMS
      "race_2p|14000|af867184fd380ccfc5327252cdb15d44ee7b6ce23c06b7aaa668bac6bf5f8592|ca02793076b8845454d3cc4d949bda5bc49fe16d063e310331f86318ed644ba7"
      "country_s_america|9762|299d275f2492573fc26ca109689ecd4422d5e7e7bdeb4997fca83cef3332213f|af587dd1ef071b5d55271b8b80aa345a5a30715d6f0bcff295af4bfa6c138d78"
      "country_japan|10242|89cf229c909c271462147467800dfa3ddebb4fa75f871746fa0c91ba6e8d8a20|c9225e4c522e860785001a9310eb0197082544ea3ccff226332aea03f721beb6"
      "country_germany|10402|85168033966361e7cb9a92e44f65e31dbaa0c9165935e93317ba93970151a4a2|b87c5f9d370169fe3f4bf8d42be01d63e7d20f9ce7727036c401ca4600f03af3"
      "country_scandinavia|10602|00697c0c070b2350a196a6a60be443d7f20743104dfc7de3265e79e9c6499754|c81af3c92b1ebaefd42d36be63e180765e2f96e4acb483ed51aa3e8e9facf4bd"
      "country_france|10562|8cd9a88843f7c213dfb411ee86b251c072163cbe24dcb3bca46c9e0ae6e085e6|2cbbce0c1b6fc7de74bf4e59a1e598ceb17949066756fc32f645a36c389eeee6"
      "country_italy|10522|4402fc56aed633d28a8d45a181ed0a634d4ee3b5680e9f7805ca377877d2e86a|0cd8c2b0ed333398a9122c100d3de1cfa42fc5fab9974732045cc66e39373d29"
      "country_uk|10242|b9dc85e182f4d1d6c0c33712e8405030e380c15526a343071e7b02214cf091d5|d783491c8f629c6fdea76648c4d59b31692a5fa7dcfe9a427c3b067e459824ba"
      "skill_professional|11432|71dd6a46a8b858aeb363354fee2df784005d192a38f58c6448af9377560897bb|94766e6c901d25c1fdb0f14cf24d3b8c78be1e25318146f0f3905f6d904537c9"
      "skill_championship|11540|f9a5a1c7b220f84e72bbf16cb828384de6c29c0fd4ffa5dcf330db7412cee631|94766e6c901d25c1fdb0f14cf24d3b8c78be1e25318146f0f3905f6d904537c9"
    )
    string(REPLACE "|" ";" rec "${rec}")
    list(GET rec 0 name)
    list(GET rec 1 frames)
    list(GET rec 2 wram)
    list(GET rec 3 frame)
    add_test(NAME ${name} COMMAND tg_headless --rom ${TG_TEST_ROM} --port verify --frames ${frames}
      --input ${CMAKE_SOURCE_DIR}/tests/inputs/${name}.txt --expect-wram ${wram} --expect-frame ${frame})
    set_tests_properties(${name} PROPERTIES LABELS long TIMEOUT 1800)
  endforeach()
  # Disassemble, reassemble with ca65/ld65 and require a byte-identical ROM.
  find_package(Python3 COMPONENTS Interpreter QUIET)
  find_program(CA65 ca65)
  find_program(LD65 ld65)
  # The race loop in C against the emulated one, allowing for its faster loading.
  if(Python3_FOUND)
    add_test(NAME race_loop_c COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/shift_compare.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG_TEST_ROM} --input ${CMAKE_SOURCE_DIR}/tests/inputs/race_2p.txt --frames 14000)
    set_tests_properties(race_loop_c PROPERTIES LABELS long TIMEOUT 3600)
    # High frame rate in 2 players: player 2's view mustn't move with player 1's input.
    add_test(NAME interp_2p_views COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/view_independence.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs)
    # ... and the pictures in between keep the road's shape (no bent edges).
    add_test(NAME interp_road_shape COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/interp_road_shape.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG_TEST_ROM} --input ${CMAKE_SOURCE_DIR}/tests/inputs/race_2p_native.txt
      --from 5200 --frames 5700)
    # Camera smoothing over hills: no black band between the scenery and the hill.
    add_test(NAME tg1_camera_black COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg1_camera_black.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs)
    # Full view at 120 fps on Los Angeles: the flight before the start, the first hill's crest and
    # the hills over the next one (tools/tg1_horizon.py).
    foreach(check flyover crest hills)
      add_test(NAME tg1_horizon_${check} COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg1_horizon.py
        --bin $<TARGET_FILE:tg_headless> --rom ${TG_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs --check ${check})
    endforeach()
  endif()
  if(Python3_FOUND AND CA65 AND LD65)
    add_test(NAME disasm_roundtrip COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check_disasm.py
      --rom ${TG_TEST_ROM} --out ${CMAKE_BINARY_DIR}/disasm)
  endif()
endif()

# Top Gear 2 and Top Gear 3000: their ROMs turn on these tests.
set(TG2_MD_TEST_ROM "" CACHE FILEPATH "Your Top Gear 2 (Mega Drive) ROM, for the wide test")
set(TG2_TEST_ROM "" CACHE FILEPATH "Your Top Gear 2 (USA) ROM, for its tests")
# The Mega Drive Top Gear 2's routines translated to C (src/md/port), each call checked
# against the original (src/md/md_lockstep.h): the first race from power-on, and the app's
# crash reports in TG2_MD_CRASH_DIR (each a folder with start.state and input.txt; they hold
# the game's memory, so they stay out of the repository).
set(TG2_MD_CRASH_DIR "" CACHE PATH "Folder of the app's Mega Drive Top Gear 2 crash reports, for the port's tests")
if(TG2_MD_TEST_ROM)
  add_test(NAME md_port_first_race COMMAND md_lockstep --rom ${TG2_MD_TEST_ROM} --port verify --frames 4200
    --check-unchanged --counts)
  if(TG2_MD_CRASH_DIR)
    file(GLOB MD_CRASH_REPORTS LIST_DIRECTORIES true ${TG2_MD_CRASH_DIR}/crash-*)
    foreach(report ${MD_CRASH_REPORTS})
      if(EXISTS ${report}/start.state AND EXISTS ${report}/input.txt)
        get_filename_component(name ${report} NAME)
        file(STRINGS ${report}/input.txt lines)
        list(GET lines -1 last)
        string(REGEX MATCH "^[0-9]+" frames "${last}")
        add_test(NAME md_port_${name} COMMAND md_lockstep --rom ${TG2_MD_TEST_ROM} --port verify
          --state ${report}/start.state --input ${report}/input.txt --frames ${frames} --check-unchanged --counts)
      endif()
    endforeach()
  endif()
endif()
if(TG2_TEST_ROM)
  # The first race with every translated Top Gear 2 routine checked against the original.
  add_test(NAME tg2_first_race COMMAND tg_headless --rom ${TG2_TEST_ROM} --port verify --frames 16000
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2/first_race.txt
    --expect-wram ffff75b4e055dd06cdc3ad1c55c6319ab9445629a1fd4f88e0a1659f4b8ad301
    --expect-frame b40950a0da02055a8c289e3acccbf8d1ef3b32faa341e339ef8cddae6c97b011)
  # A two-player race, and races on other tracks (the recordings poke the country and race
  # in before the start), each checked the same way: name|frames|wram hash|frame hash.
  foreach(rec
      "race_2p|14000|db068cfb1cd1cf0e8d6cb108d84160bf9861f68dd9ae45b8ca4abdf5d967ab3d|489e9b90682d0e12fe5bbf5fc2b85c3430940d9415c0ad59b37a5d34088734c4"
      "country02_race01|12000|07904fe66091064ca5c91293405846581a569555ea661187c3837aac1c215d26|49d61d8fb6d5bcf879b04b80c84f2f38f410f17609776828682ab51a195e923c"
      "country08_race03|12000|583c781d5bdbc5dfde779513689bcfe3159b13f6fbad0ed0161fb7afbff051a9|7be41d011dd1e5ea755cac2c145bcdca3dd33d2b14b113952c030b675d2e7a40"
      "country0B_race00|12000|fb7690a53ed5f96bb1c8554f113f8ffa8f54126da367dadfbe7142f8fc32fdd1|ca02793076b8845454d3cc4d949bda5bc49fe16d063e310331f86318ed644ba7"
      "country0E_race02|12000|1cc9a9ed5bff9c17be46c0e39e8510da3bd832540ce097cf026dd5b3612b0cd0|0f7db8ac483df117b984a5b3cd51a1240fa6e8dc1ae2e9533a3d10c3461ced52"
      "country07_race02|12000|648326920da23c9d71662c26773ae915bfd2775fd3f78704626c56c93781f0d0|e880b9c40fdce2f5e234fbf0a3beb1e02f67834fa9a21e022fe78da1a396eba7"
      "country0D_race03|12000|c47e38bf104df9267367ac115b73454df206dd7d03dac960673a73d96df7f36c|c85ceb69456d71dbe92c70673eb279b8318c2159d81932f9fa35a95348a81732"
      "country0F_race03|12000|4294708c46a15ea848b8584bc7614dae76fb286511da12172660c5c11faa4995|a08fb728040b4f7c9e058f6299a165e4e1116f19c0c0cd7efcca764c3cee9720"
      "country0A_race01|12000|e668fc558ee9e759a7b18a0b6cf6d466c7030bc1286ea66181b35c8b76c9ec27|ca02793076b8845454d3cc4d949bda5bc49fe16d063e310331f86318ed644ba7"
      "country03_race00|12000|2f2ab5f52a112232465921fba813852869bf00c0d03e356f0100fa49f1188bba|758401c1a885b6be74a674773b8e407a7116efb69616a9d2a5309a374f8a28de"
      "country00_race01|12000|5bd9913bc3ae4478f33d01fe895f81b6dc0b516d577e46fd8868988a63eb05c3|fb8b671a51ababd41681d7db39f9b55080ac67c622bb842b4025d9ef4d716141"
      "country05_race03|12000|60d34aa589f480b35d63ac62883bcfb527d535645d6ffeae69d6a180124bcb84|401c3821f074c404178dfb5f2e3acf677696a3a7406c4af5f677c48d91e4035c"
      "pause_1p|3600|70d91ef82ae5a84b6a064b74c93633ce4004dafa7e038763a61920d293c2996c|0f4094f81284e439edafc4966921bd10d2e4d044cdb5e3496ff3dedd335bbc6d"
      "pause_2p|3600|8a2bdf73ca97cabdf464f3a91dbede4293c44d4b5941831045b9d5bb7e2101d8|a31037e88482de96fdf099d958465ad526ff3ae0975d85f0ccd3a9df006de1d3"
      "demo_grid|2600|c30f9f9148188278693f735821982a17a86dbcd5810955056c997a20e0f04a9e|114427095ffed864bda88a275e9e3fd989785352706202bfd8b4abb5ef349133"
      "menu_tour|8200|4f2d60c195bd70d6dfa9e1835b14ce381d1052171c99e9ef942a9066e74fc812|190377111149d1680faeb235d0f8f8e8cbb00de7b35fedfbb6711cd9eff2b7d2"
      "password_good|2400|664abac582137459438f037144ac75e6b67bb19fa618ca9db84c22690a4b3ddf|e734327ca6d1ce0ab0cf632659590bbe7c33a99db4364b74eb0705c82c7d5da8"
      "password_bad|2700|daa3a338ea85d3ec155ff6709306269b60efe8fe6a155e7e11bcce6e8d10ce04|7413f39537a9924b84073f5394618278096af89d112f0749c533765e2adcc49c"
      "season_standings|17000|f07a959d7f99e461f63a95dc2c8e270e7e774a558352fb1d9e713a694e3093c0|becfa631b376e1b6290fb5fc18bc660a9cf663297974046e9fdf4e114ef7dfc1"
      "paint_shop|9400|e676f18fa1343c5be15e5ce38678fd7ccd5a17f0b20f9defa3c2e2272d3689ec|6276fa34915ca051b57e369b95c58e13e4694653cadee9757ec75b1b0178fb75"
      "season_end|17500|8a0bc1b41c4c8586c2fdaac0eaa6f5dd5caff8626b3f13d8db0570c09c758009|c945c73a51b5eef2d46e60139566ba63223399659495aec885ab0ccff3d63f03"
      )
    string(REPLACE "|" ";" f "${rec}")
    list(GET f 0 name)
    list(GET f 1 frames)
    list(GET f 2 wram)
    list(GET f 3 frame)
    add_test(NAME tg2_${name} COMMAND tg_headless --rom ${TG2_TEST_ROM} --port verify --frames ${frames}
      --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2/${name}.txt --expect-wram ${wram} --expect-frame ${frame})
  endforeach()
  # Keeping the music whole only changes the sound: the same race, the same pictures.
  add_test(NAME tg2_keep_music COMMAND tg_headless --rom ${TG2_TEST_ROM} --port verify --frames 12000
    --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2/country00_race01.txt
    --expect-wram 5bd9913bc3ae4478f33d01fe895f81b6dc0b516d577e46fd8868988a63eb05c3
    --expect-frame fb8b671a51ababd41681d7db39f9b55080ac67c622bb842b4025d9ef4d716141)
  set_tests_properties(tg2_keep_music PROPERTIES ENVIRONMENT TG_MUSIC_KEEP=1)
  # Smooth motion drives like the original's pace: the nitro's length, the push in the bends
  # and the tyres' squeal (they use amounts the original takes once an update).
  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_FOUND)
    add_test(NAME tg2_smooth_pace COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg2_smooth_pace.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG2_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2)
    add_test(NAME tg2_wide_views COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg2_wide_views.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG2_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2)
    # Camera smoothing: the rows above the game's top show sky, not the bottom of the maps.
    add_test(NAME tg2_camera_top COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg2_camera_top.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG2_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2)
    # A network race with one player's view alone, drawn like the 1-player race (each device's settings,
    # at a high frame rate): the pass checked against 1-player races, every picture drawn, the race unchanged.
    add_test(NAME tg2_solo_view COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg2_solo_view.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG2_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2)
    add_test(NAME tg2_pause_views COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/pause_views.py --game 2
      --bin $<TARGET_FILE:tg_headless> --rom ${TG2_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear2)
  endif()
endif()
set(TG3_TEST_ROM "" CACHE FILEPATH "Your Top Gear 3000 (USA) ROM, for its tests")
if(TG3_TEST_ROM)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME tg3_pause_views COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/pause_views.py --game 3
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # One player's view alone in 4:3: no old picture every other frame (the sky's kept line state).
    add_test(NAME tg3_solo_flicker COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_solo_flicker.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # A network race with player 2's view alone, at a high frame rate: the car stays whole between frames.
    add_test(NAME tg3_solo_interp COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_solo_interp.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # A network race with one player's view alone, drawn like the 1-player race (each device's settings,
    # at a high frame rate): tall trees whole, not cut at the old line between the halves; the race unchanged.
    add_test(NAME tg3_solo_view COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_solo_view.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # One player, widescreen, at a high frame rate: each roadside object moves as one between frames.
    add_test(NAME tg3_obj_split COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_obj_split.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # Widescreen, one player: the far trees of the old screen all show (more than 128 sprites).
    add_test(NAME tg3_wide_objects COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_wide_objects.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # One player, widescreen, at a high frame rate: no piece of road edge in the grass, nor a dashed
    # line across the horizon, in the pictures between.
    add_test(NAME tg3_paced_jumps COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_paced_jumps.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # The attract demo for four after a race, in native mode: no palette filled from the road colours.
    add_test(NAME tg3_demo_palette COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_demo_palette.py
      --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    # Championships saved by 1.0.x and by the 1.1 test builds still race: the DSP-4's resume points
    # in their states are mapped (state version 3), and one saved again (version 4) loads back.
    # The saves are machine states, made from the game, so they stay out of git (.gitignore):
    # without them in tests/inputs/topgear3000 the test is left out, as without the ROM.
    if(EXISTS ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/save_1_0.state AND
       EXISTS ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/save_teste18.state)
      add_test(NAME tg3_old_saves COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/tg3_old_saves.py
        --bin $<TARGET_FILE:tg_headless> --rom ${TG3_TEST_ROM} --inputs ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000)
    endif()
  endif()
endif()
# Top Gear 3000's DSP-4 chip is done in C (third_party/lakesnes/dsp4.c). Given a dump of the
# chip's firmware, the tests run the chip from it instead, and should come out the same.
set(TG3_TEST_DSP "" CACHE FILEPATH "Optional: the DSP-4 firmware (dsp4.bin, 8192 bytes), to run Top Gear 3000's tests on it")
set(TG3_DSP_ARGS "")
if(TG3_TEST_DSP)
  set(TG3_DSP_ARGS --dsp ${TG3_TEST_DSP})
endif()
if(TG3_TEST_ROM)
  # Top Gear 3000's first race with every translated routine checked against the original.
  add_test(NAME tg3_first_race COMMAND tg_headless --rom ${TG3_TEST_ROM} ${TG3_DSP_ARGS} --port verify
    --frames 14000 --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/first_race.txt
    --expect-wram 9a4783b8c28a4eeb6a711bb56fdd294dffabe4e2913666150f8c68322a75d1e2
    --expect-frame 26110be1ee260b1507e3a0105d976e578199e67f71fa5425f9a9f6495d1ce775)
  # Weaving and firing through the first race to RACE OVER, the results and the title options.
  add_test(NAME tg3_steer_race COMMAND tg_headless --rom ${TG3_TEST_ROM} ${TG3_DSP_ARGS} --port verify
    --frames 15000 --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/steer_race.txt
    --expect-wram 908be5772008becb73009f786b9b13de69ad4d4090b5ddf0bfd33a5a9fa03904
    --expect-frame 0eef84121d85e2473c104bf8216b56f928b346b2e86966956a9f6503b0e18717)
  # Two players, split screen, through the first race.
  add_test(NAME tg3_race_2p COMMAND tg_headless --rom ${TG3_TEST_ROM} ${TG3_DSP_ARGS} --port verify
    --frames 14000 --input ${CMAKE_SOURCE_DIR}/tests/inputs/topgear3000/race_2p.txt
    --expect-wram 2ad734a28654368e06868b62e81c8daa3ddaebe47bdcca66febb06fa7e3ba437
    --expect-frame cfb13e439d4cb60321559be755405b86967482bc6e37615cdb861a1d2e8f21dc)
endif()
