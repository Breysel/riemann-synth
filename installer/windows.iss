; The Windows installer: puts the VST3 where every host looks for it. Built by the cloud build with Inno Setup:
;   iscc /DVersion=0.1.0 installer/windows.iss
#ifndef Version
#define Version "0.1.0"
#endif
#ifndef Label
#define Label Version
#endif

[Setup]
AppId={{8E0C3A52-6C4B-4B0E-9E55-52C1D3A1B7F4}
AppName=Riemann Synth
AppVersion={#Label}
VersionInfoVersion={#Version}
AppPublisher=Daniel Breyer
AppPublisherURL=https://brumm.club
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=out
OutputBaseFilename=Riemann-Synth-{#Label}-windows
Compression=lzma2
SolidCompression=yes
Uninstallable=yes
; not inside the VST3 bundle: that folder is the plugin's, and deleting it would delete the uninstaller
UninstallFilesDir={commonpf64}\Riemann Synth
; shown to read, not to accept: the GPL asks nobody to agree to it in order to use the program
InfoBeforeFile=..\LICENSE
WizardStyle=modern

[Files]
Source: "..\build\RiemannSynth_artefacts\Release\VST3\Riemann Synth.vst3\*"; DestDir: "{commoncf64}\VST3\Riemann Synth.vst3"; Flags: recursesubdirs ignoreversion

[Messages]
WelcomeLabel2=This puts the Riemann Synth (VST3) into the folder where Ableton Live, FL Studio, Bitwig and other hosts look for plugins.%n%nThe window needs Microsoft's WebView2, which Windows 11 has and Windows 10 gets with Edge.
