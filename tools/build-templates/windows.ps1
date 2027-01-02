# Makes the Windows VM it runs in the template of a build pool (docs/build-pool.md). As an administrator, in the VM, once
# your build tools (Git, a compiler) and the guest tools of the virtio-win disc are installed:
#   powershell -ExecutionPolicy Bypass -File windows.ps1 [-Runner FILE -Sha256 HEX]
# -Runner: an archive of GitHub's runner you have already.
# A copy of the template waits for a registration from the VM's host, does one job with it and shuts down.
param([string]$Runner = "", [string]$Sha256 = "")
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

function Say($text) { Write-Host "== $text" }
function Fail($text) { Write-Host "error: $text"; exit 1 }
function Run($program) { & $program @args | Out-Null; if ($LASTEXITCODE -ne 0) { Fail "$program $($args[0]) ended with $LASTEXITCODE" } }

$me = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Fail "run this as an administrator" }
if ($Runner -and -not $Sha256) { Fail "-Runner needs -Sha256, too" }
if (-not (Get-Service QEMU-GA -ErrorAction SilentlyContinue)) { Fail "the guest agent is missing: run virtio-win-guest-tools.exe from the virtio-win disc" }
$kind = switch ($env:PROCESSOR_ARCHITECTURE) { "AMD64" { "x64" } "ARM64" { "arm64" } default { Fail "GitHub has no runner for this processor" } }

$work = Join-Path $env:TEMP ("updraft-" + [Guid]::NewGuid())
New-Item -ItemType Directory $work | Out-Null

if (-not $Runner) {
    Say "GitHub's runner"
    $release = Invoke-RestMethod -UseBasicParsing https://api.github.com/repos/actions/runner/releases/latest
    $version = $release.tag_name -replace "^v", ""
    if ($version -notmatch "^\d+\.\d+\.\d+$") { Fail "GitHub's answer names no version" }
    $name = "actions-runner-win-$kind-$version.zip"
    $Sha256 = ($release.assets | Where-Object { $_.name -eq $name }).digest -replace "^sha256:", ""
    $Runner = Join-Path $work $name
    Invoke-WebRequest -UseBasicParsing "https://github.com/actions/runner/releases/download/v$version/$name" -OutFile $Runner
}
if ($Sha256 -notmatch "^[0-9a-fA-F]{64}$") { Fail "there is no SHA-256 to check the runner with" }
if ((Get-FileHash -Algorithm SHA256 $Runner).Hash -ne $Sha256) { Fail "the runner is not the file its SHA-256 is for" }

