-- 로비: 맵과 라운드 설정을 고르고 게임 맵으로 넘어갑니다. 맵 "Lobby"의 "Lobby" 액터에 붙습니다.
-- 고른 값은 World.SetSessionValue("CrowdGame.<이름>", 값)으로 남기고, 게임 맵의 GameMode.lua가 BeginPlay에서 읽습니다.
-- 세션 값은 씬을 바꿔도 남으므로, 로비로 돌아오면 마지막 설정이 그대로 보입니다.
-- 설정대/출발대 근처에서 E로 상호작용합니다. 설정창에서는 W/S·A/D 또는 마우스로 변경하고 Enter/E/Esc로 저장 후 닫습니다.
-- 로비 액터는 Game Mode 다음, Player 앞에서 실행되어 입력 소비와 UI 표시를 담당합니다.

local Options = {
    {Key = "Map", Label = "맵", Default = 2, Values = {
        {Value = "Maps/Main.masset", Text = "연습장"},
        {Value = "Maps/Village120.masset", Text = "마을 (작게)"},
        {Value = "Maps/Village160.masset", Text = "마을 (보통)"},
        {Value = "Maps/VillageFull.masset", Text = "마을 (전체)"},
    }},
    {Key = "NpcCount", Label = "NPC 수", Default = 5, Values = {}},
    {Key = "TimeLimit", Label = "시간 제한", Default = 8, Values = {}},
    {Key = "Rounds", Label = "라운드 수", Default = 3, Values = {}},
    {Key = "PlayerRole", Label = "내 역할", Default = 1, Values = {
        {Value = "Hunter", Text = "헌터"},
        {Value = "Hider", Text = "하이더"},
    }},
    {Key = "BotHiders", Label = "봇 하이더", Default = 3, Values = {}},
}

for Count = 5, 60, 5 do
    table.insert(Options[2].Values, {Value = tostring(Count), Text = Count .. "명"})
end
for Seconds = 60, 600, 30 do
    local Minutes = math.floor(Seconds / 60)
    local Text = Seconds % 60 == 0 and (Minutes .. "분") or (Minutes .. "분 30초")
    table.insert(Options[3].Values, {Value = tostring(Seconds), Text = Text})
end
for Rounds = 1, 10 do
    table.insert(Options[4].Values, {Value = tostring(Rounds), Text = Rounds .. "라운드"})
end
for Bots = 0, 6 do
    table.insert(Options[6].Values, {Value = tostring(Bots), Text = Bots .. "명"})
end

local Gold = {0.86, 0.71, 0.40, 1}
local Cream = {0.97, 0.92, 0.82, 1}
local Dim = {0.72, 0.66, 0.56, 1}

