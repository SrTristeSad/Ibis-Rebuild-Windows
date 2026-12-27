param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Log
)
$ErrorActionPreference = 'Stop'
$env:QT_QPA_PLATFORM = 'offscreen'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:QT_DEBUG_PLUGINS = '1'
$stdout = "$Log.stdout"
$stderr = "$Log.stderr"
$process = Start-Process -FilePath $Executable -NoNewWindow -PassThru `
    -RedirectStandardOutput $stdout -RedirectStandardError $stderr
$timedOut = -not $process.WaitForExit(180000)
if ($timedOut) {
    $process.Kill()
    $process.WaitForExit()
}
$code = $process.ExitCode
"Windows process exit code: $code (0x$($code.ToString('X8'))); timed out: $timedOut" | Set-Content $Log
Get-Content $stdout,$stderr | Add-Content $Log
Get-Content $Log
if ($timedOut) { exit 124 }
if ($code -ne 0) { exit 1 }
exit 0
