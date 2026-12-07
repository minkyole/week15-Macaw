-- E plays character interactions. Scenery is fixed; test revolvers follow hands.
-- Isolated flat-floor interaction sandbox, cloned from the western prototype.
-- The production map and scripts remain unchanged. No terrain or imported props are required.
-- Facilities and scenery are authored in the map, never recreated or repositioned here.
local Town = {Facilities = {}, Residents = {}, Jobs = {}, Clock = 0, WaterUntil = 0,
              NoticeVersion = 0, ShiftVersion = 0, Round = 0, Message = "", MessageUntil = 0}
local Idle = "Animations/ActionAdventure/idle.masset"
local Inspect = "Animations/Mixamo/Inspecting.masset"
local Pick = "Animations/Mixamo/Picking Up Object.masset"
local Ready = false
local ShowDiagnostics = World.ShouldShowRuntimeDiagnostics and World.ShouldShowRuntimeDiagnostics()
local PlayerAttempted = false
local PlacementRetry = 0
local Homes = {"Water", "Neighbour", "Warehouse", "Saloon", "Shop", "Sheriff",
    "ChairRest", "BenchRest", "SpeechSpeaker", "SpeechAudience1", "SpeechAudience2",
    "SpeechAudience3", "SpeechAudience4", "Gunslinger"}
Town.ResidentHomes, Town.ResidentIndices = {}, {}
for Index, Home in ipairs(Homes) do
    local Name = "NPC_Western_" .. Index
    Town.ResidentHomes[Name], Town.ResidentIndices[Name] = Home, Index
