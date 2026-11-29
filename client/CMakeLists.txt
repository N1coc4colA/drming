cmake_minimum_required(VERSION 3.16)

project(drming_client VERSION 0.1 LANGUAGES CXX)


set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)

add_compile_options(
    -fno-sanitize-recover=all
    -fno-omit-frame-pointer
    -g
    -O1
    -Wall -Wextra -Wpedantic
    -Wconversion -Wshadow -Wformat=2
    -Werror=format-security
    -Wnull-dereference
    -Warray-bounds
    -Wvla
    -fstack-protector-strong
    -fstack-clash-protection
    -D_FORTIFY_SOURCE=3
    -g -O0
)
add_link_options(
    -Wl,-z,relro
    -Wl,-z,now
    -Wl,-z,noexecstack
    -g -O0
)

option(ANDROID_MULTI_MODE "Build for all supported Android architectures." ON)
if (ANDROID_MULTI_MODE)
    set(QT_ANDROID_BUILD_ALL_ABIS "TRUE")
endif()

if (NOT ANDROID_OPENSSL_DIR)
    set(ANDROID_OPENSSL_DIR "$ENV{HOME}/Android/Sdk/android_openssl/ssl_3/")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Network Widgets)

add_subdirectory(
    ${CMAKE_CURRENT_SOURCE_DIR}/../submodules/ctrack
    ${CMAKE_CURRENT_BINARY_DIR}/ctrack
)

add_subdirectory(
    ${CMAKE_CURRENT_SOURCE_DIR}/../submodules/qt-aes
    ${CMAKE_CURRENT_BINARY_DIR}/qt-aes
)

# ---- Core library ------------------------------------------------------------
set(DRMING_CLIENT_CORE_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/../net/certificatesupport.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../net/parser.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../net/telemetry.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../net/udp.h
    ../settings.h
    ../helpers.h

    application.h application.cpp
    fileprovider.h fileprovider.cpp
    imagedecoder.h imagedecoder.cpp
    mdns.h mdns.cpp
    networklink.h networklink.cpp
    networkstatus.h networkstatus.cpp
    palette.h palette.cpp
    screenbrightness.h screenbrightness.cpp

    models/filesmodel.h
    models/filesmodel.cpp
    models/servicesmodel.h
    models/servicesmodel.cpp
)

if (ANDROID)
    file(GLOB_RECURSE PROJECT_PLATFORM_SOURCES ${PROJECT_SOURCE_DIR}/platform/android/*.cpp)
    file(GLOB_RECURSE PROJECT_PLATFORM_HEADERS ${PROJECT_SOURCE_DIR}/platform/android/*.h)
else()
    file(GLOB_RECURSE PROJECT_PLATFORM_SOURCES ${PROJECT_SOURCE_DIR}/platform/linux/*.cpp)
    file(GLOB_RECURSE PROJECT_PLATFORM_HEADERS ${PROJECT_SOURCE_DIR}/platform/linux/*.h)

     find_package(PkgConfig REQUIRED)
     pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
         libavformat
         libavcodec
         libavutil
         libswscale
         libavformat
     )

     set(CMAKE_FIND_LIBRARY_SUFFIXES .a ${CMAKE_FIND_LIBRARY_SUFFIXES})
endif()


qt_standard_project_setup(REQUIRES 6.10)

add_library(
drming_client_core
    STATIC
        ${DRMING_CLIENT_CORE_SOURCES}
        ${PROJECT_PLATFORM_HEADERS}
        ${PROJECT_PLATFORM_SOURCES}
)

target_include_directories(
drming_client_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(
drming_client_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Widgets
        QtAES::QtAES
        ctrack
)

if (ANDROID)
    target_link_libraries(
    drming_client_core
        PRIVATE
            mediandk
            EGL
            GLESv3
            android
    )
else()
    target_link_libraries(
    drming_client_core
        PRIVATE
            PkgConfig::FFMPEG
    )
endif()

target_compile_definitions(
drming_client_core
    PRIVATE
        QT_NO_SIGNALS_SLOTS_KEYWORDS
        QT_NO_EMIT
)

# ---- Executable --------------------------------------------------------------
qt_add_executable(
drming_client
    main.cpp
)
target_link_libraries(
drming_client
    PRIVATE
        drming_client_core
        ctrack
)

set_source_files_properties(
    qml/GlobalVars.qml

    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(drming_client
    URI drming
    QML_FILES
        qml/Main.qml
        qml/GlobalVars.qml

        qml/HomePage.qml
        qml/CertificatesPages.qml
        qml/KeysPage.qml
        qml/ServicesPage.qml
        qml/StreamPage.qml

        qml/ServicesList.qml
        qml/ServiceSelector.qml

        qml/InformationDialog.qml
        qml/LoginDialog.qml

        qml/EasyComboBox.qml
        qml/EasyButton.qml
        qml/NewButton.qml
        qml/SearchBar.qml
        qml/SideSlider.qml

        qml/HeaderBar.qml
        qml/EasyDialog.qml
        qml/EasyListView.qml
        qml/EasyPage.qml
        qml/StandardPage.qml

        qml/TapAnimation.qml

    RESOURCES
        assets.qrc
)

set_target_properties(
drming_client
    PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android
        QT_ANDROID_VERSION_CODE 1
        QT_ANDROID_VERSION_NAME "1.0"
        QT_ANDROID_MIN_SDK_VERSION 34
        QT_ANDROID_TARGET_SDK_VERSION 36
)

target_compile_definitions(
drming_client
    PRIVATE
        QT_NO_SIGNALS_SLOTS_KEYWORDS
        QT_NO_EMIT
)

if(ANDROID)
    set_target_properties(
    drming_client
        PROPERTIES
            QT_ANDROID_EXTRA_LIBS "${ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libcrypto_3.so;${ANDROID_OPENSSL_DIR}/${CMAKE_ANDROID_ARCH_ABI}/libssl_3.so"
    )
endif()


if (NOT ANDROID)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(AVAHI REQUIRED avahi-client)

    target_link_libraries(drming_client PRIVATE ${AVAHI_LIBRARIES})
endif()

# ---- Tests -------------------------------------------------------------------
if (NOT ANDROID)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(
            ${CMAKE_CURRENT_SOURCE_DIR}/tests
            ${CMAKE_CURRENT_BINARY_DIR}/tests
        )
    endif()
endif()
