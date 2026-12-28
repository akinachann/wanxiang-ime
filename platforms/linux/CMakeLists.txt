cmake_minimum_required(VERSION 3.25)
project(fcitx5-wanxiang LANGUAGES C CXX)

include(GNUInstallDirs)
find_package(Fcitx5Core 5.1.12 CONFIG REQUIRED)
find_package(Fcitx5Module REQUIRED COMPONENTS DBus Notifications)
find_package(Gettext REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(LibXml2 REQUIRED)
pkg_check_modules(WX_CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(WX_SECRET REQUIRED IMPORTED_TARGET libsecret-1)
find_package(yaml-cpp CONFIG REQUIRED)
set(WANXIANG_REPOSITORY "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "Wanxiang frontend sources")
set(desktop "${WANXIANG_REPOSITORY}/shared/desktop")
set(common_headers "${WANXIANG_REPOSITORY}/platforms/windows/include")
find_package(Qt6 REQUIRED COMPONENTS Widgets DBus Svg Concurrent)

set(WANXIANG_VERSION "" CACHE STRING "Wanxiang front-end version")
set(WANXIANG_PACKAGE_RELEASE "1" CACHE STRING "Linux package revision")
if(NOT WANXIANG_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
    message(FATAL_ERROR "Set WANXIANG_VERSION to the version from version.txt")
endif()
set(WANXIANG_FCITX_RIME_SOURCE "" CACHE PATH "Patched fcitx5-rime source")
set(WANXIANG_EVO_SOURCE "" CACHE PATH "EVO source with its Lua and Octagram plugins")
set(WANXIANG_SCHEME_SOURCE "" CACHE PATH "Wanxiang EVO scheme source")
set(WANXIANG_ICON "" CACHE FILEPATH "Wanxiang icon")

if(NOT EXISTS "${WANXIANG_FCITX_RIME_SOURCE}/src/rimeengine.cpp"
   OR NOT EXISTS "${WANXIANG_EVO_SOURCE}/plugins/lua/CMakeLists.txt"
   OR NOT EXISTS "${WANXIANG_EVO_SOURCE}/plugins/octagram/CMakeLists.txt"
   OR NOT EXISTS "${WANXIANG_SCHEME_SOURCE}/default.yaml"
   OR NOT EXISTS "${WANXIANG_ICON}")
    message(FATAL_ERROR "Set the patched adapter, EVO with plugins, scheme and icon paths")
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_STATIC OFF)
set(BUILD_TEST OFF)
set(BUILD_MERGED_PLUGINS ON)
set(ENABLE_EXTERNAL_PLUGINS OFF)
set(ENV{RIME_PLUGINS} "lua octagram")
add_subdirectory("${WANXIANG_EVO_SOURCE}" evo EXCLUDE_FROM_ALL)

set(adapter "${WANXIANG_FCITX_RIME_SOURCE}/src")
add_fcitx5_addon(wanxiang-ime
    "${adapter}/rimeaction.cpp"
    "${adapter}/rimecandidate.cpp"
    "${adapter}/rimeengine.cpp"
    "${adapter}/rimefactory.cpp"
    "${adapter}/rimeservice.cpp"
    "${adapter}/rimesession.cpp"
    "${adapter}/rimestate.cpp"
    "${desktop}/resources.cpp"
    "${desktop}/schedule.cpp"
    wanxiang-management.cpp
    wanxiang-runtime-settings.cpp)
target_compile_features(wanxiang-ime PRIVATE cxx_std_20)
target_include_directories(wanxiang-ime PRIVATE "${WANXIANG_EVO_SOURCE}/src"
    "${CMAKE_CURRENT_BINARY_DIR}/evo/src" "${adapter}" "${desktop}" "${common_headers}")
target_compile_definitions(wanxiang-ime PRIVATE
    FCITX_GETTEXT_DOMAIN="fcitx5-wanxiang"
    FCITX_INSTALL_LOCALEDIR="${FCITX_INSTALL_LOCALEDIR}"
    FCITX_RIME_VERSION="${WANXIANG_VERSION}")
# The older packages use the Fcitx ABI provided by their distribution.
set(WANXIANG_FCITX_RUNTIME_VERSION "${Fcitx5Core_VERSION}")
if(Fcitx5Core_VERSION VERSION_GREATER_EQUAL "5.1.22")
    set(WANXIANG_FCITX_RUNTIME_VERSION "5.1.22")
    target_compile_definitions(wanxiang-ime PRIVATE WANXIANG_HAVE_FCITX_XKB_STATE_MASK)
endif()
target_link_libraries(wanxiang-ime PRIVATE Fcitx5::Core Fcitx5::Config
    Fcitx5::Module::DBus Fcitx5::Module::Notifications Threads::Threads rime-static)
# Keep the embedded Rime API and engine globals local to this addon.
set_target_properties(wanxiang-ime PROPERTIES
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_link_options(wanxiang-ime PRIVATE "LINKER:--exclude-libs,ALL")

add_executable(wanxiang-settings wanxiang-settings.cpp wanxiang-secrets.cpp
    "${desktop}/webdav.cpp" "${desktop}/schedule.cpp" "${desktop}/model_download.cpp")
target_include_directories(wanxiang-settings PRIVATE "${desktop}" "${common_headers}")
target_link_libraries(wanxiang-settings PRIVATE PkgConfig::WX_CURL PkgConfig::WX_SECRET
    LibXml2::LibXml2 yaml-cpp)
target_compile_features(wanxiang-settings PRIVATE cxx_std_20)
target_link_libraries(wanxiang-settings PRIVATE Qt6::Widgets Qt6::DBus Qt6::Svg Qt6::Concurrent)
set_source_files_properties("${WANXIANG_ICON}" PROPERTIES QT_RESOURCE_ALIAS wanxiang.svg)
qt_add_resources(wanxiang-settings settings_theme PREFIX "/settings"
    FILES "${WANXIANG_ICON}" wanxiang-settings.qss)
set_target_properties(wanxiang-settings PROPERTIES AUTOMOC ON)
install(TARGETS wanxiang-settings RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
configure_file(org.wanxiang.IME.Settings.desktop org.wanxiang.IME.Settings.desktop COPYONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/org.wanxiang.IME.Settings.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")

set(shared_data "${CMAKE_INSTALL_DATADIR}/wanxiang-ime/rime-data")
file(GLOB scheme_configs CONFIGURE_DEPENDS
    "${WANXIANG_SCHEME_SOURCE}/wanxiang*.yaml"
    "${WANXIANG_SCHEME_SOURCE}/default.yaml"
    "${WANXIANG_SCHEME_SOURCE}/aux_code.yaml"
    "${WANXIANG_SCHEME_SOURCE}/custom_phrase.dict.yaml")
list(FILTER scheme_configs EXCLUDE REGEX "[.]custom[.]yaml$")
# Desktop ships Chinese and English. User-installed schemas remain discoverable.
list(FILTER scheme_configs EXCLUDE REGEX "/wanxiang_(9|14|17|18)key[.]schema[.]yaml$")
foreach(schema IN ITEMS wanxiang wanxiang_english)
    if(NOT "${WANXIANG_SCHEME_SOURCE}/${schema}.schema.yaml" IN_LIST scheme_configs)
        message(FATAL_ERROR "Missing desktop scheme: ${schema}")
    endif()
endforeach()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(WANXIANG_DESKTOP_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/tools/desktop_scheme.py"
    CACHE FILEPATH "Prepare desktop scheme resources")
set(english_source "${WANXIANG_SCHEME_SOURCE}/wanxiang_english.schema.yaml")
set(english_desktop "${CMAKE_CURRENT_BINARY_DIR}/wanxiang_english.schema.yaml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${english_source}" "${WANXIANG_DESKTOP_TOOL}")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${WANXIANG_DESKTOP_TOOL}"
    "${english_source}" "${english_desktop}" COMMAND_ERROR_IS_FATAL ANY)
list(REMOVE_ITEM scheme_configs "${english_source}")
install(FILES "${english_desktop}" ${scheme_configs} "${WANXIANG_FCITX_RIME_SOURCE}/data/fcitx5.yaml"
    DESTINATION "${shared_data}")
install(DIRECTORY
    "${WANXIANG_SCHEME_SOURCE}/data" "${WANXIANG_SCHEME_SOURCE}/dicts"
    "${WANXIANG_SCHEME_SOURCE}/lua"
    DESTINATION "${shared_data}"
    FILES_MATCHING PATTERN "*.yaml" PATTERN "*.txt" PATTERN "*.lua"
    PATTERN "*.json" PATTERN "charset.reverse.bin" PATTERN "*.custom.yaml" EXCLUDE)

configure_file(wanxiang-ime-addon.conf.in wanxiang-ime-addon.conf @ONLY)
configure_file(wanxiang-ime.conf wanxiang-ime.conf COPYONLY)
install(TARGETS wanxiang-ime LIBRARY DESTINATION "${FCITX_INSTALL_ADDONDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wanxiang-ime-addon.conf"
    DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon" RENAME wanxiang-ime.conf)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wanxiang-ime.conf"
    DESTINATION "${FCITX_INSTALL_PKGDATADIR}/inputmethod")

set(icons "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
install(FILES "${WANXIANG_ICON}" DESTINATION "${icons}" RENAME wanxiang-ime.svg)
foreach(icon IN ITEMS deploy sync disable)
    install(FILES "${WANXIANG_FCITX_RIME_SOURCE}/data/scalable/apps/org.fcitx.Fcitx5.fcitx_rime_${icon}.svg"
        DESTINATION "${icons}" RENAME "wanxiang-ime-${icon}.svg")
endforeach()

# Keep the Windows glyphs and let the desktop color their transparent SVGs.
foreach(mode IN ITEMS zh en en-upper)
    set(status_icon "wanxiang-ime-${mode}-symbolic.svg")
    configure_file("${status_icon}" "${status_icon}" COPYONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${status_icon}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/status")
endforeach()

file(GLOB translations CONFIGURE_DEPENDS "${WANXIANG_FCITX_RIME_SOURCE}/po/*.po")
set(catalogs)
set(locales)
foreach(po IN LISTS translations)
    get_filename_component(locale "${po}" NAME_WE)
    list(APPEND locales "${locale}")
    set(catalog "${CMAKE_CURRENT_BINARY_DIR}/fcitx5-wanxiang-${locale}.mo")
    add_custom_command(OUTPUT "${catalog}" COMMAND "${GETTEXT_MSGFMT_EXECUTABLE}"
        -o "${catalog}" "${po}" DEPENDS "${po}" VERBATIM)
    list(APPEND catalogs "${catalog}")
    install(FILES "${catalog}" DESTINATION "${FCITX_INSTALL_LOCALEDIR}/${locale}/LC_MESSAGES"
        RENAME fcitx5-wanxiang.mo)
endforeach()
add_custom_target(wanxiang-translations ALL DEPENDS ${catalogs})

set(licenses "${CMAKE_INSTALL_DATADIR}/licenses/fcitx5-wanxiang")
install(FILES "${WANXIANG_FCITX_RIME_SOURCE}/LICENSES/LGPL-2.1-or-later.txt"
    DESTINATION "${licenses}" RENAME fcitx5-rime)
install(FILES "${WANXIANG_EVO_SOURCE}/LICENSE"
    DESTINATION "${licenses}" RENAME librime-evo)
install(FILES "${WANXIANG_EVO_SOURCE}/plugins/lua/LICENSE"
    DESTINATION "${licenses}" RENAME librime-evo-lua)
install(FILES "${WANXIANG_EVO_SOURCE}/plugins/octagram/LICENSE"
    DESTINATION "${licenses}" RENAME librime-evo-octagram)
install(FILES "${WANXIANG_EVO_SOURCE}/plugins/lua/thirdparty/luajit/COPYRIGHT"
    DESTINATION "${licenses}" RENAME LuaJIT)
install(FILES "${WANXIANG_SCHEME_SOURCE}/README.md"
    DESTINATION "${licenses}" RENAME wanxiang-scheme)

include(packaging.cmake)
