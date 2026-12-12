add_executable(wiirecomp-gen
  wiirecomp-gen.cpp
  Emit.cpp
  Emit.h
  Native.cpp
)
target_link_libraries(wiirecomp-gen PRIVATE core fmt::fmt)
target_compile_definitions(wiirecomp-gen PRIVATE WIIRECOMP_INLINE_NAMEN="${CMAKE_SOURCE_DIR}/Source/Core/Core/WiiRecomp/InterpInline.namen")