Say "A user without rights for the jobs"
# Nobody knows this password, and each job gets a new one.
$bytes = New-Object byte[] 24
[Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
$password = ConvertTo-SecureString ("aA1!" + [Convert]::ToBase64String($bytes)) -AsPlainText -Force
if (Get-LocalUser runner -ErrorAction SilentlyContinue) { Set-LocalUser runner -Password $password }
else { New-LocalUser runner -Password $password -PasswordNeverExpires -UserMayNotChangePassword | Out-Null }
$sid = (Get-LocalUser runner).SID.Value
if (-not (Get-LocalGroupMember -SID S-1-5-32-545 | Where-Object { $_.SID.Value -eq $sid })) { Add-LocalGroupMember -SID S-1-5-32-545 -Member runner }

# A task may only run as this user with the right to log on as a batch job.
$policy = Join-Path $work "rights.inf"
Run secedit /export /areas USER_RIGHTS /cfg $policy
$lines = Get-Content $policy
if (-not ($lines -match "^SeBatchLogonRight.*$sid")) {
    if ($lines -match "^SeBatchLogonRight") { $lines = $lines -replace "^(SeBatchLogonRight.*)$", "`$1,*$sid" }
    else { $lines = $lines -replace "^\[Privilege Rights\]$", "[Privilege Rights]`r`nSeBatchLogonRight = *$sid" }
    Set-Content -Encoding Unicode $policy $lines
    Run secedit /configure /areas USER_RIGHTS /db (Join-Path $work "rights.sdb") /cfg $policy
}

if (Test-Path C:\runner) { Remove-Item -Recurse -Force C:\runner }
New-Item -ItemType Directory C:\runner | Out-Null
Expand-Archive $Runner C:\runner
if (-not (Test-Path C:\runner\run.cmd)) { Fail "that archive holds no runner" }
Run icacls C:\runner /grant "*${sid}:(OI)(CI)M" /q

Say "The task that takes one job"
# Administrators and the system alone: in ProgramData everybody could put files otherwise.
$home_ = "C:\ProgramData\UpdraftBuild"
New-Item -ItemType Directory -Force $home_ | Out-Null
Run icacls $home_ /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" /q
Remove-Item -Force (Join-Path $home_ "registration") -ErrorAction SilentlyContinue

Set-Content -Encoding ASCII (Join-Path $home_ "one-job.ps1") @'
# Waits for the registration the host writes, takes it away, and does one job with it as a user without rights. Then off,
# whatever happened.
$ErrorActionPreference = "Stop"
$file = "C:\ProgramData\UpdraftBuild\registration"
try {
    $last = ""
    while ($true) { # whole once it stays the same for a second
        $now = ""
        try { if (Test-Path $file) { $now = [IO.File]::ReadAllText($file).Trim() } } catch { }
        if ($now -and $now -eq $last) { break }
        $last = $now
        Start-Sleep 1
    }
    Remove-Item -Force $file

    $bytes = New-Object byte[] 24
    [Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    $password = "aA1!" + [Convert]::ToBase64String($bytes)
    Set-LocalUser runner -Password (ConvertTo-SecureString $password -AsPlainText -Force)

    # Handed over in a folder only that user can read, as arguments can be read by every process.
    $sid = (Get-LocalUser runner).SID.Value
    New-Item -ItemType Directory -Force C:\runner-job | Out-Null
    icacls C:\runner-job /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*${sid}:(OI)(CI)M" /q | Out-Null
    [IO.File]::WriteAllText("C:\runner-job\registration", $now)
    [IO.File]::WriteAllText("C:\runner-job\job.cmd", "@echo off`r`nset /p ACTIONS_RUNNER_INPUT_JITCONFIG=<C:\runner-job\registration`r`ndel C:\runner-job\registration`r`ncd /d C:\runner`r`ncall run.cmd`r`n")

    $action = New-ScheduledTaskAction -Execute "$env:SystemRoot\System32\cmd.exe" -Argument "/c C:\runner-job\job.cmd"
    $settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
    Register-ScheduledTask -Force -TaskName UpdraftJob -Action $action -Settings $settings -User "$env:COMPUTERNAME\runner" -Password $password | Out-Null
    Start-ScheduledTask UpdraftJob
    do { Start-Sleep 2 } while ((Get-ScheduledTask UpdraftJob).State -in "Queued", "Running")
}
catch { $_ | Out-File C:\ProgramData\UpdraftBuild\failed.txt }
finally { shutdown.exe /s /f /t 0 }
'@

$action = New-ScheduledTaskAction -Execute "powershell.exe" -Argument "-NoProfile -NonInteractive -ExecutionPolicy Bypass -File $home_\one-job.ps1"
$settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit ([TimeSpan]::Zero) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
# Registered, not started: it begins with the next start, which is a copy's.
Register-ScheduledTask -Force -TaskName UpdraftBuild -Action $action -Settings $settings -Trigger (New-ScheduledTaskTrigger -AtStartup) -User "S-1-5-18" -RunLevel Highest | Out-Null

Say "Nothing that gets in a build's way"
$update = "HKLM:\SOFTWARE\Policies\Microsoft\Windows\WindowsUpdate\AU"
New-Item -Force $update | Out-Null
Set-ItemProperty $update NoAutoUpdate 1 -Type DWord
Run powercfg /change standby-timeout-ac 0
Run powercfg /hibernate off
Set-ItemProperty "HKLM:\SYSTEM\CurrentControlSet\Control\FileSystem" LongPathsEnabled 1 -Type DWord
Remove-Item -Recurse -Force $work

Say "Done. Now shut it down and make it a template on the host: qm template NUMBER"
