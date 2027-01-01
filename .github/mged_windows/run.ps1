# Runs the display manager tests and the MGED window check against one OpenGL.
param([string] $Build, [string] $Results, [string] $OpenGL, [string[]] $Displays)

$here = $PSScriptRoot
$env:PATH = "$Build\bin;$env:PATH"
$failed = @()

function Write-Result($title, $text, $passed) {
  Write-Host $text
  $level = if ($passed) { 'notice' } else { 'warning' }
  Write-Host "::$level title=${title}::$($text.Replace('%', '%25').Replace("`r", '').Replace("`n", '%0A'))"
  "### $title`n``````text`n$text`n``````" >> $env:GITHUB_STEP_SUMMARY
}

function Save-Desktop($file) {
  try {
    $area = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $image = [System.Drawing.Bitmap]::new($area.Width, $area.Height)
    $graphics = [System.Drawing.Graphics]::FromImage($image)
    $graphics.CopyFromScreen($area.Location, [System.Drawing.Point]::Empty, $area.Size)
    $image.Save($file)
  } catch {
    Write-Host "Could not take a picture of the desktop: $($_.Exception.Message)"
  }
}

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
New-Item -ItemType Directory -Force $Results | Out-Null

# The display manager tests.
$log = "$Results\ctest-$OpenGL.txt"
ctest --test-dir $Build -C Release -R '^dm_' --output-on-failure 2>&1 | Out-File $log -Encoding utf8
$passed = $LASTEXITCODE -eq 0
# The wgl display manager is only there to compare with.
$broken = @(Select-String -Path $log -Pattern '^\s*\d+ - (\S+) \(' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Where-Object { $_ -notmatch '_wgl$' })
if ($broken) { $failed += "$($broken -join ', ') with $OpenGL OpenGL" }
elseif (-not $passed -and -not (Select-String -Path $log -Pattern 'The following tests FAILED' -Quiet)) { $failed += "ctest with $OpenGL OpenGL" }
$lines = Get-Content $log | Where-Object { $_ -notmatch '^\s*Start\s|^\s*$' }
Write-Result "dm tests with $OpenGL OpenGL" (($lines | Select-Object -Last 90) -join "`n") $passed

# When a picture can be read back.
$env:BRLCAD_ROOT = $Build
foreach ($display in 'togl', 'wgl') {
  $probe = "$Build\bin\tk_probe.exe"
  if (-not (Test-Path $probe)) { continue }
  $log = "$Results\probe-$OpenGL-$display.txt"
  $run = Start-Process $probe -ArgumentList $display -PassThru -NoNewWindow -RedirectStandardOutput $log -RedirectStandardError "$log.errors"
  $null = $run.Handle
  if ($run.WaitForExit(60000)) { $ended = 'exit code {0} (0x{0:X8})' -f $run.ExitCode } else { $run.Kill(); $ended = 'no answer after 60 seconds' }
  Write-Result "probe $display with $OpenGL OpenGL" ((@(Get-Content $log) + @(Get-Content "$log.errors") + $ended) -join "`n") $true
}
Remove-Item Env:BRLCAD_ROOT

# MGED itself.
foreach ($display in $Displays) {
  $out = "$Results\mged-$OpenGL-$display"
  New-Item -ItemType Directory -Force $out | Out-Null
  Copy-Item "$Build\share\db\m35.g" "$out\model.g"

  $start = [System.Diagnostics.ProcessStartInfo]::new("$Build\bin\mged.exe")
  foreach ($word in '--rcfile', "$here\mged_togl.tcl".Replace('\', '/'), '-C', '-a', $display, 'model.g') {
    $start.ArgumentList.Add($word)
  }
  $start.WorkingDirectory = $out
  $start.UseShellExecute = $false
  # MGED also reads commands from its input and stops at the end of it, so
  # keep the input open.
  $start.RedirectStandardInput = $true
  $start.RedirectStandardOutput = $true
  $start.RedirectStandardError = $true
  $start.Environment['OUT'] = $out.Replace('\', '/')
  $start.Environment['SHOW'] = 'all.g'
  $start.Environment['DM'] = $display
  $mged = [System.Diagnostics.Process]::Start($start)
  $output = $mged.StandardOutput.ReadToEndAsync()
  $errors = $mged.StandardError.ReadToEndAsync()

  $seen = @{}
  $idle = 'idle CPU time not measured'
  $deadline = (Get-Date).AddMinutes(4)
  while (-not $mged.HasExited -and (Get-Date) -lt $deadline) {
    foreach ($marker in Get-ChildItem $out -Filter 'step-*') {
      $name = $marker.Name.Substring(5)
      if ($seen.ContainsKey($name)) { continue }
      $mged.Refresh()
      $cpu = if ($mged.HasExited) { $null } else { $mged.TotalProcessorTime.TotalSeconds }
      $seen[$name] = $cpu
      if ($name -eq 'idle_end' -and $null -ne $cpu -and $null -ne $seen['idle']) {
        $idle = 'idle for 5 seconds used {0:N2} seconds of CPU time' -f ($cpu - $seen['idle'])
      }
      if ($name -notmatch '^(idle|done)') {
        Start-Sleep -Milliseconds 1200
        Save-Desktop "$out\desktop-$name.png"
      }
    }
    Start-Sleep -Milliseconds 100
  }
  if ($mged.HasExited) {
    $ended = 'exit code {0} (0x{0:X8})' -f $mged.ExitCode
  } else {
    Save-Desktop "$out\desktop-stuck.png"
    $mged.Kill($true)
    $ended = 'no answer after 4 minutes'
  }
  $mged.WaitForExit()
  $text = $output.Result + $errors.Result
  $text | Out-File "$out\output.txt" -Encoding utf8

  $report = if (Test-Path "$out\result.txt") { @(Get-Content "$out\result.txt") } else { @('no result file') }
  $passed = $report -contains 'RESULT passed'
  if (-not $passed) {
    if ($display -ne 'wgl') { $failed += "MGED $display with $OpenGL OpenGL" }
    $report += '--- output'
    $report += @($text -split "`r?`n" | Select-Object -Last 30)
  }
  $report += $idle, $ended
  Write-Result "MGED $display with $OpenGL OpenGL" ($report -join "`n") $passed
  Remove-Item "$out\model.g" -ErrorAction SilentlyContinue
}

$failed | Out-File "$Results\failed-$OpenGL.txt" -Encoding utf8
exit 0