local Selected = 1          -- 키보드로 고른 항목(#Options + 1은 시작 버튼)
local Cursor = {X = 0, Y = 380}  -- 처음에는 버튼이 없는 아래쪽에서 시작합니다.
local Starting = nil        -- 시작을 누른 뒤 넘어가기까지 남은 시간
local SettingsOpen = false
local InteractionRange = 2.4
local Stations
local ErrorMessage = nil

-- BEGIN LOBBY GAMEPAD
local LobbyPad, LobbyPadSlot
local NavDirection, NavLeft = "", 0
local NavReady, PointerVisible = true, false
local function UpdateLobbyPad()
    if not Input.GetGamepadState then LobbyPad, LobbyPadSlot = nil, nil return end
    LobbyPadSlot = nil
    for I = 0, 3 do if Input.IsGamepadConnected(I) then LobbyPadSlot = I break end end
    LobbyPad = LobbyPadSlot ~= nil and Input.GetGamepadState(LobbyPadSlot) or nil
end
local function LobbyButton(Name, Pressed)
    if not LobbyPad then return false end
    return (Pressed and Input.WasGamepadButtonPressed or Input.IsGamepadButtonDown)(GamepadButton[Name], LobbyPadSlot)
end
local function LobbyConfirmLabel()
    return not LobbyPad and "Enter" or LobbyPad.Type == "PlayStation" and "X" or LobbyPad.Type == "Nintendo" and "B" or "A"
end
local function LobbyInteractLabel()
    return not LobbyPad and "E" or LobbyPad.Type == "PlayStation" and "O" or LobbyPad.Type == "Nintendo" and "A" or "B"
end
local function LobbyNavigate(DeltaTime)
    if not LobbyPad then NavDirection, NavLeft = "", 0 return 0, 0 end
    local X = LobbyButton("DpadRight") and 1 or LobbyButton("DpadLeft") and -1 or LobbyPad.LeftX
    local Y = LobbyButton("DpadUp") and 1 or LobbyButton("DpadDown") and -1 or LobbyPad.LeftY
    local Direction = math.abs(Y) >= 0.55 and (Y > 0 and "Up" or "Down")
        or math.abs(X) >= 0.55 and (X > 0 and "Right" or "Left") or ""
    if not NavReady then
        if Direction == "" then NavReady = true end
        return 0, 0
    end
    local Fire = false
    if Direction ~= NavDirection then NavDirection, NavLeft, Fire = Direction, 0.35, Direction ~= ""
    elseif Direction ~= "" then
        NavLeft = NavLeft - math.max(0, DeltaTime)
        if NavLeft <= 0 then NavLeft, Fire = 0.12, true end
    end
    if not Fire then return 0, 0 end
    PointerVisible = false
    return Direction == "Right" and 1 or Direction == "Left" and -1 or 0,
           Direction == "Up" and 1 or Direction == "Down" and -1 or 0
end
-- END LOBBY GAMEPAD


------------------------------------------------------------------ 값 저장

local function SessionKey(Option)
    return "CrowdGame." .. Option.Key
end

local function LoadChoices()
    for _, Option in ipairs(Options) do
        Option.Index = Option.Default
        local Saved = World.GetSessionValue(SessionKey(Option))
        for Index, Entry in ipairs(Option.Values) do
            if Entry.Value == Saved then
                Option.Index = Index
            end
        end
    end
end

local function SaveChoices()
    for _, Option in ipairs(Options) do
        World.SetSessionValue(SessionKey(Option), Option.Values[Option.Index].Value)
    end
end

local function Change(Option, Step)
    Option.Index = (Option.Index - 1 + Step) % #Option.Values + 1
end

local function Start()
    if Starting then
        return
    end
    SaveChoices()
    Starting = 0.4
end

------------------------------------------------------------------ HUD 그리기 (PlayerController.lua와 같은 방식)

local Widgets = {}
local Scale = 1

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

local function Scaled(Options)
    for _, Key in ipairs({"X", "Y", "Width", "Height", "Size"}) do
        if Options[Key] then
            Options[Key] = Options[Key] * Scale
        end
    end
    return Options
end

local function Img(Id, Texture, Options)
    Mark(Id)
    Options.Width = Options.Width or 64
    Options.Height = Options.Height or 64
    UI.SetImage(Id, Texture and ("UI/" .. Texture .. ".png") or "", Scaled(Options))
end

local function Txt(Id, Value, Options)
    Mark(Id)
    Options.Size = Options.Size or 24
    Options.Width = Options.Width or 600
    Options.Height = Options.Height or Options.Size * 1.6
    UI.SetText(Id, Value, Scaled(Options))
end

-- 9조각 패널(Panel.png, 모서리 24px). X, Y는 가운데입니다.
local PanelUV = {0, 0.25, 0.75, 1}
local function Panel(Id, X, Y, W, H, Z)
    local C = 24
    local Xs = {X - W / 2, X - W / 2 + C, X + W / 2 - C}
    local Ys = {Y - H / 2, Y - H / 2 + C, Y + H / 2 - C}
    local Ws = {C, W - 2 * C, C}
    local Hs = {C, H - 2 * C, C}
    for Row = 1, 3 do
        for Col = 1, 3 do
            Img(Id .. Row .. Col, "Panel", {X = Xs[Col], Y = Ys[Row], Width = Ws[Col], Height = Hs[Row], AlignX = 0, AlignY = 0,
                Z = Z, UV = {PanelUV[Col], PanelUV[Row], PanelUV[Col + 1], PanelUV[Row + 1]}})
        end
    end
end

-- 양 끝 마름모 알약(Pill.png). X, Y는 가운데입니다.
local function Pill(Id, X, Y, W, H, Z, Color)
    local Cap = 30 * H / 52
    local Pieces = {{X - W / 2, Cap, 0, 0.1875}, {X - W / 2 + Cap, W - 2 * Cap, 0.1875, 0.8125}, {X + W / 2 - Cap, Cap, 0.8125, 1}}
    for Index, Piece in ipairs(Pieces) do
        Img(Id .. Index, "Pill", {X = Piece[1], Y = Y, Width = Piece[2], Height = H, AlignX = 0, AlignY = 0.5, Z = Z, Color = Color,
            UV = {Piece[3], 0, Piece[4], 1}})
    end
end

------------------------------------------------------------------ 배치 (화면 높이 1080 기준, 화면 가운데가 0, 0)

local RowTop, RowGap = -205, 66
local ValueX, ArrowGap = 150, 150
local StartButton = {X = 0, Y = 262, W = 340, H = 72}

local function RowY(Index)
    return RowTop + (Index - 1) * RowGap
end

local function Inside(X, Y, W, H)
    return math.abs(Cursor.X - X) <= W / 2 and math.abs(Cursor.Y - Y) <= H / 2
end

-- 커서가 가리키는 것: "Start", 또는 항목 번호와 -1(왼쪽 화살표)/1(오른쪽)/0(항목)
local function Hover()
    if Inside(StartButton.X, StartButton.Y, StartButton.W, StartButton.H) then
        return "Start"
    end
    for Index = 1, #Options do
        local Y = RowY(Index)
        if Inside(ValueX - ArrowGap, Y, 56, 56) then
            return Index, -1
        elseif Inside(ValueX + ArrowGap, Y, 56, 56) then
            return Index, 1
        elseif Inside(0, Y, 700, RowGap - 6) then
            return Index, 0
        end
    end
    return nil
end

local function Draw(HoverTarget, HoverStep)
    Img("Dim", nil, {Stretch = true, Z = -10, Color = {0.05, 0.04, 0.03, 0.35}})
    Txt("TitleShadow", "CROWD HIDE & SEEK", {X = 3, Y = -383, Size = 64, Width = 1200, Height = 90, Color = {0, 0, 0, 0.6}, Z = 1})
    Txt("Title", "CROWD HIDE & SEEK", {Y = -386, Size = 64, Width = 1200, Height = 90, Color = Gold, Z = 2})
    Txt("Subtitle", "게임 설정 · 저장 후 출발대에서 시작하세요", {Y = -320, Size = 24, Width = 900, Color = Cream, Z = 2})

    Panel("Panel", 0, -40, 780, 440, 0)

    for Index, Option in ipairs(Options) do
        local Y = RowY(Index)
        local Active = Index == Selected or HoverTarget == Index
        if Active then
            Img("RowSel" .. Index, nil, {X = 0, Y = Y, Width = 700, Height = RowGap - 10, Z = 1, Color = {0.86, 0.71, 0.40, 0.18}})
        end
        Txt("Label" .. Index, Option.Label, {X = -330, Y = Y, AlignX = 0, Width = 260, Size = 26, Align = "Left", Z = 3,
            Color = Active and Cream or Dim})
        Txt("Value" .. Index, Option.Values[Option.Index].Text, {X = ValueX, Y = Y, Width = 260, Size = 28, Z = 3, Color = Cream})
        for _, Step in ipairs({-1, 1}) do
            local Id = "Arrow" .. Index .. (Step < 0 and "L" or "R")
            local Hot = HoverTarget == Index and HoverStep == Step
            Img(Id .. "Bg", "Circle", {X = ValueX + Step * ArrowGap, Y = Y, Width = 46, Height = 46, Z = 2,
                Color = Hot and {0.86, 0.71, 0.40, 0.9} or {0.2, 0.17, 0.13, 0.85}})
            Txt(Id, Step < 0 and "<" or ">", {X = ValueX + Step * ArrowGap, Y = Y - 2, Width = 46, Size = 28, Z = 3,
                Color = Hot and {0.1, 0.08, 0.05, 1} or Gold})
        end
    end

    local StartHot = HoverTarget == "Start" or Selected == #Options + 1
    Pill("Start", StartButton.X, StartButton.Y, StartButton.W, StartButton.H, 2, StartHot and {1, 0.9, 0.65, 1} or nil)
    Txt("StartText", "저장하고 닫기", {X = StartButton.X, Y = StartButton.Y, Width = StartButton.W, Size = 32, Z = 4,
        Color = StartHot and Gold or Cream})

    Txt("Help", LobbyPad and ("방향키 / 왼쪽 스틱 항목·값 변경   " .. LobbyConfirmLabel() .. " / " .. LobbyInteractLabel() .. " 저장 후 닫기") or "W/S 항목 선택   A/D 값 변경   Enter / E / Esc 저장 후 닫기",
        {AnchorY = 1, Y = -46, Width = 1400, Size = 20, Color = Dim, Z = 2})

    if not LobbyPad or PointerVisible then
    Img("Cursor", "Circle", {X = Cursor.X, Y = Cursor.Y, Width = 22, Height = 22, Z = 40, Color = Gold})
    Img("CursorDot", "Circle", {X = Cursor.X, Y = Cursor.Y, Width = 8, Height = 8, Z = 41, Color = {0.1, 0.08, 0.05, 1}})
    end
end

------------------------------------------------------------------ 수명

local function CloseSettings()
    SaveChoices()
    SettingsOpen = false
end

local function NearestStation()
    local Player = Shared.Game.LocalPlayer()
    if not Player then return nil end
    local Here = Player.Actor:GetActorLocation()
    local Best, BestDistance = nil, InteractionRange
    for _, Station in ipairs(Stations) do
        if Station.Actor and Station.Actor:IsValid() then
            local There = Station.Actor:GetActorLocation()
            local D = Vector.new(There.x - Here.x, There.y - Here.y, 0):Length()
            if math.abs(There.z - Here.z) < 2 and D < BestDistance then
                Best, BestDistance = Station, D
            end
        end
    end
    return Best
end

function BeginPlay()
    LoadChoices()
    Stations = {
        {Actor = assert(World.FindActor("Lobby_Settings")), Kind = "Settings", Label = "E  게임 설정 열기"},
        {Actor = assert(World.FindActor("Lobby_Start")), Kind = "Start", Label = "E  선택한 설정으로 게임 시작"},
    }
end

function Tick(DeltaTime)
    UpdateLobbyPad()
    local _, ScreenHeight = UI.GetScreenSize()
    if ScreenHeight and ScreenHeight > 0 then Scale = ScreenHeight / 1080 end

    local Consumed = false
    if Starting then
        Starting = Starting - DeltaTime
        if Starting <= 0 then
            Starting = math.huge
            if not World.OpenScene(Options[1].Values[Options[1].Index].Value) then
                Starting = nil
                ErrorMessage = "맵을 불러오지 못했어요. 설정을 확인하고 다시 시도하세요."
            end
        end
    elseif SettingsOpen then
        if Input.WasPressed(Key.Escape) or Input.WasPressed(Key.E) or Input.WasPressed(Key.Enter) or LobbyButton("East", true) or LobbyButton("South", true) or LobbyButton("Start", true) then
            CloseSettings()
            Consumed = true
        else
            local NavX, NavY = LobbyNavigate(DeltaTime)
            if Input.WasPressed(Key.W) or NavY > 0 then
                Selected = (Selected - 2) % (#Options + 1) + 1
            elseif Input.WasPressed(Key.S) or NavY < 0 then
                Selected = Selected % (#Options + 1) + 1
            end
            if Selected <= #Options then
                if Input.WasPressed(Key.A) or NavX < 0 then Change(Options[Selected], -1)
                elseif Input.WasPressed(Key.D) or NavX > 0 then Change(Options[Selected], 1) end
            end

            local MouseX, MouseY = Input.GetMouseDelta()
            if MouseX ~= 0 or MouseY ~= 0 or Input.WasPressed(Key.MouseLeft) then PointerVisible = true end
            local Width = select(1, UI.GetScreenSize())
            local HalfW = (Width and Width > 0 and Width / Scale or 1920) / 2
            Cursor.X = math.max(-HalfW, math.min(HalfW, Cursor.X + MouseX / Scale))
            Cursor.Y = math.max(-540, math.min(540, Cursor.Y + MouseY / Scale))
            local Target, Step = Hover()
            if Target and Target ~= "Start" and Step == 0 and (not LobbyPad or MouseX ~= 0 or MouseY ~= 0) then Selected = Target end
            if Input.WasPressed(Key.MouseLeft) then
                if Target == "Start" then
                    CloseSettings()
                    Consumed = true
                elseif Target and Step ~= 0 then
                    Selected = Target
                    Change(Options[Target], Step)
                end
            end
        end
    else
        local Station = NearestStation()
        if Station and (Input.WasPressed(Key.E) or LobbyButton("East", true)) then
            Consumed = true
            ErrorMessage = nil
            if Station.Kind == "Settings" then
                SettingsOpen = true
                NavDirection, NavLeft, NavReady, PointerVisible = "", 0, false, false
                Cursor.X, Cursor.Y = 0, 380
            else
                Start()
            end
        end
    end

    Shared.Lobby.InputBlocked = SettingsOpen or Starting ~= nil or Consumed
    if Starting then
        -- 로딩 화면: 맵을 여는 동안 화면이 멈추므로 마지막으로 그린 이 화면이 그대로 보입니다.
        local Width = select(1, UI.GetScreenSize())
        Img("LoadingBg", "LoadingScreen", {Width = (Width and Width > 0 and Width / Scale or 1920) + 4, Height = 1084, Z = 60})
        Txt("LoadingTitle", "CROWD HIDE & SEEK", {Y = -300, Width = 1400, Size = 72, Color = Gold, Z = 61})
        Txt("LoadingMap", Options[1].Values[Options[1].Index].Text .. "  |  NPC " .. Options[2].Values[Options[2].Index].Text
            .. "  |  " .. Options[4].Values[Options[4].Index].Text, {Y = -215, Width = 1400, Size = 28, Color = Cream, Z = 61})
        Txt("LoadingText", "불러오는 중...", {AnchorY = 1, Y = -150, Width = 1000, Size = 40, Color = Gold, Z = 61})
        Txt("LoadingTip", "팁: 하이더는 NPC 사이에서 같은 일을 하면 눈에 덜 띄어요", {AnchorY = 1, Y = -95, Width = 1400, Size = 24, Color = Cream, Z = 61})
    elseif SettingsOpen then
        if LobbyPad and not PointerVisible then Draw(nil, nil) else Draw(Hover()) end
    else
        Txt("LobbyTitle", "CROWD HIDE & SEEK  |  로비", {AnchorY = 0, Y = 50, Width = 1200, Size = 36, Color = Gold, Z = 10})
        Txt("LobbySummary", Options[1].Values[Options[1].Index].Text .. "  |  NPC " .. Options[2].Values[Options[2].Index].Text
            .. "  |  " .. Options[3].Values[Options[3].Index].Text .. "  |  " .. Options[4].Values[Options[4].Index].Text,
            {AnchorY = 0, Y = 95, Width = 1400, Size = 23, Color = Cream, Z = 10})
        local PS = LobbyPad and LobbyPad.Type == "PlayStation"
        local Nintendo = LobbyPad and LobbyPad.Type == "Nintendo"
        local PadHelp = "왼쪽 스틱 이동 · 오른쪽 스틱 시점 · " .. (PS and "R1" or Nintendo and "R" or "RB") .. " 달리기 · " .. LobbyConfirmLabel() .. " 점프 · "
            .. (PS and "L2 조준 + R2 사격" or Nintendo and "ZL 조준 + ZR 사격" or "LT 조준 + RT 사격") .. " · " .. LobbyInteractLabel() .. " 상호작용"
        Txt("LobbyHelp", LobbyPad and PadHelp or "WASD 걷기   Shift 달리기   Space 점프   우클릭 조준 + 좌클릭 사격 (무제한)   E 상호작용",
            {AnchorY = 1, Y = -45, Width = 1700, Size = 22, Color = Cream, Z = 10})
        local Station = NearestStation()
        if Starting then
            Txt("LobbyPrompt", "선택한 맵으로 출발합니다...", {Y = 190, Width = 1200, Size = 32, Color = Gold, Z = 10})
        elseif Station then
            Panel("Interaction", 0, 190, 700, 80, 9)
            Txt("LobbyPrompt", LobbyInteractLabel() .. Station.Label:sub(2), {Y = 190, Width = 680, Size = 30, Color = Gold, Z = 10})
        end
        if ErrorMessage then
            Txt("LobbyError", ErrorMessage, {Y = 280, Width = 1400, Size = 24, Color = {1, 0.4, 0.3, 1}, Z = 10})
        end
    end
    EndHUD()
end
