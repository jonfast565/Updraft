# Does the .msi for old Windows ask for nothing newer than Windows Installer 1.1, which Windows 2000 came with? Part of the target updraft_old_msi.
#   powershell -File check-old-msi.ps1 FILE.msi
param([Parameter(Mandatory = $true)][string]$File)
$ErrorActionPreference = 'Stop'
$installer = New-Object -ComObject WindowsInstaller.Installer
function Call($on, $name, $with) { $on.GetType().InvokeMember($name, 'InvokeMethod', $null, $on, $with) }
function Get-Of($on, $name, $with) { $on.GetType().InvokeMember($name, 'GetProperty', $null, $on, $with) }
$database = Call $installer 'OpenDatabase' @((Resolve-Path $File).Path, 0)
$faults = @()

function Rows($query, $columns) {
  $view = Call $database 'OpenView' @($query)
  Call $view 'Execute' $null | Out-Null
  while ($row = Call $view 'Fetch' $null) { , @(1..$columns | ForEach-Object { Get-Of $row 'StringData' ([object[]]@([int]$_)) }) }
  Call $view 'Close' $null | Out-Null
}

$summary = Get-Of $database 'SummaryInformation' @(0)
$needs = Get-Of $summary 'Property' @(14)
if ($needs -gt 110) { $faults += "it asks for Windows Installer $needs, not 110" }
$system = Get-Of $summary 'Property' @(7)
if ($system -notmatch '^Intel;') { $faults += "it is for $system, not for Intel" }

# All that 1.1 has. MsiFileHash is newer, but only saves copying: 1.1 doesn't look at it. _Validation is for tools.
$known = @('_Validation', 'MsiFileHash') + ('ActionText AdminExecuteSequence AdminUISequence AdvtExecuteSequence AppId AppSearch BBControl Billboard Binary BindImage ' +
  'CCPSearch CheckBox Class ComboBox CompLocator Complus Component Condition Control ControlCondition ControlEvent CreateFolder CustomAction Dialog Directory DrLocator ' +
  'DuplicateFile Environment Error EventMapping Extension Feature FeatureComponents File FileSFPCatalog Font Icon IniFile IniLocator InstallExecuteSequence ' +
  'InstallUISequence IsolatedComponent LaunchCondition ListBox ListView LockPermissions Media MIME MoveFile ODBCAttribute ODBCDataSource ODBCDriver ' +
  'ODBCSourceAttribute ODBCTranslator Patch PatchPackage ProgId Property PublishComponent RadioButton Registry RegLocator RemoveFile RemoveIniFile RemoveRegistry ' +
  'ReserveCost SelfReg ServiceControl ServiceInstall SFPCatalog Shortcut Signature TextStyle TypeLib UIText Upgrade Verb').Split(' ')
$tables = @(Rows 'SELECT `Name` FROM `_Tables`' 1 | ForEach-Object { $_[0] })
$tables | Where-Object { $known -notcontains $_ } | ForEach-Object { $faults += "Windows Installer 1.1 has no table $_" }

if ($tables -contains 'CustomAction') {
  # 18: a program that the package installed. Others need a DLL or a script host. 0x3F: the kind, without how it runs
  Rows 'SELECT `Action`, `Type` FROM `CustomAction`' 2 | Where-Object { ([int]$_[1] -band 0x3F) -notin 18, 19, 51 } |
    ForEach-Object { $faults += "the action $($_[0]) is of kind $([int]$_[1] -band 0x3F)" }
}
if ($tables -contains 'RegLocator') {
  Rows 'SELECT `Signature_`, `Type` FROM `RegLocator`' 2 | Where-Object { [int]$_[1] -band 16 } | ForEach-Object { $faults += "$($_[0]) looks at a 64-bit registry" }
}
if ($tables -contains 'Component') {
  Rows 'SELECT `Component`, `Attributes` FROM `Component`' 2 | Where-Object { [int]$_[1] -band 0xFFFFFF00 } | ForEach-Object { $faults += "the component $($_[0]) has new attributes" }
}
if ($tables -contains 'Control') {
  Rows 'SELECT `Dialog_`, `Control`, `Type` FROM `Control`' 3 | Where-Object { $_[2] -eq 'Hyperlink' } | ForEach-Object { $faults += "$($_[0]) has a link, which is new in 5.0" }
}

if ($faults.Count -gt 0) {
  $faults | ForEach-Object { Write-Host "$File`: $_" }
  exit 1
}
Write-Host "$File asks for nothing newer than Windows Installer 1.1"
