<#
.SYNOPSIS
    Installs the DarkBASIC Professional extension (DarkGameKit's IDE) into VS Code.

.DESCRIPTION
    Builds dgkc (the DarkBASIC compiler) in this DarkGameKit checkout, packs the extension into
    a .vsix and installs it with VS Code's command line. The installed extension remembers this
    checkout (dgk-checkout.txt), so it finds dgkc and the DBPro help from any folder.
    Needs no npm and no internet connection; dgkc needs the .NET 10 SDK.

.PARAMETER Code
    VS Code's command line (code.cmd). Default: code on the PATH, else the usual install folders
    of VS Code and VS Code Insiders.

.PARAMETER ExtensionsDir
    Install into this extensions folder instead of VS Code's own (passed as --extensions-dir).

.PARAMETER NoCompiler
    Do not build dgkc.

.PARAMETER PackageOnly
    Only make the .vsix (without the checkout's path, so it can go to another PC).

.PARAMETER Uninstall
    Remove the extension.

.EXAMPLE
    .\install.ps1
.EXAMPLE
    .\install.ps1 -PackageOnly
#>
[CmdletBinding()]
param(
    [string]$Code,
    [string]$ExtensionsDir,
    [switch]$NoCompiler,
    [switch]$PackageOnly,
    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 3

$extensionRoot = $PSScriptRoot
$checkout = (Resolve-Path (Join-Path $extensionRoot '..\..')).Path
$manifest = Get-Content -Raw -Encoding UTF8 (Join-Path $extensionRoot 'package.json') | ConvertFrom-Json
$id = "$($manifest.publisher).$($manifest.name)"

function Find-Code {
    if ($Code) {
        if (-not (Test-Path $Code)) { throw "VS Code's command line not found: $Code" }
        return $Code
    }
    $onPath = Get-Command code.cmd, code -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($onPath) { return $onPath.Source }
    $candidates = @()
    foreach ($base in @($env:LOCALAPPDATA, $env:ProgramFiles)) {
        if (-not $base) { continue }
        $candidates += Join-Path $base 'Programs\Microsoft VS Code\bin\code.cmd'
        $candidates += Join-Path $base 'Microsoft VS Code\bin\code.cmd'
        $candidates += Join-Path $base 'Programs\Microsoft VS Code Insiders\bin\code-insiders.cmd'
        $candidates += Join-Path $base 'Microsoft VS Code Insiders\bin\code-insiders.cmd'
    }
    foreach ($c in $candidates) {
        if (Test-Path $c) { return $c }
    }
    throw 'VS Code not found. Pass its command line with -Code <path to code.cmd>.'
}

function Invoke-Code([string[]]$arguments) {
    $all = @()
    if ($ExtensionsDir) { $all += @('--extensions-dir', $ExtensionsDir) }
    $all += $arguments
    & $script:codeCommand @all
    if ($LASTEXITCODE -ne 0) { throw "VS Code's command line failed (exit code $LASTEXITCODE)." }
}

# --- uninstall ------------------------------------------------------------------------------
if ($Uninstall) {
    $script:codeCommand = Find-Code
    Invoke-Code @('--uninstall-extension', $id)
    return
}

# --- dgkc -----------------------------------------------------------------------------------
if (-not $NoCompiler -and -not $PackageOnly) {
    if (-not (Get-Command dotnet -ErrorAction SilentlyContinue)) {
        Write-Warning 'dotnet not found: dgkc is not built. Install the .NET 10 SDK, or set darkbasic.dgkc in VS Code.'
    } else {
        Write-Host 'Building dgkc ...'
        & dotnet build (Join-Path $checkout 'compiler\DarkBasicCompiler') -c Release --nologo -v quiet
        if ($LASTEXITCODE -ne 0) { throw "Building dgkc failed (exit code $LASTEXITCODE)." }
    }
}

# --- the files of the extension (all but what .vscodeignore leaves out) ---------------------
$ignore = @('*.vsix', 'dgk-checkout.txt', 'install.ps1', '.vscodeignore')
$ignoreFile = Join-Path $extensionRoot '.vscodeignore'
if (Test-Path $ignoreFile) {
    $ignore += Get-Content $ignoreFile | ForEach-Object { $_.Trim() } |
        Where-Object { $_ -and -not $_.StartsWith('#') }
}

function Test-Ignored([string]$relative) {
    foreach ($pattern in $ignore) {
        if ($pattern.EndsWith('/**')) {
            if ($relative.StartsWith($pattern.Substring(0, $pattern.Length - 2))) { return $true }
        } elseif ($relative -like $pattern) {
            return $true
        }
    }
    return $false
}

$files = Get-ChildItem -LiteralPath $extensionRoot -Recurse -File | ForEach-Object {
    $relative = $_.FullName.Substring($extensionRoot.Length + 1).Replace('\', '/')
    if (-not (Test-Ignored $relative)) {
        [pscustomobject]@{ Path = $_.FullName; Relative = $relative }
    }
}

# --- the .vsix (a zip with VS Code's manifest) ----------------------------------------------
function ConvertTo-XmlText([string]$text) { [System.Security.SecurityElement]::Escape($text) }

$vsix = Join-Path $extensionRoot "$($manifest.name)-$($manifest.version).vsix"
$types = $files | ForEach-Object { [System.IO.Path]::GetExtension($_.Relative).ToLowerInvariant() } |
    Where-Object { $_ } | Sort-Object -Unique
$contentTypes = '<?xml version="1.0" encoding="utf-8"?>' +
    '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">' +
    '<Default Extension=".vsixmanifest" ContentType="text/xml"/>' +
    (($types | Where-Object { $_ -ne '.vsixmanifest' } | ForEach-Object {
        $type = switch ($_) {
            '.json' { 'application/json' } '.js' { 'application/javascript' }
            '.md' { 'text/markdown' } '.css' { 'text/css' } '.html' { 'text/html' }
            '.png' { 'image/png' } '.svg' { 'image/svg+xml' } '.txt' { 'text/plain' }
            default { 'application/octet-stream' }
        }
        "<Default Extension=""$_"" ContentType=""$type""/>"
    }) -join '') + '</Types>'
$vsixManifest = @"
<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011" xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="$(ConvertTo-XmlText $manifest.name)" Version="$(ConvertTo-XmlText $manifest.version)" Publisher="$(ConvertTo-XmlText $manifest.publisher)" />
    <DisplayName>$(ConvertTo-XmlText $manifest.displayName)</DisplayName>
    <Description xml:space="preserve">$(ConvertTo-XmlText $manifest.description)</Description>
    <Tags>$(ConvertTo-XmlText (($manifest.keywords) -join ','))</Tags>
    <Categories>$(ConvertTo-XmlText (($manifest.categories) -join ','))</Categories>
    <GalleryFlags>Public</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="$(ConvertTo-XmlText $manifest.engines.vscode)" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="workspace" />
    </Properties>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
  </Assets>
</PackageManifest>
"@

Add-Type -AssemblyName System.IO.Compression
$utf8 = New-Object System.Text.UTF8Encoding($false)
if (Test-Path $vsix) { Remove-Item -LiteralPath $vsix -Force }
$stream = [System.IO.File]::Open($vsix, [System.IO.FileMode]::CreateNew)
$zip = New-Object System.IO.Compression.ZipArchive($stream, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    function Add-Text([string]$name, [string]$text) {
        $writer = New-Object System.IO.StreamWriter($zip.CreateEntry($name).Open(), $utf8)
        try { $writer.Write($text) } finally { $writer.Dispose() }
    }
    function Add-File([string]$name, [string]$path) {
        $target = $zip.CreateEntry($name).Open()
        $source = [System.IO.File]::OpenRead($path)
        try { $source.CopyTo($target) } finally { $source.Dispose(); $target.Dispose() }
    }
    Add-Text '[Content_Types].xml' $contentTypes
    Add-Text 'extension.vsixmanifest' $vsixManifest
    foreach ($f in $files) { Add-File "extension/$($f.Relative)" $f.Path }
    if (-not $PackageOnly) { Add-Text 'extension/dgk-checkout.txt' $checkout }
} finally {
    $zip.Dispose()
    $stream.Dispose()
}
Write-Host "Packed $($files.Count) files into $vsix"

if ($PackageOnly) { return }

# --- install --------------------------------------------------------------------------------
$script:codeCommand = Find-Code
Invoke-Code @('--install-extension', $vsix, '--force')
Remove-Item -LiteralPath $vsix -Force
Write-Host "Installed $id $($manifest.version) for the DarkGameKit checkout $checkout."
Write-Host 'Reload open VS Code windows (Developer: Reload Window) to use it.'
