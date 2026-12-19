# Builds and runs the offline tests (no game needed; the window test needs a GPU and shows a window for a moment). By default only the suites
# that the files changed since the last commit can affect; -All runs every suite, -Only names them.
#
#   powershell -File tools\run_addon_tests.ps1                  the suites for what changed (git diff against HEAD, plus new files)
#   powershell -File tools\run_addon_tests.ps1 -Only core,gui   these suites
#   powershell -File tools\run_addon_tests.ps1 -All             every suite, as before a release (and the full Neural Rendering matrix)
#   powershell -File tools\run_addon_tests.ps1 -List            the suites and what starts each
#
# Suites:
#   core       eam_coretest (addon handling, settings, host interface, the frozen 1.0 interface, hooks) and eam_installtest (installing addons,
#              backups, diagnostics); also the exit with the GPU sampler running
#   features   ReShade passthrough, Windowed mode, watcher shutdown and offscreen FPS counter placement/persistence
#   sample     eam_sampletest: examples\SampleAddon loaded, started and drawn by the real manager
#   gui        eam_guitest: the manager window, three times (defaults, a saved placement, interface size 150 %)
#   installer  the Setup program's core and its file bundle, on fake Lossless Scaling folders
#   setupexe   the Setup exe end to end (silent install, repair, uninstall, the wizard window)
#   nr         NVIDIA flow and OptiScaler composition; -ModelPath (or NR_MODEL / LS_DIR) also runs model and pipeline lifecycle tests
param([string[]]$Only = @(), [switch]$All, [switch]$List, [string]$ModelPath = $env:NR_MODEL)
$root = Split-Path $PSScriptRoot -Parent   # the repository folder
$mgr = "$root\manager\build\Release"
$nrBuild = "$root\addons\Upscalers\build"

