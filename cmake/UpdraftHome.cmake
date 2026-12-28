# Where Updraft's own updates come from when no fleet says so (docs/self-update.md, HomeFleet). Without a root certificate a
# build offers no updates of its own. Whoever builds Updraft for themselves sets their own three.
set(UPDRAFT_HOME_REPOSITORY "jonfast565/Updraft" CACHE STRING "GitHub repository with Updraft's releases")
set(UPDRAFT_HOME_BRANCH "updates" CACHE STRING "Its branch with the trust file, the policy and the catalogue")
# The certificate itself, public, as in agent.json: what stands between BEGIN and END, on one line (updraftctl cert).
set(UPDRAFT_HOME_ROOT "" CACHE STRING "Root certificate whose fleet approves Updraft's releases")
