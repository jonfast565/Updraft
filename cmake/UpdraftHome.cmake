# Where Updraft's own updates come from when no fleet says so (docs/self-update.md, HomeFleet). Without a root certificate a
# build offers no updates of its own. Whoever builds Updraft for themselves sets their own three.
set(UPDRAFT_HOME_REPOSITORY "jonfast565/Updraft" CACHE STRING "GitHub repository with Updraft's releases")
set(UPDRAFT_HOME_BRANCH "updates" CACHE STRING "Its branch with the trust file, the policy and the catalogue")
# The certificate itself, public, as in agent.json: what stands between BEGIN and END, on one line (updraftctl cert).
# Not in the cache: a build folder from before it was here, or from before it changed, would keep the old one.
if(NOT UPDRAFT_HOME_ROOT)
  set(UPDRAFT_HOME_ROOT "MIIBIzCB1qADAgECAhBKk4sZlOXQARWQVNWdyZsXMAUGAytlcDASMRAwDgYDVQQDDAdVcGRyYWZ0MB4XDTI2MTIyNzA4MjAwNFoXDTM2MTIyNTA4MjAwNFowEjEQMA4GA1UEAwwHVXBkcmFmdDAqMAUGAytlcAMhAICgy4SDz/JqJG8CBE51EgtoYrsuUAYSqdenwtM9z+j1o0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIChDAdBgNVHQ4EFgQUBHShm1NNFRfJ0FgcWJE+f+bj/ZwwBQYDK2VwA0EANaimdxEGXaz9UPHyC+l3YfHTyG+vijLrq9WZ16k5TT2yTUpudGNY2xx5KAl0ZF98dipi0qQnV3HncV6dsMcuBg==")
endif()
