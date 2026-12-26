# Top Gear Overdrive - recompilation statique (N64Recomp) - build PC
#
# Configuration recommandee (Windows, clang-cl, depuis un environnement VS x64) :
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
#         -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
#   cmake --build build
#
# Disposition multi-versions :
#   recomp/versions/<ver>/generated/   C produit par N64Recomp (non versionne)
#   tgo_recomp_<ver>                   bibliotheque statique du C genere
#   generated/prefix.h                 renomme les symboles du C genere en tgo_<ver>_<nom>, pour lier toutes les
#                                      versions ensemble (recomp/tools/gen_prefix.py, relance par le build)
#   tgo_game                           executable unique TopGearOverdriveRecomp.exe, toutes les versions de
#                                      TGO_VERSIONS ; la region jouee depend du SHA-1 de la ROM
#   src/versions/<ver>/                description de la version (hash, overlays, cadence, adresses)
#   src/ (reste)                       code hote commun (tgo_host)

cmake_minimum_required(VERSION 3.20)
project(TopGearOverdriveRecomp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Type de build" FORCE)
endif()

if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build 64 bits obligatoire.")
endif()

if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(WARNING "MSVC (cl.exe) detecte : clang-cl est le compilateur recommande "
                    "(sous-modules N64ModernRuntime/RT64 prevus pour clang ; voir notes/pc-build-eu.md).")
endif()

set(TGO_VERSIONS "eu;us;jp" CACHE STRING "Versions du jeu dans l'executable, par ordre de preference")
# Python : prefix.h du C genere (recomp/tools/gen_prefix.py).
find_package(Python3 COMPONENTS Interpreter)
if (NOT Python3_Interpreter_FOUND)
    message(FATAL_ERROR "Python 3 introuvable : necessaire pour recomp/tools/gen_prefix.py (prefix.h du C genere).")
endif()
option(TGO_WITH_RT64 "Construire le renderer RT64 (J4)" ON)
# Contournement du bug de thread_queue_remove (N64ModernRuntime e4342ae),
# voir src/runtime_fixes/thread_queue.cpp. A desactiver quand le sous-module sera corrige.
# OFF par defaut : le bug est corrige dans le sous-module (branche tgo-fixes). Fichier conserve pour une base upstream non corrigee.
option(TGO_ULTRAMODERN_THREADQUEUE_FIX "Remplacer les files de threads d'ultramodern (inutile avec la branche tgo-fixes)" OFF)

if (WIN32)
    # WIN32_LEAN_AND_MEAN n'est PAS defini globalement : ultramodern/renderer_context.hpp
    # le definit lui-meme (sinon -Wmacro-redefined x32).
    add_compile_definitions(NOMINMAX)
endif()

if (MSVC)
    # /EHs au lieu de /EHsc : ultramodern termine les threads du jeu en levant
    # ultramodern::thread_terminated depuis des fonctions extern "C"
    # (osDestroyThread_recomp, osStopThread...) appelees par le C recompile.
    # Avec /EHsc le compilateur suppose que extern "C" ne leve jamais
    # (clang : -Wexceptions dans ultramodern/src/threads.cpp) et peut
    # supprimer les gestionnaires correspondants.
    string(REPLACE "/EHsc" "/EHs" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

# Aucun chemin de la machine de build dans les binaires (ils portent le nom de session) : __FILE__ relatif au
# depot, et l'executable ne retient que le nom de son .pdb.
if (MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" tgo_native_source_dir)
    foreach(dir IN ITEMS "${CMAKE_SOURCE_DIR}" "${tgo_native_source_dir}")
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/clang:-ffile-prefix-map=${dir}=.>")
    endforeach()
endif()
if (WIN32)
    add_link_options("/PDBALTPATH:%_PDB%")
endif()

# ---------------------------------------------------------------------------
# Sous-modules
# ---------------------------------------------------------------------------
add_subdirectory(external/N64ModernRuntime ${CMAKE_BINARY_DIR}/N64ModernRuntime)

if (TGO_WITH_RT64)
    set(RT64_STATIC ON CACHE BOOL "" FORCE)
    add_subdirectory(external/RT64 ${CMAKE_BINARY_DIR}/rt64 EXCLUDE_FROM_ALL)
endif()

# SDL2 : fourni par RT64 (src/contrib/mupen64plus-win32-deps/SDL2-2.26.3),
# aucune dependance telechargee.
set(TGO_SDL2_DIR "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/mupen64plus-win32-deps/SDL2-2.26.3")
add_library(tgo_sdl2 INTERFACE)
target_include_directories(tgo_sdl2 INTERFACE "${TGO_SDL2_DIR}/include")
target_link_libraries(tgo_sdl2 INTERFACE "${TGO_SDL2_DIR}/lib/x64/SDL2.lib")
# rt64 lie "SDL2" et "SDL2main" par nom nu (link_directories local a son dossier) :
# le dossier doit etre connu de l'edition de liens de l'executable.
target_link_directories(tgo_sdl2 INTERFACE "${TGO_SDL2_DIR}/lib/x64")

# ---------------------------------------------------------------------------
# J1 : bibliotheque statique du C genere, une par version
# ---------------------------------------------------------------------------
function(tgo_add_recomp_library ver)
    set(gen_dir "${CMAKE_SOURCE_DIR}/recomp/versions/${ver}/generated")
    if (NOT EXISTS "${gen_dir}/funcs.h")
        message(FATAL_ERROR "C genere absent pour la version ${ver} : lancer "
            "build/tools/N64Recomp/N64Recomp.exe recomp/versions/${ver}/tgo_${ver}.toml")
    endif()
    file(GLOB gen_c CONFIGURE_DEPENDS "${gen_dir}/funcs_*.c")
    # prefix.h : relance des que le C genere ou le script change ; une erreur du script arrete le build. Le script ne
    # retouche pas un prefix.h identique, d'ou le fichier temoin.
    set(gen_prefix "${CMAKE_SOURCE_DIR}/recomp/tools/gen_prefix.py")
    set(prefix_stamp "${CMAKE_BINARY_DIR}/prefix/${ver}.stamp")
    add_custom_command(OUTPUT "${prefix_stamp}"
        BYPRODUCTS "${gen_dir}/prefix.h"
        COMMAND "${Python3_EXECUTABLE}" "${gen_prefix}" ${ver}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/prefix"
        COMMAND ${CMAKE_COMMAND} -E touch "${prefix_stamp}"
        DEPENDS ${gen_c} "${gen_dir}/lookup.cpp" "${gen_dir}/recomp_overlays.inl" "${gen_prefix}"
        COMMENT "prefix.h (${ver})"
        VERBATIM)
    add_custom_target(tgo_prefix_${ver} DEPENDS "${prefix_stamp}")
    set(target tgo_recomp_${ver})
    add_library(${target} STATIC ${gen_c} "${gen_dir}/lookup.cpp")
    add_dependencies(${target} tgo_prefix_${ver})
    if (MSVC)
        target_compile_options(${target} PRIVATE "/FI${gen_dir}/prefix.h")
    else()
        target_compile_options(${target} PRIVATE "SHELL:-include \"${gen_dir}/prefix.h\"")
    endif()
    # Dossier du C genere en PRIVATE : funcs.h et recomp_overlays.inl portent le meme nom dans chaque version.
    target_include_directories(${target} PRIVATE "${gen_dir}")
    target_include_directories(${target} PUBLIC
        "${CMAKE_SOURCE_DIR}/external/N64ModernRuntime/N64Recomp/include"
        "${CMAKE_SOURCE_DIR}/external/N64ModernRuntime/librecomp/include"
    )
    if (CMAKE_C_COMPILER_ID STREQUAL "Clang")
        # Le C genere caste rdram (uint8_t*) en int32_t*/uint16_t* : pas de TBAA.
        # Optimisation forcee meme en Debug (fichiers de 0,5-1 Mo, sinon tres lent a l'execution).
        target_compile_options(${target} PRIVATE
            "$<$<COMPILE_LANGUAGE:C>:/clang:-fno-strict-aliasing;/O2>")
    elseif (MSVC)
        target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C>:/O2;/bigobj>")
    endif()
    set_target_properties(${target} PROPERTIES FOLDER "recomp")
endfunction()

foreach(ver IN LISTS TGO_VERSIONS)
    tgo_add_recomp_library(${ver})
endforeach()

# ---------------------------------------------------------------------------
# J3/J4 : code hote commun + executable unique
# ---------------------------------------------------------------------------
add_library(tgo_host STATIC
    src/graphics_settings.cpp
    src/input_bindings.cpp
    src/launcher_i18n.cpp
    src/main.cpp
    src/platform_sdl.cpp
    src/latency_probe.cpp
    src/frame_interpolation.cpp
    src/widescreen.cpp
    src/rom_id.cpp
    src/renderer_null.cpp
)
target_include_directories(tgo_host PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
    # recomp.h : librecomp lie N64Recomp en PRIVATE et ne propage pas ce dossier.
    "${CMAKE_SOURCE_DIR}/external/N64ModernRuntime/N64Recomp/include"
)
target_link_libraries(tgo_host PUBLIC librecomp ultramodern tgo_sdl2)
if (WIN32)
    target_link_libraries(tgo_host PUBLIC bcrypt)
endif()

if (TGO_WITH_RT64)
    target_sources(tgo_host PRIVATE src/renderer_rt64.cpp src/launcher.cpp src/settings_ui.cpp src/game_menu.cpp src/texture_pack/extract.cpp src/texture_pack/build_pack.cpp
        external/RT64/src/contrib/imgui/backends/imgui_impl_sdlrenderer2.cpp)
    if (MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # SDL_endian.h (SDL 2.26) definit _m_prefetch, builtin pour clang recent, sauf si <intrin.h> est deja inclus.
        # Tout fichier qui inclut SDL.h (directement ou via platform_sdl.hpp / input_bindings.hpp).
        target_compile_options(tgo_host PRIVATE /FIintrin.h)
    endif()
    target_compile_definitions(tgo_host PUBLIC TGO_HAS_RT64=1)
    # rt64 declare ses chemins d'inclusion au niveau du dossier (include_directories),
    # pas sur la cible : on les reprend ici.
    set(RT64_DIR "${CMAKE_SOURCE_DIR}/external/RT64")
    target_include_directories(tgo_host PRIVATE
        "${RT64_DIR}/src"
        "${RT64_DIR}/src/contrib"
        "${RT64_DIR}/src/contrib/plume"
        "${RT64_DIR}/src/contrib/imgui"
        "${RT64_DIR}/src/contrib/hlslpp/include"
        "${RT64_DIR}/src/contrib/dxc/inc"
        "${RT64_DIR}/src/contrib/nativefiledialog-extended/src/include"
        "${CMAKE_BINARY_DIR}/src"
    )
    target_compile_definitions(tgo_host PRIVATE HLSL_CPU FFX_GCC IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(tgo_host PUBLIC rt64)
else()
    target_compile_definitions(tgo_host PUBLIC TGO_HAS_RT64=0)
endif()

# ---------------------------------------------------------------------------
# Fabrication du pack de textures IA (portage de tools/textures/make_pack.py) :
# dans le jeu (launcher) et en ligne de commande (tgo_make_pack).
# ---------------------------------------------------------------------------
add_library(tgo_make_pack_deps INTERFACE)
target_include_directories(tgo_make_pack_deps INTERFACE
    "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/stb"
    "${CMAKE_SOURCE_DIR}/external/N64ModernRuntime/thirdparty")   # json/json.hpp
target_link_libraries(tgo_make_pack_deps INTERFACE miniz)
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # Arrondis identiques a Pillow (Image.blend) : pas de fusion multiplication-addition.
    set_source_files_properties(src/texture_pack/make_pack.cpp PROPERTIES COMPILE_OPTIONS
        "$<IF:$<BOOL:${MSVC}>,/clang:-ffp-contract=off,-ffp-contract=off>")
endif()
target_sources(tgo_host PRIVATE src/texture_pack/make_pack.cpp)
target_link_libraries(tgo_host PRIVATE tgo_make_pack_deps)

add_executable(tgo_make_pack src/texture_pack/make_pack_main.cpp src/texture_pack/make_pack.cpp)
target_link_libraries(tgo_make_pack PRIVATE tgo_make_pack_deps)
set_target_properties(tgo_make_pack PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# Real-ESRGAN (hors depot, jamais telecharge) : copie dans bin/realesrgan/ s'il est present a cote du depot.
set(TGO_REALESRGAN_DIR "${CMAKE_SOURCE_DIR}/../tools/realesrgan-ncnn-vulkan/extracted" CACHE PATH
    "Dossier de realesrgan-ncnn-vulkan.exe (et models/)")
if (EXISTS "${TGO_REALESRGAN_DIR}/realesrgan-ncnn-vulkan.exe")
    file(GLOB tgo_realesrgan_files CONFIGURE_DEPENDS
        "${TGO_REALESRGAN_DIR}/realesrgan-ncnn-vulkan.exe" "${TGO_REALESRGAN_DIR}/*.dll")
    file(GLOB tgo_realesrgan_models CONFIGURE_DEPENDS "${TGO_REALESRGAN_DIR}/models/*")
    set(tgo_realesrgan_stamp "${CMAKE_BINARY_DIR}/bin/realesrgan/.copied")
    add_custom_command(OUTPUT "${tgo_realesrgan_stamp}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/bin/realesrgan/models"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${tgo_realesrgan_files} "${CMAKE_BINARY_DIR}/bin/realesrgan"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${tgo_realesrgan_models} "${CMAKE_BINARY_DIR}/bin/realesrgan/models"
        COMMAND ${CMAKE_COMMAND} -E touch "${tgo_realesrgan_stamp}"
        DEPENDS ${tgo_realesrgan_files} ${tgo_realesrgan_models}
        VERBATIM)
    add_custom_target(tgo_realesrgan ALL DEPENDS "${tgo_realesrgan_stamp}")
    add_dependencies(tgo_make_pack tgo_realesrgan)
endif()

# Executable unique : code recompile et description de chaque version, registre (src/versions/versions.cpp).
add_executable(tgo_game src/versions/versions.cpp)
set(version_list "")
foreach(ver IN LISTS TGO_VERSIONS)
    # Bibliotheque objet : dossier du C genere et prefix.h propres a la version.
    set(gen_dir "${CMAKE_SOURCE_DIR}/recomp/versions/${ver}/generated")
    add_library(tgo_version_${ver} OBJECT "src/versions/${ver}/version_${ver}.cpp")
    add_dependencies(tgo_version_${ver} tgo_prefix_${ver})
    target_include_directories(tgo_version_${ver} PRIVATE "${gen_dir}")
    if (MSVC)
        target_compile_options(tgo_version_${ver} PRIVATE "/FI${gen_dir}/prefix.h")
    else()
        target_compile_options(tgo_version_${ver} PRIVATE "SHELL:-include \"${gen_dir}/prefix.h\"")
    endif()
    target_link_libraries(tgo_version_${ver} PRIVATE tgo_host)
    target_link_libraries(tgo_game PRIVATE tgo_version_${ver} tgo_recomp_${ver})
    string(APPEND version_list " V(${ver})")
endforeach()
target_compile_definitions(tgo_game PRIVATE "TGO_VERSION_LIST=${version_list}")
target_link_libraries(tgo_game PRIVATE tgo_host)
if (TGO_ULTRAMODERN_THREADQUEUE_FIX)
    # Objet de l'executable (et non de tgo_host) : il doit passer avant
    # ultramodern.lib pour que threadqueue.obj ne soit jamais tire.
    target_sources(tgo_game PRIVATE src/runtime_fixes/thread_queue.cpp)
endif()
if (WIN32)
    # Application fenetree : pas de console noire au double-clic ; main() reste le point d'entree.
    target_link_options(tgo_game PRIVATE "/SUBSYSTEM:WINDOWS" "/ENTRY:mainCRTStartup")
endif()
set_target_properties(tgo_game PROPERTIES
    OUTPUT_NAME "TopGearOverdriveRecomp"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# DLL a cote de l'executable : SDL2 (+ dxcompiler/dxil pour RT64 sous D3D12).
set(dlls "${TGO_SDL2_DIR}/lib/x64/SDL2.dll")
if (TGO_WITH_RT64)
    list(APPEND dlls
        "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/dxc/bin/x64/dxcompiler.dll"
        "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/dxc/bin/x64/dxil.dll")
endif()
add_custom_command(TARGET tgo_game POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${dlls} "$<TARGET_FILE_DIR:tgo_game>"
    VERBATIM)
