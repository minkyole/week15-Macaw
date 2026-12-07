local function source(Name)
    local F = assert(io.open(TEST_SCRIPT_ROOT .. Name, 'rb'))
    local S = F:read('*a'); F:close(); return S
end
local Player, Lobby = source('PlayerController.lua'), source('Lobby.lua')
local Keys, Buttons = {}, {}
for I,Name in ipairs({'Space','E','Q','T','R','Shift','Tab','Alt','MouseRight','MouseLeft','W','S','D','A','Enter','Escape','LeftShift','RightShift','LeftAlt','RightAlt','P','Backspace','Digit1','Digit2','Digit3'}) do Keys[Name]=100+I end
for I,Name in ipairs({'South','East','West','North','Back','Start','LeftShoulder','RightShoulder','RightStick','Touchpad','DpadUp','DpadDown','DpadLeft','DpadRight'}) do Buttons[Name]=I-1 end
local Devices, Down, Pressed, Keyboard, KeyboardPressed = {}, {}, {}, {}, {}
local MouseX, MouseY = 0, 0
local function Pad(Id,Type)
    return {Connected=true,DeviceId=Id,Type=Type,Name=Type,LeftX=0,LeftY=0,RightX=0,RightY=0,LeftTrigger=0,RightTrigger=0}
end
local Input = {
    IsGamepadConnected=function(I) return Devices[I]~=nil end,
    GetGamepadState=function(I) local P={};for K,V in pairs(Devices[I]) do P[K]=V end;return P end,
    IsGamepadButtonDown=function(B,I) return Down[I] and Down[I][B] or false end,
    WasGamepadButtonPressed=function(B,I) return Pressed[I] and Pressed[I][B] or false end,
    IsDown=function(K) return Keyboard[K] or false end,
    WasPressed=function(K) return KeyboardPressed[K] or false end,
    GetMouseDelta=function() return MouseX,MouseY end
}
local Env = setmetatable({Input=Input,Key=Keys,GamepadButton=Buttons},{__index=_G})
local Section = assert(Player:match('%-%- BEGIN GAMEPAD CONTROLS(.-)%-%- END GAMEPAD CONTROLS'))
local F = assert(loadstring(Section .. '\nreturn UpdateControls, ControlDown, ControlPressed, ControlAxis, ControlHint, PadMenuSelection, Controls'))
setfenv(F, Env)
local Update, Held, Press, Axis, Hint, Menu, Controls = F()
Update(); assert(Hint('Space',Keys.Space)=='Space')
Devices[0]=Pad(7,'Xbox');Update()
assert(Hint('Space',Keys.Space)=='A' and Hint('E',Keys.E)=='B')
assert(Hint('Q',Keys.Q)=='X' and Hint('T',Keys.T)=='Y')
assert(Hint('우',Keys.MouseRight)=='LT' and Hint('좌',Keys.MouseLeft)=='RT')
Devices[0].LeftX=.25;Devices[0].LeftY=.6;Update()
assert(Axis(Keys.D,Keys.A)==.25 and Axis(Keys.W,Keys.S)==.6,'analog strength preserved')
Keyboard[Keys.W]=true; assert(Axis(Keys.W,Keys.S)==1,'keyboard + stick clamped');Keyboard={}
Pressed[0]={[Buttons.South]=true};Down[0]={[Buttons.South]=true}
assert(Press(Keys.Space) and Held(Keys.Space),'jump mapping')
Pressed={};Down[0]={[Buttons.RightShoulder]=true,[Buttons.LeftShoulder]=true,[Buttons.Back]=true}
assert(Held(Keys.Shift) and Held(Keys.R) and Held(Keys.Tab),'run/emote/score mapping')
Devices[0].RightTrigger=.8;Update();assert(Press(Keys.MouseLeft),'trigger rising edge')
Update();assert(not Press(Keys.MouseLeft) and Held(Keys.MouseLeft),'held trigger does not repeat')
Devices[0].RightTrigger=0;Update();Devices[0].RightTrigger=.8;Update();assert(Press(Keys.MouseLeft),'trigger rearm')
Devices[0].LeftTrigger=.7;Update();assert(Held(Keys.MouseRight) and Press(Keys.MouseRight),'aim/target trigger')
Devices[0].Type='PlayStation';Update()
assert(Hint('Space',Keys.Space)=='X' and Hint('E',Keys.E)=='O')
assert(Hint('Q',Keys.Q)=='네모' and Hint('T',Keys.T)=='세모')
assert(Hint('우',Keys.MouseRight)=='L2' and Hint('좌',Keys.MouseLeft)=='R2')
Down[0]={[Buttons.Touchpad]=true};assert(Held(Keys.Tab),'PS touchpad scoreboard')
Devices[0].RightX=0;Devices[0].RightY=1;Update();local Choice={X=0,Y=0};Menu(Choice)
assert(Choice.X==0 and Choice.Y==-150,'right stick wheel uses screen coordinates')
Devices[0].RightY=0;Update();Menu(Choice);assert(Choice.Y==-150,'neutral retains selected sector for release')
Devices[0]=nil;Update();assert(not Controls.Pad and Controls.PadChanged and Hint('Space',Keys.Space)=='Space','disconnect restores keyboard hints and cancels wheel')
Devices[2]=Pad(9,'Nintendo');Update();assert(Controls.Slot==2 and Hint('Space',Keys.Space)=='B')
Devices[0]=Pad(10,'Xbox');Update();assert(Controls.Slot==0 and Controls.PadChanged,'Lua and native controller choose same first slot')

