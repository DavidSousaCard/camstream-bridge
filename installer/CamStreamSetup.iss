; CamStream Setup — instalador unificado (Inno Setup 6)
; Componentes selecionaveis:
;   link   = plugin CamStream Link p/ OBS Studio
;   bridge = cliente CamStream Bridge (NDI p/ outros programas)
; Payload esperado (montado pelo CI):
;   payload\link\camstream-link.dll
;   payload\link\data\*            (locale + placeholder.jpg)
;   payload\bridge\camstream-bridge.exe
;   payload\bridge\*.dll           (FFmpeg LGPL)
; Compilar: ISCC.exe /DMyAppVersion=1.3.0 CamStreamSetup.iss

#ifndef MyAppVersion
  #define MyAppVersion "1.3.0"
#endif
#ifndef PayloadDir
  #define PayloadDir "payload"
#endif

[Setup]
AppId={{7C4A2E91-5B3D-4F08-9A6E-2D1B8C5F4A70}
AppName=CamStream
AppVersion={#MyAppVersion}
AppVerName=CamStream {#MyAppVersion}
AppPublisher=Duo Midia & Apps
VersionInfoVersion={#MyAppVersion}
VersionInfoProductName=CamStream
VersionInfoDescription=CamStream Link (plugin OBS) e CamStream Bridge (cliente NDI) para o CamStream Pro
LicenseFile=LICENCA.txt
DefaultDirName={autopf}\CamStream
DefaultGroupName=CamStream
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=Output
OutputBaseFilename=CamStream-Setup-{#MyAppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
UninstallDisplayName=CamStream {#MyAppVersion}

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Completa / Full (OBS + Bridge)"
Name: "custom"; Description: "Personalizada / Custom"; Flags: iscustom

[Components]
Name: "link"; Description: "CamStream Link — plugin para OBS Studio"; Types: full custom
Name: "bridge"; Description: "CamStream Bridge — cliente para vMix, Corte e outros (NDI)"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Criar atalho do CamStream Bridge na area de trabalho"; Components: bridge; Flags: unchecked
Name: "startup"; Description: "Iniciar o CamStream Bridge com o Windows"; Components: bridge; Flags: unchecked

[Files]
; Bridge: pasta do programa
Source: "{#PayloadDir}\bridge\*"; DestDir: "{app}\Bridge"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: bridge
Source: "LICENCA.txt"; DestDir: "{app}"; Flags: ignoreversion
; Link: ProgramData (layout conforme versao do OBS)
Source: "{#PayloadDir}\link\camstream-link.dll"; DestDir: "{commonappdata}\obs-studio\plugins\camstream-link"; Flags: ignoreversion; Components: link; Check: UseNewLayout
Source: "{#PayloadDir}\link\camstream-link.dll"; DestDir: "{commonappdata}\obs-studio\plugins\camstream-link\bin\64bit"; Flags: ignoreversion; Components: link; Check: not UseNewLayout
Source: "{#PayloadDir}\link\data\*"; DestDir: "{commonappdata}\obs-studio\plugins\camstream-link\data"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: link

[Icons]
Name: "{group}\CamStream Bridge"; Filename: "{app}\Bridge\camstream-bridge.exe"; Components: bridge
Name: "{autodesktop}\CamStream Bridge"; Filename: "{app}\Bridge\camstream-bridge.exe"; Tasks: desktopicon; Components: bridge
Name: "{commonstartup}\CamStream Bridge"; Filename: "{app}\Bridge\camstream-bridge.exe"; Tasks: startup; Components: bridge

[Run]
Filename: "{app}\Bridge\camstream-bridge.exe"; Description: "Abrir o CamStream Bridge agora"; Flags: nowait postinstall skipifsilent unchecked; Components: bridge

[InstallDelete]
Type: files; Name: "{commonappdata}\obs-studio\plugins\camstream-link\bin\64bit\camstream-link.dll"; Check: UseNewLayout
Type: files; Name: "{commonappdata}\obs-studio\plugins\camstream-link\camstream-link.dll"; Check: not UseNewLayout

[UninstallDelete]
Type: files; Name: "{commonappdata}\obs-studio\plugins\camstream-link\camstream-link.dll"
Type: files; Name: "{commonappdata}\obs-studio\plugins\camstream-link\bin\64bit\camstream-link.dll"
Type: filesandordirs; Name: "{commonappdata}\obs-studio\plugins\camstream-link\data"
Type: dirifempty; Name: "{commonappdata}\obs-studio\plugins\camstream-link\bin\64bit"
Type: dirifempty; Name: "{commonappdata}\obs-studio\plugins\camstream-link\bin"
Type: dirifempty; Name: "{commonappdata}\obs-studio\plugins\camstream-link"

[Code]
var
  ObsMajorVersion: Integer;

function UseNewLayout(): Boolean;
begin
  Result := ObsMajorVersion >= 33;
end;

procedure DetectObs();
var
  Dir, VersionStr: String;
  P: Integer;
begin
  ObsMajorVersion := -1;
  if RegQueryStringValue(HKLM32, 'SOFTWARE\OBS Studio', '', Dir) or
     RegQueryStringValue(HKLM64, 'SOFTWARE\OBS Studio', '', Dir) or
     RegQueryStringValue(HKCU, 'SOFTWARE\OBS Studio', '', Dir) then
  begin
    if GetVersionNumbersString(
         AddBackslash(Dir) + 'bin\64bit\obs64.exe', VersionStr) then
    begin
      P := Pos('.', VersionStr);
      if P > 1 then
        ObsMajorVersion := StrToIntDef(Copy(VersionStr, 1, P - 1), -1);
    end;
  end;
  Log('OBS versao principal detectada: ' + IntToStr(ObsMajorVersion));
end;

function ObsIsRunning(): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec(ExpandConstant('{cmd}'),
    '/C tasklist /FI "IMAGENAME eq obs64.exe" /NH | find /I "obs64.exe" >nul',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode = 0);
end;

function InitializeSetup(): Boolean;
begin
  DetectObs();
  Result := True;
  while ObsIsRunning() do
  begin
    if MsgBox('O OBS Studio esta aberto. Feche o OBS para instalar ' +
              'e clique em OK para continuar.' + #13#10#13#10 +
              'OBS Studio is open. Close OBS to install, then ' +
              'click OK to continue.',
              mbInformation, MB_OKCANCEL) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
  end;
end;

procedure SetFirewallRule(CreateRule: Boolean);
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\netsh.exe'),
    'advfirewall firewall delete rule name="CamStream Discovery (UDP 47810)"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  if CreateRule then
    Exec(ExpandConstant('{sys}\netsh.exe'),
      'advfirewall firewall add rule name="CamStream Discovery (UDP 47810)" ' +
      'dir=in action=allow protocol=UDP localport=47810 ' +
      'profile=private enable=yes',
      '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    SetFirewallRule(True);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    SetFirewallRule(False);
end;
