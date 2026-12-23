cmake_minimum_required(VERSION 3.20)
project(icb C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/W4 /fp:precise)
else()
    # No fused multiply-add: the original's x87 code rounds every product,
    # and positions must come out the same to the last bit.
    # char is signed, as on the original's processor; ARM's is not.
    add_compile_options(-Wall -Wextra -Wpedantic -ffp-contract=off -fsigned-char)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # Names cut to the original's sizes are meant to be; "fall through" is
        # said in a comment.
        add_compile_options(-Wno-format-truncation -Wno-implicit-fallthrough)
    endif()
endif()

add_library(icbcore STATIC
    src/core/files.c
    src/core/hash.c
    src/core/clu.c
    src/gfx/backdrop.c
    src/gfx/bitmap.c
    src/gfx/props.c
    src/gfx/raster.c
    src/gfx/model.c
    src/gfx/lights.c
    src/gfx/depth.c
    src/game/debug.c
    src/game/start.c
    src/game/mission.c
    src/game/stage.c
    src/core/linked.c
    src/core/random.c
    src/core/mixer.c
    src/game/sound.c
    src/script/vm.c
    src/script/object.c
    src/script/globals.c
    src/script/disasm.c
    src/script/opnames.c
    src/game/session.c
    src/game/events.c
    src/game/world.c
    src/game/custom.c
    src/game/barriers.c
    src/game/sight.c
    src/game/camera.c src/game/hearing.c src/game/player.c src/game/player_icb.c src/game/player_ed.c src/game/player_moves.c src/game/lift.c src/game/speech.c src/game/anim.c
    src/game/raj.c src/game/vox.c src/game/motion.c src/game/route.c src/game/stairs.c src/game/icons.c src/game/iconmenu.c src/game/hud.c src/game/weather.c src/game/sparkle.c src/game/chi.c src/game/remora.c src/game/dice.c src/game/remora_draw.c src/game/fade.c src/game/footstep.c src/game/look.c src/movie/bink.c src/movie/bink_audio.c src/movie/cinema.c src/game/credits.c src/game/micro.c src/game/save.c src/game/menu.c src/game/options.c src/game/actor_view.c src/game/stick.c src/game/animate.c
    src/game/opcodes.c
)
target_include_directories(icbcore PUBLIC src)

if(UNIX AND NOT APPLE)
  target_link_libraries(icbcore PUBLIC m)
endif()

