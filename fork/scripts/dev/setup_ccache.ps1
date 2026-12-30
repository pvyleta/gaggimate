<#
.SYNOPSIS
    Sets up the PlatformIO compiler cache (ccache) on a Windows PC: environment.md section 2.7, card T-59.

.DESCRIPTION
    Does four things, each only when it is not already so (running it twice changes nothing the second time):
      1. copies fork/scripts/dev/pio_ccache.py (the hook) to <CcacheDir>\pio_ccache.py. The cache folder is a stable place
         that outlives any checkout or branch, so a PlatformIO run never fails on a hook file that has gone missing;
      2. writes <CcacheDir>\ccache.conf: base_dir = the folder that holds the main checkout, hash_dir = false.
         Worktrees inside the checkout and next to it then share one cache. Other lines of an existing file stay as they
         are;
      3. sets the user environment variable CCACHE_DIR to <CcacheDir>;
      4. sets the user environment variable PLATFORMIO_EXTRA_SCRIPTS to pre:<the copied hook>. An entry of that
         variable that is another script stays; an older copy of this hook is replaced.
    It does nothing, and says so, when ccache is not on PATH. The hook itself also does nothing without ccache.
    The build output does not change: the hook only puts "ccache" in front of each compiler call.

    Programs read environment variables only when they start: restart the Claude app, VS Code and open terminals.
    To turn the cache off again, delete PLATFORMIO_EXTRA_SCRIPTS; the cache folder can then be deleted.

.PARAMETER DryRun
    Print what would change and change nothing.

.PARAMETER NoEnv
    Do steps 1 and 2 only: leave the user environment variables alone (for a test with a throw-away -CcacheDir).

.PARAMETER CcacheDir
    The cache folder. Default: %USERPROFILE%\.ccache, outside AppData on purpose (environment.md section 2.8).

.PARAMETER BaseDir
    The folder for base_dir. Default: the folder that holds this repository's main checkout, whichever worktree this script
    is run from. If that is a drive's root, or holds the user profile or is it, the main checkout's own folder.

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1 -DryRun
    powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1
#>
[CmdletBinding()]
param(
    [switch]$DryRun,
    [switch]$NoEnv,
    [string]$CcacheDir = $(if ($env:USERPROFILE) { Join-Path $env:USERPROFILE '.ccache' } else { '' }),
    [string]$BaseDir
)

$ErrorActionPreference = 'Stop'

$HookName = 'pio_ccache.py'
# The comment line that names the hook in ccache.conf. A line that starts like this is kept current.
$HookCommentPrefix = "# Hook that sends PlatformIO's compiles through ccache:"

function Write-Step([string]$State, [string]$Text) {
    Write-Host ('{0,-7} {1}' -f $State, $Text)
}

# The user environment variables. Tests replace these two functions.
function Get-UserEnv([string]$Name) {
    return [Environment]::GetEnvironmentVariable($Name, 'User')
}

function Set-UserEnv([string]$Name, [string]$Value) {
    [Environment]::SetEnvironmentVariable($Name, $Value, 'User')
}

function ConvertTo-Slashes([string]$Path) {
    return ($Path -replace '\\', '/').TrimEnd('/')
}

# The folder of the main checkout: git's common directory is <main checkout>\.git from every worktree.
function Get-MainCheckout([string]$RepoRoot) {
    $common = $null
    if (Get-Command git -ErrorAction SilentlyContinue) {
        try {
            $common = & git -C $RepoRoot rev-parse --git-common-dir 2>$null
            if ($LASTEXITCODE -ne 0) { $common = $null }
        } catch {
            $common = $null
        }
    }
    if ($common) {
        $full = [IO.Path]::GetFullPath([IO.Path]::Combine($RepoRoot, ([string]$common).Trim()))
        if ((Split-Path -Leaf $full) -eq '.git') { return (Split-Path -Parent $full) }
    }
    return $RepoRoot
}

# The narrowest folder that holds the worktrees next to the main checkout as well as those inside it. The user profile and
# anything above it are too wide: they hold ~\.platformio, and ccache would rewrite the paths of the toolchains too.
function Get-DefaultBase([string]$MainCheckout, [string]$UserProfile) {
    $parent = Split-Path -Parent $MainCheckout
    if (-not $parent) { return $MainCheckout }
    $prefix = (ConvertTo-Slashes $parent) + '/'
    if ($prefix -match '^([A-Za-z]:)?/$') { return $MainCheckout }
    if ($UserProfile -and ((ConvertTo-Slashes $UserProfile) + '/').StartsWith($prefix, 'OrdinalIgnoreCase')) {
        return $MainCheckout
    }
    return $parent
}

