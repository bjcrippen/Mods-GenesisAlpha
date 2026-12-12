cmake_minimum_required(VERSION 3.16)
project(GenesisAlphaMod LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(GenesisAlphaMod
  src/DirectLink.cpp
  src/SteamDiscovery.cpp
  src/SessionController.cpp
  src/main.cpp
)

target_include_directories(GenesisAlphaMod PRIVATE src)
target_compile_definitions(GenesisAlphaMod PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
  _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(GenesisAlphaMod PRIVATE ws2_32)

add_custom_command(TARGET GenesisAlphaMod POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_SOURCE_DIR}/steam_appid.txt"
    "$<TARGET_FILE_DIR:GenesisAlphaMod>/steam_appid.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_SOURCE_DIR}/config"
    "$<TARGET_FILE_DIR:GenesisAlphaMod>/config"
)
