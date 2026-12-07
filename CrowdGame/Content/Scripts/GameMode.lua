-- 라운드 규칙과 캐릭터 상태의 "판정자"입니다. 맵의 "Game Mode" 액터에 붙고, 맵에서 가장 먼저 실행되도록 첫 액터로 둡니다.
--
-- 모든 스크립트가 보는 Shared 테이블에 세 가지를 올립니다.
--   Shared.Config  조정 값과 애니메이션 경로(기획 수치는 전부 여기서 바꿉니다)
--   Shared.Game    캐릭터 등록과 행동 요청 API
--   Shared.Round   라운드 상태(남은 시간, 승패)
--
-- 서버 연동 메모: 상태를 바꾸는 것은 전부 Game.Request* / Game.TryUseFacility / Game.SetAction을 거칩니다.
-- 네트워크를 붙일 때는 클라이언트가 이 함수들을 직접 부르는 대신 서버에 요청을 보내고, 서버에서 이 파일이 판정하면 됩니다.

local Anim = {
    Angry = "Animations/Mixamo/Angry Gesture.masset",
    -- 임시 애니메이션입니다. Mixamo에서 맞는 동작을 받아 오면 경로만 바꾸세요(목록은 팀 공유 페이지 "CrowdGame 구현 정리").
    Down = "Animations/ActionAdventure/hard landing.masset",
    -- 멀티 클라이언트는 물리를 돌리지 않아 래그돌이 쓰러지지 않으므로, 쓰러진 동안은 이 동작(누운 채로 멈춤)으로 보여 줍니다.
    KnockedDown = "Animations/Mixamo/Standing React Death Backward.masset",
    GetUp = "Animations/ActionAdventure/cover to stand.masset",
    Slap = "Animations/Capoeira/martelo 2.masset",
    SlapReact = "Animations/ActionAdventure/stand to cover.masset",
    Taunt = "Animations/Taunt/OldJumpWalk.masset",
}

-- 농사일 시설 자리: 시설 앞(+X 쪽 소품을 바라봄)에 1.4m 간격으로 두 자리. 첫 자리는 일꾼 NPC 자리입니다.
local FarmSlots = {{Offset = {0, 0.7}, Yaw = 0}, {Offset = {0, -0.7}, Yaw = 0}}

Shared.Config = {
    Anim = Anim,

    -- 라운드
    SkipIntroCinematic = false, -- 임시: 시작 연출 없이 플레이. 복원하려면 false.
    TimeLimit = 300,          -- 초
    ResultShowTime = 15,      -- 엔딩 후 개인 순위 표시 시간
    RestartDelay = 10,        -- 결과 표시 후 다음 라운드까지
    PlayerRole = "Random",    -- 시작 역할은 무작위. 명시적인 StartRound 인자는 로컬 테스트용입니다.
    BotHiders = 2,            -- 로컬 테스트용: NPC 중 몇 명을 하이더로 정할지(서버가 붙으면 0)
    AmmoOutEndsRound = true,  -- 모든 헌터의 탄약이 0이 되면 바로 하이더 승리(false면 회복을 기다림)

    -- 캐릭터 이동: 플레이어와 NPC의 엔진 CharacterMovement 컴포넌트에 같이 넣는 값입니다.
    CharacterMovement = {
        MaxStepHeight = 0.45,     -- m, 걸으며 넘는 턱 높이 (언리얼 기본 45 cm)
        WalkableFloorAngle = 45,  -- 도, 걸을 수 있는 최대 경사
    },

    -- 피격과 역할 전환
    DownTime = 3,             -- 쓰러져 있는 시간
    CatchScore = 100,

    -- 헌터
    StartAmmo = 10,
    AmmoPerCatch = 2,
    HintCooldown = 20,        -- T 수동 거리 힌트
    HintRange = {Warm = 8, Normal = 20}, -- 이 거리(m) 안이면 Warm, 그다음 Normal, 그 밖은 Cold
    HintShowTime = 2,

    -- 하이더
    IdleLimit = 20,           -- 이만큼 가만히 있으면 떨면서 노출
    ExposeTime = 4,
    SlapRange = 1.6,
    SlapCooldown = 60,        -- 헌터를 때렸을 때만 소모
    KickCameraShake = {Duration = 0.24, Frequency = 12, LocationAmplitude = Vector.new(0.10, 0.04, 0.06), RotationAmplitude = Vector.new(2.8, 1.2, 2.0), BlendIn = 0.015, BlendOut = 0.19},
    TargetRange = 1.6,
    TargetArmTime = 10,       -- 등에 표시한 뒤 NPC 공격이 활성화되기까지
    TargetScore = 100,        -- 코치 등에 메롱 데칼을 붙이면 얻는 점수
    TargetTexture = "Textures/TargetTaunt.png",
    TargetExtent = Vector.new(0.3, 0.25, 0.25),
    NpcAttackRange = 1.8,
    NpcAttackCooldown = 6,
    RagdollRecoverGrace = 2,  -- 기상 직후 연속 피격 방지
    RagdollTime = 5,
    DisguiseCooldown = 20,
    -- 서버가 헌터의 사격 원점을 잡을 때 쓰는 클라이언트 카메라 값입니다.
    -- 네트워크 클라이언트는 조준할 때 엔진 카메라 붐(높이 0.5m)을 이 길이와 옆 이동으로 바꿉니다(PlayerController의 World.SetPlayerCameraArm).
    -- 혼자 플레이의 조준 시점(Settings.AimDistance, AimSide)과 같은 값입니다.
    AimCamera = {Height = 0.5, Side = 0.55, Distance = 2.0, Probe = 0.2},
    TauntCooldown = 15,
    TauntRange = 30,          -- 이 거리 안의 헌터가 가까울수록 점수가 높음
    TauntMaxScore = 50,
    TauntNoiseTime = 2,       -- 헌터에게 소리 표식이 보이는 시간
    FacilityRange = 1.6,

    -- 로비에서 고르는 값(Lobby.lua가 세션 값 "CrowdGame.*"으로 넘김). 맵을 직접 열면 아래 기본값을 씁니다.
    Rounds = 1,               -- 한 경기 한 라운드
    NpcCount = nil,           -- 맵에 남길 NPC 수. nil이면 맵의 NPC를 모두 씁니다.
    LobbyScene = "Maps/Lobby.masset",
    EndingScene = "Maps/Cinematic.masset", -- 엔딩 시네마틱 전용 씬(로비를 뒤에서 읽는 동안 재생). 비우면 예전처럼 게임 맵 안에서 재생합니다.

    -- NPC (AI 팀원이 읽어 쓰는 값)
    NpcAngryTime = 4,         -- 서버/로드 실패 시 일회성 분노 반응의 복귀 상한

    Models = {"Ch02_nonPBR", "Ch08_nonPBR", "Ch17_nonPBR", "Ch20_nonPBR", "Ch38_nonPBR"},

    -- R 동작 선택. 순서대로 화면 위부터 시계 방향으로 놓입니다.
    Emotes = {
        {Name = "Dance", Animation = "Animations/Capoeira/ginga variation 2.masset"},
        {Name = "Talk", Animation = "Animations/ActionAdventure/idle (2).masset"},
        {Name = "React", Animation = "Animations/ActionAdventure/idle (4).masset"},
        {Name = "Eat", Animation = "Animations/ActionAdventure/idle (5).masset"},
        {Name = "Drink", Animation = "Animations/ActionAdventure/idle (3).masset"},
        {Name = "Warm Up", Animation = "Animations/FemaleLocomotion/idle.masset"},
    },

    -- 시설 종류는 액터 이름 "Facility_<종류>_번호"에서 읽습니다. 자리 Offset은 시설 기준(앞 +X, 왼쪽 +Y), Yaw는 시설 기준 바라볼 방향(도)입니다.
    Facilities = {
        Bench = {Animation = "Animations/ActionAdventure/idle (4).masset",
                 Slots = {{Offset = {0.6, 0.45}, Yaw = 0}, {Offset = {0.6, -0.45}, Yaw = 0}}},
        Table = {Animation = "Animations/ActionAdventure/idle (3).masset",
                 Slots = {{Offset = {0.75, 0}, Yaw = 180}, {Offset = {-0.75, 0}, Yaw = 0}}},
        Fire = {Animation = "Animations/FemaleLocomotion/idle.masset",
                Slots = {{Offset = {0.9, 0}, Yaw = 180}, {Offset = {-0.45, 0.8}, Yaw = -60}, {Offset = {-0.45, -0.8}, Yaw = 60}}},

        -- 마을 농사일. 맵에 일꾼 NPC가 첫 자리에서 일하고 있고, 옆자리는 비워 둬서 하이더가 E로 같은 동작을 할 수 있습니다.
        Watering = {Label = "물 주기", Animation = "Animations/Farming/watering.masset", Slots = FarmSlots},
        Weeding = {Label = "잡초 뽑기", Animation = "Animations/Farming/pull plant.masset", Slots = FarmSlots},
        Planting = {Label = "씨 뿌리기", Animation = "Animations/Farming/dig and plant seeds.masset", Slots = FarmSlots},
        Gardening = {Label = "모종 심기", Animation = "Animations/Farming/plant a plant.masset", Slots = FarmSlots},
        Harvest = {Label = "열매 따기", Animation = "Animations/Farming/pick fruit.masset", Slots = FarmSlots},
        Carrying = {Label = "상자 들기", Animation = "Animations/Farming/box idle.masset", Slots = FarmSlots},
        Resting = {Label = "쉬기", Animation = "Animations/Farming/kneeling idle.masset", Slots = FarmSlots},
    },
}

local Config = Shared.Config

-- 멀티 로비에서 방장이 고르는 경기 설정입니다(클라이언트도 이 표로 항목 이름을 그립니다).
-- 값과 기본값은 혼자 플레이 로비(Lobby.lua)의 같은 항목과 맞춥니다. 고른 값은 "CrowdGame.<Key>" 세션 값으로 남아 게임 맵이 읽습니다.
Config.MatchOptions = {
    {Key = "Map", Label = "맵", Default = 5, Values = {
        {Value = "Maps/Main.masset", Text = "연습장"},
        {Value = "Maps/Village120.masset", Text = "마을 (작게)"},
        {Value = "Maps/Village160.masset", Text = "마을 (보통)"},
        {Value = "Maps/VillageFull.masset", Text = "마을 (전체)"},
        {Value = "Maps/WesternDesertTown.masset", Text = "서부 마을"},
    }},
    {Key = "NpcCount", Label = "NPC 수", Default = 5, Values = {}},
    {Key = "TimeLimit", Label = "시간 제한", Default = 8, Values = {}},
    {Key = "Rounds", Label = "라운드 수", Default = 1, Values = {{Value = "1", Text = "1라운드"}}},
}
for Count = 5, 60, 5 do
    table.insert(Config.MatchOptions[2].Values, {Value = tostring(Count), Text = Count .. "명"})
end
for Seconds = 60, 600, 30 do
    local Minutes = math.floor(Seconds / 60)
    table.insert(Config.MatchOptions[3].Values, {Value = tostring(Seconds), Text = Seconds % 60 == 0 and (Minutes .. "분") or (Minutes .. "분 30초")})
end
local UnitZ = Vector.new(0, 0, 1)
local NetMode = World.GetNetMode and World.GetNetMode() or "Standalone"
local NetworkAuthority = NetMode == "DedicatedServer" or NetMode == "ListenServer"

