// +--------------------------------------------------------------------------------------------------+
// | File:        RootText.h                                                                          |
// | Description: A fixed root certificate for configs that are only read; its private key was thrown |
// |              away.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A root certificate for configs that are only read. Its private key was thrown away; TestFleet makes one that can
// sign.
#define UPDRAFT_TEST_ROOT "MIIBHTCB0KADAgECAhAGA8Ik5bQIccryF598Q8gJMAUGAytlcDAPMQ0wCwYDVQQDDARBY21lMB4XDTI2MTIyNDAzMjUzNloXDTM2MTIyMTA0MjUzNlowDzENMAsGA1UEAwwEQWNtZTAqMAUGAytlcAMhADaiV/Hl2eSR43ylaJa6QlzPPF4FW0tXD1d+XR8tZzI/o0IwQDAPBgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIChDAdBgNVHQ4EFgQU/HDYpEC/+SlC/JNydxT7cFlsrdIwBQYDK2VwA0EAR+NgKeEd53KF0vl4o/PFcFiYjBP+ECx8NAnJsC1iMODWrmVqVLgbyCxl214hwdHQQHyqpnBh5/It1ysibacNAg=="
