param()

$ErrorActionPreference = "Stop"

if ($env:OS -ne "Windows_NT") {
    throw "build.ps1 is for Windows."
}

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

$runnerType = "VentureBuildProcess" -as [type]
if (-not $runnerType) {
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.Text;

public sealed class VentureBuildProcess : IDisposable
{
    private readonly Process process;
    private readonly ConcurrentQueue<string> output = new ConcurrentQueue<string>();

    public VentureBuildProcess(string executable, string arguments, string workingDirectory)
    {
        process = new Process();
        process.StartInfo = new ProcessStartInfo
        {
            FileName = executable,
            Arguments = arguments,
            WorkingDirectory = workingDirectory,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true
        };
        process.OutputDataReceived += (sender, eventArgs) =>
        {
            if (eventArgs.Data != null) output.Enqueue(eventArgs.Data);
        };
        process.ErrorDataReceived += (sender, eventArgs) =>
        {
            if (eventArgs.Data != null) output.Enqueue(eventArgs.Data);
        };
        if (!process.Start()) throw new InvalidOperationException("Could not start " + executable);
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
    }

    public bool HasExited { get { return process.HasExited; } }

    public int WaitForExitAndGetCode()
    {
        process.WaitForExit();
        return process.ExitCode;
    }

    public string DrainOutput()
    {
        var text = new StringBuilder();
        string line;
        while (output.TryDequeue(out line)) text.AppendLine(line);
        return text.ToString();
    }

    public void Dispose() { process.Dispose(); }
}
'@
}

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$cmake = Join-Path $root ".deps\cmake\bin\cmake.exe"
$readobj = Join-Path $root ".deps\llvm-mingw\bin\llvm-readobj.exe"
$form = New-Object System.Windows.Forms.Form
$form.Text = "Venture Build"
$form.StartPosition = "CenterScreen"
$form.Size = New-Object System.Drawing.Size(760, 570)
$form.MinimumSize = New-Object System.Drawing.Size(680, 500)

$actionLabel = New-Object System.Windows.Forms.Label
$actionLabel.Text = "Action"
$actionLabel.Location = New-Object System.Drawing.Point(16, 18)
$actionLabel.AutoSize = $true
$form.Controls.Add($actionLabel)

$actionBox = New-Object System.Windows.Forms.ComboBox
$actionBox.DropDownStyle = [System.Windows.Forms.ComboBoxStyle]::DropDownList
[void]$actionBox.Items.Add("Build only")
[void]$actionBox.Items.Add("Build release ZIP")
[void]$actionBox.Items.Add("Build installer EXE")
[void]$actionBox.Items.Add("Build ZIP and installer")
$actionBox.SelectedIndex = 0
$actionBox.Location = New-Object System.Drawing.Point(16, 40)
$actionBox.Width = 300
$form.Controls.Add($actionBox)

$configLabel = New-Object System.Windows.Forms.Label
$configLabel.Text = "Build configuration"
$configLabel.Location = New-Object System.Drawing.Point(340, 18)
$configLabel.AutoSize = $true
$form.Controls.Add($configLabel)

$configBox = New-Object System.Windows.Forms.ComboBox
$configBox.DropDownStyle = [System.Windows.Forms.ComboBoxStyle]::DropDownList
[void]$configBox.Items.Add("Debug")
[void]$configBox.Items.Add("Release")
$configBox.SelectedIndex = 1
$configBox.Location = New-Object System.Drawing.Point(340, 40)
$configBox.Width = 220
$form.Controls.Add($configBox)

$versionLabel = New-Object System.Windows.Forms.Label
$versionText = [regex]::Match((Get-Content (Join-Path $root "CMakeLists.txt") -Raw),
    'project\(\s*Venture\s+VERSION\s+([0-9]+(?:\.[0-9]+){0,3})')
$versionLabel.Text = if ($versionText.Success) { "Project version: $($versionText.Groups[1].Value)" } else { "" }
$versionLabel.Location = New-Object System.Drawing.Point(16, 78)
$versionLabel.AutoSize = $true
$form.Controls.Add($versionLabel)

$destinationLabel = New-Object System.Windows.Forms.Label
$destinationLabel.Text = "Build output: build\windows-debug or build\windows-release"
$destinationLabel.Location = New-Object System.Drawing.Point(16, 105)
$destinationLabel.AutoSize = $true
$form.Controls.Add($destinationLabel)