# name, the changed paths that start it (regular expressions on forward-slash paths), and what it builds and runs
$suites = [ordered]@{
    core      = @{ When = '^manager/(src|sdk)/|^manager/CMakeLists|^manager/tools/(core_test|test_addon|install_test|abi_|probe_grid|capture_probe)';
                   Build = @('manager', 'Lossless', 'eam_coretest', 'eam_installtest');
                   Runs = @(@('core (addon handling, host, hooks)', "$mgr\eam_coretest.exe", @()), @('exit with the GPU sampler running', "$mgr\eam_coretest.exe", @('abrupt-gpu')),
                            @('install (addons, backups, diagnostics)', "$mgr\eam_installtest.exe", @())) }
    features  = @{ When = '^manager/src/(features|core|config)/|^manager/CMakeLists|^manager/tools/(features_test|fps_counter_test)';
                   Build = @('manager', 'eam_featurestest', 'eam_fpstest');
                   Runs = @(@('features (Windowed on at start-up)', "$mgr\eam_featurestest.exe", @()), @('features (Windowed off at start-up)', "$mgr\eam_featurestest.exe", @('off')),
                            @('exit with the ReShade watcher running', "$mgr\eam_featurestest.exe", @('abrupt')),
                            @('FPS counter corners and saved settings', "$mgr\eam_fpstest.exe", @()),
                            @('FPS counter leaves other modules untouched', "$mgr\eam_fpstest.exe", @('foreign'))) }
    sample    = @{ When = '^manager/sdk/|^manager/src/(addon|host|config)/|^examples/|^manager/tools/sample_test';
                   Build = @('manager', 'eam_sampletest');
                   Runs = @(, @('sample addon (examples\SampleAddon)', "$mgr\eam_sampletest.exe", @())) }
    gui       = @{ When = '^manager/src/gui/|^manager/sdk/include/eam/(widgets|icons)\.h|^manager/tools/gui_test';
                   Build = @('manager', 'Lossless', 'eam_guitest');
                   Runs = @(@('window (defaults)', "$mgr\eam_guitest.exe", @()), @('window (saved placement)', "$mgr\eam_guitest.exe", @('place')),
                            @('window (saved placement, interface size 150 %)', "$mgr\eam_guitest.exe", @('scaled'))) }
    runtimes  = @{ When = '^manager/src/addon/runtime_files|^manager/tools/runtime_test';
                   Build = @('manager', 'eam_runtimetest');
                   Runs = @(, @('Runtimes list (a runtime file read, loaded under another path spelling)', "$mgr\eam_runtimetest.exe", @("$nrBuild\Release"))) }
    installer = @{ When = '^installer/src/core/|^installer/tests/(installer_test|payload_test)|^installer/CMakeLists|^manager/sdk/include/eam/version\.h';
                   Build = @('installer', 'setup_core', 'setup_test', 'setup_payload_test');
                   Runs = @(@('installer core (fake Lossless Scaling folders)', "$root\installer\build\Release\setup_test.exe", @()),
                            @('installer file bundle', "$root\installer\build\Release\setup_payload_test.exe", @())) }
    setupexe  = @{ When = '^installer/src/|^installer/tests/setup_exe_test|^installer/CMakeLists|^tools/package';
                   Build = @('installer', 'setup_core', 'setup_cli', 'pack_payload', 'LSAddonManagerSetup');
                   Script = "$root\installer\tests\setup_exe_test.ps1" }
    nr        = @{ When = '^addons/NeuralRendering/|^manager/sdk/|^manager/src/core/real_frame';
                   Build = @('neural','DLSSNR02','neural_statustest','neural_forwardertest','neural_flowtest','neural_compositiontest','neural_modeltest','neural_pipelinetest','neural_multipasstest','neural_picturetest','neural_gamuttest','neural_hudtest');
                   Runs = @(@('NR blocked capture diagnostics', "$root\addons\NeuralRendering\build\Release\neural_statustest.exe", @()),
                            @('NR runtime compatibility and model selection', "$root\addons\NeuralRendering\build\Release\neural_forwardertest.exe", @()),
                            @('NVIDIA independent optical flow', "$root\addons\NeuralRendering\build\Release\neural_flowtest.exe", @()),
                            @('OptiScaler composition parity', "$root\addons\NeuralRendering\build\Release\neural_compositiontest.exe", @()),
                            @('Multipass histories and failure retirement', "$root\addons\NeuralRendering\build\Release\neural_multipasstest.exe", @()),
                            @('Picture controls and zero-work bypass', "$root\addons\NeuralRendering\build\Release\neural_picturetest.exe", @()),
                            @('scRGB wide-gamut restore', "$root\addons\NeuralRendering\build\Release\neural_gamuttest.exe", @()),
                            @('HUD protection', "$root\addons\NeuralRendering\build\Release\neural_hudtest.exe", @())) }
    scalers   = @{ When = '^addons/Upscalers/|^manager/sdk/';
                   Build = @('scalers', 'nr_taptest', 'nr_nistest', 'nr_statustest', 'nr_rectest', 'nr_lsrec', 'DLSS4DLAA', 'FSR3UPSC');
                   Runs = @(@('Recorder codec and file', "$nrBuild\Release\nr_rectest.exe", @()),
                            @('Scaler frame observer', "$nrBuild\Release\nr_taptest.exe", @()),
                            @('NIS shader and viewport isolation', "$nrBuild\Release\nr_nistest.exe", @()),
                            @('Upscaler status without capture', "$nrBuild\Release\nr_statustest.exe", @())) }
}
# the XeSS Upscaler is built only when Intel's SDK is in external\xess (tools\fetch_xess_sdk.ps1)
if (Test-Path "$root\addons\Upscalers\external\xess\inc\xess\xess_d3d12.h") { $suites.scalers.Build += 'XESSUPSC' }
$buildDirs = @{ manager = "$root\manager\build"; installer = "$root\installer\build"; scalers = $nrBuild; neural = "$root\addons\NeuralRendering\build" }

if ($List) { foreach ($n in $suites.Keys) { Write-Host ("{0,-10} when {1}" -f $n, $suites[$n].When) }; exit 0 }

