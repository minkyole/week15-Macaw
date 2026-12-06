-- 인트로 시네마틱 전용 씬(Maps/Cinematic.masset)의 연출입니다.
-- 이 씬이 재생되는 동안 앱(FGameApplication)이 게임 맵을 뒤에서 읽고, 끝나면 그 맵으로 바로 넘어갑니다.
--   로비(싱글): Macaw.Preload.Scene = 게임 맵 경로를 남기고 이 씬을 엽니다.
--   멀티: 서버가 게임 맵으로 이동시키면 앱이 이 씬을 먼저 띄웁니다(Macaw.Preload.Network = "1").
-- 세션 값(앱과 주고받음)
--   Macaw.Preload.Progress 0~1, Macaw.Preload.Ready "1", Macaw.Preload.Error 사유 → 읽기만 합니다.
--   Macaw.Preload.Commit "1" → 다 보면(또는 건너뛰면) 남겨서 게임 맵으로 넘어갑니다.
--   Macaw.Cinematic.Target → 미리 읽기가 실패했을 때 대신 여는 게임 맵입니다.
-- 무대: 교육실은 회의실 팩을 원점에, 서부 마을은 WesternDesertTown 중심부를 원래 좌표 그대로 잘라 둔 것입니다.
-- 대사·컷 표는 아래 Script입니다. Who(말하는 사람), Text(자막), Time(초), Shot(카메라), Action(행동), Card(화면 카드).

------------------------------------------------------------------ 대사
-- 엔딩: 마지막 라운드가 끝나면 GameMode가 Macaw.Ending = "Hunter"/"Hider"를 남기고 이 씬을 엽니다(뒤에서는 로비를 읽음).
local Names = {A = "이민규", B = "권동현", C = "김승범", D = "정상윤"}
local Credits, BannerTime = {"크래프톤 정글 테크랩 4기", "제작", "이민규 / 권동현 / 김승범 / 정상윤"}, 5
local Scenes = {}
Scenes.Intro = {
    Title = "코치님, 잠깐만요!", Chapter = "레퍼런스 체크하고 오겠습니다", TitleTime = 2.5, LineTime = 3.0,
    Names = Names,
    Lines = {
        {Who="교육생 A", Text="이번 주 과제 얼마나 진행했지?", Speaker="A", Voice="Intro_01_A", Shot="Desk"},
        {Who="교육생 B", Text="필수과제는 다 했는데 선택과제는 남았어.", Speaker="B", Voice="Intro_02_B", Shot="Desk", Time=3.4},
        {Who="교육생 A", Text="필수과제만 다 하면 되는 거 아니야?", Speaker="A", Voice="Intro_03_A", Shot="Close"},
        {Who="교육생 B", Text="근데 전 기수 선배들은 다 했대.", Speaker="B", Voice="Intro_04_B", Shot="Close"},
        {Text="GTA6 - 출시 카운트다운", Shot="Screen", Card="Countdown", Action="Alert", Time=3},
        {Text="GTA6 - 지금 플레이 가능", Shot="Wide", Card="Launch", Action="Alert", Time=1.8},
        {Who="교육생 B", Text="GTA6는 해야 되는데...", Speaker="B", Voice="Intro_05_B", Shot="Close"},
        {Who="교육생 A", Text="하면 하지.", Speaker="A", Voice="Intro_06_A", Shot="Close", Time=1.8},
        {Who="교육생 C", Text="코치님 오시면?", Speaker="C", Voice="Intro_07_C", Shot="Close", Time=2},
        {Who="교육생 D", Text="이번 주 과제 내용이 GTA6에 다 들어 있대.", Speaker="D", Voice="Intro_08_D", Shot="Desk", Time=3.4},
        {Who="교육생 A", Text="그러면 우리 잠깐 레퍼런스 체크하고 돌아올까?", Speaker="A", Voice="Intro_09_A", Shot="Wide", Time=3.6},
        {Who="교육생 B", Text="그래. 궁금해해야 된다니까.", Speaker="B", Voice="Intro_10_B", Shot="Close", Time=2.6},
        {Who="교육생 D", Text="어? 이거 왜 전체화면이 안 꺼져?", Speaker="D", Voice="Intro_Fullscreen_D", Shot="Desk", Action="Glitch", Time=3},
        {Who="교육생 C", Text="잠깐, 우리 손이 왜 이래?", Speaker="C", Voice="Intro_Hands_C", Shot="Hands", Action="Hands", Time=3},
        {Text="", Shot="EnterScreen", Action="Portal", Beat="Absorb", Time=2.4},
        {Text="레퍼런스 체크하고 오겠습니다.", Shot="Screen", Card="Note", Beat="Gone", Time=2.2},
        {Text="게임 속 서부 마을", Stage="West", Shot="Arrival", Action="Arrival", Beat="Arrival", Time=2.8},
        {Who="교육생 B", Text="여기는... 게임 안이잖아?", Speaker="B", Voice="Intro_InGame_B", Shot="Street", Action="InGame", Time=3},
        {Who="교육생 A", Text="이렇게 된 이상 본격적으로 놀자고.", Speaker="A", Voice="Intro_Play_A", Shot="Street", Action="Escape", Beat="Escape", Time=3},
        {Who="코치님 A", Text="레퍼런스 체크하고 오겠다고?", Stage="Lab", Speaker="CoachA", Voice="Intro_Reference_CoachA", Shot="Empty", Action="Inspect", Beat="Inspect", Time=3},
        {Text="위치 추적 완료", Shot="Screen", Card="Identity", Time=4.5},
        {Who="코치님 A", Text="취업하실 생각이 없으신 건가요?", Speaker="CoachA", Voice="Intro_12_CoachA", Shot="Coach", Time=3},
        {Who="코치님 B", Text="직접 데리러 가겠습니다. 걸리면 남은 기간은 주말 없이 코딩할 준비 하시길 바랍니다.", Speaker="CoachB", Voice="Intro_Enter_CoachB", Shot="Coach", Time=7},
        {Text="", Shot="EnterScreen", Action="Connect", Beat="Connect", Time=1.5},
        {Text="코치님 접속", Stage="West", Shot="Boots", Action="CoachArrival", Beat="CoachArrival", Time=2.4},
        {Who="교육생", Text="코치님 들어오셨다! 다들 NPC인 척해!", Speaker="A", Voice="Intro_Blend_A", Shot="Street", Action="Blend", Time=3.5},
        {Text="", Shot="Crane", Action="Blend", Time=2.6},
    },
    Goals = {"하이더: 군중에 섞여 코치님을 피하세요!", "헌터: 도망친 교육생을 찾아 테크랩으로 복귀시키세요!"}, GoalTime = 3,
}
-- 헌터(코치님) 승리: 주말에 교육실로 끌려와 코딩합니다.
Scenes.HunterWin = {
    Title = "코치님, 잠깐만요!", Chapter = "강제 로그아웃", TitleTime = 2.5, LineTime = 3.0, Stage = "West",
    Lines = {
        {Text="강제 로그아웃", Stage="West", Shot="Capture", Action="Logout", Beat="Logout", Time=3.5},
        {Text="토요일 오후 / 테크랩 교육실", Stage="Lab", Shot="Wide", Action="Respawn", Beat="Respawn", Time=2.8},
        {Who="교육생 A", Text="게임 속으로 도망쳐도 잡혀오다니.", Speaker="A", Voice="HunterWin_CaughtAgain_A", Shot="Desk", Time=3.2},
        {Who="교육생 A", Text="게임하고 싶다... GTA 하고 싶어... 증바람 하고 싶어...", Speaker="A", Voice="HunterWin_01_A", Shot="Desk", Action="Exhausted", Time=4.5},
        {Text="", Speaker="CoachA", Shot="CoachReveal", Action="Guard", Beat="Guard", Time=2},
        {Who="코치님 A", Text="AI에 잡아먹히면 안 됩니다. 열심히 공부하세요.", Speaker="CoachA", Voice="HunterWin_02_CoachA", Shot="Coach", Time=4},
        {Who="코치님 B", Text="게임은 취업하고 하시길 바랍니다.", Speaker="CoachB", Voice="HunterWin_03_CoachB", Shot="Coach", Time=2.4},
        {Text="타닥타닥...", Shot="Wide", Action="Typing", Time=2},
    },
    Banner = "강제 로그아웃",
}
-- 하이더(교육생) 승리: GTA 회사에 취업하는 꿈을 꾸다 교육실에서 깹니다.
Scenes.HiderWin = {
    Title = "코치님, 잠깐만요!", Chapter = "딱 한 판만 더", TitleTime = 2.5, LineTime = 3.0, Stage = "Studio",
    Lines = {
        {Text="GTA 개발 회사 / 첫 출근", Shot="Wide", Card="Studio", Action="Celebrate", Time=2.2},
        {Who="교육생 A", Text="우리가 GTA 만드는 회사에 취업할 줄은 꿈에도 몰랐어.", Speaker="A", Voice="HiderWin_01_A", Shot="Close", Time=4},
        {Who="교육생 B", Text="그러니까. 게임 좀 플레이해도 취업하는 데 문제가 없었던 거야.", Speaker="B", Voice="HiderWin_02_B", Shot="Close", Time=3.5},
        {Who="교육생 C", Text="취업 어렵다는 거 다 호들갑이었네. 역시 놀아도 된다니까!", Speaker="C", Voice="HiderWin_03_C", Shot="Close", Time=4.2},
        {Text="입사를 축하합니다!", Shot="Wide", Action="Celebrate", Time=3},
        {Text="", Speaker="A", Shot="DreamBlur", Action="Dream", Time=2},
        {Who="코치님 A", Text="지금 주무시는 건가요?", Stage="Lab", Speaker="CoachA", Voice="HiderWin_04_CoachA", Shot="Wake", Action="Wake", Time=2.8},
        {Who="코치님 B", Text="잠은 외출 사용하고 주무시길 바랍니다.", Speaker="CoachB", Voice="HiderWin_05_CoachB", Shot="Coach", Time=3.4},
        {Who="교육생 A", Text="게임에 들어간 것까지 꿈이었어?\n이럴 수가.", Speaker="A", Voice="HiderWin_Dream_A", Shot="Close", Action="Disbelief", Time=3.4},
        {Who="교육생 B", Text="이럴 수가.", Speaker="B", Voice="HiderWin_07_B", Shot="Close", Time=1.1},
        {Who="교육생 C", Text="이럴 수가.", Speaker="C", Voice="HiderWin_08_C", Shot="Close", Time=1.1},
        {Who="교육생 D", Text="이럴 수가.", Speaker="D", Voice="HiderWin_09_D", Shot="Close", Time=2.2},
    },
    Banner = "꿈에서도 레퍼런스 체크 중",
}
for _, Scene in pairs(Scenes) do
    Scene.Beats = {}
    for I, L in ipairs(Scene.Lines) do
        if L.Beat then Scene.Beats[L.Beat] = I end
        if L.Action == "Wake" or L.Action == "Disbelief" then Scene.Beats[L.Action] = I end
    end
