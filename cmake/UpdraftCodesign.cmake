# Signs a program with the developer's own certificate after each build, when UPDRAFT_CODESIGN_IDENTITY names one. macOS then
# knows a rebuilt program as the same one and does not ask again whether it may read what it kept in the Keychain. Empty:
# the linker's ad-hoc signature stays, which is another one with every build.
set(UPDRAFT_CODESIGN_IDENTITY "" CACHE STRING "macOS: certificate to sign the window, the console, the packager and updraftctl with (security find-identity -v -p codesigning)")

function(updraft_codesign target)
  if(NOT APPLE OR NOT UPDRAFT_CODESIGN_IDENTITY)
    return()
  endif()
  get_target_property(bundle ${target} MACOSX_BUNDLE)
  set(what "$<TARGET_FILE:${target}>")
  if(bundle)
    set(what "$<TARGET_BUNDLE_DIR:${target}>")
    # The signature covers it, and a new version may change nothing else.
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Info.plist")
  endif()
  add_custom_command(TARGET ${target} POST_BUILD COMMAND /usr/bin/codesign --force --sign "${UPDRAFT_CODESIGN_IDENTITY}" "${what}" VERBATIM)
endfunction()
