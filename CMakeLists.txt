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
#   tgo_<ver>                          executable (une version par executable :
#                                      les symboles func_XXXXXXXX des differentes
#                                      versions ne peuvent pas cohabiter).
#   src/versions/<ver>/                description de la version (hash, overlays)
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

set(TGO_VERSIONS "eu" CACHE STRING "Versions du jeu a construire (liste ; ex. eu;us)")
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
    set(target tgo_recomp_${ver})
    add_library(${target} STATIC ${gen_c} "${gen_dir}/lookup.cpp")
    target_include_directories(${target} PUBLIC
        "${gen_dir}"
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
# J3/J4 : code hote commun + un executable par version
# ---------------------------------------------------------------------------
add_library(tgo_host STATIC
    src/graphics_settings.cpp
    src/main.cpp
    src/platform_sdl.cpp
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
    target_sources(tgo_host PRIVATE src/renderer_rt64.cpp)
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

function(tgo_add_executable ver)
    set(target tgo_${ver})
    add_executable(${target} "${CMAKE_SOURCE_DIR}/src/versions/${ver}/version_${ver}.cpp")
    if (TGO_ULTRAMODERN_THREADQUEUE_FIX)
        # Objet de l'executable (et non de tgo_host) : il doit passer avant
        # ultramodern.lib pour que threadqueue.obj ne soit jamais tire.
        target_sources(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src/runtime_fixes/thread_queue.cpp")
    endif()
    target_link_libraries(${target} PRIVATE tgo_host tgo_recomp_${ver})
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    # DLL a cote de l'executable : SDL2 (+ dxcompiler/dxil pour RT64 sous D3D12).
    set(dlls "${TGO_SDL2_DIR}/lib/x64/SDL2.dll")
    if (TGO_WITH_RT64)
        list(APPEND dlls
            "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/dxc/bin/x64/dxcompiler.dll"
            "${CMAKE_SOURCE_DIR}/external/RT64/src/contrib/dxc/bin/x64/dxil.dll")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${dlls} "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
endfunction()

foreach(ver IN LISTS TGO_VERSIONS)
    tgo_add_executable(${ver})
endforeach()
