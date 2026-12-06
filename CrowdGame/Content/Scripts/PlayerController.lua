-- 로컬 플레이어: 이동, 카메라, 역할별 입력, HUD.
-- 판정(탄약, 점수, 쿨다운, 역할 전환)은 하지 않고 Scripts/GameMode.lua의 Shared.Game에 요청만 보냅니다.
--
-- 공통   WASD 이동(카메라 기준) · Shift 달리기 · Space 점프 · Alt 누르는 동안 카메라만 회전 · Tab 점수판
-- 하이더 E 시설 이용/종료 · R 누른 채 마우스로 동작 선택 · 좌클릭 따귀 · Q 변장 · T 도발
-- 헌터   우클릭 누른 채 조준 · 좌클릭 발사 · T 거리 힌트
-- 테스트 P 역할 바꾸고 라운드 다시 시작 · Backspace 시작 위치로

local NetMode = World and World.GetNetMode and World.GetNetMode() or "Standalone"
local NetworkView = {Visuals = {}, NoticeId = 0, PendingShots = {}}

local Settings = {
    -- 걷기·달리기 속도는 Mixamo 애니메이션의 원래 이동 속도입니다. 바꾸면 Animation/BS_Locomotion.masset 샘플도 같이 맞추세요.
    WalkSpeed = 1.55,
    RunSpeed = 4.07,
    AimSpeed = 1.55,
    Acceleration = 12.0,
    JumpSpeed = 5.0,
    Gravity = 15.0,
    JumpAnticipation = 0.10, -- 짧게 무릎을 굽힌 뒤 실제 상승을 시작합니다.
    JumpRisePoseTime = 0.17,
    JumpLandingTime = 0.24,
    JumpMinLandingAirTime = 0.09,
    TurnSpeed = 10.0,
    StepHeight = 0.35,
    WalkableFloorZ = 0.7,
    CameraDistance = 4.0,
    CameraHeight = 0.5,
    AimDistance = 2.0,
    AimSide = 0.55,
    LookSensitivity = 0.003,
    FreeLookReturn = 12.0,
    EmoteMenuRadius = 60,     -- 마우스를 이만큼(px) 움직이면 동작이 골라집니다.
    StartModel = "Ch38_nonPBR",
    -- 헌터가 총을 꺼내면(우클릭) 오른손 본에 붙이는 총입니다. 위치·회전은 손 본 기준 보정값입니다.
    Gun = {
        Mesh = "Meshes/RayGun/Ray Gun/Ray Gun.masset",
        Bone = "RightHand",       -- Mixamo 본 이름의 콜론 뒤 부분(앞의 mixamorig, mixamorig5 등은 모델마다 다름)
        Offset = {0, 0, 0},       -- m, 손 본 위치에서 조준 방향 기준(앞, 오른쪽, 위)
        Rotation = {0, 0, math.pi / 2}, -- 라디안, 총 모델을 총구가 앞(+X)을 보도록 돌리는 X, Y, Z 축 회전
        Scale = 0.08,
    },
    -- 사격 판정은 GameMode의 레이캐스트이고, 보이는 것은 파티클 이펙트뿐입니다.
    Shot = {
        MaxDistance = 80,         -- m, 아무것도 안 맞았을 때 이펙트가 닿는 거리
    },
}

-- 숨긴 총과 이펙트는 땅 아래로 치웁니다. World.Raycast는 숨김과 상관없이 모든 메시를 검사해서, 근처에 두면 사격을 가로막습니다.
local Parked = Vector.new(0, 0, -1000)

local State = {}
local Config
local Game

-- BEGIN GAMEPAD CONTROLS
-- 패드 연결 여부를 안내 기준으로 사용합니다. 키보드·마우스 입력도 함께 사용할 수 있습니다.
local Controls = {Pad = nil, Slot = nil, Triggers = {}, TriggerPressed = {}}
local function UpdateControls()
    local PreviousId = Controls.Pad and Controls.Pad.DeviceId
    local Slot = Controls.Slot
    if not Input.GetGamepadState then Controls.Pad, Controls.Slot = nil, nil return end
    Slot = nil
    for I = 0, 3 do if Input.IsGamepadConnected(I) then Slot = I break end end
    Controls.Slot = Slot
    Controls.Pad = Slot ~= nil and Input.GetGamepadState(Slot) or nil
    Controls.PadChanged = PreviousId ~= nil and (Controls.Pad == nil or Controls.Pad.DeviceId ~= PreviousId)
    for _, Name in ipairs({"LeftTrigger", "RightTrigger"}) do
        local Down = Controls.Pad ~= nil and Controls.Pad[Name] >= 0.5
        Controls.TriggerPressed[Name] = Down and not Controls.Triggers[Name] and Controls.Pad.DeviceId == PreviousId
        Controls.Triggers[Name] = Down
    end
end
local function PadButton(KeyCode)
    if not GamepadButton then return nil end
    local Map = {[Key.Space] = GamepadButton.South, [Key.E] = GamepadButton.East,
        [Key.Q] = GamepadButton.West, [Key.T] = GamepadButton.North, [Key.R] = GamepadButton.LeftShoulder,
        [Key.Shift] = GamepadButton.RightShoulder, [Key.Tab] = GamepadButton.Back, [Key.Alt] = GamepadButton.RightStick}
    return Map[KeyCode]
end
local function ControlDown(KeyCode)
    if Input.IsDown(KeyCode) then return true end
    if not Controls.Pad then return false end
    if KeyCode == Key.MouseRight then return Controls.Triggers.LeftTrigger end
    if KeyCode == Key.MouseLeft then return Controls.Triggers.RightTrigger end
    if KeyCode == Key.Tab and Input.IsGamepadButtonDown(GamepadButton.Touchpad, Controls.Slot) then return true end
    local Button = PadButton(KeyCode)
    return Button ~= nil and Input.IsGamepadButtonDown(Button, Controls.Slot) or false
end
local function ControlPressed(KeyCode)
    if Input.WasPressed(KeyCode) then return true end
    if not Controls.Pad then return false end
    if KeyCode == Key.MouseRight then return Controls.TriggerPressed.LeftTrigger end
    if KeyCode == Key.MouseLeft then return Controls.TriggerPressed.RightTrigger end
    local Button = PadButton(KeyCode)
    return Button ~= nil and Input.WasGamepadButtonPressed(Button, Controls.Slot) or false
end
local function ControlAxis(Positive, Negative)
    local Value = (Input.IsDown(Positive) and 1 or 0) - (Input.IsDown(Negative) and 1 or 0)
    if Controls.Pad then
        Value = Value + (Positive == Key.W and Controls.Pad.LeftY or Positive == Key.D and Controls.Pad.LeftX or 0)
    end
    return math.max(-1, math.min(1, Value))
end
local function ControlHint(Keyboard, KeyCode)
    local Pad = Controls.Pad
    if not Pad then return Keyboard end
    local PS, Nintendo = Pad.Type == "PlayStation", Pad.Type == "Nintendo"
    local Labels = {[Key.Space] = PS and "X" or Nintendo and "B" or "A",
        [Key.E] = PS and "O" or Nintendo and "A" or "B",
        [Key.Q] = PS and "네모" or Nintendo and "Y" or "X", [Key.T] = PS and "세모" or Nintendo and "X" or "Y",
        [Key.R] = PS and "L1" or Nintendo and "L" or "LB", [Key.Shift] = PS and "R1" or Nintendo and "R" or "RB",
        [Key.MouseRight] = PS and "L2" or Nintendo and "ZL" or "LT",
        [Key.MouseLeft] = PS and "R2" or Nintendo and "ZR" or "RT",
        [Key.Alt] = PS and "R3" or "RS", [Key.Tab] = PS and "터치패드" or Nintendo and "-" or "VIEW"}
    return Labels[KeyCode] or Keyboard
end
local function PadMenuSelection(Menu)
    local Pad = Controls.Pad
    if Pad and Pad.RightX * Pad.RightX + Pad.RightY * Pad.RightY > 0.04 then
        Menu.X, Menu.Y = Pad.RightX * 150, -Pad.RightY * 150
    end
end
-- END GAMEPAD CONTROLS


local UnitX = Vector.new(1, 0, 0)
local UnitY = Vector.new(0, 1, 0)
local UnitZ = Vector.new(0, 0, 1)
local Back = Vector.new(-1, 0, 0)

local function Clamp(Value, Minimum, Maximum)
    return math.max(Minimum, math.min(Value, Maximum))
end

local function WrapAngle(Angle)
    return (Angle + math.pi) % (2 * math.pi) - math.pi
end

local function Axis(Positive, Negative)
    return ControlAxis(Positive, Negative)
end

local function Dot(A, B)
    return A.x * B.x + A.y * B.y + A.z * B.z
end

local function Cross(A, B)
    return Vector.new(A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x)
end

local function IsDownAny(...)
    for _, Value in ipairs({...}) do
        if Input.IsDown(Value) then
            return true
        end
    end
    return false
end

local function Seconds(Value)
    return string.format("%d초", math.ceil(Value))
end

------------------------------------------------------------------ HUD

