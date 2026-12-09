cmake_minimum_required(VERSION 3.10)
cmake_policy(VERSION 3.10)

project(linux_ws_server)

set(TARGET_NAME ${PROJECT_NAME})
set(CMAKE_CXX_STANDARD 14)

find_package(PkgConfig REQUIRED)
find_package(d211adasweb)


include_directories(
    ${d211adasweb_INCLUDE_DIR}
)

link_directories (
    /usr/local/lib
)

add_executable(${TARGET_NAME} main.cc)

target_link_libraries(${TARGET_NAME}
    libd211adasweb-cpp.so
    libd211adasweb.so
)
