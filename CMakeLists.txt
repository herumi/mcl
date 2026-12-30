cmake_minimum_required (VERSION 3.15)

project(mcl
	VERSION 3.03
	LANGUAGES CXX C ASM)

if(NOT DEFINED CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release")
endif()

# Windows ARM64 target (x64-host cross build via the toolchain file, or ARM64
# native build). Both reach the same code path below. The architecture may come
# from CMAKE_SYSTEM_PROCESSOR (toolchain / Ninja) or from CMAKE_GENERATOR_PLATFORM
# (the Visual Studio generator with -A ARM64), in any letter case.
set(MCL_WIN_ARM64 FALSE)
if(WIN32)
	set(_mcl_target_arch "${CMAKE_SYSTEM_PROCESSOR}")
	if(CMAKE_GENERATOR_PLATFORM)
		set(_mcl_target_arch "${CMAKE_GENERATOR_PLATFORM}")
	endif()
	string(TOUPPER "${_mcl_target_arch}" _mcl_target_arch)
	if(_mcl_target_arch MATCHES "ARM64")
		set(MCL_WIN_ARM64 TRUE)
		message(STATUS "Windows ARM64 build detected")
	endif()
endif()

set(MCL_FP_BIT 384 CACHE STRING "max bit size for Fp")
set(MCL_FR_BIT 256 CACHE STRING "max bit size for Fr")

option(
	MCL_USE_GMP
	"Use GMP for the main library"
	OFF
)
if(MSVC)
	set(MCL_TEST_WITH_GMP_DEFAULT OFF)
else()
	set(MCL_TEST_WITH_GMP_DEFAULT ON)
endif()

# GMP is not supported on Windows ARM64
if(MCL_WIN_ARM64)
	set(MCL_TEST_WITH_GMP_DEFAULT OFF)
endif()

option(
	MCL_TEST_WITH_GMP
	"(Windows) download MPIR libraries from cybozulib_ext"
	${MCL_TEST_WITH_GMP_DEFAULT}
)
option(
	MCL_USE_LLVM
	"use base64.ll with -DCMAKE_CXX_COMPILER=clang++ (Win64: clang++ found in PATH or Visual Studio)"
	ON
)
set(MCL_USE_GRUMPKIN 0 CACHE STRING "define the class GG and fix the curve : 0 (off), 1 (BN_SNARK1 and Grumpkin, MCL_FP_BIT=MCL_FR_BIT=256), 2 (BN382 and Grumpkin382, MCL_FP_BIT=MCL_FR_BIT=384)")
set_property(CACHE MCL_USE_GRUMPKIN PROPERTY STRINGS 0 1 2)
# ON / OFF are accepted as 1 / 0
if(MCL_USE_GRUMPKIN STREQUAL "2")
	set(MCL_USE_GRUMPKIN_FLAG 2)
elseif(MCL_USE_GRUMPKIN)
	set(MCL_USE_GRUMPKIN_FLAG 1)
else()
	set(MCL_USE_GRUMPKIN_FLAG 0)
endif()
if(MCL_USE_GRUMPKIN_FLAG EQUAL 1 AND NOT (MCL_FP_BIT EQUAL 256 AND MCL_FR_BIT EQUAL 256))
	message(FATAL_ERROR "MCL_USE_GRUMPKIN=1 requires MCL_FP_BIT=256 and MCL_FR_BIT=256")
endif()
if(MCL_USE_GRUMPKIN_FLAG EQUAL 2 AND NOT (MCL_FP_BIT EQUAL 384 AND MCL_FR_BIT EQUAL 384))
	message(FATAL_ERROR "MCL_USE_GRUMPKIN=2 requires MCL_FP_BIT=384 and MCL_FR_BIT=384")
endif()
option(
	MCL_BUILD_SAMPLE
	"Build mcl samples"
	OFF
)
option(
	MCL_BUILD_TESTING
	"Build mcl tests"
	OFF
)
if(MSVC)
	option(
		MCL_MSVC_RUNTIME_DLL
		"use dynamic runtime /MD in msvc builds"
		OFF
	)
	# Static CRT (/MT, /MTd) by default as mklib.bat and cl do; MCL_MSVC_RUNTIME_DLL selects /MD, /MDd.
	# This must be set before add_library(): it initializes the MSVC_RUNTIME_LIBRARY property of the targets.
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>$<$<BOOL:${MCL_MSVC_RUNTIME_DLL}>:DLL>")
	# The same runtime for the objects made by custom commands, which invoke cl / clang-cl directly.
	if(MCL_MSVC_RUNTIME_DLL)
		set(MCL_MSVC_RUNTIME_FLAG /MD)
	else()
		set(MCL_MSVC_RUNTIME_FLAG /MT)
	endif()
endif()

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
	set(BIT "64")
else()
	set(BIT "32")
endif()

# When cross-building for ARM64 the compiler checks are skipped, so
# CMAKE_SIZEOF_VOID_P may be unset; force 64-bit.
if(MCL_WIN_ARM64)
	set(BIT "64")
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Always load Visual Studio finder on Windows; it is the single source of truth for VS paths
if(WIN32)
	include(FindVisualStudio)
endif()

# Resolve the clang/llvm tools and library paths for Windows ARM64 (shared by
# the cross and native builds).
if(MCL_WIN_ARM64)
	include(WinArm64Tools)
endif()

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Ensure output directories exist (useful for custom commands)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if(MCL_WIN_ARM64)
	# On Windows ARM64 the library is produced by the custom commands below
	# (clang-cl / llvm-lib). Create placeholder targets excluded from ALL so
	# the rest of the file can still reference mcl/mcl_st uniformly.
	add_library(mcl SHARED src/fp.cpp)
	add_library(mcl_st STATIC src/fp.cpp)
	set_target_properties(mcl mcl_st PROPERTIES EXCLUDE_FROM_ALL TRUE)
else()
	# For other platforms, create targets with normal sources
	add_library(mcl SHARED src/fp.cpp)
	add_library(mcl_st STATIC src/fp.cpp)
endif()
# mcl (shared) and mcl_st (static) are built from the same sources with the same settings.
# These helpers apply a command to both targets.
set(MCL_TARGETS mcl mcl_st)
function(mcl_compile_definitions)
	foreach(t IN LISTS MCL_TARGETS)
		target_compile_definitions(${t} ${ARGN})
	endforeach()
endfunction()
function(mcl_compile_options)
	foreach(t IN LISTS MCL_TARGETS)
		target_compile_options(${t} ${ARGN})
	endforeach()
endfunction()
function(mcl_link_libraries)
	foreach(t IN LISTS MCL_TARGETS)
		target_link_libraries(${t} ${ARGN})
	endforeach()
endfunction()
function(mcl_sources)
	foreach(t IN LISTS MCL_TARGETS)
		target_sources(${t} ${ARGN})
	endforeach()
endfunction()
# add objects made by a custom command, driven by the custom target gen_target
# (so that the command runs once even if both libraries are built in parallel)
function(mcl_add_object gen_target)
	foreach(t IN LISTS MCL_TARGETS)
		add_dependencies(${t} ${gen_target})
		target_sources(${t} PRIVATE ${ARGN})
	endforeach()
endfunction()

add_library(mcl::mcl ALIAS mcl)
add_library(mcl::mcl_st ALIAS mcl_st)
foreach(t IN LISTS MCL_TARGETS)
	target_include_directories(${t} PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		$<INSTALL_INTERFACE:$CMAKE_INSTALL_DIR/include>)
	set_target_properties(${t} PROPERTIES
		POSITION_INDEPENDENT_CODE ON)
endforeach()
set_target_properties(mcl PROPERTIES
	OUTPUT_NAME mcl
	VERSION ${mcl_VERSION}
	SOVERSION ${mcl_VERSION_MAJOR})
if(MSVC)
	# Put the import library of mcl.dll next to the DLL (bin/mcl.lib) as mklib.bat does;
	# otherwise it and the static library mcl_st overwrite each other as lib/mcl.lib.
	set_target_properties(mcl PROPERTIES
		ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()
set_target_properties(mcl_st PROPERTIES
	OUTPUT_NAME mcl)

mcl_compile_definitions(PUBLIC MCL_FP_BIT=${MCL_FP_BIT} MCL_FR_BIT=${MCL_FR_BIT} MCL_USE_GRUMPKIN=${MCL_USE_GRUMPKIN_FLAG})

# Compiler and linker settings
if(MCL_WIN_ARM64)
	# The library objects are built by the custom commands below with explicit
	# flags, so only the public compile definitions matter here.
	mcl_compile_definitions(PUBLIC NOMINMAX MCL_MSM=0)
	set(MCL_COMPILE_OPTIONS "")

elseif(MSVC)
	# the runtime library (/MT or /MD) is selected by CMAKE_MSVC_RUNTIME_LIBRARY above
	set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS} /Oy /O2 /EHsc /GS- /DNDEBUG")

	# Set /Brepro for reproducible builds in linker flags
	set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} /Brepro")
	if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		# llvm-lib is deterministic by default and takes /Brepro for a file name.
		# clang-cl calls __udivti3 etc. (128-bit division in bint.hpp), which are in clang_rt.builtins.
		execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /clang:-print-resource-dir
			OUTPUT_VARIABLE MCL_CLANG_RESOURCE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
		file(TO_CMAKE_PATH "${MCL_CLANG_RESOURCE_DIR}" MCL_CLANG_RESOURCE_DIR)
		target_link_libraries(mcl PRIVATE "${MCL_CLANG_RESOURCE_DIR}/lib/windows/clang_rt.builtins-x86_64.lib")
	else()
		set(CMAKE_STATIC_LINKER_FLAGS "${CMAKE_STATIC_LINKER_FLAGS} /Brepro")
	endif()

	# Set mklib.bat compatible static linker flags for x64 Windows
	if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64")
		set(CMAKE_STATIC_LINKER_FLAGS "${CMAKE_STATIC_LINKER_FLAGS} /nodefaultlib")
	endif()

	# Set mklib.bat compatible flags for x64 Windows
	if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64")
		mcl_compile_definitions(PUBLIC NOMINMAX MCL_SIZEOF_UNIT=8)
		target_compile_definitions(mcl_st PUBLIC MCL_DONT_EXPORT)
		set(MCL_COMPILE_OPTIONS /W4)
	else()
		mcl_compile_definitions(PUBLIC NOMINMAX)
		set(MCL_COMPILE_OPTIONS /W4)
	endif()
