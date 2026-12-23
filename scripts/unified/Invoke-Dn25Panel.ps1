[CmdletBinding(DefaultParameterSetName='Verify')]
param(
    [Parameter(Mandatory,ParameterSetName='Attach')][int]$AttachProcessId,
    [Parameter(Mandatory,ParameterSetName='Requests')][switch]$BindButtonRequests,
    [Parameter(Mandatory,ParameterSetName='Requests')]
    [Parameter(Mandatory,ParameterSetName='Attach')][string]$ExpectedProject,
    [Parameter(ParameterSetName='Attach')][switch]$RepairButtonBindings,
    [Parameter(ParameterSetName='Attach')][switch]$InspectButtonRequests,
    [Parameter(ParameterSetName='Verify')][switch]$Verify,
    [Parameter(Mandatory,ParameterSetName='Apply')][switch]$Apply,
    [Parameter(Mandatory,ParameterSetName='Apply')][string]$CopyProject,
    [Parameter(Mandatory,ParameterSetName='Apply')][string]$OutputParent,
    [Parameter(Mandatory,ParameterSetName='Apply')][string]$Device,
    [Parameter(Mandatory,ParameterSetName='Apply')][string]$Screen,
    [Parameter(Mandatory,ParameterSetName='Apply')][string]$Connection,
    [Parameter(Mandatory,ParameterSetName='Apply')][ValidateRange(0,65535)][int]$X,
    [Parameter(Mandatory,ParameterSetName='Apply')][ValidateRange(0,65535)][int]$Y
)
$ErrorActionPreference='Stop'
if (-not [Environment]::Is64BitProcess) { throw 'Use 64-bit PowerShell.' }
$api=Join-Path $env:ProgramFiles 'Siemens\Automation\Portal V20\PublicAPI\V20'
$compiler=Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$exe=Join-Path ([IO.Path]::GetTempPath()) ('Dn25Panel-'+[Guid]::NewGuid()+'.exe')
try {
    & $compiler /nologo /target:exe /platform:x64 "/out:$exe" "/reference:$api\Siemens.Engineering.dll" "/reference:$api\Siemens.Engineering.Hmi.dll" (Join-Path $PSScriptRoot 'Dn25Panel.cs')
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'V20 API compilation failed.' }
    $probe=@(& $exe --verify)
    if ($LASTEXITCODE -ne 0 -or $probe -notcontains 'Read-only verification; no Portal session.') { throw 'V20 assembly probe failed.' }
    $probe
    if ($BindButtonRequests) {
        $expected=(Get-Item -LiteralPath $ExpectedProject).FullName
        $approved=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../../水介质电磁阀测试/电磁阀测试1.ap20')).FullName
        if ($expected -ne $approved) { throw 'Unexpected DN25 project path.' }
        & $exe --requests 0 $approved
        if ($LASTEXITCODE -ne 0) { throw 'DN25 request binding did not complete; see diagnostic above.' }
    }
    if ($PSCmdlet.ParameterSetName -eq 'Attach') {
        $expected=(Get-Item -LiteralPath $ExpectedProject -ErrorAction Stop).FullName
        if ($InspectButtonRequests -and $RepairButtonBindings) { throw 'Choose one operation.' }
        $operation=if ($InspectButtonRequests) { '--inspect-requests' } elseif ($RepairButtonBindings) { '--repair' } else { '--attach' }
        & $exe $operation $AttachProcessId $expected
        if ($LASTEXITCODE -ne 0) { throw 'DN25 attach edit failed; see TIA error above.' }
    }
    if ($Apply) {
        $repo=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName.TrimEnd('\')
        $inputPath=(Get-Item -LiteralPath $CopyProject).FullName
        $outputPath=(Get-Item -LiteralPath $OutputParent).FullName
        foreach ($path in @($inputPath,$outputPath)) {
            if ($path -eq $repo -or $path.StartsWith($repo+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Use a closed copy and output parent outside the repository.' }
        }
        & $exe --stage $inputPath $outputPath $Device $Screen $Connection "$X,$Y"
        if ($LASTEXITCODE -ne 0) { throw 'Panel generation failed; discard the printed staging directory.' }
    }
} finally {
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe }
}