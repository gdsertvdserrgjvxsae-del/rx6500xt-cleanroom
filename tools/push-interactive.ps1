# push-interactive.ps1
# Interactive wrapper to push clean-room source to GitHub via GitHub REST API without installing git.
# Token is read via secure masked prompt, passed in memory via stdin to python, never written to disk or logs.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)]
    [string]$Repo,    # e.g. "yourname/rx6500xt-cleanroom" or full GitHub URL

    [string]$Branch = "main",
    [switch]$NoWaitCi
)
$ErrorActionPreference = 'Stop'

if ($Repo -match '^https?://github\.com/(.+?)(\.git)?/?$') {
    $Repo = $Matches[1]
}
if ($Repo -notmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$') {
    throw "Repo 格式应为 owner/repo（例如 yourname/rx6500xt-cleanroom），收到: $Repo"
}

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$pyScript = Join-Path $root 'tools\github-api-push.py'

# Locate python
$pyExe = $null
foreach ($cand in @('python', 'py')) {
    $cmd = Get-Command $cand -ErrorAction SilentlyContinue
    if ($cmd) { $pyExe = $cmd.Source; break }
}
if (-not $pyExe) { throw "未找到 python。请安装 Python 3（或确认 python 在 PATH 中）。" }
$pyArgs = @()
if ((Split-Path $pyExe -Leaf) -match '^py\.exe$') { $pyArgs = @('-3') }

$secure = Read-Host -Prompt "请输入 GitHub Personal Access Token（粘贴时屏幕不显示明文，按回车确认）" -AsSecureString
$bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secure)
$plain = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr)
[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr)
if ([string]::IsNullOrWhiteSpace($plain)) { throw "Token 不能为空" }

Write-Host "Token 已读取（不落盘）。正在上传干净源码到 $Repo 分支 $Branch ..."
$pyAll = $pyArgs + @($pyScript, '--repo', $Repo, '--branch', $Branch, '--token-stdin')
if (-not $NoWaitCi) { $pyAll += '--wait-ci' }

try {
    $plain | & $pyExe @pyAll
    $rc = $LASTEXITCODE
} finally {
    $plain = $null
    [GC]::Collect()
}
Write-Host "脚本退出码: $rc"
exit $rc
