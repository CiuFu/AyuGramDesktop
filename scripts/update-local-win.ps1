param(
	[Parameter(Mandatory = $true)]
	[string]$InstallDir,
	[string]$Repo = 'CiuFu/AyuGramDesktop',
	[ValidateSet('Release', 'Debug')]
	[string]$BuildType = 'Release',
	[string]$Tag = '',
	[string]$RunId = ''
)

$ErrorActionPreference = 'Stop'

if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
	throw 'GitHub CLI (gh) is required but not found in PATH.'
}

$targetDir = [System.IO.Path]::GetFullPath($InstallDir)
$running = Get-Process -Name 'AyuGram' -ErrorAction SilentlyContinue
if ($running) {
	$paths = ($running | ForEach-Object { $_.Path }) -join ', '
	throw "AyuGram is currently running ($paths). Close it first, then re-run."
}

$tempDir = Join-Path $env:TEMP ("ayugram-update-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Path $tempDir -Force | Out-Null

try {
	$sourceDir = $tempDir
	if ($Tag) {
		Write-Host "Downloading release $Tag from $Repo..."
		gh release download $Tag --repo $Repo --pattern "AyuGram-win64-Release-*.zip" --dir $tempDir
		if ($LASTEXITCODE -ne 0) { throw "Failed to download release $Tag." }
		$zip = Get-ChildItem $tempDir -Filter '*.zip' | Select-Object -First 1
		if (-not $zip) { throw 'Release archive not found.' }
		$extractDir = Join-Path $tempDir 'extracted'
		Expand-Archive -Path $zip.FullName -DestinationPath $extractDir -Force
		$sourceDir = $extractDir
	} else {
		$artifactName = "AyuGram-win64-$BuildType"
		if (-not $RunId) {
			Write-Host "Finding latest successful $BuildType run in $Repo..."
			$runs = gh run list --repo $Repo --workflow build-win.yml --status success --limit 20 --json databaseId,displayTitle,headBranch | ConvertFrom-Json
			foreach ($r in $runs) {
				$arts = gh api "repos/$Repo/actions/runs/$($r.databaseId)/artifacts" | ConvertFrom-Json
				if ($arts.artifacts | Where-Object { $_.name -eq $artifactName -and -not $_.expired }) {
					$RunId = [string]$r.databaseId
					Write-Host "Selected run $RunId ($($r.headBranch): $($r.displayTitle))"
					break
				}
			}
			if (-not $RunId) {
				throw "No non-expired '$artifactName' artifact found in recent successful runs."
			}
		}
		Write-Host "Downloading $artifactName from run $RunId..."
		gh run download $RunId --repo $Repo --name $artifactName --dir $tempDir
		if ($LASTEXITCODE -ne 0) { throw "Failed to download artifact $artifactName." }
	}

	$newExe = Join-Path $sourceDir 'AyuGram.exe'
	if (-not (Test-Path $newExe)) {
		throw "Downloaded package is missing AyuGram.exe in $sourceDir."
	}
	$exeInfo = Get-Item $newExe
	if ($exeInfo.Length -lt 10MB) {
		throw "Downloaded AyuGram.exe looks unexpectedly small ($($exeInfo.Length) bytes)."
	}

	if (-not (Test-Path $targetDir)) {
		New-Item -ItemType Directory -Path $targetDir -Force | Out-Null
	}

	$tdataPath = Join-Path $targetDir 'tdata'
	if (Test-Path $tdataPath) {
		Write-Host "Preserving existing tdata untouched: $tdataPath"
	} else {
		Write-Host "Note: no existing tdata in $targetDir (first-time setup will create one)."
	}

	Copy-Item -Path $newExe -Destination (Join-Path $targetDir 'AyuGram.exe') -Force

	$newModules = Join-Path $sourceDir 'modules'
	if (Test-Path $newModules) {
		$dstModules = Join-Path $targetDir 'modules'
		if (Test-Path $dstModules) {
			Remove-Item -Path $dstModules -Recurse -Force
		}
		Copy-Item -Path $newModules -Destination $dstModules -Recurse -Force
	}

	$sizeMb = [Math]::Round($exeInfo.Length / 1MB, 1)
	Write-Host "Updated $targetDir successfully (AyuGram.exe: $sizeMb MB). tdata was not modified."
} finally {
	if (Test-Path $tempDir) {
		Remove-Item -Path $tempDir -Recurse -Force -ErrorAction SilentlyContinue
	}
}
