param(
    [Parameter(Mandatory)][string]$Path,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_.-]+$')][string]$PackId
)

$ErrorActionPreference = 'Stop'
$installer = New-Object -ComObject WindowsInstaller.Installer
$database = $installer.OpenDatabase((Resolve-Path -LiteralPath $Path).Path, 1)

function Invoke-MsiSql([string]$Sql, [string[]]$Values = @()) {
    $view = $database.OpenView($Sql)
    try {
        if ($Values.Count) {
            $record = $installer.CreateRecord($Values.Count)
            for ($index = 0; $index -lt $Values.Count; ++$index) {
                $record.StringData($index + 1) = $Values[$index]
            }
            $view.Execute($record)
        } else {
            $view.Execute()
        }
    } finally {
        $view.Close()
    }
}

function Add-ControlEvent($Dialog, $Control, $Event, $Argument, $Condition, $Order) {
    Invoke-MsiSql 'INSERT INTO `ControlEvent` (`Dialog_`, `Control_`, `Event`, `Argument`, `Condition`, `Ordering`) VALUES (?, ?, ?, ?, ?, ?)' @(
        $Dialog, $Control, $Event, $Argument, $Condition, $Order)
}

# Use the product name for new installations, keeping the Velopack package ID for upgrades.
Invoke-MsiSql 'UPDATE `Property` SET `Value` = ? WHERE `Property` = ?' @('Nuvio', 'ApplicationFolderName')

# Use Velopack's directory browser and its localized labels in the existing install flow.
Invoke-MsiSql 'UPDATE `Control` SET `Control_Next` = ? WHERE `Dialog_` = ? AND `Control` = ?' @(
    'BrowseInstallFolder', 'VerifyReadyDlg', 'BannerBitmap')
$insertControl = 'INSERT INTO `Control` (`Dialog_`, `Control`, `Type`, `X`, `Y`, `Width`, `Height`, `Attributes`, `Property`, `Text`, `Control_Next`, `Help`) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)'
$pathDisplayAttributes = 0x60006 # Enabled, sunken, no prefix processing, no wrapping.
Invoke-MsiSql $insertControl @(
    'VerifyReadyDlg', 'BrowseInstallFolder', 'PushButton', 257, 168, 88, 18, 2, '', '[MsiReadyBtnChange]...', 'Install', '')
Invoke-MsiSql $insertControl @(
    'VerifyReadyDlg', 'InstallFolderLabel', 'Text', 25, 154, 225, 12, 2, '', '[MsiBrowsePathLabel]', '', '')
Invoke-MsiSql $insertControl @(
    'VerifyReadyDlg', 'InstallFolderPath', 'Text', 25, 168, 225, 18, $pathDisplayAttributes, '', '[INSTALLFOLDER]', '', '')
foreach ($control in 'InstallFolderLabel', 'InstallFolderPath') {
    Invoke-MsiSql 'INSERT INTO `ControlCondition` (`Dialog_`, `Control_`, `Action`, `Condition`) VALUES (?, ?, ?, ?)' @('VerifyReadyDlg', $control, 'Show', 'NOT Installed')
}
$existingDirectory = '(WixAppFolder = "WixPerUserFolder" AND NUVIO_USER_INSTALLDIR) OR (WixAppFolder = "WixPerMachineFolder" AND NUVIO_MACHINE_INSTALLDIR)'
Invoke-MsiSql 'INSERT INTO `ControlCondition` (`Dialog_`, `Control_`, `Action`, `Condition`) VALUES (?, ?, ?, ?)' @(
    'VerifyReadyDlg', 'BrowseInstallFolder', 'Show', "NOT Installed AND NOT VELOPACK_INSTALLDIR AND NOT ($existingDirectory)")
Add-ControlEvent 'VerifyReadyDlg' 'BrowseInstallFolder' '[_BrowseProperty]' 'INSTALLFOLDER' '1' 1
Add-ControlEvent 'VerifyReadyDlg' 'BrowseInstallFolder' 'SpawnDialog' 'BrowseDlg' '1' 2

