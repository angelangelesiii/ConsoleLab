# SPDX-License-Identifier: GPL-3.0-or-later
[CmdletBinding(SupportsShouldProcess)]
param(
    [string] $ExecutablePath = (Join-Path $PSScriptRoot '../build/ConsoleLab.exe')
)

$ErrorActionPreference = 'Stop'
if (-not $env:OS -or $env:OS -ne 'Windows_NT') {
    throw 'ConsoleLab session registration requires Windows.'
}

$executable = Get-Item -LiteralPath $ExecutablePath
if ($executable.PSIsContainer -or $executable.Name -ne 'ConsoleLab.exe') {
    throw 'Pass the path to the built ConsoleLab.exe.'
}

if (-not $PSCmdlet.ShouldProcess($executable.FullName, 'Register ConsoleLab for .clsession files for the current user')) {
    return
}

if (-not ('ConsoleLab.AssociationChange' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

namespace ConsoleLab {
    public static class AssociationChange {
        [DllImport("shell32.dll")]
        private static extern void SHChangeNotify(int eventId, uint flags, IntPtr item1, IntPtr item2);

        public static void Broadcast() {
            const int SHCNE_ASSOCCHANGED = 0x08000000;
            const uint SHCNF_IDLIST = 0;
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, IntPtr.Zero, IntPtr.Zero);
        }
    }
}
'@
}

$classes = 'HKEY_CURRENT_USER\Software\Classes'
$extension = '.clsession'
$progId = 'ConsoleLab.Session'
$openCommand = '"{0}" "%1"' -f $executable.FullName
$icon = '"{0}",-101' -f $executable.FullName

[Microsoft.Win32.Registry]::SetValue("$classes\$progId", '', 'ConsoleLab Session')
[Microsoft.Win32.Registry]::SetValue("$classes\$progId\DefaultIcon", '', $icon)
[Microsoft.Win32.Registry]::SetValue("$classes\$progId\shell\open\command", '', $openCommand)
[Microsoft.Win32.Registry]::SetValue("$classes\$extension\OpenWithProgids", $progId, '')

# Preserve any explicit Explorer selection and any existing default from HKCU or HKLM.
$userChoiceKey = "HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\$extension\UserChoice"
$userChoice = [Microsoft.Win32.Registry]::GetValue($userChoiceKey, 'ProgId', $null)
$currentDefault = [Microsoft.Win32.Registry]::GetValue("HKEY_CLASSES_ROOT\$extension", '', $null)
if (-not $userChoice -and -not $currentDefault) {
    [Microsoft.Win32.Registry]::SetValue("$classes\$extension", '', $progId)
}

[ConsoleLab.AssociationChange]::Broadcast()
if (($userChoice -and $userChoice -ne $progId) -or (-not $userChoice -and $currentDefault -and $currentDefault -ne $progId)) {
    Write-Output 'ConsoleLab is available via Open with. Your current default is still selected.'
} else {
    Write-Output "Registered $extension files with $($executable.FullName)."
}