------------------------------------------------------------------ 시네마틱(대사)
-- 직접 맵 실행용 대체 대본입니다. 전용 씬의 원본 대본은 CinematicDirector.lua에 함께 반영합니다.
--   Who  : 말하는 사람(비우면 해설·지문으로 보임)
--   Text : 자막
--   Time : 이 줄을 보여 줄 초(없으면 Shared.Cinematics.LineTime)
--   Camera: 장면 카메라. "Sweep"(높은 곳에서 군중을 지나 내 캐릭터 뒤로), "Orbit"(내 캐릭터 둘레를 낮게 돎), "Rise"(내 캐릭터 옆에서 천천히 위로)
-- 인트로는 첫 라운드가 시작될 때, 엔딩은 마지막 라운드가 끝날 때 각자 화면에서만 재생합니다(판정에는 영향 없음).
-- 인트로 길이만큼 첫 라운드 시간이 늘어나고, 엔딩 길이만큼 로비로 돌아가기 전에 기다립니다.
-- 대사·컷·행동은 이 표로 편집합니다. 배경 무대는 플레이어와 분리된 로컬 연출용 배우를 사용합니다.
Shared.Cinematics = {
    LineTime = 3.0, Title = "코치님, 잠깐만요!", BannerTime = 5,
    Credits = {"크래프톤 정글 테크랩 4기", "제작", "이민규 / 권동현 / 김승범 / 정상윤"},
    Names = {A = "이민규", B = "권동현", C = "김승범", D = "정상윤"},
    Intro = {
        Chapter = "레퍼런스 체크하고 오겠습니다", Stage = "Lab",
        Lines = {
            {Who="교육생 A", Text="이번 주 과제 얼마나 진행했지?", Speaker="A", Shot="Desk", Time=3},
            {Who="교육생 B", Text="필수과제는 다 했는데 선택과제는 남았어.", Speaker="B", Shot="Desk", Time=3.6},
            {Who="교육생 A", Text="필수과제만 다 하면 되는 거 아니야?", Speaker="A", Shot="Close", Time=3.05},
            {Who="교육생 B", Text="근데 전 기수 선배들은 다 했대.", Speaker="B", Shot="Close", Time=3},
            {Text="GTA6 - 출시 카운트다운", Shot="Screen", Card="Countdown", Action="Alert", Time=3},
            {Text="GTA6 - 지금 플레이 가능", Shot="Wide", Card="Launch", Action="Alert", Time=1.8},
            {Who="교육생 B", Text="GTA6는 해야 되는데...", Speaker="B", Shot="Close", Time=3},
            {Who="교육생 A", Text="하면 하지.", Speaker="A", Shot="Close", Time=1.8},
            {Who="교육생 C", Text="코치님 오시면?", Speaker="C", Shot="Close", Time=2.0},
            {Who="교육생 D", Text="이번 주 과제 내용이 GTA6에 다 들어 있대.", Speaker="D", Shot="Desk", Time=3.55},
            {Who="교육생 A", Text="그러면 우리 잠깐 레퍼런스 체크하고 돌아올까?", Speaker="A", Shot="Wide", Time=3.8},
            {Who="교육생 B", Text="그래. 궁금해해야 된다니까.", Speaker="B", Shot="Close", Time=2.6},
            {Who="교육생 D", Text="어? 이거 왜 전체화면이 안 꺼져?", Speaker="D", Shot="Desk", Action="Glitch", Time=3.0},
            {Who="교육생 C", Text="잠깐, 우리 손이 왜 이래?", Speaker="C", Shot="Hands", Action="Hands", Time=3.0},
            {Text="", Shot="EnterScreen", Action="Portal", Beat="Absorb", Time=2.4},
            {Text="레퍼런스 체크하고 오겠습니다.", Shot="Screen", Card="Note", Beat="Gone", Time=2.2},
            {Text="게임 속 서부 마을", Stage="West", Shot="Arrival", Action="Arrival", Beat="Arrival", Time=2.8},
            {Who="교육생 B", Text="여기는... 게임 안이잖아?", Speaker="B", Shot="Street", Action="InGame", Time=3.0},
            {Who="교육생 A", Text="이렇게 된 이상 본격적으로 놀자고.", Speaker="A", Shot="Street", Action="Escape", Beat="Escape", Time=3.6},
            {Who="코치님 A", Text="레퍼런스 체크하고 오겠다고?", Stage="Lab", Speaker="CoachA", Shot="Empty", Action="Inspect", Beat="Inspect", Time=3.2},
            {Text="위치 추적 완료", Shot="Screen", Card="Identity", Time=4.5},
            {Who="코치님 A", Text="취업하실 생각이 없으신 건가요?", Speaker="CoachA", Shot="Coach", Time=3.4},
            {Who="코치님 B", Text="직접 데리러 가겠습니다. 걸리면 남은 기간은 주말 없이 코딩할 준비 하시길 바랍니다.", Speaker="CoachB", Shot="Coach", Time=7.0},
            {Text="", Shot="EnterScreen", Action="Connect", Beat="Connect", Time=1.5},
            {Text="코치님 접속", Stage="West", Shot="Boots", Action="CoachArrival", Beat="CoachArrival", Time=2.4},
            {Who="교육생", Text="코치님 들어오셨다! 다들 NPC인 척해!", Speaker="A", Shot="Street", Action="Blend", Time=3.85},
            {Text="", Shot="Crane", Action="Blend", Time=2.6},
        },
        Goals={Hider="군중에 섞여 코치님을 피하세요!", Hunter="도망친 교육생을 찾아 테크랩으로 복귀시키세요!"}, GoalTime=3,
    },
    HunterWin = {
        Chapter="강제 로그아웃", Stage="West",
        Lines={
            {Text="강제 로그아웃", Stage="West", Shot="Capture", Action="Logout", Beat="Logout", Time=3.5},
            {Text="토요일 오후 / 테크랩 교육실", Stage="Lab", Shot="Wide", Action="Respawn", Beat="Respawn", Time=2.8},
            {Who="교육생 A", Text="게임 속으로 도망쳐도 잡혀오다니.", Speaker="A", Shot="Desk", Time=3.25},
            {Who="교육생 A", Text="게임하고 싶다... GTA 하고 싶어... 증바람 하고 싶어...", Speaker="A", Shot="Desk", Action="Exhausted", Time=6.35},
            {Text="", Speaker="CoachA", Shot="CoachReveal", Action="Guard", Beat="Guard", Time=2},
            {Who="코치님 A", Text="AI에 잡아먹히면 안 됩니다. 열심히 공부하세요.", Speaker="CoachA", Shot="Coach", Time=4.85},
            {Who="코치님 B", Text="게임은 취업하고 하시길 바랍니다.", Speaker="CoachB", Shot="Coach", Time=2.4},
            {Text="타닥타닥...", Shot="Wide", Action="Typing", Time=2},
        }, Banner="강제 로그아웃",
    },
    HiderWin = {
        Chapter="딱 한 판만 더", Stage="Studio",
        Lines={
            {Text="GTA 개발 회사 / 첫 출근", Shot="Wide", Card="Studio", Action="Celebrate", Time=2.2},
            {Who="교육생 A", Text="우리가 GTA 만드는 회사에 취업할 줄은 꿈에도 몰랐어.", Speaker="A", Shot="Close", Time=4.75},
            {Who="교육생 B", Text="그러니까. 게임 좀 플레이해도 취업하는 데 문제가 없었던 거야.", Speaker="B", Shot="Close", Time=4.4},
            {Who="교육생 C", Text="취업 어렵다는 거 다 호들갑이었네. 역시 놀아도 된다니까!", Speaker="C", Shot="Close", Time=4.85},
            {Text="입사를 축하합니다!", Shot="Wide", Action="Celebrate", Time=3},
            {Text="", Speaker="A", Shot="DreamBlur", Action="Dream", Time=2},
            {Who="코치님 A", Text="지금 주무시는 건가요?", Stage="Lab", Speaker="CoachA", Shot="Wake", Action="Wake", Time=2.8},
            {Who="코치님 B", Text="잠은 외출 사용하고 주무시길 바랍니다.", Speaker="CoachB", Shot="Coach", Time=3.4},
            {Who="교육생 A", Text="게임에 들어간 것까지 꿈이었어?\n이럴 수가.", Speaker="A", Shot="Close", Action="Disbelief", Time=4.15},
            {Who="교육생 B", Text="이럴 수가.", Speaker="B", Shot="Close", Time=1.95},
            {Who="교육생 C", Text="이럴 수가.", Speaker="C", Shot="Close", Time=1.85},
            {Who="교육생 D", Text="이럴 수가.", Speaker="D", Shot="Close", Time=2.2},
        }, Banner="꿈에서도 레퍼런스 체크 중",
    },
}

for _, Scene in ipairs({Shared.Cinematics.Intro, Shared.Cinematics.HunterWin, Shared.Cinematics.HiderWin}) do
    Scene.Beats = {}
    for I, Line in ipairs(Scene.Lines) do if Line.Beat then Scene.Beats[Line.Beat] = I end end
end

function Shared.Cinematics.Length(Scene)
    local Total = 2
    for _, Line in ipairs(Scene.Lines) do Total = Total + (Line.Time or Shared.Cinematics.LineTime) end
    return Total + (Scene.GoalTime or 0) + (Scene.Banner and Shared.Cinematics.BannerTime or 0)
end


local Characters = {}   -- UUID -> Entry
local Order = {}        -- 등록 순서(점수판, 결정적 순회용)
local Facilities = {}

------------------------------------------------------------------ 소리
-- 파일은 Content/Audio/<폴더>/<이름>_01.wav 형식이고, 재생할 때 변형 중 하나를 고릅니다(출처는 Audio/CREDITS.md).
-- 판정에서 나는 소리(Sound.Emit)는 서버가 스냅샷 "A" 줄로 클라이언트에 보내고, 클라이언트가 같은 자리에서 재생합니다.
-- 발소리·UI·환경음처럼 보기 좋으라고 내는 소리는 각자 자기 화면에서만 냅니다.

local Sound = {Events = {}, Shots = {}, NextId = 1, Clock = 0, Steps = {}}
-- 서버 스크립트가 다시 실행되면(장면 전환) Id가 1부터 다시 시작하므로, 클라이언트가 알아채도록 실행마다 다른 값을 둡니다.
Sound.Epoch = tostring(Sound):match("0x(%x+)") or tostring(math.random(1, 1000000000))
Shared.Sound = Sound

-- 이름 = {폴더, 변형 수, 음량, 최소 거리, 최대 거리}
Sound.Catalog = {
    SFX_Player_Step_Walk_Dirt = {"Player", 6, 0.45, 1.5, 25}, SFX_Player_Step_Run_Dirt = {"Player", 6, 0.6, 1.5, 30},
    SFX_Player_Step_Walk_Gravel = {"Player", 6, 0.45, 1.5, 25}, SFX_Player_Step_Run_Gravel = {"Player", 6, 0.6, 1.5, 30},
    SFX_Player_Step_Walk_Sand = {"Player", 6, 0.4, 1.5, 25}, SFX_Player_Step_Run_Sand = {"Player", 6, 0.55, 1.5, 30},
    SFX_Player_Step_Walk_Wood = {"Player", 6, 0.5, 1.5, 25}, SFX_Player_Step_Run_Wood = {"Player", 6, 0.65, 1.5, 30},
    SFX_Player_Step_Walk_Rock = {"Player", 6, 0.45, 1.5, 25}, SFX_Player_Step_Run_Rock = {"Player", 6, 0.6, 1.5, 30},
    SFX_Player_Land_Light_Dirt = {"Player", 4, 0.6, 1.5, 25}, SFX_Player_Land_Heavy_Dirt = {"Player", 4, 0.9, 2, 35},
    SFX_Combat_Revolver_Shot_Player = {"Combat", 5, 1.0, 6, 120}, SFX_Combat_Revolver_Shot_NPC = {"Combat", 5, 0.9, 6, 120},
    SFX_Combat_Revolver_Hammer = {"Combat", 4, 0.7, 1.5, 20},
    -- 발차기: 휘두르는 가죽 소리, 맞으면 둔탁한 타격음(전용 효과음이 없어 비슷한 소리를 씁니다).
    SFX_Tack_Rein_Pull = {"Tack", 3, 0.55, 1.5, 20}, SFX_Prop_Crate_SetDown = {"Prop", 4, 1.0, 2, 30},
    SFX_Combat_Impact_Dirt = {"Combat", 5, 0.8, 2, 40}, SFX_Combat_Impact_Wood = {"Combat", 5, 0.8, 2, 40},
    SFX_Combat_Impact_Stone = {"Combat", 5, 0.8, 2, 40}, SFX_Combat_Impact_Metal = {"Combat", 5, 0.8, 2, 40},
    SFX_Horse_Call_Whistle = {"Horse", 2, 1.0, 4, 60},
    SFX_Tack_Saddle_Seat_Leather = {"Tack", 3, 0.6, 1.5, 15},
    AMB_Town_Day_Loop = {"Ambience", 2, 0.2}, AMB_Fire_Camp_Loop = {"Ambience", 2, 0.8, 1.5, 15},
    UI_Focus_Move = {"UI", 3, 0.5}, UI_Select_Confirm = {"UI", 3, 0.6}, UI_Back_Cancel = {"UI", 3, 0.5},
    UI_Action_Disabled = {"UI", 3, 0.55}, UI_Inventory_Open = {"UI", 2, 0.5}, UI_Item_Pickup = {"UI", 4, 0.6},
    UI_Item_Equip = {"UI", 3, 0.6}, UI_Quest_Accept = {"UI", 3, 0.6}, UI_Quest_Update = {"UI", 3, 0.6},
    UI_Quest_Complete = {"UI", 2, 0.7},
}
-- 배경 음악: 로비, 라운드 평소, 라운드 마지막 30초. {파일, 볼륨}
Sound.Music = {
    Lobby = {"Audio/Music/MUS_Lobby_01.mp3", 0.22},
    Normal = {"Audio/Music/MUS_Game_Normal_01.mp3", 0.18},
    Final = {"Audio/Music/MUS_Game_Final_01.mp3", 0.24},
}
Sound.FinalSeconds = 30

local CanHear = NetMode ~= "DedicatedServer" and Audio ~= nil

function Sound.Path(Name, Variant)
    local Entry = Sound.Catalog[Name]
    if not Entry then return nil end
    return string.format("Audio/%s/%s_%02d.wav", Entry[1], Name, Variant or math.random(Entry[2]))
end

-- 이 화면에서만 냅니다. Location이 없으면 2D(귀 앞), 있으면 그 자리의 3D 소리입니다. 핸들을 돌려줍니다.
function Sound.Play(Name, Location, Options)
    if not CanHear then return nil end
    local Entry = Sound.Catalog[Name]
    local Path = Sound.Path(Name)
    if not Path then return nil end
    Options = Options or {}
    local Params = {Volume = (Options.Volume or 1) * Entry[3], Pitch = Options.Pitch or (0.95 + math.random() * 0.1),
                    Loop = Options.Loop, MinDistance = Entry[4], MaxDistance = Entry[5]}
    local Ok, Handle
    if Options.Actor then
        Ok, Handle = pcall(Audio.PlaySoundAttached, Path, Options.Actor, Params)
    elseif Location then
        Ok, Handle = pcall(Audio.PlaySoundAtLocation, Path, Location, Params)
    else
        Ok, Handle = pcall(Audio.PlaySound, Path, Params)
    end
    return Ok and Handle or nil
end

-- 판정에서 나는 소리입니다. 여기서 내고, 서버면 접속한 클라이언트에게도 보냅니다.
function Sound.Emit(Name, Location)
    Sound.Play(Name, Location)
    if NetworkAuthority and Location then
        table.insert(Sound.Events, {Id = Sound.NextId, Name = Name, Location = Location, Time = Sound.Clock})
        Sound.NextId = Sound.NextId + 1
    end
end

-- 사격 이펙트(빔·탄착)를 클라이언트에 보냅니다. From은 쏜 위치, To는 맞은 곳(안 맞았으면 최대 거리)입니다.
function Sound.EmitShot(PlayerId, From, To, Hit)
    if not NetworkAuthority then return end
    table.insert(Sound.Shots, {Id = Sound.NextId, PlayerId = PlayerId or 0, From = From, To = To, Hit = Hit, Time = Sound.Clock})
    Sound.NextId = Sound.NextId + 1
end

function Sound.TickEvents(DeltaTime)
    Sound.Clock = Sound.Clock + DeltaTime
    for _, List in ipairs({Sound.Events, Sound.Shots}) do
        while List[1] and Sound.Clock - List[1].Time > 1.5 do
            table.remove(List, 1)
        end
    end
end

-- 바닥 이름으로 발소리 재질을 고릅니다.
local Surfaces = {
    {"Wood", {"Floor", "Wood", "Plank", "Porch", "Stair", "Box", "Barrel", "Deck", "Bridge"}},
    {"Sand", {"Sand", "Dune"}},
    {"Rock", {"Rock", "Stone", "Mountain", "Cliff", "Concrete"}},
    {"Gravel", {"Gravel", "Road"}},
}

function Sound.Surface(Location, Ignored)
    local Hit = World.Raycast(Location + Vector.new(0, 0, 0.5), Vector.new(0, 0, -1), Ignored)
    if not (Hit.IsHit and Hit.Distance < 3 and Hit.Actor) then return "Dirt" end
    local Name = Hit.Actor:GetName()
    for _, Surface in ipairs(Surfaces) do
        for _, Word in ipairs(Surface[2]) do
            if Name:find(Word, 1, true) then return Surface[1] end
        end
    end
    return "Dirt"
end

-- 움직이는 캐릭터의 발소리입니다. Actors = {키 = 액터}. 듣는 사람에게서 먼 캐릭터는 건너뜁니다.
function Sound.TickFootsteps(DeltaTime, Actors, Listener)
    if not CanHear or DeltaTime <= 0 then return end
    local Seen = {}
    for Key, ActorRef in pairs(Actors) do
        if ActorRef:IsValid() then
            Seen[Key] = true
            local Here = ActorRef:GetActorLocation()
            local Step = Sound.Steps[Key]
            if not Step then
                Step = {Last = Here, Distance = 0}
                Sound.Steps[Key] = Step
            end
            local Moved = Vector.new(Here.x - Step.Last.x, Here.y - Step.Last.y, 0):Length()
            local Speed = Moved / DeltaTime
            Step.Last = Here
            if Speed < 0.4 or Speed > 9 or (Listener and (Here - Listener):Length() > 30) then
                Step.Distance = Speed < 0.4 and 0.45 or Step.Distance
            else
                Step.Distance = Step.Distance + Moved
                local Run = Speed > 2.8
                local Stride = Run and 1.45 or 0.8
                if Step.Distance >= Stride then
                    Step.Distance = 0
                    local Surface = Sound.Surface(Here, ActorRef)
                    Sound.Play("SFX_Player_Step_" .. (Run and "Run_" or "Walk_") .. Surface, Here)
                end
            end
        end
    end
    for Key in pairs(Sound.Steps) do
        if not Seen[Key] then Sound.Steps[Key] = nil end
    end
end

