# WiiRecomp: tvOS-App (Dolphin-Kern + vorübersetzter Code + UIKit-Frontend)
add_executable(wiirecomp-tvos
  main.mm
  Miis.mm
  MiiBild.cpp
  Host.cpp
)
target_compile_options(wiirecomp-tvos PRIVATE -fobjc-arc)
set_target_properties(wiirecomp-tvos PROPERTIES OUTPUT_NAME WeeComp)
target_link_libraries(wiirecomp-tvos PRIVATE
  core
  uicommon
  "-framework UIKit"
  "-framework QuartzCore"
  "-framework CoreGraphics"
  "-framework Metal"
  "-framework GameController"
  "-framework AVFoundation"
  "-framework AudioToolbox"
  "-framework CoreAudio"
  "-framework CoreFoundation"
  "-framework Foundation"
)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # Lenken durch Neigen (Touch-Steuerung auf dem iPhone)
  target_link_libraries(wiirecomp-tvos PRIVATE "-framework CoreMotion")
endif()
if(NOT WIIRECOMP_GEN_DIR)
  # ohne erzeugten Code: Tabelle darf fehlen (AOT aus)
  target_link_options(wiirecomp-tvos PRIVATE "-Wl,-U,_wiirecomp_table")
endif()

if(WIIRECOMP_GEN_DIR)
  file(GLOB WIIRECOMP_GEN_SOURCES CONFIGURE_DEPENDS "${WIIRECOMP_GEN_DIR}/*.cpp")
  target_sources(wiirecomp-tvos PRIVATE ${WIIRECOMP_GEN_SOURCES})
  set_source_files_properties(${WIIRECOMP_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-w")
endif()
