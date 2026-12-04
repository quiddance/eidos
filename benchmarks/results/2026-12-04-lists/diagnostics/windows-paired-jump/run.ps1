param([Parameter(Mandatory=$true)][string]$Root, [Parameter(Mandatory=$true)][string]$Library, [string]$Output='paired.json')
$ErrorActionPreference='Stop'
$Root=(Resolve-Path $Root).Path.Replace('\','/')
$Library=(Resolve-Path $Library).Path
$temporary=Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $temporary | Out-Null
try {
  $source="#define EIDOS_WINDOWS_MAIN `"$Root/backends/windows/main.cpp`"`n#include `"$($PSScriptRoot.Replace('\','/'))/paired.cpp`"`n"
  [IO.File]::WriteAllText("$temporary/main.cpp",$source)
  & cl /nologo /wd4716 /O2 /std:c++17 /EHsc /DUNICODE /D_UNICODE "/I$Root/include" "/I$Root/backends/windows" "/I$Root/benchmarks/native/windows" "$temporary/main.cpp" $Library user32.lib gdi32.lib advapi32.lib userenv.lib ws2_32.lib ntdll.lib bcrypt.lib synchronization.lib ole32.lib oleacc.lib uuid.lib shell32.lib "/Fo$temporary/main.obj" "/Fe$temporary/paired.exe" /link /MANIFEST:EMBED "/MANIFESTINPUT:$Root/backends/windows/eidos.manifest"
  if ($LASTEXITCODE) { throw 'Compilation failed' }
  $result=& "$temporary/paired.exe"
  if ($LASTEXITCODE) { throw 'Diagnostic failed' }
  [IO.File]::WriteAllText($Output,($result -join "`n"),[Text.UTF8Encoding]::new($false))
} finally {
  for ($attempt=0; $attempt -lt 20 -and (Test-Path $temporary); $attempt++) {
    Remove-Item $temporary -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $temporary) { Start-Sleep -Milliseconds 100 }
  }
}
