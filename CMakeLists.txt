cmake_minimum_required(VERSION 3.16)
project(BonDriver_ONESEG LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# MSVC ビルド時は CRT を静的リンク（/MT）し、VC++ 再頒布可能パッケージ不要にする
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# メーカー共通ライブラリ: I-O DATA SEGCLIP（DES 鍵導出・TS 復号）
add_library(iodata_segclip STATIC
    src/vendors/IoDataSegclip.cpp
)
target_include_directories(iodata_segclip PUBLIC src)

add_library(oneseg_core STATIC
    src/SianoProtocol.cpp
)
target_include_directories(oneseg_core PUBLIC src include)
target_link_libraries(oneseg_core PUBLIC iodata_segclip)

if(WIN32)
    add_library(BonDriver_ONESEG SHARED
        src/WinUsbDevice.cpp
        src/SianoDevice.cpp
        src/devices/GvSc200Device.cpp
        src/devices/GvSc400Device.cpp
        src/BonDriver.cpp
        src/DllMain.cpp
        src/BonDriver_ONESEG.def
    )
    target_link_libraries(BonDriver_ONESEG PRIVATE oneseg_core winusb setupapi)
    target_compile_definitions(BonDriver_ONESEG PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    set_target_properties(BonDriver_ONESEG PROPERTIES
        PREFIX ""
        OUTPUT_NAME "BonDriver_ONESEG"
    )
    if(MINGW)
        target_link_options(BonDriver_ONESEG PRIVATE
            -static
            -static-libgcc
            -static-libstdc++
        )
    endif()

    add_executable(bon_test tests/bon_test.cpp)
    target_include_directories(bon_test PRIVATE include)
    target_compile_definitions(bon_test PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    if(MINGW)
        target_link_options(bon_test PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

include(CTest)
if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE oneseg_core)
    add_test(NAME test_core COMMAND test_core)
endif()
