# End-to-end smoke test of the CLI: lint -> package -> inspect -> dry run -> run -> uninstall.
# Usage: cmake -DUPDRAFTCTL=<exe> -DEXAMPLE=<examples/hello-app> -DWORK=<dir> -P smoke_updraftctl.cmake
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}/sb/home")
file(WRITE "${WORK}/nobody" "")   # what a question gets for an answer; without it a child would wait at the caller's terminal

function(ctl expect_rc)
  execute_process(COMMAND "${UPDRAFTCTL}" ${ARGN} INPUT_FILE "${WORK}/nobody" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE errout ENCODING UTF-8)
  if(NOT rc EQUAL ${expect_rc})
    message(FATAL_ERROR "updraftctl ${ARGN}\nexpected exit ${expect_rc}, got ${rc}\n${out}\n${errout}")
  endif()
  set(CTL_OUT "${out}" PARENT_SCOPE)
  set(CTL_ERR "${errout}" PARENT_SCOPE)
endfunction()

function(expect_contains text needle what)
  string(FIND "${text}" "${needle}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "${what}: expected to find '${needle}' in:\n${text}")
  endif()
endfunction()

set(script "${EXAMPLE}/hello.uds")
set(payload "${EXAMPLE}/payload")

ctl(0 lint "${script}")
expect_contains("${CTL_OUT}" "ok" "lint")

ctl(0 compile "${script}" --payload "${payload}" -o "${WORK}/hello.udsc")
ctl(0 inspect "${WORK}/hello.udsc")
expect_contains("${CTL_OUT}" "hello-app 1.0.0" "inspect udsc")

ctl(0 package "${script}" --payload "${payload}" -o "${WORK}/hello.upkg")
ctl(0 inspect "${WORK}/hello.upkg")
expect_contains("${CTL_OUT}" "hello-app 1.0.0" "inspect upkg")
expect_contains("${CTL_OUT}" "bin/hello" "inspect upkg entries")

# building twice is byte-identical
ctl(0 package "${script}" --payload "${payload}" -o "${WORK}/hello2.upkg")
file(SHA256 "${WORK}/hello.upkg" h1)
file(SHA256 "${WORK}/hello2.upkg" h2)
if(NOT h1 STREQUAL h2)
  message(FATAL_ERROR "package build is not deterministic")
endif()

# package signatures for installers run by hand
ctl(0 cert root "Smoke" --out "${WORK}/root.pem" --key-out "${WORK}/root.key")
ctl(0 cert request builds --out "${WORK}/builds.csr" --key-out "${WORK}/pub.key")
# whoever made a key reads out its fingerprint, and whoever has the root types it
function(read_out into)
  string(REGEX MATCH "this fingerprint: ([0-9a-f]+)" _ "${CTL_OUT}")
  string(SUBSTRING "${CMAKE_MATCH_1}" 0 8 first)
  set(${into} --fingerprint "${first}" PARENT_SCOPE)
endfunction()
read_out(builds_key)
set(fleet --root "${WORK}/root.pem" --trust "${WORK}/trust.json")
ctl(0 cert issue "${WORK}/builds.csr" ${builds_key} --service --may policy ${fleet} --root-key "${WORK}/root.key")
ctl(1 approve-package "${WORK}/hello.upkg" --key "${WORK}/pub.key" ${fleet})   # that account publishes no releases
ctl(0 cert allow builds --may release ${fleet} --root-key "${WORK}/root.key")
ctl(0 approve-package "${WORK}/hello.upkg" --key "${WORK}/pub.key" ${fleet})
if(NOT EXISTS "${WORK}/hello.upkg.sig")
  message(FATAL_ERROR "approve-package wrote no .sig")
endif()
file(READ "${WORK}/hello.upkg.sig" sig)
expect_contains("${sig}" "trust_signature" "the trust file goes with the package signature")
ctl(1 approve-package "${WORK}/missing.upkg" --key "${WORK}/pub.key" ${fleet})

# a policy whose approver was revoked: no edit goes on top of it until somebody looked through it and approves it again
set(policy --file "${WORK}/channels.json" ${fleet})
ctl(0 cert request kim --out "${WORK}/kim.csr" --key-out "${WORK}/kim.key")
read_out(kim_key)
ctl(0 cert issue "${WORK}/kim.csr" ${kim_key} --may policy ${fleet} --root-key "${WORK}/root.key")
ctl(0 cert request alex --out "${WORK}/alex.csr" --key-out "${WORK}/alex.key")
read_out(alex_key)
ctl(0 cert issue "${WORK}/alex.csr" ${alex_key} --may policy ${fleet} --root-key "${WORK}/root.key")
ctl(0 policy expire 30 ${policy} --key "${WORK}/kim.key")
ctl(0 cert revoke kim ${fleet} --root-key "${WORK}/root.key")
ctl(1 policy expire 20 ${policy} --key "${WORK}/alex.key")
expect_contains("${CTL_ERR}" "policy approve-again" "what to do about a revoked approver")
ctl(1 policy approve-again ${policy} --key "${WORK}/alex.key")   # nobody answers
expect_contains("${CTL_OUT}" "\"expires\"" "what would be approved is shown")
expect_contains("${CTL_OUT}" "does not verify" "and why it is asked")
ctl(0 policy approve-again ${policy} --key "${WORK}/alex.key" --yes)
ctl(0 policy approve-again ${policy} --key "${WORK}/alex.key")   # it verifies: nothing to ask
ctl(0 policy expire 20 ${policy} --key "${WORK}/alex.key")

set(common --sandbox "${WORK}/sb" --instdir "${WORK}/sb/inst")

# dry run touches nothing
ctl(0 run "${WORK}/hello.upkg" ${common} --dry-run)
if(EXISTS "${WORK}/sb/inst")
  message(FATAL_ERROR "dry run created the install directory")
endif()

ctl(0 run "${WORK}/hello.upkg" ${common} --save-log "${WORK}/hello.log")
expect_contains("${CTL_OUT}" "Installing Hello App 1.0.0" "run output")
foreach(f bin/hello share/README.txt share/hello.ini share/install-info.json)
  if(NOT EXISTS "${WORK}/sb/inst/${f}")
    message(FATAL_ERROR "missing installed file ${f}")
  endif()
endforeach()
if(EXISTS "${WORK}/sb/inst/data")
  message(FATAL_ERROR "the optional section was installed by default")
endif()
file(READ "${WORK}/sb/inst/share/hello.ini" ini)
expect_contains("${ini}" "installed_by=Hello App 1.0.0" "ini edit")

ctl(0 uninstall "${WORK}/hello.upkg" ${common} --log "${WORK}/hello.log")
file(GLOB_RECURSE leftovers LIST_DIRECTORIES false "${WORK}/sb/*")
if(leftovers)
  set(shown "")
  foreach(f IN LISTS leftovers)
    file(READ "${f}" text LIMIT 2000)
    string(APPEND shown "\n${f}:\n${text}")
  endforeach()
  file(READ "${WORK}/hello.log" saved)
  message(FATAL_ERROR "files left after uninstall:${shown}\nuninstall said:\n${CTL_OUT}\n${CTL_ERR}\nthe install log:\n${saved}")
endif()
if(EXISTS "${WORK}/sb/inst")
  message(FATAL_ERROR "install directory left after uninstall")
endif()

# optional section on request, upgrade mode
ctl(0 run "${WORK}/hello.upkg" ${common} --sections SEC_DATA --mode upgrade --prev 0.9.0)
expect_contains("${CTL_OUT}" "Upgrading Hello App from 0.9.0" "upgrade output")
if(NOT EXISTS "${WORK}/sb/inst/data/sample.txt")
  message(FATAL_ERROR "requested section was not installed")
endif()

# error paths: exit code 1 with diagnostics, usage errors exit 2
file(WRITE "${WORK}/bad.uds" "Name \"x\"\nVersion \"nope\"\n")
ctl(1 lint "${WORK}/bad.uds")
expect_contains("${CTL_ERR}" "bad.uds:2" "diagnostic location")
ctl(2 package "${script}")
ctl(2 bogus-command)

# lint --json: machine-readable diagnostics (the VS Code extension reads these)
ctl(0 lint --json "${script}")
expect_contains("${CTL_OUT}" "[]" "lint --json clean")
ctl(1 lint --json "${WORK}/bad.uds")
expect_contains("${CTL_OUT}" "\"severity\":\"error\"" "lint --json error")
expect_contains("${CTL_OUT}" "\"line\":2" "lint --json line")

# run --trace: every instruction with its result; the Activation key never appears
file(WRITE "${WORK}/trace.uds" "Product \"tr\"\nName \"Tr\"\nVersion 1.0.0\nInstallDir \"$LOCALAPPDATA/Tr\"\nVar KEY\nVar MODE\n"
  "Page custom \"lic\" \"License\"\n  Field text KEY \"Key\"\nPageEnd\n"
  "Activation \"https://licensing.example.com/v1/activate\" /page lic /key KEY\n"
  "Section \"Main\"\n  StrCpy $MODE \"fast\"\n  \${If} $MODE == \"fast\"\n    FileWrite \"$INSTDIR/k.txt\" \"key=$KEY\"\n  \${EndIf}\n"
  "  Rename \"$INSTDIR/missing.txt\" \"$INSTDIR/other.txt\"\nSectionEnd\n")
ctl(1 run "${WORK}/trace.uds" --sandbox "${WORK}/sbt" --set KEY=SECRET-1234-ABCD --trace --break-on-fail --trace-json "${WORK}/trace.jsonl")
expect_contains("${CTL_OUT}" "trace.uds:12  StrCpy \"MODE\" \"fast\" → ok" "trace op line")
expect_contains("${CTL_OUT}" "$MODE = \"fast\"" "trace variable change")
expect_contains("${CTL_OUT}" "If → true" "trace condition")
expect_contains("${CTL_OUT}" "(journal +1)" "trace journal rows")
expect_contains("${CTL_OUT}" "→ FAILED" "trace failure")
expect_contains("${CTL_OUT}" "--- stopped at trace.uds:16" "break-on-fail")
file(READ "${WORK}/trace.jsonl" tj)
expect_contains("${tj}" "\"kind\":\"if\"" "trace json")
foreach(text IN ITEMS "${CTL_OUT}" "${CTL_ERR}" "${tj}")
  string(FIND "${text}" "SECRET-1234-ABCD" leak)
  if(NOT leak EQUAL -1)
    message(FATAL_ERROR "the license key appears in the trace:\n${text}")
  endif()
endforeach()

# the VS Code grammar in the repository is the one the op table generates
if(GRAMMAR)
  ctl(0 grammar --vscode -o "${WORK}/uds.tmLanguage.json")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${WORK}/uds.tmLanguage.json" "${GRAMMAR}" RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "tools/vscode-uds/syntaxes/uds.tmLanguage.json is out of date; run: updraftctl grammar --vscode -o ${GRAMMAR}")
  endif()
endif()
# an example VM and the profile that installs it have one MAC, or the VM finds nothing to install
foreach(hypervisor IN ITEMS fusion utm libvirt hyperv virtualbox proxmox)
  foreach(guest IN ITEMS debian windows)
    set(dir "${WORK}/vm-${hypervisor}-${guest}")
    file(REMOVE_RECURSE "${dir}")
    ctl(0 fleet vm example --hypervisor ${hypervisor} --guest ${guest} --dir "${dir}")
    file(READ "${dir}/vms.json" vms)
    file(READ "${dir}/profiles.json" profiles)
    string(JSON vm_mac GET "${vms}" vms 0 mac)
    string(JSON profile_mac GET "${profiles}" profiles 0 mac)
    if(NOT vm_mac STREQUAL profile_mac)
      message(FATAL_ERROR "${hypervisor} ${guest}: the VM has ${vm_mac}, its profile ${profile_mac}")
    endif()
  endforeach()
endforeach()
message(STATUS "updraftctl smoke test passed")
