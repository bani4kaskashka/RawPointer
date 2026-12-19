# Builds RawPointer.dll and zips it for Vortex / manual install:
#   Raw-Pointer-<version>.zip -> red4ext/plugins/RawPointer/{RawPointer.dll, scripts/RawPointer.reds}
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$cmake = Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools' -Recurse -Filter cmake.exe | Select-Object -First 1 -ExpandProperty FullName

& $cmake -S $root -B "$root\build" -G 'Visual Studio 17 2022' -A x64 | Out-Null
& $cmake --build "$root\build" --config Release
if ($LASTEXITCODE) { throw 'build failed' }

$version = (Select-String -Path "$root\src\main.cpp" -Pattern 'kVersion = "(.+)"').Matches[0].Groups[1].Value
$stage = "$root\dist\stage"
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
$plugin = New-Item -ItemType Directory -Force "$stage\red4ext\plugins\RawPointer\scripts"
Copy-Item "$root\build\Release\RawPointer.dll" "$stage\red4ext\plugins\RawPointer\"
Copy-Item "$root\scripts\RawPointer.reds" $plugin
$zip = "$root\dist\Raw-Pointer-$version.zip"
Remove-Item $zip -ErrorAction SilentlyContinue
# Entry by entry: Compress-Archive on PowerShell 5.1 writes backslash paths into the zip.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zip, 'Create')
Get-ChildItem $stage -Recurse -File | ForEach-Object {
    $name = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $_.FullName, $name)
}
$archive.Dispose()
Write-Host "built $zip"