-- 지금 상황에 맞는 배경 음악을 고릅니다. 바뀔 때만 다시 틉니다.
function Sound.UpdateMusic()
    if not CanHear or not Audio.PlayMusic then return end
    local Round = Shared.Round or {}
    local Name = "Normal"
    if Config.IsLobby then
        Name = "Lobby"
    elseif Round.State == "Playing" and (Round.TimeLeft or math.huge) <= Sound.FinalSeconds then
        Name = "Final"
    end
    if Sound.MusicNow == Name then return end
    Sound.MusicNow = Name
    local Track = Sound.Music[Name]
    pcall(Audio.PlayMusic, Track[1], Track[2], true, 0)
end

-- 마을 소리와 음악을 깝니다. 시설 모닥불에는 불 소리를 붙입니다.
function Sound.StartAmbience()
    if not CanHear or Sound.Ambience then return end
    Sound.Ambience = {}
    Sound.Play("AMB_Town_Day_Loop", nil, {Loop = true, Pitch = 1})
    Sound.UpdateMusic()
    for _, ActorRef in ipairs(World.FindActorsByPrefix("Facility_Fire")) do
        Sound.Play("AMB_Fire_Camp_Loop", ActorRef:GetActorLocation(), {Loop = true, Pitch = 1})
    end
end

function Sound.TickAmbience(DeltaTime)
    -- 스크립트 실행 순서와 상관없이(클라이언트는 플레이어 스크립트가 먼저 시작될 수 있음) 첫 Tick에 깝니다.
    if not Sound.Ambience then Sound.StartAmbience() end
    if not Sound.Ambience then return end
    Sound.UpdateMusic()
end

Shared.Round = {State = "Waiting", TimeLeft = Config.TimeLimit, Winner = nil, Message = "", HintsGiven = 0, Number = 0, Final = false}
local Round = Shared.Round

local Game = {}
Shared.Game = Game

local function NoOp() end

local function Distance(A, B)
    return (A.Actor:GetActorLocation() - B.Actor:GetActorLocation()):Length()
end

local function Yaw(ActorRef)
    local Forward = ActorRef:GetActorTransform().Rotation:RotateVector(Vector.new(1, 0, 0))
    return math.atan2(Forward.y, Forward.x)
end

local function IsAlive(Entry)
    return Entry.Actor:IsValid()
end

------------------------------------------------------------------ 등록

-- 캐릭터 스크립트가 BeginPlay에서 부릅니다. Kind는 "Player" 또는 "NPC"입니다.
-- 돌려받은 Entry에 콜백(OnDown, OnGetUp, OnRoleChanged, OnSlapped, OnShaking)을 채우면 판정 결과를 받습니다.
function Game.Register(ActorRef, Kind)
    local Entry = {
        Actor = ActorRef,
        Id = ActorRef.UUID,
        Name = ActorRef:GetName(),
        Kind = Kind,
        Role = "None",          -- "Hider" | "Hunter" | "None"(일반 NPC)
        IsBot = false,
        Mesh = ActorRef:GetComponentByClass("USkeletalMeshComponent"),
        Marker = ActorRef:GetComponentByClass("UBillboardTextComponent"),
        Model = nil,
        Score = 0,
        Ammo = 0,
        AmmoRecover = 0,
        DownLeft = 0,
        Ragdoll = false,
        RecoverGrace = 0,
        Targeted = false,
        TargetArmLeft = 0,
        OnAttack = NoOp,
        PendingRole = nil,
        Cooldowns = {},
        Action = nil,           -- 하고 있는 동작 이름(시설·동작 선택).
        Facility = nil,
        IdleTime = 0,
        LastLocation = ActorRef:GetActorLocation(),
        Exposed = 0,
        Marked = 0,
        Noise = 0,
        Hint = nil,
        OnMistakenShot = NoOp, OnDown = NoOp, OnGetUp = NoOp, OnRoleChanged = NoOp, OnSlapped = NoOp, OnShaking = NoOp,
    }

    if Entry.Marker then
        Entry.Marker:SetText("")
        Entry.Marker:SetHiddenInGame(true)
    end

    if Characters[Entry.Id] == nil then
        table.insert(Order, Entry.Id)
    end
    Characters[Entry.Id] = Entry
    return Entry
end

function Game.Find(ActorRef)
    if ActorRef == nil or not ActorRef:IsValid() then
        return nil
    end
    return Characters[ActorRef.UUID]
end

-- 등록 순서대로 살아 있는 캐릭터를 돕니다. Filter가 있으면 true인 것만.
function Game.Each(Filter)
    local Index = 0
    return function()
        while true do
            Index = Index + 1
            local Id = Order[Index]
            if Id == nil then
                return nil
            end
            local Entry = Characters[Id]
            if Entry and IsAlive(Entry) and (Filter == nil or Filter(Entry)) then
                return Entry
            end
        end
    end
end

function Game.LocalPlayer()
    for Entry in Game.Each(function(E) return E.Kind == "Player" end) do
        return Entry
    end
    return nil
end

function Game.CooldownLeft(Entry, Name)
    return math.max(0, Entry.Cooldowns[Name] or 0)
end

local function IsDown(Entry)
    return Entry.DownLeft > 0
end
Game.IsDown = IsDown

------------------------------------------------------------------ 역할과 상태

local function SetRole(Entry, Role)
    Entry.Role = Role
    Entry.Aiming = false
    Entry.Ammo = Role == "Hunter" and Config.StartAmmo or 0
    Entry.AmmoRecover = 0
    Entry.Cooldowns = {}
    Entry.Exposed, Entry.Marked, Entry.Noise, Entry.IdleTime = 0, 0, 0, 0
    -- 하이더일 때 받은 타깃 표식이 헌터가 된 뒤에도 남아 NPC에게 맞지 않도록 지웁니다.
    if Game.ClearTarget then Game.ClearTarget(Entry) end
    Entry.OnRoleChanged(Entry, Role)
end

-- 모델마다 다른 Mixamo 접두사를 한 번 찾아 저장합니다. 변장 시 Model이 바뀌면 다시 찾습니다.
local function Bone(Entry, Part)
    if Entry.BoneModel ~= Entry.Model then
        Entry.Bones, Entry.BoneModel = {}, Entry.Model
    end
    Entry.Bones = Entry.Bones or {}
    if Entry.Bones[Part] == nil and Entry.Mesh then
        for Index = -1, 9 do
            local Name = (Index < 0 and "" or ("mixamorig" .. (Index == 0 and "" or Index) .. ":")) .. Part
            if Entry.Mesh:GetBoneWorldTransform(Name) then Entry.Bones[Part] = Name; break end
        end
    end
    return Entry.Bones[Part] and Entry.Mesh:GetBoneWorldTransform(Entry.Bones[Part]) or nil
end

Game.Bone = Bone

local function EndRagdoll(Entry)
    if not Entry.Ragdoll then return end
    local Hips = Bone(Entry, "Hips")
    Entry.Mesh:SetRagdoll(false)
    if Entry.Capsule then Entry.Capsule:SetCollisionMode(Entry.CapsuleMode or 3) end
    -- 캡슐은 쓰러진 동안 제자리에 있으므로, 기상 시 몸이 실제로 쓰러진 위치의 땅 위로 옮깁니다.
    -- World.Raycast는 랜드스케이프를 높이 0 평판으로 보므로, 캡슐을 몸 위에서 아래로 스윕해 땅을 찾습니다.
    if Hips then
        local Before = Entry.Actor:GetActorLocation()
        Entry.Actor:SetActorLocation(Hips.Location + Vector.new(0, 0, 1.5))
        local _, Hit = Entry.Actor:AddActorWorldOffset(Vector.new(0, 0, -4), true)
        if Hit.StartPenetrating or not Hit.BlockingHit then
            Entry.Actor:SetActorLocation(Before)
        end
    end
    Entry.Ragdoll = false
    Entry.RecoverGrace = Config.RagdollRecoverGrace
end

local function StartRagdoll(Entry, Attacker)
    if Entry.Ragdoll then return end

    Entry.Capsule = Entry.Capsule or Entry.Actor:GetComponentByClass("UCapsuleComponent")
    if Entry.Capsule then
        Entry.CapsuleMode = Entry.Capsule:GetCollisionMode()
        Entry.Capsule:SetCollisionMode(0)
    end
    Entry.Ragdoll = Entry.Mesh ~= nil and Entry.Mesh:SetRagdoll(true)
    if not Entry.Ragdoll then
        if Entry.Capsule then Entry.Capsule:SetCollisionMode(Entry.CapsuleMode or 3) end
        return
    end
    local Hips = Bone(Entry, "Hips")
    if Hips and Attacker then
        local Direction = Entry.Actor:GetActorLocation() - Attacker.Actor:GetActorLocation()
        Direction = Vector.new(Direction.x, Direction.y, 0)
        if Direction:Length() > 0.01 then
            Entry.Mesh:AddImpulseToBody(Entry.Bones.Hips, Direction:Normalized() * 2.5 + Vector.new(0, 0, 1.2), true)
        end
    end
end

function Game.ClearTarget(Entry)
    if Entry.TargetDecal and Entry.TargetDecal:IsValid() then World.DestroyActor(Entry.TargetDecal) end
    Entry.TargetDecal, Entry.TargetRotationOffset = nil, nil
    Entry.Targeted, Entry.TargetArmLeft = false, 0
end

function Game.PlayKickCameraShake(Target)
    local Shake = Config.KickCameraShake
    if World.StartCameraShake then
        World.StartCameraShake(Target, Shake.Duration, Shake.Frequency, Shake.LocationAmplitude, Shake.RotationAmplitude, Shake.BlendIn, Shake.BlendOut)
    end
end

local function KnockDown(Entry, Seconds, Reason, Ragdoll, Attacker)
    Game.LeaveFacility(Entry)
    Entry.Action, Entry.ActionTimeLeft = nil, nil
    Entry.AngryAfterRecovery = Entry.Kind == "NPC" and Entry.Role == "None" and (Reason == "Shot" or Reason == "Slapped")
    Entry.DownLeft = Seconds
    Entry.Aiming = false
    Entry.KnockX, Entry.KnockY = 0, 0
    if Attacker and Attacker.Actor and Attacker.Actor:IsValid() then
        local Away = Entry.Actor:GetActorLocation() - Attacker.Actor:GetActorLocation()
        local Length = Vector.new(Away.x, Away.y, 0):Length()
        if Length > 0.01 then Entry.KnockX, Entry.KnockY = Away.x / Length, Away.y / Length end
    end
    if Ragdoll then StartRagdoll(Entry, Attacker) end
    Sound.Emit("SFX_Player_Land_Heavy_Dirt", Entry.Actor:GetActorLocation())
    Entry.OnDown(Entry, Seconds, Reason)

    if Entry.Kind == "Player" and (Reason == "Slapped" or Reason == "NpcAttack") then
        if NetworkAuthority then Entry.KickHitId = (Entry.KickHitId or 0) + 1 end
        if NetMode ~= "DedicatedServer" then Game.PlayKickCameraShake(Entry.Actor) end
    end
end

local function IsEmoteActive(Entry)
    return Entry.Action ~= nil and Entry.Facility == nil and Entry.Action ~= "WesternInteraction"
end

function Game.SetAction(Entry, Name)
    Entry.Action = Name
    if IsEmoteActive(Entry) then Entry.IdleTime = 0 end
end

------------------------------------------------------------------ 시설

local function LoadFacilities()
    Facilities = {}
    for _, ActorRef in ipairs(World.FindActorsByPrefix("Facility_")) do
        local Kind = ActorRef:GetName():match("^Facility_([^_]+)")
        local Definition = Kind and Config.Facilities[Kind]
        if Definition then
            local Pose = ActorRef:GetActorTransform()
            local BaseYaw = Yaw(ActorRef)
            local Slots = {}
            for Index, Slot in ipairs(Definition.Slots) do
                local Offset = Pose.Rotation:RotateVector(Vector.new(Slot.Offset[1], Slot.Offset[2], 0))
                Slots[Index] = {
                    Location = Vector.new(Pose.Location.x + Offset.x, Pose.Location.y + Offset.y, Pose.Location.z),
                    Yaw = BaseYaw + math.rad(Slot.Yaw),
                    User = nil,
                }
            end
            table.insert(Facilities, {Actor = ActorRef, Kind = Kind, Label = Definition.Label, Animation = Definition.Animation, Slots = Slots})
        end
    end
end

local function FindFacilitySlot(Entry, Location, Range)
    local Here = Location or Entry.Actor:GetActorLocation()
    local Best, BestFacility, BestDistance = nil, nil, Range or Config.FacilityRange
    local BestFree = false
    for _, Facility in ipairs(Facilities) do
        for _, Slot in ipairs(Facility.Slots) do
            local Free = Slot.User == nil or Slot.User == Entry
                or not IsAlive(Slot.User) or Slot.User.Facility ~= Slot
            local CanTake = not Free and Entry.Kind == "Player" and Slot.User.Kind == "NPC"
            local D = Vector.new(Slot.Location.x - Here.x, Slot.Location.y - Here.y, 0):Length()
            local PreferFree = D == BestDistance and Best and Free and not BestFree
            local SameFloor = Entry.Kind ~= "Player" or math.abs(Here.z - Slot.Location.z - 0.9) < 0.6
            if SameFloor and (Free or CanTake) and (D < BestDistance or PreferFree) then
                Best, BestFacility, BestDistance = Slot, Facility, D
                BestFree = Free
            end
        end
    end

    return Best, BestFacility
end

function Game.IsWesternFacilityApproachClear(Actor, Location, Destination, Occupant)
    if not Actor.SweepLocation or not Actor:SweepLocation(Location, Destination, Occupant).BlockingHit then
        return true
    end
    if not Occupant or not World.Raycast then return false end

    -- A capsule sweep can still hit the occupant in an editor using the older binding.
    -- Only accept the blocked approach if the occupant is the first thing in sight.
    local Offset = Occupant:GetActorLocation() - Location
    local Distance = Offset:Length()
    if Distance < 0.001 then return true end
    local Hit = World.Raycast(Location, Offset * (1 / Distance), Actor, Distance)
    local HitId = Hit.IsHit and Hit.Actor and Hit.Actor.UUID
    return HitId and HitId == Occupant.UUID
end

function Game.StepFacilityApproach(Actor, Approach, DeltaTime)
    local Step = math.min(DeltaTime, 0.05)
    local Pose = Actor:GetActorTransform()
    local Offset = Approach.Location - Pose.Location
    local Horizontal = Vector.new(Offset.x, Offset.y, 0):Length()
    local Distance = Offset:Length()
    local Forward = Pose.Rotation:RotateVector(Vector.new(1, 0, 0))
    local Yaw = math.atan2(Forward.y, Forward.x)
    local TargetYaw = Horizontal > 0.035 and math.atan2(Offset.y, Offset.x) or Approach.Yaw
    local Turn = (TargetYaw - Yaw + math.pi) % (2 * math.pi) - math.pi
    if Distance <= 0.004 and math.abs(Turn) <= 0.005 then return 0, true end
    if Step <= 0 then return 0, false end

    local MaxTurn = 8 * Step
    local AppliedTurn = Turn * (1 - math.exp(-22 * Step))
    Pose.Rotation = Quat.new(UnitZ, Yaw + math.max(-MaxTurn, math.min(MaxTurn, AppliedTurn)))

    local Speed = 0
    if Distance > 0.004 then
        local Acceleration = 8
        Approach.Speed = math.min(1.55, math.sqrt(2 * Acceleration * Distance), (Approach.Speed or 0) + Acceleration * Step)
        local Fraction = math.min(1, Approach.Speed * Step / Distance)
        local Next = Pose.Location + Offset * Fraction
        local Hit = Actor:SweepLocation(Pose.Location, Next, Approach.Ignored)
        if Hit.StartPenetrating or Hit.BlockingHit then return nil, false end
        Pose.Location = Next
        Speed = Horizontal * Fraction / Step
    end
    if not Actor:SetActorTransform(Pose) then return nil, false end
    return Speed, false
