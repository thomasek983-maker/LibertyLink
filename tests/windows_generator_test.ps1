param([string]$BuildScript=(Join-Path (Split-Path -Parent $PSScriptRoot) 'tools/build-engine.ps1'))
$ErrorActionPreference='Stop'
# Parse only the selection helper: never execute the build/checkout script.
$path=$BuildScript
$tokens=$null; $errors=$null
$ast=[System.Management.Automation.Language.Parser]::ParseFile($path,[ref]$tokens,[ref]$errors)
if($errors.Count){throw ($errors|Out-String)}
$fn=$ast.Find({param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Get-LibertyLinkGenerator'},$true)
if(!$fn){throw 'Generator helper missing'}
. ([ScriptBlock]::Create($fn.Extent.Text))
if((Get-LibertyLinkGenerator -Version '18.0.0' -Override '') -ne 'Visual Studio 18 2026'){throw 'VS18 selection failed'}
if((Get-LibertyLinkGenerator -Version '17.14.4' -Override '') -ne 'Visual Studio 17 2022'){throw 'VS17 selection failed'}
if((Get-LibertyLinkGenerator -Version '18.0.0' -Override 'Visual Studio 17 2022') -ne 'Visual Studio 17 2022'){throw 'Explicit override failed'}
foreach($case in @(@{v='16.0';o=''},@{v='';o=''},@{v='18.0';o='Ninja'})){
 $rejected=$false;try{Get-LibertyLinkGenerator -Version $case.v -Override $case.o|Out-Null}catch{$rejected=$true}
 if(!$rejected){throw 'Invalid toolchain accepted'}
}
Write-Output 'Windows generator selection fixtures passed'
