cmake_minimum_required(VERSION 3.15)
project(RuntimeEstimator C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Compilation options
if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra)
endif()

# Build RuntimeTracker static library
add_library(RuntimeTracker STATIC src/RuntimeTracker.c src/RuntimeTracker.h)
target_include_directories(RuntimeTracker PUBLIC src)
if(UNIX)
    target_link_libraries(RuntimeTracker PRIVATE pthread)
endif()

# Dynamically locate LLVM package
# Check if user specified LLVM_ROOT or LLVM_DIR
if(DEFINED LLVM_ROOT)
    set(LLVM_DIR "${LLVM_ROOT}/lib/cmake/llvm")
endif()

# Autodetect common LLVM installations on Windows
if(WIN32 AND NOT DEFINED LLVM_DIR)
    if(EXISTS "C:/LLVM/lib/cmake/llvm")
        set(LLVM_DIR "C:/LLVM/lib/cmake/llvm")
    elseif(EXISTS "C:/Program Files/LLVM/lib/cmake/llvm")
        set(LLVM_DIR "C:/Program Files/LLVM/lib/cmake/llvm")
    endif()
endif()

# Try to find LLVM
find_package(LLVM CONFIG QUIET)

if(LLVM_FOUND)
    message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")
    message(STATUS "LLVM Config Directory: ${LLVM_DIR}")
    
    # Add LLVM definitions and headers
    add_definitions(${LLVM_DEFINITIONS})
    include_directories(${LLVM_INCLUDE_DIRS})
    
    add_library(EtaPass MODULE src/EtaPass.cpp)
    target_compile_definitions(EtaPass PRIVATE ${LLVM_DEFINITIONS})
    target_include_directories(EtaPass PRIVATE ${LLVM_INCLUDE_DIRS})
    
    # Configure compiler/linker settings based on OS
    if(WIN32)
        # Use DLL C Runtime on Windows to match standard Clang pass modules
        target_compile_options(EtaPass PRIVATE "-fms-runtime-lib=dll")
        
        # Linker options to bypass static vs dynamic runtime library conflicts (LNK2038)
        target_link_options(EtaPass PRIVATE
            "LINKER:/FORCE:MULTIPLE"
            "LINKER:/NODEFAULTLIB:libcmt"
            "LINKER:/NODEFAULTLIB:libcpmt"
        )
        if(MSVC)
            target_link_options(EtaPass PRIVATE "LINKER:/EXPORT:llvmGetPassPluginInfo")
        endif()
        
        # Find Python3 to execute the mismatch stripper command
        find_package(Python3 COMPONENTS Interpreter REQUIRED)
        
        if(NOT DEFINED LLVM_INSTALL_PREFIX)
            if(DEFINED LLVM_ROOT)
                set(LLVM_INSTALL_PREFIX "${LLVM_ROOT}")
            else()
                set(LLVM_INSTALL_PREFIX "C:/LLVM")
            endif()
        endif()
        
        # Strip LLVM static libraries in the build directory to avoid CRT mismatches
        set(LLVM_LIBS_TO_STRIP
            LLVMCore LLVMSupport LLVMDemangle LLVMBinaryFormat LLVMAnalysis 
            LLVMTransformUtils LLVMTargetParser LLVMRemarks LLVMBitstreamReader
        )
        
        set(STRIPPED_LIB_FILES "")
        foreach(lib ${LLVM_LIBS_TO_STRIP})
            set(stripped_file "${CMAKE_CURRENT_BINARY_DIR}/${lib}.lib")
            list(APPEND STRIPPED_LIB_FILES "${stripped_file}")
        endforeach()
        
        add_custom_command(
            OUTPUT ${STRIPPED_LIB_FILES}
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/src/strip_mismatch.py" "${LLVM_INSTALL_PREFIX}" "${CMAKE_CURRENT_BINARY_DIR}"
            COMMENT "Copying and stripping LLVM static libraries to avoid MSVC CRT conflicts"
            VERBATIM
        )
        
        # Add stripped libs to the library target
        target_sources(EtaPass PRIVATE ${STRIPPED_LIB_FILES})
        target_link_libraries(EtaPass PRIVATE
            ${STRIPPED_LIB_FILES}
            ntdll
            advapi32
            msvcrt
            msvcprt
            ucrt
            vcruntime
        )
        
        set_target_properties(EtaPass PROPERTIES
            PREFIX ""
            SUFFIX ".dll"
        )
    else()
        # Linux / Unix
        llvm_map_components_to_libnames(llvm_libs core support analysis transformutils targetparser remarks bitstreamreader binaryformat)
        target_link_libraries(EtaPass PRIVATE ${llvm_libs})
        
        set_target_properties(EtaPass PROPERTIES
            PREFIX ""
            SUFFIX ".so"
        )
    endif()
else()
    message(WARNING "LLVM was not found. The instrumentation pass (EtaPass) will not be built.")
endif()