end

function Game.BeginWesternFacilityYield(Npc, Facility, Player, Exit)
    local Actor = Npc.Actor
    local Movement = Actor:GetComponentByClass("UCharacterMovementComponent")
    if Movement then Movement:StopCharacterMovement() end
    if Npc.WesternTree then Npc.WesternTree:SetPatrolPaused(true) end
    local PlayerLocation = Player.Actor:GetActorLocation()
    local TowardPlayer = PlayerLocation - Facility.Position
    local Forward = Vector.new(TowardPlayer.x, TowardPlayer.y, 0)
    Forward = Forward:Length() > 0.05 and Forward:Normalized() or Vector.new(1, 0, 0)
    local Side = Vector.new(-Forward.y, Forward.x, 0)
    local Yield = {Owner = Npc, Facility = Facility, Waiting = true, StandTime = Exit and Exit.Duration or 0,
        PlayerLocation = PlayerLocation, Directions = {Side, Side * -1, Forward * -1}}
    Npc.WesternFacilityYield, Facility.Yield = Yield, Yield
    if Exit and Npc.OnWesternFacilityYieldAnimation then
        Npc.OnWesternFacilityYieldAnimation(Exit.Animation, false)
    end
end

function Game.UpdateWesternFacilityYield(Npc, DeltaTime)
    local Yield = Npc.WesternFacilityYield
    if not Yield then return false end
    local Actor = Npc.Actor
    local Down = IsDown(Npc)
    if not Down then
        if Yield.StandTime > 0 then
            Yield.StandTime = Yield.StandTime - DeltaTime
            return true
        end
        local Location = Actor:GetActorLocation()
        local Facility = Yield.Facility
        if not Yield.Destination then
            local Center = Vector.new(Facility.Position.x, Facility.Position.y, Location.z)
            for _, Direction in ipairs(Yield.Directions) do
                local Candidate = Center + Direction * 1.1
                local FromPlayer = Candidate - Yield.PlayerLocation
                if Vector.new(FromPlayer.x, FromPlayer.y, 0):Length() >= 0.8
                    and not Actor:SweepLocation(Location, Candidate, Facility.SeatActor).BlockingHit then
                    Yield.Destination = Candidate
                    local Offset = Candidate - Location
                    local Pose = Actor:GetActorTransform()
                    Pose.Rotation = Quat.new(UnitZ, math.atan2(Offset.y, Offset.x))
                    Actor:SetActorTransform(Pose)
                    if Npc.OnWesternFacilityYieldAnimation then
                        Npc.OnWesternFacilityYieldAnimation("Animations/ActionAdventure/walking.masset", true)
                    end
                    break
                end
            end
        end
        if Yield.Destination then
            local Offset = Yield.Destination - Location
            local Remaining = Offset:Length()
            local Step = math.min(Remaining, 1.55 * DeltaTime)
            if Remaining <= 0.001 then
                Yield.Cleared = true
            else
                local Next = Location + Offset * (Step / Remaining)
                -- The seat can intersect the aligned NPC pose. Sweep against the rest of the scene.
                if not Actor:SweepLocation(Location, Next, Facility.SeatActor).BlockingHit then
                    Actor:SetActorLocation(Next)
                    if Step < Remaining then return true end
                    Yield.Cleared = true
                end
            end
        end
    end
    Yield.Waiting = false
    Npc.WesternFacilityYield = nil
    if Yield.Facility.Yield == Yield then Yield.Facility.Yield = nil end
    if Npc.WesternTree and not Down then Npc.WesternTree:SetPatrolPaused(false) end
    return true
end

function Game.YieldNpcFacility(Npc, Position, Player)
    local Actor = Npc.Actor
    local Movement = Actor:GetComponentByClass("UCharacterMovementComponent")
    if Movement then Movement:StopCharacterMovement() end
    if Npc.OnFacilityTaken then Npc.OnFacilityTaken() end

    local Start = Actor:GetActorLocation()
    local PlayerLocation = Player.Actor:GetActorLocation()
    local TowardPlayer = Vector.new(PlayerLocation.x - Position.x, PlayerLocation.y - Position.y, 0)
    local DistanceToPlayer = TowardPlayer:Length()
    local Forward = DistanceToPlayer > 0.05 and TowardPlayer * (1 / DistanceToPlayer) or Vector.new(1, 0, 0)
    local Side = Vector.new(-Forward.y, Forward.x, 0)
    local Center = Vector.new(Position.x, Position.y, Start.z)
    for _, Direction in ipairs({Side, Side * -1, Forward * -1, Forward}) do
        local Destination = Center + Direction * 0.95
        local Offset = Destination - PlayerLocation
        if Vector.new(Offset.x, Offset.y, 0):Length() >= 0.65 then
            local Moved, Hit = Actor:SetActorLocation(Destination, true)
            if Moved and not Hit.BlockingHit then return end
            if Hit.StartPenetrating and World.TraceNavigation then
                -- Seated poses can start with the capsule inside the furniture.
                local Feet = Vector.new(Destination.x, Destination.y, Position.z)
                local PlayerFeet = Vector.new(PlayerLocation.x, PlayerLocation.y, Position.z)
                if World.TraceNavigation(PlayerFeet, Feet, 0.45) == 1 then
                    Actor:SetActorLocation(Destination)
                    local _, Probe = Actor:AddActorWorldOffset(Vector.new(0, 0, 0.03), true)
                    if not Probe.BlockingHit then
                        Actor:SetActorLocation(Destination)
                        return
                    end
                end
            end
            Actor:SetActorLocation(Start)
        end
    end
end

-- 가장 가까운 자리를 선택하며, 플레이어는 주민이 사용 중인 자리도 넘겨받을 수 있습니다.
-- Location.z는 발 위치이며 캐릭터 원점은 캡슐 중심입니다.
function Game.TryUseFacility(Entry, Range)
    if IsDown(Entry) then return nil end
    local Best, BestFacility = FindFacilitySlot(Entry, nil, Range)
    if Best == nil then return nil end

    local Previous = Best.User
    local Displaced = Previous and Previous.Kind == "NPC" and Previous.Facility == Best
        and Entry.Kind == "Player" and IsAlive(Previous)
    if Displaced then
        Game.LeaveFacility(Previous)
        Game.YieldNpcFacility(Previous, Best.Location, Entry)
    end
    Game.LeaveFacility(Entry)
    Best.User = Entry
    Entry.Facility = Best
    local Capsule = Entry.Actor:GetComponentByClass("UCapsuleComponent")
    local HalfHeight = Capsule and Capsule:GetCapsuleHalfHeight() or 0.9
    local Destination = Best.Location + Vector.new(0, 0, HalfHeight)
    local Interaction = {Location = Best.Location, Yaw = Best.Yaw, Animation = BestFacility.Animation, Kind = BestFacility.Kind, Label = BestFacility.Label}
    if Entry.Kind == "Player" then
        Entry.FacilityApproach = {Location = Destination, Yaw = Best.Yaw, Kind = BestFacility.Kind, Animation = BestFacility.Animation}
        return Interaction
    end
    local Pose = Entry.Actor:GetActorTransform()
    Pose.Location = Destination
    Pose.Rotation = Quat.new(UnitZ, Best.Yaw)
    Entry.Actor:SetActorTransform(Pose)
    -- 서버의 이동 감지가 자리 정렬 자체를 이동 취소로 처리하지 않도록 합니다.
    Entry.LastLocation = Pose.Location
    Game.SetAction(Entry, BestFacility.Kind)
    return Interaction
end

-- 안내 UI도 실제 이용과 같은 자리 판정을 사용합니다. 상태나 위치는 바꾸지 않습니다.
function Game.NearbyFacility(Entry, Location)
    local Best, BestFacility = FindFacilitySlot(Entry, Location)
    if Best == nil then
        return nil
    end
    return {Kind = BestFacility.Kind, Label = BestFacility.Label, Animation = BestFacility.Animation, Yaw = Best.Yaw}
end

function Game.CopyFacilityAction(Entry)
    return Game.TryUseFacility(Entry)
end

function Game.UpdateFacilityApproach(Entry, DeltaTime)
    local Approach = Entry.FacilityApproach
    local Speed, Arrived = Game.StepFacilityApproach(Entry.Actor, Approach, DeltaTime)
    if not Speed then
        Game.LeaveFacility(Entry)
    elseif Arrived then
        Entry.FacilityApproach = nil
        Game.SetAction(Entry, Approach.Kind)
        return Speed, Approach.Animation
    end
    return Speed
end

-- 시설 이용 위치 목록입니다(NPC AI가 목적지로 고를 때 사용). 각 항목: {Kind, Location, Yaw, Free}
function Game.FacilitySlots()
    local Result = {}
    for _, Facility in ipairs(Facilities) do
        for _, Slot in ipairs(Facility.Slots) do
            table.insert(Result, {Kind = Facility.Kind, Label = Facility.Label, Location = Slot.Location, Yaw = Slot.Yaw,
                                  Free = Slot.User == nil or Slot.User.Facility ~= Slot})
        end
    end
    return Result
end

function Game.LeaveFacility(Entry)
    local Town = Shared.Western
    if Entry.Kind == "Player" and Town then
        if Town.Jobs and Town.Jobs[Entry.Id] then Town.Release(Entry) end
        Entry.WesternRecovery = nil
    end
    if Entry.NetworkFacilityAnimation then
        Entry.NetworkFacilityAnimation, Entry.NetworkFacilityPhase, Entry.Animation = nil, nil, nil
    end
    Entry.FacilityApproach = nil
    if Entry.Facility then
        if Entry.Facility.User == Entry then
            Entry.Facility.User = nil
        end
        Entry.Facility = nil
        Entry.Action = nil
    end
end

local function NetworkNotice(Entry, Message)
    Entry.Notice = Message
    Entry.NoticeId = (Entry.NoticeId or 0) + 1
end

local FacilityWalkAnimation = "Characters/Ch38_nonPBR/Animations/walking.masset"

local function GetNetworkTown()
    local Town = Shared.Western
    if Town and Town.Ready and Town.NetworkPlayerTick then return Town end
end

local function UpdateNetworkFacility(Entry, DeltaTime, Pressed)
    local Town = GetNetworkTown()
    local Animation, Loop, Phase, Speed = nil, true, nil, nil
    if Town and (Pressed or Town.Jobs[Entry.Id] or Entry.WesternRecovery) then
        Animation, Loop, Phase, Speed = Town.NetworkPlayerTick(Entry, DeltaTime, Pressed)
        if Speed and not Pressed and not Town.Jobs[Entry.Id] then
            NetworkNotice(Entry, "시설 자리까지 이동할 수 없습니다")
        end
    elseif Entry.FacilityApproach then
        Speed, Animation = Game.UpdateFacilityApproach(Entry, DeltaTime)
        if not Speed then NetworkNotice(Entry, "시설 자리까지 이동할 수 없습니다") end
    end

    if not Animation and Speed and Speed > 0.035 then
        Animation, Loop = FacilityWalkAnimation, true
    end
    if Animation then
        if Entry.Animation ~= Animation or Entry.NetworkFacilityPhase ~= Phase then
            Entry.AnimationId = (Entry.AnimationId or 0) + 1
        end
        Entry.Animation, Entry.AnimationLoop = Animation, Loop ~= false
        Entry.NetworkFacilityAnimation, Entry.NetworkFacilityPhase = true, Phase
    elseif Entry.NetworkFacilityAnimation and (not Entry.Facility or Entry.FacilityApproach) then
        Entry.NetworkFacilityAnimation, Entry.NetworkFacilityPhase, Entry.Animation = nil, nil, nil
    end
end

------------------------------------------------------------------ 헌터 행동

-- 총알이 처음 맞는 것을 찾습니다. 쓰러진 캐릭터는 지나칩니다.
-- 쓰러진 사람은 맞혀도 아무 일이 없으므로, 누워 있는 몸이 뒤에 있는 사람을 가리지 않게 합니다.
-- 돌려주는 Hit의 Distance는 Origin부터 잰 거리입니다.
function Game.TraceShot(Shooter, Origin, Direction)
    local Start, Ignored, Travelled = Origin, Shooter.Actor, 0
    for _ = 1, 16 do
        local Hit = World.Raycast(Start, Direction, Ignored)
        if not Hit.IsHit then break end
        local Entry = Game.Find(Hit.Actor)
        if Entry == nil or (Entry ~= Shooter and not IsDown(Entry)) then
            return {IsHit = true, Actor = Hit.Actor, Position = Hit.Position, Distance = Travelled + Hit.Distance}, Entry
        end
        -- 맞은 몸을 빼고 그 바로 뒤에서 다시 쏩니다.
        local Step = Hit.Distance + 0.01
        Start, Ignored, Travelled = Start + Direction * Step, Hit.Actor, Travelled + Step
    end
    return {IsHit = false}, nil
end

-- 총알 하나를 씁니다. Origin/Direction은 보통 카메라 위치와 시선입니다. 맞힌 Entry를 돌려줍니다.
function Game.RequestShoot(Shooter, Origin, Direction)
    if (Round.State ~= "Playing" and Round.State ~= "Lobby") or Shooter.Role ~= "Hunter" or IsDown(Shooter) or Shooter.Ammo <= 0 then
        return nil
    end

    if not Config.IsLobby then
        Shooter.Ammo = Shooter.Ammo - 1
    end
    local Hit, Target = Game.TraceShot(Shooter, Origin, Direction)
    Sound.EmitShot(Shooter.PlayerId, Origin, Origin + Direction * (Hit.IsHit and Hit.Distance or 80), Hit.IsHit)
    Sound.Emit(Shooter.Kind == "Player" and "SFX_Combat_Revolver_Shot_Player" or "SFX_Combat_Revolver_Shot_NPC",
        Shooter.Actor:GetActorLocation() + Vector.new(0, 0, 1.2))
    if Hit.IsHit and Target == nil and Hit.Position then
        local Material = ({Wood = "Wood", Rock = "Stone", Gravel = "Stone"})[Sound.Surface(Hit.Position + Vector.new(0, 0, -0.4))] or "Dirt"
        local Name = Hit.Actor and Hit.Actor:GetName() or ""
        if Name:find("Metal", 1, true) or Name:find("Pail", 1, true) or Name:find("Lantern", 1, true) then Material = "Metal"
        elseif Name:find("Wood", 1, true) or Name:find("Barrel", 1, true) or Name:find("Fence", 1, true) then Material = "Wood" end
        Sound.Emit("SFX_Combat_Impact_" .. Material, Hit.Position)
    end
    if Target == nil or Target == Shooter or IsDown(Target) then
        return nil
    end

    if Target.Role == "Hider" then
        Shooter.Score = Shooter.Score + Config.CatchScore
        -- 포획 시점에 이미 코치인 참가자 모두에게 지급합니다.
        -- 포획된 교육생은 기상 후 기본 탄약으로 코치가 됩니다.
        for Coach in Game.Each(function(E) return E.Role == "Hunter" end) do
            Coach.Ammo = Coach.Ammo + Config.AmmoPerCatch
        end
        Target.Score, Target.TotalScore = 0, 0 -- 포획 즉시 이전 역할 점수 소멸(마지막 포획도 포함)
        Target.PendingRole = "Hunter"
        KnockDown(Target, Config.RagdollTime, "Caught", true, Shooter)
    elseif Config.IsLobby and Round.State == "Lobby" and Target.Kind == "Player" then
        -- 로비 사격 연습: 다른 플레이어를 맞히면 쓰러뜨립니다(점수·역할 변화 없음).
        KnockDown(Target, Config.RagdollTime, "Shot", true, Shooter)
    elseif Target.Role == "None" then
        -- 일반 시민도 먼저 쓰러지고, 기상 동작이 끝난 뒤 한 번 화냅니다.
        KnockDown(Target, Config.RagdollTime, "Shot", true, Shooter)
    end
    -- 헌터끼리는 맞아도 아무 일도 없습니다.

    return Target