end

local Script = Scenes.Intro -- BeginPlay에서 Macaw.Ending에 따라 고릅니다.
local Ending = false
local function Reached(Name, Index)
    local At = Script.Beats[Name]
    return At ~= nil and Index >= At
end
local function AtBeat(Name, Index) return Script.Beats[Name] == Index end


------------------------------------------------------------------ 무대 배치(m, 도)
-- 교육생은 회의실 작업대 의자에 앉습니다. Face는 바라보는 방향(0 = +X)입니다.
-- Seat는 의자 앉는 면(x, y, 바닥에서 높이 m)입니다. 둥근 의자 0.63, 사무용 의자 0.55(FBX에서 잰 값).
-- 앉는 애니메이션은 엉덩이가 기준점에서 벗어나므로, 엉덩이 뼈를 이 점(+HipLift)에 맞춰 놓습니다.
local Floor, HipLift = 0.2, 0.1
local Lab = {
    A = {At = {2.8, -4.05}, Seat = {2.80, -4.08, 0.63}, Face = -90, Model = "Ch38_nonPBR"},
    B = {At = {5.3, -4.05}, Seat = {5.28, -3.98, 0.55}, Face = -90, Model = "Ch02_nonPBR"},
    C = {At = {8.3, -4.05}, Seat = {8.35, -4.08, 0.63}, Face = -90, Model = "Ch08_nonPBR"},
    D = {At = {10.9, -4.1}, Seat = {10.93, -4.34, 0.55}, Face = -90, Model = "Ch20_nonPBR"},
    CoachA = {At = {8.0, -2.4}, Face = 180, Model = "Ch31_nonPBR"},
    CoachB = {At = {9.1, -1.85}, Face = 180, Model = "Ch17_nonPBR", Side = -1},
}
-- 네 명이 한 줄로 앉도록 A 자리에 모니터를, B와 D 사이에 책상 한 벌을 더 놓습니다.
local ExtraProps = {
    {"Meshes/ConferenceRoom/SM_Computer/SM_Computer.masset", {2.72, -4.8, 1.04}, 0},
    {"Meshes/ConferenceRoom/SM_Work_table/SM_Work_table.masset", {8.3, -4.87, 0.2}, 0},
    {"Meshes/ConferenceRoom/SM_Computer/SM_Computer.masset", {8.2, -4.8, 1.04}, 0},
    {"Meshes/ConferenceRoom/SM_round_chair/SM_round_chair.masset", {8.35, -4.08, 0.2}, 0},
}
local LabWide = {From = {0.98, -0.89, 2.14}, To = {7.5, -3.6, 0.9}}
local Screen = {From = {5.95, -3.45, 1.72}, To = {5.35, -4.8, 1.25}}
-- 서부 마을 거리(UE 카메라 25번 구도). 교육생은 Street에서 Run 방향으로 뛰고, 코치님은 반대편에서 걸어옵니다.
local West = {Street = {-212.5, 109.8}, Run = 148, Camera = {-207.8, 106.8, 3.6}}
-- 엔딩: 코치님은 교육생 뒤에 서서 모니터 쪽(-Y)을 봅니다. 하이더 엔딩의 꿈은 박물관(게임 회사, 교육실 +Y 40m)입니다.
local EndCoach = {At = {4.05, -1.6}, Face = -90}
local EndCoachB = {At = {5.45, -1.75}, Face = -100} -- 엔딩에서 코치님 A 옆(교육생 B 뒤)에 섭니다.
local Studio = {A = {-17.4, 34.0}, B = {-17.8, 34.9}, C = {-17.8, 35.9}, D = {-17.4, 36.8}, Face = 0, Floor = 0.02,
    Camera = {-12.9, 35.4, 1.8}, Look = {-17.6, 35.4, 1.1}}
local GuardAim = "Animations/Pistol/pistol idle.masset"
local GunMesh = "Meshes/RayGun/Ray Gun/Ray Gun.masset" -- PlayerController Settings.Gun과 같은 모델·회전·크기

------------------------------------------------------------------ 공용
local UnitZ = Vector.new(0, 0, 1)
local Gold = {0.86, 0.71, 0.40, 1}
local Cream = {0.97, 0.92, 0.82, 1}
local Dim = {0.72, 0.66, 0.56, 1}
local JungleGreen = {0.025, 0.79, 0.49, 1}

local function V(T, Z) return Vector.new(T[1], T[2], Z or T[3] or 0) end
local function Clamp(X, A, B) return math.max(A, math.min(B, X)) end
local function Smooth(T) T = Clamp(T, 0, 1); return T * T * (3 - 2 * T) end
local function Dir(Degrees) local R = math.rad(Degrees); return Vector.new(math.cos(R), math.sin(R), 0) end

local function Pose(Location, Yaw)
    local P = Transform.new()
    P.Location = Location
    P.Rotation = Quat.new(UnitZ, Yaw or 0)
    P.Scale = Vector.new(1, 1, 1)
    return P
end

local function LookRotation(From, Target)
    local D = Target - From
    return (Quat.new(UnitZ, math.atan2(D.y, D.x)) * Quat.new(Vector.new(0, 1, 0),
        -math.atan2(D.z, math.max(0.001, math.sqrt(D.x * D.x + D.y * D.y))))):Normalized()
end

-- 즉시 모드 HUD(Lobby.lua와 같은 방식): 이번 프레임에 부르지 않은 위젯은 숨깁니다.
local Widgets, Scale = {}, 1
local function Mark(Id) Widgets[Id] = Widgets[Id] or {}; Widgets[Id].Used = true; Widgets[Id].Shown = true end
local function EndHUD()
    for Id, W in pairs(Widgets) do
        if not W.Used and W.Shown then UI.SetVisible(Id, false); W.Shown = false end
        W.Used = false
    end
end
local function Scaled(O)
    for _, K in ipairs({"X", "Y", "Width", "Height", "Size"}) do if O[K] then O[K] = O[K] * Scale end end
    return O
end
local function Img(Id, Texture, O)
    Mark(Id); O.Width = O.Width or 64; O.Height = O.Height or 64
    UI.SetImage(Id, Texture and ("UI/" .. Texture .. ".png") or "", Scaled(O))
end
local function Txt(Id, Value, O)
    if not Value or Value == "" then return end
    Mark(Id); O.Size = O.Size or 24; O.Width = O.Width or 600; O.Height = O.Height or O.Size * 1.6
    UI.SetText(Id, Value, Scaled(O))
end

local function Cue(Name, Count)
    if Audio and Audio.PlaySound then pcall(Audio.PlaySound, string.format("Audio/UI/%s_%02d.wav", Name, math.random(Count or 2)), {Volume = 0.6}) end
end

local function Session(Key) return World.GetSessionValue and World.GetSessionValue(Key) end

------------------------------------------------------------------ 상태
local Clock, Length = 0, 0
local Cast, Camera, CameraComponent = {}, nil, nil
local LastCut, Committed, FallbackOpened = nil, false, false
local Network = false
local Gun, Confetti = nil, {}
local CreditPlayer, CreditStart = nil, nil -- 엔딩 크레딧(엔딩에서만)과 그 시작 시각

-- 마지막 장(인트로는 목표 안내, 엔딩은 제목·제작진)의 길이입니다.
-- 대사 음성(Content/Audio/Voice/VO_<이름>.wav)의 길이(초)입니다. 음성이 자막 시간보다 길면 그 줄을 늘립니다.
local VoiceLength = {
    Intro_01_A = 2.35,
    Intro_02_B = 3.2,
    Intro_03_A = 2.65,
    Intro_04_B = 2.3,
    Intro_05_B = 2.05,
    Intro_06_A = 1.3,
    Intro_07_C = 1.25,
    Intro_08_D = 3.15,
    Intro_09_A = 3.4,
    Intro_10_B = 2.15,
    Intro_Fullscreen_D = 2.25,
    Intro_Hands_C = 2.15,
    Intro_InGame_B = 1.8,
    Intro_Play_A = 3.2,
    Intro_Reference_CoachA = 2.8,
    Intro_12_CoachA = 3.0,
    Intro_Enter_CoachB = 5.1,
    Intro_Blend_A = 3.45,
    HunterWin_CaughtAgain_A = 2.85,
    HunterWin_01_A = 5.95,
    HunterWin_02_CoachA = 4.45,
    HunterWin_03_CoachB = 2.0,
    HiderWin_01_A = 4.35,
    HiderWin_02_B = 4.0,
    HiderWin_03_C = 4.45,
    HiderWin_04_CoachA = 2.3,
    HiderWin_05_CoachB = 2.55,
    HiderWin_Dream_A = 3.75,
    HiderWin_07_B = 1.55,
    HiderWin_08_C = 1.45,
    HiderWin_09_D = 1.0,
}
local VoiceTail = 0.4 -- 음성이 끝나고 다음 줄까지 쉬는 시간

local function LineLength(L)
    local Voice = L.Voice and VoiceLength[L.Voice]
    return math.max(L.Time or Script.LineTime, Voice and Voice + VoiceTail or 0)
end

local function TailTime() return Script.Goals and Script.GoalTime or BannerTime end

local function Total()
    local T = Script.TitleTime
    for _, L in ipairs(Script.Lines) do T = T + LineLength(L) end
    return T + TailTime()