# The game, with a window. The platform layer comes from ../ecstatica.
if(ANDROID)
    # platforms/android/build.sh puts the library into an APK.
    set(GLUE ${ANDROID_NDK}/sources/android/native_app_glue)
    add_library(icb SHARED src/main.c src/chooser.c src/platforms/android.c src/platforms/pcm.c src/platforms/screen.c
        src/platforms/threads.c src/platforms/touch_controls.c ${GLUE}/android_native_app_glue.c)
    target_include_directories(icb PRIVATE ${GLUE})
    # main() becomes icb_main, which android_main calls once there is a window.
    set_source_files_properties(src/main.c PROPERTIES COMPILE_DEFINITIONS "main=icb_main;ICB_HANDHELD")
    set_source_files_properties(${GLUE}/android_native_app_glue.c PROPERTIES COMPILE_OPTIONS "-w")
    target_compile_options(icb PRIVATE -Wno-pedantic)
    # ANativeActivity_onCreate lives in the glue and must survive --gc-sections.
    target_link_options(icb PRIVATE -u ANativeActivity_onCreate)
    target_link_libraries(icb PRIVATE icbcore android aaudio log)
    set_target_properties(icbcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
    return()
endif()

add_executable(icbtool src/tools/icbtool.c src/tools/walk.c)
target_link_libraries(icbtool PRIVATE icbcore)

if(APPLE)
    enable_language(OBJC)
    add_executable(icb src/main.c src/chooser.c src/platforms/macos.m)
    set_source_files_properties(src/platforms/macos.m PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-Wno-pedantic;-Wno-deprecated-declarations")
    target_link_libraries(icb PRIVATE icbcore
        "-framework Cocoa" "-framework QuartzCore" "-framework AudioUnit" "-framework AudioToolbox"
        "-framework CoreAudio" "-framework AVFoundation" "-framework GameController")
endif()

if(WIN32)
    add_executable(icb WIN32 src/main.c src/chooser.c src/platforms/windows.c src/platforms/pcm.c)
    target_link_libraries(icb PRIVATE icbcore gdi32 winmm xinput9_1_0)
elseif(UNIX AND NOT APPLE)
    find_package(X11 REQUIRED)
    find_package(ALSA REQUIRED)
    find_package(Threads REQUIRED)
    add_executable(icb src/main.c src/chooser.c src/platforms/linux.c src/platforms/pcm.c)
    target_compile_definitions(icb PRIVATE _DEFAULT_SOURCE)
    target_include_directories(icb PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries(icb PRIVATE icbcore ${X11_LIBRARIES} ALSA::ALSA Threads::Threads)
endif()

enable_testing()
add_executable(test_vm tests/test_vm.c)
target_link_libraries(test_vm PRIVATE icbcore)
add_test(NAME vm COMMAND test_vm)
add_executable(test_globals tests/test_globals.c)
target_link_libraries(test_globals PRIVATE icbcore)
add_test(NAME globals COMMAND test_globals)
add_executable(test_events tests/test_events.c)
target_link_libraries(test_events PRIVATE icbcore)
add_test(NAME events COMMAND test_events)
add_executable(test_sight tests/test_sight.c)
target_link_libraries(test_sight PRIVATE icbcore)
add_test(NAME sight COMMAND test_sight)
add_executable(test_hearing tests/test_hearing.c)
target_link_libraries(test_hearing PRIVATE icbcore)
add_test(NAME hearing COMMAND test_hearing)
add_executable(test_camera tests/test_camera.c)
target_link_libraries(test_camera PRIVATE icbcore)
add_test(NAME camera COMMAND test_camera)
add_executable(test_player tests/test_player.c)
target_link_libraries(test_player PRIVATE icbcore)
add_test(NAME player COMMAND test_player)
add_executable(test_icons tests/test_icons.c)
target_link_libraries(test_icons PRIVATE icbcore)
add_test(NAME icons COMMAND test_icons)
add_executable(test_overlay tests/test_overlay.c)
target_link_libraries(test_overlay PRIVATE icbcore)
add_test(NAME overlay COMMAND test_overlay)
add_executable(test_remora tests/test_remora.c)
target_link_libraries(test_remora PRIVATE icbcore)
add_test(NAME remora COMMAND test_remora)
add_executable(test_dice tests/test_dice.c)
target_link_libraries(test_dice PRIVATE icbcore)
add_test(NAME dice COMMAND test_dice)
add_executable(test_sound tests/test_sound.c)
target_link_libraries(test_sound PRIVATE icbcore)
add_test(NAME sound COMMAND test_sound)
add_executable(test_opcodes tests/test_opcodes.c)
target_link_libraries(test_opcodes PRIVATE icbcore)
add_test(NAME opcodes COMMAND test_opcodes)
add_executable(test_save tests/test_save.c)
target_link_libraries(test_save PRIVATE icbcore)
add_test(NAME save COMMAND test_save)
add_executable(test_options tests/test_options.c)
target_link_libraries(test_options PRIVATE icbcore)
add_test(NAME options COMMAND test_options)
add_executable(test_bink tests/test_bink.c)
target_link_libraries(test_bink PRIVATE icbcore)
add_test(NAME bink COMMAND test_bink)
add_executable(test_mission tests/test_mission.c)
target_link_libraries(test_mission PRIVATE icbcore)
add_test(NAME mission COMMAND test_mission)
add_executable(test_lift tests/test_lift.c)
target_link_libraries(test_lift PRIVATE icbcore)
add_test(NAME lift COMMAND test_lift)
add_executable(test_speech tests/test_speech.c)
target_link_libraries(test_speech PRIVATE icbcore)
add_test(NAME speech COMMAND test_speech)

add_executable(test_motion tests/test_motion.c)
target_link_libraries(test_motion PRIVATE icbcore)
add_test(NAME motion COMMAND test_motion)

add_executable(test_backdrop tests/test_backdrop.c)
target_link_libraries(test_backdrop PRIVATE icbcore)
add_test(NAME backdrop COMMAND test_backdrop)
add_executable(test_props tests/test_props.c)
target_link_libraries(test_props PRIVATE icbcore)
add_test(NAME props COMMAND test_props)
add_executable(test_model tests/test_model.c)
target_link_libraries(test_model PRIVATE icbcore)
add_test(NAME model COMMAND test_model)
