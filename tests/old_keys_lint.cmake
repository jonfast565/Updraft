# Lint: a machine trusts what its fleet's root certificate says (docs/central-control.md), and no other key setting comes back. Names of
# the old ones are looked for in code, examples and docs.
cmake_policy(SET CMP0057 NEW)   # if(... IN_LIST ...), which a script has only when it asks
set(names "\"public_key\"|command_keys|publisherKeys|publisher-key|trusted_keys|TrustedKeys|KeyKeeper|KeyChain|SignedDocument(::|\\.)|CommandKeys|KeyRotation|keys::Role|UPDRAFT_COMMAND_KEYS|key-chain\\.md|operator-keys\\.md|key rotation|/pubkey|--public-key|SETUP_PUBLIC_KEY|builtInPublicKey|`keygen`|updraftctl keygen|desk\\.key([^(a-zA-Z]|$)|machine-keys\\.json|DeskIdentity|SealedScriptPolicy|`keys\\.json`")
set(exempt
  "libs/keys/src/KeyRing.cpp"            # its own list of saved keys
  "apps/updraftctl/KeyCommand.cpp"       # key show --json
  "tests/legacy/tst_legacy.cpp"              # refuses the old setting
  "tests/keys/tst_keys.cpp"
  "docs/feature-ideas.md"                # history
  "docs/plan-live.md"
  "tests/gui/setup/tst_activation.cpp"   # refuses the old flag
  "tests/old_keys_lint.cmake")
file(GLOB_RECURSE files "${SRC}/libs/*" "${SRC}/apps/*" "${SRC}/tests/*" "${SRC}/tools/*" "${SRC}/installer/*" "${SRC}/cmake/*" "${SRC}/docs/*.md")
list(APPEND files "${SRC}/README.md" "${SRC}/CLAUDE.md")
list(LENGTH files count)
if(count LESS 500)
  message(FATAL_ERROR "only ${count} files found: is SRC right?")
endif()
foreach(f IN LISTS files)
  file(RELATIVE_PATH name "${SRC}" "${f}")
  if(name IN_LIST exempt OR NOT name MATCHES "\\.(h|cpp|mm|m|c|cmake|txt|md|py|sh|in|sample|json|golden|iss|wxs|ps1|yml)$")
    continue()
  endif()
  file(STRINGS "${f}" lines REGEX "${names}")
  if(lines)
    message(SEND_ERROR "${name} names the old key handling: ${lines}")
  endif()
endforeach()
