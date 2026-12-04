param([Parameter(Mandatory=$true)][string]$Executable)
$ErrorActionPreference = 'Stop'
$Executable = (Resolve-Path $Executable).Path
$source = Join-Path $PSScriptRoot 'check-windows-showcase.cpp'
Get-Command cl -ErrorAction Stop | Out-Null
$temporary = Join-Path ([System.IO.Path]::GetTempPath()) ('eidos-uia-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $temporary | Out-Null
Push-Location $temporary
try {
  & cl /nologo /EHsc $source ole32.lib oleaut32.lib user32.lib /Fe:check.exe
  if ($LASTEXITCODE -ne 0) { throw 'Native UI Automation check failed to compile' }
  & (Join-Path $temporary 'check.exe') $Executable
  if ($LASTEXITCODE -ne 0) { throw 'Native UI Automation check failed' }
} finally {
  Pop-Location
  Remove-Item -Recurse -Force $temporary
}