if(-not $ModelPath -and $env:LS_DIR){$candidate=Join-Path $env:LS_DIR 'nvngx_dlssnr.dll';if(Test-Path -LiteralPath $candidate){$ModelPath=$candidate}}
if($ModelPath){
    $suites.nr.Runs += @(@('NR model lifecycle', "$root\addons\NeuralRendering\build\Release\neural_modeltest.exe", @($ModelPath)),
                         @('Complete capture pipeline', "$root\addons\NeuralRendering\build\Release\neural_pipelinetest.exe", @($ModelPath)),
                         @('Picture controls through capture', "$root\addons\NeuralRendering\build\Release\neural_pipelinetest.exe", @($ModelPath,'--picture','--debug')),
                         @('Extended Picture limits through capture', "$root\addons\NeuralRendering\build\Release\neural_pipelinetest.exe", @($ModelPath,'--picture-strong','--debug')),
                         @('Two-pass capture pipeline', "$root\addons\NeuralRendering\build\Release\neural_pipelinetest.exe", @($ModelPath,'--passes','2','--debug')),
                         @('Three-pass capture pipeline', "$root\addons\NeuralRendering\build\Release\neural_pipelinetest.exe", @($ModelPath,'--passes','3','--debug')))
}
# which suites
$chosen = @()
if ($Only.Count) { $chosen = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ }) }   # with -All: these suites at full depth
elseif ($All) { $chosen = @($suites.Keys) }
else {
    $changed = @(git -C $root diff --name-only HEAD) + @(git -C $root ls-files --others --exclude-standard) | Where-Object { $_ -and $_ -notmatch '\.md$' }
    foreach ($n in $suites.Keys) { if ($changed | Where-Object { $_ -match $suites[$n].When }) { $chosen += $n } }
    if (-not $chosen.Count) { Write-Host 'Nothing changed that a test covers (documentation only, or nothing at all). -All runs everything.'; exit 0 }
}
foreach ($n in $chosen) { if (-not $suites.Contains($n)) { Write-Host "No suite called '$n' (-List shows them)."; exit 2 } }
Write-Host ("suites: {0}" -f ($chosen -join ', '))

$total = [Diagnostics.Stopwatch]::StartNew()

# 1. Build: one build per build folder with every target the chosen suites need, MSBuild using all cores.
$targetsByDir = [ordered]@{}
foreach ($n in $chosen) {
    $b = $suites[$n].Build
    if (-not $targetsByDir.Contains($b[0])) { $targetsByDir[$b[0]] = @() }
    $targetsByDir[$b[0]] += @($b | Select-Object -Skip 1)
}
$skipped = @{}
foreach ($which in $targetsByDir.Keys) {
    $dir = $buildDirs[$which]
    if ($which -eq 'neural' -and -not (Test-Path "$dir\CMakeCache.txt")) { & cmake -S "$root\addons\NeuralRendering" -B $dir -G 'Visual Studio 17 2022' -A x64; if($LASTEXITCODE -ne 0){throw 'NR configure failed'} }
    if ($which -eq 'scalers' -and -not (Test-Path "$dir\CMakeCache.txt")) { Write-Host '(Standalone upscalers are not configured here; their suite is skipped)'; $skipped[$which] = $true; continue }
    if ($which -eq 'installer' -and -not (Test-Path "$dir\CMakeCache.txt")) { & cmake -S "$root\installer" -B $dir -G 'Visual Studio 17 2022' -A x64 2>&1 | Select-String -Pattern 'error' | ForEach-Object { Write-Host $_.Line } }
    [string[]]$targets = @($targetsByDir[$which] | Select-Object -Unique)
    & cmake --build $dir --config Release --parallel --target @targets 2>&1 | Select-String -Pattern ' error ' | ForEach-Object { Write-Host $_.Line }
    if($LASTEXITCODE -ne 0){throw "Build failed: $which"}
}
if(($chosen -contains 'nr') -and -not $ModelPath){Write-Host 'NR model/pipeline tests need -ModelPath or NR_MODEL; running flow and composition only.'}
Write-Host ("built in {0:0} s" -f $total.Elapsed.TotalSeconds)