$logBox = New-Object System.Windows.Forms.TextBox
$logBox.Multiline = $true
$logBox.ReadOnly = $true
$logBox.WordWrap = $false
$logBox.ScrollBars = [System.Windows.Forms.ScrollBars]::Both
$logBox.Font = New-Object System.Drawing.Font("Consolas", 9)
$logBox.Location = New-Object System.Drawing.Point(16, 136)
$logBox.Size = New-Object System.Drawing.Size(710, 340)
$logBox.Anchor = "Top, Bottom, Left, Right"
$form.Controls.Add($logBox)

$statusLabel = New-Object System.Windows.Forms.Label
$statusLabel.Text = "Ready"
$statusLabel.Location = New-Object System.Drawing.Point(16, 490)
$statusLabel.AutoSize = $true
$statusLabel.Anchor = "Bottom, Left"
$form.Controls.Add($statusLabel)

$startButton = New-Object System.Windows.Forms.Button
$startButton.Text = "Start"
$startButton.Location = New-Object System.Drawing.Point(540, 484)
$startButton.Size = New-Object System.Drawing.Size(86, 30)
$startButton.Anchor = "Bottom, Right"
$form.Controls.Add($startButton)

$cancelButton = New-Object System.Windows.Forms.Button
$cancelButton.Text = "Cancel"
$cancelButton.Location = New-Object System.Drawing.Point(636, 484)
$cancelButton.Size = New-Object System.Drawing.Size(90, 30)
$cancelButton.Anchor = "Bottom, Right"
$cancelButton.Enabled = $false
$form.Controls.Add($cancelButton)

$script:BuildLogBox = $logBox
$script:BuildStatusLabel = $statusLabel
$script:BuildStartButton = $startButton
$script:BuildCancelButton = $cancelButton
$script:BuildActionBox = $actionBox
$script:BuildConfigBox = $configBox
$script:BuildRoot = $root
$script:BuildCMake = $cmake
$script:BuildReadobj = $readobj
$script:BuildTimer = New-Object System.Windows.Forms.Timer
$script:BuildTimer.Interval = 200
$script:BuildState = [pscustomobject]@{
    Steps = @()
    Index = 0
    Runner = $null
    CancelRequested = $false
    Package = $false
    Zip = $false
    Installer = $false
    Makensis = $null
    Preset = ""
}

function Write-BuildLog {
    param([string]$Text)
    $script:BuildLogBox.AppendText($Text + [Environment]::NewLine)
    $script:BuildLogBox.SelectionStart = $script:BuildLogBox.TextLength
    $script:BuildLogBox.ScrollToCaret()
}

function Complete-Build {
    param([string]$Status, [string]$Message)
    $script:BuildTimer.Stop()
    if ($script:BuildState.Runner) {
        $script:BuildState.Runner.Dispose()
        $script:BuildState.Runner = $null
    }
    $script:BuildStatusLabel.Text = $Status
    $script:BuildStartButton.Enabled = $true
    $script:BuildCancelButton.Enabled = $false
    $script:BuildActionBox.Enabled = $true
    $script:BuildConfigBox.Enabled = $script:BuildActionBox.SelectedIndex -eq 0 -or
        $script:BuildActionBox.SelectedIndex -eq 2
    if ($Message) {
        Write-BuildLog $Message
    }
}

function ConvertTo-QuotedProcessArgument {
    param([string]$Value)
    if ($Value.Length -gt 0 -and $Value -notmatch '[\s"]') {
        return $Value
    }
    $escaped = [regex]::Replace($Value, '(\\*)"', '$1$1\"')
    $escaped = [regex]::Replace($escaped, '(\\+)$', '$1$1')
    return '"' + $escaped + '"'
}

