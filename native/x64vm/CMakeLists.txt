add_library(x64vm SHARED
  vm/vm_config.cpp
  vm/vm_runtime.cpp
  vm/qmp_client.cpp
  vm/storage.cpp
  render/frame_sink.cpp
  platform/platform.cpp
  jni/x64vm_jni.cpp
)
target_include_directories(x64vm PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(x64vm PRIVATE -Wall -Wextra -Wno-unused-parameter)
find_package(Threads REQUIRED)
target_link_libraries(x64vm PRIVATE Threads::Threads)
if(ANDROID)
  target_link_libraries(x64vm PRIVATE log)
endif()