# PlatformIO appends the variable to a project's own extra_scripts after a new line, then splits the whole text at new
# lines only, so a ", " between two entries would glue them into one name. The entries are therefore always separated by
# new lines. A value that has none is read as PlatformIO reads it alone, split at ", ". Ours replaces an earlier copy
# of the hook where that stood, and goes last otherwise; other entries stay.
function Merge-ExtraScripts([string]$Current, [string]$Entry) {
    if ([string]::IsNullOrWhiteSpace($Current)) { return $Entry }
    $items = @($Current -split ', ')
    if ($Current.Contains("`n")) { $items = @($Current -split '\r?\n') }
    $result = @()
    $placed = $false
    foreach ($item in $items) {
        $item = $item.Trim()
        if (-not $item) { continue }
        $path = $item -replace '^(pre|post):', ''
        if ([IO.Path]::GetFileName(($path -replace '\\', '/')) -eq $HookName) {
            if (-not $placed) { $result += $Entry; $placed = $true }
        } else {
            $result += $item
        }
    }
    if (-not $placed) { $result += $Entry }
    return ($result -join "`n")
}

# The new text of ccache.conf: the managed settings are set, the rest of an existing file stays as it is.
function Get-ConfText([string]$Existing, [string]$CacheDir, [string]$Hook, [string]$Base) {
    $baseLine = "base_dir = $Base"
    $hashLine = 'hash_dir = false'
    $hookLine = "$HookCommentPrefix $Hook"
    if ([string]::IsNullOrEmpty($Existing)) {
        return (@(
                "# Set up by fork/scripts/dev/setup_ccache.ps1 (environment.md 2.7); run it again to change this file.",
                "# Read by ccache through the user environment variable CCACHE_DIR=$CacheDir.",
                '# Kept outside AppData: the Claude desktop app is a packaged app, and Windows redirects its child',
                "# processes' writes under AppData\Local to a private copy, so a cache there would not be the same for",
                '# every program.',
                $hookLine,
                '',
                "# Hash paths under this folder relative to the build's folder, and leave that folder out of the",
                '# hash, so that every worktree under it shares the same cache entries.',
                $baseLine,
                $hashLine,
                '') -join "`n")
    }
    $nl = "`n"
    if ($Existing.Contains("`r`n")) { $nl = "`r`n" }
    $lines = @($Existing -split '\r?\n')
    # A text that ends with a new line splits into a last, empty element: drop it and put the new line back at the end.
    if ($lines[-1] -eq '') { $lines = @($lines | Select-Object -First ($lines.Count - 1)) }
    $haveBase = $false
    $haveHash = $false
    $out = @()
    foreach ($line in $lines) {
        if ($line -match '^\s*base_dir\s*=') {
            if (-not $haveBase) { $out += $baseLine; $haveBase = $true }
        } elseif ($line -match '^\s*hash_dir\s*=') {
            if (-not $haveHash) { $out += $hashLine; $haveHash = $true }
        } elseif ($line.StartsWith($HookCommentPrefix)) {
            $out += $hookLine
        } else {
            $out += $line
        }
    }
    if (-not $haveBase) { $out += $baseLine }
    if (-not $haveHash) { $out += $hashLine }
    return (($out -join $nl) + $nl)
}

function Read-Text([string]$Path) {
    return [IO.File]::ReadAllText($Path)
}

# UTF-8 without a byte order mark: ccache would read the mark as part of the first line.
function Write-Text([string]$Path, [string]$Text) {
    [IO.File]::WriteAllText($Path, $Text, (New-Object System.Text.UTF8Encoding($false)))
}

