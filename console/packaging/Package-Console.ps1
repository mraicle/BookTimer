[CmdletBinding()]
param(
    [string] $Msys2Root = 'C:\msys64',
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9-]{0,39}$')] [string] $ReleaseName = 'release-01',
    [ValidateRange(1, 32)] [int] $Jobs = 5
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$work = Join-Path $project 'build\c3'
$build = Join-Path $work 'portable-build'
$output = Join-Path $work $ReleaseName
$ucrt = Join-Path (Resolve-Path -LiteralPath $Msys2Root).Path 'ucrt64'
$bin = Join-Path $ucrt 'bin'
$pacman = Join-Path $Msys2Root 'usr\bin\pacman.exe'

function Invoke-Checked([string] $Program, [string[]] $Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed with exit code $LASTEXITCODE." }
}

function New-Zip([string] $Folder, [string] $Path) {
    $prefix = Split-Path -Leaf $Folder
    $time = [DateTimeOffset]::Parse('2000-01-01T00:00:00Z')
    $stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            $zip.CreateEntry("$prefix/").LastWriteTime = $time
            $entries = Get-ChildItem -LiteralPath $Folder -Recurse | Sort-Object FullName
            foreach ($item in $entries) {
                $relative = $item.FullName.Substring($Folder.Length + 1).Replace('\', '/')
                if ($item.PSIsContainer) {
                    $zip.CreateEntry("$prefix/$relative/").LastWriteTime = $time
                    continue
                }
                $entry = $zip.CreateEntry("$prefix/$relative", [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $time
                $inputStream = [IO.File]::OpenRead($item.FullName)
                try {
                    $target = $entry.Open()
                    try { $inputStream.CopyTo($target) } finally { $target.Dispose() }
                } finally { $inputStream.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $stream.Dispose() }
}

if (Test-Path -LiteralPath $output) { throw 'Choose a new release name. Existing output is kept.' }
$versions = [ordered]@{
    'gcc' = '16.2.0-7'
    'libgcc' = '16.2.0-7'
    'libstdc++' = '16.2.0-7'
    'binutils' = '2.47-5'
    'libwinpthread' = '14.0.0.r598.ge3d18511f-1'
    'winpthreads' = '14.0.0.r598.ge3d18511f-1'
    'crt' = '14.0.0.r598.ge3d18511f-1'
    'headers' = '14.0.0.r598.ge3d18511f-1'
    'sqlite' = '3.54.1-2'
    'libsodium' = '1.0.22-3'
}
$packageVersions = foreach ($item in $versions.GetEnumerator()) {
    $package = "mingw-w64-ucrt-x86_64-$($item.Key)"
    $actual = Invoke-Checked $pacman @('-Q', $package)
    if ($actual -cne "$package $($item.Value)") { throw "Expected $package $($item.Value). Found $actual." }
    $actual
}

$oldPath = $env:Path
try {
    $env:Path = "$bin;$oldPath"
    Invoke-Checked (Join-Path $bin 'cmake.exe') @(
        '-S', $project, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DBOOKTIMER_CONSOLE_PORTABLE=ON', '-DBUILD_TESTING=ON',
        "-DCMAKE_CXX_COMPILER=$bin/g++.exe", "-DCMAKE_MAKE_PROGRAM=$bin/ninja.exe",
        "-DCMAKE_PREFIX_PATH=$ucrt", "-DPKG_CONFIG_EXECUTABLE=$bin/pkg-config.exe"
    )
    Invoke-Checked (Join-Path $bin 'cmake.exe') @('--build', $build, '--parallel', "$Jobs")
    Invoke-Checked (Join-Path $bin 'ctest.exe') @('--test-dir', $build, '--output-on-failure')

    $ftxui = Join-Path $build '_deps\ftxui-src'
    $ftxuiCommit = Invoke-Checked 'git.exe' @('-C', $ftxui, 'rev-parse', 'HEAD')
    $expectedCommit = 'f921fad208912747c17d129a8ef75ec7624b6eec'
    if ($ftxuiCommit -cne $expectedCommit) { throw 'FTXUI checkout does not match the release pin.' }
    Invoke-Checked 'git.exe' @('-C', $ftxui, 'apply', '--reverse', '--check',
        (Join-Path $project 'cmake\ftxui-windows-mouse.patch'))

    # Walk the PE imports of the executable and the dependency DLLs themselves.
    $exe = Join-Path $build 'booktimer-console.exe'
    $expectedDlls = @('libsodium-26.dll', 'libsqlite3-0.dll')
    $pending = [Collections.Generic.Queue[string]]::new()
    $pending.Enqueue($exe)
    $runtime = @()
    $importLines = @()
    while ($pending.Count) {
        $binary = $pending.Dequeue()
        $pe = Invoke-Checked (Join-Path $bin 'objdump.exe') @('-f', '-p', $binary)
        if (-not ($pe -match 'file format pei-x86-64')) { throw "Expected a Windows x64 PE at $binary." }
        $imports = foreach ($line in $pe) {
            if ($line -match '^\s*DLL Name:\s*(\S+)\s*$') { $Matches[1].ToLowerInvariant() }
        }
        $importLines += "$(Split-Path -Leaf $binary) imports: $($imports -join ', ')"
        foreach ($dll in $imports) {
            if ($dll -in @('kernel32.dll', 'advapi32.dll') -or $dll -like 'api-ms-win-crt-*.dll') { continue }
            if ($dll -notin $expectedDlls) { throw "Unreviewed runtime DLL $dll. Review its imports and licensing first." }
            if ($dll -notin $runtime) {
                $runtime += $dll
                $pending.Enqueue((Join-Path $bin $dll))
            }
        }
    }
    if ((@($runtime | Sort-Object) -join ',') -cne ($expectedDlls -join ',')) {
        throw 'The portable runtime DLL set has changed.'
    }

    $null = New-Item -ItemType Directory -Path $output
    $portable = (New-Item -ItemType Directory -Path (Join-Path $output 'BookTimer-Console-Windows-x64')).FullName
    $source = (New-Item -ItemType Directory -Path (Join-Path $output 'BookTimer-Console-Source')).FullName
    $licenses = (New-Item -ItemType Directory -Path (Join-Path $portable 'licenses')).FullName
    $null = New-Item -ItemType Directory -Path (Join-Path $portable 'console-data')
    Copy-Item -LiteralPath $exe -Destination $portable
    foreach ($dll in $runtime) { Copy-Item -LiteralPath (Join-Path $bin $dll) -Destination $portable }
    foreach ($file in @('Start BookTimer.cmd', 'Set Up Provider.cmd', 'Start Demo.cmd', 'Quick Start.txt')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $portable
    }
    Copy-Item -LiteralPath (Join-Path $project 'PRESENTATION.md') -Destination $portable
    Copy-Item -LiteralPath (Join-Path $ftxui 'LICENSE') -Destination (Join-Path $licenses 'FTXUI.txt')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Third-Party.txt') -Destination $licenses
    $notices = [ordered]@{
        'SQLite.txt' = 'sqlite/LICENSE'
        'libsodium.txt' = 'libsodium/LICENSE'
        'GCC-GPLv3.txt' = 'libgcc/COPYING3'
        'GCC-Runtime-Exception.txt' = 'libgcc/COPYING.RUNTIME'
        'winpthreads.txt' = 'libwinpthread/COPYING'
        'MinGW-w64-COPYING.txt' = 'crt/COPYING'
        'MinGW-w64-runtime.txt' = 'crt/COPYING.MinGW-w64-runtime.txt'
        'MinGW-w64.txt' = 'crt/COPYING.MinGW-w64.txt'
    }
    foreach ($notice in $notices.GetEnumerator()) {
        Copy-Item -LiteralPath (Join-Path $ucrt "share/licenses/$($notice.Value)") -Destination (Join-Path $licenses $notice.Key)
    }

    # Explicit source inputs keep databases, generated files and the Web Edition out.
    foreach ($file in @('CMakeLists.txt', 'README.md', 'BUILDING.md', 'PRESENTATION.md')) {
        Copy-Item -LiteralPath (Join-Path $project $file) -Destination $source
    }
    foreach ($group in @('src', 'cmake', 'tests', 'packaging', 'screenshots')) {
        $from = Join-Path $project $group
        $to = (New-Item -ItemType Directory -Path (Join-Path $source $group)).FullName
        foreach ($item in (Get-ChildItem -LiteralPath $from -File)) {
            if ($item.Extension -in @('.cpp', '.hpp', '.in', '.sql', '.cmake', '.patch', '.py', '.ps1', '.cmd', '.txt', '.png')) {
                Copy-Item -LiteralPath $item.FullName -Destination $to
            }
        }
    }
    Copy-Item -LiteralPath $licenses -Destination $source -Recurse

    $cmakeVersion = (Invoke-Checked (Join-Path $bin 'cmake.exe') @('--version'))[0]
    $ninjaVersion = Invoke-Checked (Join-Path $bin 'ninja.exe') @('--version')
    $patchHash = (Get-FileHash -LiteralPath (Join-Path $project 'cmake\ftxui-windows-mouse.patch')).Hash.ToLowerInvariant()
    $manifest = @('BookTimer Console Edition 1.0.0 Windows x64 Release', $cmakeVersion, "Ninja $ninjaVersion",
        "FTXUI 7.0.3 $ftxuiCommit", "FTXUI mouse patch SHA-256 $patchHash", '') +
        $packageVersions + @('') + $importLines + @('', 'SHA-256  File')
    $manifest += Get-ChildItem -LiteralPath $portable -File | Where-Object Extension -in @('.exe', '.dll') |
        Sort-Object Name | ForEach-Object { "$((Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant())  $($_.Name)" }
    $manifest | Set-Content -LiteralPath (Join-Path $portable 'BUILD-MANIFEST.txt') -Encoding ASCII

    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $binaryZip = Join-Path $output 'BookTimer-Console-Windows-x64-1.0.0.zip'
    $sourceZip = Join-Path $output 'BookTimer-Console-Source-1.0.0.zip'
    New-Zip $portable $binaryZip
    New-Zip $source $sourceZip
    $hashes = foreach ($file in @($binaryZip, $sourceZip)) {
        $sha = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        "$sha  $(Split-Path -Leaf $file)"
    }
    $hashes | Set-Content -LiteralPath (Join-Path $output 'SHA256SUMS.txt') -Encoding ASCII
    Get-ChildItem -LiteralPath $output -File | Select-Object FullName, Length
} finally { $env:Path = $oldPath }