# 2. What to run. The window tests (gui, features, setupexe) open windows and use the hotkey, so they run one after another; everything else
#    runs beside them. NR hardware programs run serially to avoid GPU test contention.
$serialSuites = @('gui', 'features', 'setupexe', 'nr')
$runs = @()
foreach ($n in $chosen) {
    $s = $suites[$n]
    if ($skipped[$s.Build[0]]) { continue }
    $serial = $serialSuites -contains $n
    foreach ($r in @($s.Runs)) { if ($r) { $runs += [pscustomobject]@{ Name = $r[0]; Exe = $r[1]; Args = @($r[2]); Serial = $serial; Filter = '^\s*FAIL\b|FAILED' } } }
    if ($s.Script) { $runs += [pscustomobject]@{ Name = 'Setup exe end to end'; Exe = 'powershell'; Args = @('-NoProfile', '-File', $s.Script, '-Root', $root); Serial = $true; Filter = '^\s*FAIL\b|FAILED' } }

}

$outDir = Join-Path $env:TEMP ("eam_tests_{0}" -f $PID)
New-Item -ItemType Directory -Force $outDir | Out-Null
function Start-Run($r, $i) {
    $r | Add-Member -NotePropertyName Out -NotePropertyValue (Join-Path $outDir "$i.txt") -Force
    if ($r.Exe -notin @('python', 'powershell') -and -not (Test-Path $r.Exe)) { $r | Add-Member -NotePropertyName Missing -NotePropertyValue $true -Force; return }
    $argText = ($r.Args | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' '
    $start = @{ FilePath = $r.Exe; WindowStyle = 'Hidden'; PassThru = $true; RedirectStandardOutput = $r.Out; RedirectStandardError = "$($r.Out).err" }
    if ($argText) { $start.ArgumentList = $argText }
    $p = Start-Process @start
    $null = $p.Handle   # keeps the exit code readable after the process ends
    $r | Add-Member -NotePropertyName Process -NotePropertyValue $p -Force
}
function Finish-Run($r) {
    if ($r.Process) { $r.Process.WaitForExit() }
}

$i = 0
foreach ($r in ($runs | Where-Object { -not $_.Serial })) { Start-Run $r ($i++) }
foreach ($r in ($runs | Where-Object { $_.Serial })) { Start-Run $r ($i++); Finish-Run $r }
foreach ($r in $runs) { Finish-Run $r }

# 3. One line per test program, and the failing checks of any that failed.
$fail = 0
foreach ($r in $runs) {
    if ($r.Missing) { Write-Host ("  FAIL  {0}: not built ({1})" -f $r.Name, $r.Exe); $fail++; continue }
    $code = $r.Process.ExitCode
    $seconds = ($r.Process.ExitTime - $r.Process.StartTime).TotalSeconds
    Write-Host ("  {0,-4}  {1}  ({2:0} s)" -f $(if ($code -eq 0) { 'ok' } else { 'FAIL' }), $r.Name, $seconds)
    if ($code -ne 0) {
        $fail++
        $text = @(Get-Content $r.Out -ErrorAction SilentlyContinue) + @(Get-Content "$($r.Out).err" -ErrorAction SilentlyContinue)
        $text | Where-Object { $_ -cmatch $r.Filter } | Select-Object -First 20 | ForEach-Object { Write-Host "        $_" }
        Write-Host "        (exit $code; full output in $($r.Out))"
    }
}
Write-Host ("{0:0} s in all" -f $total.Elapsed.TotalSeconds)
if ($fail) { Write-Host "$fail test program(s) failed"; exit 1 }
$resolved=[IO.Path]::GetFullPath($outDir)
$boundary=[IO.Path]::GetFullPath($env:TEMP).TrimEnd('\')+'\'
if(-not $resolved.StartsWith($boundary,[StringComparison]::OrdinalIgnoreCase)){throw 'Test output escaped the temporary directory'}
Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'all addon tests passed'