function Invoke-Setup {
    if ($env:OS -ne 'Windows_NT') {
        Write-Step 'skip' 'this script sets Windows user environment variables; nothing was changed.'
        return 0
    }
    if (-not (Get-Command ccache -ErrorAction SilentlyContinue)) {
        Write-Step 'skip' 'ccache is not on PATH, so nothing was changed.'
        Write-Host '        Install it with WinLibs (environment.md section 2.3), open a new shell and run this again.'
        return 0
    }

    $repoRoot = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))  # fork/scripts/dev
    if (-not $BaseDir) { $BaseDir = Get-DefaultBase (Get-MainCheckout $repoRoot) $env:USERPROFILE }
    $base = ConvertTo-Slashes ([IO.Path]::GetFullPath($BaseDir))
    if (-not $CcacheDir) { throw 'there is no cache folder to use: pass -CcacheDir' }
    # CCACHE_DIR must be absolute: every build runs from another folder.
    $cacheDir = [IO.Path]::GetFullPath($CcacheDir).TrimEnd('\', '/')
    $hookSource = Join-Path $PSScriptRoot $HookName
    $hookTarget = Join-Path $cacheDir $HookName
    $hookEntry = 'pre:' + (ConvertTo-Slashes $hookTarget)
    $confPath = Join-Path $cacheDir 'ccache.conf'
    $changes = 0
    $envChanges = 0
    $verb = 'done'
    if ($DryRun) { $verb = 'would' }

    if (-not (Test-Path -LiteralPath $hookSource)) { throw "the hook is missing from the repository: $hookSource" }
    if (-not (Test-Path -LiteralPath $cacheDir)) {
        Write-Step $verb "create the cache folder $cacheDir"
        $changes++
        if (-not $DryRun) { New-Item -ItemType Directory -Path $cacheDir | Out-Null }
    }

    # 1. The hook. A different line ending between two checkouts does not count as a change.
    $new = (Read-Text $hookSource) -replace "`r`n", "`n"
    $same = $false
    if (Test-Path -LiteralPath $hookTarget) { $same = ((Read-Text $hookTarget) -replace "`r`n", "`n") -ceq $new }
    if ($same) {
        Write-Step 'ok' "the hook is in place: $hookTarget"
    } else {
        Write-Step $verb "copy the hook to $hookTarget"
        $changes++
        if (-not $DryRun) { Copy-Item -LiteralPath $hookSource -Destination $hookTarget -Force }
    }

    # 2. ccache.conf
    $existing = $null
    if (Test-Path -LiteralPath $confPath) { $existing = Read-Text $confPath }
    $text = Get-ConfText $existing $cacheDir (ConvertTo-Slashes $hookTarget) $base
    $settingsOk = ($null -ne $existing) -and ($existing -match "(?m)^base_dir = $([regex]::Escape($base))\r?$") -and
        ($existing -match '(?m)^hash_dir = false\r?$')
    if ($existing -ceq $text) {
        Write-Step 'ok' "ccache.conf has base_dir = $base and hash_dir = false"
    } else {
        if ($settingsOk) {
            Write-Step $verb "update the hook's path in the comment of $confPath"
        } else {
            Write-Step $verb "write $confPath with base_dir = $base and hash_dir = false"
        }
        $changes++
        if (-not $DryRun) { Write-Text $confPath $text }
    }

    # 3 and 4. The user environment variables.
    if ($NoEnv) {
        Write-Step 'skip' "user environment variables (-NoEnv); they would be:"
        Write-Host "        CCACHE_DIR=$cacheDir"
        Write-Host "        PLATFORMIO_EXTRA_SCRIPTS=$hookEntry"
    } else {
        $wanted = [ordered]@{
            CCACHE_DIR = $cacheDir
            PLATFORMIO_EXTRA_SCRIPTS = (Merge-ExtraScripts (Get-UserEnv 'PLATFORMIO_EXTRA_SCRIPTS') $hookEntry)
        }
        foreach ($name in $wanted.Keys) {
            $current = Get-UserEnv $name
            $value = $wanted[$name]
            if (($null -ne $current) -and ($current.TrimEnd('\', '/') -ieq $value.TrimEnd('\', '/'))) {
                Write-Step 'ok' "$name=$value"
            } else {
                $was = 'was not set'
                if ($current) { $was = "was $current" }
                Write-Step $verb "user environment variable $name=$value ($was)"
                $changes++
                $envChanges++
                if (-not $DryRun) { Set-UserEnv $name $value }
            }
        }
    }

    if ($changes -eq 0) {
        Write-Host 'Nothing to change: the compiler cache is set up.'
    } elseif ($DryRun) {
        Write-Host 'Dry run: nothing was changed. Run it again without -DryRun to apply the changes above.'
    } elseif ($envChanges -gt 0) {
        Write-Host 'Done. Restart the Claude app, VS Code and open terminals: they read environment variables at start.'
    } else {
        Write-Host 'Done.'
    }
    return 0
}

# Dot-sourced (by the tests), the script only defines its functions.
if ($MyInvocation.InvocationName -ne '.') {
    exit ([int](@(Invoke-Setup)[-1]))
}
