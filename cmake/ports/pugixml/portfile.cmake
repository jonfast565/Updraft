# vcpkg's own pugixml port without its C++ stream and string functions, which Updraft does not use: they are what ties its
# objects to one build of the MSVC runtime. Without them both the self-contained Windows programs, with the static runtime
# (cmake/UpdraftStaticRuntime.cmake), and everything else, with the DLLs, can link it. An overlay port rather than a triplet
# of our own, which would rebuild every library.
string(APPEND VCPKG_CXX_FLAGS " -DPUGIXML_NO_STL -D_ALLOW_RUNTIME_LIBRARY_MISMATCH")
string(APPEND VCPKG_C_FLAGS " ")

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO zeux/pugixml
    REF "v${VERSION}"
    SHA512 a550e18c998d4eb7eaadcfe4db7e5616b95e04315fb571563625be1882a54a8e9ac710de79d9451f9dddea8600c898487f2d067d0916dd7abc6e3e29a1624e0b
    HEAD_REF master
)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}" OPTIONS -DPUGIXML_BUILD_TESTS=OFF)
vcpkg_cmake_install()
vcpkg_copy_pdbs()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/${PORT})
vcpkg_fixup_pkgconfig()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.md")