else()
	# Set compiler flags for warnings
	set(MCL_COMPILE_OPTIONS -Wall -Wextra -Wformat=2 -Wcast-qual -Wcast-align
		-Wwrite-strings -Wfloat-equal -Wpointer-arith -DNDEBUG -O3 -fPIC)
endif()

if (${MCL_USE_GMP})
	list(APPEND MCL_COMPILE_OPTIONS -DMCL_USE_GMP=1)
	mcl_link_libraries(PRIVATE GMP::GMP)
endif()

# mcl::ec::parallelForThread uses pthread (Windows uses its own workers by the Windows threads, or the thread pool of the OS if MCL_THREAD_POOL=2)
if(NOT WIN32)
	set(THREADS_PREFER_PTHREAD_FLAG ON)
	find_package(Threads REQUIRED)
	mcl_link_libraries(PUBLIC Threads::Threads)
endif()

if(MCL_COMPILE_OPTIONS)
	mcl_compile_options(PRIVATE ${MCL_COMPILE_OPTIONS})
endif()

# Build compiler command list respecting CMAKE_CXX_COMPILER_LAUNCHER and CMAKE_CXX_COMPILER_ARG1
# so that wrappers like sccache work correctly in add_custom_command.
set(_cxx_cmd ${CMAKE_CXX_COMPILER})
if(CMAKE_CXX_COMPILER_LAUNCHER)
	set(_cxx_cmd ${CMAKE_CXX_COMPILER_LAUNCHER} ${CMAKE_CXX_COMPILER})
