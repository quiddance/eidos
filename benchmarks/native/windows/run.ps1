param([string]$Source = '', [string]$Output = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../..").Path
$temporary = Join-Path ([IO.Path]::GetTempPath()) ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $temporary | Out-Null
try {
  if (-not $env:EIDOS_BENCH_VM_CONTEXT) { $machine=Get-CimInstance Win32_ComputerSystem; $env:EIDOS_BENCH_VM_CONTEXT="$($machine.Manufacturer) $($machine.Model)" }
  $revision = $env:EIDOS_BENCH_REVISION
  $dirty = 1
  if (-not $revision -and (Get-Command git -ErrorAction SilentlyContinue)) {
    $revision = (& git -C $root rev-parse HEAD 2>$null)
    $dirty = if ((& git -C $root status --porcelain 2>$null)) { 1 } else { 0 }
  }
  if (-not $revision) { $revision = 'unknown' }
  if ($env:EIDOS_BENCH_DIRTY) { $dirty = [int]$env:EIDOS_BENCH_DIRTY }
  $rust = (& rustc --version)
  if ($LASTEXITCODE) { throw 'Cannot identify Rust compiler' }
  $rustLiteral = $rust.Replace('\', '\\').Replace('"', '\"')
  $prefix = "#define EIDOS_BENCH_REVISION `"$revision`"`n#define EIDOS_BENCH_DIRTY $dirty`n#define EIDOS_BENCH_RUST `"$rustLiteral`"`n"
  $libraries = @('user32.lib','gdi32.lib')
  if ($Source) {
    $Source = (Resolve-Path $Source).Path.Replace('\','/')
    foreach ($file in @('main.cpp', 'host.h', 'canvas.h', 'eidos.manifest', 'eidos_ui.h')) {
      $expected = if ($file -eq 'eidos_ui.h') { "$root/include/$file" } else { "$root/backends/windows/$file" }
      $generated = "$Source/$file"
      if (-not (Test-Path -PathType Leaf $generated) -or
          (Get-FileHash $generated -Algorithm SHA256).Hash -ne (Get-FileHash $expected -Algorithm SHA256).Hash) {
        throw "Stale or modified generated file: $generated. Regenerate the native project with the CLI built from this repository before benchmarking."
      }
    }
    $config = Get-Content "$Source/eidos-build.json" -Raw | ConvertFrom-Json
    $target = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { "$root/target" }
    $triple = ((& rustc -vV | Select-String '^host: ').ToString() -replace '^host: ', '')
    $library = "$target/$triple/release/$($config.cargo_library).lib"
    if (-not (Test-Path $library)) { $library = "$target/release/$($config.cargo_library).lib" }
    $prefix += "#define EIDOS_WINDOWS_MAIN `"$Source/main.cpp`"`n#include `"$($PSScriptRoot.Replace('\','/'))/eidos.cpp`"`n"
    $libraries += @($library,'advapi32.lib','userenv.lib','ws2_32.lib','ntdll.lib','bcrypt.lib','synchronization.lib','ole32.lib','oleacc.lib','uuid.lib','shell32.lib')
  } else { $prefix += "#include `"$($PSScriptRoot.Replace('\','/'))/baseline.cpp`"`n" }
  [IO.File]::WriteAllText("$temporary/main.cpp",$prefix)
  $arguments = @('/nologo','/O2','/std:c++17','/EHsc','/DUNICODE','/D_UNICODE',"/I$root/include","/I$root/backends/windows","$temporary/main.cpp","/Fo$temporary/main.obj","/Fe$temporary/benchmark.exe") + $libraries + @('/link','/MANIFEST:EMBED',"/MANIFESTINPUT:$root/backends/windows/eidos.manifest")
  & cl @arguments | Out-Host
  if ($LASTEXITCODE) { throw "Native benchmark compilation failed: $LASTEXITCODE" }
  $result = & "$temporary/benchmark.exe"
  if ($LASTEXITCODE) { throw "Native benchmark failed: $LASTEXITCODE" }
  if ($Output) { [IO.File]::WriteAllText($Output,($result -join "`n"),[Text.UTF8Encoding]::new($false)) } else { $result }
} finally {
  for ($attempt=0; $attempt -lt 20 -and (Test-Path $temporary); $attempt++) {
    Remove-Item $temporary -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $temporary) { Start-Sleep -Milliseconds 100 }
  }
}
