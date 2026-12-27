@echo off
rem The build VM's first logon: network driver, then an SSH server that takes one key and no password.
mkdir C:\updraft-build 2>nul
call :main > C:\updraft-build\first-logon.log 2>&1
exit /b 0
:main
for %%d in (D E F G H) do if exist %%d:\NetKVM\w11\ARM64\netkvm.inf pnputil /add-driver %%d:\NetKVM\w11\ARM64\netkvm.inf /install
powercfg /change standby-timeout-ac 0
powercfg /change monitor-timeout-ac 0
powershell -NoProfile -Command "Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\PasswordLess\Device' DevicePasswordLessBuildVersion 0"
ping -n 20 127.0.0.1 >nul
for /l %%i in (1,1,5) do if not exist C:\Windows\System32\OpenSSH\sshd.exe powershell -NoProfile -Command "Add-WindowsCapability -Online -Name OpenSSH.Server~~~~0.0.1.0"
mkdir C:\ProgramData\ssh 2>nul
echo @KEY@> C:\ProgramData\ssh\administrators_authorized_keys
icacls C:\ProgramData\ssh\administrators_authorized_keys /inheritance:r /grant *S-1-5-32-544:F /grant *S-1-5-18:F
(
echo PasswordAuthentication no
echo KbdInteractiveAuthentication no
echo PubkeyAuthentication yes
echo Subsystem sftp sftp-server.exe
echo Match Group administrators
echo        AuthorizedKeysFile __PROGRAMDATA__/ssh/administrators_authorized_keys
) > C:\ProgramData\ssh\sshd_config
sc config sshd start= auto
net start sshd
netsh advfirewall firewall add rule name="ssh for the Mac" dir=in action=allow protocol=TCP localport=22
exit /b 0