function Start-NextBuildStep {
    $state = $script:BuildState
    if ($state.CancelRequested) {
        Complete-Build "Cancelled" "Build cancelled."
        return
    }
    if ($state.Index -ge $state.Steps.Count) {
        if ($state.Package) {
            $outputs = @()
            if ($state.Zip) {
                $outputs += "Release ZIP: " + (Join-Path $script:BuildRoot "dist\Lazer-windows64.zip")
            }
            if ($state.Installer) {
                $outputs += "Installer EXE: " + (Join-Path $script:BuildRoot "dist\Lazer-windows64-setup.exe")
            }
            Complete-Build "Package ready" ($outputs -join [Environment]::NewLine)
            Write-BuildLog ("Release layout: " + (Join-Path $script:BuildRoot "dist\Lazer-win64"))
        } else {
            Complete-Build "Build complete" ("Build output: " + (Join-Path $script:BuildRoot ("build\" + $state.Preset)))
        }
        return
    }

    $step = $state.Steps[$state.Index]
    if ($step.Label -eq "Create release package") {
        $cache = Join-Path $script:BuildRoot ("build\" + $state.Preset + "\CMakeCache.txt")
        $pythonMatch = [regex]::Match((Get-Content $cache -Raw),
            '(?m)^_?Python3_EXECUTABLE:[^=]*=(.+)$')
        if (-not $pythonMatch.Success) {
            throw "Could not find Python3_EXECUTABLE or _Python3_EXECUTABLE in $cache"
        }
        $step.Executable = $pythonMatch.Groups[1].Value.Trim()
        $step.Arguments = @(
            (Join-Path $script:BuildRoot "tools\packaging\windows\build_installer.py"),
            "--layout", (Join-Path $script:BuildRoot "dist\Lazer-win64"),
            "--output-dir", (Join-Path $script:BuildRoot "dist"),
            "--readobj", $script:BuildReadobj
        )
        if (-not $state.Zip) {
            $step.Arguments += "--no-zip"
        }
        if (-not $state.Installer) {
            $step.Arguments += "--no-installer"
        }
        if ($state.Installer) {
            $step.Arguments += @("--makensis", $state.Makensis)
        }
    }

    Write-BuildLog ""
    Write-BuildLog ("> " + $step.Label)
    Write-BuildLog ("  " + $step.Executable + " " + ($step.Arguments -join " "))
    $quotedArguments = @($step.Arguments | ForEach-Object {
        ConvertTo-QuotedProcessArgument ([string]$_)
    })
    $script:BuildState.Runner = New-Object VentureBuildProcess -ArgumentList @(
        $step.Executable, ($quotedArguments -join " "), $script:BuildRoot)
}

$actionBox.add_SelectedIndexChanged({
    if ($actionBox.SelectedIndex -eq 1 -or $actionBox.SelectedIndex -eq 3) {
        $configBox.SelectedIndex = 1
        $configBox.Enabled = $false
    } else {
        $configBox.Enabled = $actionBox.SelectedIndex -eq 0 -or
            $actionBox.SelectedIndex -eq 2
    }
    switch ($actionBox.SelectedIndex) {
        1 { $destinationLabel.Text = "Build output: dist\Lazer-windows64.zip" }
        2 { $destinationLabel.Text = "Build output: dist\Lazer-windows64-setup.exe" }
        3 { $destinationLabel.Text = "Build output: dist\Lazer-windows64.zip and dist\Lazer-windows64-setup.exe" }
        default { $destinationLabel.Text = "Build output: build\windows-debug or build\windows-release" }
    }
}.GetNewClosure())

$script:BuildTimer.add_Tick({
    $state = $script:BuildState
    if (-not $state.Runner) {
        return
    }
    try {
        $output = $state.Runner.DrainOutput()
        if ($output) {
            $script:BuildLogBox.AppendText($output)
            $script:BuildLogBox.SelectionStart = $script:BuildLogBox.TextLength
            $script:BuildLogBox.ScrollToCaret()
        }
        if ($state.Runner.HasExited) {
            $exitCode = $state.Runner.WaitForExitAndGetCode()
            $output = $state.Runner.DrainOutput()
            if ($output) {
                $script:BuildLogBox.AppendText($output)
            }
            $state.Runner.Dispose()
            $state.Runner = $null
            if ($state.CancelRequested) {
                Complete-Build "Cancelled" "Build cancelled after the active command finished."
            } elseif ($exitCode -ne 0) {
                Complete-Build "Failed" ("ERROR: Command failed with exit code " + $exitCode)
            } else {
                $state.Index++
                Start-NextBuildStep
            }
        }
    } catch {
        Complete-Build "Failed" ("ERROR: " + $_.Exception.Message)
    }
}.GetNewClosure())

$startButton.add_Click({
    if (-not (Test-Path -LiteralPath $cmake -PathType Leaf)) {
        [System.Windows.Forms.MessageBox]::Show(
            "The pinned CMake toolchain is missing. Run: python tools\bootstrap.py",
            "Build tools missing", [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error) | Out-Null
        return
    }
    $actionIndex = $actionBox.SelectedIndex
    $package = $actionIndex -gt 0
    $zip = $actionIndex -eq 1 -or $actionIndex -eq 3
    $installer = $actionIndex -eq 2 -or $actionIndex -eq 3
    if ($package -and -not (Test-Path -LiteralPath $readobj -PathType Leaf)) {
        [System.Windows.Forms.MessageBox]::Show(
            "llvm-readobj is missing from .deps\llvm-mingw\bin. Run: python tools\bootstrap.py",
            "Build tools missing", [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error) | Out-Null
        return
    }
    $makensis = $null
    if ($installer) {
        $makensisCandidates = @(
            (Join-Path $root ".deps\nsis\makensis.exe"),
            $(if (${env:ProgramFiles(x86)}) { Join-Path ${env:ProgramFiles(x86)} "NSIS\makensis.exe" }),
            $(if ($env:ProgramFiles) { Join-Path $env:ProgramFiles "NSIS\makensis.exe" }),
            $(if (Get-Command makensis.exe -ErrorAction SilentlyContinue) { (Get-Command makensis.exe).Source }),
            $(if (Get-Command makensis -ErrorAction SilentlyContinue) { (Get-Command makensis).Source })
        )
        $makensis = $makensisCandidates | Where-Object {
            $_ -and (Test-Path -LiteralPath $_ -PathType Leaf)
        } | Select-Object -First 1
        if (-not $makensis) {
            [System.Windows.Forms.MessageBox]::Show(
                "NSIS is missing. Install NSIS or add makensis.exe to PATH.",
                "Installer tool missing", [System.Windows.Forms.MessageBoxButtons]::OK,
                [System.Windows.Forms.MessageBoxIcon]::Error) | Out-Null
            return
        }
    }
    $preset = if ($configBox.SelectedIndex -eq 0) { "windows-debug" } else { "windows-release" }
    $logBox.Clear()
    $statusLabel.Text = "Working..."
    $startButton.Enabled = $false
    $cancelButton.Enabled = $true
    $actionBox.Enabled = $false
    $configBox.Enabled = $false
    $script:BuildState.Steps = @(
        [pscustomobject]@{
            Label = "Configure $preset"
            Executable = $cmake
            Arguments = @("--preset", $preset)
        }
    )
    if ($package) {
        $script:BuildState.Steps += [pscustomobject]@{
            Label = "Build and prepare release layout"
            Executable = $cmake
            Arguments = @("--build", "--preset", $preset, "--target", "package-release")
        }
        $script:BuildState.Steps += [pscustomobject]@{
            Label = "Create release package"
            Executable = $null
            Arguments = @()
        }
    } else {
        $script:BuildState.Steps += [pscustomobject]@{
            Label = "Build $preset"
            Executable = $cmake
            Arguments = @("--build", "--preset", $preset)
        }
    }
    $script:BuildState.Index = 0
    $script:BuildState.CancelRequested = $false
    $script:BuildState.Package = $package
    $script:BuildState.Zip = $zip
    $script:BuildState.Installer = $installer
    $script:BuildState.Makensis = $makensis
    $script:BuildState.Preset = $preset
    $script:BuildTimer.Start()
    try {
        Start-NextBuildStep
    } catch {
        Complete-Build "Failed" ("ERROR: " + $_.Exception.Message)
    }
}.GetNewClosure())

$cancelButton.add_Click({
    $script:BuildState.CancelRequested = $true
    $cancelButton.Enabled = $false
    $statusLabel.Text = if ($script:BuildState.Runner) { "Cancelling after current command..." } else { "Cancelling..." }
}.GetNewClosure())

$form.add_FormClosing({
    param($sender, $eventArgs)
    if ($script:BuildState.Runner) {
        $eventArgs.Cancel = $true
        $script:BuildState.CancelRequested = $true
        $script:BuildCancelButton.Enabled = $false
        $script:BuildStatusLabel.Text = "Cancelling after current command..."
    }
}.GetNewClosure())

[void]$form.ShowDialog()