end

-- 지금 시각의 대사 줄, 번호, 줄 안 진행률(0~1), 무대를 돌려줍니다.
local function Sample(At)
    At = At - Script.TitleTime
    local Place = Script.Stage or "Lab"
    if At < 0 then return nil, 0, 0, Place end
    for I, L in ipairs(Script.Lines) do
        Place = L.Stage or Place
        local D = LineLength(L)
        if At < D then return L, I, At / D, Place end
        At = At - D
    end
    return nil, #Script.Lines + 1, Clamp(At / TailTime(), 0, 1), Place
end

------------------------------------------------------------------ 배우
-- 모델마다 다른 Mixamo 뼈 이름 앞부분(mixamorig:, mixamorig5: 등)을 한 번 찾아 두고 부위 이름을 붙여 씁니다.
local function Bone(Person, Part)
    if Person.BonePrefix == nil then
        for Index = -1, 9 do
            local Prefix = Index < 0 and "" or ("mixamorig" .. (Index == 0 and "" or Index) .. ":")
            if Person.Mesh:GetBoneWorldTransform(Prefix .. "Hips") then Person.BonePrefix = Prefix; break end
        end
        if Person.BonePrefix == nil then return nil end -- 메시를 아직 읽는 중이면 다음에 다시 찾습니다.
    end
    return Person.Mesh:GetBoneWorldTransform(Person.BonePrefix .. Part)
end

local function Head(Person)
    local H = Bone(Person, "Head")
    if H then return H.Location + UnitZ * 0.08 end
    return Person.Actor:GetActorLocation() + UnitZ * (Person.Seated and 1.2 or 1.65)
end

local function Play(Person, Animation)
    if Person and Person.Mesh and Person.Animation ~= Animation then
        local Path = Animation:find("/", 1, true) and Animation or ("Animations/Mixamo/" .. Animation .. ".masset")
        if Animation == "Walking" then Path = "Animations/ActionAdventure/walking.masset" end
        if Animation == "Running" then Path = "Animations/ActionAdventure/running.masset" end
        if Person.Mesh.BeginAnimationBlend then Person.Mesh:BeginAnimationBlend(0.18) end
        Person.Mesh:PlayAnimation(Path, true, 1)
        Person.Animation = Animation
    end
end

local function Place(Person, Location, Face)
    Person.Face = Face
    Person.Actor:SetActorTransform(Pose(Location, math.rad(Face - 90)))
end

-- 엉덩이 뼈가 의자 앉는 면 위에 오도록 배우를 놓습니다(애니메이션마다 엉덩이 위치가 달라도 맞음).
local function Sit(Person, Spot)
    local Seat = Spot.Seat
    local Target = Vector.new(Seat[1], Seat[2], Floor + Seat[3] + HipLift)
    local Hips = Bone(Person, "Hips")
    local Offset = Hips and (Hips.Location - Person.Actor:GetActorLocation()) or Vector.new(0, 0, 0.5)
    Place(Person, Target - Offset, Spot.Face)
end

local function Hide(Person) Person.Actor:SetActorTransform(Pose(Vector.new(0, 0, -1000), 0)) end

local function Ground(X, Y, Z)
    local Hit = World.GroundPoint and World.GroundPoint(Vector.new(X, Y, Z or 30))
    return Hit or Vector.new(X, Y, Z or 2.3)
end

local function Build()
    if World.PreloadAnimation then
        World.PreloadAnimation(GuardAim)
        World.PreloadAnimation("Animations/ActionAdventure/walking.masset")
        World.PreloadAnimation("Animations/ActionAdventure/running.masset")
    end
    for _, Name in ipairs({"Typing", "Sitting Talking", "Gaming", "Cheering While Sitting", "Standing Idle", "Running",
        "Walking", "Talking", "Clapping", "Pointing Gesture", "Inspecting", "Texting While Standing",
        "Sitting Dazed", "Standing Aim Idle 01", "Cheering", "Sitting Disbelief"}) do
        if World.PreloadAnimation then World.PreloadAnimation("Animations/Mixamo/" .. Name .. ".masset") end
    end
    for _, P in ipairs(ExtraProps) do
        if World.SpawnStaticMesh then World.SpawnStaticMesh("Cine_Prop_" .. _, P[1], Pose(V(P[2]), math.rad(P[3])), false) end
    end
    for ID, Spot in pairs(Lab) do
        local Path = "Characters/" .. Spot.Model .. "/" .. Spot.Model
        local A = World.SpawnSkeletalMesh and World.SpawnSkeletalMesh("Cine_" .. ID, Path .. ".masset", Path .. "_Skeleton.masset", Pose(Vector.new(0, 0, -1000), 0))
        if A then Cast[ID] = {Actor = A, Mesh = A:GetComponentByClass("USkeletalMeshComponent"), ID = ID, Coach = ID:find("Coach") ~= nil} end
    end
    -- 서부 마을 지면 높이는 처음에 한 번 구해 둡니다.
    local Run = Dir(West.Run)
    local Side = Vector.new(-Run.y, Run.x, 0)
    West.Lanes = {}
    for I, ID in ipairs({"A", "B", "C", "D"}) do
        local Lateral = (I - 2.5) * 0.9
        local Behind = (I % 2) * 0.8
        West.Lanes[ID] = V(West.Street, 0) + Side * Lateral - Run * Behind
    end
    West.RunDir, West.Side = Run, Side
    -- 헌터 엔딩에서 코치님이 드는 총(무기 기능 없는 소품)입니다.
    if Ending and World.SpawnStaticMesh then Gun = World.SpawnStaticMesh("Cine_GuardGun", GunMesh, Pose(Vector.new(0, 0, -1000), 0), false) end
end

local function UpdateGun(Show)
    if not Gun then return end
    local Coach = Cast.CoachA
    local Hand = Show and Coach and Bone(Coach, "RightHand")
    if not Hand then Gun:SetActorTransform(Pose(Vector.new(0, 0, -1000), 0)); return end
    local P = Transform.new()
    P.Location = Hand.Location
    -- The pistol pose bends the elbow; forearm direction is not the barrel direction.
    -- Match the gameplay pistol's forward-facing model correction at the right-hand grip.
    P.Rotation = (Quat.new(UnitZ, math.rad(Coach.Face or 0)) * Quat.new(UnitZ, math.pi / 2)):Normalized()
    P.Scale = Vector.new(0.08, 0.08, 0.08)
    Gun:SetActorTransform(P)
end

