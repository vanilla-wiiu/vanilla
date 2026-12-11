cmake_minimum_required(VERSION 3.22)

set(_sdl_lib SDL2::SDL2)
set(_vanilla_gui_libs "")
set(_ffmpeg_components avformat avcodec avutil swscale)

if (LINUX)
    option(VANILLA_BUILD_USE_VAAPI "Enable VAAPI hardware decoding" ON)
endif()

function(compile_ffmpeg _target_name _system_name _system_processor)
	set(FFMPEG_PREFIX_DIR "${CMAKE_CURRENT_BINARY_DIR}/FFmpeg-${_system_name}-${_system_processor}")
    set(FFMPEG_INSTALL_DIR "${FFMPEG_PREFIX_DIR}/install")
    set(FFMPEG_CFLAGS "${CMAKE_C_FLAGS}")
    set(FFMPEG_LDFLAGS "${CMAKE_C_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}")
    set(FFMPEG_ENV "")
    set(FFMPEG_DEPS "")
    set(FFMPEG_CONFIGURE_ARGS
        --enable-gpl
        --disable-all
        --enable-static
        --prefix=${FFMPEG_INSTALL_DIR}
        --enable-muxer=mp4
        --enable-muxer=image2
        --enable-decoder=h264
        --enable-encoder=png
        --enable-avformat
        --enable-avcodec
        --enable-avutil
        --enable-swscale
        --enable-parser=h264
        --enable-bsf=h264_mp4toannexb
        --enable-bsf=h264_redundant_pps
        --enable-bsf=h264_metadata
        --disable-vdpau # We have no pathway to display for VDPAU at this time
    )

    # Add hardware accelerators
    if(LINUX)
        ExternalProject_Add(nvcodec_headers
            GIT_REPOSITORY https://github.com/FFmpeg/nv-codec-headers.git
            GIT_TAG        master
            UPDATE_DISCONNECTED 1

            CONFIGURE_COMMAND ""
            BUILD_COMMAND     $(MAKE)
            INSTALL_COMMAND   $(MAKE) PREFIX=${FFMPEG_INSTALL_DIR} install

            BUILD_IN_SOURCE 1
        )
        list(APPEND FFMPEG_DEPS nvcodec_headers)
        set(FFMPEG_PKG_CONFIG_PATH "${FFMPEG_INSTALL_DIR}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
        if (VANILLA_BUILD_USE_VAAPI)
            list(APPEND FFMPEG_DEPS vanilla_libva)
            set(FFMPEG_PKG_CONFIG_PATH "${VAAPI_INSTALL_DIR}/lib/pkgconfig:${FFMPEG_PKG_CONFIG_PATH}")
            set(_vaapi_extra_libs "-ldrm")
            foreach (_dl_lib IN LISTS CMAKE_DL_LIBS)
                string(APPEND _vaapi_extra_libs " -l${_dl_lib}")
            endforeach()
            list(APPEND FFMPEG_CONFIGURE_ARGS
                --enable-vaapi
                --enable-hwaccel=h264_vaapi
                "--extra-libs=${_vaapi_extra_libs}"
            )
        else()
            list(APPEND FFMPEG_CONFIGURE_ARGS --disable-vaapi)
        endif()
        list(APPEND FFMPEG_ENV "PKG_CONFIG_PATH=${FFMPEG_PKG_CONFIG_PATH}")
        list(APPEND FFMPEG_CONFIGURE_ARGS
            # Allows us to use VAAPI without hard-linking libva-x11 (see #507)
            --disable-xlib

            # Enable NVDEC
            --enable-decoder=h264_cuvid

            # Enable v4l2m2m
            --enable-decoder=h264_v4l2m2m
        )
    endif()

    if(APPLE)
        list(APPEND FFMPEG_CONFIGURE_ARGS
            --enable-videotoolbox
            --enable-hwaccel=h264_videotoolbox
        )
    endif()

    if (NOT "${CMAKE_HOST_SYSTEM_PROCESSOR}" STREQUAL "${_system_processor}"
		OR NOT "${CMAKE_HOST_SYSTEM_NAME}" STREQUAL "${_system_name}")
        set(FFMPEG_TARGET_OS ${_system_name})
        if (MINGW)
            set(FFMPEG_TARGET_OS "mingw32")
            list(APPEND FFMPEG_CONFIGURE_ARGS
                --cross-prefix=${_system_processor}-w64-mingw32-
                --host-cc=${CMAKE_C_COMPILER} # HACK: FFmpeg complains about "lack of C11 support" without this because it can't find "gcc"
            )
        elseif(MSVC)
            set(FFMPEG_TARGET_OS "win32")
        elseif(IOS)
            set(FFMPEG_TARGET_OS "darwin")
            set(_ios_version_flag "-mios-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
            set(FFMPEG_LDFLAGS "${CMAKE_C_FLAGS} -arch ${_system_processor} ${_ios_version_flag} -isysroot ${VANILLA_IOS_SDK_PATH}")
            set(FFMPEG_CFLAGS "${CMAKE_C_FLAGS} -arch ${_system_processor} ${_ios_version_flag} -isysroot ${VANILLA_IOS_SDK_PATH} -w")
            list(APPEND FFMPEG_CONFIGURE_ARGS
                --disable-asm
                --disable-avdevice
                --disable-indevs
                --disable-outdevs
                --nm=${CMAKE_NM}
                --ar=${CMAKE_AR}
                --ranlib=${CMAKE_RANLIB}
                --cc=${CMAKE_C_COMPILER}
                --cxx=${CMAKE_CXX_COMPILER}
                --ld=${CMAKE_C_COMPILER}
                --strip=${CMAKE_STRIP}
                --host-cc=clang
                --host-ld=clang
            )
        elseif(APPLE)
            set(FFMPEG_TARGET_OS "darwin")
			set(FFMPEG_LDFLAGS "${FFMPEG_LDFLAGS} -arch ${_system_processor} -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} -L${CMAKE_OSX_SYSROOT}/usr/lib -lSystem")
			set(FFMPEG_CFLAGS "${FFMPEG_CFLAGS} -arch ${_system_processor} -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET} -w -I${CMAKE_OSX_SYSROOT}/usr/include")
            list(APPEND FFMPEG_CONFIGURE_ARGS
				--disable-asm
				--nm=${CMAKE_NM}
				--ar=${CMAKE_AR}
				--ranlib=${CMAKE_RANLIB}
				--cc=${CMAKE_C_COMPILER}
				--cxx=${CMAKE_CXX_COMPILER}
				--ld=${CMAKE_C_COMPILER}
				--strip=${CMAKE_STRIP}
                --host-cc=${CMAKE_C_COMPILER}
                --host-ld=${CMAKE_C_COMPILER}
            )
        elseif(ANDROID)
            set(FFMPEG_TARGET_OS "android")
			list(APPEND FFMPEG_CONFIGURE_ARGS
				--enable-jni
				--enable-mediacodec
				--enable-decoder=h264_mediacodec
			)

			# Get Android platform version (inexplicably apparently there literally isn't a better way to do this)
            string(REPLACE "-" " " _android_platform_args ${ANDROID_PLATFORM})
			separate_arguments(_android_platform_args)
			list(GET _android_platform_args 1 _android_ver)

			# Construct compiler
			if("${_system_processor}" STREQUAL "aarch64")
				set(_android_ffmpeg_cross_prefix "aarch64-linux-android${_android_ver}-")
			elseif("${_system_processor}" STREQUAL "armv7-a")
				set(_android_ffmpeg_cross_prefix "armv7a-linux-androideabi${_android_ver}-")
			elseif("${_system_processor}" STREQUAL "i686")
				set(_android_ffmpeg_cross_prefix "i686-linux-android${_android_ver}-")
			elseif("${_system_processor}" STREQUAL "x86_64")
				set(_android_ffmpeg_cross_prefix "x86_64-linux-android${_android_ver}-")
			else()
				message(FATAL_ERROR "Don't know how to compile FFmpeg on architecture ${_system_processor}")
			endif()

            list(APPEND FFMPEG_CONFIGURE_ARGS
				--cross-prefix=${_android_ffmpeg_cross_prefix}
				--host-cc=${_android_ffmpeg_cross_prefix}clang
				--host-ld=${_android_ffmpeg_cross_prefix}clang
                --sysroot=${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/sysroot
                --ar=${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/bin/llvm-ar
                --ranlib=${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/bin/llvm-ranlib
                --disable-asm
                --nm=${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/bin/llvm-nm
                --strip=${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/bin/llvm-strip
            )
            list(APPEND FFMPEG_ENV "PATH=$ENV{PATH}:${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-${CMAKE_HOST_SYSTEM_PROCESSOR}/bin:CFLAGS=${CMAKE_C_FLAGS}:LDFLAGS=${CMAKE_SHARED_LINKER_FLAGS}")
        elseif(LINUX)
            set(FFMPEG_TARGET_OS "linux")
            list(APPEND FFMPEG_CONFIGURE_ARGS
                --cc=${CMAKE_C_COMPILER}
                --nm=${CMAKE_NM}
                --ar=${CMAKE_AR}
                --ranlib=${CMAKE_RANLIB}
                --cross-prefix=${_system_processor}-linux-gnu-
                --host-cc=${CMAKE_C_COMPILER}
            )
        endif()
        list(APPEND FFMPEG_CONFIGURE_ARGS
            --enable-cross-compile
            --arch=${_system_processor}
            --target-os=${FFMPEG_TARGET_OS}
        )
    endif()

    set(FFMPEG_FILES "")
    set(FFMPEG_INCLUDE_DIR "${FFMPEG_INSTALL_DIR}/include")
    foreach(_component ${_ffmpeg_components})
        add_library("${_target_name}::${_component}" SHARED IMPORTED)
        if (MSVC)
            set(_component_lib "${FFMPEG_INSTALL_DIR}/bin/${_component}.lib")
        else()
            set(_component_lib "${FFMPEG_INSTALL_DIR}/lib/lib${_component}.a")
        endif()
        set_target_properties("${_target_name}::${_component}" PROPERTIES
            IMPORTED_IMPLIB ${_component_lib}
            IMPORTED_LOCATION ${_component_lib}
        )
        list(APPEND FFMPEG_FILES ${_component_lib})
        add_dependencies("${_target_name}::${_component}" ${_target_name})
    endforeach()

    list(APPEND FFMPEG_FILES ${FFMPEG_INCLUDE_DIR})
    include_directories(${FFMPEG_INCLUDE_DIR})

    list(APPEND FFMPEG_CONFIGURE_ARGS
        --extra-cflags=${FFMPEG_CFLAGS}
        --extra-cxxflags=${FFMPEG_CFLAGS}
        --extra-ldflags=${FFMPEG_LDFLAGS}
    )

    ExternalProject_Add(${_target_name}
        DOWNLOAD_DIR ${CMAKE_CURRENT_BINARY_DIR}
		PREFIX ${FFMPEG_PREFIX_DIR}
        GIT_REPOSITORY https://git.ffmpeg.org/ffmpeg.git
        GIT_TAG n7.1
        DEPENDS ${FFMPEG_DEPS}
        CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env ${FFMPEG_ENV} "../${_target_name}/configure" ${FFMPEG_CONFIGURE_ARGS}
        BUILD_COMMAND ${CMAKE_COMMAND} -E env ${FFMPEG_ENV} make -j${CMAKE_BUILD_PARALLEL_LEVEL}
        UPDATE_COMMAND ""
        BUILD_BYPRODUCTS
            ${FFMPEG_FILES}
    )
endfunction()

if (VANILLA_BUILD_VENDORED)
    # Static build
    if (NOT ANDROID)
        set(BUILD_SHARED_LIBS OFF)

        set(_sdl_lib SDL2::SDL2-static)
    endif()

    # Link zlib for PNG
    if (UNIX)
        list(APPEND _vanilla_gui_libs "z")
    endif()

    include(FetchContent)
    include(ExternalProject)

    if (LINUX AND VANILLA_BUILD_USE_VAAPI)
        find_package(DRM REQUIRED)
        find_program(_libva_make NAMES gmake make REQUIRED)
        set(VAAPI_INSTALL_DIR "${CMAKE_CURRENT_BINARY_DIR}/libva-${CMAKE_SYSTEM_PROCESSOR}/install")

        # Set drivers path to what will be appropriate for the target system
        set(_libva_driver_dirs /usr/lib64/dri /usr/lib/dri)
        if (CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
            list(PREPEND _libva_driver_dirs /usr/lib/x86_64-linux-gnu/dri)
        elseif (CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
            list(PREPEND _libva_driver_dirs /usr/lib/aarch64-linux-gnu/dri)
        endif()
        list(JOIN _libva_driver_dirs ":" _libva_driver_path)

        set(_libva_configure_args
            --prefix=${VAAPI_INSTALL_DIR}
            --libdir=${VAAPI_INSTALL_DIR}/lib
            --sysconfdir=/etc
            --with-drivers-path=${_libva_driver_path}
            --enable-static
            --disable-shared
            --enable-drm
            --disable-x11
            --disable-glx
            --disable-wayland
            --disable-docs
        )
        if (CMAKE_CROSSCOMPILING)
            execute_process(COMMAND ${CMAKE_C_COMPILER} -dumpmachine
                OUTPUT_VARIABLE _libva_host OUTPUT_STRIP_TRAILING_WHITESPACE
                COMMAND_ERROR_IS_FATAL ANY)
            list(APPEND _libva_configure_args --host=${_libva_host})
        endif()
        string(TOUPPER "${CMAKE_BUILD_TYPE}" _libva_build_type)
        set(_libva_cflags "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${_libva_build_type}}")
        if (CMAKE_SYSROOT)
            string(APPEND _libva_cflags " --sysroot=${CMAKE_SYSROOT}")
        endif()

        # Have to use the autotools path because libva's meson build is shared only
        if (POLICY CMP0135)
            cmake_policy(SET CMP0135 NEW)
        endif()
        ExternalProject_Add(vanilla_libva
            URL https://github.com/intel/libva/archive/refs/tags/2.24.1.tar.gz
            URL_HASH SHA256=0b4a3649ee8d683b9cce2ef094df4fb039d276c0cef7e49337c43d3b297b9f42
            PREFIX "${CMAKE_CURRENT_BINARY_DIR}/libva-${CMAKE_SYSTEM_PROCESSOR}"
            CONFIGURE_COMMAND ${CMAKE_COMMAND} -E env
                "CC=${CMAKE_C_COMPILER}" "CFLAGS=${_libva_cflags}"
                "AR=${CMAKE_AR}" "RANLIB=${CMAKE_RANLIB}"
                <SOURCE_DIR>/autogen.sh ${_libva_configure_args}
            BUILD_COMMAND ${_libva_make}
            INSTALL_COMMAND ${_libva_make} install
            BUILD_BYPRODUCTS
                "${VAAPI_INSTALL_DIR}/lib/libva.a"
                "${VAAPI_INSTALL_DIR}/lib/libva-drm.a"
        )
        ExternalProject_Get_Property(vanilla_libva SOURCE_DIR)
        install(FILES "${SOURCE_DIR}/COPYING" DESTINATION share/licenses/vanilla RENAME libva-COPYING)

        file(MAKE_DIRECTORY "${VAAPI_INSTALL_DIR}/include")
        add_library(VAAPI::VA STATIC IMPORTED)
        set_target_properties(VAAPI::VA PROPERTIES
            IMPORTED_LOCATION "${VAAPI_INSTALL_DIR}/lib/libva.a"
            INTERFACE_INCLUDE_DIRECTORIES "${VAAPI_INSTALL_DIR}/include"
            INTERFACE_LINK_LIBRARIES "${CMAKE_DL_LIBS}"
        )
        add_dependencies(VAAPI::VA vanilla_libva)
        add_library(VAAPI::DRM STATIC IMPORTED)
        set_target_properties(VAAPI::DRM PROPERTIES
            IMPORTED_LOCATION "${VAAPI_INSTALL_DIR}/lib/libva-drm.a"
            INTERFACE_LINK_LIBRARIES "VAAPI::VA;${DRM_LIBRARIES}"
        )
        add_dependencies(VAAPI::DRM vanilla_libva)
        add_library(VAAPI::VAAPI INTERFACE IMPORTED)
        target_link_libraries(VAAPI::VAAPI INTERFACE VAAPI::DRM)
        set(VAAPI_FOUND TRUE)
    endif()

    FetchContent_Declare(
        SDL2
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-2.32.8
    )

    set(SDL2TTF_VENDORED ON)
    FetchContent_Declare(
        SDL2_ttf
        GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
        GIT_TAG release-2.24.0
    )

    FetchContent_Declare(
        SDL2_image
        GIT_REPOSITORY https://github.com/libsdl-org/SDL_image.git
        GIT_TAG release-2.8.5
    )

    set(LIBXML2_WITH_PYTHON OFF)
    set(LIBXML2_WITH_ICONV OFF)
    set(LIBXML2_WITH_PROGRAMS OFF)
    set(LIBXML2_WITH_TESTS OFF)

    if (NOT IOS)
        FetchContent_Declare(
            libxml2
            GIT_REPOSITORY https://gitlab.gnome.org/GNOME/libxml2.git
            GIT_TAG v2.13.5
            EXCLUDE_FROM_ALL
        )
        FetchContent_MakeAvailable(SDL2 SDL2_ttf SDL2_image libxml2)
    else()
        FetchContent_MakeAvailable(SDL2 SDL2_ttf SDL2_image)
    endif()

	if (IOS)
		# Compile FFmpeg for arm64
		compile_ffmpeg("FFmpeg" "${CMAKE_SYSTEM_NAME}" "${CMAKE_OSX_ARCHITECTURES}")
	elseif (APPLE)
		# Compile FFmpeg for both x86_64 and arm64
		foreach (_arch ${CMAKE_OSX_ARCHITECTURES})
			compile_ffmpeg("FFmpeg_${_arch}" "${CMAKE_SYSTEM_NAME}" "${_arch}")
		endforeach()

		# lipo both binaries together
		foreach(_component ${_ffmpeg_components})
			# Determine which architectures we will "lipo" together
			set(_lipo_inputs "")
			set(_lipo_files "")
			foreach (_arch ${CMAKE_OSX_ARCHITECTURES})
				# Append target
				list(APPEND _lipo_inputs FFmpeg_${_arch}::${_component})

				# Append filename
				get_property(_lib_file TARGET FFmpeg_${_arch}::${_component} PROPERTY LOCATION)
				list(APPEND _lipo_files ${_lib_file})
			endforeach()

			# Create command to lipo architectures together
			set(_component_lib "${CMAKE_CURRENT_BINARY_DIR}/${_component}.a")
			add_custom_command(
				OUTPUT ${_component_lib}
				COMMAND lipo -create -output ${_component_lib} ${_lipo_files}
				DEPENDS ${_lipo_inputs}
			)

			# Add as static library
			add_custom_target("FFmpeg_${_component}" DEPENDS ${_component_lib})
			add_library("FFmpeg::${_component}" STATIC IMPORTED)
			add_dependencies("FFmpeg::${_component}" "FFmpeg_${_component}")
			set_target_properties("FFmpeg::${_component}" PROPERTIES
				IMPORTED_IMPLIB ${_component_lib}
				IMPORTED_LOCATION ${_component_lib}
			)
		endforeach()
	else()
		compile_ffmpeg("FFmpeg" "${CMAKE_SYSTEM_NAME}" "${CMAKE_SYSTEM_PROCESSOR}")
	endif()
endif()

list(APPEND VANILLA_GUI_SRC
    config.c
    def.c
    # drm.c
    lang.c
    #game/game_decode_ffmpeg.c
    # game/game_decode.c
    # game/game_main.c
    menu/menu.c
    menu/menu_common.c
    menu/menu_connection.c
    menu/menu_delete.c
    menu/menu_edit.c
    menu/menu_hud.c
    menu/menu_game.c
    menu/menu_gamepad.c
    menu/menu_main.c
    menu/menu_region.c
    menu/menu_rename.c
    menu/menu_settings.c
    menu/menu_sync.c
    pipemgmt.c
    platform.c
    ui/ui.c
    ui/ui_anim.c
    ui/ui_sdl.c
    ui/ui_sdl_input.c
    ui/ui_util.c
    ui/ui_util.h
    ui/ui_keyboard.c
)

if (ANDROID)
    list(APPEND VANILLA_GUI_SRC
        platform_android.c
        ui/ui_sdl_android.c
    )
endif()

if (APPLE)
    list(APPEND VANILLA_GUI_SRC
        ui/ui_sdl_videotoolbox.m
    )
    set_source_files_properties(ui/ui_sdl_videotoolbox.m PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc"
    )
endif()

if (LINUX)
    list(APPEND VANILLA_GUI_SRC
        ui/ui_sdl_linux.c
    )

    option(VANILLA_BUILD_USE_DRM_KMS "Enable direct DRM/KMS video output" ON)
    option(VANILLA_BUILD_USE_NVV4L2 "Enable Tegra NVV4L2 hardware decoding" OFF)
    if (VANILLA_BUILD_USE_DRM_KMS OR VANILLA_BUILD_USE_NVV4L2)
        find_package(DRM)
    endif()
    if (VANILLA_BUILD_USE_DRM_KMS AND DRM_FOUND)
        list(APPEND VANILLA_GUI_SRC
            ui/ui_sdl_drm.c
        )
    endif()

    option(VANILLA_NX_IMU "Read Nintendo Switch motion sensors via libiio" OFF)
    if (VANILLA_NX_IMU)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(LIBIIO REQUIRED IMPORTED_TARGET libiio)

        list(APPEND VANILLA_GUI_SRC
            platform_nx_imu.c
        )
    endif()

    if (VANILLA_BUILD_USE_VAAPI AND NOT VANILLA_BUILD_VENDORED)
        find_package(VAAPI)
    endif()
endif()

if (LINUX OR WIN32)
    find_package(CUDAToolkit)
endif()

if (VANILLA_BUILD_PIPE)
	OPTION(VANILLA_BUILD_USE_POLKIT "Enable Polkit-based authentication" ${LINUX})
endif()

if (VANILLA_BUILD_USE_POLKIT)
	list(APPEND VANILLA_GUI_SRC
		menu/menu_sudo.c
		menu/menu_sudo_warning.c
	)
endif()

if(APPLE)
    if(IOS)
        set(VANILLA_PLATFORM_INFO_PLIST_ENTRIES [=[
    <key>LSRequiresIPhoneOS</key>
    <true/>
    <key>UILaunchStoryboardName</key>
    <string>LaunchScreen</string>
    <key>UIRequiredDeviceCapabilities</key>
    <array>
        <string>arm64</string>
        <string>wifi</string>
    </array>
    <key>UISupportedInterfaceOrientations</key>
    <array>
        <string>UIInterfaceOrientationLandscapeLeft</string>
        <string>UIInterfaceOrientationLandscapeRight</string>
    </array>
    <key>UISupportedInterfaceOrientations~ipad</key>
    <array>
        <string>UIInterfaceOrientationLandscapeLeft</string>
        <string>UIInterfaceOrientationLandscapeRight</string>
    </array>
    <key>UIStatusBarHidden</key>
    <true/>
    <key>UIViewControllerBasedStatusBarAppearance</key>
    <false/>
    <key>UIRequiresFullScreen</key>
    <true/>]=])
    else()
        set(VANILLA_PLATFORM_INFO_PLIST_ENTRIES [=[
    <key>LSMinimumSystemVersion</key>
    <string>${CMAKE_OSX_DEPLOYMENT_TARGET}</string>
    <key>NSHighResolutionCapable</key>
    <true/>
    <key>CFBundleIconFile</key>
    <string>${MACOSX_BUNDLE_ICON_FILE}</string>]=])
    endif()

    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/res/Info.plist.in"
        "${CMAKE_CURRENT_BINARY_DIR}/Vanilla.Info.plist.in"
        @ONLY
    )
endif()

# Declare executable
add_library(vanillagui STATIC ${VANILLA_GUI_SRC})
if (ANDROID)
    add_library(vanilla SHARED main.c)
elseif(IOS)
    add_executable(vanilla MACOSX_BUNDLE
        main.c
    )
    set_target_properties(vanilla PROPERTIES
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.mattkc.vanilla"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}"
    )

    # Compile storyboard
    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:vanilla>/LaunchScreen.storyboardc"
        COMMAND xcrun ibtool --compile "$<TARGET_FILE_DIR:vanilla>/LaunchScreen.storyboardc"
                "${CMAKE_CURRENT_SOURCE_DIR}/res/ios/LaunchScreen.storyboard"
                --target-device iphone --target-device ipad
                --minimum-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}"
        VERBATIM
    )

    # Compile app icon with actool
    if(XCODE_VERSION VERSION_GREATER_EQUAL 26.0
        AND CMAKE_OSX_DEPLOYMENT_TARGET VERSION_GREATER_EQUAL 15.0)
        set(_vanilla_icon_input "${CMAKE_CURRENT_SOURCE_DIR}/res/ios/AppIcon.icon")
        set(_vanilla_icon_extra_args --include-all-app-icons)
    else()
        set(_vanilla_icon_input "${CMAKE_CURRENT_SOURCE_DIR}/res/ios/Assets.xcassets")
        set(_vanilla_icon_extra_args)
    endif()

    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND xcrun actool
                --compile "$<TARGET_FILE_DIR:vanilla>"
                --enable-on-demand-resources NO
                --app-icon AppIcon
                --platform iphoneos
                ${_vanilla_icon_extra_args}
                --minimum-deployment-target "${CMAKE_OSX_DEPLOYMENT_TARGET}"
                --target-device iphone --target-device ipad
                --output-partial-info-plist "${CMAKE_CURRENT_BINARY_DIR}/AssetCatalog-Info.plist"
                "${_vanilla_icon_input}"
        COMMAND /usr/libexec/PlistBuddy -x
                -c "Merge ${CMAKE_CURRENT_BINARY_DIR}/AssetCatalog-Info.plist"
                "$<TARGET_FILE_DIR:vanilla>/Info.plist"
        VERBATIM
    )
else()
    add_executable(vanilla MACOSX_BUNDLE main.c)
    if(APPLE)
        set(_vanilla_macos_icon "${CMAKE_CURRENT_SOURCE_DIR}/res/macos/Vanilla.icns")
        target_sources(vanilla PRIVATE "${_vanilla_macos_icon}")
        set_source_files_properties("${_vanilla_macos_icon}" PROPERTIES
            MACOSX_PACKAGE_LOCATION "Resources"
        )
    endif()
endif()
target_link_libraries(vanilla PRIVATE vanillagui)
target_include_directories(vanilla PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../lib"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

if (APPLE)
	# Set bundle name to be more user-friendly
	set_target_properties(vanilla PROPERTIES
		OUTPUT_NAME Vanilla
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Vanilla.Info.plist.in"
		MACOSX_BUNDLE_GUI_IDENTIFIER "com.mattkc.vanilla"
		MACOSX_BUNDLE_BUNDLE_NAME "Vanilla"
		MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
		MACOSX_BUNDLE_BUNDLE_VERSION "1"
	)
	if(NOT IOS)
		set_target_properties(vanilla PROPERTIES
			MACOSX_BUNDLE_ICON_FILE "Vanilla.icns"
		)
	endif()
else()
	# Ensure executable is installed
	install(TARGETS vanilla)
endif()

# Find packages (unless using vendored build)
if (NOT VANILLA_BUILD_VENDORED)
    find_package(SDL2 REQUIRED)
    find_package(PkgConfig QUIET)
    set(_sdl_extension_libs "")
    foreach (_extension SDL2_ttf SDL2_image)
        # Distros are inconsistent about how these packages are provided to
        # CMake, so see if pkg-config can figure it out first
        if (PkgConfig_FOUND)
            pkg_check_modules(${_extension} QUIET IMPORTED_TARGET ${_extension})
        endif()
        if (TARGET PkgConfig::${_extension})
            list(APPEND _sdl_extension_libs PkgConfig::${_extension})
        else()
            find_package(${_extension} CONFIG REQUIRED)
            if (TARGET ${_extension}::${_extension})
                list(APPEND _sdl_extension_libs ${_extension}::${_extension})
            elseif (TARGET ${_extension}::${_extension}-static)
                list(APPEND _sdl_extension_libs ${_extension}::${_extension}-static)
            else()
                message(FATAL_ERROR "Found ${_extension} but couldn't find usable CMake target")
            endif()
        endif()
    endforeach()
else()
    set(_sdl_extension_libs SDL2_ttf SDL2_image)
endif()

target_link_libraries(vanillagui PRIVATE
    ${_sdl_lib}
    ${_sdl_extension_libs}
    libvanilla
    m
)

if (ANDROID)
    target_link_libraries(vanillagui PRIVATE
        android
        GLESv2
        log
        mediandk
    )
endif()

# SDL owns the platform entry-point shim used by main.c.
target_link_libraries(vanilla PRIVATE SDL2::SDL2main ${_sdl_lib})

# Find FFmpeg
if (NOT VANILLA_BUILD_VENDORED)
    find_package(FFmpeg REQUIRED COMPONENTS avformat avcodec avutil swscale)
endif()

target_link_libraries(vanillagui PRIVATE
    FFmpeg::avformat
    FFmpeg::avcodec
    FFmpeg::avutil
    FFmpeg::swscale
    ${_vanilla_gui_libs}
)

if (LINUX)
    option(VANILLA_BUILD_USE_V4L2REQUEST "Enable V4L2 Request API (Orange Pi/Cedrus)" OFF)
    if (VANILLA_BUILD_USE_V4L2REQUEST)
        target_compile_definitions(vanillagui PRIVATE VANILLA_V4L2REQUEST_AVAILABLE)
        target_link_libraries(vanillagui PRIVATE udev drm)
    endif()

    if (VANILLA_BUILD_USE_NVV4L2)
        if (NOT DRM_FOUND)
            message(FATAL_ERROR "NVV4L2 output requires libdrm")
        endif()
        target_compile_definitions(vanillagui PRIVATE VANILLA_NVV4L2_AVAILABLE)
    endif()

    option(VANILLA_BUILD_USE_ONBOARD "Enable Onboard on-screen keyboard support" OFF)
    if (VANILLA_BUILD_USE_ONBOARD)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(ONBOARD_GIO REQUIRED IMPORTED_TARGET gio-2.0)
        target_compile_definitions(vanillagui PRIVATE VANILLA_ONBOARD_AVAILABLE)
        target_link_libraries(vanillagui PRIVATE PkgConfig::ONBOARD_GIO)
    endif()
endif()

if (APPLE)
    target_compile_definitions(vanillagui PRIVATE VANILLA_VIDEOTOOLBOX_AVAILABLE)
    target_link_libraries(vanillagui PRIVATE
        "-framework CoreFoundation"
        "-framework CoreMedia"
        "-framework CoreVideo"
        "-framework Foundation"
        "-framework Metal"
        "-framework QuartzCore"
        "-framework VideoToolbox"
        iconv
    )
endif()

if (IOS)
    target_link_libraries(vanillagui PRIVATE
        "-framework ImageIO"
        "-framework MobileCoreServices"
    )
endif()

if (VANILLA_BUILD_PIPE)
	# Assume this platform is capable of running vanilla-pipe
    target_compile_definitions(vanillagui PRIVATE VANILLA_PIPE_AVAILABLE)
endif()

if (VANILLA_NX_IMU)
    target_compile_definitions(vanillagui PRIVATE VANILLA_NX_IMU)
    target_link_libraries(vanillagui PRIVATE PkgConfig::LIBIIO)
endif()

OPTION(VANILLA_GUI_ENABLE_WINDOWED "Enable windowed mode in Vanilla GUI" ON)
if (VANILLA_GUI_ENABLE_WINDOWED)
    target_compile_definitions(vanillagui PUBLIC VANILLA_GUI_ENABLE_WINDOWED)
endif()

if (VANILLA_BUILD_USE_POLKIT)
	# Find Polkit and GLIB libraries
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(PC_POLKIT polkit-agent-1 REQUIRED IMPORTED_TARGET)
	target_include_directories(vanillagui PRIVATE ${PC_POLKIT_INCLUDE_DIRS})
	target_link_libraries(vanillagui PRIVATE ${PC_POLKIT_LIBRARIES})
	target_compile_definitions(vanillagui PRIVATE VANILLA_POLKIT_AVAILABLE)
endif()

if (VAAPI_FOUND)
    target_link_libraries(vanillagui PRIVATE VAAPI::VAAPI VAAPI::VA VAAPI::DRM)
    target_compile_definitions(vanillagui PRIVATE VANILLA_VAAPI_AVAILABLE)
endif()

if (DRM_FOUND)
    target_link_libraries(vanillagui PRIVATE ${DRM_LIBRARIES})
    target_compile_definitions(vanillagui PRIVATE VANILLA_DRM_PRIME_IMPORT_AVAILABLE)
    target_include_directories(vanillagui PRIVATE ${DRM_INCLUDE_DIRS})
endif()

if (VANILLA_BUILD_USE_DRM_KMS AND DRM_FOUND)
    target_compile_definitions(vanillagui PRIVATE VANILLA_DRM_KMS_AVAILABLE)
endif()

if (CUDAToolkit_FOUND)
    target_link_libraries(vanillagui PRIVATE CUDA::cudart_static)
    target_compile_definitions(vanillagui PRIVATE VANILLA_CUDA_AVAILABLE)
endif()

if (VAAPI_FOUND OR DRM_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(EGL REQUIRED egl)
    target_include_directories(vanillagui PRIVATE ${EGL_INCLUDE_DIRS})
    target_link_directories(vanillagui PRIVATE ${EGL_LIBRARY_DIRS})
    target_link_libraries(vanillagui PRIVATE ${EGL_LIBRARIES})
    target_compile_definitions(vanillagui PRIVATE VANILLA_HAS_EGL)
endif()

# Find libxml2 (used for storing/parsing user config)
if (VANILLA_BUILD_VENDORED)
    if (IOS)
        target_link_libraries(vanillagui PRIVATE "-lxml2")
        target_include_directories(vanillagui PRIVATE "${VANILLA_IOS_SDK_PATH}/usr/include/libxml2")
    else()
        target_link_libraries(vanillagui PRIVATE LibXml2::LibXml2)
    endif()
else()
    find_package(LibXML2 REQUIRED)
    target_link_libraries(vanillagui PRIVATE ${LibXML2_LIBRARIES})
    target_include_directories(vanillagui PRIVATE ${LibXML2_INCLUDE_DIR})
endif()


# Link with winsock2 on Windows
if (WIN32)
    set_target_properties(vanillagui PROPERTIES WIN32_EXECUTABLE true)
    target_link_libraries(vanillagui PRIVATE wsock32 ws2_32)
endif()

# Set up include directories around the repository
target_include_directories(vanillagui PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../lib"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

# Install assets
if(ANDROID)
    # Put assets in correct place relative to build
    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${CMAKE_CURRENT_SOURCE_DIR}/../android/app/src/main/assets"
    )
elseif(IOS)
    # Put assets inside the iOS app bundle
    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:vanilla>/assets"
    )
elseif(APPLE)
    # Put assets in correct place relative to build
    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:vanilla>/../Resources/assets"
    )
elseif(NOT ANDROID)
    # Put assets in correct place relative to build
    add_custom_command(
        TARGET vanilla POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/../share/vanilla/assets"
    )

    if(WIN32)
        set(_vanilla_gui_asset_destination "bin")
    else()
        set(_vanilla_gui_asset_destination "share/vanilla")
    endif()
    install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets" DESTINATION "${_vanilla_gui_asset_destination}")

    if (LINUX)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/res/com.mattkc.vanilla.desktop" DESTINATION share/applications)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/res/com.mattkc.vanilla.svg" DESTINATION share/pixmaps)
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/res/com.mattkc.vanilla_rounded.svg" DESTINATION share/pixmaps)
    endif()
endif()

if (VANILLA_BUILD_TESTS)
    add_executable(vanillalatencytest
        tests/latencytest.c
    )
    target_include_directories(vanillalatencytest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(vanillalatencytest PRIVATE
        FFmpeg::avformat
        FFmpeg::avcodec
        FFmpeg::avutil
        vanillagui
    )
    install(TARGETS vanillalatencytest)
endif()