end
local Definitions = {
    {"RevolverRange", "과녁을 향해 계속 사격하기", "Shooting", 12, nil, true},
    {"QuickDraw", "권총 사격 계속하기", "Shooting", 12, nil, true},
    {"SpeechPodium", "연단에서 연설하기", "SpeechSpeaker", 24, "Animations/Mixamo/Talking.masset"},
    {"SpeechAudience1", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience2", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience3", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience4", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience5", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience6", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"Chair01Rest", "마을 의자 1에 앉아 쉬기", "Rest", 6, nil, true},
    {"Chair02Rest", "마을 의자 2에 앉아 쉬기", "Rest", 6, nil, true},
    {"Bench01Left", "등받이 벤치 왼쪽에 앉기", "Rest", 6, nil, true},
    {"Bench01Right", "등받이 벤치 오른쪽에 앉기", "Rest", 6, nil, true},
    {"Bench02Left", "평벤치 왼쪽에 앉기", "Rest", 6, nil, true},
    {"Bench02Right", "평벤치 오른쪽에 앉기", "Rest", 6, nil, true},
    {"WaterHelp", "급수 도와주기", "Daily", 4, Inspect},
    {"WaterWipe", "흘린 물 닦기", "Daily", 4, Inspect},
    {"BucketLid", "물통 뚜껑 맞추기", "Daily", 4, Inspect},
    {"Stack", "상자 쌓기", "Daily", 4, Inspect},
    {"CratePass", "작업자에게 상자 인계하기", "Daily", 4, Inspect},
    {"FixCrate", "헐거운 상자 바로잡기", "Daily", 4, Inspect},
    {"Chalk", "분필로 검수 표시하기", "Daily", 4, Inspect},
    {"WorkBoard", "작업판 넘기기", "Daily", 4, Inspect},
    {"CartAlign", "손수레 정렬하기", "Daily", 4, Inspect},
    {"Sweep", "바닥 쓸기", "Daily", 4, Inspect},
    {"HoldDoor", "나무문 잡아 주기", "Daily", 4, Inspect},
    {"AlleyCrate", "빈 상자 주고받기", "Daily", 4, Inspect},
    {"PathChoice", "마룻널과 모래길 고르기", "Daily", 4, Inspect},
    {"Broom", "빗자루 사용 후 걸기", "Daily", 4, Inspect},
    {"HoldSign", "흔들리는 간판 받치기", "Daily", 4, Inspect},
    {"ChickenWait", "닭 떼 지나갈 때 기다리기", "Daily", 4, Inspect},
    {"CornerParcel", "모퉁이 운반대 이용하기", "Daily", 4, Inspect},
    {"Stall", "가판대 펼치기", "Daily", 4, Inspect},
    {"Trade", "거래 흉내 내기", "Daily", 4, Inspect},
    {"Photo", "사진 포즈 잡기", "Daily", 4, Inspect},
    {"Luggage", "짐표 대조", "Daily", 4, Inspect},
    {"TwoCart", "손수레 양쪽에서 밀기", "Daily", 4, Inspect},
    {"Arrival", "도착 안내판 뒤집기", "Daily", 4, Inspect},
    {"Telegraph", "전신기 치기", "Daily", 4, Inspect},
    {"Stamp", "봉투에 도장 찍기", "Daily", 4, Inspect},
    {"RouteClip", "노선도에 집게 옮기기", "Daily", 4, Inspect},
    {"Hat", "모자 인사", "Daily", 4, Inspect},
    {"Boot", "장화 흙 털기", "Daily", 4, Inspect},
    {"Handkerchief", "손수건 건네기", "Daily", 4, Inspect},
    {"Order", "자리 잡고 주문하기", "Daily", 4, Inspect},
    {"Toast", "건배하기", "Daily", 4, Inspect},
    {"Cards", "카드 한 판", "Daily", 4, Inspect},
    {"Serve", "쟁반으로 서빙하기", "Daily", 4, Inspect},
    {"ClearCups", "빈 잔 치우기", "Daily", 4, Inspect},
    {"Menu", "칠판 메뉴 쓰기", "Daily", 4, Inspect},
    {"WipeTable", "테이블 닦기", "Daily", 4, Inspect},
    {"Piano", "피아노 연주하기", "Daily", 4, Inspect},
    {"Door", "스윙 도어 밀기", "Daily", 4, Inspect},
    {"Cloth", "천 두 장 비교하기", "Daily", 4, Inspect},
    {"Stock", "선반 채우기", "Daily", 4, Inspect},
    {"Scale", "저울로 자루 달기", "Daily", 4, Inspect},
    {"Wrap", "꾸러미 포장하기", "Daily", 4, Inspect},
    {"Ledger", "장부 대조하기", "Daily", 4, Inspect},
    {"Parcel", "주문 꾸러미 받기", "Daily", 4, Inspect},
    {"EmptyCrate", "빈 나무 상자 내놓기", "Daily", 4, Inspect},
    {"Awning", "차양 끈 당기기", "Daily", 4, Inspect},
    {"Apple", "굴러간 사과 줍기", "Daily", 4, Inspect},
    {"PostNotice", "새 공지 붙이기", "Daily", 4, Inspect},
    {"RepairNotice", "찢어진 전단 정리", "Daily", 4, Inspect},
    {"Map", "마을 지도 펼치기", "Daily", 4, Inspect},
    {"Letter", "우편함에 편지 넣기", "Daily", 4, Inspect},
    {"Mail", "우편 자루 정리하기", "Daily", 4, Inspect},
    {"Clock", "바깥 시계 태엽 감기", "Daily", 4, Inspect},
    {"Overlook", "난간에서 광장 보기", "Daily", 4, Inspect},
    {"Groom", "말 빗질", "Daily", 4, Inspect},
    {"Hay", "건초 채우기", "Daily", 4, Inspect},
    {"Reins", "고삐 정리", "Daily", 4, Inspect},
    {"Bucket", "빈 물통 들기", "Inspect", 2, Pick},
    {"Fill1", "펌프 조작", "Pump", 4, Inspect},
    {"Queue1", "주변을 살피며 기다리기", "Queue", 1, Idle},
    {"Queue2", "뒤를 살피며 기다리기", "Queue", 1, Idle},
    {"Pour", "통에 물 붓기", "Inspect", 2, Inspect},
    {"ReturnBucket", "빈 통 반납", "Inspect", 2, Inspect},
    {"Delivery", "보급품 배달", "Reception", 2, Inspect},
    {"Rest", "벤치에서 쉬기", "Rest", 4, "Animations/Mixamo/Sitting Idle.masset", true},
    {"Supply", "배달 상자 챙기기", "Inspect", 2, Pick},
    {"ReturnCrate", "창고 작업 후 땀 닦기", "Inspect", 2, Inspect},
    {"CrateInspect", "상자 라벨 확인하기", "Inspect", 3, Inspect},
    {"Cart", "광차 점검", "Inspect", 3, "Animations/Mixamo/Kneeling Inspecting.masset"},
    {"Drink", "마시는 동작", "Drink", 4, "Animations/Mixamo/Drinking.masset"},
    {"SaloonRest", "앉아서 마시기", "Rest", 4, "Animations/Mixamo/Sitting Idle.masset", true},
    {"Bottle", "병 살펴보기", "Inspect", 3, Inspect},
    {"Sack", "자루 정리", "Inspect", 3, Pick},
    {"Notice", "급수 공지 읽기", "Notice", 3, Inspect, true},
    {"Lantern", "등불 점검", "Inspect", 3, Inspect},
    {"Dust", "옷의 먼지 털기", "Gesture", 2.64, Idle},
    {"TalkA", "대화 손짓", "Talk", 3.2, Idle},
    {"TalkB", "대화 응답", "Talk", 3.2, Idle},
    {"PassA", "통로 진입", "Pass", 0.1, Idle},
    {"PassB", "통로 진입 대기", "Pass", 0.1, Idle},
    {"PassExit", "통로 통과", "Pass", 0.1, Idle},
    {"PassAside", "옆으로 비켜서기", "Pass", 0.1, Idle},
    {"PassResume", "양보 후 통과", "Pass", 0.1, Idle},
}

-- One-shot durations follow the exact source frame count / frame rate.
-- Transitions play once; only sustained idle poses loop.
-- BEGIN TEST MOTION TIMING
local ClipDurations = {
    ["Inspecting"] = 3.1666666666666665,
    ["Picking Up Object"] = 3.433333333333333,
    ["Drinking Fountain"] = 10.233333333333333,
    ["Sitting Idle"] = 10.266666666666667,
    ["Kneeling Inspecting"] = 4.933333333333334,
    ["Drinking"] = 8.866666666666667,
    ["Stand To Sit"] = 2.2333333333333334,
    ["Sit To Stand"] = 2.2666666666666666,
    ["Sitting Drinking"] = 15.2,
    ["Looking Through Files Low"] = 14.4,
    ["Look Over Shoulder"] = 3.7666666666666666,
    ["Arm Stretching"] = 8.866666666666667,
    ["Wiping Sweat"] = 2.6333333333333333,
    ["Arm Gesture"] = 3.4,
    ["Head Nod Yes"] = 2.6,
    ["Cards"] = 9.1,
    ["Piano Playing"] = 22.833333333333332,
    ["Drawing Gun"] = 2,
    ["Pistol Aim"] = 7.1,
    ["Reloading"] = 3.6666666666666665,
    ["Lower Pistol"] = 5.366666666666666,
    ["Holding Idle"] = 6,
    ["Writing"] = 5,
    ["Push Start"] = 4.733333333333333,
    ["Pushing"] = 2.6666666666666665,
    ["Push Stop"] = 2.6,
    ["Male Standing Pose"] = 0.03333333333333333,
    ["Standing Greeting"] = 5.1,
    ["Typing"] = 16.466666666666665,
    ["Button Pushing"] = 3.2333333333333334,
    ["Check Shoe"] = 4.7,
    ["Reaching Out"] = 4,
    ["Sitting Talking"] = 44.06666666666667,
    ["Holding Down"] = 1.9,
    ["Working On Device"] = 6.433333333333334,
    ["Pulling A Rope"] = 14.733333333333333,
    ["Leaning"] = 3.3333333333333335,
    ["Pulling Lever"] = 6.266666666666667,
    ["Watering"] = 5.6,
    ["Standing Torch Inspect Upward"] = 6.566666666666666,
    ["Picking At Shirt"] = 1.7333333333333334,
    ["Talking"] = 10.266666666666667,
    ["Clapping"] = 1.1666666666666667,
    ["Pointing Gesture"] = 1.8333333333333333,
    ["Shaking Head No"] = 1.8,
    ["Look Away Gesture"] = 2.3333333333333335,
    ["Standing React Death Backward"] = 3.6333333333333333,
}
local SustainedClips = {
    ["Sitting Idle"] = true,
    ["Sitting Talking"] = true,
    ["Cards"] = true,
    ["Piano Playing"] = true,
    ["Typing"] = true,
    ["Holding Idle"] = true,
    ["Male Standing Pose"] = true,
    ["Look Over Shoulder"] = true,
    ["Talking"] = true,
}
-- END TEST MOTION TIMING

local function Clip(Name, Duration, Loop)
    return {Animation = "Animations/Mixamo/" .. Name .. ".masset",
        Duration = (Loop or SustainedClips[Name]) and Duration or (ClipDurations[Name] or Duration),
        Loop = Loop == true or SustainedClips[Name] == true}
end
local ShootingProfile = {Clip("Shooting (1)", 35 / 30, true)}
local ActionProfiles = {
    RevolverRange = ShootingProfile,
    QuickDraw = ShootingProfile,
    Chair01Rest = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    Chair02Rest = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    Bench01Left = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    Bench01Right = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    Bench02Left = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    Bench02Right = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)},
    WaterHelp = {Clip("Arm Gesture", 3.4), Clip("Inspecting", 3.17)},
    WaterWipe = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    BucketLid = {Clip("Inspecting", 3.17)},
    Stack = {Clip("Picking Up Object", 3.44), Clip("Holding Idle", 6)},
    CratePass = {Clip("Arm Gesture", 3.4), Clip("Holding Idle", 6)},
    FixCrate = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    Chalk = {Clip("Writing", 5)},
    WorkBoard = {Clip("Arm Gesture", 3.4), Clip("Looking Through Files Low", 14.4)},
    CartAlign = {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
    Sweep = {Clip("Kneeling Inspecting", 4.94)},
    HoldDoor = {Clip("Push Start", 4.74), Clip("Holding Idle", 6), Clip("Push Stop", 2.6)},
    AlleyCrate = {Clip("Arm Gesture", 3.4), Clip("Holding Idle", 6)},
    PathChoice = {Clip("Male Standing Pose", 6.47)},
    Broom = {Clip("Inspecting", 3.17), Clip("Arm Gesture", 3.4)},
    HoldSign = {Clip("Holding Idle", 6), Clip("Inspecting", 3.17)},
    ChickenWait = {Clip("Male Standing Pose", 6.47), Clip("Look Over Shoulder", 3.77)},
    CornerParcel = {Clip("Picking Up Object", 3.44), Clip("Holding Idle", 6)},
    Stall = {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
    Trade = {Clip("Arm Gesture", 3.4), Clip("Head Nod Yes", 2.6)},
    Photo = {Clip("Male Standing Pose", 3, true), Clip("Standing Greeting", 5.1)},
    Luggage = {Clip("Looking Through Files Low", 14.4), Clip("Inspecting", 3.17)},
    TwoCart = {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
    Arrival = {Clip("Arm Gesture", 3.4)},
    Telegraph = {Clip("Typing", 16.47)},
    Stamp = {Clip("Button Pushing", 3.24)},
    RouteClip = {Clip("Arm Gesture", 3.4), Clip("Inspecting", 3.17)},
    Hat = {Clip("Standing Greeting", 5.1)},
    Boot = {Clip("Check Shoe", 4.7)},
    Handkerchief = {Clip("Picking Up Object", 2.6), Clip("Reaching Out", 4)},
    Order = {Clip("Sitting Talking", 4), Clip("Sit To Stand", 2.27)},
    Toast = {Clip("Arm Gesture", 2.6), Clip("Drinking", 2.6)},
    Cards = {Clip("Cards", 5), Clip("Sit To Stand", 2.6)},
    Serve = {Clip("Holding Idle", 6), Clip("Holding Down", 1.9)},
    ClearCups = {Clip("Picking Up Object", 3.44), Clip("Holding Down", 1.9)},
    Menu = {Clip("Writing", 5)},
    WipeTable = {Clip("Inspecting", 2.6)},
    Piano = {Clip("Piano Playing", 6), Clip("Sit To Stand", 2.6)},
    Door = {Clip("Push Start", 4.74), Clip("Push Stop", 2.6)},
    Cloth = {Clip("Picking Up Object", 2.6), Clip("Inspecting", 2.6)},
    Stock = {Clip("Picking Up Object", 2.6), Clip("Inspecting", 2.6)},
    Scale = {Clip("Picking Up Object", 2.6), Clip("Inspecting", 2.6)},
    Wrap = {Clip("Working On Device", 6.44)},
    Ledger = {Clip("Looking Through Files Low", 2.6)},
    Parcel = {Clip("Arm Gesture", 2.6), Clip("Picking Up Object", 2.6)},
    EmptyCrate = {Clip("Picking Up Object", 2.6)},
    Awning = {Clip("Pulling A Rope", 14.74)},
    Apple = {Clip("Picking Up Object", 2.6)},
    PostNotice = {Clip("Arm Gesture", 2.6), Clip("Inspecting", 2.6)},
    RepairNotice = {Clip("Inspecting", 2.6)},
    Map = {Clip("Looking Through Files Low", 2.6), Clip("Arm Gesture", 2.6)},
    Letter = {Clip("Reaching Out", 4)},
    Mail = {Clip("Picking Up Object", 2.6), Clip("Inspecting", 2.6)},
    Clock = {Clip("Working On Device", 6.44)},
    Overlook = {Clip("Leaning", 3.34)},
    Groom = {Clip("Inspecting", 3.17)},
    Hay = {Clip("Holding Down", 1.9)},
    Reins = {Clip("Pulling A Rope", 14.74)},
    Bucket = {Clip("Picking Up Object", 3.44), Clip("Holding Idle", 6)},
    Fill1 = {Clip("Pulling Lever", 6.27)},
    Queue1 = {Clip("Male Standing Pose", 6.47, true)},
    Queue2 = {Clip("Look Over Shoulder", 3.77, true)},
    Pour = {Clip("Watering", 5.6)},
    ReturnBucket = {Clip("Holding Down", 1.9)},
    Delivery = {Clip("Holding Down", 1.9)},
    Rest = {Clip("Sitting Idle", 4, true),
        Clip("Sit To Stand", 2.27)},
    Supply = {Clip("Picking Up Object", 3.44), Clip("Holding Idle", 6)},
    ReturnCrate = {Clip("Wiping Sweat", 2.64)},
    CrateInspect = {Clip("Inspecting", 3.17)},
    Cart = {Clip("Kneeling Inspecting", 4.94)},
    Drink = {Clip("Drinking", 8.87)},
    SaloonRest = {Clip("Sitting Drinking", 15.2),
        Clip("Sit To Stand", 2.27)},
    Bottle = {Clip("Inspecting", 3.17)},
    Sack = {Clip("Picking Up Object", 3.44)},
    Notice = {Clip("Male Standing Pose", 3.5, true)},
    Lantern = {Clip("Standing Torch Inspect Upward", 6.57)},
    Dust = {Clip("Picking At Shirt", 1.74)},
    TalkA = {Clip("Talking", 10.27)},
    TalkB = {Clip("Head Nod Yes", 2.6)},
}
local NpcOnly = {SpeechPodium = true, TalkA = true, TalkB = true, PassA = true, PassB = true,
    PassExit = true, PassAside = true, PassResume = true}

-- BEGIN TEST ANIMATION COPIES
local AnimationCopies = {
    ["Ch02_nonPBR"] = {
        ["Animations/ActionAdventure/idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/idle.masset",
        ["Animations/ActionAdventure/walking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/walking.masset",
        ["Animations/Mixamo/Inspecting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Inspecting.masset",
        ["Animations/Mixamo/Picking Up Object.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Picking Up Object.masset",
        ["Animations/Mixamo/Drinking Fountain.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Drinking Fountain.masset",
        ["Animations/Mixamo/Sitting Idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Sitting Idle.masset",
        ["Animations/Mixamo/Kneeling Inspecting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Kneeling Inspecting.masset",
        ["Animations/Mixamo/Drinking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Drinking.masset",
        ["Animations/Farming/watering.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/watering.masset",
        ["Animations/Farming/holding walk.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/holding walk.masset",
        ["Animations/Farming/holding idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/holding idle.masset",
        ["Animations/Mixamo/Stand To Sit.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Stand To Sit.masset",
        ["Animations/Mixamo/Sit To Stand.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Sit To Stand.masset",
        ["Animations/Mixamo/Sitting Drinking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Sitting Drinking.masset",
        ["Animations/Mixamo/Looking Through Files Low.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Looking Through Files Low.masset",
        ["Animations/Mixamo/Look Over Shoulder.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Look Over Shoulder.masset",
        ["Animations/Mixamo/Arm Stretching.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Arm Stretching.masset",
        ["Animations/Mixamo/Wiping Sweat.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Wiping Sweat.masset",
        ["Animations/Mixamo/Arm Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Arm Gesture.masset",
        ["Animations/Mixamo/Head Nod Yes.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Head Nod Yes.masset",
        ["Animations/Mixamo/Cards.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Cards.masset",
        ["Animations/Mixamo/Piano Playing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Piano Playing.masset",
        ["Animations/Mixamo/Drawing Gun.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Drawing Gun.masset",
        ["Animations/Mixamo/Pistol Aim.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pistol Aim.masset",
        ["Animations/Mixamo/Reloading.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Reloading.masset",
        ["Animations/Mixamo/Lower Pistol.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Lower Pistol.masset",
        ["Animations/Mixamo/Holding Idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Holding Idle.masset",
        ["Animations/Mixamo/Writing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Writing.masset",
        ["Animations/Mixamo/Push Start.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Push Start.masset",
        ["Animations/Mixamo/Pushing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pushing.masset",
        ["Animations/Mixamo/Push Stop.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Push Stop.masset",
        ["Animations/Mixamo/Male Standing Pose.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Male Standing Pose.masset",
        ["Animations/Mixamo/Standing Greeting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Standing Greeting.masset",
        ["Animations/Mixamo/Typing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Typing.masset",
        ["Animations/Mixamo/Button Pushing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Button Pushing.masset",
        ["Animations/Mixamo/Check Shoe.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Check Shoe.masset",
        ["Animations/Mixamo/Reaching Out.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Reaching Out.masset",
        ["Animations/Mixamo/Sitting Talking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Sitting Talking.masset",
        ["Animations/Mixamo/Holding Down.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Holding Down.masset",
        ["Animations/Mixamo/Working On Device.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Working On Device.masset",
        ["Animations/Mixamo/Pulling A Rope.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pulling A Rope.masset",
        ["Animations/Mixamo/Leaning.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Leaning.masset",
        ["Animations/Mixamo/Pulling Lever.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pulling Lever.masset",
        ["Animations/Mixamo/Watering.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Watering.masset",
        ["Animations/Mixamo/Standing Torch Inspect Upward.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Standing Torch Inspect Upward.masset",
        ["Animations/Mixamo/Picking At Shirt.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Picking At Shirt.masset",
        ["Animations/Mixamo/Talking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Talking.masset",
        ["Animations/Mixamo/Clapping.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Clapping.masset",
        ["Animations/Mixamo/Pointing Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pointing Gesture.masset",
        ["Animations/Mixamo/Shaking Head No.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Shaking Head No.masset",
        ["Animations/Mixamo/Look Away Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Look Away Gesture.masset",
        ["Animations/ActionAdventure/hard landing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/hard landing.masset",
        ["Animations/Mixamo/Standing React Death Backward.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Standing React Death Backward.masset",
        ["Animations/ActionAdventure/cover to stand.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/cover to stand.masset",
        ["Animations/Capoeira/martelo 2.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Capoeira/martelo 2.masset",
        ["Animations/ActionAdventure/stand to cover.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/stand to cover.masset",
        ["Animations/Taunt/OldJumpWalk.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Taunt/OldJumpWalk.masset",
        ["Animations/Capoeira/ginga variation 2.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Capoeira/ginga variation 2.masset",
        ["Animations/ActionAdventure/idle (2).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/idle (2).masset",
        ["Animations/ActionAdventure/idle (4).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/idle (4).masset",
        ["Animations/ActionAdventure/idle (5).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/idle (5).masset",
        ["Animations/ActionAdventure/idle (3).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/ActionAdventure/idle (3).masset",
        ["Animations/FemaleLocomotion/idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/FemaleLocomotion/idle.masset",
        ["Animations/Farming/pull plant.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/pull plant.masset",
        ["Animations/Farming/dig and plant seeds.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/dig and plant seeds.masset",
        ["Animations/Farming/plant a plant.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/plant a plant.masset",
        ["Animations/Farming/pick fruit.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/pick fruit.masset",
        ["Animations/Farming/box idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/box idle.masset",
        ["Animations/Farming/kneeling idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Farming/kneeling idle.masset",
    },
    ["Ch38_nonPBR"] = {
        ["Animations/ActionAdventure/idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/idle.masset",
        ["Animations/ActionAdventure/walking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/walking.masset",
        ["Animations/Mixamo/Inspecting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Inspecting.masset",
        ["Animations/Mixamo/Picking Up Object.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Picking Up Object.masset",
        ["Animations/Mixamo/Drinking Fountain.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Drinking Fountain.masset",
        ["Animations/Mixamo/Sitting Idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Sitting Idle.masset",
        ["Animations/Mixamo/Kneeling Inspecting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Kneeling Inspecting.masset",
        ["Animations/Mixamo/Drinking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Drinking.masset",
        ["Animations/Farming/watering.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/watering.masset",
        ["Animations/Farming/holding walk.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/holding walk.masset",
        ["Animations/Farming/holding idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/holding idle.masset",
        ["Animations/Mixamo/Stand To Sit.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Stand To Sit.masset",
        ["Animations/Mixamo/Sit To Stand.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Sit To Stand.masset",
        ["Animations/Mixamo/Sitting Drinking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Sitting Drinking.masset",
        ["Animations/Mixamo/Looking Through Files Low.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Looking Through Files Low.masset",
        ["Animations/Mixamo/Look Over Shoulder.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Look Over Shoulder.masset",
        ["Animations/Mixamo/Arm Stretching.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Arm Stretching.masset",
        ["Animations/Mixamo/Wiping Sweat.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Wiping Sweat.masset",
        ["Animations/Mixamo/Arm Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Arm Gesture.masset",
        ["Animations/Mixamo/Head Nod Yes.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Head Nod Yes.masset",
        ["Animations/Mixamo/Cards.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Cards.masset",
        ["Animations/Mixamo/Piano Playing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Piano Playing.masset",
        ["Animations/Mixamo/Drawing Gun.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Drawing Gun.masset",
        ["Animations/Mixamo/Pistol Aim.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pistol Aim.masset",
        ["Animations/Mixamo/Reloading.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Reloading.masset",
        ["Animations/Mixamo/Lower Pistol.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Lower Pistol.masset",
        ["Animations/Mixamo/Holding Idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Holding Idle.masset",
        ["Animations/Mixamo/Writing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Writing.masset",
        ["Animations/Mixamo/Push Start.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Push Start.masset",
        ["Animations/Mixamo/Pushing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pushing.masset",
        ["Animations/Mixamo/Push Stop.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Push Stop.masset",
        ["Animations/Mixamo/Male Standing Pose.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Male Standing Pose.masset",
        ["Animations/Mixamo/Standing Greeting.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Standing Greeting.masset",
        ["Animations/Mixamo/Typing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Typing.masset",
        ["Animations/Mixamo/Button Pushing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Button Pushing.masset",
        ["Animations/Mixamo/Check Shoe.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Check Shoe.masset",
        ["Animations/Mixamo/Reaching Out.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Reaching Out.masset",
        ["Animations/Mixamo/Sitting Talking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Sitting Talking.masset",
        ["Animations/Mixamo/Holding Down.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Holding Down.masset",
        ["Animations/Mixamo/Working On Device.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Working On Device.masset",
        ["Animations/Mixamo/Pulling A Rope.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pulling A Rope.masset",
        ["Animations/Mixamo/Leaning.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Leaning.masset",
        ["Animations/Mixamo/Pulling Lever.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pulling Lever.masset",
        ["Animations/Mixamo/Watering.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Watering.masset",
        ["Animations/Mixamo/Standing Torch Inspect Upward.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Standing Torch Inspect Upward.masset",
        ["Animations/Mixamo/Picking At Shirt.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Picking At Shirt.masset",
        ["Animations/Mixamo/Talking.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Talking.masset",
        ["Animations/Mixamo/Clapping.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Clapping.masset",
        ["Animations/Mixamo/Pointing Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pointing Gesture.masset",
        ["Animations/Mixamo/Shaking Head No.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Shaking Head No.masset",
        ["Animations/Mixamo/Look Away Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Look Away Gesture.masset",
        ["Animations/ActionAdventure/hard landing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/hard landing.masset",
        ["Animations/Mixamo/Standing React Death Backward.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Standing React Death Backward.masset",
        ["Animations/ActionAdventure/cover to stand.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/cover to stand.masset",
        ["Animations/Capoeira/martelo 2.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Capoeira/martelo 2.masset",
        ["Animations/ActionAdventure/stand to cover.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/stand to cover.masset",
        ["Animations/Taunt/OldJumpWalk.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Taunt/OldJumpWalk.masset",
        ["Animations/Capoeira/ginga variation 2.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Capoeira/ginga variation 2.masset",
        ["Animations/ActionAdventure/idle (2).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/idle (2).masset",
        ["Animations/ActionAdventure/idle (4).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/idle (4).masset",
        ["Animations/ActionAdventure/idle (5).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/idle (5).masset",
        ["Animations/ActionAdventure/idle (3).masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/ActionAdventure/idle (3).masset",
        ["Animations/FemaleLocomotion/idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/FemaleLocomotion/idle.masset",
        ["Animations/Farming/pull plant.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/pull plant.masset",
        ["Animations/Farming/dig and plant seeds.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/dig and plant seeds.masset",
        ["Animations/Farming/plant a plant.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/plant a plant.masset",
        ["Animations/Farming/pick fruit.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/pick fruit.masset",
        ["Animations/Farming/box idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/box idle.masset",
        ["Animations/Farming/kneeling idle.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Farming/kneeling idle.masset",
    },
}
function Town.AnimationFor(Entry, Animation)
    local Model = Entry and Entry.Kind == "Player" and (Entry.Model or "Ch38_nonPBR") or "Ch02_nonPBR"
    local Copies = AnimationCopies[Model]
    return Copies and Copies[Animation] or Animation
end
-- END TEST ANIMATION COPIES



-- Public IDs match the named Blackboard keys in StartResidentRoutine.
Town.Keys = {Destination = 1, HasDestination = 2, UseFacility = 3, ActionComplete = 4,
             EventPending = 5, Interrupted = 6, Carrying = 7, SlotReserved = 8}

local function Distance(A, B)
    return Vector.new(A.x - B.x, A.y - B.y, 0):Length()
end

local function Message(Text)
    Town.Message, Town.MessageUntil = Text, Town.Clock + 5
end

local RuntimeFailures = {}
function Town.ReportFailure(Context, Failure)
    local Text = Context .. ": " .. tostring(Failure)
    if RuntimeFailures[Context] ~= Text then
        RuntimeFailures[Context] = Text
        if World.ReportWarning then pcall(World.ReportWarning, Text) else print(Text) end
    end
    if ShowDiagnostics then Message("테스트 작업 오류 · 로그 확인: " .. Context) end
end

local function Facility(Id, Label, Kind, Duration, Animation, Public)
    local Marker = assert(World.FindActor("WesternFacility_" .. Id))
    local Placement = Marker:GetActorTransform()
    local Value = {Id = Id, Label = Label, Kind = Kind, Actor = Marker,
        Position = Vector.new(Placement.Location.x, Placement.Location.y, Placement.Location.z),
        Rotation = Placement.Rotation:Normalized(),
        Duration = Duration, Animation = Animation or Inspect, Public = Public}
    Value.Phases = ActionProfiles[Id]
    if Value.Phases then
        Value.Duration = 0
        for _, Phase in ipairs(Value.Phases) do
            Value.Duration = Value.Duration + Phase.Duration
        end
        Value.Animation = Value.Phases[1].Animation
    end
    Town.Facilities[Id] = Value
    return Value
end

function Town.IsWaterOpen()
    return Town.Clock < Town.WaterUntil
end

function Town.Release(Entry)
    local Job = Town.Jobs[Entry.Id]
    -- Clear ownership before restoring visuals so a failed restore cannot
    -- strand an interaction or keep its facility occupied.
    Town.Jobs[Entry.Id] = nil
    Shared.Game.SetAction(Entry, nil)
    if Job and Job.Facility.User == Entry then
        Job.Facility.User = nil
        if Job.Facility.Kind == "SpeechSpeaker" then Town.SpeechStartedAt = nil end
    end
    if Job and Town.Shooting then Town.Shooting.Release(Job) end
    if Job and Town.Social then Town.Social.OnReleased(Entry, Job) end
end

function Town.FailEntry(Entry, Context, Failure)
    Town.ReportFailure(Context, Failure)
    Town.Release(Entry)
    Entry.WesternFault = tostring(Failure)
    if Entry.WesternTree then
        Entry.WesternTree:SetBlackboardBoolean(Town.Keys.ActionComplete, true)
        Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
    end
end

local function Allowed(Entry, FacilityRef)
    return (Entry.Kind ~= "Player" or not NpcOnly[FacilityRef.Id])
        and (Entry.Role ~= "Hunter" or FacilityRef.Public == true)
end

local PlayerUseRange = 1.8

local function PlayerFacilityDistance(Location, Target)
    local Offset = Location - Target.Position
    if math.abs(Offset.z - 0.9) >= 0.6 then return math.huge end
    return Vector.new(Offset.x, Offset.y, 0):Length()
end

function Town.Nearest(Entry, ReadyOnly)
    local Best, Range
    local Location = Entry.Actor:GetActorLocation()
    for _, Value in pairs(Town.Facilities) do
        local D = PlayerFacilityDistance(Location, Value)
        if not Value.Hidden and D <= PlayerUseRange and (not Range or D < Range) and Allowed(Entry, Value)
            and (not ReadyOnly or Town.CanStartPlayerInteraction(Entry, Value, Location)) then
            Best, Range = Value, D
        end
    end
    return Best
end

function Town.FacilityStatus(Target)
    if not Target then return "NoFacility" end
    local Owner = Target.User
    if Owner then
        local Job = Town.Jobs[Owner.Id]
        local Related = Job and Job.Facility.RelatedFacility == Target
        local Owns = Job and (Job.Facility == Target or Related)
        if not Owns or not Owner.Actor:IsValid() or Shared.Game.IsDown(Owner)
            or Town.Clock > Job.LeaseUntil then
            Target.User = nil
            if Owns then Town.Release(Owner) end
        end
    end
    local Reserved = Target.ReservedFor
    if Reserved then
        local Member = Reserved.WesternSocial
        if not Member or Member.Slot ~= Target or Member.Session.Closing then
            Target.ReservedFor = nil
        end
    end
    Owner = Target.User
    if Owner then
        local Job = Town.Jobs[Owner.Id]
        return Job and Job.Started and "Occupied" or "Approaching"
    end
    return Target.ReservedFor and "Approaching" or "Available"
end

local function CanYieldToPlayer(Owner, Entry)
    if not Owner or Owner == Entry then return true end
    local Member = Owner.WesternSocial
    return Owner.Kind == "NPC" and not (Member and Member.Session.PlayerLed)
end

function Town.CanPlayerTakeFacility(Entry, Target)
    return Entry.Kind == "Player" and CanYieldToPlayer(Target.User, Entry)
        and CanYieldToPlayer(Target.ReservedFor, Entry)
end

function Town.CanStartPlayerInteraction(Entry, Target, Location)
    if Town.Social then Target = Town.Social.Select(Entry, Target, true, true) end
    if not Target or not Allowed(Entry, Target) or not Town.CanPlayerTakeFacility(Entry, Target)
        or PlayerFacilityDistance(Location, Target) > PlayerUseRange then return false end
    local Actor = Entry.Actor
    if not Actor.SweepLocation then return true end
    local Occupant = Target.User or (Target.Yield and Target.Yield.Owner)
    local Ignored = Occupant and Occupant.Kind == "NPC" and Occupant.Actor:IsValid() and Occupant.Actor or nil
    local Destination = Target.Position + Vector.new(0, 0, 0.9)
    return Shared.Game.IsWesternFacilityApproachClear(Actor, Location, Destination, Ignored)
end

function Town.PlayerTarget(Entry)
    if Entry and not Entry.WesternInputBlocked and not Town.Jobs[Entry.Id]
        and not Entry.WesternRecovery and not Shared.Game.IsDown(Entry) then
        return Town.Nearest(Entry, true)
    end
end

function Town.YieldFacilityToPlayer(Entry, Target)
    if not Town.CanPlayerTakeFacility(Entry, Target) then return end

    for _, Owner in pairs({Target.User, Target.ReservedFor}) do
        if Owner ~= Entry and (Owner == Target.User or Owner == Target.ReservedFor) then
            local Job = Town.Jobs[Owner.Id]
            local WasUsing = Owner == Target.User and Job and Job.Started
            local StepAside = WasUsing or (Owner == Target.User and Job
                and PlayerFacilityDistance(Owner.Actor:GetActorLocation(), Target) < 0.85)
            local Phases = WasUsing and (Job.Social and Job.Social.Phases or Job.Facility.Phases)
            local Exit = Phases and Phases[#Phases]
            if Exit and not Exit.Animation:find("Sit To Stand", 1, true) then Exit = nil end
            if Town.Social then Town.Social.CancelEntry(Owner, "플레이어 사용") end
            -- A resident approaching a social slot may still be doing another job.
            if Target.User == Owner then Town.Release(Owner) end
            if Owner.WesternTree then
                Owner.WesternTree:SetBlackboardBoolean(Town.Keys.ActionComplete, true)
                Owner.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
            end
            if StepAside then
                Owner.WesternRecovery = nil
                Shared.Game.BeginWesternFacilityYield(Owner, Target, Entry, Exit)
            end
        end
    end
end

function Town.Reserve(Entry, Target, PlayerRequested)
    if Target and not Allowed(Entry, Target) then return false, "NotAllowed" end
    Town.FacilityStatus(Target)
    if Town.Social then
        local Selected, Reason = Town.Social.Select(Entry, Target, PlayerRequested)
        if not Selected then return false, Reason or "NoFacility" end
        Target = Selected
    end
    if not Target then return false, "NoFacility" end
    if not Allowed(Entry, Target) then return false, "NotAllowed" end
    local Status = Town.FacilityStatus(Target)
    if PlayerRequested then Town.YieldFacilityToPlayer(Entry, Target) end
    if Entry.Kind == "NPC" and Target.Yield and Target.Yield.Owner.Actor:IsValid() then
        return false, "Occupied"
    end
    if Target.ReservedFor and Target.ReservedFor ~= Entry then return false, "Approaching" end
    if Target.User and Target.User ~= Entry then return false, Status end
    local Current = Town.Jobs[Entry.Id]
    if Current and Current.Facility == Target then return true end
    Town.Release(Entry)
    Target.User = Entry
    local TravelTime = Distance(Entry.Actor:GetActorLocation(), Target.Position) / 1.55
    Town.Jobs[Entry.Id] = {Facility = Target, Owner = Entry, Elapsed = 0, Started = false, Yield = Target.Yield,
        LeaseUntil = Town.Clock + math.max(10, TravelTime + Target.Duration + 8)}
    if Town.Social then Town.Social.OnReserved(Entry, Town.Jobs[Entry.Id]) end
    return true
end

local function StartedAt(Id)
    local User = Town.Facilities[Id].User
    local Job = User and Town.Jobs[User.Id]
    return Job and Job.Started
end

-- All listeners, including a player joining mid-speech, follow the speaker's clock.
-- These are visual gestures; no recorded voice is played.
local function SpeechClip(Entry, Clip)
    local Model = Entry.Kind == "Player" and (Entry.Model or "Ch38_nonPBR") or "Ch02_nonPBR"
    return "TestScenes/WesternInteractionTest/SpeechAnimationsV1/" .. Model .. "/" .. Clip .. ".masset"
end

function Town.SpeechFacing(FacilityRef)
    local X, Y = 0, 0
    if FacilityRef.Kind == "Shooting" then
        return FacilityRef.Rotation
    elseif FacilityRef.Kind == "SpeechSpeaker" then
        for Index = 1, 6 do
            local Position = Town.Facilities["SpeechAudience" .. Index].Position
            X, Y = X + Position.x / 6, Y + Position.y / 6
        end
    elseif FacilityRef.Kind == "SpeechAudience" then
        local Position = Town.Facilities.SpeechPodium.Position
        X, Y = Position.x, Position.y
    else
        return FacilityRef.Rotation
    end
    local DeltaX, DeltaY = X - FacilityRef.Position.x, Y - FacilityRef.Position.y
    if DeltaX * DeltaX + DeltaY * DeltaY < 0.0001 then return FacilityRef.Rotation end
    -- These copied Mixamo models face local -Y. The marker arrow uses +X.
    return Quat.new(Vector.new(0, 0, 1), math.atan2(DeltaY, DeltaX) + math.pi / 2)
end

local function SpeechAnimation(Entry, Job)
    local Speaker = Town.Facilities.SpeechPodium.User
    local Speaking = Speaker and Speaker.Actor:IsValid() and not Shared.Game.IsDown(Speaker)
        and Town.Jobs[Speaker.Id] and Town.Jobs[Speaker.Id].Started and Town.SpeechStartedAt
    if not Speaking then
        return SpeechClip(Entry, "ActionAdventure/idle"), true, 0
    end
    local Elapsed = math.max(0, Town.Clock - Town.SpeechStartedAt)
    local Within = Elapsed % 24
    local Phase = Within < 12 and 1 or (Within < 18 and 2 or 3)
    local SpeakerClips = {"Mixamo/Talking", "Mixamo/Arm Gesture", "Mixamo/Pointing Gesture"}
    local AudienceClips = {"ActionAdventure/idle", "Mixamo/Clapping", "Mixamo/Arm Gesture"}
    local Clips = Job.Facility.Kind == "SpeechSpeaker" and SpeakerClips or AudienceClips
    return SpeechClip(Entry, Clips[Phase]),
        true, math.floor(Elapsed / 24) * 3 + Phase
end

function Town.JobAnimation(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job then return nil end
    if Job.Facility.Kind == "SpeechSpeaker" or Job.Facility.Kind == "SpeechAudience" then
        return SpeechAnimation(Entry, Job)
    end
    if Town.Social and Job.Social then return Town.Social.Animation(Entry, Job) end
    local Elapsed = Job.Elapsed
    if Job.Facility.Kind == "Talk" and not (Town.Pair and Town.Pair.TalkStart) then
        return Town.AnimationFor(Entry, Idle), true
    end
    local Phases = Job.Facility.Phases
    if Phases then
        for Index, Phase in ipairs(Phases) do
            if Elapsed < Phase.Duration or Index == #Phases then
                local PlaybackPhase = (Job.Cycle or 0) * #Phases + Index
                return Town.AnimationFor(Entry, Phase.Animation), Phase.Loop, PlaybackPhase
            end
            Elapsed = Elapsed - Phase.Duration
        end
    end
    return Town.AnimationFor(Entry, Job.Facility.Animation), true
end

function Town.Start(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Allowed(Entry, Job.Facility) then return nil end
    local Location = Entry.Actor:GetActorLocation()
    if Entry.Kind == "Player" then
        if PlayerFacilityDistance(Location, Job.Facility) > PlayerUseRange
            or (Job.Yield and Job.Yield.Waiting and Job.Yield.Owner.Actor:IsValid()) then return nil end
        if Job.Yield and not Job.Started and Entry.Actor.SweepLocation
            and Entry.Actor:SweepLocation(Location, Job.Facility.Position + Vector.new(0, 0, 0.9)).BlockingHit then
            return nil
        end
    elseif Distance(Location, Job.Facility.Position) > 1.8 then
        return nil
    end
    if Job.Started then return Town.JobAnimation(Entry) end
    Job.Started, Job.Elapsed = true, 0
    if Job.Facility.Id == "Queue1" and Entry.WesternEvent == "Water" then
        Entry.WesternQueueAtFront = true
    end
    Job.LeaseUntil = Town.Clock + Job.Facility.Duration + 8
    local PoseValue = Entry.Actor:GetActorTransform()
    -- Navigation arrival and E range are wider than the animation contact point.
    -- Align feet to the authored station before playing a contact animation.
    PoseValue.Location = Vector.new(Job.Facility.Position.x, Job.Facility.Position.y,
        Job.Facility.Position.z + 0.9)
    PoseValue.Rotation = Town.SpeechFacing(Job.Facility) or PoseValue.Rotation
    Entry.Actor:SetActorTransform(PoseValue)
    Shared.Game.SetAction(Entry, "WesternInteraction")
    if Town.Shooting then Town.Shooting.Start(Job) end
    if Job.Facility.Kind == "SpeechSpeaker" then Town.SpeechStartedAt = Town.Clock end
    if Town.Social then Town.Social.OnStart(Entry, Job) end
    return Town.JobAnimation(Entry)
end

local function Complete(Entry, Job)
    local Id = Job.Facility.Id
    if Id == "Notice" then
        Entry.WesternNotice = Town.NoticeVersion
        if Entry.WesternEvent == "Notice" then
            Entry.WesternNext = Entry.WesternHome == "Sheriff" and "Lantern" or "Bottle"
        end
    elseif Id == "Fill1" then
        if Entry.WesternEvent == "Water" then Entry.WesternNext = "Rest" end
        Entry.WesternQueueAtFront = nil
    elseif Town.Pair and Town.Pair.Kind == "Pass" then
        if Id == "PassExit" then Town.Pair.Passed = true end
        if Id == "PassResume" then Town.Pair.Finished = true end
    end
    if Entry.WesternPlan and Entry.WesternPlan[1] == Id then
        table.remove(Entry.WesternPlan, 1)
    end
    if Entry.WesternEvent == "Notice" and Id == "Notice"
        or Entry.WesternEvent == "Water" and Id == "Fill1"
        or Entry.WesternEvent == "Shift" and Id == "Supply" then
        Entry.WesternEvent = nil
    end
    Job.Completed = true
    if Town.Social then Town.Social.OnComplete(Entry, Job) end
    return true
end

function Town.Advance(Entry, DeltaTime)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Job.Started or Job.Completed then return Job and Job.Completed end
    if Shared.Game.IsDown(Entry) or Distance(Entry.Actor:GetActorLocation(), Job.Facility.Position) > 1.8
        or not Allowed(Entry, Job.Facility) then return nil end
    if Town.Social and Job.Social then return Town.Social.Advance(Entry, Job) end
    local Id, Kind = Job.Facility.Id, Job.Facility.Kind
    if Kind == "SpeechSpeaker" or Kind == "SpeechAudience" then
        if Entry.Actor.StopMovement then pcall(Entry.Actor.StopMovement, Entry.Actor) end
        local Pose = Entry.Actor:GetActorTransform()
        Pose.Rotation = Town.SpeechFacing(Job.Facility)
        Entry.Actor:SetActorTransform(Pose)
        Job.LeaseUntil = Town.Clock + 8
        Job.Elapsed = Job.Elapsed + DeltaTime
        return false
    end
    if Kind == "Queue" then
        if Entry.WesternEvent == "Water" then
            local Next = Town.WaterTarget(Entry)
            Job.LeaseUntil = Town.Clock + 5
            Job.Elapsed = Job.Elapsed + DeltaTime
            if Job.Elapsed >= 0.8 and Next ~= Job.Facility and (not Next or not Next.User) then
                return Complete(Entry, Job)
            end
            return false
        end
        if Town.Facilities.Fill1.User then
            Job.LeaseUntil = Town.Clock + 5
            return false
        end
    elseif Kind == "Talk" then
        local Pair = Town.Pair
        if not Pair or Pair.Kind ~= "Talk" then return nil end
        if not Pair.TalkStart and StartedAt("TalkA") and StartedAt("TalkB") then
            Pair.TalkStart = Town.Clock
        end
        if not Pair.TalkStart then return false end
        Job.Elapsed = Town.Clock - Pair.TalkStart
        if Job.Elapsed >= Job.Facility.Duration then
            Pair[Id .. "Done"] = true
            return Complete(Entry, Job)
        end
        return false
    elseif Kind == "Pass" then
        if not Town.Pair or Town.Pair.Kind ~= "Pass" then return nil end
        if Id == "PassA" and not StartedAt("PassAside") then return false end
        if Id == "PassB" and not StartedAt("PassA") then return false end
        if Id == "PassAside" and not Town.Pair.Passed then return false end
    end
    if Kind == "Shooting" and Town.Shooting then
        Town.Shooting.Advance(Entry, Job, DeltaTime)
        Job.LeaseUntil = Town.Clock + 8
        return false
    end
    Job.Elapsed = Job.Elapsed + DeltaTime
    if Entry.Kind == "Player" and not Job.Finishing then
        local Duration = Job.Facility.Duration
        local Phases = Job.Facility.Phases
        local Exit = Phases and Phases[#Phases]
        if Exit and #Phases >= 2 and Exit.Animation:find("Sit To Stand", 1, true) then
            Duration = Duration - Exit.Duration
        end
        if Job.Elapsed >= Duration then
            Job.Cycle = (Job.Cycle or 0) + math.floor(Job.Elapsed / Duration)
            Job.Elapsed = Job.Elapsed % Duration
        end
        Job.LeaseUntil = Town.Clock + Job.Facility.Duration + 8
        return false
    end
    if Job.Elapsed >= Job.Facility.Duration then return Complete(Entry, Job) end
    return false
end

-- Keep the seat reserved while getting up. Hits still release it immediately.
function Town.Cancel(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or Job.Finishing then return end
    local Phases = Job.Facility.Phases
    if Job.Started and not Job.Social and Phases and #Phases >= 2
        and Phases[#Phases].Animation:find("Sit To Stand", 1, true) then
        Job.Elapsed = math.max(Job.Elapsed, Job.Facility.Duration - Phases[#Phases].Duration)
        Job.Finishing = true
        return
    end
    Town.Release(Entry)
end

function Town.WaterTarget(Entry)
    if Town.Social and Town.Clock < Town.Social.MaintenanceUntil then
        Entry.WesternEvent, Entry.WesternQueueAtFront = nil, nil
        return Town.Facilities[Entry.WesternIndex % 2 == 0 and "Rest" or "ReturnBucket"]
    end
    local Rank = 0
    local PumpUser = Town.Facilities.Fill1.User
    for _, Resident in ipairs(Town.Residents) do
        if Resident.WesternEvent == "Water" and Resident.Actor:IsValid()
            and not Shared.Game.IsDown(Resident) and Resident ~= PumpUser then
            Rank = Rank + 1
            if Resident == Entry then
                if Rank == 1 then
                    if Entry.WesternQueueAtFront and not Town.Facilities.Fill1.User then
                        return Town.Facilities.Fill1
                    end
                    return Town.Facilities.Queue1
                end
                if Rank == 2 then return Town.Facilities.Queue2 end
            end
        end
    end
end

function Town.Choose(Entry, Home, Step)
    if Town.Social then
        local Assigned = Town.Social.Select(Entry, nil)
        if Assigned then return Assigned end
    end
    if Entry.WesternNext then return Town.Facilities[Entry.WesternNext] end
    if Entry.WesternPlan then return Town.Facilities[Entry.WesternPlan[1]] end
    if Entry.WesternEvent == "Notice" then return Town.Facilities.Notice end
    if Entry.WesternEvent == "Water" then return Town.WaterTarget(Entry) end
    if Entry.WesternEvent == "Shift" then return Town.Facilities.Supply end
    local Routes = {
        Gunslinger = {"RevolverRange", "QuickDraw"},
        SpeechSpeaker = {"SpeechPodium"},
        SpeechAudience1 = {"SpeechAudience1"},
        SpeechAudience2 = {"SpeechAudience2"},
        SpeechAudience3 = {"SpeechAudience3"},
        SpeechAudience4 = {"SpeechAudience4"},
        ChairRest = {"Chair01Rest", "Chair02Rest"},
        BenchRest = {"Bench01Left", "Bench02Left", "Bench01Right", "Bench02Right"},
        Water = {"Bucket", "Pour", "ReturnBucket", "WaterHelp", "WaterWipe", "BucketLid", "Rest"},
        Neighbour = {"Hat", "Boot", "Handkerchief", "Groom", "Hay", "Reins", "HoldDoor", "AlleyCrate", "PathChoice", "Broom", "HoldSign", "ChickenWait", "CornerParcel"},
        Warehouse = {"Supply", "Delivery", "CrateInspect", "Cart", "Stack", "CratePass", "FixCrate", "Chalk", "WorkBoard", "CartAlign", "Sweep"},
        Saloon = {"Order", "Toast", "Cards", "Serve", "ClearCups", "Menu", "WipeTable", "Piano", "Door", "Stall", "Trade", "Photo"},
        Shop = {"Cloth", "Stock", "Scale", "Wrap", "Ledger", "Parcel", "EmptyCrate", "Awning", "Apple", "Luggage", "TwoCart", "Arrival"},
        Sheriff = {"PostNotice", "RepairNotice", "Map", "Letter", "Mail", "Clock", "Overlook", "Telegraph", "Stamp", "RouteClip"},
    }
    local Route = Routes[Home]
    return Town.Facilities[Route[(Step - 1) % #Route + 1]]
end

local function Event(Kind)
    if Kind == "Water" then
        Town.WaterUntil = Town.Clock + 20
        Message("급수 시작 · 주민들이 줄에 합류합니다")
    elseif Kind == "Notice" then
        Town.NoticeVersion = Town.NoticeVersion + 1
        Message("새 급수 공지가 게시되었습니다")
    elseif Kind == "Shift" then
        Town.ShiftVersion = Town.ShiftVersion + 1
        Message("창고 점검 교대")
    end
    for Index, Entry in ipairs(Town.Residents) do
        local React = Kind == "Water" and (Index <= 2 or Entry.WesternHome == "Shop"
                or Entry.WesternHome == "Warehouse")
            or Kind == "Notice" and (Entry.WesternHome == "Sheriff" or Entry.WesternHome == "Shop")
            or Kind == "Shift" and (Entry.WesternHome == "Warehouse" or Entry.WesternHome == "Shop")
        if React and not Entry.WesternPlan and not Entry.WesternSocial
            and not Entry.WesternRecovery and not Entry.WesternSocialRoute
            and Entry.WesternEvent ~= "Water" and Entry.WesternEvent ~= "Notice"
            and not Entry.WesternNext then
            Entry.WesternEvent = Kind == "Water" and Entry.WesternHome == "Warehouse" and "Shift" or Kind
            Entry.WesternNext, Entry.WesternQueueAtFront = nil, nil
            Entry.WesternDepartAt = Town.Clock + (Index - 1) % 7
            if Entry.WesternTree then Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true) end
        end
    end
end

local function EndPair(Interrupt)
    local Pair = Town.Pair
    if not Pair then return end
    for _, Entry in ipairs(Pair.Entries) do
        Entry.WesternPlan = nil
        if Interrupt then
            Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        end
    end
    Town.Pair = nil
end

local function UpdatePair()
    local Pair = Town.Pair
    if Pair then
        if Pair.Finished or (Pair.TalkADone and Pair.TalkBDone) then
            EndPair(false)
        else
            for _, Entry in ipairs(Pair.Entries) do
                if not Entry.Actor:IsValid() or Shared.Game.IsDown(Entry)
                    or Town.Clock >= Pair.ExpiresAt then
                    EndPair(true)
                    break
                end
            end
        end
        return
    end
    if Town.Clock < Town.NextPair then return end
    local First, Second = Town.Residents[3], Town.Residents[4]
    if Town.Social then First, Second = Town.Social.TrafficCandidates() end
    if not First or not Second or Shared.Game.IsDown(First) or Shared.Game.IsDown(Second) then return end
    local Kind = Town.NextPairKind
    Town.Pair = {Kind = Kind, Entries = {First, Second}, ExpiresAt = Town.Clock + 24}
    Town.NextPair = Town.Clock + 30
    Town.NextPairKind = Kind == "Talk" and "Pass" or "Talk"
    First.WesternPlan = Kind == "Talk" and {"TalkA"} or {"PassA", "PassExit"}
    Second.WesternPlan = Kind == "Talk" and {"TalkB"} or {"PassB", "PassAside", "PassResume"}
    for _, Entry in ipairs(Town.Pair.Entries) do
        Entry.WesternEvent, Entry.WesternNext = nil, nil
        Entry.WesternDepartAt = Town.Clock
        Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
    end
    Message(Kind == "Talk" and "두 주민이 대화 자리에 접근합니다" or "좁은 통로에서 두 주민이 교행합니다")
end

local function Reset()
    EndPair(false)
    if Town.Shooting then Town.Shooting.Reset() end
    if Town.Social then Town.Social.Reset() end
    for Entry in Shared.Game.Each() do
        Town.Release(Entry)
        Entry.WesternEvent = nil
        Entry.WesternNext, Entry.WesternQueueAtFront = nil, nil
        Entry.WesternRecovery, Entry.WesternSocialRoute, Entry.WesternSocial = nil, nil, nil
        Entry.WesternDepartAt = 0
        if Entry.WesternTree then
            Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        end
    end
    Town.Clock, Town.WaterUntil, Town.NextWater, Town.NextNotice, Town.NextShift = 0, 0, 15, 8, 25
    Town.NextPair, Town.NextPairKind = 3, "Talk"
    Town.Previewed = false
end

-- Called by the existing player controller so interaction and locomotion share input.
function Town.PlayerTick(Entry, DeltaTime, BlockInput)
    Entry.WesternInputBlocked = BlockInput
    local Job = Town.Jobs[Entry.Id]
    if Shared.Game.IsDown(Entry) then
        Town.Release(Entry)
        Entry.WesternRecovery = nil
        return nil
    end
    if Job then
        if not Job.Started and Job.Yield then
            if BlockInput or Input.WasPressed(Key.E)
                or PlayerFacilityDistance(Entry.Actor:GetActorLocation(), Job.Facility) > PlayerUseRange then
                Town.Release(Entry)
                return nil
            end
            if Job.Yield.Owner.Actor:IsValid() then
                if Job.Yield.Waiting then return nil end
                if not Job.Yield.Cleared then
                    Town.Release(Entry)
                    Message("시설 자리가 아직 비어 있지 않습니다")
                    return nil
                end
            end
            local Animation, Loop, Phase = Town.Start(Entry)
            if not Animation then Town.Release(Entry) end
            return Animation, Loop, Phase
        end
        if not BlockInput and Input.WasPressed(Key.E) then
            Town.Cancel(Entry)
            Job = Town.Jobs[Entry.Id]
            if not Job then
                if Entry.WesternRecovery and Town.Reserve(Entry, Entry.WesternRecovery) then
                    Town.Jobs[Entry.Id].Finishing = true
                    return Town.Start(Entry)
                end
                return nil
            end
        end
        local Finished = Town.Advance(Entry, DeltaTime)
        if Finished == nil or Finished then Town.Release(Entry) return nil end
        return Town.JobAnimation(Entry)
    end
    if not Job and Entry.WesternRecovery then
        if Town.Reserve(Entry, Entry.WesternRecovery) then
            Town.Jobs[Entry.Id].Finishing = true
            return Town.Start(Entry)
        end
    end
    if BlockInput then return nil end
    if Input.WasPressed(Key.E) then
        local Target = Town.PlayerTarget(Entry)
        if Target and Town.Reserve(Entry, Target, true) then return Town.Start(Entry) end
    end
end

function Town.SafePlayerTick(Entry, DeltaTime, BlockInput)
    local Success, Animation, Loop, Phase = pcall(Town.PlayerTick, Entry, DeltaTime, BlockInput)
    if Success then return Animation, Loop, Phase end
    Town.FailEntry(Entry, "플레이어 상호작용", Animation)
    return nil
end

local function ExpireReservations()
    local Expired = {}
    for _, Job in pairs(Town.Jobs) do
        local Owner = Job.Owner or Job.Facility.User
        if Owner and (not Owner.Actor:IsValid() or Shared.Game.IsDown(Owner)
            or Town.Clock > Job.LeaseUntil) then
            Expired[#Expired + 1] = Owner
        end
    end
    for _, Owner in ipairs(Expired) do
        Town.Release(Owner)
        if Owner.WesternTree then
            Owner.WesternTree:SetBlackboardBoolean(Town.Keys.ActionComplete, true)
            Owner.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        end
    end
    for _, Target in pairs(Town.Facilities) do Town.FacilityStatus(Target) end
end

local function PlacementsReady()
    if not Town.Shooting then return false, "서부 사격 구역을 준비하고 있습니다" end
    if not Town.Social then return false, "주민 공동 행동을 준비하고 있습니다" end
    if not World.FindActor("TestFloor") then return false, "TestFloor가 없습니다", true end
    for _, Definition in ipairs(Definitions) do
        local Name = "WesternFacility_" .. Definition[1]
        if not World.FindActor(Name) then return false, "씬에 시설이 없습니다: " .. Name, true end
    end
    local Names = {"WesternSpawn_Player"}
    for Index in ipairs(Homes) do table.insert(Names, "NPC_Western_" .. Index) end
    for _, Name in ipairs(Names) do
        if not World.FindActor(Name) then return false, "씬에 배치 액터가 없습니다: " .. Name, true end
    end
    -- Saved NPCs need components, but no landscape assets are loaded in this scene.
    for Index in ipairs(Homes) do
        local Resident = World.FindActor("NPC_Western_" .. Index)
        if not Resident:GetComponentByClass("USkeletalMeshComponent")
            or not Resident:GetComponentByClass("UCapsuleComponent")
            or not Resident:GetComponentByClass("ULuaScriptComponent") then
            return false, "NPC 구성 요소를 확인하세요: NPC_Western_" .. Index, true
        end
        -- Flat floor is a built-in cube collider, so landscape readiness is irrelevant here.
    end
    return true
end

local function SetupTown()
    Town.StartupPhase = "시설 연결"
    for _, Definition in ipairs(Definitions) do
        Facility(Definition[1], Definition[2], Definition[3], Definition[4],
            Definition[5], Definition[6])
    end
    Town.StartupPhase = "이동 범위 계산"
    local Minimum, Maximum
    local function Include(Location)
        if not Minimum then
            Minimum = Vector.new(Location.x, Location.y, Location.z)
            Maximum = Vector.new(Location.x, Location.y, Location.z)
        else
            Minimum = Vector.new(math.min(Minimum.x, Location.x), math.min(Minimum.y, Location.y),
                math.min(Minimum.z, Location.z))
            Maximum = Vector.new(math.max(Maximum.x, Location.x), math.max(Maximum.y, Location.y),
                math.max(Maximum.z, Location.z))
        end
    end
    for _, Value in pairs(Town.Facilities) do Include(Value.Position) end
    local function SpawnPose(Name)
        local Placement = assert(World.FindActor(Name)):GetActorTransform()
        Include(Placement.Location)
        Placement.Location = Placement.Location + Vector.new(0, 0, 0.92)
        Placement.Scale = Vector.new(1, 1, 1)
        return Placement
    end
    Town.PlayerPose = SpawnPose("WesternSpawn_Player")
    local Residents = {}
    for Index in ipairs(Homes) do
        local Resident = assert(World.FindActor("NPC_Western_" .. Index))
        Include(Resident:GetActorLocation())
        table.insert(Residents, Resident)
    end
    -- Authored NPCs already exist while baking. Exclude their mobile capsules
    -- so the navigation surface does not acquire holes at their saved positions.
    local Player = World.FindActor("Player")
    if Player then table.insert(Residents, Player) end
    Town.StartupPhase = "내비게이션 생성"
    local Built, Failure = World.BuildNavigation(
        Minimum - Vector.new(5, 5, 4), Maximum + Vector.new(5, 5, 4), Residents)
    Town.NavigationReady = Built
    assert(Built, Failure or "WesternDesertTown navigation could not be built")
    Town.StartupPhase = "주민 행동 준비"
    Reset()
end

local function SetupPlayer()
    Town.StartupPhase = "플레이어 카메라 생성"
    if not World.FindActor("Follow Camera") then
        assert(World.SpawnCamera("Follow Camera"), "Cannot create follow camera")
    end
    Town.StartupPhase = "플레이어 생성"
    if not World.FindActor("Player") then
        assert(World.SpawnScriptCharacter("Player", "Ch38_nonPBR",
            Town.PlayerPose, "Scripts/PlayerController.lua", true), "Cannot create the western player")
    end
end

local function ReportStartupFailure(Failure)
    local Text = "서부 마을 " .. (Town.StartupPhase or "초기화") .. " 실패: " .. tostring(Failure)
    if Town.StartupFailure ~= Text then
        if World.ReportWarning then World.ReportWarning(Text) else print(Text) end
    end
    Town.StartupFailure = Text
    -- Reporting to the log must still work if the HUD itself has a problem.
    if ShowDiagnostics then
        pcall(UI.SetText, "WesternStatus", Text,
            {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
                X = 24, Y = 125, Width = 1200, Height = 100, Size = 18})
    end
end

local DiagnosticsClock = 0
local StateNames = {[1] = "활동 선택", [2] = "시설로 이동", [3] = "상호작용 요청",
    [4] = "상호작용 중", [5] = "시설 반납", [6] = "다음 활동", [7] = "경로 재시도", [8] = "이벤트 전환"}
function TestDiagnostics(DeltaTime)
    DiagnosticsClock = DiagnosticsClock - DeltaTime
    if DiagnosticsClock > 0 then return end
    DiagnosticsClock = 0.2
    local Lines = {"평지 NPC 상호작용 테스트"}
    for Index = 1, 6 do
        local Resident = World.FindActor("NPC_Western_" .. Index)
        local Entry = Resident and Shared.Game and Shared.Game.Find(Resident)
        if Entry and Entry.WesternTree then
            local State = Entry.WesternTree:GetStateTreeState()
            local Job = Town.Jobs[Entry.Id]
            Lines[#Lines + 1] = string.format("NPC %d | %s | 목적지 %s", Index,
                StateNames[State] or tostring(State), Job and Job.Facility.Id or "없음")
            if Entry.WesternWaitingFor then Lines[#Lines + 1] = "  사용 중인 시설 대기: " .. Entry.WesternWaitingFor end
            if Entry.WesternFault then Lines[#Lines + 1] = "  작업 오류: " .. Entry.WesternFault end
            if Entry.WesternSocialStatus then Lines[#Lines + 1] = "  " .. Entry.WesternSocialStatus end
        else
            Lines[#Lines + 1] = "NPC " .. Index .. " | 준비 대기"
        end
    end
    local Gunner = World.FindActor("NPC_Western_14")
    local GunnerEntry = Gunner and Shared.Game and Shared.Game.Find(Gunner)
    local GunnerJob = GunnerEntry and Town.Jobs[GunnerEntry.Id]
    Lines[#Lines + 1] = "NPC 14 | 총잡이 | " .. (GunnerJob and
        (GunnerJob.Facility.Id .. (GunnerJob.Facility.Kind == "Shooting"
            and " · 사격 중" or " · 주민 동작 중")) or "사격 준비")
    UI.SetText("FlatTestDiagnostics", table.concat(Lines, "\n"),
        {AnchorX = 1, AnchorY = 0, AlignX = 1, AlignY = 0, Align = "Left",
            X = -20, Y = 110, Width = 700, Height = 420, Size = 17})
end

function BeginPlay()
    assert(World.GetNetMode() == "Standalone", "Western town setup currently requires standalone PIE")
    Shared.Western = Town
    assert(World.SpawnScriptActor("Western Shooting Behaviors", "Scripts/WesternShooting.lua"))
    assert(World.SpawnScriptActor("Western Social Behaviors", "Scripts/WesternTestSocial.lua"))
    if World.EnsureHUD then assert(World.EnsureHUD(), "Cannot create the western HUD") end
    assert(World.SpawnScriptActor("Western Game Mode", "Scripts/GameMode.lua"))
    Shared.Config.PlayerRole, Shared.Config.BotHiders = "Hider", 0
    Shared.Config.WesternPractice = true
end

local function UpdateTest(DeltaTime)
    if ShowDiagnostics then TestDiagnostics(DeltaTime) end
    if not Ready then
        PlacementRetry = PlacementRetry - DeltaTime
        if PlacementRetry > 0 then return end
        PlacementRetry = 0.5
        Town.StartupPhase = "저장된 배치 확인"
        local Checked, Available, Reason, InvalidPlacement = pcall(PlacementsReady)
        if not Checked then ReportStartupFailure(Available) return end
        if not Available then
            if InvalidPlacement then
                ReportStartupFailure(Reason)
            else
                UI.SetText("WesternStatus", Reason,
                    {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
                        X = 24, Y = 125, Width = 1200, Size = 20})
            end
            return
        end
        local Started, Failure = pcall(SetupTown)
        if not Started then
            ReportStartupFailure(Failure)
            return
        end
        Ready = true
        Town.Ready = true
        Town.StartupFailure = nil
        Message("평지 테스트 준비 완료")
    end
    -- NPC initialization depends on facilities and navigation, independently of
    -- player/camera initialization. A player error must not strand all residents.
    if not PlayerAttempted then
        PlayerAttempted = true
        local Started, Failure = pcall(SetupPlayer)
        if not Started then ReportStartupFailure(Failure) end
    end
    if Town.Round ~= Shared.Round.Number then
        Reset()
        Town.Round = Shared.Round.Number
    end
    if Shared.Round.State ~= "Playing" then
        UI.SetVisible("WesternPrompt", false)
        return
    end
    Town.Clock = Town.Clock + DeltaTime
    ExpireReservations()
    UpdatePair()
    if not Town.Previewed and Town.Clock >= Town.NextWater - 5 then
        Town.Previewed = true
        Message("5초 뒤 급수가 시작됩니다")
    end
    if Town.Clock >= Town.NextWater and Town.NextWater <= 255 then
        Event("Water")
        Town.NextWater, Town.Previewed = Town.NextWater + 30, false
    end
    if Town.Clock >= Town.NextNotice then Event("Notice") Town.NextNotice = Town.NextNotice + 30 end
    if Town.Clock >= Town.NextShift then Event("Shift") Town.NextShift = Town.NextShift + 30 end
    local Player = World.FindActor("Player")
    local Entry = Player and Shared.Game.Find(Player)
    local StartupFailure = ShowDiagnostics and Town.StartupFailure
    local Text = StartupFailure or (Town.Clock < Town.MessageUntil and Town.Message or "")
    UI.SetText("WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = StartupFailure and 100 or 40, Size = 20})
    local Prompt = Town.PlayerTarget(Entry) and "상호작용" or ""
    UI.SetText("WesternPrompt", Prompt,
        {AnchorY = 1, X = 24, Y = -140, Width = 900, Size = 22})
    UI.SetText("WesternWater", Town.IsWaterOpen() and string.format("급수 중 %.0f초", Town.WaterUntil - Town.Clock)
        or (Town.NextWater > 255 and "이번 라운드의 정시 급수 종료"
            or string.format("다음 급수 %.0f초", math.max(0, Town.NextWater - Town.Clock))),
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = StartupFailure and 230 or 165, Width = 600, Size = 18})

end

function Tick(DeltaTime)
    local Success, Failure = pcall(UpdateTest, DeltaTime)
    if not Success then
        Town.ReportFailure("씬 갱신 / " .. (Town.StartupPhase or "플레이 중"), Failure)
    end
end

function EndPlay()
    if Town.Shooting then Town.Shooting.Reset() end
    Shared.Western = nil
end
