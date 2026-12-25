add_executable(gx_tests main.cpp test_core.cpp test_modules.cpp test_engine.cpp test_recorder.cpp test_band.cpp test_listen.cpp test_patches.cpp test_parity.cpp)
target_link_libraries(gx_tests PRIVATE gx_dsp gx_flags)
target_compile_definitions(gx_tests PRIVATE GX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# One ctest entry per group, so a failure names the area.
foreach(group core modules engine recorder band listen patches parity)
  add_test(NAME ${group} COMMAND gx_tests ${group}.)
endforeach()
