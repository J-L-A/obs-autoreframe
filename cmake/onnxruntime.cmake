# Downloads a prebuilt ONNX Runtime and wires it into a target.
#
# macOS:   official universal2 build, bundled into <plugin>.plugin/Contents/Frameworks
# Linux:   official x64 build, installed next to the plugin in obs-plugins/<plugin>/
# Windows: DirectML build from NuGet (CPU + any DirectX 12 GPU), loaded at
#          runtime from the plugin's own bin folder.

include_guard(GLOBAL)
include(FetchContent)

set(AUTOREFRAME_ORT_VERSION 1.23.2)
set(AUTOREFRAME_ORT_DML_VERSION 1.23.0)
set(AUTOREFRAME_DIRECTML_VERSION 1.15.4)

if(APPLE)
  FetchContent_Declare(
    onnxruntime
    URL
      "https://github.com/microsoft/onnxruntime/releases/download/v${AUTOREFRAME_ORT_VERSION}/onnxruntime-osx-universal2-${AUTOREFRAME_ORT_VERSION}.tgz"
    URL_HASH SHA256=49ae8e3a66ccb18d98ad3fe7f5906b6d7887df8a5edd40f49eb2b14e20885809
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
  )
  FetchContent_MakeAvailable(onnxruntime)
  set(ORT_INCLUDE_DIR "${onnxruntime_SOURCE_DIR}/include")
  set(ORT_LIBRARY "${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.${AUTOREFRAME_ORT_VERSION}.dylib")
  set(ORT_LICENSE "${onnxruntime_SOURCE_DIR}/LICENSE")
elseif(WIN32)
  FetchContent_Declare(
    onnxruntime
    URL
      "https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime.directml/${AUTOREFRAME_ORT_DML_VERSION}/microsoft.ml.onnxruntime.directml.${AUTOREFRAME_ORT_DML_VERSION}.nupkg"
    URL_HASH SHA256=a33ec2382b3c440bab74042a135733bb6e5085f293b908d3997688a58fe307e7
    DOWNLOAD_NAME onnxruntime-directml.zip
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
  )
  FetchContent_Declare(
    directml
    URL
      "https://api.nuget.org/v3-flatcontainer/microsoft.ai.directml/${AUTOREFRAME_DIRECTML_VERSION}/microsoft.ai.directml.${AUTOREFRAME_DIRECTML_VERSION}.nupkg"
    URL_HASH SHA256=4e7cb7ddce8cf837a7a75dc029209b520ca0101470fcdf275c1f49736a3615b9
    DOWNLOAD_NAME directml.zip
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
  )
  FetchContent_MakeAvailable(onnxruntime directml)
  set(ORT_INCLUDE_DIR "${onnxruntime_SOURCE_DIR}/build/native/include")
  set(ORT_LIBRARY "${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.lib")
  set(
    ORT_RUNTIME_FILES
    "${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime.dll"
    "${onnxruntime_SOURCE_DIR}/runtimes/win-x64/native/onnxruntime_providers_shared.dll"
    "${directml_SOURCE_DIR}/bin/x64-win/DirectML.dll"
  )
  set(ORT_LICENSE "${onnxruntime_SOURCE_DIR}/LICENSE")
else()
  FetchContent_Declare(
    onnxruntime
    URL
      "https://github.com/microsoft/onnxruntime/releases/download/v${AUTOREFRAME_ORT_VERSION}/onnxruntime-linux-x64-${AUTOREFRAME_ORT_VERSION}.tgz"
    URL_HASH SHA256=1fa4dcaef22f6f7d5cd81b28c2800414350c10116f5fdd46a2160082551c5f9b
    DOWNLOAD_EXTRACT_TIMESTAMP
    TRUE
  )
  FetchContent_MakeAvailable(onnxruntime)
  set(ORT_INCLUDE_DIR "${onnxruntime_SOURCE_DIR}/include")
  set(ORT_LIBRARY "${onnxruntime_SOURCE_DIR}/lib/libonnxruntime.so.${AUTOREFRAME_ORT_VERSION}")
  # Lets dpkg-shlibdeps resolve libonnxruntime.so.1 when building the .deb
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "${onnxruntime_SOURCE_DIR}/lib")
  set(ORT_LICENSE "${onnxruntime_SOURCE_DIR}/LICENSE")
endif()

# Link ONNX Runtime into `target` (headers + library) without any packaging.
function(autoreframe_link_onnxruntime target)
  target_include_directories(${target} SYSTEM PRIVATE "${ORT_INCLUDE_DIR}")
  if(WIN32)
    # Nothing is imported from onnxruntime.dll at link time: the bundled copy is
    # loaded by full path at runtime (LoadLibraryExW + OrtGetApiBase), so the old
    # onnxruntime.dll that Windows ships in System32 can never be picked up.
    target_compile_definitions(${target} PRIVATE AUTOREFRAME_HAVE_DML)
  else()
    target_link_libraries(${target} PRIVATE "${ORT_LIBRARY}")
  endif()
endfunction()

# Link ONNX Runtime into the OBS plugin and ship the runtime with it.
function(autoreframe_bundle_onnxruntime target)
  autoreframe_link_onnxruntime(${target})

  if(APPLE)
    target_sources(${target} PRIVATE "${ORT_LIBRARY}")
    set_source_files_properties("${ORT_LIBRARY}" PROPERTIES MACOSX_PACKAGE_LOCATION Frameworks)
    set_target_properties(
      ${target}
      PROPERTIES
        BUILD_RPATH "@loader_path/../Frameworks"
        INSTALL_RPATH "@loader_path/../Frameworks"
        XCODE_ATTRIBUTE_LD_RUNPATH_SEARCH_PATHS "@loader_path/../Frameworks"
    )
  elseif(WIN32)
    install(FILES ${ORT_RUNTIME_FILES} DESTINATION "${target}/bin/64bit")
    add_custom_command(
      TARGET ${target}
      POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/rundir/$<CONFIG>"
      COMMAND
        "${CMAKE_COMMAND}" -E copy_if_different ${ORT_RUNTIME_FILES} "${CMAKE_CURRENT_BINARY_DIR}/rundir/$<CONFIG>"
      COMMENT "Copy ONNX Runtime to rundir"
      VERBATIM
    )
  else()
    # The plugin looks for libonnxruntime.so.1 in obs-plugins/<target>/
    set_target_properties(${target} PROPERTIES INSTALL_RPATH "$ORIGIN/${target}" BUILD_RPATH "$ORIGIN/${target}")
    install(
      FILES "${ORT_LIBRARY}"
      DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-plugins/${target}"
      RENAME libonnxruntime.so.1
    )
  endif()
endfunction()
