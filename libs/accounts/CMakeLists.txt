# Who may use the fleet server's admin API: accounts, sessions, the role table, and sign-in by password or through a
# company's OpenID Connect provider. Standard C++20 only. It decides nothing about machines: agents trust signed commands.
updraft_add_library(accounts
  SOURCES include/updraft/accounts/Role.h include/updraft/accounts/Roles.h src/Roles.cpp include/updraft/accounts/Access.h include/updraft/accounts/Endpoint.h include/updraft/accounts/EndpointTable.h src/EndpointTable.cpp include/updraft/accounts/ServerWord.h src/ServerWord.cpp
          include/updraft/accounts/AccountRules.h src/AccountRules.cpp include/updraft/accounts/RateLimiter.h src/RateLimiter.cpp
          include/updraft/accounts/SignInGuard.h src/SignInGuard.cpp include/updraft/accounts/WorkQueue.h src/WorkQueue.cpp
          include/updraft/accounts/AccountEvent.h include/updraft/accounts/Account.h include/updraft/accounts/AccountStore.h include/updraft/accounts/Session.h src/AccountStore.cpp
          include/updraft/accounts/AccountAdmin.h src/AccountAdmin.cpp include/updraft/accounts/AccessKey.h include/updraft/accounts/AccessKeyStore.h include/updraft/accounts/KeyScope.h include/updraft/accounts/KeyScopes.h src/AccessKey.cpp src/AccessKeyStore.cpp src/KeyScopes.cpp
          include/updraft/accounts/ClientGrant.h include/updraft/accounts/ClientGrantStore.h src/ClientGrant.cpp src/ClientGrantStore.cpp include/updraft/accounts/ClientMetadata.h src/ClientMetadata.cpp
          include/updraft/accounts/AuthorizeRequest.h include/updraft/accounts/OAuthAddress.h src/AuthorizeRequest.cpp src/OAuthAddress.cpp include/updraft/accounts/Waiting.h
          include/updraft/accounts/SignInMethod.h include/updraft/accounts/PasswordSignIn.h src/PasswordSignIn.cpp
          include/updraft/accounts/SsoConfig.h src/SsoConfig.cpp include/updraft/accounts/IdToken.h include/updraft/accounts/KeySet.h src/IdToken.cpp src/KeySet.cpp
          include/updraft/accounts/BoundedFetch.h src/BoundedFetch.cpp
          include/updraft/accounts/OidcDiscovery.h include/updraft/accounts/OidcProvider.h src/OidcDiscovery.cpp src/OidcProvider.cpp include/updraft/accounts/SsoSignIn.h src/SsoSignIn.cpp
  PUBLIC_LIBS Updraft::base Updraft::db Updraft::io Updraft::tls_openssl
  PRIVATE_LIBS Updraft::io_curl)
