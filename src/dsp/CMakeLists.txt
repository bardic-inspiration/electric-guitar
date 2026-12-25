include(${PROJECT_SOURCE_DIR}/cmake/GenerateRegistry.cmake)

file(GLOB GX_MODULE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/modules/*.cpp)
list(SORT GX_MODULE_SOURCES)
gx_generate_registry(${CMAKE_CURRENT_BINARY_DIR}/registry.gen.cpp ${GX_MODULE_SOURCES})

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/patches/factory.json)
gx_embed_text(${PROJECT_SOURCE_DIR}/patches/factory.json ${CMAKE_CURRENT_BINARY_DIR}/factory.gen.cpp factoryPatchesJson)

add_library(gx_dsp STATIC
  param.cpp
  engine.cpp
  json.cpp
  patches.cpp
  tuner.cpp
  notes.cpp
  chords.cpp
  key.cpp
  listener.cpp
  log.cpp
  analysis.cpp
  offline.cpp
  recorder.cpp
  band/patterns.cpp
  band/kits.cpp
  ${GX_MODULE_SOURCES}
  ${CMAKE_CURRENT_BINARY_DIR}/registry.gen.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/factory.gen.cpp)
target_include_directories(gx_dsp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gx_dsp PRIVATE gx_flags)
find_package(Threads REQUIRED)
target_link_libraries(gx_dsp PUBLIC Threads::Threads)