local function Celebrate()
    Cue("UI_Quest_Complete", 3)
    if not World.SpawnParticleSystem then return end
    for I = -1, 1 do
        local A = World.SpawnParticleSystem("Cine_Confetti" .. (#Confetti + 1), "Particles/CinematicConfetti.masset",
            Pose(V(Studio.Look, 2.6) + Vector.new(1.2, I * 1.6, 0), 0), true)
        if A then table.insert(Confetti, A) end
    end
end

local function StopConfetti()
    for _, A in ipairs(Confetti) do
        local M = A:IsValid() and A:GetComponentByClass("UParticleSystemComponent")
        if M and M.DeactivateSystem then M:DeactivateSystem() end
    end
    Confetti = {}
end

-- 엔딩 컷이 바뀔 때 애니메이션을 고릅니다.
local TransferFx = {}
local function ClearTransfers()
    for _, Fx in pairs(TransferFx) do
        if Fx:IsValid() then World.DestroyActor(Fx) end
    end
    TransferFx = {}
end

local function BeginTransfer(Line, Where, Index)
    ClearTransfers()
    local Action = Line and Line.Action
    if Action ~= "Hands" and Action ~= "Portal" and Action ~= "Logout" and Action ~= "Respawn" then return end
    if not World.SpawnParticleSystem then return end
    for _, ID in ipairs({"A", "B", "C", "D"}) do
        if Action ~= "Hands" or ID == "C" then
            local At = Where == "West" and Ground(West.Lanes[ID].x + West.RunDir.x * 4.5, West.Lanes[ID].y + West.RunDir.y * 4.5)
                or V(Lab[ID].At, Floor)
            local Fx = World.SpawnParticleSystem("Cine_Transfer_" .. Index .. "_" .. ID,
                "Particles/CinematicTransfer.masset", Pose(At + UnitZ, 0), true)
            if Fx then TransferFx[ID] = Fx end
        end
    end
end

local function UpdateTransfers(Line)
    for ID, Fx in pairs(TransferFx) do
        local Person = Cast[ID]
        if Person and Fx:IsValid() then
            local Hand = Line and Line.Action == "Hands" and Bone(Person, "RightHand")
            local At = Hand and Hand.Location or Person.Actor:GetActorLocation() + UnitZ
            if At.z > -100 then Fx:SetActorTransform(Pose(At, 0)) end
        end
    end
end

local function EnterEnding(Line, Index, Where)
    local Action = Line and Line.Action
    local Hunter = Script == Scenes.HunterWin
    for ID, P in pairs(Cast) do
        local Talking = Line and Line.Speaker == ID
        if P.Coach then
            Play(P, ID == "CoachA" and Hunter and Reached("Guard", Index) and GuardAim or Talking and "Pointing Gesture" or "Standing Idle")
        elseif Where == "West" then
            Play(P, "Standing Idle")
        elseif Where == "Studio" then
            Play(P, (Action == "Celebrate" or Index == 0) and "Cheering" or Talking and "Talking" or Action == "Dream" and "Standing Idle"
                or ({A = "Standing Idle", B = "Clapping", C = "Standing Idle", D = "Clapping"})[ID])
        elseif Hunter then
            Play(P, Action == "Exhausted" and ID == "A" and "Sitting Dazed" or "Typing")
        else
            Play(P, Reached("Disbelief", Index) and "Sitting Disbelief" or "Sitting Dazed")
        end
    end
    if Action == "Celebrate" then Celebrate() end
    if Where ~= "Studio" then StopConfetti() end
    if Action == "Guard" or Action == "Wake" or Action == "Logout" then Cue("UI_Quest_Update", 3) end
end

-- 컷이 바뀔 때만 애니메이션을 고릅니다.
local MusicVolume, DuckedVolume = 0.14, 0.05
local VoiceHandle = nil

local function StopVoice()
    if VoiceHandle and Audio and Audio.StopSound then pcall(Audio.StopSound, VoiceHandle) end
    VoiceHandle = nil
    if Audio and Audio.SetMusicVolume then pcall(Audio.SetMusicVolume, MusicVolume) end
end

local function SpeakLine(Line)
    StopVoice()
    if not (Line and Line.Voice and not Line.VoicePending and Audio and Audio.PlaySound) then return end
    local Ok, Handle = pcall(Audio.PlaySound, "Audio/Voice/VO_" .. Line.Voice .. ".wav", {Volume = 1.0})
    VoiceHandle = Ok and Handle or nil
    if VoiceHandle and Audio.SetMusicVolume then pcall(Audio.SetMusicVolume, DuckedVolume) end
end

-- 대사가 끝나면 음악을 원래 크기로 돌립니다.
local function UpdateVoice()
    if not VoiceHandle then return end
    local Ok, Playing = pcall(Audio.IsSoundPlaying, VoiceHandle)
    if Ok and Playing then return end
    VoiceHandle = nil
    if Audio.SetMusicVolume then pcall(Audio.SetMusicVolume, MusicVolume) end
end

local function Enter(Line, Index, Where)
    if LastCut == Index then return end
    LastCut = Index
    BeginTransfer(Line, Where, Index)
    SpeakLine(Line)
    if Ending then EnterEnding(Line, Index, Where); return end
    local Action = Line and Line.Action
    for ID, P in pairs(Cast) do
        if P.Coach then
            Play(P, Where == "West" and (Action == "CoachArrival" and "Walking" or "Standing Idle") or (Line and Line.Speaker == ID) and "Pointing Gesture" or "Standing Idle")
        elseif Where == "West" then
            Play(P, Action == "Escape" and "Running" or Action == "CoachArrival" and "Standing Idle"
                or ({A = "Texting While Standing", B = "Talking", C = "Clapping", D = "Standing Idle"})[ID])
        else
            local Talking = Line and Line.Speaker == ID
            local Playing = Index >= 6 and not Reached("Absorb", Index)
            Play(P, Action == "Hands" and ID == "C" and "Inspecting" or Action == "Portal" and "Standing Idle" or Talking and "Sitting Talking" or Action == "Alert" and "Cheering While Sitting" or Playing and "Gaming" or "Typing")
        end
    end
    if Action == "Alert" or Action == "CoachArrival" then Cue("UI_Quest_Update", 3) end
    if Action == "Portal" or Action == "Connect" then Cue("UI_Quest_Accept", 3) end
end

local function ActEnding(Line, Index, T, Where)
    local Hunter = Script == Scenes.HunterWin
    for ID, P in pairs(Cast) do
        if P.Coach then
            P.Seated = false
            if ID == "CoachA" and Where == "Lab" and (not Hunter or Reached("Guard", Index)) then
                -- 헌터 엔딩: 교육생 뒤로 다가와 섭니다.
                local Walk = Hunter and AtBeat("Guard", Index) and (1 - Smooth(T * 1.4)) * 1.2 or 0
                Place(P, V(EndCoach.At, Floor) + Vector.new(0, Walk, 0), EndCoach.Face)
            elseif ID == "CoachB" and Where == "Lab" and (Hunter and Reached("Guard", Index) or not Hunter and Reached("Wake", Index)) then
                -- 코치님 B는 자기 대사 직전에 들어와 옆에 섭니다.
                local Walk = (Hunter and AtBeat("Guard", Index) or not Hunter and AtBeat("Wake", Index)) and (1 - Smooth(T * 1.4)) * 1.2 or 0
                Place(P, V(EndCoachB.At, Floor) + Vector.new(Walk, 0, 0), EndCoachB.Face)
            else
                Hide(P)
            end
        elseif Where == "West" then
            P.Seated = false
            local At = West.Lanes[ID] + West.RunDir * 4.5
            Place(P, Ground(At.x, At.y), West.Run + 180)
            local Order = ({A=1,B=2,C=3,D=4})[ID]
            if Line and Line.Action == "Logout" and T > 0.30 + Order * 0.12 then Hide(P) end
        elseif Where == "Studio" then
            P.Seated = false
            local Turn = ({A = 15, B = 5, C = -5, D = -15})[ID]
            Place(P, V(Studio[ID], Studio.Floor), Studio.Face + Turn)
        else
            P.Seated = true
            Sit(P, Lab[ID])
            if Line and Line.Action == "Respawn" and T < (({A=1,B=2,C=3,D=4})[ID] * 0.1) then Hide(P) end
        end
    end
    UpdateGun(Hunter and Reached("Guard", Index))
end

local function Act(Line, Index, T, Where)
    Enter(Line, Index, Where)
    if Ending then ActEnding(Line, Index, T, Where); return end
    local Escaped = Reached("Absorb", Index)
    for ID, P in pairs(Cast) do
        local Spot = Lab[ID]
        if Where == "Lab" then
            P.Seated = not P.Coach
            if P.Coach then
                if Reached("Inspect", Index) then
                    -- 코치님은 문 쪽에서 빈자리로 들어섭니다.
                    local Walk = AtBeat("Inspect", Index) and (1 - Smooth(T * 1.6)) * 1.5 or 0
                    Place(P, V(Spot.At, Floor) + Vector.new(Walk, 0, 0), Spot.Face)
                else
                    Hide(P)
                end
            elseif AtBeat("Absorb", Index) then
                P.Seated = false
                Place(P, V(Spot.At, Floor) + UnitZ * (Smooth(T) * 1.2), Spot.Face)
                if T > 0.24 + (({A=1,B=2,C=3,D=4})[ID] or 1) * 0.08 then Hide(P) end
            elseif Escaped then
                Hide(P)
            elseif Line and Line.Action == "Hands" and ID == "C" then
                P.Seated = false
                Place(P, V(Spot.At, Floor), Spot.Face)
            else
                Sit(P, Spot)
            end
        else
            P.Seated = false
            local Run, Face = West.RunDir, West.Run
            if P.Coach then
                if Reached("CoachArrival", Index) then
                    local Approach = (AtBeat("CoachArrival", Index) and T or 1) * 1.6
                    local At = V(West.Street, 0) + Run * (11 - Approach) + West.Side * (ID == "CoachB" and 1.2 or 0)
                    Place(P, Ground(At.x, At.y), Face + 180)
                    -- Arrival is a short approach; do not walk in place during the next dialogue.
                    Play(P, AtBeat("CoachArrival", Index) and T < 0.95 and "Walking" or "Standing Idle")
                else
                    Hide(P)
                end
            else
                local Lane = West.Lanes[ID]
                local Ahead = AtBeat("Escape", Index) and (T * 4.5) or Reached("Escape", Index) and 4.5 or 0
                local At = Lane + Run * Ahead
                Place(P, Ground(At.x, At.y), Line and Line.Action == "Escape" and Face or Face + 180 + (ID == "B" and 30 or ID == "C" and -25 or 0))
            end
        end
    end
end

------------------------------------------------------------------ 카메라
local function Shot(Line, Index, T, Where)
    local S = Smooth(T)
    local Name = Line and Line.Shot or (Index == 0 and "Title" or Ending and "Wide" or "Crane")
    local Person = Line and Cast[Line.Speaker or ""]
    local From, To, FStop = nil, nil, 8
    local Focus = nil
    if Where == "Studio" then
        From, To = V(Studio.Camera) + Vector.new(-0.8 * S, 0, -0.1 * S), V(Studio.Look)
        if Person and (Name == "Close" or Name == "DreamBlur") then
            local H = Head(Person)
            local F = Dir(Person.Face or 0)
            From = H + F * (1.0 - 0.15 * S) + Vector.new(-F.y, F.x, 0) * 0.4 + UnitZ * 0.03
            To, FStop = H, 2.8
            if Name == "DreamBlur" then
                -- 초점이 눈앞으로 당겨지며 흐려집니다(꿈에서 깸).
                FStop, Focus = 4 - S * 3.3, 0.25 + (1 - S) * 0.8
            end
        end
    elseif Where == "Lab" and Name == "Wake" then
        -- A의 눈높이에서 뒤에 선 코치님을 올려다보며 초점이 맞습니다.
        local A, Coach = Cast.A, Cast.CoachA
        local H = A and Head(A) or V(Lab.A.At, 1.3)
        To = Coach and Head(Coach) or V(EndCoach.At, 1.7)
        From = H + (To - H):Normalized() * 0.35 + UnitZ * 0.05
        FStop, Focus = 0.7 + S * 3.3, 0.25 + S * (To - From):Length()
    elseif Where == "Lab" then
        From, To = V(LabWide.From), V(LabWide.To)
        if Name == "Title" or Name == "Wide" or Name == "Empty" then
            From = From + Vector.new(0.5, -0.35, -0.1) * S
            if Name == "Empty" then To = V(Lab.B.At, 0.9) end
        elseif Name == "Screen" or Name == "EnterScreen" then
            From, To = V(Screen.From) + Vector.new(0, -0.35 * S, -0.05 * S), V(Screen.To)
            FStop = 4
            if Name == "EnterScreen" then From = From + (To - From) * (0.88 * S); FStop = 8 end
        elseif Person then
            To = nil
            local H = Head(Person)
            local F = Dir(Person.Face or 0)
            local R = Vector.new(-F.y, F.x, 0) * ((Lab[Person.ID] or {}).Side or 1)
            if Name == "Hands" then
                local Hand = Bone(Person, "RightHand")
                To = Hand and Hand.Location or H - UnitZ * 0.45
                From = To + F * 0.85 + R * 0.65 + UnitZ * 0.2
                FStop = 5
            elseif Name == "Desk" then
                -- 어깨 너머로 모니터와 옆얼굴을 같이 잡습니다(앞쪽은 기둥·모니터에 막힙니다).
                From = H - F * (0.95 + 0.15 * S) + R * 1.05 + UnitZ * 0.45
                To = H + F * 0.6 - UnitZ * 0.15
            elseif Name == "Coach" then
                From = H + F * (1.9 - 0.3 * S) + R * 0.55 + UnitZ * -0.05
            elseif Name == "CoachReveal" then
                -- 낮은 곳에서 총을 든 코치님을 올려다봅니다.
                From = H + F * 2.2 + R * 0.35 + UnitZ * (-0.75 + S * 0.55)
            else
                From = H + F * (1.0 - 0.15 * S) + R * 0.4 + UnitZ * 0.03
            end
            To, FStop = To or H, 2.8
        end
    else
        local Run, Side = West.RunDir, West.Side
        local Center = V(West.Street, 0)
        local Group = Ground(Center.x, Center.y) + Run * (AtBeat("Escape", Index) and T * 4.5 or Reached("Escape", Index) and 4.5 or 0) + UnitZ * 1.1
        if Name == "Capture" then
            Group = Ground(Center.x, Center.y) + Run * 4.5 + UnitZ * 1.1
            From, To = Group - Run * 5 + Side * 3.5 + UnitZ * 0.8, Group
        elseif Name == "Arrival" then
            From = V(West.Camera) + Run * (S * 3.5) + Side * 1.2 + UnitZ * (1.2 - S * 0.6)
            To = Group
        elseif Name == "Boots" then
            local Coach = Cast.CoachA
            local Feet = Coach and Coach.Actor:GetActorLocation() or Group
            To = Feet + UnitZ * (0.25 + S * 1.35)
            From = Feet - Run * 2.4 + Side * 0.9 + UnitZ * (0.35 + S * 0.25)
            FStop = 2.8
        elseif Name == "Street" then
            From = Group - Run * 4.5 + Side * 2.5 + UnitZ * 0.6
            To = Group
        else
            -- 거리 뒤로 물러나며 마을이 보이게 올라갑니다(너무 높으면 잘라 온 지형 끝이 보입니다).
            local Start = Group - Run * 4.5 + Side * 2.5 + UnitZ * 0.6
            local Finish = Group - Run * 11 + Side * 3 + UnitZ * 7
            From = Start + (Finish - Start) * S
            To = Group + Run * (10 * S) + UnitZ * (-0.6 * S)
        end
    end
    Camera:SetActorTransform(Pose(From, 0))
    local P = Camera:GetActorTransform()
    P.Rotation = LookRotation(From, To)
    Camera:SetActorTransform(P)
    if CameraComponent and CameraComponent.GetDepthOfFieldSettings then
        local D = CameraComponent:GetDepthOfFieldSettings()
        if D then
            D.Enabled = true; D.NearBlur = true; D.FarBlur = true; D.MaxBlurRadius = 14
            D.FStop = FStop; D.FocalDistance = Focus or (To - From):Length()
            CameraComponent:SetDepthOfFieldSettings(D)
        end
    end
end

------------------------------------------------------------------ 화면 글자
local function Brand(Id, Y, Z, Small)
    local W = Small and 230 or 300
    local LabW = Small and 350 or 440
    Img(Id .. "Jungle", "Cinematics/JungleWordmark", {X = Small and -205 or -255, Y = Y, Width = W, Height = W * 94 / 280, Z = Z})
    Img(Id .. "Lab", "Cinematics/GameTechLab", {X = Small and 145 or 220, Y = Y, Width = LabW, Height = LabW * 114 / 562, Z = Z})
end

local function DrawCard(Line, T)
    local Identity = Line.Card == "Identity"
    Img("CineDisplayFrame", nil, {Width = 1208, Height = Identity and 748 or 408, Y = -30, Z = 62, Color = JungleGreen})
    Img("CineDisplay", nil, {Width = 1200, Height = Identity and 740 or 400, Y = -30, Z = 63, Color = {0.015, 0.025, 0.035, 0.97}})
    if Identity then
        Img("CineIdentitySymbol", "Cinematics/JungleSymbol", {X = -365, Y = -290, Width = 96, Height = 96 * 865 / 884, Z = 64})
        Img("CineIdentityLab", "Cinematics/GameTechLab", {X = 60, Y = -290, Width = 510, Height = 510 * 114 / 562, Z = 64})
        Txt("CineSchool", "크래프톤 정글 테크랩 4기", {Y = -185, Width = 1100, Size = 36, Color = Cream, Z = 64})
        Txt("CineMadeBy", "제작", {Y = -132, Width = 1000, Size = 24, Color = JungleGreen, Z = 64})
        for I, ID in ipairs({"A", "B", "C", "D"}) do
            local Name = T > (I * 0.13) and Names[ID] or "교육생 " .. ID
            Txt("CineMember" .. I, Name .. "  - 접속 중", {Y = -65 + (I - 1) * 62, Width = 1000, Size = 32, Color = Cream, Z = 64})
        end
        Txt("CineTracked", "위치 추적 완료 / 게임 속 서부 마을", {Y = 235, Width = 1100, Size = 25, Color = JungleGreen, Z = 64})
        return
    end
    Img("CineTerminalSymbol", "Cinematics/JungleSymbol", {X = -510, Y = -170, Width = 40, Height = 40 * 865 / 884, Z = 64})
    Txt("CineTerminalLabel", Line.Card == "Note" and "TECH LAB / REFERENCE CHECK" or "JUNGLE / GAME TECH LAB",
        {X = -150, Y = -170, Width = 650, Size = 19, Color = JungleGreen, Z = 64})
    local Card = Line.Card == "Countdown" and ("GTA6\n출시까지 00:0" .. math.max(1, 3 - math.floor(T * 3)))
        or Line.Card == "Launch" and "GTA6\n지금 플레이 가능" or Line.Card == "Weekend" and "토요일 14:00\n강제 로그아웃"
        or Line.Card == "Studio" and "GTA 개발 회사\n입사를 축하합니다!" or "레퍼런스 체크하고 오겠습니다.\n- 교육생 일동 -"
    Txt("CineCard", Card, {Y = -30, Width = 1150, Height = 280, Size = 46, Color = Gold, Z = 64})
end

local function DrawWait()
    local Progress = tonumber(Session("Macaw.Preload.Progress") or "0") or 0
    Img("CineWaitDim", nil, {Stretch = true, Z = 76, Color = {0.01, 0.025, 0.025, 0.55}})
    Txt("CineWait", Ending and "로비를 불러오는 중이에요."
        or Network and "게임 맵을 불러오는 중이에요. 다른 플레이어를 기다려요." or "게임 맵을 불러오는 중이에요.",
        {Y = 120, Width = 1400, Size = 30, Color = Cream, Z = 77})
    Img("CineWaitBack", nil, {Y = 175, Width = 600, Height = 8, Z = 77, Color = {1, 1, 1, 0.15}})
    Img("CineWaitBar", nil, {Y = 175, X = -300 + 300 * Progress, Width = 600 * Progress, Height = 8, Z = 78, Color = JungleGreen})
end

local function Draw(Line, Index, T, Where, Waiting)
    Img("CineTop", nil, {AnchorY = 0, Y = 0, AlignY = 0, Width = 4000, Height = 100, Z = 60, Color = {0, 0, 0, 1}})
    Img("CineBottom", nil, {AnchorY = 1, Y = 0, AlignY = 1, Width = 4000, Height = 150, Z = 60, Color = {0, 0, 0, 1}})
    Img("CineBrandCorner", "Cinematics/JungleSymbol", {AnchorX = 0, AlignX = 0, X = 38, AnchorY = 0, Y = 48, Width = 54, Height = 54 * 865 / 884, Z = 62})
    Img("CineBrandRule", nil, {AnchorY = 0, Y = 99, Width = 4000, Height = 3, Z = 61, Color = JungleGreen})
    Txt("CineLocation", Where == "West" and "게임 속 서부 마을 / 접속 중" or Where == "Studio" and "GTA 개발 회사 / 첫 출근"
        or "크래프톤 정글 테크랩 4기 / 교육실",
        {AnchorY = 0, Y = 48, Width = 1500, Size = 24, Color = Gold, Z = 62})
    if Clock < Script.TitleTime then
        local Fade = Clock > Script.TitleTime - 0.5 and (Script.TitleTime - Clock) / 0.5 or 1
        Img("CineDim", nil, {Stretch = true, Z = 59, Color = {0.01, 0.025, 0.025, 0.92 * Fade + 0.08}})
        local Reveal = Smooth(Clock / 1.5)
        Brand("CineOpening", -210 + (1 - Reveal) * 18, 62, false)
        Img("CineOpeningRule", nil, {Y = -95, Width = 780 * Reveal, Height = 3, Z = 62, Color = JungleGreen})
        Txt("CineTitle", Script.Title, {Y = -10, Width = 1400, Size = 60, Color = Cream, Z = 62})
        Txt("CineChapter", Script.Chapter, {Y = 75, Width = 1400, Size = 32, Color = JungleGreen, Z = 62})
        Txt("CineOpeningSchool", "크래프톤 정글 테크랩 4기", {Y = 155, Width = 1400, Size = 25, Color = Cream, Z = 62})
    elseif Line then
        Txt("CineWho", Line.Who or "", {AnchorY = 1, Y = -112, Width = 1200, Size = 24, Color = Gold, Z = 62})
        local Text = Line.Text
        if #Text > 110 then
            local Cut = Text:find(" ", math.floor(#Text * 0.47))
            if Cut then Text = Text:sub(1, Cut - 1) .. "\n" .. Text:sub(Cut + 1) end
        end
        Txt("CineLine", Text, {AnchorY = 1, Y = -63, Width = 1500, Height = 90, Size = 30, Color = Line.Who and Cream or Dim, Z = 62})
        if Line.Card then DrawCard(Line, T) end
        if Line.Action == "Portal" or Line.Action == "Connect" or Line.Action == "Logout" then
            Img("CineFlash", nil, {Stretch = true, Z = 65, Color = {0.95, 1, 1, Smooth(T) * 1.0}})
            Img("CinePortalSymbol", "Cinematics/JungleSymbol", {Width = 160 + T * 100, Height = (160 + T * 100) * 865 / 884, Y = -20, Z = 66, Color = {1, 1, 1, T * T}})
        elseif Line.Shot == "DreamBlur" then
            Img("CineFlash", nil, {Stretch = true, Z = 65, Color = {0.75, 0.85, 1, T * T * 0.55}})
        elseif (AtBeat("Arrival", Index) or AtBeat("CoachArrival", Index) or (Line and Line.Action == "Respawn")) and T < 0.3 then
            Img("CineFlash", nil, {Stretch = true, Z = 65, Color = {0.95, 1, 1, (1 - T / 0.3)}})
        end
    elseif Script.Goals then
        for I, Goal in ipairs(Script.Goals) do
            Txt("CineGoal" .. I, Goal, {Y = -40 + (I - 1) * 70, Width = 1550, Size = 38, Color = I == 1 and Gold or Cream, Z = 62})
        end
    else
        -- 엔딩 마지막 장: 제목과 제작진.
        Img("CineDim", nil, {Stretch = true, Z = 59, Color = {0.01, 0.025, 0.025, 0.88 * Smooth(T * 3)}})
        Brand("CineEnding", -230, 62, true)
        Img("CineEndingRule", nil, {Y = -155, Width = 760, Height = 3, Z = 62, Color = JungleGreen})
        Txt("CineBanner", Script.Banner, {Y = -80, Width = 1400, Size = 48, Color = Cream, Z = 62})
        -- 제작진과 감사 인사는 이어지는 엔딩 크레딧에서 크게 보여 줍니다.
        if not CreditStart then
            for I, Credit in ipairs(Credits) do
                Txt("CineCredit" .. I, Credit, {Y = 30 + (I - 1) * 52, Width = 1450, Size = I == 1 and 32 or 28, Color = I == 2 and JungleGreen or Cream, Z = 62})
            end
            Txt("CineThanks", "플레이해 주셔서 감사합니다!", {Y = 245, Width = 1400, Size = 23, Color = JungleGreen, Z = 62})
        end
    end
    if Waiting then DrawWait() end
    Txt("CineSkip", "Enter / Space / Esc 건너뛰기", {AnchorX = 1, AnchorY = 0, X = -220, Y = 48, Width = 420, Size = 18, Color = Dim, Z = 62})
end

------------------------------------------------------------------ 엔딩 크레딧
-- 엔딩(헌터·하이더 공통)의 제목·배너 뒤에 약 27초 이어집니다.
--   암전 → 빨라지는 몽타주 → 팀원 4명 소개(이름이 총소리와 함께 박힘) → 러시 → 금속 로고 "JUNGLE TECHLAB" → 감사 인사
-- 새 이미지 없이 실시간 카메라 컷과 글자·색 상자로 그립니다. 건너뛰기: 엔딩 중이면 크레딧으로, 크레딧 중이면 끝으로.
local EndCredits = (function()
    local Credits = {}

    -- 순서는 임의로 정했습니다. Shot은 아래 BuildCreditShots가 만드는 카메라 이름입니다.
    Credits.Members = {
        {Name = "이민규", Role = "게임 로직", English = "GAME LOGIC", Shot = "Gameplay"},
        {Name = "권동현", Role = "AI 로직", English = "AI LOGIC", Shot = "Coach"},
        {Name = "김승범", Role = "서버 구현", English = "SERVER", Shot = "Monitor"},
        {Name = "정상윤", Role = "최적화", English = "OPTIMIZATION", Shot = "Overview"},
    }
    Credits.Team = "크래프톤 정글 테크랩 4기  |  1조"
    Credits.Game = "코치님, 잠깐만요!"
    Credits.Music = {Path = "Audio/Music/MUS_Game_Final_01.mp3", Volume = 0.32}
    Credits.Sounds = {
        Impact = "Audio/Combat/SFX_Combat_Impact_Metal_01.wav",
        Cut = "Audio/UI/UI_Focus_Move_01.wav",
        Slam = "Audio/Combat/SFX_Combat_Revolver_Shot_Player_01.wav",
        Hammer = "Audio/Combat/SFX_Combat_Revolver_Hammer_01.wav",
    }

    -- 구간(초)
    -- Intro: 몽타주 전에 팀 이름을 읽을 수 있게 4초 동안 보여 줍니다.
    local Black, IntroEnd, MontageEnd, MemberEnd, RushEnd, TitleEnd, Length = 1.2, 5.2, 11.0, 19.0, 21.6, 28.5, 31.0
    local MemberTime, RushCut = (MemberEnd - MontageEnd) / 4, 0.16
    Credits.Length = Length

    -- 몽타주 컷 길이: 0.55초에서 0.12초까지 점점 짧아집니다.
    local MontageCuts = {}
    do
        local T, I = IntroEnd, 0
        while T < MontageEnd - 0.05 do
            local D = 0.55 - (0.43 * math.min(1, (T - IntroEnd) / (MontageEnd - IntroEnd - 1.2)))
            D = math.min(D, MontageEnd - T)
            I = I + 1
            MontageCuts[I] = {Start = T, Time = D}
            T = T + D
        end
    end
    local Fragments = {"JUNGLE", "TECH LAB", "4기", "1조", "HUNT", "HIDE", "잠깐만요!", "COACH", "NPC", "GTA?", "SERVER", "AI", "LOGIC", "60 FPS"}

    local Silver = {0.86, 0.89, 0.92, 1}
    local Steel = {0.42, 0.46, 0.5, 1}
    local Cream = {0.97, 0.92, 0.82, 1}
    local Green = {0.025, 0.79, 0.49, 1}
    local Black4 = {0, 0, 0, 1}

    local function Clamp(X, A, B) return math.max(A, math.min(B, X)) end
    local function Smooth(T) T = Clamp(T, 0, 1); return T * T * (3 - 2 * T) end
    local function OutBack(T) T = Clamp(T, 0, 1); local C = 1.70158; T = T - 1; return 1 + (C + 1) * T * T * T + C * T * T end
    local function Alpha(C, A) return {C[1], C[2], C[3], (C[4] or 1) * A} end

    -- 지금 시각의 상태: 구간 이름, 쓸 카메라 이름, 구간 안 진행(초·0~1), 번호, 번쩍임 세기
    function Credits.Sample(Shots, At)
        if At < Black then return {Phase = "Black", T = At / Black} end
        if At < IntroEnd then
            local Local = At - Black
            return {Phase = "Intro", Local = Local, Shot = Shots[1], T = Local / (IntroEnd - Black)}
        end
        if At < MontageEnd then
            for I, C in ipairs(MontageCuts) do
                if At < C.Start + C.Time or I == #MontageCuts then
                    local Local = At - C.Start
                    return {Phase = "Montage", Index = I, Shot = Shots[(I - 1) % #Shots + 1], T = Clamp(Local / C.Time, 0, 1),
                        Flash = math.max(0, 1 - Local / 0.07) * 0.65, Fragment = Fragments[(I * 5) % #Fragments + 1]}
                end
            end
        end
        if At < MemberEnd then
            local I = math.min(4, math.floor((At - MontageEnd) / MemberTime) + 1)
            local Local = At - MontageEnd - (I - 1) * MemberTime
            return {Phase = "Member", Index = I, Member = Credits.Members[I], Shot = Credits.Members[I].Shot,
                Local = Local, T = Local / MemberTime, Flash = math.max(0, 1 - Local / 0.12)}
        end
        if At < RushEnd then
            local I = math.floor((At - MemberEnd) / RushCut)
            local Local = At - MemberEnd - I * RushCut
            local M = Credits.Members[I % 4 + 1]
            local Burst = Clamp((At - (RushEnd - 0.5)) / 0.5, 0, 1)
            return {Phase = "Rush", Index = I + 1, Member = M, Shot = M.Shot, T = (At - MemberEnd) / (RushEnd - MemberEnd),
                Flash = math.max(math.max(0, 1 - Local / 0.05) * 0.5, Burst)}
        end
        if At < TitleEnd then
            local Local = At - RushEnd
            return {Phase = "Title", Local = Local, T = Local / (TitleEnd - RushEnd), Flash = math.max(0, 1 - Local / 0.35)}
        end
        return {Phase = "Thanks", Local = At - TitleEnd, T = Clamp((At - TitleEnd) / (Length - TitleEnd), 0, 1)}
    end

    -- H(옮길 때 CinematicDirector가 넘겨 줌)
    --   H.Img(Id, Texture, Options), H.Txt(Id, Text, Options): CinematicDirector의 Img/Txt 그대로
    --   H.Aim(ShotName, T, ShakeX, ShakeZ): 해당 카메라 구도로 카메라를 옮김(T는 컷 안 진행 0~1)
    --   H.Sound(Path, Volume), H.Music(Path, Volume)
    --   H.Shots: 이 엔딩 무대에서 쓸 수 있는 카메라 이름 목록(몽타주 순서)
    function Credits.Create(H)
        local Self = {Fired = {}}

        local function Once(Key, Path, Volume)
            if Self.Fired[Key] then return end
            Self.Fired[Key] = true
            if H.Sound then H.Sound(Path, Volume or 0.7) end
        end

        function Self.Update(At, DeltaTime)
            At = Clamp(At, 0, Length)
            local S = Credits.Sample(H.Shots, At)
            Self.Last = S

            -- 소리
            if not Self.Fired.Music then
                Self.Fired.Music = true
                if H.Music then H.Music(Credits.Music.Path, Credits.Music.Volume) end
            end
            Once("Impact", Credits.Sounds.Impact, 0.8)
            if S.Phase == "Montage" and S.Index % 2 == 1 then Once("Cut" .. S.Index, Credits.Sounds.Cut, 0.35) end
            if S.Phase == "Member" then Once("Slam" .. S.Index, Credits.Sounds.Slam, 0.75) end
            if S.Phase == "Rush" and S.Index % 4 == 1 then Once("Rush" .. S.Index, Credits.Sounds.Cut, 0.4) end
            if S.Phase == "Title" then Once("Hammer", Credits.Sounds.Hammer, 0.7) end
            if S.Phase == "Title" and S.Local > 0.05 then Once("TitleSlam", Credits.Sounds.Slam, 0.9) end

            -- 카메라(흔들림은 이름이 박힐 때 짧게)
            if S.Shot then
                local Shake = 0
                if S.Phase == "Member" then Shake = math.max(0, 1 - S.Local / 0.35) * 0.06 end
                if S.Phase == "Rush" then Shake = 0.025 end
                H.Aim(S.Shot, S.T, (math.random() * 2 - 1) * Shake, (math.random() * 2 - 1) * Shake)
            end

            Self.Draw(S)
            return At >= Length
        end

        function Self.Draw(S)
            local Img, Txt = H.Img, H.Txt
            -- 화면비 2.39:1처럼 위아래를 더 가립니다.
            Img("CredTop", nil, {AnchorY = 0, AlignY = 0, Y = 0, Width = 4000, Height = 135, Z = 70, Color = Black4})
            Img("CredBottom", nil, {AnchorY = 1, AlignY = 1, Y = 0, Width = 4000, Height = 135, Z = 70, Color = Black4})

            if S.Phase == "Black" then
                Img("CredBlack", nil, {Stretch = true, Z = 69, Color = Black4})
                Img("CredBlackRule", nil, {Width = 900 * Smooth(S.T), Height = 2, Z = 71, Color = Alpha(Green, 0.8)})
                return
            end

            if S.Phase == "Intro" then
                -- 첫 장면 위에 팀 이름을 천천히 띄웁니다.
                local Time = IntroEnd - Black
                local Fade = Smooth(S.Local / 0.6) * (1 - Smooth((S.Local - (Time - 0.5)) / 0.5))
                local Big = Smooth((S.Local - 0.3) / 0.7) * (1 - Smooth((S.Local - (Time - 0.5)) / 0.5))
                local Rule = Smooth((S.Local - 0.6) / 0.8)
                Img("CredIntroShade", nil, {Stretch = true, Z = 69, Color = {0, 0.03, 0.02, 0.55 * Fade}})
                Txt("CredIntroTop", "KRAFTON JUNGLE", {Y = -110, Width = 1400, Size = 34, Color = Alpha(Green, Fade), Z = 72})
                Txt("CredIntroShadow", "정글 게임테크랩 4기", {X = 5, Y = -15, Width = 1800, Size = 104 + 8 * S.T, Color = {0, 0, 0, 0.75 * Big}, Z = 72})
                Txt("CredIntro", "정글 게임테크랩 4기", {Y = -20, Width = 1800, Size = 104 + 8 * S.T, Color = Alpha(Silver, Big), Z = 73})
                Img("CredIntroRule", nil, {Y = 60, Width = 760 * Rule, Height = 3, Z = 73, Color = Alpha(Green, Big)})
                Txt("CredIntroTeam", "1조  PRESENTS", {Y = 115, Width = 1400, Size = 36, Color = Alpha(Cream, Big * Rule), Z = 72})
            end

            if S.Phase == "Montage" or S.Phase == "Rush" then
                Img("CredTint", nil, {Stretch = true, Z = 69, Color = {0.0, 0.18, 0.12, 0.22}})
            end

            if S.Phase == "Montage" then
                -- 장면 위에 큰 조각 글자가 스쳐 지나갑니다.
                local Drift = (S.Index % 2 == 0 and 1 or -1) * (S.T * 120)
                Txt("CredFragment", S.Fragment, {X = Drift + ((S.Index * 137) % 500 - 250), Y = (S.Index * 89) % 300 - 150,
                    Width = 1400, Size = 120, Color = Alpha(Silver, 0.22), Z = 71})
            elseif S.Phase == "Member" then
                local M, Pop = S.Member, OutBack(S.Local / 0.22)
                local Size = 112 * (1.6 - 0.6 * Pop)
                local Rule = Smooth((S.Local - 0.15) / 0.4)
                local Fade = 1 - Smooth((S.Local - (MemberTime - 0.2)) / 0.2)
                Img("CredShade", nil, {Y = 170, Width = 4000, Height = 300, Z = 69, Color = {0, 0, 0, 0.45 * Fade}})
                Txt("CredIndex", string.format("%02d / 04", S.Index), {Y = 70, Width = 600, Size = 22, Color = Alpha(Green, Fade), Z = 72})
                Txt("CredRole", M.English .. "  /  " .. M.Role, {Y = 100, Width = 1400, Size = 36, Color = Alpha(Green, Fade * Smooth(S.Local / 0.3)), Z = 72})
                Txt("CredNameShadow", M.Name, {X = 6, Y = 196, Width = 1600, Size = Size, Color = {0, 0, 0, 0.7 * Fade}, Z = 72})
                Txt("CredName", M.Name, {Y = 190, Width = 1600, Size = Size, Color = Alpha(Silver, Fade), Z = 73})
                Img("CredNameRule", nil, {Y = 268, Width = 620 * Rule, Height = 4, Z = 73, Color = Alpha(Green, Fade)})
            elseif S.Phase == "Rush" then
                Txt("CredRushName", S.Member.Name, {Y = 0, Width = 1600, Size = 150, Color = Alpha(Silver, 0.85), Z = 72})
                Txt("CredRushRole", S.Member.English, {Y = 105, Width = 1600, Size = 34, Color = Green, Z = 72})
            elseif S.Phase == "Title" or S.Phase == "Thanks" then
                Img("CredBlack", nil, {Stretch = true, Z = 69, Color = {0.012, 0.016, 0.02, 1}})
                local Local = S.Local
                local Title = S.Phase == "Title"
                local In = Title and Smooth(Local / 1.1) or 1
                local Fade = Title and 1 or 1 - Smooth((Local - 1.6) / 0.6)
                local Size = 200 * (1.18 - 0.18 * In)
                local Y = -60
                -- 금속 로고: 녹색 빛 번짐 → 그림자 → 어두운 강철 → 은색(위로 2px) 순서로 겹칩니다.
                Txt("CredLogoGlow", "JUNGLE TECHLAB", {Y = Y, Width = 1800, Size = Size * 1.03, Color = Alpha(Green, 0.18 * In * Fade), Z = 70})
                Txt("CredLogoShadow", "JUNGLE TECHLAB", {X = 7, Y = Y + 9, Width = 1800, Size = Size, Color = {0, 0, 0, 0.9 * In * Fade}, Z = 71})
                Txt("CredLogoSteel", "JUNGLE TECHLAB", {Y = Y + 3, Width = 1800, Size = Size, Color = Alpha(Steel, In * Fade), Z = 72})
                Txt("CredLogo", "JUNGLE TECHLAB", {Y = Y - 1, Width = 1800, Size = Size, Color = Alpha(Silver, In * Fade), Z = 73})
                -- 광택: 1.2초 뒤부터 4초마다 로고가 잠깐 하얗게 빛납니다.
            local Gleam = Title and Local > 1.2 and math.max(0, math.sin(math.min(1, ((Local - 1.2) % 4) / 0.6) * math.pi)) or 0
            if Gleam > 0 then
                Txt("CredLogoGleam", "JUNGLE TECHLAB", {Y = Y - 1, Width = 1800, Size = Size, Color = {1, 1, 1, 0.75 * Gleam * Fade}, Z = 74})
            end
            local Under = (Title and Smooth((Local - 1.0) / 0.8) or 1) * Fade
                Img("CredLogoRule", nil, {Y = Y + 130, Width = 980 * Under, Height = 3, Z = 72, Color = Alpha(Green, Under)})
                Txt("CredTeam", Credits.Team, {Y = Y + 190, Width = 1400, Size = 46, Color = Alpha(Cream, Under), Z = 72})
                local Sub = (Title and Smooth((Local - 2.0) / 0.8) or 1) * Fade
                Txt("CredGame", Credits.Game, {Y = Y + 260, Width = 1400, Size = 36, Color = Alpha(Green, Sub), Z = 72})
                local Names = {}
                for _, M in ipairs(Credits.Members) do Names[#Names + 1] = M.Name .. "  " .. M.Role end
                Txt("CredNames", table.concat(Names, "     "), {Y = Y + 325, Width = 1800, Size = 28, Color = Alpha(Cream, 0.8 * Sub), Z = 72})
                if not Title then
                    local Thanks = Smooth(S.Local / 0.6) * (1 - Smooth((S.Local - 2.0) / 0.5))
                    Txt("CredThanks", "플레이해 주셔서 감사합니다", {Y = Y + 400, Width = 1400, Size = 34, Color = Alpha(Silver, Thanks), Z = 72})
                end
            end

            if S.Flash and S.Flash > 0 then
                Img("CredFlash", nil, {Stretch = true, Z = 75, Color = {1, 1, 1, Clamp(S.Flash, 0, 1)}})
            end
        end

        return Self
    end
        return Credits
end)()

-- 크레딧 카메라 구도. 엔딩마다 미리 읽어 둔 무대만 씁니다(헌터: 서부 마을 + 교육실, 하이더: 게임 회사 + 교육실).
local function BuildCreditShots()
    local function Street() return Ground(West.Street[1], West.Street[2]) + UnitZ * 1.1 end
    local Shots = {
        Monitor = function(T) return V(Screen.From) + Vector.new(0, -0.5 * T, 0.05 * T), V(Screen.To), 4 end,
        Coach = function(T)
            local C = Cast.CoachA
            local H = C and Head(C) or V(EndCoach.At, 1.7)
            local F = Dir((C and C.Face) or EndCoach.Face)
            return H + F * (1.7 - 0.45 * T) + Vector.new(-F.y, F.x, 0) * 0.45 - UnitZ * 0.12, H, 2.8
        end,
        LabWide = function(T) return V(LabWide.From) + Vector.new(0.8 * T, -0.4 * T, -0.1 * T), V(LabWide.To), 8 end,
        Studio = function(T) return V(Studio.Camera) + Vector.new(-1.4 * T, 0.3 * T, 0.25 * T), V(Studio.Look), 8 end,
        Street = function(T)
            local G = Street()
            return G - West.RunDir * (5 - 2 * T) + West.Side * 2.5 + UnitZ * 0.6, G, 8
        end,
        Crane = function(T)
            local G = Street()
            return G - West.RunDir * (6 + 5 * T) + West.Side * 3 + UnitZ * (2 + 5 * T), G + West.RunDir * 8, 8
        end,
    }
    local InWest = Script == Scenes.HunterWin
    Shots.Gameplay = InWest and Shots.Street or Shots.Studio
    Shots.Overview = InWest and Shots.Crane or Shots.LabWide
    local Order = InWest and {"Street", "Monitor", "Crane", "Coach", "LabWide", "Street", "Monitor", "Crane"}
        or {"Studio", "Monitor", "LabWide", "Coach", "Studio", "Monitor", "LabWide", "Coach"}
    return Shots, Order
end

local function CreateCredits()
    local Shots, Order = BuildCreditShots()
    return EndCredits.Create({Img = Img, Txt = Txt, Shots = Order,
        Aim = function(Name, T, ShakeX, ShakeZ)
            local From, To, FStop = Shots[Name](T)
            From = From + Vector.new(ShakeX, 0, ShakeZ)
            Camera:SetActorTransform(Pose(From, 0))
            local P = Camera:GetActorTransform()
            P.Rotation = LookRotation(From, To)
            Camera:SetActorTransform(P)
            if CameraComponent and CameraComponent.GetDepthOfFieldSettings then
                local D = CameraComponent:GetDepthOfFieldSettings()
                if D then
                    D.Enabled = true; D.NearBlur = true; D.FarBlur = true; D.MaxBlurRadius = 14
                    D.FStop = FStop; D.FocalDistance = (To - From):Length()
                    CameraComponent:SetDepthOfFieldSettings(D)
                end
            end
        end,
        Sound = function(Path, Volume) if Audio and Audio.PlaySound then pcall(Audio.PlaySound, Path, {Volume = Volume}) end end,
        Music = function(Path, Volume) if Audio and Audio.PlayMusic then pcall(Audio.PlayMusic, Path, Volume, false, 0) end end})
end

------------------------------------------------------------------ 텍스처 미리 읽기
-- 텍스처는 처음 그릴 때 한 장씩 차례로 읽혀서, 처음 비추는 컷이 잠깐 하얗게 보입니다.
-- 시작하자마자 이 장면에 나올 구역을 나올 순서대로 요청해 둡니다(배우는 처음에 땅 아래 숨어 있음).
local Regions = {
    Cast = {{-5, -5, -1005}, {5, 5, -995}},
    Lab = {{-15, -15, -2}, {25, 15, 8}},
    Studio = {{-50, 25, -2}, {-8, 45, 10}},
    West = {{-240, 80, -20}, {-180, 130, 40}},
}
-- 무대 에셋 폴더(읽기 순서를 앞당길 때 씀). 서부 마을은 폴더가 여러 곳이라 나머지 순서대로 읽힙니다.
local StageAssets = {Lab = "Meshes/ConferenceRoom/", Studio = "Meshes/MuseumGallery/"}
-- 구역의 메시·텍스처를 매번 다시 확인합니다. 뒤늦게 생성된 배우와 재질도 포함합니다.
local function RegionLeft(Name)
    if not Regions[Name] or not World.PrefetchTextures then return 0 end
    local R = Regions[Name]
    local Left = World.PrefetchTextures(V(R[1]), V(R[2])) or 0
    return Left
end

-- 무대가 나오는 순서입니다. 사용되는 무대 전체를 준비한 뒤 첫 컷을 보여 줍니다.
local function StageOrder()
    return Script == Scenes.HunterWin and {"West", "Lab"} or Script == Scenes.HiderWin and {"Studio", "Lab"} or Ending and {"Lab"} or {"Lab", "West"}
end

-- 나올 순서대로 읽기를 요청하고, 시작에 필요한 것(배우 + 첫 무대) 중 남은 수를 돌려줍니다.
local function Prefetch()
    -- 맵을 열면 맵 전체(서부 마을 포함) 메시가 한꺼번에 줄을 서므로, 나오는 순서대로 앞으로 당깁니다.
    -- 맨 앞으로 옮기는 방식이라 나중에 부른 것이 먼저 읽힙니다: 배우(인물·총) → 첫 무대 → 다음 무대.
    local Order = StageOrder()
    if World.PrioritizeLoads then
        for I = #Order, 1, -1 do
            if StageAssets[Order[I]] then World.PrioritizeLoads(StageAssets[Order[I]]) end
        end
        World.PrioritizeLoads("Meshes/RayGun/")
        World.PrioritizeLoads("Characters/")
    end
    local Left = RegionLeft("Cast")
    for I = 1, #Order do Left = Left + RegionLeft(Order[I]) end
    return Left
end

-- 앱은 Macaw.Cinematic.Ready가 "1"이 될 때까지 로딩 화면을 보여 줍니다. 그동안 배우와 첫 무대를 다 읽고 시작합니다.
local Ready, LoadWait = false, 0
local function UpdateLoading(DeltaTime)
    LoadWait = LoadWait + DeltaTime
    local Left = Prefetch()
    -- 배우 메시가 등록될 시간을 확보하고, 에셋 준비가 완료되었을 때만 시작합니다.
    if Left == 0 and LoadWait > 0.5 then
        Ready = true
        World.SetSessionValue("Macaw.Cinematic.Ready", "1")
    end
end

-- 다음 무대가 아직 덜 읽혔으면 그 앞에서 기다립니다. 시간만으로 강제 노출하지 않습니다.
local StageWait, BackgroundTick = 0, 0
local function StageReady(Where, DeltaTime)
    if RegionLeft(Where) == 0 then StageWait = 0; return true end
    StageWait = StageWait + DeltaTime
    return false
end

------------------------------------------------------------------ 진행
local function Skipped()
    return Input.WasPressed(Key.Enter) or Input.WasPressed(Key.Space) or Input.WasPressed(Key.Escape)
end

-- 다 보면 앱에 넘어가도 된다고 알립니다. 미리 읽기가 실패했으면 예전처럼 게임 맵을 직접 엽니다.
local function Finish()
    if not Committed then
        Committed = true
        World.SetSessionValue("Macaw.Preload.Commit", "1")
        if Ending then
            World.SetSessionValue("Macaw.Ending", "")
        else
            World.SetSessionValue("Macaw.Intro.Played", "1") -- 게임 맵의 GameMode가 월드 안 인트로를 건너뜁니다.
        end
    end
    local Failed = Session("Macaw.Preload.Error")
    local Target = Session("Macaw.Cinematic.Target")
    if Failed and Target and Target ~= "" and not Network and not FallbackOpened then
        FallbackOpened = true
        World.SetSessionValue("Macaw.Cinematic.Target", "")
        World.OpenScene(Target)
    end
end

function BeginPlay()
    if World.GetNetMode and World.GetNetMode() == "DedicatedServer" then return end
    Network = Session("Macaw.Preload.Network") == "1"
    local Winner = Session("Macaw.Ending")
    if Winner == "Hunter" or Winner == "Hider" then
        Script, Ending = Winner == "Hider" and Scenes.HiderWin or Scenes.HunterWin, true
    end
    Length = Total()
    if Ending then
        CreditPlayer, CreditStart = CreateCredits(), Length
        Length = Length + EndCredits.Length
    end
    Camera = World.FindActor("Follow Camera")
    if Camera then
        World.SetActiveCamera(Camera)
        CameraComponent = Camera:GetComponentByClass("UCameraComponent")
    end
    if World.SetPlayerInputMode then World.SetPlayerInputMode("UIOnly") end
    -- 이 씬은 충돌이 필요 없으므로 맵 전체(서부 마을 포함) 메시를 다 읽을 때까지 멈춰 있지 않습니다.
    -- 대신 무대별로 필요할 때만 기다립니다(StageReady).
    if World.SkipStartupCollisionWait then World.SkipStartupCollisionWait() end
    Build()
    if Audio and Audio.PlayMusic then pcall(Audio.PlayMusic, "Audio/Music/MUS_Loading_01.mp3", MusicVolume, true, 0) end -- 앞 로딩 화면에서 틀던 곡을 이어서 작게
end

function Tick(DeltaTime)
    if not Camera then return end
    if not Ready then UpdateLoading(DeltaTime); return end
    local _, Height = UI.GetScreenSize()
    if Height and Height > 0 then Scale = Height / 1080 end
    -- 다음 무대 에셋은 보는 동안 뒤에서 계속 요청해 둡니다(메시가 읽혀야 그 텍스처를 요청할 수 있음).
    BackgroundTick = BackgroundTick + 1
    if BackgroundTick % 15 == 0 then Prefetch() end
    if Clock < Length and Clock > 0.3 and Skipped() then
        -- 엔딩 대사 중이면 크레딧으로, 크레딧 중이면 끝으로 건너뜁니다.
        Clock = (CreditStart and Clock < CreditStart) and CreditStart or Length
    end
    if CreditStart and Clock >= CreditStart then
        Clock = math.min(Length, Clock + DeltaTime)
        CreditPlayer.Update(Clock - CreditStart, DeltaTime)
        local Done = Clock >= Length
        if Done then Finish() end
        if Done and (Network or Session("Macaw.Preload.Progress") ~= nil) and Session("Macaw.Preload.Ready") ~= "1" and not Session("Macaw.Preload.Error") then DrawWait() end
        EndHUD()
        return
    end
    local Next = math.min(Length, Clock + DeltaTime)
    local _, _, _, NextWhere = Sample(Next)
    local Holding = Next < Length and not StageReady(NextWhere, DeltaTime)
    if not Holding then Clock = Next end
    local Line, Index, T, Where = Sample(Clock)
    Act(Line, Index, T, Where)
    UpdateTransfers(Line)
    UpdateVoice()
    Shot(Line, Index, T, Where)
    local Done = Clock >= Length
    if Done then Finish() end
    local Loading = Network or Session("Macaw.Preload.Progress") ~= nil
    Draw(Line, Index, T, Where, Done and Loading and Session("Macaw.Preload.Ready") ~= "1" and not Session("Macaw.Preload.Error"))
    if Holding then Txt("CineHold", "불러오는 중...", {AnchorX = 1, AnchorY = 1, X = -60, Y = -170, Width = 300, Size = 20, Color = Dim, Z = 62}) end
    EndHUD()
end