end

-- T 수동 거리 힌트: 사용한 코치에게만 최근접 미포획 교육생의 거리 단계를 보여줍니다.
function Game.DistanceHintText(Hunter)
    local Nearest = math.huge
    for Hider in Game.Each(function(E) return E.Role == "Hider" and E.PendingRole == nil end) do
        Nearest = math.min(Nearest, Distance(Hunter, Hider))
    end
    return Nearest <= Config.HintRange.Warm and "Warm" or Nearest <= Config.HintRange.Normal and "Normal" or "Cold"
end

function Game.RequestDistanceHint(Hunter)
    if Round.State ~= "Playing" or Hunter.Role ~= "Hunter" or IsDown(Hunter)
        or Game.CooldownLeft(Hunter, "Mark") > 0 then return nil end
    Hunter.Hint = {Text = Game.DistanceHintText(Hunter), Left = Config.HintShowTime}
    Hunter.Cooldowns.Mark = Config.HintCooldown -- 기존 네트워크 쿨타임 필드와 호환
    return Hunter.Hint
end

------------------------------------------------------------------ 하이더 행동

-- 앞쪽 가장 가까운 인물을 때립니다. 헌터를 맞혔을 때만 재사용 대기시간을 씁니다.
function Game.RequestSlap(Slapper, Direction)
    -- 로비에서는 역할과 상관없이 발차기 연습을 할 수 있고 쿨타임도 없습니다.
    local Lobby = Config.IsLobby and Round.State == "Lobby"
    if (Round.State ~= "Playing" and not Lobby) or (Slapper.Role ~= "Hider" and not Lobby) or IsDown(Slapper) or Game.CooldownLeft(Slapper, "Slap") > 0 then
        return nil
    end

    local Here = Slapper.Actor:GetActorLocation()
    Sound.Emit("SFX_Tack_Rein_Pull", Here + Vector.new(0, 0, 0.9))
    local Forward = Direction or Slapper.Actor:GetActorTransform().Rotation:RotateVector(Vector.new(1, 0, 0))
    local Target, Best = nil, Config.SlapRange
    for Entry in Game.Each(function(E) return E ~= Slapper and not IsDown(E) end) do
        local Offset = Entry.Actor:GetActorLocation() - Here
        Offset = Vector.new(Offset.x, Offset.y, 0)
        local D = Offset:Length()
        if D < Best and D > 0.01 and (Offset.x * Forward.x + Offset.y * Forward.y) / D > 0.5 then
            Target, Best = Entry, D
        end
    end

    if Target == nil then
        return nil
    end

    if Target.Role == "Hunter" and not Lobby then
        Slapper.Cooldowns.Slap = Config.SlapCooldown
    end
    Sound.Emit("SFX_Prop_Crate_SetDown", Target.Actor:GetActorLocation() + Vector.new(0, 0, 1))
    KnockDown(Target, Config.RagdollTime, "Slapped", true, Slapper)
    return Target
end

local function HasLineOfSight(A, B)
    local From = A.Actor:GetActorLocation()
    local Delta = B.Actor:GetActorLocation() - From
    local D = Delta:Length()
    if D < 0.01 then return true end
    local Hit = World.Raycast(From, Delta:Normalized(), A.Actor)
    return not Hit.IsHit or Hit.Actor == B.Actor or (Hit.Actor and Game.Find(Hit.Actor) == B) or Hit.Distance >= D - 0.1
end

function Game.TargetPose(Entry)
    local Pose = Transform.new()
    local ActorPose = Entry.Actor:GetActorTransform()
    local Spine = Bone(Entry, "Spine2") or Bone(Entry, "Spine1") or Bone(Entry, "Spine")
    local Rotation = ActorPose.Rotation
    if Spine then
        if Entry.TargetRotationOffset == nil or Entry.TargetModel ~= Entry.Model then
            Entry.TargetRotationOffset = Spine.Rotation:Inverse() * Rotation
            Entry.TargetModel = Entry.Model
        end
        Rotation = (Spine.Rotation * Entry.TargetRotationOffset):Normalized()
    end
    Pose.Rotation = Rotation
    Pose.Location = (Spine and Spine.Location or (ActorPose.Location + Vector.new(0, 0, 0.4)))
        + Rotation:RotateVector(Vector.new(-0.15, 0, 0))
    return Pose
end

-- 하이더 우클릭: 가까운 대상의 등 뒤에서만 타깃설정. 표시를 다시 붙여 활성화 시간을 늦출 수 없습니다.
function Game.RequestTarget(Hider, Direction)
    if Round.State ~= "Playing" or Hider.Role ~= "Hider" or IsDown(Hider) then return nil end
    local Here = Hider.Actor:GetActorLocation()
    local Facing = Direction or Hider.Actor:GetActorTransform().Rotation:RotateVector(Vector.new(1, 0, 0))
    local Target, Best = nil, Config.TargetRange
    for Entry in Game.Each(function(E) return E ~= Hider and not IsDown(E) and not E.Targeted end) do
        local Offset = Entry.Actor:GetActorLocation() - Here
        local D = Offset:Length()
        local Forward = Entry.Actor:GetActorTransform().Rotation:RotateVector(Vector.new(1, 0, 0))
        if D > 0.01 and D < Best and (Offset.x * Facing.x + Offset.y * Facing.y) / D > 0.5
            and (Offset.x * Forward.x + Offset.y * Forward.y) / D > 0.5 and HasLineOfSight(Hider, Entry) then
            Target, Best = Entry, D
        end
    end
    if not Target then return nil end
    if NetMode ~= "DedicatedServer" then
        Target.TargetDecal = World.SpawnDecal("Target_" .. Target.Id, Config.TargetTexture, Game.TargetPose(Target), Config.TargetExtent)
        if not Target.TargetDecal and not NetworkAuthority then return nil end
    end
    Target.Targeted, Target.TargetArmLeft = true, Config.TargetArmTime
    if Target.Role == "Hunter" then Hider.Score = Hider.Score + Config.TargetScore end
    return Target
end

-- 타깃설정 결과 안내 문구입니다. 코치에게 붙이면 점수도 알려 줍니다.
function Game.TargetMessage(Target)
    if not Target then return "가까운 상대의 등 뒤에서 타깃설정하세요" end
    if Target.Role == "Hunter" then return string.format("코치에게 메롱! +%d점 / 10초 뒤 근처 NPC가 공격해요", Config.TargetScore) end
    return "타깃설정 완료! 10초 뒤 근처 NPC가 공격해요"
end

-- 군중 AI 연동점: 걷기/시설 이용 중 매 Tick 호출합니다. 공격한 프레임에는 AI 이동을 멈춰 주세요.
function Game.TryNpcAttack(Npc)
    if Round.State ~= "Playing" or Npc.Kind ~= "NPC" or Npc.Role ~= "None" or IsDown(Npc)
        or Game.CooldownLeft(Npc, "NpcAttack") > 0 then return nil end
    local Target, Best = nil, Config.NpcAttackRange
    for Entry in Game.Each(function(E)
        return E ~= Npc and E.Targeted and E.TargetArmLeft <= 0 and not IsDown(E) and E.RecoverGrace <= 0
    end) do
        local D = Distance(Npc, Entry)
        if D < Best and HasLineOfSight(Npc, Entry) then Target, Best = Entry, D end
    end
    if not Target then return nil end
    Game.LeaveFacility(Npc)
    Npc.Cooldowns.NpcAttack = Config.NpcAttackCooldown
    Npc.OnAttack(Npc, Target)
    KnockDown(Target, Config.RagdollTime, "NpcAttack", true, Npc)
    -- 시민에게 한 번 차이면 메롱 데칼을 지워, 일어난 뒤 다시 맞는 일이 없게 합니다.
    Game.ClearTarget(Target)
    return Target
end