# The browser's first SetTargetPath resolves the selection with a trailing backslash.
# Match a whole directory name, ignoring case, even when reopening the same folder.
Add-ControlEvent 'BrowseDlg' 'OK' '[INSTALLFOLDER]' '[INSTALLFOLDER][ApplicationFolderName]\' 'NOT (INSTALLFOLDER ~>> "\Nuvio\")' 2
Add-ControlEvent 'BrowseDlg' 'OK' 'SetTargetPath' 'INSTALLFOLDER' '1' 3

# Validate the final destination, then restore the directory identifier.
Invoke-MsiSql 'DELETE FROM `ControlEvent` WHERE `Dialog_` = ? AND `Control_` = ? AND `Event` = ?' @(
    'BrowseDlg', 'OK', 'EndDialog')
Invoke-MsiSql 'UPDATE `ControlEvent` SET `Ordering` = 5 WHERE `Dialog_` = ? AND `Control_` = ? AND `Event` = ?' @(
    'BrowseDlg', 'OK', 'DoAction')
Invoke-MsiSql 'UPDATE `ControlEvent` SET `Ordering` = 7 WHERE `Dialog_` = ? AND `Control_` = ? AND `Event` = ?' @(
    'BrowseDlg', 'OK', 'SpawnDialog')
Add-ControlEvent 'BrowseDlg' 'OK' '[WIXUI_INSTALLDIR]' '[INSTALLFOLDER]' 'NOT WIXUI_DONTVALIDATEPATH' 4
Add-ControlEvent 'BrowseDlg' 'OK' '[WIXUI_INSTALLDIR]' 'INSTALLFOLDER' 'NOT WIXUI_DONTVALIDATEPATH' 6
Add-ControlEvent 'BrowseDlg' 'OK' 'EndDialog' 'Return' 'WIXUI_DONTVALIDATEPATH OR WIXUI_INSTALLDIR_VALID = "1"' 8

# The cached MSI of 0.3.3 and earlier recursively deletes the install root
# during removal. Detect those packages for the error message and keep them
# out of the set of products Windows Installer is allowed to remove.
$view = $database.OpenView('SELECT `UpgradeCode`, `VersionMax`, `Language`, `Attributes` FROM `Upgrade` WHERE `ActionProperty` = ''WIX_UPGRADE_DETECTED''')
try {
    $view.Execute()
    $upgrade = $view.Fetch()
    $upgradeCode = $upgrade.StringData(1)
    $upgradeVersion = $upgrade.StringData(2)
    $upgradeLanguage = $upgrade.StringData(3)
    $upgradeAttributes = $upgrade.IntegerData(4)
} finally {
    $view.Close()
}
$firstSafeMsiVersion = '0.3.4'
$versionMinInclusive = 0x100
$onlyDetect = 0x2
Invoke-MsiSql 'DELETE FROM `Upgrade` WHERE `ActionProperty` = ?' @('WIX_UPGRADE_DETECTED')
if ([version]$upgradeVersion -gt [version]'0.3.4.0') {
    Invoke-MsiSql 'INSERT INTO `Upgrade` (`UpgradeCode`, `VersionMin`, `VersionMax`, `Language`, `Attributes`, `ActionProperty`) VALUES (?, ?, ?, ?, ?, ?)' @(
        $upgradeCode, $firstSafeMsiVersion, $upgradeVersion, $upgradeLanguage, ($upgradeAttributes -bor $versionMinInclusive), 'WIX_UPGRADE_DETECTED')
}
Invoke-MsiSql 'INSERT INTO `Upgrade` (`UpgradeCode`, `VersionMax`, `Language`, `Attributes`, `ActionProperty`) VALUES (?, ?, ?, ?, ?)' @(
    $upgradeCode, $firstSafeMsiVersion, $upgradeLanguage, $onlyDetect, 'NUVIO_LEGACY_MSI_DETECTED')
Invoke-MsiSql 'INSERT INTO `LaunchCondition` (`Condition`, `Description`) VALUES (?, ?)' @(
    'Installed OR NOT NUVIO_LEGACY_MSI_DETECTED',
    'An older Nuvio installer could delete files in the installation folder. Open Nuvio and use Settings > Help & About > Check for updates.')

# Restore the directory registered by a previous MSI, independently for each scope.
Invoke-MsiSql 'CREATE TABLE `AppSearch` (`Property` CHAR(72) NOT NULL, `Signature_` CHAR(72) NOT NULL PRIMARY KEY `Property`, `Signature_`)'
Invoke-MsiSql 'CREATE TABLE `RegLocator` (`Signature_` CHAR(72) NOT NULL, `Root` SHORT NOT NULL, `Key` CHAR(255) NOT NULL, `Name` CHAR(255), `Type` SHORT PRIMARY KEY `Signature_`)'
Invoke-MsiSql 'CREATE TABLE `Signature` (`Signature` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `MinVersion` CHAR(20), `MaxVersion` CHAR(20), `MinSize` LONG, `MaxSize` LONG, `MinDate` LONG, `MaxDate` LONG, `Languages` CHAR(255) PRIMARY KEY `Signature`)'
Invoke-MsiSql 'INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES (?, ?)' @('AppSearch', 50)
$uninstallKey = "Software\Microsoft\Windows\CurrentVersion\Uninstall\MSI:$PackId"
foreach ($scope in @(
    @{ Name = 'User'; Root = 1; Property = 'NUVIO_USER_INSTALLDIR'; Folder = 'WixPerUserFolder'; DefaultFolder = 'LocalAppDataFolder'; Context = 'NOT ALLUSERS=1'; Order = 4; Sequence = 995 }
    @{ Name = 'Machine'; Root = 2; Property = 'NUVIO_MACHINE_INSTALLDIR'; Folder = 'WixPerMachineFolder'; DefaultFolder = 'ProgramFiles64Folder'; Context = 'ALLUSERS=1'; Order = 5; Sequence = 996 }
)) {
    $property = $scope.Property
    $signature = "Nuvio$($scope.Name)InstallDirectory"
    # Type 18 reads the raw string from the 64-bit registry view used by the MSI.
    Invoke-MsiSql 'INSERT INTO `RegLocator` (`Signature_`, `Root`, `Key`, `Name`, `Type`) VALUES (?, ?, ?, ?, ?)' @(
        $signature, $scope.Root, $uninstallKey, 'InstallLocation', 18)
    Invoke-MsiSql 'INSERT INTO `AppSearch` (`Property`, `Signature_`) VALUES (?, ?)' @($property, $signature)
    $defaultCondition = "WixAppFolder = `"$($scope.Folder)`" AND NOT VELOPACK_INSTALLDIR"
    Invoke-MsiSql 'DELETE FROM `ControlEvent` WHERE `Dialog_` = ? AND `Control_` = ? AND `Event` = ? AND `Condition` = ?' @(
        'InstallScopeDlg', 'Next', '[INSTALLFOLDER]', $defaultCondition)
    Add-ControlEvent 'InstallScopeDlg' 'Next' '[INSTALLFOLDER]' "[$($scope.DefaultFolder)][ApplicationFolderName]" "$defaultCondition AND NOT $property" $scope.Order
    Add-ControlEvent 'InstallScopeDlg' 'Next' '[INSTALLFOLDER]' "[$property]" "$defaultCondition AND $property" $scope.Order

    $action = "SetPreviousInstallFolderPer$($scope.Name)"
    Invoke-MsiSql 'INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES (?, ?, ?, ?)' @(
        $action, 51, 'INSTALLFOLDER', "[$property]")
    $quietCondition = "NOT Installed AND NOT VELOPACK_INSTALLDIR AND UILevel<5 AND $($scope.Context)"
    Invoke-MsiSql 'UPDATE `InstallExecuteSequence` SET `Condition` = ? WHERE `Action` = ?' @(
        "$quietCondition AND NOT $property", "SetQuietDefaultInstallFolderPer$($scope.Name)")
    Invoke-MsiSql 'INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES (?, ?, ?)' @(
        $action, "$quietCondition AND $property", $scope.Sequence)
}
$view = $database.OpenView('SELECT `Value` FROM `Property` WHERE `Property` = ''SecureCustomProperties''')
try {
    $view.Execute()
    $secureProperties = $view.Fetch().StringData(1)
} finally {
    $view.Close()
}
Invoke-MsiSql 'UPDATE `Property` SET `Value` = ? WHERE `Property` = ?' @(
    "$secureProperties;INSTALLFOLDER;NUVIO_LEGACY_MSI_DETECTED;NUVIO_USER_INSTALLDIR;NUVIO_MACHINE_INSTALLDIR", 'SecureCustomProperties')

# An arbitrary destination may contain other user files. Leave file removal
# to Windows Installer's component tracking instead of recursively clearing it.
foreach ($action in 'SetRustCleanupData', 'RustCleanup') {
    Invoke-MsiSql 'DELETE FROM `InstallExecuteSequence` WHERE `Action` = ?' @($action)
    Invoke-MsiSql 'DELETE FROM `CustomAction` WHERE `Action` = ?' @($action)
}
$database.Commit()