-- 실제 HUD 생성 함수가 능력 배지와 하단 안내에 같은 매핑을 사용하는지 검사합니다.
local Abilities, Bottom = {}, nil
Env.State={mGunOut=false};Env.NetMode='Standalone';Env.Cream={}
Env.Slots={Top={0,0},Left={0,0},Right={0,0},Bottom={0,0}}
Env.Game={CooldownLeft=function() return 0 end}
Env.Ability=function(Id,P) Abilities[Id]=P.Key end
Env.Txt=function() end
Env.PillText=function(_,Text) Bottom=table.concat(Text,' ') end
Env.ControlHint=Hint
local AbSection=assert(Player:match('(local function DrawAbilities.-)\n%-%- 가까이'))
local BottomSection=assert(Player:match('(local function DrawBottom.-)\n%-%- 하이더가 시설'))
local Render=assert(loadstring(AbSection..'\n'..BottomSection..'\nreturn DrawAbilities,DrawBottom'));setfenv(Render,Env)
local DrawAbilities,DrawBottom=Render()
Devices[0].Type='PlayStation';Update()
DrawAbilities({Role='Hider'});DrawBottom({Role='Hider'})
assert(Abilities.AbTop=='세모' and Abilities.AbLeft=='L1' and Abilities.AbRight=='R2' and Abilities.AbTarget=='L2','PS ability badges')
assert(Bottom:find('L2 타깃설정',1,true) and Bottom:find('X 점프',1,true),'PS bottom hints')
Devices[0]=nil;Devices[2]=nil;Update();DrawAbilities({Role='Hider'});DrawBottom({Role='Hider'})
assert(Abilities.AbTop=='T' and Abilities.AbTarget=='우' and Bottom:find('Space 점프',1,true),'keyboard HUD returns')

