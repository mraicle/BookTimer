[CmdletBinding()]
param(
    [string] $Msys2Root = 'C:\msys64',
    [string] $CrowSource,
    [ValidateRange(1, 64)] [int] $Jobs = 2
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$build = Join-Path $repo 'build\windows-release'
$output = Join-Path $repo 'build\windows-dist'
$ucrt = Join-Path (Resolve-Path -LiteralPath $Msys2Root).Path 'ucrt64'
$bin = Join-Path $ucrt 'bin'
$pacman = Join-Path $Msys2Root 'usr\bin\pacman.exe'
$objdump = Join-Path $bin 'objdump.exe'

function Invoke-Checked {
    param([string] $Program, [string[]] $Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed (exit $LASTEXITCODE)." }
}

# Match the reviewed UCRT64 environment. Update these pins with the notices and re-audit imports.
$versions = [ordered]@{
    'gcc' = '16.2.0-7'
    'libgcc' = '16.2.0-7'
    'libstdc++' = '16.2.0-7'
    'binutils' = '2.47-5'
    'libwinpthread' = '14.0.0.r598.ge3d18511f-1'
    'crt' = '14.0.0.r598.ge3d18511f-1'
    'headers' = '14.0.0.r598.ge3d18511f-1'
    'asio' = '1.39.0-1'
    'sqlite' = '3.54.1-2'
    'libsodium' = '1.0.22-3'
    'libpng' = '1.6.59-2'
    'zlib' = '1.4-2'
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
    $configure = @('-S', $repo, '-B', $build, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
        '-DBOOKTIMER_WINDOWS_PORTABLE=ON', '-DBUILD_TESTING=ON',
        "-DCMAKE_CXX_COMPILER=$bin/g++.exe", "-DCMAKE_MAKE_PROGRAM=$bin/ninja.exe",
        "-DCMAKE_PREFIX_PATH=$ucrt", "-DASIO_INCLUDE_DIR=$ucrt/include", "-DPKG_CONFIG_EXECUTABLE=$bin/pkg-config.exe")
    if (-not $CrowSource) {
        $phaseZeroCrow = Join-Path $repo 'setup-test\build\_deps\crow-src'
        if (Test-Path -LiteralPath $phaseZeroCrow -PathType Container) { $CrowSource = $phaseZeroCrow }
    }
    if ($CrowSource) {
        $CrowSource = (Resolve-Path -LiteralPath $CrowSource).Path
        $crowHead = Invoke-Checked git @('-C', $CrowSource, 'rev-parse', 'HEAD')
        $crowChanges = Invoke-Checked git @('-C', $CrowSource, 'status', '--porcelain')
        if ($crowHead -ne 'fcf0c360b15fc245d884c71340b08ac20403ba36' -or $crowChanges) {
            throw 'The local Crow checkout must be the clean v1.3.5 revision.'
        }
        $configure += "-DFETCHCONTENT_SOURCE_DIR_CROW=$CrowSource"
    } else {
        $configure += '-DFETCHCONTENT_SOURCE_DIR_CROW='
    }
    Invoke-Checked cmake $configure
    if (-not $CrowSource) {
        $crowHead = Invoke-Checked git @('-C', (Join-Path $build '_deps\crow-src'), 'rev-parse', 'HEAD')
        if ($crowHead -ne 'fcf0c360b15fc245d884c71340b08ac20403ba36') { throw 'The fetched Crow revision does not match v1.3.5.' }
    }
    Invoke-Checked cmake @('--build', $build, '--parallel', "$Jobs")

    # Walk both executables and every non-Windows import, including transitive dependencies.
    $reviewed = @('libsqlite3-0.dll', 'libsodium-26.dll', 'libpng16-16.dll', 'libz-1.dll', 'zlib1.dll',
        'libstdc++-6.dll', 'libgcc_s_seh-1.dll', 'libwinpthread-1.dll')
    $windows = @('advapi32.dll', 'iphlpapi.dll', 'kernel32.dll', 'mswsock.dll', 'shell32.dll',
        'user32.dll', 'winhttp.dll', 'ws2_32.dll')
    $pending = [System.Collections.Generic.Queue[string]]::new()
    $pending.Enqueue((Join-Path $build 'booktimer.exe'))
    $pending.Enqueue((Join-Path $build 'booktimer-launcher.exe'))
    $runtime = @()
    while ($pending.Count) {
        $binary = $pending.Dequeue()
        $pe = Invoke-Checked $objdump @('-f', '-p', $binary)
        if (-not ($pe -match 'file format pei-x86-64')) { throw "Expected an x64 Windows binary at $binary." }
        foreach ($line in $pe) {
            if ($line -notmatch '^\s*DLL Name:\s*(\S+)\s*$') { continue }
            $dll = $Matches[1].ToLowerInvariant()
            if ($dll -in $windows -or $dll -like 'api-ms-win-crt-*.dll') { continue }
            if ($dll -notin $reviewed) { throw "Review the runtime dependency and license for $dll before packaging." }
            if ($dll -in $runtime) { continue }
            $runtime += $dll
            $pending.Enqueue((Join-Path $bin $dll))
        }
    }

    # Each run writes to a new directory. Existing distributions and user data are never reused.
    $name = 'BookTimer-Windows-x64'
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss-fff'
    $run = (New-Item -ItemType Directory -Path (Join-Path $output $stamp)).FullName
    $distribution = (New-Item -ItemType Directory -Path (Join-Path $run $name)).FullName
    $licenses = (New-Item -ItemType Directory -Path (Join-Path $distribution 'licenses')).FullName
    New-Item -ItemType Directory -Path (Join-Path $distribution 'data\covers') | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $distribution 'backups') | Out-Null
    $guides = (New-Item -ItemType Directory -Path (Join-Path $distribution 'docs')).FullName
    foreach ($file in @('booktimer.exe', 'booktimer-launcher.exe')) {
        Copy-Item -LiteralPath (Join-Path $build $file) -Destination $distribution
    }
    foreach ($dll in $runtime) { Copy-Item -LiteralPath (Join-Path $bin $dll) -Destination $distribution }
    foreach ($file in @('Start BookTimer.cmd', 'Set Up Owner.cmd', 'Maintenance.cmd', 'Quick Start.txt')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $distribution
    }
    foreach ($guide in @('USER_GUIDE.md', 'MAINTENANCE.md')) {
        Copy-Item -LiteralPath (Join-Path $repo "docs/$guide") -Destination $guides
    }
    Copy-Item -LiteralPath (Join-Path $build 'generated\Crow-LICENSE.txt') -Destination (Join-Path $licenses 'Crow.txt')
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Third-Party.txt') -Destination $licenses
    $notices = [ordered]@{
        'Asio.txt' = 'asio/LICENSE_1_0.txt'
        'Asio-COPYING.txt' = 'asio/COPYING'
        'SQLite.txt' = 'sqlite/LICENSE'
        'libsodium.txt' = 'libsodium/LICENSE'
        'libpng.txt' = 'libpng/LICENSE'
        'zlib.txt' = 'zlib/LICENSE'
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
    Copy-Item -LiteralPath (Join-Path $ucrt 'share/doc/zlib/zlib1-dll/LICENSE') -Destination (Join-Path $licenses 'zlib1-DLL.txt')

    $cmakeVersion = (Invoke-Checked cmake @('--version'))[0]
    $ninjaVersion = Invoke-Checked (Join-Path $bin 'ninja.exe') @('--version')
    $manifest = @('BookTimer portable Release build', $cmakeVersion, "Ninja $ninjaVersion",
        'Crow v1.3.5 fcf0c360b15fc245d884c71340b08ac20403ba36', '') +
        $packageVersions + @('', 'SHA-256  File')
    $manifest += Get-ChildItem -LiteralPath $distribution -File | Where-Object Extension -in @('.exe', '.dll') |
        Sort-Object Name | ForEach-Object { "$((Get-FileHash -LiteralPath $_.FullName).Hash)  $($_.Name)" }
    $manifest | Set-Content -LiteralPath (Join-Path $distribution 'BUILD-MANIFEST.txt') -Encoding ASCII

    # Explicit directory entries preserve empty data folders. Stable entry times avoid archive-time drift.
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $zipPath = Join-Path $run "$name.zip"
    $pendingZip = "$zipPath.partial"
    $files = @(Get-ChildItem -LiteralPath $distribution -File -Recurse | Sort-Object FullName)
    $stream = [IO.File]::Open($pendingZip, [IO.FileMode]::CreateNew)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $true)
        try {
            $entryTime = [DateTimeOffset]::Parse('2000-01-01T00:00:00+00:00')
            $folders = @($name, "$name/data", "$name/data/covers", "$name/backups", "$name/docs", "$name/licenses")
            foreach ($folder in $folders) {
                $zip.CreateEntry("$folder/").LastWriteTime = $entryTime
            }
            foreach ($file in $files) {
                $relative = $file.FullName.Substring($distribution.Length + 1).Replace('\', '/')
                $entry = $zip.CreateEntry("$name/$relative", [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = $entryTime
                $source = [IO.File]::OpenRead($file.FullName)
                try {
                    $destination = $entry.Open()
                    try { $source.CopyTo($destination) } finally { $destination.Dispose() }
                } finally { $source.Dispose() }
            }
        } finally { $zip.Dispose() }
        $stream.Flush($true)
    } finally { $stream.Dispose() }
    $check = [IO.Compression.ZipFile]::OpenRead($pendingZip)
    try {
        if ($check.Entries.Count -ne $files.Count + $folders.Count) { throw 'The ZIP is missing distribution files.' }
    } finally { $check.Dispose() }
    Move-Item -LiteralPath $pendingZip -Destination $zipPath
    Get-Item -LiteralPath $zipPath | Select-Object FullName, Length
    Get-FileHash -LiteralPath $zipPath | Select-Object Hash
} finally { $env:Path = $oldPath }
