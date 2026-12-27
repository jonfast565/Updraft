# Brings C:\src to what vm.sh copied to C:\src.new. What differs gets the time of now: a file changed on the Mac while a build ran here
# would otherwise look older than its object, and never be built again.
$ErrorActionPreference = 'Stop'
$from = 'C:\src.new\'; $to = 'C:\src\'
[IO.Directory]::CreateDirectory($to) | Out-Null
$known = @{}
$sha = [Security.Cryptography.SHA256]::Create()
function Sum($path) { [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($path))) }
$changed = 0; $gone = 0
foreach ($file in [IO.Directory]::EnumerateFiles($from, '*', 'AllDirectories')) {
    $name = $file.Substring($from.Length); $known[$name] = $true; $old = $to + $name
    if ([IO.File]::Exists($old) -and (Sum $old) -eq (Sum $file)) { continue }
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($old)) | Out-Null
    [IO.File]::Copy($file, $old, $true)
    [IO.File]::SetLastWriteTimeUtc($old, [DateTime]::UtcNow)
    $changed++
}
foreach ($file in [IO.Directory]::GetFiles($to, '*', 'AllDirectories')) {
    $name = $file.Substring($to.Length)
    if ($name.StartsWith('build\') -or $known.ContainsKey($name)) { continue }
    [IO.File]::Delete($file); $gone++
}
"$changed files changed, $gone gone"