-- 실제 네트워크 액션 함수도 같은 패드 액션을 서버 요청으로 변환해야 합니다.
Env.ControlDown,Env.ControlPressed,Env.PadMenuSelection=Held,Press,Menu
Env.Clamp=function(V,A,B)return math.max(A,math.min(B,V))end
Env.Cue=function()end
Env.Settings={EmoteMenuRadius=60}
Env.Config={Emotes={{},{},{},{},{},{}}}
Env.NetworkView={}
Env.Shared={Round={State='Playing'},NetworkActions={}}
Env.Game.IsDown=function()return false end
local EmoteCode=assert(Player:match('(local function EmoteIndex.-)\nlocal function UpdateEmoteMenu'))
local NetworkCode=assert(Player:match('(local function NetworkInput.-)\nfunction NetworkView.Tick'))
local NF=assert(loadstring(EmoteCode..'\n'..NetworkCode..'\nreturn NetworkInput'));setfenv(NF,Env)
local NetworkInput=NF()
Devices[0]=Pad(30,'Xbox');Update();Pressed={};Down={}
Devices[0].LeftTrigger=.8;Devices[0].RightTrigger=.8;Pressed[0]={[Buttons.North]=true};Update()
NetworkInput({Role='Hunter'})
assert(table.concat(Env.Shared.NetworkActions,',')=='AimOn,Shoot,Mark','network aim/shoot/mark requests')
Env.Shared.NetworkActions={};Pressed={};Update();NetworkInput({Role='Hunter'})
assert(#Env.Shared.NetworkActions==0,'held trigger does not duplicate network shooting')
Devices[0].LeftTrigger=0;Devices[0].RightTrigger=0;Update();NetworkInput({Role='Hider'})
Env.Shared.NetworkActions={};Devices[0].LeftTrigger=.8;Devices[0].RightTrigger=.8
Pressed[0]={[Buttons.West]=true,[Buttons.North]=true,[Buttons.East]=true};Update();NetworkInput({Role='Hider'})
assert(table.concat(Env.Shared.NetworkActions,',')=='Target,Slap,Disguise,Taunt,Facility','network hider action requests')
Env.Shared.NetworkActions={};Pressed[0]={[Buttons.LeftShoulder]=true};Down[0]={[Buttons.LeftShoulder]=true};Update();NetworkInput({Role='Hider'})
assert(Env.State.mEmoteMenu and #Env.Shared.NetworkActions==0,'emote wheel consumes other network actions')
Devices[0].RightY=1;Down={};Pressed={};Update();NetworkInput({Role='Hider'})
assert(Env.Shared.NetworkActions[1]=='Emote1' and not Env.State.mEmoteMenu,'stick selection released to network emote')

-- 로비 스크립트 전체를 실행하여 입력 소비·설정 조작·문구 전환을 검사합니다.
local Text, Images, Saved = {}, {}, {}
local V={};V.__index=V;function V:Length() return math.sqrt(self.x*self.x+self.y*self.y+self.z*self.z) end
local Vector={new=function(X,Y,Z)return setmetatable({x=X,y=Y,z=Z},V)end}
local User={GetActorLocation=function()return Vector.new(0,0,0)end}
local function Station(X)return {IsValid=function()return true end,GetActorLocation=function()return Vector.new(X,0,0)end}end
local LEnv=setmetatable({Input=Input,Key=Keys,GamepadButton=Buttons,Vector=Vector,Shared={Lobby={},Game={LocalPlayer=function()return {Actor=User}end}},
    World={GetSessionValue=function()end,SetSessionValue=function(K,V)Saved[K]=V end,FindActor=function(Name)return Station(Name=='Lobby_Settings' and .5 or 1.5)end},
    UI={GetScreenSize=function()return 1920,1080 end,SetText=function(Id,S)Text[Id]=S end,SetImage=function(Id)Images[Id]=true end,SetVisible=function()end}}, {__index=_G})
local LF=assert(loadstring(Lobby));setfenv(LF,LEnv);LF();LEnv.BeginPlay()
local function Tick(DT) Images={};LEnv.Tick(DT or .016)end
Devices={};Down={};Pressed={};Keyboard={};KeyboardPressed={};Tick()
assert(Text.LobbyHelp:find('WASD',1,true) and Text.LobbyPrompt:sub(1,1)=='E','keyboard lobby hints')
Devices[0]=Pad(20,'PlayStation');Tick()
assert(Text.LobbyHelp:find('L2 조준 + R2 사격',1,true) and Text.LobbyPrompt:sub(1,1)=='O','PS lobby hints')
Pressed[0]={[Buttons.East]=true};Tick();Pressed={}
assert(LEnv.Shared.Lobby.InputBlocked and Text.Help:find('X / O',1,true),'open settings consumes interaction')
Tick() -- 중립 프레임
Down[0]={[Buttons.DpadDown]=true};Tick();Down={}
assert(Images.RowSel2,'D-pad selects next setting')
Down={};MouseX=-250;MouseY=-585;Tick();MouseX,MouseY=0,0
assert(Images.RowSel1 and Images.Cursor,'mouse can still operate with a connected pad')
Down[0]={[Buttons.DpadDown]=true};Tick();Down={}
assert(Images.RowSel2 and not Images.Cursor,'pad navigation takes over stale mouse hover')
Tick();local Before=Text.Value2
Down[0]={[Buttons.DpadRight]=true};Tick()
assert(Text.Value2~=Before,'D-pad changes value')
local Once=Text.Value2;Tick(.1);assert(Text.Value2==Once,'navigation initial repeat delay')
Tick(.3);assert(Text.Value2~=Once,'held direction repeats')
Down={};Tick();Pressed[0]={[Buttons.South]=true};Tick();Pressed={}
assert(LEnv.Shared.Lobby.InputBlocked and Saved['CrowdGame.NpcCount'],'confirm saves and consumes closing frame')
Tick();assert(not LEnv.Shared.Lobby.InputBlocked,'game input returns next frame')
Devices={};Tick();assert(Text.LobbyHelp:find('WASD',1,true) and Text.LobbyPrompt:sub(1,1)=='E','lobby disconnect fallback')

local Client = setmetatable({Input = Input, Key = Keys, GamepadButton = Buttons, Vector = Vector, Shared = {NetworkActions = {}},
    World = {GetNetMode = function() return "Client" end, SetSessionValue = function() end, FindActor = LEnv.World.FindActor}, UI = LEnv.UI}, {__index = _G})
local ClientLobby = assert(loadstring(Lobby))
setfenv(ClientLobby, Client)
ClientLobby()
Client.BeginPlay()
local Info = {PlayerId = 2, RoleChoice = "Random", StartBlockReason = "모두 레디하면 시작할 수 있어요",
    Players = {{Name = "Host", PlayerId = 1, Ready = true}, {Name = "Guest", PlayerId = 2, Ready = false}}}
KeyboardPressed = {[Keys.Digit1] = true, [Keys.R] = true}
Client.Shared.LobbyClient.Tick(.016, Info)
assert(table.concat(Client.Shared.NetworkActions, ",") == "LobbyRoleHider,LobbyToggleReady")
assert(Text.LobbyPlayerReady1 == "레디" and Text.LobbyPlayerReady2 == "대기" and Text.LobbyReady == "[R] 레디")

KeyboardPressed = {}
Devices[0] = Pad(20, "PlayStation")
Pressed[0] = {[Buttons.DpadRight] = true, [Buttons.DpadUp] = true}
Client.Shared.NetworkActions = {}
Info.RoleChoice, Info.Players[2].Ready = "Hider", true
Client.Shared.LobbyClient.Tick(.016, Info)
assert(table.concat(Client.Shared.NetworkActions, ",") == "LobbyRoleHunter,LobbyToggleReady")
assert(Text.LobbyPlayerReady2 == "레디" and Text.LobbyReady == "[↑] 레디 취소")
print('PASS gamepad controls, analog movement, trigger edges, PS/Xbox/Nintendo hints, HUD badges, network actions, disconnect, lobby navigation/repeat/save/input consumption and mouse coexistence')