-- 지금 모델을 뺀 나머지 중 하나를 고릅니다.
local function PickOtherModel(Current)
    local Choices = {}
    for _, Model in ipairs(Config.Models) do
        if Model ~= Current then
            table.insert(Choices, Model)
        end
    end
    return Choices[math.random(#Choices)] or Current
end

-- 모델을 바꾸고 메시도 바로 갈아입힙니다. 클라이언트는 스냅숏의 모델 이름으로 따라 바꿉니다.
function Game.ApplyModel(Entry, Model)
    if not Model then return nil end
    Entry.Model = Model
    if Entry.Mesh and Entry.Mesh.SetSkeletalMesh then
        Entry.Mesh:SetSkeletalMesh("Characters/" .. Model .. "/" .. Model .. ".masset", "Characters/" .. Model .. "/" .. Model .. "_Skeleton.masset")
    end
    return Model
end

-- 라운드를 시작할 때 플레이어(헌터·하이더 모두)를 무작위 아바타로 입힙니다.
function Game.RandomizeModel(Entry)
    return Game.ApplyModel(Entry, Config.Models[math.random(#Config.Models)])
end

-- 다른 모델로 갈아입습니다(헌터·하이더 모두). 돌려준 모델 이름으로 캐릭터 스크립트가 메시를 바꿉니다.
function Game.RequestDisguise(Entry)
    if Round.State ~= "Playing" or (Entry.Role ~= "Hider" and Entry.Role ~= "Hunter") or IsDown(Entry) or Game.CooldownLeft(Entry, "Disguise") > 0 then
        return nil
    end

    local Model = PickOtherModel(Entry.Model)
    Entry.Model = Model
    Entry.Cooldowns.Disguise = Config.DisguiseCooldown
    return Model
end

-- 제자리에서 소리를 냅니다. 가까운 헌터가 있을수록 점수가 높습니다. 얻은 점수를 돌려줍니다.
function Game.RequestTaunt(Hider)
    if Round.State ~= "Playing" or Hider.Role ~= "Hider" or IsDown(Hider) or Game.CooldownLeft(Hider, "Taunt") > 0 then
        return nil
    end

    local Nearest = math.huge
    for Hunter in Game.Each(function(E) return E.Role == "Hunter" end) do
        Nearest = math.min(Nearest, Distance(Hider, Hunter))
    end

    local Closeness = math.max(0, 1 - Nearest / Config.TauntRange)
    local Points = math.floor(Config.TauntMaxScore * Closeness + 0.5)
    Hider.Score = Hider.Score + Points
    Hider.Noise = Config.TauntNoiseTime
    Hider.Cooldowns.Taunt = Config.TauntCooldown
    Sound.Emit("SFX_Horse_Call_Whistle", Hider.Actor:GetActorLocation() + Vector.new(0, 0, 1.5))
    return Points
end

------------------------------------------------------------------ 라운드

local function CountRoles()
    local Hiders, Hunters, HuntersWithAmmo = 0, 0, 0
    for Entry in Game.Each() do
        if Entry.Role == "Hider" and Entry.PendingRole == nil then
            Hiders = Hiders + 1
        elseif Entry.Role == "Hunter" or Entry.PendingRole == "Hunter" then
            Hunters = Hunters + 1
            if Entry.Ammo > 0 or Entry.PendingRole == "Hunter" then
                HuntersWithAmmo = HuntersWithAmmo + 1
            end
        end
    end
    return Hiders, Hunters, HuntersWithAmmo
end

local function EndRound(Winner, Message)
    Round.State = "Ended"
    Round.Winner = Winner
    Round.Message = Message
    Round.RestartLeft = Config.RestartDelay
    Round.Final = Config.Rounds ~= nil and Round.Number >= Config.Rounds
    -- 마지막 라운드는 엔딩 시네마틱을 보여 준 뒤 결과를 몇 초 더 보여 주고 로비로 갑니다.
    -- 엔딩 씬을 따로 쓰면 결과를 먼저 보여 주고, 엔딩은 로비로 가는 길에 재생합니다.
    if Round.Final and Config.EndingScene and Config.EndingScene ~= "" then
        Round.RestartLeft = math.max(Config.RestartDelay, Config.ResultShowTime)
    elseif Round.Final then
        local Ending = Winner == "Hider" and Shared.Cinematics.HiderWin or Shared.Cinematics.HunterWin
        Round.RestartLeft = math.max(Config.RestartDelay, Shared.Cinematics.Length(Ending) + Config.ResultShowTime)
    end
    for Entry in Game.Each() do
        Entry.TotalScore = Entry.Score -- 기존 스냅샷 필드: 현재 점수만 표시
    end
    Round.Results = Game.Scoreboard()
end

local function MatchPlayers()
    local Players = {}
    for Entry in Game.Each(function(E) return E.Kind == "Player" end) do
        table.insert(Players, Entry)
    end
    return Players
end

function Game.TryStartIntro()
    if Config.IsLobby or Config.SkipIntroCinematic or Config.IntroPlayed or Round.State ~= "Playing" or Round.Number ~= 1 or Round.IntroStarted then
        return false
    end

    Round.IntroStarted = true
    Round.IntroLeft = Shared.Cinematics.Length(Shared.Cinematics.Intro)
    Round.TimeLeft = Round.TimeLeft + Round.IntroLeft
    return true
end

function Game.StartRound(PlayerRole)
    local Players = NetworkAuthority and MatchPlayers()
    if Players and Config.IsLobby then
        -- 멀티 로비: 모두 헌터로 두고 사격 연습만 합니다(탄약은 줄지 않음).
        for _, Entry in ipairs(Players) do SetRole(Entry, "Hunter") end
        return
    end
    if Players and #Players < 2 then
        Round.State = "Waiting"
        Round.TimeLeft = Config.TimeLimit
        for _, Entry in ipairs(Players) do SetRole(Entry, "None") end
        return
    end

    local ReservedLocal = not NetworkAuthority and World.GetSessionValue and World.GetSessionValue("Macaw.MatchRole.Local")
    local StartingRole = PlayerRole or ((ReservedLocal == "Hunter" or ReservedLocal == "Hider") and ReservedLocal) or Config.PlayerRole
    if ReservedLocal and World.SetSessionValue then World.SetSessionValue("Macaw.MatchRole.Local", "") end
    if StartingRole == "Random" then StartingRole = math.random(2) == 1 and "Hunter" or "Hider" end
    Round.Number = Round.Number + 1
    Round.Final = false
    Round.Results = nil
    Round.State = "Playing"
    Round.TimeLeft = Config.TimeLimit
    -- 첫 라운드는 각자 화면에서 인트로 시네마틱이 도는 동안 조작을 못 하므로 그만큼 시간을 더 줍니다.
    -- IntroLeft는 스냅숏 "R" 줄로 클라이언트에 가서, 클라이언트가 인트로를 같은 시각에 시작하고 끝냅니다.
    -- 인트로를 시네마틱 전용 씬(Maps/Cinematic.masset)에서 이미 봤으면 월드 안에서는 다시 틀지 않습니다(TryStartIntro).
    Round.IntroLeft = 0
    Round.IntroStarted = false
    if not Config.WesternPractice then Game.TryStartIntro() end
    Round.Winner = nil
    Round.Message = ""
    Round.HintsGiven = 0

    -- 로컬 테스트용 역할 배정: 플레이어는 PlayerRole, NPC 중 BotHiders명은 하이더.
    -- 서버가 붙으면 서버가 접속한 플레이어끼리 역할을 나누고, NPC는 전부 "None"입니다.
    local Npcs = {}
    for Entry in Game.Each() do
        Game.ClearTarget(Entry)
        local WasDown = Entry.DownLeft > 0
        EndRagdoll(Entry)
        Game.LeaveFacility(Entry)
        Entry.DownLeft, Entry.RecoverGrace = 0, 0
        Entry.AngryAfterRecovery = nil
        Entry.Action, Entry.ActionTimeLeft = nil, nil
        if WasDown then Entry.OnGetUp(Entry) end
        Entry.Score, Entry.TotalScore = 0, 0
        Entry.PendingRole = nil
        Entry.IsBot = false
        if Entry.Kind == "Player" then
            Entry.Animation = nil
            Game.RandomizeModel(Entry)
        end
        if Entry.Kind == "Player" and not NetworkAuthority then
            SetRole(Entry, StartingRole)
        else
            SetRole(Entry, "None")
            if Entry.Kind == "NPC" then table.insert(Npcs, Entry) end
        end
    end

    if Players then
        local Reserved, Complete = {}, true
        for _, Entry in ipairs(Players) do
            local Role = Entry.PlayerId and World.GetSessionValue and World.GetSessionValue("Macaw.MatchRole." .. Entry.PlayerId)
            Reserved[Entry] = Role
            if Role ~= "Hunter" and Role ~= "Hider" then Complete = false end
        end
        local HunterIndex = not Complete and math.random(#Players)
        for Index, Entry in ipairs(Players) do
            SetRole(Entry, Complete and Reserved[Entry] or (Index == HunterIndex and "Hunter" or "Hider"))
        end
        return
    end

    for _ = 1, math.min(Config.BotHiders, #Npcs) do
        local Entry = table.remove(Npcs, math.random(#Npcs))
        Entry.IsBot = true
        SetRole(Entry, "Hider")
    end
end

local function UpdateRound(DeltaTime)
    if Round.State == "Ended" then
        Round.RestartLeft = Round.RestartLeft - DeltaTime
        if Round.RestartLeft <= 0 then
            if Round.Final then
                -- 마지막 라운드가 끝나면 로비로 돌아갑니다. 실패하면(로비 맵이 없으면) 처음부터 다시 합니다.
                Round.State = "Leaving"
                if not NetworkAuthority and Config.EndingScene and Config.EndingScene ~= "" and World.SetSessionValue then
                    -- 싱글: 엔딩 씬을 열고, 앱이 그동안 로비를 뒤에서 읽습니다(멀티는 각 클라이언트 앱이 같은 일을 합니다).
                    World.SetSessionValue("Macaw.Ending", Round.Winner or "Hunter")
                    World.SetSessionValue("Macaw.Preload.Scene", Config.LobbyScene)
                    World.SetSessionValue("Macaw.Cinematic.Target", Config.LobbyScene)
                    World.SetSessionValue("Macaw.Cinematic.Ready", "") -- 시네마틱 씬이 에셋을 다 읽을 때까지 앱이 로딩 화면을 보여 줌
                    if (World.RequestLevelTransitionWithLoadingScreen and World.RequestLevelTransitionWithLoadingScreen(Config.EndingScene)) or World.OpenScene(Config.EndingScene) then return end
                    World.SetSessionValue("Macaw.Ending", "")
                    World.SetSessionValue("Macaw.Preload.Scene", "")
                end
                if not World.OpenScene(Config.LobbyScene) then
                    Round.Number = 0
                    Game.StartRound()
                end
            else
                Game.StartRound()
            end
        end
        return
    end
    if Round.State ~= "Playing" then
        return
    end

    Round.TimeLeft = math.max(0, Round.TimeLeft - DeltaTime)
    Round.IntroLeft = math.max(0, (Round.IntroLeft or 0) - DeltaTime)

    -- 마지막 하이더를 마지막 탄환으로 잡은 경우는 헌터 승리가 먼저입니다.
    local Hiders, Hunters, HuntersWithAmmo = CountRoles()
    if Config.WesternPractice then
        if Round.TimeLeft <= 0 then Game.StartRound() end
        return
    end
    if NetworkAuthority and Hunters == 0 and Hiders == 0 then
        Round.State = "Waiting"
        Round.TimeLeft = Config.TimeLimit
    elseif NetworkAuthority and Hunters == 0 and Hiders > 0 then
        EndRound("Hider", "남아 있는 헌터가 없어요")
    elseif Hiders == 0 and Hunters > 0 then
        EndRound("Hunter", "헌터가 하이더를 모두 잡았어요")
    elseif Round.TimeLeft <= 0 then
        EndRound(Hiders > 0 and "Hider" or "Hunter", "시간이 다 됐어요")
    elseif Config.AmmoOutEndsRound and Hunters > 0 and HuntersWithAmmo == 0 then
        EndRound("Hider", "헌터의 탄약이 모두 떨어졌어요")
    end
end

------------------------------------------------------------------ 캐릭터 타이머

local function UpdateCharacter(Entry, DeltaTime)
    if NetworkAuthority and Entry.PlayerId and not IsDown(Entry) then
        local Town = GetNetworkTown()
        if Entry.FacilityApproach or Entry.NetworkFacilityAnimation or (Town and (Town.Jobs[Entry.Id] or Entry.WesternRecovery)) then
            if Round.State == "Playing" then
                UpdateNetworkFacility(Entry, DeltaTime, false)
            else
                Game.LeaveFacility(Entry)
            end
        end
    end
    for Name, Left in pairs(Entry.Cooldowns) do
        Entry.Cooldowns[Name] = Left - DeltaTime
    end
    if Entry.ActionTimeLeft then
        Entry.ActionTimeLeft = Entry.ActionTimeLeft - DeltaTime
        if Entry.ActionTimeLeft <= 0 then
            Entry.ActionTimeLeft, Entry.Animation = nil, nil
        end
    end
    Entry.RecoverGrace = math.max(0, Entry.RecoverGrace - DeltaTime)
    if Entry.Targeted and Round.State == "Playing" then
        Entry.TargetArmLeft = math.max(0, Entry.TargetArmLeft - DeltaTime)
        if Entry.TargetDecal and Entry.TargetDecal:IsValid() then Entry.TargetDecal:SetActorTransform(Game.TargetPose(Entry)) end
    end
    Entry.Exposed = math.max(0, Entry.Exposed - DeltaTime)
    Entry.Marked = math.max(0, Entry.Marked - DeltaTime)
    Entry.Noise = math.max(0, Entry.Noise - DeltaTime)
    if Entry.Hint then
        Entry.Hint.Left = Entry.Hint.Left - DeltaTime
        if Entry.Hint.Left <= 0 then
            Entry.Hint = nil
        else
            Entry.Hint.Text = Game.DistanceHintText(Entry)
        end
    end
    -- 쓰러짐과 역할 전환
    if Entry.DownLeft > 0 then
        Entry.DownLeft = Entry.DownLeft - DeltaTime
        if Entry.DownLeft <= 0 then
            Entry.DownLeft = 0
            EndRagdoll(Entry)
            if Entry.PendingRole then
                local Role = Entry.PendingRole
                Entry.PendingRole = nil
                SetRole(Entry, Role)
            end
            Entry.OnGetUp(Entry)
        end
    end

    -- 오래 가만히 있는 플레이어 하이더는 떨면서 헌터에게 노출됩니다. 봇은 제자리 NPC라 제외합니다.
    local Here = Entry.Actor:GetActorLocation()
    local Moved = Vector.new(Here.x - Entry.LastLocation.x, Here.y - Entry.LastLocation.y, 0):Length()
    Entry.LastLocation = Here
    if Entry.Role == "Hider" and not Entry.IsBot and Round.State == "Playing" then
        if Moved > 0.3 * DeltaTime or IsEmoteActive(Entry) or IsDown(Entry) then
            Entry.IdleTime = 0
        else
            Entry.IdleTime = Entry.IdleTime + DeltaTime
            if Entry.IdleTime >= Config.IdleLimit then
                Entry.IdleTime = 0
                Entry.Exposed = Config.ExposeTime
                Entry.OnShaking(Entry, Config.ExposeTime)
            end
        end
    else
        Entry.IdleTime = 0
    end
end

-- 머리 위 표식은 보는 사람(로컬 플레이어)이 헌터일 때만 보입니다. 서버가 붙어도 각 클라이언트에서 이렇게 그립니다.
local function UpdateMarkers()
    local Viewer = Game.LocalPlayer()
    local ShowToViewer = Viewer ~= nil and Viewer.Role == "Hunter"

    for Entry in Game.Each() do
        if Entry.Marker then
            local Text = ""
            if ShowToViewer and Entry ~= Viewer then
                if Entry.Marked > 0 then
                    Text = "?"
                elseif Entry.Exposed > 0 then
                    Text = "!"
                elseif Entry.Noise > 0 then
                    Text = "~ ~"
                end
            end
            if Text ~= Entry.MarkerText then
                Entry.MarkerText = Text
                Entry.Marker:SetText(Text)
                Entry.Marker:SetHiddenInGame(Text == "")
                if Text == "?" then
                    Entry.Marker:SetTextColor(1, 0.85, 0.2)
                elseif Text == "!" then
                    Entry.Marker:SetTextColor(1, 0.25, 0.2)
                else
                    Entry.Marker:SetTextColor(0.6, 0.85, 1)
                end
            end
        end
    end
end

------------------------------------------------------------------ 점수판

-- 동점은 공동 순위(1, 1, 3). 같은 점수의 표시 순서는 고정 ID로 결정합니다.
function Game.RankScoreboard(Rows)
    table.sort(Rows, function(A, B)
        if A.Score ~= B.Score then return A.Score > B.Score end
        return tostring(A.PlayerId or A.Id or A.Name) < tostring(B.PlayerId or B.Id or B.Name)
    end)
    local Previous, Rank
    for I, Row in ipairs(Rows) do
        if Previous == nil or Row.Score ~= Previous then Rank = I end
        Row.Rank, Previous = Rank, Row.Score
    end
    return Rows
end

function Game.Scoreboard()
    if Round.Results and (Round.State == "Ended" or Round.State == "Leaving") then return Round.Results end
    local Rows = {}
    for Entry in Game.Each(function(E) return E.Kind == "Player" or E.IsBot or E.Role ~= "None" end) do
        local Name = Entry.Kind == "Player" and (Entry.Nickname or (not NetworkAuthority and World.GetSessionValue("CrowdGame.Nickname")) or (NetworkAuthority and ("Player "..tostring(Entry.PlayerId or Entry.Id)) or "You")) or ("Bot "..Entry.Name)
        table.insert(Rows, {Id=Entry.Id,PlayerId=Entry.PlayerId,IsSelf=not NetworkAuthority and Entry.Kind=="Player",
            Name=Name,Role=Entry.PendingRole or Entry.Role,Score=Entry.Score,Down=IsDown(Entry)})
    end
    return Game.RankScoreboard(Rows)
end

------------------------------------------------------------------ 수명

-- 로비에서 고른 설정을 Config에 반영합니다. 값이 없으면(맵을 직접 연 경우) 기본값을 그대로 씁니다.
local function ApplyLobbySettings()
    local function Number(Name)
        local Value = World.GetSessionValue("CrowdGame." .. Name)
        return Value and tonumber(Value)
    end
    Config.TimeLimit = Number("TimeLimit") or Config.TimeLimit
    Config.Rounds = 1 -- 이전 세션의 다중 라운드 설정도 덮어씁니다.
    Config.NpcCount = Number("NpcCount") or Config.NpcCount
    Config.BotHiders = Number("BotHiders") or Config.BotHiders
    Config.PlayerRole = "Random"
    Round.TimeLeft = Config.TimeLimit

    -- NPC 수: 남길 NPC 이름을 정해 두면 NpcCharacter.lua가 BeginPlay에서 나머지를 지웁니다.
    -- 일하는 농부(NPC_Farmer_*)를 먼저 남기고, 남은 자리는 다른 NPC 중에서 무작위로 채웁니다.
    Shared.NpcKeep = nil
    if Config.NpcCount then
        local Farmers, Others = {}, {}
        for _, ActorRef in ipairs(World.FindActorsByPrefix("NPC_")) do
            local Name = ActorRef:GetName()
            table.insert(Name:match("^NPC_Farmer_") and Farmers or Others, Name)
        end
        local Keep = {}
        local Left = Config.NpcCount
        for _, Pool in ipairs({Farmers, Others}) do
            while Left > 0 and #Pool > 0 do
                Keep[table.remove(Pool, math.random(#Pool))] = true
                Left = Left - 1
            end
        end
        Shared.NpcKeep = Keep
    end
end

local Network = {}
Game.Network = Network

local function LobbyBlockReason(Players)
    if #Players < 2 then return "두 명 이상 입장하면 시작할 수 있어요" end
    local HasHunter, HasHider, HasAutomatic = false, false, false
    for _, Entry in ipairs(Players) do
        if not Entry.LobbyReady then return "모두 레디하면 시작할 수 있어요" end
        HasHunter = HasHunter or Entry.LobbyRole == "Hunter"
        HasHider = HasHider or Entry.LobbyRole == "Hider"
        HasAutomatic = HasAutomatic or (Entry.LobbyRole ~= "Hunter" and Entry.LobbyRole ~= "Hider")
    end
    if not HasAutomatic and not (HasHunter and HasHider) then
        return "하이더와 헌터가 각각 한 명 이상 필요해요"
    end
    return ""
end

local function RefreshLobbyStart()
    if Config.IsLobby and World.SetSessionValue then
        World.SetSessionValue("Macaw.Lobby.BlockReason", LobbyBlockReason(MatchPlayers()))
    end
end

-- Called only by the server when the host starts: reserve roles before travel.
function Network.PrepareRoles()
    local Players = MatchPlayers()
    if not Config.IsLobby or not World.SetSessionValue then return nil end
    local BlockReason = LobbyBlockReason(Players)
    if BlockReason ~= "" then return BlockReason end

    local Roles, Automatic = {}, {}
    local HasHunter = false
    for _, Entry in ipairs(Players) do
        local Choice = Entry.LobbyRole
        if Choice == "Hunter" or Choice == "Hider" then
            Roles[Entry.PlayerId] = Choice
            HasHunter = HasHunter or Choice == "Hunter"
        else
            table.insert(Automatic, Entry.PlayerId)
        end
    end
    if not HasHunter then
        Roles[table.remove(Automatic, math.random(#Automatic))] = "Hunter"
    end
    for _, PlayerId in ipairs(Automatic) do
        Roles[PlayerId] = "Hider"
    end
    for PlayerId, Role in pairs(Roles) do
        World.SetSessionValue("Macaw.MatchRole." .. PlayerId, Role)
    end
    World.SetSessionValue("Macaw.MatchRole.Count", tostring(#Players))
    return ""
end

function Network.Join(Pawn, PlayerId)
    local Entry = Game.Find(Pawn) or Game.Register(Pawn, "Player")
    Entry.PlayerId = PlayerId
    Entry.SpawnTransform = Pawn:GetActorTransform()
    Entry.Model = Config.Models[#Config.Models]
    Entry.OnDown = function(DownEntry, _, Reason)
        DownEntry.Animation = Config.Anim.Down
        DownEntry.AnimationLoop = false
        DownEntry.AnimationId = (DownEntry.AnimationId or 0) + 1
        -- 싱글플레이(PlayerController의 OnDown)와 같은 이유 안내를 보냅니다.
        DownEntry.Notice = Reason == "Caught" and "잡혔어요! 점수 초기화 / 5초 뒤 헌터 전환" or Reason == "NpcAttack" and "NPC에게 공격당했어요! 5초 뒤 일어나요"
            or Reason == "Slapped" and "공격당했어요! 5초 뒤 일어나요" or Reason == "Shot" and "총에 맞았어요! 5초 뒤 일어나요" or "쓰러졌어요"
        DownEntry.NoticeId = (DownEntry.NoticeId or 0) + 1
    end
    Entry.OnGetUp = function(UpEntry)
        UpEntry.Animation = nil
    end
    if Config.IsLobby then
        SetRole(Entry, "Hunter")
        RefreshLobbyStart()
    elseif Round.State == "Playing" then
        -- 두 명이 모이면 라운드가 바로 시작되므로, 그 뒤에 들어온 플레이어는 하이더로 합류합니다.
        SetRole(Entry, "Hider")
    end
    return ""
end

-- Names are display data. PlayerId remains the authoritative identity, including ties.
function Network.Nickname(Pawn, PlayerId, Name)
    local Entry = Game.Find(Pawn)
    if Entry and Entry.PlayerId == PlayerId then Entry.Nickname = Name end
    return ""
end

function Network.Leave(Pawn)
    local Entry = Game.Find(Pawn)
    if Entry then
        Game.LeaveFacility(Entry)
        Game.ClearTarget(Entry)
        Characters[Entry.Id] = nil
        for Index, Id in ipairs(Order) do
            if Id == Entry.Id then
                table.remove(Order, Index)
                break
            end
        end
        RefreshLobbyStart()
    end
    return ""
end

function Network.CanMove(Pawn)
    local Entry = Game.Find(Pawn)
    if not Entry then return nil end

    local Town = GetNetworkTown()
    local WesternJob = Town and Town.Jobs[Entry.Id]
    local Locked = WesternJob ~= nil or Entry.Facility ~= nil or Entry.Action ~= nil or Entry.ActionTimeLeft ~= nil
    if Locked ~= (Entry.NetworkActionMovementLocked == true) then
        local Movement = Pawn:GetComponentByClass("UCharacterMovementComponent")
        if Movement then Movement:SetCharacterMovementEnabled(not Locked) end
        Entry.NetworkActionMovementLocked = Locked
    end
    if not Locked and not IsDown(Entry) then return "" end
end

-- 헌터·하이더 모두 Q로 변장합니다. 서버 메시를 바꾸면 스냅숏 모델 이름으로 클라이언트도 바뀝니다.
local function NetworkDisguise(Entry)
    local Model = Game.RequestDisguise(Entry)
    if Model then
        Game.ApplyModel(Entry, Model)
        NetworkNotice(Entry, "변장했어요")
    else
        NetworkNotice(Entry, string.format("변장은 %d초 뒤에 쓸 수 있어요", math.ceil(Game.CooldownLeft(Entry, "Disguise"))))
    end
end

local function NetworkUseFacility(Entry)
    if Entry.Facility then
        Game.LeaveFacility(Entry)
        Entry.Action, Entry.Animation = nil, nil
        return
    end

    local Town = GetNetworkTown()
    if Town and Town.Jobs[Entry.Id] then
        UpdateNetworkFacility(Entry, 0, true)
        return
    end
    local Movement = Entry.Actor:GetComponentByClass("UCharacterMovementComponent")
    if Movement and not Movement:IsMovingOnGround() then return end
    if Town and Town.PlayerTarget(Entry) then
        UpdateNetworkFacility(Entry, 0, true)
        if Town.Jobs[Entry.Id] then
            Entry.ActionTimeLeft = nil
            if Movement then Movement:StopCharacterMovement() end
        end
        return
    end

    local Facility = Game.CopyFacilityAction(Entry)
    if not Facility then
        NetworkNotice(Entry, "가까이에 따라 할 동작이 없어요")
        return
    end

    Entry.ActionTimeLeft = nil
    if Movement then Movement:StopCharacterMovement() end
end

local function NetworkPlayAction(Entry, Animation)
    local Duration = World.GetAnimationDuration(Animation)
    Entry.Action, Entry.Animation, Entry.AnimationLoop = nil, Animation, false
    Entry.AnimationId = (Entry.AnimationId or 0) + 1
    Entry.ActionTimeLeft = Duration > 0 and Duration or nil
end

------------------------------------------------------------------ 멀티 로비 설정

local function SaveMatchOption(Option, Index)
    Option.Index = Index
    local Value = Option.Values[Index].Value
    World.SetSessionValue("CrowdGame." .. Option.Key, Value)
    -- 서버(C++)가 게임을 시작할 때 이 맵을 엽니다.
    if Option.Key == "Map" then World.SetSessionValue("Macaw.MatchScene", Value) end
end

-- 로비를 열 때 지난 설정(없으면 기본값)을 불러와 바로 저장해 둡니다. 화면에 보이는 값과 실제로 쓰일 값이 같도록.
local function LoadMatchOptions()
    for _, Option in ipairs(Config.MatchOptions) do
        local Saved, Index = World.GetSessionValue("CrowdGame." .. Option.Key), Option.Default
        for ValueIndex, Choice in ipairs(Option.Values) do
            if Choice.Value == Saved then Index = ValueIndex end
        end
        SaveMatchOption(Option, Index)
    end
end

-- 방장은 서버(C++)와 같이 PlayerId가 가장 작은 플레이어입니다.
local function RoomHost()
    local Host
    for _, Entry in ipairs(MatchPlayers()) do
        if Entry.PlayerId and (Host == nil or Entry.PlayerId < Host.PlayerId) then Host = Entry end
    end
    return Host
end

-- 클라이언트가 "Set<Key>Up" / "Set<Key>Down"을 보내면 방장일 때만 값을 바꿉니다.
local function ChangeMatchOption(Entry, Action)
    local Key, Way = Action:match("^Set(%a+)(Up)$")
    if not Key then Key, Way = Action:match("^Set(%a+)(Down)$") end
    if not Key then return false end
    if Entry ~= RoomHost() then
        NetworkNotice(Entry, "방장만 게임 설정을 바꿀 수 있어요")
        return true
    end
    for _, Option in ipairs(Config.MatchOptions) do
        if Option.Key == Key and Option.Index then
            SaveMatchOption(Option, (Option.Index - 1 + (Way == "Up" and 1 or -1)) % #Option.Values + 1)
        end
    end
    return true
end

function Network.Action(Pawn, PlayerId, Action, Direction)
    local Entry = Game.Find(Pawn)
    if Entry and Entry.PlayerId == PlayerId and Round.State == "Lobby" then
        if Action == "LobbyToggleReady" then
            Entry.LobbyReady = not Entry.LobbyReady
            RefreshLobbyStart()
            return ""
        end
        local Choice = Action:match("^LobbyRole(%a+)$")
        if Choice == "Random" or Choice == "Hider" or Choice == "Hunter" then
            if (Entry.LobbyRole or "Random") ~= Choice then
                Entry.LobbyRole = Choice
                Entry.LobbyReady = false
                RefreshLobbyStart()
            end
            return ""
        end
    end
    if Entry and Action == "Reset" and not IsDown(Entry) and Entry.SpawnTransform then
        Game.LeaveFacility(Entry)
        Entry.Action, Entry.Animation, Entry.ActionTimeLeft = nil, nil, nil
        Pawn:SetActorTransform(Entry.SpawnTransform)
        return ""
    end
    if not Entry or IsDown(Entry) then return "" end
    if Round.State == "Lobby" then
        -- 멀티 로비: 방장의 설정 변경, 발차기 연습, 헌터 사격 연습(조준·발사)만 받습니다.
        if ChangeMatchOption(Entry, Action) then return "" end
        if Action == "Slap" then
            if Game.CooldownLeft(Entry, "SlapSwing") == 0 then
                Entry.Cooldowns.SlapSwing = 0.6
                Entry.Aiming = false
                NetworkPlayAction(Entry, Config.Anim.Slap)
                local Facing = Vector.new(Direction.x, Direction.y, 0)
                Game.RequestSlap(Entry, Facing:Length() > 0.01 and Facing:Normalized() or nil)
            end
            return ""
        end
        if Entry.Role ~= "Hunter" or (Action ~= "AimOn" and Action ~= "AimOff" and Action ~= "Shoot") then return "" end
    elseif Round.State ~= "Playing" or (Round.IntroLeft or 0) > 0 then
        -- 인트로 시네마틱이 도는 동안에는 행동을 받지 않습니다.
        return ""
    end

    if Action == "EscapeToNavMesh" then
        if Game.CooldownLeft(Entry, "EscapeToNavMesh") > 0 then return "" end
        Entry.Cooldowns.EscapeToNavMesh = 1

        local Movement = Pawn:GetComponentByClass("UCharacterMovementComponent")
        local Destination = Movement and Movement:FindNavigationRecoveryLocation()
        if not Destination then
            NetworkNotice(Entry, "탈출할 수 있는 지점을 찾지 못했어요")
            return ""
        end

        Game.LeaveFacility(Entry)
        Pawn:SetActorLocation(Destination)
        Movement:StopCharacterMovement(true)
        Entry.Action, Entry.Animation, Entry.ActionTimeLeft = nil, nil, nil
        NetworkNotice(Entry, "가까운 이동 가능 지점으로 탈출했어요")
        return ""
    end

    if Action == "Facility" and IsEmoteActive(Entry) then
        Game.SetAction(Entry, nil)
        Entry.Animation = nil
        return ""
    end

    local Town = GetNetworkTown()
    if Entry.Facility or (Town and Town.Jobs[Entry.Id]) then
        if Action == "Facility" then NetworkUseFacility(Entry) end
        return ""
    end

    local PlanarAim = Vector.new(Direction.x, Direction.y, 0)
    PlanarAim = PlanarAim:Length() > 0.01 and PlanarAim:Normalized() or nil
    if Entry.Role == "Hunter" then
        -- 조준하거나 쏠 때 몸을 조준 방향으로 돌려, 다른 플레이어에게도 총구가 쏘는 쪽을 향해 보이게 합니다.
        if PlanarAim and (Action == "AimOn" or Action == "Shoot") then
            local Pose = Pawn:GetActorTransform()
            Pose.Rotation = Quat.new(UnitZ, math.atan2(PlanarAim.y, PlanarAim.x))
            Pawn:SetActorTransform(Pose)
        end
        if Action == "AimOn" or Action == "AimOff" then
            Entry.Aiming = Action == "AimOn"
            return ""
        end
        -- 클라이언트 화면의 조준점과 맞도록 카메라 위치(PlayerController의 조준 카메라)에서 쏩니다.
        -- 몸에서 쏘면 어깨 너머 카메라와 시차가 생겨 십자선 위치와 다른 곳에 맞습니다.
        -- 클라이언트 카메라 붐과 같게 계산합니다: 머리 위 기준점에서 뒤로 막힐 때까지 당긴 뒤 시선의 오른쪽으로 옮깁니다.
        local Pivot = Pawn:GetActorLocation() + Vector.new(0, 0, Config.AimCamera.Height)
        local Back = Direction * -1
        local Behind = World.Raycast(Pivot, Back, Pawn)
        local Arm = Behind.IsHit and math.max(0.25, math.min(Config.AimCamera.Distance, Behind.Distance - Config.AimCamera.Probe)) or Config.AimCamera.Distance
        local Origin = Pivot + Back * Arm
        if PlanarAim then Origin = Origin + Vector.new(-PlanarAim.y, PlanarAim.x, 0) * Config.AimCamera.Side end
        if Action == "Shoot" and Game.CooldownLeft(Entry, "Shoot") == 0 then
            if Entry.Ammo <= 0 then
                NetworkNotice(Entry, "탄약이 없어요")
            else
                Entry.Cooldowns.Shoot = 0.25
                local Target = Game.RequestShoot(Entry, Origin, Direction)
                if Target and Target.PendingRole == "Hunter" then
                    NetworkNotice(Entry, "하이더를 잡았어요! +" .. Config.CatchScore .. "점")
                elseif Target and Target.Role == "None" then
                    NetworkNotice(Entry, "일반 시민이었어요")
                end
            end
        elseif Action == "Disguise" then
            NetworkDisguise(Entry)
        elseif Action == "Mark" then
            if Game.CooldownLeft(Entry, "Mark") > 0 then
                NetworkNotice(Entry, string.format("거리 힌트는 %d초 뒤에 쓸 수 있어요", math.ceil(Game.CooldownLeft(Entry, "Mark"))))
            else
                local Hint = Game.RequestDistanceHint(Entry)
                NetworkNotice(Entry, Hint and "거리 힌트 활성화 (2초)" or "거리 힌트를 사용할 수 없어요")
            end
        end
    elseif Entry.Role == "Hider" then
        if Action == "Slap" then
            if Game.CooldownLeft(Entry, "Slap") == 0 and Game.CooldownLeft(Entry, "SlapSwing") == 0 then
                Entry.Cooldowns.SlapSwing = 0.6
                NetworkPlayAction(Entry, Config.Anim.Slap)
                Game.RequestSlap(Entry, PlanarAim)
            end
        elseif Action == "Target" then
            local Target = Game.RequestTarget(Entry, PlanarAim)
            NetworkNotice(Entry, Game.TargetMessage(Target))
        elseif Action == "Disguise" then
            NetworkDisguise(Entry)
        elseif Action == "Taunt" then
            local Points = Game.RequestTaunt(Entry)
            if Points then
                NetworkPlayAction(Entry, Config.Anim.Taunt)
                NetworkNotice(Entry, string.format("도발 +%d점", Points))
            else
                NetworkNotice(Entry, string.format("도발은 %d초 뒤에 쓸 수 있어요", math.ceil(Game.CooldownLeft(Entry, "Taunt"))))
            end
        elseif Action == "Facility" then
            NetworkUseFacility(Entry)
        else
            local Index = tonumber(Action:match("^Emote(%d)$"))
            local Emote = Index and Config.Emotes[Index]
            if Emote then
                Game.LeaveFacility(Entry)
                Game.SetAction(Entry, Emote.Name)
                Entry.Animation, Entry.AnimationLoop, Entry.ActionTimeLeft = Emote.Animation, true, nil
            end
        end
    end
    return ""
end

local function SnapshotRow(Rows, ...)
    local Columns = {}
    for Index = 1, select("#", ...) do
        local Value = select(Index, ...)
        Columns[Index] = type(Value) == "number" and string.format(Value % 1 == 0 and "%.0f" or "%.3f", Value)
            or tostring(Value or ""):gsub("[\t\r\n]", " ")
    end
    Rows[#Rows + 1] = table.concat(Columns, "\t") .. "\n"
end

local function SnapshotMarker(Viewer, Entry)
    if Viewer.Role ~= "Hunter" or Viewer == Entry then return "" end
    if Entry.Marked > 0 then return "?" end
    if Entry.Exposed > 0 then return "!" end
    if Entry.Noise > 0 then return "~ ~" end
    return ""
end

function Network.Snapshot(Pawn)
    local Viewer = Game.Find(Pawn)
    if Viewer == nil then return nil end

    local Rows = {}
    local Hiders, Hunters = CountRoles()
    SnapshotRow(Rows, "R", Round.State, Round.TimeLeft, Round.Number, Round.Winner, Round.Message, Round.Final and 1 or 0,
        Round.RestartLeft or 0, Hiders, Hunters, Config.Rounds, Round.IntroLeft or 0)

    local Town = GetNetworkTown()
    local Job = Town and Town.Jobs[Viewer.Id]
    local Approaching = Viewer.FacilityApproach or (Job and not Job.Started)
    local Facility = Viewer.Role == "Hider" and not Viewer.Facility and not Job
        and ((Town and Town.PlayerTarget(Viewer)) or Game.NearbyFacility(Viewer))
    SnapshotRow(Rows, "S", Viewer.PlayerId, Viewer.Role, Viewer.PendingRole, Viewer.Score, Viewer.Ammo, Viewer.DownLeft,
        Viewer.AmmoRecover, Viewer.IdleTime, Approaching and "FacilityApproach" or Viewer.Action, Game.CooldownLeft(Viewer, "Mark"), Game.CooldownLeft(Viewer, "Taunt"),
        Game.CooldownLeft(Viewer, "Slap"), Game.CooldownLeft(Viewer, "Disguise"), Viewer.Hint and Viewer.Hint.Text,
        Viewer.Exposed, Viewer.Targeted and 1 or 0, Viewer.TargetArmLeft, Viewer.TotalScore or 0,
        Facility and (Facility.Label or "같은 동작 하기"), Viewer.NoticeId or 0, Viewer.Notice, Viewer.KickHitId or 0)
    if Config.IsLobby then
        local Host = RoomHost()
        local Indexes = {}
        for Index, Option in ipairs(Config.MatchOptions) do Indexes[Index] = Option.Index or Option.Default end
        SnapshotRow(Rows, "L", Host and Host.PlayerId or 0, Indexes[1], Indexes[2], Indexes[3], Indexes[4], Viewer.LobbyRole or "Random", World.GetSessionValue("Macaw.Lobby.BlockReason"))
    end

    local Board = {}
    for Entry in Game.Each() do
        local Marker = SnapshotMarker(Viewer, Entry)
        if Entry.Kind == "Player" then
            local ShowRole = Entry == Viewer or Round.State == "Ended" or Round.State == "Leaving"
            table.insert(Board, {Id=Entry.Id, PlayerId=Entry.PlayerId, Name = Entry.Nickname or ("Player " .. Entry.PlayerId),
                Role = ShowRole and (Entry.PendingRole or Entry.Role) or "", Score = Entry.Score, Down = IsDown(Entry), Ready = Entry.LobbyReady})
            SnapshotRow(Rows, "P", Entry.PlayerId, Entry.Model, Entry.Animation, Entry.AnimationLoop and 1 or 0,
                Entry.Targeted and 1 or 0, Marker, Entry.AnimationId or 0, IsDown(Entry) and 1 or 0,
                Entry.Aiming and (Round.State == "Playing" or Round.State == "Lobby") and 1 or 0,
                Entry.Exposed > 0 and Entry.Role == "Hider" and 1 or 0, Entry.KnockX or 0, Entry.KnockY or 0)
        else
            local Location = Entry.Actor:GetActorLocation()
            SnapshotRow(Rows, "N", Entry.Name, Location.x, Location.y, Location.z, Yaw(Entry.Actor), Entry.Animation,
                Entry.AnimationLoop and 1 or 0, Entry.AnimationRate or 1, Entry.Targeted and 1 or 0, Marker, Entry.AnimationId or 0, IsDown(Entry) and 1 or 0,
                Entry.KnockX or 0, Entry.KnockY or 0)
        end
    end

    if Round.Results and (Round.State == "Ended" or Round.State == "Leaving") then Board = Round.Results end
    Game.RankScoreboard(Board)
    for _, Row in ipairs(Board) do
        local Name = Row.Name
        SnapshotRow(Rows, "B", Name, Row.Role, Row.Score, Row.Down and 1 or 0, Row.Rank, Row.PlayerId, Config.IsLobby and (Row.Ready and 1 or 0) or nil)
    end
    -- 최근 소리·사격 이벤트. 클라이언트는 처음 보는 Id만 재생합니다.
    SnapshotRow(Rows, "E", Sound.Epoch)
    for _, Shot in ipairs(Sound.Shots) do
        SnapshotRow(Rows, "F", Shot.Id, Shot.PlayerId, Shot.From.x, Shot.From.y, Shot.From.z, Shot.To.x, Shot.To.y, Shot.To.z, Shot.Hit and 1 or 0)
    end
    for _, Event in ipairs(Sound.Events) do
        SnapshotRow(Rows, "A", Event.Id, Event.Name, Event.Location.x, Event.Location.y, Event.Location.z)
    end
    return table.concat(Rows)
end

function BeginPlay()
    if NetMode == "Client" then return end
    Config.IsLobby = World.FindActor("Lobby") ~= nil
    -- 로비(Lobby.lua)가 시작할 때 지우고, 시네마틱 씬(CinematicDirector.lua)이 다 보면 "1"로 남깁니다.
    Config.IntroPlayed = NetworkAuthority or (World.GetSessionValue and World.GetSessionValue("Macaw.Intro.Played") == "1")
    local RoomLobbyScene = NetworkAuthority and World.GetSessionValue("Macaw.MultiplayerLobbyScene")
    if Config.IsLobby then
        Config.PlayerRole = "Hunter"
        Config.BotHiders = 0
        Shared.Lobby = {InputBlocked = false}
        if RoomLobbyScene then
            Round.State = "Lobby"
            Shared.NetworkGame = Game.Network
            LoadMatchOptions()
        end
    else
        Shared.Lobby = nil
        ApplyLobbySettings()
        if NetworkAuthority then
            Config.BotHiders = 0
            if RoomLobbyScene then
                Config.LobbyScene = RoomLobbyScene
                Config.Rounds = 1
            end
            Shared.NetworkGame = Game.Network
        end
    end
    LoadFacilities()
end

function Tick(DeltaTime)
    -- 모든 캐릭터가 BeginPlay에서 등록을 마친 뒤 첫 라운드를 시작합니다.
    if Round.State == "Waiting" and (not NetworkAuthority or Config.IsLobby or #MatchPlayers() >= (tonumber(World.GetSessionValue and World.GetSessionValue("Macaw.MatchRole.Count")) or 2)) then
        Game.StartRound()
        if Config.IsLobby then
            Round.State = "Lobby"
        end
    end

    if (Round.IntroLeft or 0) > 0 then
        Round.TimeLeft = math.max(0, Round.TimeLeft - DeltaTime)
        Round.IntroLeft = math.max(0, Round.IntroLeft - DeltaTime)
        return
    end

    for _, Entry in pairs(Characters) do
        if IsAlive(Entry) then UpdateCharacter(Entry, DeltaTime)
        elseif Entry.Targeted then Game.ClearTarget(Entry) end
    end
    UpdateRound(DeltaTime)
    if NetworkAuthority then Sound.TickEvents(DeltaTime) end
    if NetMode ~= "DedicatedServer" then UpdateMarkers() end
    if NetMode ~= "DedicatedServer" and NetMode ~= "Client" then
        local Walkers = {}
        for Id, Entry in pairs(Characters) do
            if IsAlive(Entry) and not Entry.Ragdoll then Walkers[Id] = Entry.Actor end
        end
        local Viewer = Game.LocalPlayer()
        Sound.TickFootsteps(DeltaTime, Walkers, Viewer and IsAlive(Viewer) and Viewer.Actor:GetActorLocation() or nil)
        Sound.TickAmbience(DeltaTime)
    end
end

------------------------------------------------------------------ 시네마틱(대사는 GameMode.lua의 Shared.Cinematics)
-- 각자 화면에서만 재생합니다. 재생 중에는 조작을 막고, 레터박스와 자막을 그리고, 카메라를 직접 움직입니다.
-- 싱글은 "Follow Camera"를 그대로 쓰고, 멀티 클라이언트는 맵의 "Follow Camera"로 잠시 바꿨다가 내 캐릭터 카메라로 돌려놓습니다.

function Shared.Cinematics.CreatePlayback(Actor, State, Settings, NetworkView, Callbacks)
    local Txt, Img = Callbacks.Txt, Callbacks.Img
    local ControlPressed = Callbacks.ControlPressed
    local SkipLabel = Callbacks.SkipLabel
    local GunTransform = Callbacks.GunTransform
    local UnitX = Vector.new(1, 0, 0)
    local UnitY = Vector.new(0, 1, 0)
    local Gold = {0.86, 0.71, 0.40, 1}
    local Cream = {0.97, 0.92, 0.82, 1}
    local Dim = {0.72, 0.66, 0.56, 1}

    local function Clamp(Value, Minimum, Maximum)
        return math.max(Minimum, math.min(Maximum, Value))
    end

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
            if Animation == "Running" then Path = "Animations/ActionAdventure/running.masset" end
            if Animation == "Walking" then Path = "Animations/ActionAdventure/walking.masset" end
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
                local Model = ({"Ch38_nonPBR","Ch02_nonPBR","Ch08_nonPBR","Ch20_nonPBR","Ch31_nonPBR","Ch17_nonPBR"})[I]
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
            if Cine.Scene==Shared.Cinematics.HunterWin and Index >= (Cine.Scene.Beats.Guard or math.huge) and Coach then Stage.Play(P, "Animations/Pistol/pistol idle.masset") end
            if (Action=="Celebrate" or Place=="Studio" and Index==0) and not Coach then Stage.Play(P, "Cheering") end
            if (Action=="Dream" or Action=="Wake") and not Coach then Stage.Play(P, "Sitting Dazed") end
            if Action=="Disbelief" and not Coach then Stage.Play(P, "Sitting Disbelief") end
        end
        if Action=="Alert" or Action=="CoachArrival" then Sound.Play("UI_Quest_Update") end
        if Action=="Portal" then Sound.Play("UI_Quest_Accept") end
        if Action=="Celebrate" then
            Sound.Play("UI_Quest_Complete")
            for I=-1,1 do
                local P=Stage.Track(World.SpawnParticleSystem("Cine_Confetti"..I, "Particles/CinematicConfetti.masset",
                    Stage.Pose(Cine.Origin+Vector.new(1,I*2,1)), true))
                if P then Cine.Effects = Cine.Effects or {}; table.insert(Cine.Effects,P) end
            end
        end
        Cine.ShowGuard = Cine.Scene==Shared.Cinematics.HunterWin and Index >= (Cine.Scene.Beats.Guard or math.huge)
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
            if Place=="West" and not Coach then
                local Escape = Cine.Scene.Beats and Cine.Scene.Beats.Escape or math.huge
                if Index >= Escape then At=At+Vector.new((Index==Escape and T or 1)*2.2,0,0) end
            end
            if Place=="Lab" and Cine.Scene==Shared.Cinematics.Intro and Index >= (Cine.Scene.Beats.Gone or math.huge) and not Coach then At=At+Vector.new(0,0,-1000) end
            if Line and Line.Action=="Logout" and not Coach and T > 0.3 + (({A=1,B=2,C=3,D=4})[ID] or 1)*0.12 then At=At+Vector.new(0,0,-1000) end
            if Line and Line.Action=="Respawn" and not Coach and T < (({A=1,B=2,C=3,D=4})[ID] or 1)*0.1 then At=At+Vector.new(0,0,-1000) end
            if Coach and ((Cine.Scene==Shared.Cinematics.Intro and Index < (Cine.Scene.Beats.Inspect or math.huge)) or (Cine.Scene==Shared.Cinematics.HiderWin and Place=="Studio")) then At=At+Vector.new(0,0,-1000) end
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
        if not R or Config.IsLobby then
            StopCinematic()
            return
        end
        local Previous=State.mCineRoundState
        State.mCineRoundState=R.State
        if not Config.SkipIntroCinematic and R.State=="Playing" and (R.IntroLeft or 0)>0.3 and not State.mIntroDone then
            State.mIntroDone=true
            StartCinematic(Shared.Cinematics.Intro,Entry and (Entry.PendingRole or Entry.Role))
            Cine.Clock=math.max(0,Cine.Length-R.IntroLeft)
        elseif not Config.WesternPractice and Previous~="Ended" and R.State=="Ended" and R.Final and Config.EndingScene and Config.EndingScene~="" then
            -- 엔딩은 로비로 가는 길에 별도 씬(CinematicDirector.lua)에서 재생합니다. 멀티 클라이언트는 앱이 이 값을 보고 띄웁니다.
            if NetMode=="Client" and World.SetSessionValue then World.SetSessionValue("Macaw.Ending",R.Winner=="Hider" and "Hider" or "Hunter") end
        elseif not Config.WesternPractice and Previous~="Ended" and R.State=="Ended" and R.Final then
            StartCinematic(R.Winner=="Hider" and Shared.Cinematics.HiderWin or Shared.Cinematics.HunterWin)
            Cine.Clock=Clamp(Cine.Length+Config.ResultShowTime-(R.RestartLeft or Cine.Length+Config.ResultShowTime),0,Cine.Length)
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
            else Cine.Clock=Clamp(Cine.Length+Config.ResultShowTime-(R.RestartLeft or 0),0,Cine.Length) end
        elseif ControlPressed(EqualsKey) or ControlPressed(Key.Enter) or ControlPressed(Key.Escape) or ControlPressed(Key.Space) then
            if Cine.Scene==Shared.Cinematics.Intro then
                Shared.Round.TimeLeft=math.max(0,Shared.Round.TimeLeft-(Shared.Round.IntroLeft or 0))
                Shared.Round.IntroLeft=0
            else
                Shared.Round.RestartLeft=math.min(Shared.Round.RestartLeft or Config.ResultShowTime,Config.ResultShowTime)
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
            if Line.Action=="Portal" or Line.Action=="Logout" or Line.Action=="Connect" or Line.Shot=="DreamBlur" then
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
        Txt("CineSkip",NetMode=="Client" and "모두 함께 감상 중" or "= / "..(SkipLabel and SkipLabel() or "Enter / Space").." 건너뛰기",
            {AnchorX=1,AnchorY=0,X=-220,Y=48,Width=420,Size=18,Color=Dim,Z=62})
    end
    -- END STORY CINEMATIC

    return {
        CheckTriggers = UpdateCinematicTriggers,
        Update = UpdateCinematic,
        Draw = DrawCinematic,
        Stop = StopCinematic,
        IsPlaying = function() return Cine ~= nil end,
    }
end