-- 즉시 모드 HUD: 매 프레임 보일 것만 부르고, 그 프레임에 부르지 않은 위젯은 EndHUD가 숨깁니다.
-- 텍스처는 Content/UI/*.png(어두운 바탕 + 금색 테두리)입니다.
local Widgets = {}

local Gold = {0.86, 0.71, 0.40, 1}
local Cream = {0.97, 0.92, 0.82, 1}
local Dim = {0.72, 0.66, 0.56, 1}
local Red = {1.0, 0.42, 0.36, 1}

local function Mark(Id)
    local Widget = Widgets[Id]
    if Widget == nil then
        Widget = {}
        Widgets[Id] = Widget
    end
    Widget.Used = true
    Widget.Shown = true
end

local function EndHUD()
    for Id, Widget in pairs(Widgets) do
        if not Widget.Used and Widget.Shown then
            UI.SetVisible(Id, false)
            Widget.Shown = false
        end
        Widget.Used = false
    end
end

-- 배치 숫자는 화면 높이 1080 기준입니다. 실제 화면 높이에 맞춰 Img/Txt에서 한 번에 키웁니다.
local Scale = 1

local function ApplyScale(Options, Keys)
    for _, Key in ipairs(Keys) do
        if Options[Key] then
            Options[Key] = Options[Key] * Scale
        end
    end
end

-- Texture가 nil이면 단색 사각형(Color)입니다.
local function Img(Id, Texture, Options)
    Mark(Id)
    Options.Width = Options.Width or 64
    Options.Height = Options.Height or 64
    ApplyScale(Options, {"X", "Y", "Width", "Height"})
    UI.SetImage(Id, Texture and ("UI/" .. Texture .. ".png") or "", Options)
end

-- Options.Shadow면 아래에 검은 글자를 2px 어긋나게 깔아 배경 위에서도 읽히게 합니다.
local function Txt(Id, Value, Options)
    if Value == nil or Value == "" then
        return
    end
    Options.Size = Options.Size or 24
    Options.Width = Options.Width or 600
    Options.Height = Options.Height or Options.Size * 1.6
    ApplyScale(Options, {"X", "Y", "Width", "Height", "Size"})
    if Options.Shadow then
        local Back = {}
        for K, V in pairs(Options) do
            Back[K] = V
        end
        Back.X = (Options.X or 0) + 2 * Scale
        Back.Y = (Options.Y or 0) + 2 * Scale
        Back.Color = {0, 0, 0, 0.7}
        Back.Z = (Options.Z or 0) - 1
        Mark(Id .. "~")
        UI.SetText(Id .. "~", Value, Back)
    end
    Mark(Id)
    UI.SetText(Id, Value, Options)
end

-- 글자 폭 어림값(px). 한글은 거의 정사각형, 영문·숫자는 절반쯤입니다.
local function TextWidth(Value, Size)
    -- 이 Lua에는 utf8 라이브러리가 없어서 UTF-8 첫 바이트로 셉니다(한글은 3바이트).
    local Width = 0
    for Index = 1, #Value do
        local Byte = Value:byte(Index)
        if Byte >= 0xE0 then
            Width = Width + 0.98 * Size
        elseif Byte == 32 then
            Width = Width + 0.3 * Size
        elseif Byte < 0x80 or Byte >= 0xC0 then
            Width = Width + 0.56 * Size
        end
    end
    return Width
end

-- 9조각 패널(Panel.png, 모서리 24px). X, Y는 Align 기준점입니다.
local PanelUV = {0, 0.25, 0.75, 1}
local function Panel(Id, P)
    local C = P.Corner or 24
    local Left = P.X - (P.AlignX or 0.5) * P.W
    local Top = P.Y - (P.AlignY or 0.5) * P.H
    local Xs = {Left, Left + C, Left + P.W - C}
    local Ys = {Top, Top + C, Top + P.H - C}
    local Ws = {C, P.W - 2 * C, C}
    local Hs = {C, P.H - 2 * C, C}
    for Row = 1, 3 do
        for Col = 1, 3 do
            Img(Id .. Row .. Col, "Panel", {AnchorX = P.AnchorX, AnchorY = P.AnchorY, X = Xs[Col], Y = Ys[Row],
                Width = Ws[Col], Height = Hs[Row], AlignX = 0, AlignY = 0, Z = P.Z or 0, Color = P.Color,
                UV = {PanelUV[Col], PanelUV[Row], PanelUV[Col + 1], PanelUV[Row + 1]}})
        end
    end
end

-- 양 끝 마름모 알약(Pill.png, 160x52, 양 끝 30px). X, Y는 가운데입니다.
local function Pill(Id, P)
    local H = P.H or 52
    local Cap = 30 * H / 52
    local Left = P.X - P.W / 2
    local Pieces = {
        {Left, Cap, 0, 0.1875},
        {Left + Cap, P.W - 2 * Cap, 0.1875, 0.8125},
        {Left + P.W - Cap, Cap, 0.8125, 1},
    }
    for Index, Piece in ipairs(Pieces) do
        Img(Id .. Index, "Pill", {AnchorX = P.AnchorX or 0.5, AnchorY = P.AnchorY or 0, X = Piece[1], Y = P.Y,
            Width = Piece[2], Height = H, AlignX = 0, AlignY = 0.5, Z = P.Z or 0, Color = P.Color,
            UV = {Piece[3], 0, Piece[4], 1}})
    end
end

-- 글자에 맞춘 알약 안내문. Value가 표이면 항목 사이에 금색 마름모를 넣습니다(폰트에 ◆가 없어서).
local function PillText(Id, Value, P)
    local Size = P.Size or 22
    local Parts = type(Value) == "table" and Value or {Value}
    local Gap = 40
    local Widths, Total = {}, 0
    for Index, Part in ipairs(Parts) do
        Widths[Index] = TextWidth(Part, Size)
        Total = Total + Widths[Index] + (Index > 1 and Gap or 0)
    end
    Pill(Id .. "Bg", {AnchorX = P.AnchorX, AnchorY = P.AnchorY, X = P.X or 0, Y = P.Y, W = Total + 90, H = P.H, Z = P.Z, Color = P.Tint})
    local Cursor = (P.X or 0) - Total / 2
    for Index, Part in ipairs(Parts) do
        if Index > 1 then
            Img(Id .. "Sep" .. Index, "Diamond", {AnchorX = P.AnchorX or 0.5, AnchorY = P.AnchorY or 0, X = Cursor + Gap / 2, Y = P.Y,
                Width = 14, Height = 14, Z = (P.Z or 0) + 2})
            Cursor = Cursor + Gap
        end
        Txt(Id .. Index, Part, {AnchorX = P.AnchorX or 0.5, AnchorY = P.AnchorY or 0, X = Cursor + Widths[Index] / 2, Y = P.Y,
            Size = Size, Width = Widths[Index] + 40, Color = P.Color or Cream, Z = (P.Z or 0) + 2})
        Cursor = Cursor + Widths[Index]
    end
end

-- 소리는 GameMode.lua의 Shared.Sound가 냅니다. Location이 없으면 귀 앞(2D)에서 납니다.
local function Cue(Name, Location)
    if Shared.Sound then Shared.Sound.Play(Name, Location) end
end

-- 안내 문구마다 어울리는 UI 소리입니다. 로컬 판정과 서버 안내(NoticeId)가 모두 Flash를 거칩니다.
local FlashSounds = {
    {"탄약이 없어요", "SFX_Combat_Revolver_Hammer"},
    {"하이더를 잡았어요", "UI_Quest_Complete"},
    {"일반 시민이었어요", "UI_Action_Disabled"},
    {"거리 힌트 활성화", "UI_Quest_Update"},
    {"타깃설정 완료", "UI_Item_Pickup"},
    {"변장했어요", "UI_Item_Equip"},
    {"헌터가 되었어요", "UI_Quest_Accept"},
    {"하이더가 되었어요", "UI_Quest_Accept"},
    {"뒤에 쓸 수 있어요", "UI_Action_Disabled"},
    {"거리 힌트를 사용할 수 없어요", "UI_Action_Disabled"},
    {"등 뒤에서 타깃설정하세요", "UI_Action_Disabled"},
    {"따라 할 동작이 없어요", "UI_Action_Disabled"},
}

local function Flash(Message, Duration)
    State.mFlash = Message
    State.mFlashLeft = Duration or 1.5
    for _, Pair in ipairs(FlashSounds) do
        if Message and Message:find(Pair[1], 1, true) then
            Cue(Pair[2])
            break
        end
    end
end

------------------------------------------------------------------ 애니메이션

local function UseGraph()
    if State.mAnimMode ~= "Graph" then
        if State.mMesh.BeginAnimationBlend then State.mMesh:BeginAnimationBlend(0.2) end
        State.mMesh:UseAnimGraph()
        State.mAnimMode = "Graph"
    end
end

local function PlayAction(Path, Looping)
    if State.mMesh.BeginAnimationBlend then State.mMesh:BeginAnimationBlend(0.18) end
    State.mMesh:PlayAnimation(Path, Looping, 1)
    State.mAnimMode = Looping and "Loop" or "Once"
end

-- BEGIN JUMP MOTION
-- JumpPhase: 0 지상, 1 이륙, 2 공중/낙하, 3 착지. 이동 판정과 동일한 접지 결과를 사용합니다.
local function UpdateJumpIntent(Step, CanMove, Pressed)
    if CanMove and Pressed and State.mGrounded and State.mJumpPending == nil then
        State.mJumpPending = Settings.JumpAnticipation
        State.mLandLeft = 0
    end
    if State.mJumpPending ~= nil then
        if not CanMove or not State.mGrounded then
            State.mJumpPending = nil
        else
            State.mJumpPending = State.mJumpPending - Step
            if State.mJumpPending <= 0.000001 then
                State.mJumpPending = nil
                State.mGrounded = false
                State.mVerticalSpeed = Settings.JumpSpeed
                State.mJumpStarted = true
                State.mAirTime = 0
            end
        end
    end
end

local function UpdateJumpMotion(Step)
    State.mLandLeft = math.max(0, (State.mLandLeft or 0) - Step)
    if State.mGrounded then
        if State.mWasGrounded == false and (State.mAirTime or 0) >= Settings.JumpMinLandingAirTime then
            State.mLandLeft = Settings.JumpLandingTime
            Cue("SFX_Player_Land_Light_Dirt", Actor:GetActorLocation())
        end
        State.mAirTime = 0
        State.mJumpStarted = false
        -- 달리며 착지할 때는 이동을 멈추거나 긴 착지 자세에 묶이지 않습니다.
        if (State.mSpeed or 0) > 0.5 then State.mLandLeft = math.min(State.mLandLeft, 0.12) end
        State.mJumpPhase = State.mJumpPending ~= nil and 1 or (State.mLandLeft > 0 and 3 or 0)
    else
        State.mAirTime = (State.mAirTime or 0) + Step
        State.mLandLeft = 0
        State.mJumpPhase = State.mJumpStarted and State.mVerticalSpeed > 0
            and State.mAirTime < Settings.JumpRisePoseTime and 1 or 2
    end
    State.mWasGrounded = State.mGrounded
    local WantGun = State.mGunOut and 1 or 0
    State.mJumpGunBlend = WantGun + ((State.mJumpGunBlend or WantGun) - WantGun) * math.exp(-14 * Step)
end
-- END JUMP MOTION

local function UpdateAnimation()
    local Cargo = State.mEntry and State.mEntry.WesternCargo
    if Shared.Western and Cargo and not State.mAction and not Game.IsDown(State.mEntry) and not State.mGunOut then
        local Path = (State.mSpeed or 0) > 0.1 and "Animations/Farming/holding walk.masset"
            or "Animations/Farming/holding idle.masset"
        if State.mWesternCarryAnimation ~= Path then PlayAction(Path, true) end
        State.mWesternCarryAnimation = Path
        return
    elseif State.mWesternCarryAnimation then
        State.mWesternCarryAnimation = nil
        if not State.mAction and not Game.IsDown(State.mEntry) then UseGraph() end
    end
    if State.mAnimMode ~= "Graph" then
        return
    end
    State.mMesh:SetAnimGraphFloat("Speed", State.mSpeed)
    State.mMesh:SetAnimGraphBool("IsInAir", not State.mGrounded)
    State.mMesh:SetAnimGraphFloat("JumpPhase", State.mJumpPhase or 0)
    State.mMesh:SetAnimGraphFloat("VerticalSpeed", State.mVerticalSpeed or 0)
    State.mMesh:SetAnimGraphFloat("GunBlend", State.mJumpGunBlend or 0)
    -- HasGun이면 애님 그래프가 Pistol Locomotion 상태(총 든 자세)로 바뀝니다.
    State.mMesh:SetAnimGraphBool("HasGun", State.mGunOut)
end

-- 시설 이용과 동작을 끝내고 이동 애니메이션으로 돌아갑니다.
local function StopAction()
    if State.mEntry then
        if Shared.Western then Shared.Western.Release(State.mEntry) end
        Game.LeaveFacility(State.mEntry)
        Game.SetAction(State.mEntry, nil)
    end
    State.mAction = nil
    State.mWesternAnimation, State.mWesternJob, State.mWesternPhase = nil, nil, nil
    UseGraph()
end

------------------------------------------------------------------ 이동

-- 스폰 지점이 바위나 지형에 조금이라도 묻히면 스윕 이동이 첫 프레임부터 막힙니다.
-- 스폰 둘레(가까운 곳부터)에서 캡슐을 조금 위에 띄워 막히지 않는 자리를 찾고, 아래로 스윕해 땅에 내려놓습니다.
-- World.Raycast는 메시 데이터만 보므로 높이를 셰이더로 올리는 랜드스케이프는 높이 0 평판으로 맞습니다. 그래서 물리 스윕을 씁니다.
local SpawnLift = 1.5        -- 찾기 시작할 높이(스폰 지점 위)
local SpawnDrop = 6          -- 아래로 스윕할 최대 거리
local SpawnClearance = 0.03
local SpawnProbe = {Vector.new(0.05, 0, 0), Vector.new(-0.05, 0, 0), Vector.new(0, 0.05, 0), Vector.new(0, -0.05, 0)}

local function IsFree(Location)
    Actor:SetActorLocation(Location)
    for _, Delta in ipairs(SpawnProbe) do
        local _, Hit = Actor:AddActorWorldOffset(Delta, true)
        Actor:SetActorLocation(Location)
        if Hit.StartPenetrating then
            return false
        end
    end
    return true
end

local function PlaceOnGround(Transform)
    local Origin = Transform.Location
    local Original = Actor:GetActorLocation()
    for Ring = 0, 6 do
        local Count = Ring == 0 and 1 or 8
        for Index = 0, Count - 1 do
            local Angle = Index / Count * 2 * math.pi
            local X, Y = Origin.x + math.cos(Angle) * Ring * 0.75, Origin.y + math.sin(Angle) * Ring * 0.75
            if IsFree(Vector.new(X, Y, Origin.z + SpawnLift)) then
                local _, Hit = Actor:AddActorWorldOffset(Vector.new(0, 0, -SpawnDrop), true)
                local Landed = Actor:GetActorLocation()
                if Hit.BlockingHit then
                    Landed = Vector.new(Landed.x, Landed.y, Landed.z + SpawnClearance)
                end
                Transform.Location = Landed
                return Transform
            end
        end
    end
    Actor:SetActorLocation(Original)
    return Transform
end

local function ResetPlayer()
    Actor:SetActorTransform(State.mSpawn)
    State.mVelocity = Vector.new(0, 0, 0)
    State.mVerticalSpeed = 0
    -- 맵에 놓인 Player의 방향을 시작 방향으로 씁니다(몸·카메라·이동 모두 월드 기준 각도).
    local Forward = State.mSpawn.Rotation:RotateVector(Vector.new(1, 0, 0))
    local SpawnYaw = math.atan2(Forward.y, Forward.x)
    State.mFacing = SpawnYaw
    State.mYaw = SpawnYaw
    State.mMoveYaw = SpawnYaw
    State.mPitch = -0.22
    State.mCameraArm = 0
    State.mSpeed = 0
    State.mGrounded = true
    State.mWasGrounded = true
    State.mJumpPending, State.mJumpStarted = nil, false
    State.mAirTime, State.mLandLeft, State.mJumpPhase = 0, 0, 0
    State.mJumpGunBlend = State.mGunOut and 1 or 0
    StopAction()
    UpdateAnimation()
end

-- 막힌 면을 따라 남은 이동을 미끄러뜨립니다.
local function SlideMove(Delta, Hit)
    for _ = 1, 3 do
        if not Hit.BlockingHit then
            return
        end

        local Remaining = Delta * (1 - Hit.Time)
        local Normal = Hit.Normal

        if Normal.z < Settings.WalkableFloorZ then
            Normal = Vector.new(Normal.x, Normal.y, 0)
            if Normal:LengthSquared() < 0.000001 then
                return
            end
            Normal = Normal:Normalized()
        end

        Delta = Remaining - Normal * Dot(Remaining, Normal)
        if Delta:LengthSquared() < 0.00000001 then
            return
        end

        _, Hit = Actor:AddActorWorldOffset(Delta, true)
    end
end

-- 낮은 턱은 StepHeight만큼 올라섭니다.
local function TryStepUp(Delta)
    local Start = Actor:GetActorLocation()
    Actor:AddActorWorldOffset(UnitZ * Settings.StepHeight, true)
    local Raised = Actor:GetActorLocation().z - Start.z
    local _, Forward = Actor:AddActorWorldOffset(Delta, true)
    local _, Floor = Actor:AddActorWorldOffset(UnitZ * -(Raised + 0.05), true)

    local Advanced = Actor:GetActorLocation() - Start
    local Progress = Vector.new(Advanced.x, Advanced.y, 0):LengthSquared()
    if not Floor.BlockingHit or Floor.Normal.z < Settings.WalkableFloorZ or (Forward.BlockingHit and Progress < 0.000001) then
        Actor:SetActorLocation(Start)
        return false
    end

    return true
end

local function MoveHorizontal(Delta)
    if Delta:LengthSquared() < 0.0000000001 then
        return
    end

    local _, Hit = Actor:AddActorWorldOffset(Delta, true)
    if not Hit.BlockingHit then
        return
    end

    if State.mGrounded and Hit.Normal.z < Settings.WalkableFloorZ and TryStepUp(Delta * (1 - Hit.Time)) then
        return
    end

    SlideMove(Delta, Hit)
end

-- 캡슐 반 높이입니다. 캡슐이 없으면 기본 캐릭터 크기 0.9m를 씁니다.
local function CapsuleHalfHeight()
    if State.mCapsuleHalfHeight == nil then
        local Capsule = Actor:GetComponentByClass("UCapsuleComponent")
        State.mCapsuleHalfHeight = Capsule and Capsule:GetCapsuleHalfHeight() or 0.9
    end
    return State.mCapsuleHalfHeight
end

-- 캡슐 중심에서 아래로 쏴서 발밑 StepHeight 안에 바닥이 있는지 봅니다.
-- 언리얼 CharacterMovementComponent::ComputeFloorDist도 바닥 스윕이 걷기 불가 면에 맞으면 같은 라인 트레이스로 한 번 더 확인합니다.
local function HasFloorBelow()
    return World.Raycast(Actor:GetActorLocation(), UnitZ * -1, Actor, CapsuleHalfHeight() + Settings.StepHeight).IsHit
end

local function MoveVertical(VerticalDistance)
    if VerticalDistance > 0 then
        local _, Ceiling = Actor:AddActorWorldOffset(UnitZ * VerticalDistance, true)
        if Ceiling.BlockingHit then
            State.mVerticalSpeed = 0
        end
        State.mGrounded = false
        return
    end

    local Start = Actor:GetActorLocation()
    local Probe = State.mGrounded and math.min(VerticalDistance, -Settings.StepHeight) or VerticalDistance
    local _, Floor = Actor:AddActorWorldOffset(UnitZ * Probe, true)

    if Floor.BlockingHit and Floor.Normal.z >= Settings.WalkableFloorZ then
        State.mGrounded = true
        State.mVerticalSpeed = 0
        return
    end

    -- 걷던 중 바닥 스윕이 턱 옆면·모서리처럼 가파른 면에 먼저 닿으면, 발밑에 바닥이 있는 한 계속 걷는 것으로 봅니다.
    -- 그러지 않으면 평지를 걷다가 턱을 스칠 때마다 높이 변화 없이 공중 판정이 되어 점프 애니메이션이 켜집니다.
    if State.mGrounded and Floor.BlockingHit and HasFloorBelow() then
        State.mVerticalSpeed = 0
        return
    end

    if State.mGrounded and not Floor.BlockingHit then
        Actor:SetActorLocation(Start + UnitZ * VerticalDistance)
    end
    State.mGrounded = false
end

local function ApplyFacing()
    local Facing = State.mFacing
    -- 오래 가만히 있어 노출된 동안 몸을 떱니다.
    if State.mShakeLeft > 0 then
        Facing = Facing + math.sin(State.mClock * 55) * 0.07
    end
    local Player = Actor:GetActorTransform()
    Player.Rotation = Quat.new(UnitZ, Facing)
    Actor:SetActorTransform(Player)
end

local function MovePlayer(Step, CanMove)
    if State.mAction == "Facility" then
        -- 상호작용 중에는 관성·중력·이전 이동 방향이 지정 자세를 덮어쓰지 않습니다.
        local Forward = Actor:GetActorTransform().Rotation:RotateVector(Vector.new(1, 0, 0))
        State.mFacing = math.atan2(Forward.y, Forward.x)
        State.mVelocity = Vector.new(0, 0, 0)
        State.mVerticalSpeed, State.mSpeed = 0, 0
        return
    end
    -- 이동 방향은 카메라 기준입니다. Alt 자유 시점 중에는 누르기 직전 방향을 유지합니다.
    local Forward = Vector.new(math.cos(State.mMoveYaw), math.sin(State.mMoveYaw), 0)
    local Right = Vector.new(-Forward.y, Forward.x, 0)
    local Direction = Vector.new(0, 0, 0)
    if CanMove then
        Direction = Forward * Axis(Key.W, Key.S) + Right * Axis(Key.D, Key.A)
        if Direction:LengthSquared() > 1 then
            Direction = Direction:Normalized()
        end
    end

    local Running = not State.mGunOut and (ControlDown(Key.Shift) or IsDownAny(Key.LeftShift, Key.RightShift))
    local Speed = State.mGunOut and Settings.AimSpeed or (Running and Settings.RunSpeed or Settings.WalkSpeed)
    local Desired = Direction * Speed

    local Difference = Desired - State.mVelocity
    local Change = Settings.Acceleration * (State.mGrounded and 1 or 0.35) * Step
    State.mVelocity = State.mVelocity + (Difference:LengthSquared() > Change * Change and Difference:Normalized() * Change or Difference)

    -- 조준 중에는 시선 방향을 바라봅니다.
    local Want = nil
    if State.mGunOut then
        Want = State.mYaw
    elseif Direction:LengthSquared() > 0.0001 then
        Want = math.atan2(Direction.y, Direction.x)
    end
    if Want then
        local Turn = WrapAngle(Want - State.mFacing)
        local MaxTurn = Settings.TurnSpeed * Step
        State.mFacing = WrapAngle(State.mFacing + Clamp(Turn, -MaxTurn, MaxTurn))
    end

    local Previous = Actor:GetActorLocation()
    MoveHorizontal(Vector.new(State.mVelocity.x, State.mVelocity.y, 0) * Step)

    State.mVerticalSpeed = State.mVerticalSpeed - Settings.Gravity * Step
    MoveVertical(State.mVerticalSpeed * Step)

    local Position = Actor:GetActorLocation()
    local Horizontal = Vector.new(Position.x - Previous.x, Position.y - Previous.y, 0)
    State.mSpeed = Step > 0 and Horizontal:Length() / Step or 0

    if Position.z < -10 then
        ResetPlayer()
        return
    end

    ApplyFacing()
end

------------------------------------------------------------------ 카메라

local function CameraRotation()
    return (Quat.new(UnitZ, State.mYaw) * Quat.new(UnitY, -State.mPitch)):Normalized()
end

local function UpdateCamera(Step)
    local Rotation = CameraRotation()
    local Aiming = State.mGunOut
    local Side = Aiming and Settings.AimSide or 0
    local Distance = Aiming and Settings.AimDistance or Settings.CameraDistance
    local Right = Vector.new(-math.sin(State.mYaw), math.cos(State.mYaw), 0)
    local Target = Actor:GetActorLocation() + UnitZ * Settings.CameraHeight + Right * Side
    local Direction = Rotation:RotateVector(Back)

    -- 따귀를 맞은 헌터는 쓰러져 있는 동안 발밑만 봅니다.
    if State.mBlind then
        Rotation = (Quat.new(UnitZ, State.mYaw) * Quat.new(UnitY, 1.45)):Normalized()
        Direction = Rotation:RotateVector(Back)
        Distance = 1.2
    end

    local Clearance = 0.20
    local Obstacle = World.Raycast(Target, Direction, Actor, Distance + Clearance)
    local Limit = Obstacle.IsHit and Clamp(Obstacle.Distance - Clearance, Clearance, Distance) or Distance
    State.mCameraArm = State.mCameraArm <= 0 and Limit or math.min(Limit, State.mCameraArm + Step * 8)

    local Camera = State.mCamera:GetActorTransform()
    Camera.Location = Target + Direction * State.mCameraArm
    Camera.Rotation = Rotation
    State.mCamera:SetActorTransform(Camera)
end

-- 엔진에 소켓이 없어서 매 프레임 손 본의 월드 변환을 읽어 총 액터를 옮깁니다.
local function GunActor()
    if State.mGun == nil or not State.mGun:IsValid() then
        State.mGun = World.FindActor("Player Gun") or World.SpawnStaticMesh("Player Gun", Settings.Gun.Mesh, Actor:GetActorTransform(), false)
        State.mGunMesh = State.mGun and State.mGun:GetComponentByClass("UStaticMeshComponent")
    end
    return State.mGun
end

local function FindGunHand(Mesh, Bone)
    if Bone then return Mesh:GetBoneWorldTransform(Bone), Bone end
    for Index = -1, 9 do
        local Name = (Index < 0 and "" or ("mixamorig" .. (Index == 0 and "" or Index) .. ":")) .. Settings.Gun.Bone
        local Hand = Mesh:GetBoneWorldTransform(Name)
        if Hand then return Hand, Name end
    end
end

local function GunTransform(Hand, AimRotation)
    local O, R = Settings.Gun.Offset, Settings.Gun.Rotation
    local Model = Quat.new(UnitX, R[1]) * Quat.new(UnitY, R[2]) * Quat.new(UnitZ, R[3])
    local Placed = Transform.new()
    Placed.Location = Hand.Location + AimRotation:RotateVector(Vector.new(O[1], O[2], O[3]))
    Placed.Rotation = (AimRotation * Model):Normalized()
    Placed.Scale = Vector.new(Settings.Gun.Scale, Settings.Gun.Scale, Settings.Gun.Scale)
    return Placed
end

local function UpdateGun()
    local Gun = GunActor()
    if Gun == nil or State.mGunMesh == nil then
        return
    end
    State.mGunMesh:SetHiddenInGame(not State.mGunOut)
    if not State.mGunOut then
        if not State.mGunParked then
            Gun:SetActorLocation(Parked)
            State.mGunParked = true
        end
        return
    end
    State.mGunParked = false
    -- 모델마다 본 이름 앞부분이 달라서(mixamorig:, mixamorig5: 등) 처음 한 번 찾아 기억합니다.
    local Hand, Bone = FindGunHand(State.mMesh, State.mHandBone)
    State.mHandBone = Bone
    -- 위치는 손을 따라가고, 방향은 조준 방향(카메라)을 봅니다. 총은 조준할 때만 보이기 때문입니다.
    if Hand then Gun:SetActorTransform(GunTransform(Hand, CameraRotation())) end
end

------------------------------------------------------------------ 발사 파티클 이펙트
-- 엔진 파티클 시스템으로 그립니다.
--   GunBeam   : 총구→명중 지점 빔(백열 광선 + 휘감는 전기 줄기) + 총구 불꽃. 끝점은 SetBeamTarget으로 정합니다.
--   GunTrail  : 리본 꼬리. 액터를 총구에서 명중 지점까지 나선으로 움직이면 지나간 자리에 띠가 남습니다.
--   GunImpact : 맞은 곳 번쩍임과 불티.

local ShotFx = {
    Beam = "Particles/GunBeam.masset",
    Trail = "Particles/GunTrail.masset",
    Impact = "Particles/GunImpact.masset",
    TrailSpeed = 45,          -- m/s, 리본 머리가 날아가는 속도
    TrailRadius = 0.3,        -- m, 나선 반지름
    TrailTurns = 0.35,        -- 1m마다 도는 바퀴 수
    Life = 1.0,               -- 초, 이 시간이 지나면 다음 발사에 다시 씁니다
}
local Shots = {}              -- {Beam, Impact, Trails, From, To, Direction, Length, Age}

local function SpawnFx(Name, Path)
    local Actor = World.FindActor(Name) or World.SpawnParticleSystem(Name, Path, Transform.new(), false)
    if Actor == nil then
        return nil
    end
    Actor:SetActorLocation(Parked)
    return {Actor = Actor, Particles = Actor:GetComponentByClass("UParticleSystemComponent")}
end

local function TakeShot()
    for _, Shot in ipairs(Shots) do
        if Shot.Age == nil then
            return Shot
        end
    end
    local Prefix = "Player Shot " .. (#Shots + 1) .. " "
    local Shot = {
        Beam = SpawnFx(Prefix .. "Beam", ShotFx.Beam),
        Impact = SpawnFx(Prefix .. "Impact", ShotFx.Impact),
        Trails = {SpawnFx(Prefix .. "TrailA", ShotFx.Trail), SpawnFx(Prefix .. "TrailB", ShotFx.Trail)},
    }
    if Shot.Beam == nil or Shot.Beam.Particles == nil then
        return nil
    end
    table.insert(Shots, Shot)
    return Shot
end

-- 빔 축에 수직인 두 방향을 구합니다(나선 오프셋용).
local function Perpendiculars(Direction)
    local Up = math.abs(Direction.z) < 0.95 and UnitZ or UnitX
    local Right = Cross(Direction, Up):Normalized()
    return Right, Cross(Right, Direction):Normalized()
end

local function TrailPoint(Shot, Index, Distance)
    local Angle = Distance * ShotFx.TrailTurns * 2 * math.pi + (Index - 1) * math.pi
    -- 총구에서는 좁게 시작해 0.6m 안에 다 벌어집니다.
    local Radius = ShotFx.TrailRadius * math.min(1, 0.25 + Distance / 0.6)
    return Shot.From + Shot.Direction * Distance + Shot.Right * (math.cos(Angle) * Radius) + Shot.Up * (math.sin(Angle) * Radius)
end

local function FireShotFx(From, Target, Hit)
    local Shot = TakeShot()
    if Shot == nil then
        return
    end
    local Path = Target - From
    local Length = math.sqrt(Dot(Path, Path))
    if Length < 0.05 then
        return
    end
    Shot.From, Shot.To, Shot.Length, Shot.Age = From, Target, Length, 0
    Shot.Direction = Path * (1 / Length)
    Shot.Right, Shot.Up = Perpendiculars(Shot.Direction)

    Shot.Beam.Actor:SetActorLocation(From)
    Shot.Beam.Particles:SetBeamTarget(Target)
    Shot.Beam.Particles:ActivateSystem(true)

    if Hit and Shot.Impact and Shot.Impact.Particles then
        Shot.Impact.Actor:SetActorLocation(Target)
        Shot.Impact.Particles:ActivateSystem(true)
    end

    -- 리본은 먼저 총구로 옮긴 뒤 켜야 이전 자리에서 끌려오는 띠가 생기지 않습니다.
    for Index, Trail in ipairs(Shot.Trails) do
        if Trail and Trail.Particles then
            Trail.Actor:SetActorLocation(TrailPoint(Shot, Index, 0))
            Trail.Particles:ActivateSystem(true)
        end
    end
end

local function UpdateShotFx(Step)
    for _, Shot in ipairs(Shots) do
        if Shot.Age then
            Shot.Age = Shot.Age + Step
            local Distance = math.min(Shot.Length, Shot.Age * ShotFx.TrailSpeed)
            for Index, Trail in ipairs(Shot.Trails) do
                if Trail and Trail.Particles then
                    if Distance < Shot.Length then
                        Trail.Actor:SetActorLocation(TrailPoint(Shot, Index, Distance))
                    elseif not Trail.Stopped then
                        Trail.Actor:SetActorLocation(Shot.To)
                        Trail.Particles:DeactivateSystem()
                        Trail.Stopped = true
                    end
                end
            end
            -- 꼬리가 다 닿고 남은 띠가 사라질 시간이 지나면 치웁니다.
            if Shot.Age >= math.max(ShotFx.Life, Shot.Length / ShotFx.TrailSpeed + 0.5) then
                Shot.Age = nil
                for _, Fx in ipairs({Shot.Beam, Shot.Impact, Shot.Trails[1], Shot.Trails[2]}) do
                    if Fx and Fx.Particles then
                        Fx.Particles:DeactivateSystem()
                        Fx.Particles:ResetParticles()
                        Fx.Actor:SetActorLocation(Parked)
                        Fx.Stopped = nil
                    end
                end
            end
        end
    end
end

-- 총구에서 조준선이 닿는 곳까지 날립니다. 맞은 곳은 발사 전에 따로 재서, 날아가는 총알이 판정을 가리지 않게 합니다.
local function FireShot(Origin, Direction, HitDistance)
    local From = State.mGun and State.mGun:GetActorLocation() or Origin
    FireShotFx(From + Direction * 0.2, Origin + Direction * (HitDistance or Settings.Shot.MaxDistance), HitDistance ~= nil)
end

local function Aim()
    local Camera = State.mCamera:GetActorTransform()
    return Camera.Location, Camera.Rotation:RotateVector(UnitX)
end

------------------------------------------------------------------ 역할 콜백(GameMode가 부름)

local function OnRoleChanged(_, Role)
    State.mJumpPending, State.mJumpStarted = nil, false
    State.mLandLeft = 0
    State.mGunOut = false
    State.mEmoteMenu = nil
    State.mShakeLeft = 0
    StopAction()
    Flash(Role == "Hunter" and "헌터가 되었어요. 하이더를 찾아 잡으세요" or Role == "Hider" and "하이더가 되었어요. 군중 속에 섞이세요" or "", 3)
end

local function OnDown(Entry, Duration, Reason)
    State.mJumpPending, State.mJumpStarted = nil, false
    State.mAirTime, State.mLandLeft, State.mJumpPhase = 0, 0, 0
    State.mGunOut = false
    State.mEmoteMenu = nil
    State.mAction = nil
    State.mBlind = false
    State.mVelocity = Vector.new(0, 0, 0)
    State.mVerticalSpeed = 0
    if not Entry.Ragdoll then PlayAction(Config.Anim.Down, false) end
    State.mAnimMode = "Down"
    Flash(Reason == "Caught" and "잡혔어요! 점수 초기화 / 5초 뒤 헌터 전환" or Reason == "NpcAttack" and "NPC에게 공격당했어요! 5초 뒤 일어나요"
        or Reason == "Slapped" and "공격당했어요! 5초 뒤 일어나요" or Reason == "Shot" and "총에 맞았어요! 5초 뒤 일어나요" or "쓰러졌어요", Duration)
end

local function OnGetUp()
    State.mBlind = false
    State.mVerticalSpeed = 0
    State.mVelocity = Vector.new(0, 0, 0)
    UseGraph()
end

local function OnShaking(_, Duration)
    State.mShakeLeft = Duration
end

------------------------------------------------------------------ 하이더 입력

local function FacilityToggle()
    if State.mAction == "Facility" then
        StopAction()
        return
    end

    -- 빈자리의 위치·방향으로 정렬한 뒤 같은 시설 동작을 합니다.
    local Found = Game.CopyFacilityAction(State.mEntry)
    if Found == nil then
        Flash("가까이에 따라 할 동작이 없어요")
        return
    end

    State.mFacing = Found.Yaw
    State.mVelocity = Vector.new(0, 0, 0)
    State.mVerticalSpeed = 0
    State.mAction = "Facility"
    PlayAction(Found.Animation, true)
end

local function EmoteIndex(X, Y)
    if X * X + Y * Y < Settings.EmoteMenuRadius * Settings.EmoteMenuRadius then
        return nil
    end
    -- 화면 위(마우스 위로 = -Y)가 첫 번째, 시계 방향으로 이어집니다.
    local Angle = math.atan2(X, -Y) % (2 * math.pi)
    local Count = #Config.Emotes
    return math.floor(Angle / (2 * math.pi) * Count + 0.5) % Count + 1
end

local function UpdateEmoteMenu(MouseX, MouseY)
    if ControlPressed(Key.R) and State.mAnimMode ~= "Once" then
        State.mEmoteMenu = {X = 0, Y = 0}
        Cue("UI_Inventory_Open")
    end
    local Menu = State.mEmoteMenu
    if Menu == nil then
        return false
    end

    Menu.X = Clamp(Menu.X + MouseX, -150, 150)
    Menu.Y = Clamp(Menu.Y + MouseY, -150, 150)

    if not ControlDown(Key.R) then
        PadMenuSelection(Menu)
        local Index = EmoteIndex(Menu.X, Menu.Y)
        State.mEmoteMenu = nil
        Cue(Index and "UI_Select_Confirm" or "UI_Back_Cancel")
        if Index then
            StopAction()
            State.mAction = "Emote"
            Game.SetAction(State.mEntry, Config.Emotes[Index].Name)
            PlayAction(Config.Emotes[Index].Animation, true)
        end
    end
    return true
end

local function HiderInput()
    if ControlPressed(Key.MouseRight) and State.mAnimMode ~= "Once" then
        local Target = Game.RequestTarget(State.mEntry)
        Flash(Target and "타깃설정 완료! 10초 뒤 근처 NPC가 공격해요" or "가까운 상대의 등 뒤에서 타깃설정하세요")
    end
    if not Shared.Western and ControlPressed(Key.E) then
        FacilityToggle()
    end

    if ControlPressed(Key.MouseLeft) and State.mAnimMode ~= "Once" then
        StopAction()
        Game.RequestSlap(State.mEntry)
        PlayAction(Config.Anim.Slap, false)
    end

    if ControlPressed(Key.Q) then
        local Model = Game.RequestDisguise(State.mEntry)
        if Model then
            State.mMesh:SetSkeletalMesh("Characters/" .. Model .. "/" .. Model .. ".masset",
                                        "Characters/" .. Model .. "/" .. Model .. "_Skeleton.masset")
            Flash("변장했어요")
        else
            Flash("변장은 " .. Seconds(Game.CooldownLeft(State.mEntry, "Disguise")) .. " 뒤에 쓸 수 있어요")
        end
    end

    if ControlPressed(Key.T) and State.mAnimMode ~= "Once" then
        local Points = Game.RequestTaunt(State.mEntry)
        if Points then
            StopAction()
            PlayAction(Config.Anim.Taunt, false)
            Flash("도발 성공 +" .. Points .. "점")
        else
            Flash("도발은 " .. Seconds(Game.CooldownLeft(State.mEntry, "Taunt")) .. " 뒤에 쓸 수 있어요")
        end
    end
end

------------------------------------------------------------------ 헌터 입력

local function HunterInput()
    State.mGunOut = ControlDown(Key.MouseRight)

    -- 로비: 조준하지 않고 좌클릭하면 발차기 연습을 합니다.
    if Config.IsLobby and not State.mGunOut and ControlPressed(Key.MouseLeft) and State.mAnimMode ~= "Once" then
        StopAction()
        Game.RequestSlap(State.mEntry)
        PlayAction(Config.Anim.Slap, false)
    end

    if State.mGunOut and ControlPressed(Key.MouseLeft) then
        if State.mEntry.Ammo <= 0 then
            Flash("탄약이 없어요")
        else
            local Origin, Direction = Aim()
            local Hit = Game.TraceShot(State.mEntry, Origin, Direction)
            local Target = Game.RequestShoot(State.mEntry, Origin, Direction)
            FireShot(Origin, Direction, Hit.IsHit and Hit.Distance or nil)
            if Target and Target.Role == "Hider" then
                Flash("하이더를 잡았어요! +" .. Config.CatchScore .. "점")
            elseif Target then
                Flash("일반 시민이었어요")
            end
        end
    end

    if not Config.IsLobby and ControlPressed(Key.T) then
        local Origin, Direction = Aim()
        if Game.CooldownLeft(State.mEntry, "Mark") > 0 then
            Flash("거리 힌트는 " .. Seconds(Game.CooldownLeft(State.mEntry, "Mark")) .. " 뒤에 쓸 수 있어요")
        elseif Game.RequestDistanceHint(State.mEntry) then
            Flash("거리 힌트 활성화 (10초)")
        else
            Flash("거리 힌트를 사용할 수 없어요")
        end
    end
end

------------------------------------------------------------------ HUD 갱신

local EmoteLabels = {Dance = "춤추기", Talk = "대화하기", React = "반응하기", Eat = "먹기", Drink = "마시기", ["Warm Up"] = "불 쬐기"}
local RoleLabels = {Hider = "하이더", Hunter = "헌터", None = "시민"}
local HintLabels = {Warm = {"따뜻함", {1.0, 0.55, 0.3, 1}}, Normal = {"보통", {0.95, 0.95, 0.95, 1}}, Cold = {"차가움", {0.45, 0.75, 1.0, 1}}}

-- 왼쪽 아래 능력 원. P = {X, Y(화면 왼쪽 아래 기준 중심), Icon, Key, Left(남은 쿨다운), Badge(열쇠 자리 숫자), Active}
local function Ability(Id, P)
    local Options = function(Size, Dx, Dy, Z, Color)
        return {AnchorX = 0, AnchorY = 1, X = P.X + (Dx or 0), Y = P.Y + (Dy or 0), Width = Size, Height = Size, Z = Z, Color = Color}
    end
    local Waiting = (P.Left or 0) > 0
    Img(Id .. "Ring", "Ring", Options(108, 0, 0, 10, P.Active and {1.25, 1.15, 0.9, 1} or {1, 1, 1, 1}))
    Img(Id .. "Icon", P.Icon, Options(62, 0, 0, 11, Waiting and {0.45, 0.42, 0.38, 1} or {1, 1, 1, 1}))
    if Waiting then
        Img(Id .. "Shade", "Circle", Options(88, 0, 0, 12, {0, 0, 0, 0.45}))
        Txt(Id .. "Left", tostring(math.ceil(P.Left)), {AnchorX = 0, AnchorY = 1, X = P.X, Y = P.Y, Width = 100, Size = 36,
            Color = Cream, Z = 14, Shadow = true})
    end
    Img(Id .. "Key", "KeyBadge", Options(36, 34, 34, 15))
    Txt(Id .. "KeyText", P.Badge or P.Key, {AnchorX = 0, AnchorY = 1, X = P.X + 34, Y = P.Y + 34, Width = 36,
        Size = (P.Badge or #P.Key == 1) and 17 or 13, Color = Gold, Z = 16})
end

local function CountRoles()
    if NetMode == "Client" then return NetworkView.Hiders, NetworkView.Hunters end
    local Hiders, Hunters = 0, 0
    for Entry in Game.Each() do
        local Role = Entry.PendingRole or Entry.Role
        if Role == "Hider" then
            Hiders = Hiders + 1
        elseif Role == "Hunter" then
            Hunters = Hunters + 1
        end
    end
    return Hiders, Hunters
end

local function DrawTop(Entry, Round)
    local TimeLeft = math.max(0, Round.TimeLeft)
    Txt("Timer", string.format("%d:%02d", math.floor(TimeLeft / 60), math.floor(TimeLeft % 60)),
        {AnchorY = 0, Y = 50, Width = 200, Size = 54, Color = TimeLeft <= 30 and Red or Cream, Shadow = true, Z = 2})
    if Config.Rounds then
        Txt("RoundNumber", string.format("%d / %d 라운드", math.max(1, Round.Number), Config.Rounds),
            {AnchorY = 0, Y = 86, Width = 200, Size = 16, Color = Dim, Shadow = true, Z = 2})
    end

    local Hiders, Hunters = CountRoles()
    for Side, Info in pairs({[-1] = {Hiders, "IconDisguise", {1.0, 0.45, 0.4, 1}}, [1] = {Hunters, "IconMark", {1, 1, 1, 1}}}) do
        local X = Side * 128
        Panel("Team" .. Side, {AnchorX = 0.5, AnchorY = 0, X = X, Y = 20, W = 92, H = 60, AlignY = 0, Corner = 20})
        Txt("TeamCount" .. Side, tostring(Info[1]), {AnchorY = 0, X = X + Side * 18, Y = 50, Width = 40, Size = 30, Color = Cream, Z = 2})
        Img("TeamIcon" .. Side, Info[2], {AnchorY = 0, X = X - Side * 18, Y = 50, Width = 38, Height = 38, Z = 2, Color = Info[3]})
    end

    -- 헌터의 거리 감지
    local Hint = Entry.Role == "Hunter" and Entry.Hint and HintLabels[Entry.Hint.Text]
    if Hint then
        Pill("HintBg", {X = 0, Y = 112, W = 170, H = 46})
        Img("HintDot", "Circle", {AnchorY = 0, X = -38, Y = 112, Width = 16, Height = 16, Color = Hint[2], Z = 2})
        Txt("Hint", Hint[1], {AnchorY = 0, X = 14, Y = 112, Width = 100, Size = 24, Color = Hint[2], Z = 2})
    end
end

-- 왼쪽 위: 역할과 목표, 점수
local function DrawStatus(Entry)
    Panel("Status", {AnchorX = 0, AnchorY = 0, X = 24, Y = 24, W = 280, H = 104, AlignX = 0, AlignY = 0})
    local Role = Entry.PendingRole or Entry.Role
    local Goal, Detail
    if Role == "Hunter" then
        Goal = "하이더를 찾아 잡으세요"
        Detail = Entry.Ammo > 0 and string.format("탄약 %d발", Entry.Ammo)
            or "탄약 없음 / 팀원의 포획을 기다리세요"
    elseif Role == "Hider" then
        Goal = "군중 속에 섞이세요"
        local Still = Entry.Action and 0 or Entry.IdleTime
        Detail = Still > 3 and string.format("가만히 %d / %d초", math.floor(Still), Config.IdleLimit) or "움직이거나 동작을 하세요"
    else
        Goal = "관전 중"
    end
    local Left = {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left", Width = 250, Z = 2}
    local function At(T, Y, Size, Color)
        local O = {}
        for K, V in pairs(Left) do
            O[K] = V
        end
        O.X, O.Y, O.Size, O.Color = 44, Y, Size, Color
        for K, V in pairs(T or {}) do
            O[K] = V
        end
        return O
    end
    Txt("StatusRole", RoleLabels[Role] or Role, At(nil, 36, 17, Dim))
    Txt("StatusScore", "+" .. Entry.Score, At({X = 34, Align = "Right", Width = 250}, 36, 20, Gold))
    Txt("StatusGoal", Goal, At(nil, 62, 22, Cream))
    Txt("StatusDetail", Detail, At(nil, 94, 16, Dim))
end

-- 왼쪽 아래 능력 원 네 개(마름모 배치)
local Slots = {Top = {150, -250}, Left = {72, -172}, Right = {228, -172}, Bottom = {150, -94}}

local function DrawAbilities(Entry)
    local function Slot(Name, P)
        P.X, P.Y = Slots[Name][1], Slots[Name][2]
        Ability("Ab" .. Name, P)
    end
    if Entry.Role == "Hider" then
        Slot("Top", {Icon = "IconTaunt", Key = ControlHint("T", Key.T), Left = Game.CooldownLeft(Entry, "Taunt")})
        Slot("Left", {Icon = "IconEmote", Key = ControlHint("R", Key.R), Active = State.mEmoteMenu ~= nil})
        Slot("Right", {Icon = "IconSlap", Key = ControlHint("좌", Key.MouseLeft), Left = Game.CooldownLeft(Entry, "Slap")})
        Slot("Bottom", {Icon = "IconDisguise", Key = ControlHint("Q", Key.Q), Left = Game.CooldownLeft(Entry, "Disguise")})
        Ability("AbTarget", {X = 330, Y = -172, Icon = "TargetTaunt", Key = ControlHint("우", Key.MouseRight)})
        Txt("TargetLabel", "타깃설정", {AnchorX = 0, AnchorY = 1, X = 330, Y = -110, Size = 16, Width = 150, Color = Cream, Z = 4})
    elseif Entry.Role == "Hunter" then
        Slot("Top", {Icon = "IconMark", Key = ControlHint("T", Key.T), Left = Game.CooldownLeft(Entry, "Mark")})
        Txt("HintAbilityLabel", "거리 힌트", {AnchorX=0, AnchorY=1, X=150, Y=-302, Width=180, Size=16, Color=Cream, Z=4})
        Slot("Right", {Icon = "IconAmmo", Badge = tostring(Entry.Ammo),
                       Left = 0})
        Slot("Bottom", {Icon = "IconLook", Key = ControlHint("우", Key.MouseRight), Active = State.mGunOut})
    end
end

-- 가까이(이용 거리 안)에 있는 시설 동작의 이름입니다. E를 눌렀을 때와 같은 Game.NearbyFacility로 찾습니다. 없으면 nil.
local function NearbyFacilityLabel()
    if NetMode == "Client" then return NetworkView.Facility end
    local Found = Game.NearbyFacility(State.mEntry)
    return Found and (Found.Label or "같은 동작 하기")
end

local function DrawBottom(Entry)
    local Keys
    if Entry.Role == "Hunter" then
        Keys = State.mGunOut and {ControlHint("좌클릭", Key.MouseLeft) .. " 발사", "총을 꺼내면 정체가 드러나요"} or {ControlHint("우클릭", Key.MouseRight) .. " 조준", ControlHint("Shift", Key.Shift) .. " 달리기", ControlHint("Tab", Key.Tab) .. " 점수판"}
        if NetMode ~= "Client" and not State.mGunOut then table.insert(Keys, 3, ControlHint("Alt", Key.Alt) .. " 둘러보기") end
    elseif Entry.Role == "Hider" then
        Keys = State.mAction == "Facility" and {ControlHint("E", Key.E) .. " 동작 멈추기", "움직이면 동작이 끝나요"}
            or {ControlHint("우클릭", Key.MouseRight) .. " 타깃설정", ControlHint("Shift", Key.Shift) .. " 달리기", ControlHint("Space", Key.Space) .. " 점프", ControlHint("Tab", Key.Tab) .. " 점수판"}
        if NetMode ~= "Client" and State.mAction ~= "Facility" then table.insert(Keys, 4, ControlHint("Alt", Key.Alt) .. " 둘러보기") end
    end
    if Keys then
        PillText("Keys", Keys, {AnchorY = 1, Y = -40, Size = 19, H = 46, Color = Cream})
    end
end

-- 하이더가 시설 가까이(Config.FacilityRange) 오면 화면 가운데 아래에 "[E] 물 주기" 안내를 띄웁니다.
-- 판정은 E를 눌렀을 때와 같은 거리·빈자리 조건이라, 안내가 보이면 E가 반드시 통합니다.
local function DrawFacilityPrompt(Entry)
    if Entry.Role ~= "Hider" or State.mAction == "Facility" or Game.IsDown(Entry) or State.mEmoteMenu then
        return
    end
    local Label = NearbyFacilityLabel()
    if Label == nil then
        return
    end
    local Size, Y = 24, 150
    local Width = TextWidth(Label, Size) + 90
    PillText("UsePrompt", Label, {AnchorY = 0.5, X = 22, Y = Y, Size = Size, H = 52, Color = Cream, Z = 6})
    Img("UsePromptKey", "KeyBadge", {AnchorY = 0.5, X = 22 - Width / 2 - 6, Y = Y, Width = 46, Height = 46, Z = 9})
    Txt("UsePromptKeyText", ControlHint("E", Key.E), {AnchorY = 0.5, X = 22 - Width / 2 - 6, Y = Y, Width = 46, Size = 22, Color = Gold, Z = 10})
end

local function DrawWarnings(Entry, Step)
    if Entry.Targeted then
        local Message = Entry.TargetArmLeft > 0 and string.format("타깃설정됨 / %.0f초 뒤 NPC가 공격해요", math.ceil(Entry.TargetArmLeft))
            or "타깃설정됨 / 근처 NPC를 조심하세요!"
        PillText("TargetWarning", Message, {AnchorY = 0, Y = 140, Size = 22, Color = Red})
    end
    if Entry.Role == "Hider" and Entry.Exposed > 0 then
        local Pulse = 0.6 + 0.4 * math.abs(math.sin(State.mClock * 4))
        Img("Vignette", "Vignette", {Stretch = true, Z = -10, Color = {1, 1, 1, Pulse}})
        PillText("Warning", "몸이 떨리고 있어요! 헌터에게 보여요", {AnchorY = 0.7, Y = 0, Size = 22, Color = Red, Tint = {1, 0.6, 0.55, 1}})
    elseif Entry.Role == "Hider" and Entry.Action == nil and Entry.IdleTime > Config.IdleLimit - 5 then
        PillText("Warning", string.format("%d초 뒤에 몸이 떨려요. 움직이세요", math.ceil(Config.IdleLimit - Entry.IdleTime)),
                 {AnchorY = 0.7, Y = 0, Size = 22, Color = Red})
    end

    State.mFlashLeft = (State.mFlashLeft or 0) - Step
    if State.mFlashLeft > 0 and State.mFlash ~= "" then
        PillText("Flash", State.mFlash, {AnchorY = 0, Y = 176, Size = 22})
    end
end

-- Rank uses only the score remaining at the end of this match.
local function ResultRows()
    local Rows = NetMode == "Client" and (NetworkView.Board or {}) or Game.Scoreboard()
    return Game.RankScoreboard(Rows)
end

local function DrawResult(Round)
    if Round.State ~= "Ended" and Round.State ~= "Leaving" then return end
    local Rows = ResultRows()
    local ResultKey = tostring(Round.Number)..":"..tostring(Round.Winner)
    if State.mResultKey ~= ResultKey then State.mResultKey, State.mResultPage = ResultKey, 0 end
    local Pages = math.max(1, math.ceil(#Rows / 10))
    local Delta = ControlPressed(Key.A) and -1 or ControlPressed(Key.D) and 1 or 0
    if Controls.Pad then
        if Input.WasGamepadButtonPressed(GamepadButton.DpadLeft, Controls.Slot) then Delta = -1 end
        if Input.WasGamepadButtonPressed(GamepadButton.DpadRight, Controls.Slot) then Delta = 1 end
    end
    State.mResultPage = ((State.mResultPage or 0) + Delta) % Pages
    local First = State.mResultPage * 10 + 1
    local Shown = math.min(10, math.max(0, #Rows - First + 1))
    local H = 360 + Shown * 42
    local Top = -H / 2
    local function Center(Y, Size, Color)
        return {Y=Y,Width=850,Size=Size,Color=Color,Z=54}
    end
    local function IsMe(Row)
        return Row.IsSelf or (Row.PlayerId and Row.PlayerId == NetworkView.PlayerId) or (not Row.PlayerId and Row.Name == "You")
    end
    local Me
    for _, Row in ipairs(Rows) do if IsMe(Row) then Me=Row;break end end
    Img("ResultDim",nil,{Stretch=true,Z=50,Color={0.005,0.012,0.02,0.8}})
    Panel("Result",{X=0,Y=0,W=920,H=H,Z=51})
    Img("ResultRule",nil,{Y=Top+8,Width=820,Height=3,Z=53,Color={0.025,0.79,0.49,1}})
    Txt("ResultLabel","경기 종료 / 개인 순위",Center(Top+40,19,Gold))
    Txt("ResultTitle",Round.Winner=="Hider" and "교육생 승리" or "코치 승리",Center(Top+92,44,Cream))
    Txt("ResultMessage",Round.Message,Center(Top+141,20,Dim))
    Txt("ResultMine",Me and string.format("내 순위 %d위 / %d점",Me.Rank,Me.Score) or "순위를 집계하고 있습니다",Center(Top+187,25,Gold))
    Txt("ResultRankHead","등수",{X=-350,Y=Top+231,Width=110,Size=18,Color=Dim,Z=54})
    Txt("ResultNameHead","이름",{X=-240,Y=Top+231,Width=400,AlignX=0,Align="Left",Size=18,Color=Dim,Z=54})
    Txt("ResultScoreHead","점수",{X=360,Y=Top+231,Width=150,AlignX=1,Align="Right",Size=18,Color=Dim,Z=54})
    for I=1,Shown do
        local Row=Rows[First+I-1]
        local Y=Top+270+(I-1)*42
        local Own=IsMe(Row)
        local Color=Own and Gold or Cream
        Img("ResultStripe"..I,nil,{Y=Y,Width=840,Height=38,Z=52,
            Color=Own and {0.025,0.79,0.49,0.16} or {1,1,1,I%2==0 and 0.04 or 0.015}})
        Txt("ResultRank"..I,Row.Rank.."위",{X=-350,Y=Y,Width=110,Size=23,Color=Color,Z=54})
        local Name=(Row.PlayerId or Row.IsSelf) and Row.Name or Row.Name:gsub("^Bot ","봇 ")
        Txt("ResultName"..I,Name..(Own and " (나)" or ""),
            {X=-240,Y=Y,Width=490,AlignX=0,Align="Left",Size=23,Color=Color,Z=54})
        Txt("ResultScore"..I,Row.Score.."점",{X=360,Y=Y,Width=150,AlignX=1,Align="Right",Size=23,Color=Color,Z=54})
    end
    Txt("ResultPages",Pages>1 and string.format("%d / %d 페이지 / %s",State.mResultPage+1,Pages,Controls.Pad and "방향 패드 좌우" or "A / D")
        or "동점은 공동 순위 / 잡히면 점수 초기화",Center(H/2-69,18,Dim))
    Txt("ResultNext",string.format("%d초 뒤 로비로 돌아갑니다",math.max(0,math.ceil(Round.RestartLeft or 0))),Center(H/2-29,21,Gold))
end

local function DrawEmoteMenu()
    local Menu = State.mEmoteMenu
    if Menu == nil then
        return
    end
    PadMenuSelection(Menu)
    local Selected = EmoteIndex(Menu.X, Menu.Y)
    local Count = #Config.Emotes
    Img("Wheel", "Wheel", {Width = 400, Height = 400, Z = 30})
    if Selected then
        Img("WheelSelect", "WheelSelect", {Width = 400, Height = 400, Z = 31,
            UV = {(Selected - 1) / Count, 0, Selected / Count, 1}})
    end
    for Index, Emote in ipairs(Config.Emotes) do
        local Angle = (Index - 1) / Count * 2 * math.pi
        Txt("Emote" .. Index, EmoteLabels[Emote.Name] or Emote.Name, {X = math.sin(Angle) * 136, Y = -math.cos(Angle) * 136,
            Width = 120, Size = 20, Color = Index == Selected and Cream or Dim, Z = 32})
    end
    Txt("EmoteHelp", ControlHint("R", Key.R) .. (Controls.Pad and " 유지 / 오른쪽 스틱으로 선택 / 놓으면 실행" or " 유지 / 마우스로 선택 / 놓으면 실행"), {Y = 260, Width = 900, Size = 19, Color = Cream, Z = 32})
    Txt("EmoteCenter", Selected and (EmoteLabels[Config.Emotes[Selected].Name] or "") or "동작", {Width = 140, Size = 20, Color = Gold, Z = 32})
end

local function DrawScoreboard()
    if not ControlDown(Key.Tab) then
        return
    end
    local Rows = NetMode == "Client" and NetworkView.Board or Game.Scoreboard()
    local Shown = math.min(#Rows, 12)
    local Height = 120 + Shown * 38
    local Top = -Height / 2
    Panel("Board", {X = 0, Y = 0, W = 620, H = Height, Z = 40})
    Txt("BoardTitle", "점수판", {X = 0, Y = Top + 38, Width = 300, Size = 26, Color = Gold, Z = 42})
    local Columns = {{"이름", -250, "Left"}, {"역할", 70, "Center"}, {"점수", 250, "Right"}}
    for Index, Column in ipairs(Columns) do
        Txt("BoardHead" .. Index, Column[1], {X = Column[2], Y = Top + 80, Width = 160, AlignX = Column[3] == "Left" and 0 or Column[3] == "Right" and 1 or 0.5,
            Align = Column[3], Size = 16, Color = Dim, Z = 42})
    end
    for Index = 1, Shown do
        local Row = Rows[Index]
        local Y = Top + 80 + Index * 38
        local Own = Row.IsSelf or (Row.PlayerId and Row.PlayerId == NetworkView.PlayerId) or (not Row.PlayerId and Row.Name == "You")
        local Color = Own and Gold or Row.Down and Dim or Cream
        local Name = (Row.PlayerId or Row.IsSelf) and Row.Name or Row.Name:gsub("^Bot ", "봇 ")
        if Own then Name = Name .. " (나)" end
        if Index % 2 == 0 then
            Img("BoardStripe" .. Index, nil, {X = 0, Y = Y, Width = 560, Height = 34, Z = 41, Color = {1, 1, 1, 0.04}})
        end
        Txt("BoardName" .. Index, Name .. (Row.Down and "  (쓰러짐)" or ""), {X = -250, Y = Y, Width = 300, AlignX = 0, Align = "Left", Size = 20, Color = Color, Z = 42})
        Txt("BoardRole" .. Index, RoleLabels[Row.Role] or Row.Role, {X = 70, Y = Y, Width = 160, Size = 20, Color = Row.Role == "Hunter" and Red or Color, Z = 42})
        Txt("BoardScore" .. Index, tostring(Row.Score), {X = 250, Y = Y, Width = 160, AlignX = 1, Align = "Right", Size = 20, Color = Color, Z = 42})
    end
end

------------------------------------------------------------------ 시네마틱(대사는 GameMode.lua의 Shared.Cinematics)
-- 각자 화면에서만 재생합니다. 재생 중에는 조작을 막고, 레터박스와 자막을 그리고, 카메라를 직접 움직입니다.
-- 싱글은 "Follow Camera"를 그대로 쓰고, 멀티 클라이언트는 맵의 "Follow Camera"로 잠시 바꿨다가 내 캐릭터 카메라로 돌려놓습니다.

-- BEGIN STORY CINEMATIC
-- Local presentation actors never enter Shared.Game or replace the real player's transform.
local Cine = nil
local TitleTime = 2
local EqualsKey = 0xBB
local Stage = {}

function Stage.Pose(Location, Yaw, Scale)
    local P = Transform.new()
    P.Location = Location
    P.Rotation = Quat.new(UnitZ, Yaw or 0)
    P.Scale = Scale or Vector.new(1, 1, 1)
    return P
end

local function CinematicCamera()
    if NetMode ~= "Client" then return State.mCamera end
    if not NetworkView.CineCamera or not NetworkView.CineCamera:IsValid() then
        NetworkView.CineCamera = World.FindActor("Follow Camera")
    end
    return NetworkView.CineCamera
end

local function CinematicFocus()
    local Pawn = NetMode == "Client" and NetworkView.OwnPawn or Actor
    if Pawn and Pawn:IsValid() then
        local F = Pawn:GetActorTransform().Rotation:RotateVector(UnitX)
        return Pawn:GetActorLocation(), math.atan2(F.y, F.x)
    end
end

local function Smooth(T)
    T = Clamp(T, 0, 1)
    return T * T * (3 - 2 * T)
end

local function LookRotation(From, Target)
    local D = Target - From
    return (Quat.new(UnitZ, math.atan2(D.y, D.x)) * Quat.new(UnitY,
        -math.atan2(D.z, math.max(0.001, math.sqrt(D.x * D.x + D.y * D.y))))):Normalized()
end

-- One timeline resolver drives subtitles, camera cuts, acting and late-join synchronization.
function Stage.Sample(Scene, Clock)
    local At = Clock - TitleTime
    local Place = Scene.Stage
    if At < 0 then return nil, 0, 0, Place end
    for I, Line in ipairs(Scene.Lines) do
        Place = Line.Stage or Place
        local Duration = Line.Time or Shared.Cinematics.LineTime
        if At < Duration then return Line, I, At / Duration, Place end
        At = At - Duration
    end
    return nil, #Scene.Lines + 1, 1, Place
end

function Stage.Track(A)
    if A then table.insert(Cine.Objects, A) end
    return A
end

function Stage.Prop(Name, Path, Center, Size)
    if not World.SpawnStaticMesh then return end
    local A = Stage.Track(World.SpawnStaticMesh("Cine_" .. Name, Path, Stage.Pose(Center), false))
    if A then
        table.insert(Cine.Props, {Actor=A, Center=Center, Size=Size})
        local M=A:GetComponentByClass("UStaticMeshComponent")
        if M and M.SetMaterial and (Name:find("Monitor") or Name:find("Keyboard")) then M:SetMaterial("Materials/Blue.masset") end
    end
    return A
end

function Stage.FitProps()
    -- Assets load asynchronously. Fit their actual bounds only after they are available.
    for _, P in ipairs(Cine.Props) do
        if not P.Fitted and P.Actor:IsValid() then
            local M = P.Actor:GetComponentByClass("UStaticMeshComponent")
            local Min, Max
            if M then Min, Max = M:GetWorldBounds() end
            if Min and Max and Max.x-Min.x > 0.001 and Max.y-Min.y > 0.001 and Max.z-Min.z > 0.001 then
                local S = Vector.new(P.Size.x/(Max.x-Min.x), P.Size.y/(Max.y-Min.y), P.Size.z/(Max.z-Min.z))
                local C = (Min + Max) * 0.5 - P.Actor:GetActorLocation()
                local Offset = Vector.new(C.x*S.x, C.y*S.y, C.z*S.z)
                P.Actor:SetActorTransform(Stage.Pose(P.Center - Offset, 0, S))
                P.Fitted = true
            end
        end
    end
end

function Stage.Play(Person, Animation, Loop)
    if Person and Person.Mesh and Person.Animation ~= Animation then
        local Path = Animation:find("/", 1, true) and Animation or ("Animations/Mixamo/" .. Animation .. ".masset")
        Person.Mesh:PlayAnimation(Path, Loop ~= false, 1)
        Person.Animation = Animation
    end
end

-- Original supplied images are drawn at their native aspect ratios.
function Stage.Brand(ID, Y, Z, Small)
    local W=Small and 230 or 300
    local LabW=Small and 350 or 440
    Img(ID.."Jungle", "Cinematics/JungleWordmark", {X=Small and -205 or -255,Y=Y,Width=W,Height=W*94/280,Z=Z})
    Img(ID.."Lab", "Cinematics/GameTechLab", {X=Small and 145 or 220,Y=Y,Width=LabW,Height=LabW*114/562,Z=Z})
end

function Stage.Build()
    if World.PreloadAnimation then
        for _, Name in ipairs({"Standing Idle","Typing","Sitting Talking","Talking","Running","Clapping",
            "Sitting Dazed","Standing Aim Idle 01","Cheering","Sitting Disbelief","Pointing Gesture"}) do
            World.PreloadAnimation("Animations/Mixamo/"..Name..".masset")
        end
    end
    Cine.Objects, Cine.Props, Cine.Cast = {}, {}, {}
    local Focus = CinematicFocus() or Vector.new(0, 0, 0)
    Cine.WestOrigin = Focus + Vector.new(0, 45, 80)
    Cine.Origin = Focus + Vector.new(0, 0, 80)
    Cine.Locations = {A=Vector.new(0,-2.6,0), B=Vector.new(0,0,0), C=Vector.new(3,-2.6,0), D=Vector.new(3,0,0),
        CoachA=Vector.new(-2,1.7,0), CoachB=Vector.new(-2,3.1,0)}
    local Cube = "Meshes/WesternDesertTown/UnrealPrimitives/Cube.masset"
    local Western="Meshes/WesternDesertTown/"
    local Ground=Stage.Prop("WestGround", Cube, Cine.WestOrigin+Vector.new(0,0,-0.2),Vector.new(45,38,0.35))
    if Ground then
        local M=Ground:GetComponentByClass("UStaticMeshComponent")
        if M and M.SetMaterial then M:SetMaterial(Western.."Material/MI_Sand.masset") end
    end
    for I=-1,1 do
        local X=I*8
        Stage.Prop("WestFacade"..I,Western.."Mesh/BuildingModules/SM_Wall01.masset",Cine.WestOrigin+Vector.new(X,6,2),Vector.new(6,0.3,4))
        Stage.Prop("WestRoof"..I,Western.."Mesh/BuildingModules/SM_Roof_Flat01.masset",Cine.WestOrigin+Vector.new(X,6,4.2),Vector.new(6.6,3,0.3))
        Stage.Prop("WestBarrel"..I,Western.."Mesh/Barrels/SM_Barrel1.masset",Cine.WestOrigin+Vector.new(X+2,4,0.5),Vector.new(0.7,0.7,1))
        Stage.Prop("WestCactus"..I,Western.."Mesh/EnvironmentAssets/SM_Cactus01.masset",Cine.WestOrigin+Vector.new(X-3,3,1),Vector.new(1,0.8,2))
    end
    Stage.Prop("Floor", Cube, Cine.Origin+Vector.new(1,0,-0.17), Vector.new(15,13,0.3))
    Stage.Prop("BackWall", Cube, Cine.Origin+Vector.new(-4,0,1.6), Vector.new(0.2,13,3.5))
    Stage.Prop("SideWall", Cube, Cine.Origin+Vector.new(1,5,1.6), Vector.new(10,0.2,3.5))
    if World.SpawnDecal then
        Stage.Track(World.SpawnDecal("Cine_JungleWall", "UI/Cinematics/JungleWordmark.png",
            Stage.Pose(Cine.Origin+Vector.new(-3.75,-0.8,2.45),math.pi),Vector.new(0.35,1.6,1.6*94/280)))
        Stage.Track(World.SpawnDecal("Cine_TechLabWall", "UI/Cinematics/GameTechLab.png",
            Stage.Pose(Cine.Origin+Vector.new(1,4.75,2.45),-math.pi/2,Vector.new(1,-1,1)),Vector.new(0.35,1.9,1.9*114/562)))
    end
    for I, ID in ipairs({"A","B","C","D"}) do
        local P = Cine.Origin+Cine.Locations[ID]
        Stage.Prop("Desk"..ID, "Meshes/WesternDesertTown/Mesh/Furniture/SM_Table01.masset", P+Vector.new(0.85,0,0.72), Vector.new(1.2,2.1,0.8))
        Stage.Prop("Chair"..ID, "Meshes/WesternDesertTown/Mesh/Furniture/SM_Chair01.masset", P+Vector.new(0,0,0.4), Vector.new(0.5,0.5,0.8))
        Stage.Prop("Monitor"..ID, Cube, P+Vector.new(1,0,1.35), Vector.new(0.08,0.8,0.5))
        local Keyboard=Stage.Prop("Keyboard"..ID, Cube, P+Vector.new(0.5,0,1.15), Vector.new(0.24,0.65,0.04))
        if ID=="D" then Cine.CelebrationKeyboard=Keyboard end
    end
    if World.SpawnSkeletalMesh then
        for I, ID in ipairs({"A","B","C","D","CoachA","CoachB"}) do
            local Model = ({"Ch38_nonPBR","Ch02_nonPBR","Ch08_nonPBR","Ch17_nonPBR","Ch31_nonPBR","Ch38_nonPBR"})[I]
            local A = Stage.Track(World.SpawnSkeletalMesh("Cine_"..ID, "Characters/"..Model.."/"..Model..".masset",
                "Characters/"..Model.."/"..Model.."_Skeleton.masset", Stage.Pose(Cine.Origin+Cine.Locations[ID], -math.pi/2)))
            if A then Cine.Cast[ID] = {Actor=A, Mesh=A:GetComponentByClass("USkeletalMeshComponent"), Model=Model, ID=ID} end
        end
    end
    -- Existing stylized ray gun; no weapon logic or collision belongs to this prop.
    Cine.GuardGun = Stage.Prop("GuardGun", Settings.Gun.Mesh, Cine.Origin+Vector.new(-2,1.7,1), Vector.new(0.55,0.16,0.23))
end

function Stage.Enter(Line, Index, Place)
    if Cine.LastCut == Index then return end
    Cine.LastCut = Index
    local Action = Line and Line.Action
    for ID, P in pairs(Cine.Cast) do
        local Coach = ID:find("Coach") ~= nil
        Stage.Play(P, Coach and "Standing Idle" or (Place=="West" and "Standing Idle" or Place=="Studio" and "Talking" or "Typing"))
        if Place=="Lab" and Line and Line.Speaker==ID then Stage.Play(P, Coach and "Pointing Gesture" or "Sitting Talking") end
        if Action=="Inspect" and not Coach then Stage.Play(P, "Standing Idle") end
        if Action=="Escape" and not Coach then Stage.Play(P, "Running") end
        if Action=="Blend" and not Coach then Stage.Play(P, ({A="Standing Idle",B="Talking",C="Clapping",D="Standing Idle"})[ID]) end
        if Action=="Exhausted" and not Coach then Stage.Play(P, "Sitting Dazed") end
        if Cine.Scene==Shared.Cinematics.HunterWin and Index>=3 and Coach then Stage.Play(P, "Animations/Pistol/pistol idle.masset") end
        if (Action=="Celebrate" or Place=="Studio" and Index==0) and not Coach then Stage.Play(P, "Cheering") end
        if (Action=="Dream" or Action=="Wake") and not Coach then Stage.Play(P, "Sitting Dazed") end
        if Action=="Disbelief" and not Coach then Stage.Play(P, "Sitting Disbelief") end
    end
    if Action=="Alert" or Action=="CoachArrival" then Cue("UI_Quest_Update") end
    if Action=="Portal" then Cue("UI_Quest_Accept") end
    if Action=="Celebrate" then
        Cue("UI_Quest_Complete")
        for I=-1,1 do
            local P=Stage.Track(World.SpawnParticleSystem("Cine_Confetti"..I, "Particles/CinematicConfetti.masset",
                Stage.Pose(Cine.Origin+Vector.new(1,I*2,1)), true))
            if P then Cine.Effects = Cine.Effects or {}; table.insert(Cine.Effects,P) end
        end
    end
    Cine.ShowGuard = Cine.Scene==Shared.Cinematics.HunterWin and Index>=3
    if Cine.LastPlace and Cine.LastPlace~=Place then
        for _, A in ipairs(Cine.Effects or {}) do if A:IsValid() then
            local M=A:GetComponentByClass("UParticleSystemComponent")
            if M and M.DeactivateSystem then M:DeactivateSystem() end
        end end
    end
    Cine.LastPlace=Place
end

function Stage.Act(Line, Index, T, Place, Step)
    Stage.Enter(Line, Index, Place)
    Stage.FitProps()
    local Base = Place=="West" and Cine.WestOrigin or Cine.Origin
    for ID, P in pairs(Cine.Cast) do
        local Offset=Cine.Locations[ID]
        local Coach=ID:find("Coach")~=nil
        local Height=Place=="Lab" and not Coach and 0.45 or 0
        local At = Base+Offset+Vector.new(0,0,Height)
        if Place=="West" and Line and Line.Action=="Escape" and not Coach then At=At+Vector.new(T*2.2,0,0) end
        if Place=="Lab" and Cine.Scene==Shared.Cinematics.Intro and Index>=15 and not Coach then At=At+Vector.new(0,0,-1000) end
        if Coach and ((Cine.Scene==Shared.Cinematics.Intro and Index<15) or (Cine.Scene==Shared.Cinematics.HiderWin and Place=="Studio")) then At=At+Vector.new(0,0,-1000) end
        P.Actor:SetActorTransform(Stage.Pose(At,-math.pi/2))
        if NetMode=="Client" and P.Mesh then P.Mesh:TickClientAnimation(Step) end
    end
    if Cine.CelebrationKeyboard then
        local Keyboard=Cine.CelebrationKeyboard
        if not Cine.KeyboardRest then
            for _, P in ipairs(Cine.Props) do
                if P.Actor==Keyboard and P.Fitted then Cine.KeyboardRest=Keyboard:GetActorTransform() end
            end
        end
        if Line and Line.Action=="Celebrate" then
            local D=Cine.Cast.D
            local Hand=D and Game.Bone and Game.Bone(D,"RightHand")
            if Hand then
                local P=Keyboard:GetActorTransform()
                P.Location=Hand.Location
                P.Rotation=Hand.Rotation
                Keyboard:SetActorTransform(P)
            end
        elseif Cine.KeyboardRest then
            Keyboard:SetActorTransform(Cine.KeyboardRest)
        end
    end
    if Cine.GuardGun then
        local P=Cine.GuardGun:GetActorTransform()
        P.Location=Cine.ShowGuard and Base+Vector.new(-1.6,1.5,1.2) or Cine.Origin+Vector.new(0,0,-1000)
        P.Rotation=Quat.new(UnitZ,0)
        local Coach=Cine.Cast.CoachA
        if Cine.ShowGuard and Coach then
            local Hand=Game.Bone and Game.Bone(Coach,"RightHand")
            if Hand then P=GunTransform(Hand, Quat.new(UnitZ,0)) end
        end
        Cine.GuardGun:SetActorTransform(P)
    end
end

function Stage.Reset()
    if Cine.CameraComponent and Cine.DOF then Cine.CameraComponent:SetDepthOfFieldSettings(Cine.DOF) end
    for _, A in ipairs(Cine.Objects or {}) do if A:IsValid() then World.DestroyActor(A) end end
end

local function StopCinematic()
    if not Cine then return end
    Stage.Reset()
    Cine=nil
    if NetMode=="Client" then
        if World.SetPlayerInputMode then World.SetPlayerInputMode("GameOnly") end
        if NetworkView.OwnPawn and NetworkView.OwnPawn:IsValid() then World.SetActiveCamera(NetworkView.OwnPawn) end
        NetworkView.CameraAim=nil
    elseif State.mCamera then
        World.SetActiveCamera(State.mCamera)
    end
end

local function StartCinematic(Scene, Role)
    if not Scene then return end
    StopCinematic()
    Cine={Scene=Scene,Clock=0,Length=Shared.Cinematics.Length(Scene),Role=Role}
    State.mGunOut,State.mEmoteMenu=false,nil
    local Camera=CinematicCamera()
    Cine.NoCamera=not Camera or not World.SetActiveCamera(Camera)
    if Camera then
        Cine.CameraComponent=Camera:GetComponentByClass("UCameraComponent")
        if Cine.CameraComponent then Cine.DOF=Cine.CameraComponent:GetDepthOfFieldSettings() end
    end
    Stage.Build()
    if NetMode=="Client" and World.SetPlayerInputMode then World.SetPlayerInputMode("UIOnly") end
end

local function UpdateCinematicTriggers(Entry)
    local R=Shared.Round
    local Previous=State.mCineRoundState
    State.mCineRoundState=R.State
    if not Shared.Cinematics or Config.IsLobby or Config.WesternPractice then StopCinematic();return end
    if not Config.SkipIntroCinematic and R.State=="Playing" and (R.IntroLeft or 0)>0.3 and not State.mIntroDone then
        State.mIntroDone=true
        StartCinematic(Shared.Cinematics.Intro,Entry and (Entry.PendingRole or Entry.Role))
        Cine.Clock=math.max(0,Cine.Length-R.IntroLeft)
    elseif Previous~="Ended" and R.State=="Ended" and R.Final and Config.EndingScene and Config.EndingScene~="" then
        -- 엔딩은 로비로 가는 길에 별도 씬(CinematicDirector.lua)에서 재생합니다. 멀티 클라이언트는 앱이 이 값을 보고 띄웁니다.
        if NetMode=="Client" and World.SetSessionValue then World.SetSessionValue("Macaw.Ending",R.Winner=="Hider" and "Hider" or "Hunter") end
    elseif Previous~="Ended" and R.State=="Ended" and R.Final then
        StartCinematic(R.Winner=="Hider" and Shared.Cinematics.HiderWin or Shared.Cinematics.HunterWin)
        Cine.Clock=Clamp(Cine.Length+(Config.ResultShowTime or 15)-(R.RestartLeft or Cine.Length+(Config.ResultShowTime or 15)),0,Cine.Length)
    elseif Cine and R.State~="Playing" and R.State~="Ended" then StopCinematic() end
end

local function UpdateCinematicCamera()
    local Camera=CinematicCamera()
    if Cine.NoCamera or not Camera then return end
    local Line,Index,T,Place=Stage.Sample(Cine.Scene,Cine.Clock)
    Cine.Line,Cine.LineIndex,Cine.LineT,Cine.Place=Line,Index,T,Place
    Stage.Act(Line,Index,T,Place,Cine.Step or 0)
    local Base=Place=="West" and Cine.WestOrigin or Cine.Origin
    local Person=Line and Cine.Cast[Line.Speaker or ""]
    local Target=Person and Person.Actor:GetActorLocation()+Vector.new(0,0,1.35) or Base+Vector.new(1,-1.2,1)
    local Shot=Line and Line.Shot or "Wide"
    local S=Smooth(T)
    local From=Base+Vector.new(8-S,-8,3.4)
    if Shot=="Close" or Shot=="Desk" then
        From=Target+Vector.new(Shot=="Close" and 1.6 or 2.8,-1.5+S*0.3,0.15)
    elseif Shot=="Coach" or Shot=="CoachReveal" then
        From=Target+Vector.new(2,-1.2,Shot=="CoachReveal" and -0.5+S*0.65 or 0.05)
    elseif Shot=="Screen" then From=Base+Vector.new(4,-5,2.4);Target=Base+Vector.new(0.8,-1.3,1.4)
    elseif Shot=="Boots" then Target=Base+Cine.Locations.CoachA+Vector.new(0,0,0.2+S*1.2);From=Target+Vector.new(1.7,-1.4,-0.1)
    elseif Shot=="Arrival" then From=Base+Vector.new(10-S*2,-9,5-S*2)
    elseif Shot=="DreamBlur" then From=Target+Vector.new(1.5,-0.8,0.1)
    elseif Shot=="Wake" then
        Target=Base+Cine.Locations.CoachA+Vector.new(0,0,1.4)
        From=Base+Vector.new(2.5,-4.2,1.8)
    elseif Shot=="Handoff" or not Line and Cine.Scene.Goals then
        local Focus,Yaw=CinematicFocus()
        if Focus then
            Target=Focus+UnitZ*0.5
            local Goal=Target+Vector.new(-math.cos(Yaw)*Settings.CameraDistance,-math.sin(Yaw)*Settings.CameraDistance,0)
            local Establish=Target+Vector.new(-15,-10,9)
            From=Establish+(Goal-Establish)*(Line and S or 1)
        end
    end
    Camera:SetActorTransform(Stage.Pose(From))
    local P=Camera:GetActorTransform();P.Rotation=LookRotation(From,Target);Camera:SetActorTransform(P)
    local C=Cine.CameraComponent
    if C and Cine.DOF then
        local D=C:GetDepthOfFieldSettings()
        D.Enabled=true;D.NearBlur=true;D.FarBlur=true;D.MaxBlurRadius=18
        D.FStop=Shot=="DreamBlur" and (4-S*3.3) or Shot=="Wake" and (0.7+S*3.3) or Shot=="Close" and 2.8 or 8
        D.FocalDistance=Shot=="DreamBlur" and (0.25+(1-S)*1.6) or Shot=="Wake" and (0.25+S*(Target-From):Length()) or (Target-From):Length()
        C:SetDepthOfFieldSettings(D)
    end
end

local function UpdateCinematic(Step)
    if not Cine then return false end
    Cine.Step=Step
    Cine.Clock=Cine.Clock+Step
    if NetMode~="Client" and Shared.Round and Cine.Scene==Shared.Cinematics.Intro and Shared.Round.IntroLeft~=nil then
        Cine.Clock=math.max(0,Cine.Length-Shared.Round.IntroLeft)
    end
    if NetMode=="Client" then
        local R=Shared.Round
        if Cine.Scene==Shared.Cinematics.Intro then Cine.Clock=math.max(0,Cine.Length-(R.IntroLeft or 0))
        else Cine.Clock=Clamp(Cine.Length+(Config.ResultShowTime or 15)-(R.RestartLeft or 0),0,Cine.Length) end
    elseif ControlPressed(EqualsKey) or ControlPressed(Key.Enter) or ControlPressed(Key.Escape) or ControlPressed(Key.Space) then
        if Cine.Scene==Shared.Cinematics.Intro then
            Shared.Round.TimeLeft=math.max(0,Shared.Round.TimeLeft-(Shared.Round.IntroLeft or 0))
            Shared.Round.IntroLeft=0
        else
            Shared.Round.RestartLeft=math.min(Shared.Round.RestartLeft or (Config.ResultShowTime or 15),Config.ResultShowTime or 15)
        end
        Cine.Clock=Cine.Length
    end
    if Cine.Clock>=Cine.Length then StopCinematic();return false end
    UpdateCinematicCamera()
    return true
end

local function DrawCinematic()
    local Scene= Cine.Scene
    local Line,Index,T,Place=Stage.Sample(Scene,Cine.Clock)
    local Bar=150
    local JungleGreen={0.025,0.79,0.49,1}
    Img("CineTop",nil,{AnchorY=0,Y=0,AlignY=0,Width=4000,Height=100,Z=60,Color={0,0,0,1}})
    Img("CineBottom",nil,{AnchorY=1,Y=0,AlignY=1,Width=4000,Height=Bar,Z=60,Color={0,0,0,1}})
    Img("CineBrandCorner", "Cinematics/JungleSymbol", {AnchorX=0,AlignX=0,X=38,AnchorY=0,Y=48,Width=54,Height=54*865/884,Z=62})
    Img("CineBrandRule",nil,{AnchorY=0,Y=99,Width=4000,Height=3,Z=61,Color=JungleGreen})
    Txt("CineLocation",Place=="West" and "미국 서부 마을 / 레퍼런스 체크 중" or Place=="Studio" and "GTA 개발 회사 / 꿈의 첫 출근" or Scene==Shared.Cinematics.HunterWin and "토요일 / 테크랩 교육실" or "크래프톤 정글 테크랩 4기 / 교육실",
        {AnchorY=0,Y=48,Width=1500,Size=24,Color=Gold,Z=62})
    if Cine.Clock<TitleTime then
        Img("CineDim",nil,{Stretch=true,Z=59,Color={0.01,0.025,0.025,0.88}})
        local Reveal=Smooth(Cine.Clock/TitleTime)
        Stage.Brand("CineOpening",-210+(1-Reveal)*18,62,false)
        Img("CineOpeningRule",nil,{Y=-95,Width=780*Reveal,Height=3,Z=62,Color=JungleGreen})
        Txt("CineTitle",Shared.Cinematics.Title,{Y=-10,Width=1400,Size=60,Color=Cream,Z=62})
        Txt("CineChapter",Scene.Chapter,{Y=75,Width=1400,Size=32,Color=JungleGreen,Z=62})
        Txt("CineOpeningSchool","크래프톤 정글 테크랩 4기",{Y=155,Width=1400,Size=25,Color=Cream,Z=62})
    elseif Line then
        Txt("CineWho",Line.Who or "",{AnchorY=1,Y=-112,Width=1200,Size=24,Color=Gold,Z=62})
        -- Split long dialogue into readable lines inside the subtitle safe area.
        local Text=Line.Text
        if #Text>110 then
            local Cut=Text:find(" ",math.floor(#Text*0.47))
            if Cut then Text=Text:sub(1,Cut-1).."\n"..Text:sub(Cut+1) end
        end
        Txt("CineLine",Text,{AnchorY=1,Y=-63,Width=1500,Height=90,Size=30,Color=Line.Who and Cream or Dim,Z=62})
        if Line.Card then
            local Identity=Line.Card=="Identity"
            Img("CineDisplayFrame",nil,{Width=1208,Height=Identity and 748 or 408,Y=-30,Z=62,Color=JungleGreen})
            Img("CineDisplay",nil,{Width=1200,Height=Identity and 740 or 400,Y=-30,Z=63,Color={0.015,0.025,0.035,0.97}})
            if Line.Card=="Identity" then
                Img("CineIdentitySymbol","Cinematics/JungleSymbol",{X=-365,Y=-290,Width=96,Height=96*865/884,Z=64})
                Img("CineIdentityLab","Cinematics/GameTechLab",{X=60,Y=-290,Width=510,Height=510*114/562,Z=64})
                Txt("CineSchool","크래프톤 정글 테크랩 4기",{Y=-185,Width=1100,Size=36,Color=Cream,Z=64})
                Txt("CineMadeBy","제작",{Y=-132,Width=1000,Size=24,Color=JungleGreen,Z=64})
                for I,ID in ipairs({"A","B","C","D"}) do
                    local Name=T>(I*0.13) and Shared.Cinematics.Names[ID] or "교육생 "..ID
                    Txt("CineMember"..I,Name.."  - 접속 중",{Y=-65+(I-1)*62,Width=1000,Size=32,Color=Cream,Z=64})
                end
                Txt("CineTracked","위치 추적 완료 / 미국 서부 마을",{Y=235,Width=1100,Size=25,Color=JungleGreen,Z=64})
            else
                Img("CineTerminalSymbol","Cinematics/JungleSymbol",{X=-510,Y=-170,Width=40,Height=40*865/884,Z=64})
                Txt("CineTerminalLabel",Line.Card=="Note" and "TECH LAB / REFERENCE CHECK" or "JUNGLE / GAME TECH LAB",
                    {X=-150,Y=-170,Width=650,Size=19,Color=JungleGreen,Z=64})
                local Card=Line.Card=="Countdown" and ("GTA6\n출시까지 00:0"..math.max(1,3-math.floor(T*3)))
                    or Line.Card=="Launch" and "GTA6\n지금 플레이 가능" or Line.Card=="Note" and "레퍼런스 체크하고 오겠습니다.\n- 교육생 일동 -"
                    or Line.Card=="Weekend" and "토요일 14:00\n강제 테크랩 복귀" or "GTA 개발 회사\n입사를 축하합니다!"
                Txt("CineCard",Card,{Y=-30,Width=1150,Height=280,Size=46,Color=Gold,Z=64})
            end
        end
        if Line.Action=="Portal" or Line.Shot=="DreamBlur" then
            Img("CineFlash",nil,{Stretch=true,Z=65,Color=Line.Action=="Portal" and {0.025,0.79,0.49,T*T*0.85} or {0.75,0.85,1,T*T*0.55}})
            if Line.Action=="Portal" then
                Img("CinePortalSymbol","Cinematics/JungleSymbol",{Width=160+T*100,Height=(160+T*100)*865/884,Y=-20,Z=66,Color={1,1,1,T*T}})
            end
        end
    elseif Scene.Goals then
        Txt("CineGoal",Scene.Goals[Cine.Role or ""] or Scene.Goals.Hider,{Width=1550,Size=42,Color=Gold,Shadow=true,Z=62})
    elseif Scene.Banner then
        Img("CineDim",nil,{Stretch=true,Z=59,Color={0.01,0.025,0.025,0.88}})
        Stage.Brand("CineEnding",-230,62,true)
        Img("CineEndingRule",nil,{Y=-155,Width=760,Height=3,Z=62,Color=JungleGreen})
        Txt("CineBanner",Scene.Banner,{Y=-80,Width=1400,Size=48,Color=Cream,Z=62})
        for I,Credit in ipairs(Shared.Cinematics.Credits) do
            Txt("CineCredit"..I,Credit,{Y=30+(I-1)*52,Width=1450,Size=I==1 and 32 or 28,Color=I==2 and JungleGreen or Cream,Z=62})
        end
        Txt("CineThanks","플레이해 주셔서 감사합니다!",{Y=245,Width=1400,Size=23,Color=JungleGreen,Z=62})
    end
    Txt("CineSkip",NetMode=="Client" and "모두 함께 감상 중" or "= / "..(Controls.Pad and ControlHint("",Key.Space) or "Enter / Space").." / Esc 건너뛰기",
        {AnchorX=1,AnchorY=0,X=-220,Y=48,Width=420,Size=18,Color=Dim,Z=62})
end
-- END STORY CINEMATIC


-- 상태가 바뀌는 순간의 소리입니다(총 꺼내기·넣기, 라운드 결과, 거리 힌트). 로컬과 네트워크 모두 HUD 갱신 때 확인합니다.
local function UpdateSoundCues(Entry, Round)
    local Cues = State.mCues or {}
    State.mCues = Cues
    local GunOut = State.mGunOut and true or false
    if Cues.GunOut ~= nil and GunOut ~= Cues.GunOut then
        local Here = Actor:IsValid() and Actor:GetActorLocation() or nil
        if NetMode == "Client" then Here = nil end
        Cue(GunOut and "SFX_Combat_Revolver_Draw" or "SFX_Combat_Revolver_Holster", Here)
    end
    Cues.GunOut = GunOut
    if Cues.Round ~= nil and Round.State ~= Cues.Round and Round.State == "Ended" then
        Cue("UI_Quest_Complete")
    end
    Cues.Round = Round.State
    local Hint = Entry and Entry.Hint and Entry.Hint.Text or nil
    if Hint and Hint ~= Cues.Hint then Cue("UI_Quest_Update") end
    Cues.Hint = Hint
end

local function UpdateHUD(Step)
    local Entry = State.mEntry
    local Round = Shared.Round
    UpdateSoundCues(Entry, Round)
    local _, ScreenHeight = UI.GetScreenSize()
    if ScreenHeight > 0 then
        Scale = ScreenHeight / 1080
    end

    if Cine then
        DrawCinematic()
        EndHUD()
        return
    end

    if Config.IsLobby then
        if State.mGunOut and not (Shared.Lobby and Shared.Lobby.InputBlocked) then
            Img("Crosshair", "Crosshair", {Width = 48, Height = 48, Z = 5})
        end
        EndHUD()
        return
    end

    if Round.State == "Ended" or Round.State == "Leaving" then
        DrawResult(Round)
        EndHUD()
        return
    end

    if NetMode == "Client" and Round.State == "Waiting" then
        PillText("Waiting", "플레이어를 기다리는 중", {AnchorY = 0.5, Y = -70, Size = 24, Color = Cream})
    end
    DrawTop(Entry, Round)
    DrawStatus(Entry)
    DrawAbilities(Entry)
    DrawBottom(Entry)
    DrawFacilityPrompt(Entry)
    if State.mGunOut then
        Img("Crosshair", "Crosshair", {Width = 48, Height = 48, Z = 5})
    end
    DrawWarnings(Entry, Step)
    DrawEmoteMenu()
    DrawScoreboard()
    DrawResult(Round)
    EndHUD()
end

------------------------------------------------------------------ 수명

local function OptionalText(Value)
    if Value and Value ~= "" then return Value end
end

local function ReadNetworkSnapshot(Snapshot)
    local FirstSnapshot = NetworkView.Snapshot == nil
    NetworkView.Snapshot = Snapshot
    NetworkView.Board, NetworkView.Actors = {}, {}
    local ActiveNpcs = {}
    for Line in Snapshot:gmatch("[^\n]+") do
        local Fields = {}
        for Field in (Line .. "\t"):gmatch("([^\t]*)\t") do
            Fields[#Fields + 1] = Field
        end
        if Fields[1] == "R" then
            Shared.Round = {State = Fields[2], TimeLeft = tonumber(Fields[3]), Number = tonumber(Fields[4]), Winner = OptionalText(Fields[5]),
                Message = Fields[6], Final = tonumber(Fields[7]) == 1, RestartLeft = tonumber(Fields[8])}
            NetworkView.Hiders, NetworkView.Hunters = tonumber(Fields[9]), tonumber(Fields[10])
            Config.Rounds = tonumber(Fields[11])
            Config.IsLobby = Fields[2] == "Lobby"
            Shared.Round.IntroLeft = tonumber(Fields[12]) or 0
        elseif Fields[1] == "S" then
            State.mEntry = {Role = Fields[3], PendingRole = OptionalText(Fields[4]), Score = tonumber(Fields[5]), Ammo = tonumber(Fields[6]),
                DownLeft = tonumber(Fields[7]), AmmoRecover = tonumber(Fields[8]), IdleTime = tonumber(Fields[9]), Action = OptionalText(Fields[10]),
                Cooldowns = {Mark = tonumber(Fields[11]), Taunt = tonumber(Fields[12]), Slap = tonumber(Fields[13]), Disguise = tonumber(Fields[14])},
                Hint = OptionalText(Fields[15]) and {Text = Fields[15]}, Exposed = tonumber(Fields[16]), Targeted = tonumber(Fields[17]) == 1,
                TargetArmLeft = tonumber(Fields[18]), TotalScore = tonumber(Fields[19])}
            NetworkView.Facility = OptionalText(Fields[20])
            NetworkView.PlayerId = tonumber(Fields[2])
            -- 역할이 바뀌면 싱글플레이(OnRoleChanged)와 같은 안내를 띄웁니다.
            local Role = Fields[3]
            if NetworkView.Role ~= nil and Role ~= NetworkView.Role and (Role == "Hunter" or Role == "Hider") and not Config.IsLobby then
                Flash(Role == "Hunter" and "헌터가 되었어요. 하이더를 찾아 잡으세요" or "하이더가 되었어요. 군중 속에 섞이세요", 3)
            end
            NetworkView.Role = Role
            local NoticeId = tonumber(Fields[21])
            if NoticeId ~= NetworkView.NoticeId and OptionalText(Fields[22]) then Flash(Fields[22]) end
            NetworkView.NoticeId = NoticeId
        elseif Fields[1] == "L" then
            NetworkView.Match = {Host = tonumber(Fields[2]), Indexes = {tonumber(Fields[3]), tonumber(Fields[4]), tonumber(Fields[5]), tonumber(Fields[6])}}
        elseif Fields[1] == "E" then
            -- 서버 스크립트가 다시 시작되면 이벤트 Id도 처음부터 다시 셉니다.
            if NetworkView.Epoch ~= Fields[2] then
                if NetworkView.Epoch ~= nil then NetworkView.SoundId, NetworkView.ShotId = 0, 0 end
                NetworkView.Epoch = Fields[2]
            end
        elseif Fields[1] == "A" then
            local Id = tonumber(Fields[2])
            if Id and Id > (NetworkView.SoundId or 0) then
                if not FirstSnapshot and Shared.Sound then
                    Shared.Sound.Play(Fields[3], Vector.new(tonumber(Fields[4]), tonumber(Fields[5]), tonumber(Fields[6])))
                end
                NetworkView.SoundId = Id
            end
        elseif Fields[1] == "F" then
            local Id = tonumber(Fields[2])
            if Id and Id > (NetworkView.ShotId or 0) then
                if not FirstSnapshot then
                    table.insert(NetworkView.PendingShots, {PlayerId = tonumber(Fields[3]),
                        From = Vector.new(tonumber(Fields[4]), tonumber(Fields[5]), tonumber(Fields[6])),
                        To = Vector.new(tonumber(Fields[7]), tonumber(Fields[8]), tonumber(Fields[9])), Hit = tonumber(Fields[10]) == 1})
                end
                NetworkView.ShotId = Id
            end
        elseif Fields[1] == "B" then
            table.insert(NetworkView.Board, {Name = Fields[2], Role = Fields[3], Score = tonumber(Fields[4]), Down = tonumber(Fields[5]) == 1, Rank=tonumber(Fields[6]), PlayerId=tonumber(Fields[7])})
        elseif Fields[1] == "P" then
            table.insert(NetworkView.Actors, {Key = "P" .. Fields[2], PlayerId = tonumber(Fields[2]), Model = OptionalText(Fields[3]),
                Animation = OptionalText(Fields[4]), Loop = tonumber(Fields[5]) == 1, Rate = 1, Targeted = tonumber(Fields[6]) == 1,
                Marker = Fields[7], AnimationId = Fields[8], Down = tonumber(Fields[9]) == 1, Aiming = tonumber(Fields[10]) == 1,
                Shaking = tonumber(Fields[11]) == 1, Knock = Vector.new(tonumber(Fields[12]) or 0, tonumber(Fields[13]) or 0, 0)})
        elseif Fields[1] == "N" then
            ActiveNpcs[Fields[2]] = true
            table.insert(NetworkView.Actors, {Key = "N" .. Fields[2], Name = Fields[2],
                Location = Vector.new(tonumber(Fields[3]), tonumber(Fields[4]), tonumber(Fields[5])), Yaw = tonumber(Fields[6]),
                Animation = OptionalText(Fields[7]), Loop = tonumber(Fields[8]) == 1, Rate = tonumber(Fields[9]),
                Targeted = tonumber(Fields[10]) == 1, Marker = Fields[11], AnimationId = Fields[12], Down = tonumber(Fields[13]) == 1,
                Knock = Vector.new(tonumber(Fields[14]) or 0, tonumber(Fields[15]) or 0, 0)})
        end
    end
    if FirstSnapshot then
        for _, Npc in ipairs(World.FindActorsByPrefix("NPC_")) do
            if not ActiveNpcs[Npc:GetName()] then World.DestroyActor(Npc) end
        end
    end
end

local function ApplyNetworkAnimation(Visual, Data)
    local Mesh = Visual.Mesh
    local ModelChanged = Data.Model and Visual.Model ~= Data.Model
    if ModelChanged then
        local Model = Data.Model
        if Visual.Model or Model ~= Settings.StartModel then
            Mesh:SetSkeletalMesh("Characters/" .. Model .. "/" .. Model .. ".masset", "Characters/" .. Model .. "/" .. Model .. "_Skeleton.masset")
        end
        Visual.Model = Model
        Visual.HandBone = nil
    end
    local Animation, Loop, Rate = Data.Animation, Data.Loop, Data.Rate
    -- 클라이언트에서는 래그돌이 시뮬레이션되지 않으므로 쓰러진 동안 넘어지는 동작을 한 번 틀고 마지막 자세로 둡니다.
    if Data.Down and Config.Anim.KnockedDown then
        Animation, Loop, Rate = Config.Anim.KnockedDown, false, 1
    end
    if Data.PlayerId and Animation and not Loop and Visual.AnimationId == Data.AnimationId and Visual.Animation == Animation then
        if Mesh:IsAnimationPlaying() then Visual.ActionStarted = true
        elseif Visual.ActionStarted then Visual.FinishedAction = Data.AnimationId end
    end
    if Data.PlayerId and (not Animation or (not Loop and not Data.Down and Visual.FinishedAction == Data.AnimationId)) then
        if Visual.Animation then
            Mesh:UseAnimGraph()
            Visual.Animation, Visual.ActionStarted = nil, false
        end
        Mesh:SetAnimGraphBool("HasGun", Data.Aiming)
        return
    end
    if ModelChanged or Visual.Animation ~= Animation or Visual.AnimationId ~= Data.AnimationId then
        if Animation then Mesh:PlayAnimation(Animation, Loop, Rate) end
        Visual.Animation, Visual.AnimationId, Visual.ActionStarted = Animation, Data.AnimationId, false
    end
end

local function UpdateNetworkNpcTransform(Visual, Data, Step, SnapshotChanged)
    if not Visual.Location then
        Visual.Location, Visual.Yaw = Data.Location, Data.Yaw
        Visual.TargetLocation, Visual.TargetYaw = Data.Location, Data.Yaw
        Visual.MoveLeft = 0
    elseif SnapshotChanged and (Data.Yaw ~= Visual.TargetYaw or (Data.Location - Visual.TargetLocation):Length() > 0) then
        Visual.TargetLocation, Visual.TargetYaw = Data.Location, Data.Yaw
        Visual.MoveLeft = (Data.Location - Visual.Location):Length() < 3 and 0.1 or Step
    elseif Visual.MoveLeft == 0 then
        return
    end

    if Visual.MoveLeft > 0 then
        local Alpha = Clamp(Step / Visual.MoveLeft, 0, 1)
        Visual.Location = Visual.Location + (Visual.TargetLocation - Visual.Location) * Alpha
        Visual.Yaw = Visual.Yaw + WrapAngle(Visual.TargetYaw - Visual.Yaw) * Alpha
        Visual.MoveLeft = math.max(0, Visual.MoveLeft - Step)
    end
    local Pose = Visual.Actor:GetActorTransform()
    Pose.Location, Pose.Rotation = Visual.Location, Quat.new(UnitZ, Visual.Yaw)
    Visual.Actor:SetActorTransform(Pose)
end

-- 서버에서 쓰러진 캐릭터를 이 화면에서도 래그돌로 쓰러뜨리고, 쓰러뜨린 쪽 반대로 밉니다.
local function UpdateNetworkRagdoll(Visual, Data)
    if Data.Down == (Visual.Ragdoll or false) or not Visual.Mesh then return end
    if Config.Anim.KnockedDown then
        -- 클라이언트 월드는 물리를 돌리지 않아 래그돌이 서 있는 채로 굳습니다. 넘어지는 동작(ApplyNetworkAnimation)으로 대신합니다.
        Visual.Ragdoll = Data.Down
        if not Data.Down then Visual.Animation = nil end
        return
    end
    if Data.Down then
        Visual.Ragdoll = Visual.Mesh:SetRagdoll(true)
        if Visual.Ragdoll then
            local Probe = {Mesh = Visual.Mesh, Model = Visual.Model}
            if Game.Bone and Game.Bone(Probe, "Hips") and (Data.Knock.x ~= 0 or Data.Knock.y ~= 0) then
                Visual.Mesh:AddImpulseToBody(Probe.Bones.Hips, Data.Knock * 2.5 + Vector.new(0, 0, 1.2), true)
            end
        end
        Visual.Ragdoll = true
    else
        Visual.Mesh:SetRagdoll(false)
        Visual.Ragdoll = false
        Visual.Animation = nil -- 일어날 때 서버가 정한 애니메이션을 다시 틀게 합니다.
    end
end

-- 오래 가만히 있어 노출된 하이더는 몸을 떱니다. 엔진이 위치를 다시 덮어쓰면 그 값을 새 기준으로 삼습니다.
local function UpdateNetworkShake(Visual, Data)
    local Pose = Visual.Actor:GetActorTransform()
    local Forward = Pose.Rotation:RotateVector(UnitX)
    local Current = math.atan2(Forward.y, Forward.x)
    if Visual.ShakeBase == nil or math.abs(WrapAngle(Current - (Visual.ShakeBase + (Visual.ShakeOffset or 0)))) > 0.001 then
        Visual.ShakeBase = Current
        Visual.ShakeOffset = 0
    end
    local Offset = (Data.Shaking and not Data.Down) and math.sin((State.mClock or 0) * 55) * 0.07 or 0
    if Offset ~= 0 or (Visual.ShakeOffset or 0) ~= 0 then
        Pose.Rotation = Quat.new(UnitZ, Visual.ShakeBase + Offset)
        Visual.Actor:SetActorTransform(Pose)
        Visual.ShakeOffset = Offset
    end
end

-- 플레이어가 떨어지다 멈추면 착지 소리를 냅니다(클라이언트 이동은 엔진 캐릭터가 하므로 높이 변화로 판단합니다).
local function UpdateNetworkLanding(Visual, Step)
    local Z = Visual.Actor:GetActorLocation().z
    if Visual.LastZ and Step > 0 then
        local Speed = (Z - Visual.LastZ) / Step
        if Speed < -2.5 then
            Visual.Falling = true
        elseif Visual.Falling and Speed > -0.3 then
            Visual.Falling = false
            Cue("SFX_Player_Land_Light_Dirt", Visual.Actor:GetActorLocation())
        end
    end
    Visual.LastZ = Z
end

local function UpdateNetworkMarkers(Visual, Data)
    if Visual.MarkerText ~= Data.Marker then
        if OptionalText(Data.Marker) and not Visual.Marker then
            Visual.Marker = Visual.Actor:AddClientBillboardText(Vector.new(0, 0, 1.15))
        end
        if Visual.Marker then
            Visual.Marker:SetText(Data.Marker)
            Visual.Marker:SetHiddenInGame(Data.Marker == "")
            if Data.Marker == "?" then Visual.Marker:SetTextColor(1, 0.85, 0.2)
            elseif Data.Marker == "!" then Visual.Marker:SetTextColor(1, 0.25, 0.25)
            else Visual.Marker:SetTextColor(0.6, 0.85, 1) end
        end
        Visual.MarkerText = Data.Marker
    end

    if Data.Targeted then
        local Pose = Game.TargetPose(Visual)
        if Visual.Decal and Visual.Decal:IsValid() then
            Visual.Decal:SetActorTransform(Pose)
        else
            Visual.Decal = World.SpawnDecal("NetworkTarget_" .. Data.Key, Config.TargetTexture, Pose, Config.TargetExtent)
        end
    else
        if Visual.Decal and Visual.Decal:IsValid() then World.DestroyActor(Visual.Decal) end
        Visual.Decal, Visual.TargetRotationOffset = nil, nil
    end
end

local function UpdateNetworkGun(Visual, Data)
    if not Data.Aiming then
        if Visual.Gun then World.DestroyActor(Visual.Gun) end
        Visual.Gun = nil
        return
    end

    local Hand, Bone = FindGunHand(Visual.Mesh, Visual.HandBone)
    Visual.HandBone = Bone
    if Hand then
        local Pose = GunTransform(Hand, Visual.Actor:GetActorTransform().Rotation)
        if Visual.Gun then
            Visual.Gun:SetActorTransform(Pose)
        else
            Visual.Gun = World.SpawnStaticMesh("NetworkGun_" .. Data.Key, Settings.Gun.Mesh, Pose, false)
        end
    end
end

local function UpdateNetworkActors(Step, Replicas, SnapshotChanged)
    local Retained = {}
    for _, Data in ipairs(NetworkView.Actors) do
        local Visual = NetworkView.Visuals[Data.Key]
        local Replica = nil
        if Data.PlayerId then
            Replica = Replicas[Data.PlayerId]
        else
            Replica = Visual and Visual.Actor or World.FindActor(Data.Name)
        end
        if Replica and Replica:IsValid() then
            if not Visual or not Visual.Actor:IsValid() or Visual.Actor.UUID ~= Replica.UUID then
                if Visual and Visual.Decal then World.DestroyActor(Visual.Decal) end
                if Visual and Visual.Gun then World.DestroyActor(Visual.Gun) end
                Visual = {Actor = Replica, Mesh = Replica:GetComponentByClass("USkeletalMeshComponent"),
                    Marker = Replica:GetComponentByClass("UBillboardTextComponent")}
                NetworkView.Visuals[Data.Key] = Visual
            end
            Retained[Data.Key] = true
            if Data.Location then UpdateNetworkNpcTransform(Visual, Data, Step, SnapshotChanged) end
            if Visual.Mesh then
                ApplyNetworkAnimation(Visual, Data)
                if Data.Location then Visual.Mesh:TickClientAnimation(Step) end
                if Data.PlayerId then UpdateNetworkGun(Visual, Data) end
            end
            UpdateNetworkRagdoll(Visual, Data)
            if Data.PlayerId then
                UpdateNetworkShake(Visual, Data)
                if not Data.Down then UpdateNetworkLanding(Visual, Step) end
            end
            UpdateNetworkMarkers(Visual, Data)
        end
    end
    for Key, Visual in pairs(NetworkView.Visuals) do
        if not Retained[Key] then
            if Visual.Decal then World.DestroyActor(Visual.Decal) end
            if Visual.Gun then World.DestroyActor(Visual.Gun) end
            if Key:sub(1, 1) == "N" and Visual.Actor:IsValid() then World.DestroyActor(Visual.Actor) end
            NetworkView.Visuals[Key] = nil
        end
    end
end

local function NetworkInput(Entry)
    -- 로비 설정창이 열려 있으면 조준·사격을 받지 않습니다.
    local Blocked = Config.IsLobby and Shared.Lobby and Shared.Lobby.InputBlocked
    local Playing = (Shared.Round.State == "Playing" or Config.IsLobby) and not Game.IsDown(Entry) and not Blocked
    State.mGunOut = Playing and Entry.Role == "Hunter" and ControlDown(Key.MouseRight)
    local Requests = Shared.NetworkActions
    if State.mGunOut ~= NetworkView.GunOut then
        if State.mGunOut or NetworkView.GunOut then
            table.insert(Requests, State.mGunOut and "AimOn" or "AimOff")
        end
        NetworkView.GunOut = State.mGunOut
    end
    if ControlPressed(Key.Backspace) and not Game.IsDown(Entry) then table.insert(Requests, "Reset") end
    if not Playing then
        State.mEmoteMenu = nil
        return
    end

    if Entry.Role == "Hunter" then
        if State.mGunOut and ControlPressed(Key.MouseLeft) then table.insert(Requests, "Shoot") end
        if Config.IsLobby and not State.mGunOut and ControlPressed(Key.MouseLeft) then table.insert(Requests, "Slap") end
        if not Config.IsLobby and ControlPressed(Key.T) then table.insert(Requests, "Mark") end
    elseif Entry.Role == "Hider" then
        if ControlPressed(Key.R) then
            State.mEmoteMenu = {X = 0, Y = 0}
            Cue("UI_Inventory_Open")
        end
        local Menu = State.mEmoteMenu
        if Menu then
            local MouseX, MouseY = Input.GetMouseDelta()
            Menu.X, Menu.Y = Clamp(Menu.X + MouseX, -150, 150), Clamp(Menu.Y + MouseY, -150, 150)
            if not ControlDown(Key.R) then
                PadMenuSelection(Menu)
        local Index = EmoteIndex(Menu.X, Menu.Y)
                if Index then table.insert(Requests, "Emote" .. Index) end
                Cue(Index and "UI_Select_Confirm" or "UI_Back_Cancel")
                State.mEmoteMenu = nil
            end
            return
        end
        if ControlPressed(Key.MouseRight) then table.insert(Requests, "Target") end
        if ControlPressed(Key.MouseLeft) then table.insert(Requests, "Slap") end
        if ControlPressed(Key.Q) then table.insert(Requests, "Disguise") end
        if ControlPressed(Key.T) then table.insert(Requests, "Taunt") end
        if ControlPressed(Key.E) then table.insert(Requests, "Facility") end
    end
end

function NetworkView.Tick(DeltaTime, Snapshot, Replicas)
    local SnapshotChanged = Snapshot ~= NetworkView.Snapshot
    if SnapshotChanged then ReadNetworkSnapshot(Snapshot) end
    local Step = Clamp(DeltaTime, 0, 0.05)
    State.mClock = (State.mClock or 0) + Step
    local Entry = assert(State.mEntry, "Missing owning player state")
    State.mAction = Entry.Action and Config.Facilities[Entry.Action] and "Facility" or Entry.Action
    -- 엔진 카메라 붐은 캐릭터를 이동 방향으로만 돌립니다. 조준 중에는 내 캐릭터가 조준 방향을 보게 해서 총구가 앞을 향하게 합니다.
    local OwnPawn = NetworkView.PlayerId and Replicas[NetworkView.PlayerId]
    NetworkView.OwnPawn = OwnPawn
    UpdateCinematicTriggers(Entry)
    if Cine then State.mGunOut = false end
    -- 조준하면 혼자 플레이처럼 어깨 너머 시점으로 바꿉니다. 서버(GameMode의 AimCamera)도 같은 값으로 총알 시작점을 잡습니다.
    local Aim = State.mGunOut and Config.AimCamera
    if World.SetPlayerCameraArm and NetworkView.CameraAim ~= (Aim and true or false) then
        if World.SetPlayerCameraArm(Aim and Aim.Distance or Settings.CameraDistance, Aim and Aim.Side or 0) then
            NetworkView.CameraAim = Aim and true or false
        end
    end
    local Control = State.mGunOut and World.GetControlRotation and World.GetControlRotation()
    if Control and OwnPawn and OwnPawn:IsValid() then
        local Forward = Control:RotateVector(UnitX)
        if Forward.x * Forward.x + Forward.y * Forward.y > 0.0001 then
            local Pose = OwnPawn:GetActorTransform()
            Pose.Rotation = Quat.new(UnitZ, math.atan2(Forward.y, Forward.x))
            OwnPawn:SetActorTransform(Pose)
        end
    end
    UpdateNetworkActors(DeltaTime, Replicas, SnapshotChanged)
    -- 서버가 판정한 사격을 이펙트로 그립니다. 쏜 사람의 총이 보이면 총구에서 시작합니다.
    for _, Shot in ipairs(NetworkView.PendingShots) do
        local Visual = NetworkView.Visuals["P" .. tostring(Shot.PlayerId)]
        local Path = Shot.To - Shot.From
        local Length = Path:Length()
        if Length > 0.05 then
            local Direction = Path * (1 / Length)
            local From = Visual and Visual.Gun and Visual.Gun:IsValid() and Visual.Gun:GetActorLocation() or Shot.From
            FireShotFx(From + Direction * 0.2, Shot.To, Shot.Hit)
        end
    end
    NetworkView.PendingShots = {}
    UpdateShotFx(Step)
    if Shared.Sound then
        local Walkers = {}
        for Key, Visual in pairs(NetworkView.Visuals) do
            if Visual.Actor:IsValid() then Walkers[Key] = Visual.Actor end
        end
        local Own = NetworkView.PlayerId and Replicas[NetworkView.PlayerId]
        Shared.Sound.TickFootsteps(DeltaTime, Walkers, Own and Own:IsValid() and Own:GetActorLocation() or nil)
        Shared.Sound.TickAmbience(DeltaTime)
    end
    -- 로비 맵이면 Lobby.lua의 설정대·출발대 상호작용과 설정창을 돌립니다(입력 처리보다 먼저).
    if Config.IsLobby and Shared.LobbyClient then
        local Match = NetworkView.Match
        Shared.LobbyClient.Tick(DeltaTime, {Location = OwnPawn and OwnPawn:IsValid() and OwnPawn:GetActorLocation() or nil,
            IsHost = Match ~= nil and Match.Host == NetworkView.PlayerId, Indexes = Match and Match.Indexes})
    end
    if not UpdateCinematic(Step) then NetworkInput(Entry) end
    UpdateHUD(Step)
end

function BeginPlay()
    if NetMode == "DedicatedServer" then
        World.AddPlayerStart(Actor:GetActorTransform())
        World.DestroyActor(Actor)
        return
    end
    if NetMode == "Client" then
        Config, Game = Shared.Config, Shared.Game
        if Shared.Sound then Shared.Sound.StartAmbience() end
        local PlacedPlayer = World.FindActor("Player")
        if PlacedPlayer then World.DestroyActor(PlacedPlayer) end
        return
    end
    -- Some saved maps list Player before Game Mode. Retry on the first Tick after the shared rules exist.
    if Shared.Config == nil or Shared.Game == nil then return end
    Config = Shared.Config
    Game = Shared.Game
    State.mMesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"), "The player needs a skeletal mesh.")
    State.mCamera = assert(World.FindActor("Follow Camera"), "The follow camera is missing.")
    assert(World.SetActiveCamera(State.mCamera), "The follow camera needs a camera component.")
    State.mSpawn = PlaceOnGround(Actor:GetActorTransform())
    -- 스크립트를 다시 불러왔을 때 이전 동작 애니메이션이 남지 않도록 항상 그래프로 시작합니다.
    State.mAnimMode = nil
    UseGraph()
    State.mClock = 0
    State.mShakeLeft = 0
    State.mGunOut = false

    if Shared.Sound then Shared.Sound.StartAmbience() end
    State.mEntry = Game.Register(Actor, "Player")
    if NetMode == "ListenServer" then State.mEntry.PlayerId = 1 end
    State.mEntry.Model = Settings.StartModel
    State.mEntry.OnRoleChanged = OnRoleChanged
    State.mEntry.OnDown = OnDown
    State.mEntry.OnGetUp = OnGetUp
    State.mEntry.OnShaking = OnShaking

    ResetPlayer()
    UpdateCamera(0)
    State.mInitialized = true
end

function Tick(DeltaTime, Snapshot, Replicas)
    UpdateControls()
    if Controls.PadChanged then State.mEmoteMenu = nil end
    if NetMode == "Client" then
        NetworkView.Tick(DeltaTime, Snapshot, Replicas)
        return
    end
    if not State.mInitialized then
        BeginPlay()
        if not State.mInitialized then return end
    end
    local Step = Clamp(DeltaTime, 0, 0.05)
    local Entry = State.mEntry
    State.mClock = State.mClock + Step
    State.mShakeLeft = math.max(0, State.mShakeLeft - Step)

    local MouseX, MouseY = Input.GetMouseDelta()
    local Down = Game.IsDown(Entry)
    local Playing = Shared.Round.State == "Playing" or Config.IsLobby

    -- 시네마틱 중에는 조작을 받지 않고 카메라를 시네마틱이 움직입니다.
    UpdateCinematicTriggers(Entry)
    if UpdateCinematic(Step) then
        State.mGunOut = false
        State.mVelocity = Vector.new(0, 0, 0)
        State.mSpeed = 0
        if not Entry.Ragdoll then UpdateAnimation() end
        UpdateGun()
        UpdateShotFx(Step)
        UpdateHUD(Step)
        return
    end

    -- The lobby controller runs before the player, so opening/closing a menu consumes that frame's input.
    if Config.IsLobby and Shared.Lobby.InputBlocked then
        State.mGunOut = false
        State.mVelocity = Vector.new(0, 0, 0)
        State.mSpeed = 0
        UpdateAnimation()
        UpdateGun()
        UpdateShotFx(Step)
        EndHUD()
        return
    end

    -- 동작 메뉴가 열려 있으면 마우스는 메뉴 선택에만 씁니다.
    local MenuOpen = false
    if Entry.Role == "Hider" and Playing and not Down then
        MenuOpen = UpdateEmoteMenu(MouseX, MouseY)
    else
        State.mEmoteMenu = nil
    end

    if not MenuOpen then
        State.mYaw = WrapAngle(State.mYaw + MouseX * Settings.LookSensitivity + (Controls.Pad and Controls.Pad.RightX or 0) * 2.8 * Step)
        State.mPitch = Clamp(State.mPitch - MouseY * Settings.LookSensitivity + (Controls.Pad and Controls.Pad.RightY or 0) * 2.2 * Step, -1.15, 0.9)
    end

    -- Alt: 몸 방향과 이동 기준은 그대로 두고 카메라만 돌립니다. 떼면 카메라가 이동 방향으로 돌아옵니다.
    local FreeLook = (ControlDown(Key.Alt) or IsDownAny(Key.LeftAlt, Key.RightAlt)) and not State.mGunOut
    if not FreeLook then
        local Offset = WrapAngle(State.mYaw - State.mMoveYaw)
        if math.abs(Offset) > 0.01 and State.mWasFreeLook then
            State.mYaw = WrapAngle(State.mMoveYaw + Offset * math.exp(-Settings.FreeLookReturn * Step))
        else
            State.mWasFreeLook = false
            State.mMoveYaw = State.mYaw
        end
    else
        State.mWasFreeLook = true
    end

    if not Down and ControlPressed(Key.Backspace) then
        ResetPlayer()
    end
    if NetMode == "Standalone" and not Config.IsLobby and ControlPressed(Key.P) then
        Game.StartRound(Entry.Role == "Hunter" and "Hider" or "Hunter")
    end

    -- 역할별 입력
    if Playing and not Down and not MenuOpen then
        if Entry.Role == "Hider" then
            HiderInput()
        elseif Entry.Role == "Hunter" then
            HunterInput()
        end
    else
        State.mGunOut = false
    end

    -- 한 번 재생하는 동작이 끝나면 이동 애니메이션으로 돌아갑니다.
    if State.mAnimMode == "Once" and State.mAction ~= "Facility"
        and not State.mMesh:IsAnimationPlaying() then
        UseGraph()
    end

    -- 움직이면 시설 이용과 동작이 끝납니다.
    local WantsMove = Axis(Key.W, Key.S) ~= 0 or Axis(Key.D, Key.A) ~= 0
    if WantsMove and State.mAction ~= nil and not (Shared.Western and State.mAction == "Facility") then
        StopAction()
    end

    if Shared.Western then
        local TickWestern = Shared.Western.SafePlayerTick or Shared.Western.PlayerTick
        local Animation, Loop, Phase = TickWestern(Entry, Step,
            WantsMove or not Playing or MenuOpen or State.mGunOut)
        if Animation then
            State.mAction = "Facility"
            local Job = Shared.Western.Jobs and Shared.Western.Jobs[Entry.Id]
            if Loop == nil and Shared.Western.JobAnimation then
                _, Loop, Phase = Shared.Western.JobAnimation(Entry)
            end
            if State.mWesternAnimation ~= Animation or State.mWesternJob ~= Job or State.mWesternPhase ~= Phase then
                PlayAction(Animation, Loop ~= false)
            end
            State.mWesternPhase = Phase
            State.mWesternJob = Job
        elseif State.mWesternAnimation or State.mWesternJob or State.mAction == "Facility" then
            State.mWesternJob = nil
            State.mWesternPhase = nil
            State.mWesternAnimation = nil
            State.mAction = nil
            Game.SetAction(Entry, nil)
            if not Down then UseGraph() end
        end
        State.mWesternAnimation = Animation
    end

    local CanMove = not Down and State.mAction == nil and State.mAnimMode ~= "Once" and not MenuOpen
    UpdateJumpIntent(Step, CanMove, ControlPressed(Key.Space))

    if not Entry.Ragdoll then
        MovePlayer(Step, CanMove)
        UpdateJumpMotion(Step)
        UpdateAnimation()
    end
    UpdateCamera(Step)
    UpdateGun()
    UpdateShotFx(Step)
    UpdateHUD(Step)
end