endif()
if(CMAKE_CXX_COMPILER_ARG1)
	list(APPEND _cxx_cmd ${CMAKE_CXX_COMPILER_ARG1})
endif()

# use bint-x64 on x64, bint${BIT}.ll on the other CPU
if(MCL_WIN_ARM64)
	# Build the whole library for Windows ARM64 here, following mklib_arm64.bat:
	# compile *.ll with clang++ (cl driver cannot consume LLVM IR), fp.cpp with
	# clang-cl, archive with llvm-lib, and link the DLL with clang-cl. The
	# placeholder mcl/mcl_st targets are replaced by these custom outputs.
	set(BINT_OBJ "${CMAKE_CURRENT_BINARY_DIR}/bint${BIT}.o")
	set(BASE_OBJ "${CMAKE_CURRENT_BINARY_DIR}/base${BIT}.o")
	set(FP_OBJ_STATIC "${CMAKE_CURRENT_BINARY_DIR}/fp_static.o")
	set(FP_OBJ_DLL "${CMAKE_CURRENT_BINARY_DIR}/fp_dll.o")
	set(MCL_STATIC_LIB "${CMAKE_CURRENT_BINARY_DIR}/lib/mcl.lib")
	set(MCL_DLL "${CMAKE_CURRENT_BINARY_DIR}/bin/mcl.dll")

	set(ARM64_TARGET --target=arm64-pc-windows-msvc)
	set(ARM64_LL_FLAGS -O2 -DNDEBUG -fno-ident)
	set(ARM64_CL_FLAGS ${ARM64_TARGET} /O2 /DNDEBUG /DMCL_SIZEOF_UNIT=8
		/DMCL_FP_BIT=${MCL_FP_BIT} /DMCL_FR_BIT=${MCL_FR_BIT} /DMCL_MSM=0
		/DMCL_BINT_ASM_X64=0 /DNOMINMAX /Brepro
		-DCYBOZU_DONT_USE_STRING -DCYBOZU_DONT_USE_EXCEPTION
		-I${CMAKE_CURRENT_SOURCE_DIR}/include -I${CMAKE_CURRENT_SOURCE_DIR}/src)

	# *.ll -> *.o (clang++)
	add_custom_command(OUTPUT ${BINT_OBJ}
		COMMAND "${MCL_CLANG}" ${ARM64_TARGET} ${ARM64_LL_FLAGS} -c -o ${BINT_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/bint${BIT}.ll
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Compiling bint${BIT}.ll for ARM64")
	add_custom_command(OUTPUT ${BASE_OBJ}
		COMMAND "${MCL_CLANG}" ${ARM64_TARGET} ${ARM64_LL_FLAGS} -c -o ${BASE_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/base${BIT}.ll
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Compiling base${BIT}.ll for ARM64")

	# fp.cpp -> *.o (clang-cl); the static library adds MCL_DONT_EXPORT.
	# Both use the runtime selected by MCL_MSVC_RUNTIME_DLL (/MT by default) as the x64 build does.
	add_custom_command(OUTPUT ${FP_OBJ_STATIC}
		COMMAND "${MCL_CLANG_CL}" ${ARM64_CL_FLAGS} ${MCL_MSVC_RUNTIME_FLAG} -DMCL_DONT_EXPORT /c /Fo:${FP_OBJ_STATIC} ${CMAKE_CURRENT_SOURCE_DIR}/src/fp.cpp
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Compiling fp.cpp for ARM64 static library")
	add_custom_command(OUTPUT ${FP_OBJ_DLL}
		COMMAND "${MCL_CLANG_CL}" ${ARM64_CL_FLAGS} ${MCL_MSVC_RUNTIME_FLAG} /c /Fo:${FP_OBJ_DLL} ${CMAKE_CURRENT_SOURCE_DIR}/src/fp.cpp
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Compiling fp.cpp for ARM64 DLL")

	# static library (llvm-lib; it does not accept /Brepro or /nodefaultlib)
	add_custom_command(OUTPUT ${MCL_STATIC_LIB}
		COMMAND "${MCL_LLVM_LIB}" /nologo /machine:arm64 /OUT:${MCL_STATIC_LIB} ${FP_OBJ_STATIC} ${BASE_OBJ} ${BINT_OBJ}
		DEPENDS ${FP_OBJ_STATIC} ${BASE_OBJ} ${BINT_OBJ}
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Creating ARM64 static library mcl.lib")
	add_custom_target(mcl_static_lib ALL DEPENDS ${MCL_STATIC_LIB})

	# DLL (clang-cl drives the link). The arm64 lib dirs are passed as /LIBPATH
	# so they are searched before any x64 %LIB% inherited from the environment.
	# The CRT comes from the /DEFAULTLIB directives of the objects (and the clang-cl
	# driver, which gets the same /MT or /MD), so no CRT library is named here.
	set(_arm64_libpath_args "")
	foreach(_d ${MCL_ARM64_LIBDIRS})
		list(APPEND _arm64_libpath_args /LIBPATH:${_d})
	endforeach()
	add_custom_command(OUTPUT ${MCL_DLL}
		COMMAND "${MCL_CLANG_CL}" ${ARM64_TARGET} ${MCL_MSVC_RUNTIME_FLAG} /LD ${FP_OBJ_DLL} ${BASE_OBJ} ${BINT_OBJ} /Fe:${MCL_DLL} /link /Brepro "${MCL_CLANG_RT}" kernel32.lib ${_arm64_libpath_args}
		DEPENDS ${FP_OBJ_DLL} ${BASE_OBJ} ${BINT_OBJ}
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMENT "Creating ARM64 DLL mcl.dll")
	add_custom_target(mcl_dll ALL DEPENDS ${MCL_DLL})

elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64") # Win64
	# Locate ML64 assembler under VS_PATH discovered by FindVisualStudio
	if(NOT VS_PATH)
		message(FATAL_ERROR "VS_PATH is not set. FindVisualStudio must locate Visual Studio on Windows builds.")
	endif()
	file(GLOB ML64_CAND "${VS_PATH}/VC/Tools/MSVC/*/bin/Hostx64/x64/ml64.exe")
	list(LENGTH ML64_CAND _ml64_len)
	if(_ml64_len GREATER 0)
		list(GET ML64_CAND 0 ML64)
	endif()
	if(NOT ML64 OR NOT EXISTS "${ML64}")
		message(FATAL_ERROR "ML64 assembler not found under VS_PATH='${VS_PATH}'. Ensure Visual Studio with MSVC tools is installed.")
	endif()
	message(STATUS "Found ML64 assembler: ${ML64}")
	set(BINT_X64_OBJ "${CMAKE_CURRENT_BINARY_DIR}/bint-x64-win.obj")
	add_custom_command(OUTPUT ${BINT_X64_OBJ}
		COMMAND ${ML64} /c /Fo ${BINT_X64_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/asm/bint-x64-win.asm
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	add_custom_target(gen_bint-x64-win.obj
		SOURCES ${BINT_X64_OBJ})
	mcl_add_object(gen_bint-x64-win.obj ${BINT_X64_OBJ})
elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND NOT APPLE)
	if (CMAKE_SYSTEM_NAME STREQUAL "MSYS")
		mcl_sources(PRIVATE src/asm/bint-x64-mingw.S)
	else()
		mcl_sources(PRIVATE src/asm/bint-x64-amd64.S)
	endif()
else()
	if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		message(FATAL_ERROR "requiring clang++. cmake -DCMAKE_CXX_COMPILER=clang++ ..")
	endif()
	set(BINT_OBJ "${CMAKE_CURRENT_BINARY_DIR}/bint${BIT}.o")
	message("bint_obj=" ${BINT_OBJ})
	mcl_compile_definitions(PUBLIC MCL_BINT_ASM_X64=0)

	add_custom_command(OUTPUT ${BINT_OBJ}
		COMMAND ${_cxx_cmd} -c -o ${BINT_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/bint${BIT}.ll -O3 -fPIC -fno-ident
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	add_custom_target(gen_bint.o
		SOURCES ${BINT_OBJ})
	mcl_add_object(gen_bint.o ${BINT_OBJ})
endif()

# use generated asm or compile base${BIT}.ll by clang

if (CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND NOT APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "MSYS")
  set(X86_64_LINUX TRUE)
else()
  set(X86_64_LINUX FALSE)
endif()

if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64") # Win64
	# base${BIT}.ll needs clang++ (cl cannot consume LLVM IR), as mklib.bat clang=1 does.
	# Without it the library falls back to the C++ code on CPUs without BMI2/ADX
	# (the fast path with mulx/adx is the same asm in both cases).
	if(MCL_USE_LLVM)
		find_program(MCL_CLANGXX NAMES clang++
			HINTS "${VS_PATH}/VC/Tools/Llvm/x64/bin" "${VS_PATH}/VC/Tools/Llvm/bin")
	endif()
	if(MCL_USE_LLVM AND MCL_CLANGXX)
		message(STATUS "Found clang++ for base${BIT}.ll: ${MCL_CLANGXX}")
		set(BASE_OBJ "${CMAKE_CURRENT_BINARY_DIR}/base${BIT}.obj")
		# PRIVATE for the DLL: the functions of base${BIT}.obj are not exported from mcl.dll
		target_compile_definitions(mcl PRIVATE MCL_USE_LLVM=1)
		target_compile_definitions(mcl_st PUBLIC MCL_USE_LLVM=1)
		add_custom_command(OUTPUT ${BASE_OBJ}
			COMMAND "${MCL_CLANGXX}" --target=x86_64-pc-windows-msvc -c -O3 -fomit-frame-pointer -fno-stack-protector -Wno-override-module -o ${BASE_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/base${BIT}.ll
			DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/base${BIT}.ll
			WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
		add_custom_target(gen_base.obj
			SOURCES ${BASE_OBJ})
		mcl_add_object(gen_base.obj ${BASE_OBJ})
	elseif(MCL_USE_LLVM)
		message(WARNING "clang++ not found: base${BIT}.ll is not used (slower on CPUs without BMI2/ADX). Install the Visual Studio C++ Clang tools or set MCL_CLANGXX.")
	endif()
elseif(MCL_WIN_ARM64)
	# base/fp objects and the lib/dll are built in the MCL_WIN_ARM64 block above
elseif(X86_64_LINUX)
	mcl_compile_definitions(PUBLIC MCL_USE_LLVM=1)
	mcl_sources(PRIVATE src/asm/x86-64.S)
elseif(${MCL_USE_LLVM})
	set(BASE_OBJ "${CMAKE_CURRENT_BINARY_DIR}/base${BIT}.o")
	message("base_obj=" ${BASE_OBJ})
	mcl_compile_definitions(PUBLIC MCL_USE_LLVM=1)

	add_custom_command(OUTPUT ${BASE_OBJ}
		COMMAND ${_cxx_cmd} -c -o ${BASE_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/base${BIT}.ll -O3 -fPIC -fno-ident
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	add_custom_target(gen_base.o
		SOURCES ${BASE_OBJ})
	mcl_add_object(gen_base.o ${BASE_OBJ})
endif()

# use src/msm_avx.cpp on x64
# No -mavx512f / /arch:AVX512 for the whole TU: AVX-512 is enabled only in the regions
# of MCL_MSM_AVX512_BEGIN / END in msm_avx.cpp (cl can use the intrinsics without /arch),
# so the inline functions from the headers in this object stay baseline code and cannot
# run AVX-512 before the CPU check in getCpuType() even if the linker picks their COMDAT
# copies. The object is still kept PRIVATE to mcl/mcl_st as a second line of defense.
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64") # Win64
	set(MSM_OBJ "${CMAKE_CURRENT_BINARY_DIR}/msm_avx.obj")

	add_custom_command(OUTPUT ${MSM_OBJ}
		COMMAND ${CMAKE_CXX_COMPILER} /c /Fo:${MSM_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp -I ${CMAKE_CURRENT_SOURCE_DIR}/include /O2 /Oy /Gm- /EHsc ${MCL_MSVC_RUNTIME_FLAG} /GS- /DCYBOZU_DONT_USE_STRING /DCYBOZU_DONT_USE_EXCEPTION  /DNDEBUG /DMCL_NO_AUTOLINK /DMCLBN_NO_AUTOLINK /DNOMINMAX /DMCL_FP_BIT=${MCL_FP_BIT} /DMCL_FR_BIT=${MCL_FR_BIT} /DMCL_USE_GRUMPKIN=${MCL_USE_GRUMPKIN_FLAG}
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_impl.hpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_para.h
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	add_custom_target(gen_msm_avx.obj
		SOURCES ${MSM_OBJ})
	mcl_add_object(gen_msm_avx.obj ${MSM_OBJ})

	# the 256-bit version (AVX2 + AVX-IFMA, mcl::msm_ifma) of the same source
	set(MSM_IFMA_OBJ "${CMAKE_CURRENT_BINARY_DIR}/msm_ifma.obj")

	add_custom_command(OUTPUT ${MSM_IFMA_OBJ}
		COMMAND ${CMAKE_CXX_COMPILER} /c /Fo:${MSM_IFMA_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp /DMCL_MSM_IFMA=1 -I ${CMAKE_CURRENT_SOURCE_DIR}/include /O2 /Oy /Gm- /EHsc ${MCL_MSVC_RUNTIME_FLAG} /GS- /DCYBOZU_DONT_USE_STRING /DCYBOZU_DONT_USE_EXCEPTION  /DNDEBUG /DMCL_NO_AUTOLINK /DMCLBN_NO_AUTOLINK /DNOMINMAX /DMCL_FP_BIT=${MCL_FP_BIT} /DMCL_FR_BIT=${MCL_FR_BIT} /DMCL_USE_GRUMPKIN=${MCL_USE_GRUMPKIN_FLAG}
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_impl.hpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_para.h ${CMAKE_CURRENT_SOURCE_DIR}/src/avx_ifma.hpp
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	add_custom_target(gen_msm_ifma.obj
		SOURCES ${MSM_IFMA_OBJ})
	mcl_add_object(gen_msm_ifma.obj ${MSM_IFMA_OBJ})

elseif(MCL_WIN_ARM64)
	# ARM64 doesn't use AVX instructions, so skip MSM optimization
	message(STATUS "Skipping MSM AVX optimization for ARM64")
elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" AND NOT APPLE)
	set(MSM_OBJ "${CMAKE_CURRENT_BINARY_DIR}/msm_avx.o")

	add_custom_command(OUTPUT ${MSM_OBJ}
		COMMAND ${_cxx_cmd} -c -o ${MSM_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp ${MCL_COMPILE_OPTIONS} -I ${CMAKE_CURRENT_SOURCE_DIR}/include -std=c++11 -fno-rtti -DCYBOZU_DONT_USE_STRING -DCYBOZU_DONT_USE_EXCEPTION -DNDEBUG -DMCL_FP_BIT=${MCL_FP_BIT} -DMCL_FR_BIT=${MCL_FR_BIT} -DMCL_USE_GRUMPKIN=${MCL_USE_GRUMPKIN_FLAG}
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_impl.hpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_para.h
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	# the target name must differ from the output file name for Ninja
	add_custom_target(gen_msm_avx.o
		SOURCES ${MSM_OBJ})
	mcl_add_object(gen_msm_avx.o ${MSM_OBJ})
	# the 256-bit version (AVX2 + AVX-IFMA, mcl::msm_ifma) of the same source
	set(MSM_IFMA_OBJ "${CMAKE_CURRENT_BINARY_DIR}/msm_ifma.o")

	add_custom_command(OUTPUT ${MSM_IFMA_OBJ}
		COMMAND ${_cxx_cmd} -c -o ${MSM_IFMA_OBJ} ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp -DMCL_MSM_IFMA=1 ${MCL_COMPILE_OPTIONS} -I ${CMAKE_CURRENT_SOURCE_DIR}/include -std=c++11 -fno-rtti -DCYBOZU_DONT_USE_STRING -DCYBOZU_DONT_USE_EXCEPTION -DNDEBUG -DMCL_FP_BIT=${MCL_FP_BIT} -DMCL_FR_BIT=${MCL_FR_BIT} -DMCL_USE_GRUMPKIN=${MCL_USE_GRUMPKIN_FLAG}
		DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_impl.hpp ${CMAKE_CURRENT_SOURCE_DIR}/src/msm_avx_para.h ${CMAKE_CURRENT_SOURCE_DIR}/src/avx_ifma.hpp
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
	# the target name must differ from the output file name for Ninja
	add_custom_target(gen_msm_ifma.o
		SOURCES ${MSM_IFMA_OBJ})
	mcl_add_object(gen_msm_ifma.o ${MSM_IFMA_OBJ})

endif()

if(MCL_USE_GMP OR (MCL_BUILD_TESTING AND MCL_TEST_WITH_GMP))
	if(NOT MSVC AND NOT MCL_WIN_ARM64)
		find_package(GMP REQUIRED)
	else()
		set(CYBOZULIB_EXT_DOWNLOAD_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/cybozulib_ext)
		set(CYBOZULIB_EXT_TAG release20170521)
		set(FILES config.h gmp-impl.h gmp-mparam.h gmp.h gmpxx.h longlong.h mpir.h mpirxx.h)
		foreach(file IN ITEMS ${FILES})
			file(DOWNLOAD https://raw.githubusercontent.com/herumi/cybozulib_ext/${CYBOZULIB_EXT_TAG}/include/${file} ${CYBOZULIB_EXT_DOWNLOAD_DIR}/include/${file})
			message("download cybozulib_ext/" ${file})
		endforeach()
		set(FILES mpir.lib mpirxx.lib mpirxx.pdb mpir.pdb)
		foreach(file IN ITEMS ${FILES})
			file(DOWNLOAD
			    https://raw.githubusercontent.com/herumi/cybozulib_ext/${CYBOZULIB_EXT_TAG}/lib/mt/14/${file} ${CYBOZULIB_EXT_DOWNLOAD_DIR}/lib/mt/14/${file})
			message("download lib/mt/14/" ${file})
		endforeach()

		# mpir
		add_library(cybozulib_ext::mpir STATIC IMPORTED)
		set_target_properties(cybozulib_ext::mpir PROPERTIES
			INTERFACE_INCLUDE_DIRECTORIES ${CYBOZULIB_EXT_DOWNLOAD_DIR}/include
			IMPORTED_LOCATION ${CYBOZULIB_EXT_DOWNLOAD_DIR}/lib/mt/14/mpir.lib)
		# mpirxx
		add_library(cybozulib_ext::mpirxx STATIC IMPORTED)
		set_target_properties(cybozulib_ext::mpirxx PROPERTIES
			INTERFACE_INCLUDE_DIRECTORIES ${CYBOZULIB_EXT_DOWNLOAD_DIR}/include
			IMPORTED_LOCATION ${CYBOZULIB_EXT_DOWNLOAD_DIR}/lib/mt/14/mpirxx.lib)
		# abstracted cybozulib_ext libraries
		add_library(windows_specific INTERFACE)
		add_library(mcl::windows_specific ALIAS windows_specific)
		target_link_libraries(windows_specific INTERFACE
			-LIBPATH:${CYBOZULIB_EXT_DOWNLOAD_DIR}/lib
			-LIBPATH:${CYBOZULIB_EXT_DOWNLOAD_DIR}/lib/mt/14
			cybozulib_ext::mpir
			cybozulib_ext::mpirxx)
	endif()
endif()

if(MCL_WIN_ARM64)
	# Install custom ARM64 outputs (not the default CMake targets)
	if(TARGET mcl_static_lib)
		install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lib/mcl.lib DESTINATION lib)
	endif()
	if(TARGET mcl_dll)
		# the DLL and its import library (made by clang-cl /LD next to the DLL) go to bin/
		install(FILES ${CMAKE_CURRENT_BINARY_DIR}/bin/mcl.dll ${CMAKE_CURRENT_BINARY_DIR}/bin/mcl.lib DESTINATION bin)
	endif()
elseif(MSVC)
	# static library: lib/mcl.lib, DLL and its import library: bin/{mcl.dll,mcl.lib} (as mklib.bat does);
	# both ARCHIVE outputs are named mcl.lib, so they must not go to the same directory
	install(TARGETS mcl
		EXPORT mclTargets
		RUNTIME DESTINATION bin
		ARCHIVE DESTINATION bin)
	install(TARGETS mcl_st
		EXPORT mclTargets
		ARCHIVE DESTINATION lib)
else()
	install(TARGETS mcl mcl_st
		EXPORT mclTargets
		LIBRARY DESTINATION lib
		ARCHIVE DESTINATION lib
		RUNTIME DESTINATION lib)
endif()

install(DIRECTORY include/mcl
	DESTINATION include
	FILES_MATCHING PATTERN "*.hpp"
	PATTERN "curve_type.h"
	PATTERN "bn.h"
	PATTERN "bn_c256.h"
	PATTERN "bn_c384_256.h"
	PATTERN "bn_c384.h")
install(DIRECTORY include/cybozu
	DESTINATION include
	FILES_MATCHING PATTERN "*.hpp")

if(NOT MCL_WIN_ARM64)
	install(EXPORT mclTargets
		FILE mclTargets.cmake
		NAMESPACE mcl::
		DESTINATION lib/cmake/mcl)

	# support local build-tree export to allow import from external projects
	export(EXPORT mclTargets
		FILE mclTargets.cmake
		NAMESPACE mcl::)
	set(CMAKE_EXPORT_PACKAGE_REGISTRY ON)
	export(PACKAGE mcl)
endif()

# Tests
if(MCL_BUILD_TESTING)
	enable_testing()
	add_subdirectory(test)
endif()

if(MCL_BUILD_SAMPLE)
	# sample code
	add_subdirectory(sample)
endif()
