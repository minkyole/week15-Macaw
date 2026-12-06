-- Residents include the crane crew and the fixed speech audience.
-- E plays character interactions. Held props follow the character's hands.
-- Facilities and scenery are authored in the map, never recreated or repositioned here.
local Town = {Facilities = {}, Residents = {}, Jobs = {}, Clock = 0, WaterUntil = 0,
              NoticeVersion = 0, ShiftVersion = 0, Round = 0, Message = "", MessageUntil = 0}
local Idle = "Animations/ActionAdventure/idle.masset"
local Inspect = "Animations/Mixamo/Inspecting.masset"
local Pick = "Animations/Mixamo/Picking Up Object.masset"
local WoodcuttingClip = "ProMeleeAxe/standing melee attack downward.masset"
local WoodcuttingAnimation = "Animations/" .. WoodcuttingClip
local WoodcuttingDuration = 68 / 30
local WoodcuttingImpact = 27 / 30
local Ready = false
local PlayerAttempted = false
local PlacementRetry = 0
local TerraceSeats = {}
for Index = 7, 17 do TerraceSeats["TerraceStool" .. Index] = "SM_Stool" .. Index end
local ChurchTableSeats = {}
local ChurchTableSeatSpecs = {
    {1, "SM_Table6", "SM_Table7"},
    {2, "SM_Table4", "SM_Table5"},
    {3, "SM_Table8", "SM_Table9"},
    {4, "SM_Table13", "SM_Table14"},
    {5, "SM_Table12", "SM_Table15"},
}
for _, Spec in ipairs(ChurchTableSeatSpecs) do
    local TableIndex, BenchA, BenchB = Spec[1], Spec[2], Spec[3]
    ChurchTableSeats["ChurchTable" .. TableIndex .. "Seat1"] = {Bench = BenchA, LocalX = -0.45}
    ChurchTableSeats["ChurchTable" .. TableIndex .. "Seat2"] = {Bench = BenchA, LocalX = 0.45}
    ChurchTableSeats["ChurchTable" .. TableIndex .. "Seat3"] = {Bench = BenchB, LocalX = -0.45}
    ChurchTableSeats["ChurchTable" .. TableIndex .. "Seat4"] = {Bench = BenchB, LocalX = 0.45}
end
local Homes = {"Water", "Neighbour", "Warehouse", "Saloon", "Shop", "Sheriff",
    "Seating", "SpeechSpeaker", "SpeechAudience1", "Gunslinger",
    "MineMechanic", "MineInspector", "MineLoader",
    "SpeechAudience3", "SpeechAudience4", "SpeechAudience6",
    "RailLoader", "RailInspector",
    "RoadWoodsman", "RoadCaretaker",
    "GunfightA", "GunfightB",
    "SaloonTapTender", "SaloonTerracePatron",
    "ChurchCaretaker", "GallowsWarden",
    "EastMarketVendor", "EastOutskirtsKeeper",
    "CaveJunctionMiner", "CaveWestMiner",
    "MidtownHandyman", "OutskirtsCaravaner",
    "BarnStorekeeper",
    "MainStreetClerk", "MainStreetCaretaker",
    "LakeKeeper",
    "WoodyardLumberjack", "WoodyardQuartermaster",
    "WaterTowerKeeper", "MainRoadPorter",
    "SouthAlleyKeeper",
    "EastStoreKeeper", "SaloonPlazaWarden",
    "EastRoadKeeper", "EastRoadPorter"}
Town.ResidentHomes, Town.ResidentIndices = {}, {}
for Index, Home in ipairs(Homes) do
    local Name = "NPC_Western_" .. Index
    Town.ResidentHomes[Name], Town.ResidentIndices[Name] = Home, Index
end
local Definitions = {
    {"EastRoadSacks", "대로변 마대자루·감자 자루 정리하기", "Daily", 6, Inspect, true},
    {"EastRoadFirewood", "노란 건물 앞 통나무·장작 정리하기", "Daily", 6, Inspect, true},
    {"EastRoadLantern", "대로변 가로등 등불 점검하기", "Daily", 6, Inspect, true},
    {"EastRoadPorchBench", "상가 현관 앞 벤치에서 쉬기", "Daily", 6, Idle, true},
    {"EastRoadWagon", "전신주 옆 마차 화물·바퀴 점검하기", "Daily", 6, Inspect, true},
    {"EastRoadFlourSacks", "동쪽 상가 앞 포대 자루 검수하기", "Daily", 6, Inspect, true},
    {"EastStoreFrontBench", "상가 앞 길가에서 쉬기", "Daily", 6, Idle, true},
    {"EastStoreFrontCart", "상가 앞 수레 화물 점검하기", "Daily", 6, Inspect, true},
    {"EastStoreFrontPot", "상가 앞 화분에 물 주기", "Daily", 6, Inspect, true},
    {"EastStoreEndPost", "동쪽 상가 보급 상자 점검하기", "Daily", 6, Inspect, true},
    {"SaloonPlazaNotice", "살롱 광장 공고 게시판 읽기", "Daily", 6, Inspect, true},
    {"SaloonPlazaLantern", "살롱 앞 가로등 등불 점검하기", "Daily", 6, Inspect, true},
    {"SouthBarrelRack", "남쪽 오크통 선반 점검하기", "Daily", 6, Inspect, true},
    {"SouthYardStand", "울타리 안 보급 거치대 정리하기", "Daily", 6, Inspect, true},
    {"SouthStreetCart", "남쪽 골목 손수레 점검하기", "Daily", 6, Inspect, true},
    {"SouthPorchCrate", "베란다 앞 보급품 정리하기", "Daily", 6, Inspect, true},
    {"SouthRoadWoodrack", "남쪽 길가 장작 선반 정리하기", "Daily", 6, Inspect, true},
    {"WaterTowerCheck", "물탱크 지지대·밸브 점검하기", "Daily", 6, Inspect, true},
    {"MainRoadCart", "대로변 수레 바퀴·화물 점검하기", "Daily", 6, Inspect, true},
    {"PorchBarrelCheck", "처마 아래 술통 점검하기", "Daily", 6, Inspect, true},
    {"AwningCargoCheck", "천막 앞 적재 상자 검수하기", "Daily", 6, Inspect, true},
    {"CornerBarrelCheck", "모퉁이 술통 상태 확인하기", "Daily", 6, Inspect, true},
    {"WoodyardSouthStack", "남쪽 장작 보관대 정리하기", "Daily", 6, Inspect, true},
    {"WoodyardEastSawhorse", "동쪽 장작 거치대 통나무 손질하기", "Daily", 6, Inspect, true},
    {"WoodyardPorchSacks", "처마 앞 보급 자루 점검하기", "Daily", 6, Inspect, true},
    {"WoodyardRoadSign", "장작 마당 이정표 살펴보기", "Daily", 6, Inspect, true},
    {"LakeWaterFetch", "호수에서 물 긷기", "Daily", 6, Inspect, true},
    {"LakeWashFace", "호숫가에서 세수하고 물 마시기", "Daily", 6, Inspect, true},
    {"LakeShoreRest", "호숫가에서 물가 바라보며 쉬기", "Daily", 6, Idle, true},
    {"MainStreetStoreCrate", "상점 앞 적재 상자 검수하기", "Daily", 6, Inspect, true},
    {"MainStreetSackStack", "대로변 마대자루 정리하기", "Daily", 6, Inspect, true},
    {"MainStreetNoticeWall", "상가 현관 전단·물통 확인하기", "Daily", 6, Inspect, true},
    {"MainStreetLantern", "대로변 가로등 등불 점검하기", "Daily", 6, Inspect, true},
    {"MainStreetYardCart", "남쪽 마당 수레 점검하기", "Daily", 6, Inspect, true},
    {"BarnPorchCrate", "창고 현관 술통·상자 검수하기", "Daily", 6, Inspect, true},
    {"BarnEastRack", "동쪽 통로 선반 재고 확인하기", "Daily", 6, Inspect, true},
    {"BarnWestRack", "서쪽 통로 보급 자루 정리하기", "Daily", 6, Inspect, true},
    {"BarnBackStock", "창고 안쪽 술통 선반 점검하기", "Daily", 6, Inspect, true},
    {"CaveEntryCart", "갱도 입구 광차 점검하기", "Daily", 6, Inspect, true},
    {"CaveJunctionTools", "갱도 T자로 채굴 공구 정비하기", "Daily", 6, Inspect, true},
    {"CaveWestCart", "서쪽 막장 광차 밀기·점검하기", "Daily", 6, Inspect, true},
    {"CaveWestTools", "서쪽 막장 공구 정비하기", "Daily", 6, Inspect, true},
    {"EastWagonCheck", "동쪽 외곽 마차 점검하기", "Daily", 6, Inspect, true},
    {"NorthWoodyardAxe", "북쪽 장작대 도끼 손질하기", "Daily", 6, Inspect, true},
    {"EastCarpentrySaw", "목공 톱·통나무 손질하기", "Daily", 6, Inspect, true},
    {"MidtownBootShop", "구두 상점 장화 점검하기", "Daily", 6, Inspect, true},
    {"NorthWestPotatoSacks", "북서쪽 감자 자루 검수하기", "Daily", 6, Inspect, true},
    {"EastWindmillPump", "풍차 급수 펌프 점검하기", "Daily", 6, Inspect, true},
    {"EastAwningRope", "장터 천막 끈 당기기", "Daily", 6, Inspect, true},
    {"EastMarketFlour", "밀가루 자루 검수하기", "Daily", 6, Inspect, true},
    {"EastMarketCart", "장터 마차 화물 점검하기", "Daily", 6, Inspect, true},
    {"EastPlazaHarrow", "농기구 써레 정비하기", "Daily", 6, Inspect, true},
    {"EastPlazaPot", "외곽 화분에 물 주기", "Daily", 6, Inspect, true},
    {"ChurchBellPull", "교회 종 줄 당기기", "Daily", 6, Inspect, true},
    {"GuillotineEastCheck", "동쪽 처형대 살펴보기", "Daily", 6, Inspect, true},
    {"GuillotineWestCheck", "서쪽 처형대 장치 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapNorth", "북쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapSouth", "남쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapEast", "동쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"RoadWoodyard", "장작·통나무 정리하기", "Daily", 6, Inspect, true},
    {"WestWoodcutting", "도끼로 장작 패기", "Woodcutting", WoodcuttingDuration, WoodcuttingAnimation, true},
    {"RoadCrateStack", "도로변 적재 상자 검수하기", "Daily", 6, Inspect, true},
    {"RoadSackCheck", "마대자루·화물 점검하기", "Daily", 6, Inspect, true},
    {"RoadNoticeRead", "벽면 전단·공고 살펴보기", "Daily", 6, Inspect, true},
    {"RoadSouthPails", "울타리 앞 물통·상자 확인하기", "Daily", 6, Inspect, true},
    {"RoadPorchRest", "현관 앞에서 땀 닦고 쉬기", "Daily", 6, Idle, true},
    {"RailOreSort", "광차 광석 선별하기", "Daily", 6, Inspect, true},
    {"RailCrateCheck", "선로 적재 상자·자루 검수하기", "Daily", 6, Inspect, true},
    {"RailTrackCheck", "광산 선로·침목 점검하기", "Daily", 6, Inspect, true},
    {"RailTunnelWatch", "갱도 광차 출고 확인하기", "Daily", 6, Inspect, true},
    {"RailSideCrate", "하역장 나무 상자 정비하기", "Daily", 6, Inspect, true},
    {"RailOverlookRest", "방호벽에 기대어 쉬기", "Daily", 6, Idle, true},
    {"MineCrane", "크레인 구동부 점검하기", "Daily", 6, Inspect, true},
    {"MineCart", "광차 바퀴 점검하기", "Daily", 6, Inspect, true},
    {"MineRails", "원형 레일 점검하기", "Daily", 6, Inspect, true},
    {"MineCargo", "적재 상자 검수하기", "Daily", 6, Inspect, true},
    {"MineTools", "작업대 공구 정비하기", "Daily", 6, Inspect, true},
    {"MineRest", "작업 후 땀 닦고 쉬기", "Daily", 6, Idle, true},
    {"DesertRange", "과녁 1을 향해 사격 연습하기", "Shooting", 12, nil, true},
    {"DesertRange2", "과녁 2를 향해 사격 연습하기", "Shooting", 12, nil, true},
    {"DesertRange3", "과녁 3을 향해 사격 연습하기", "Shooting", 12, nil, true},
    {"GunfightA", "서로 총싸움하기", "Gunfight", 12, nil, false},
    {"GunfightB", "서로 총싸움하기", "Gunfight", 12, nil, false},
    {"GunfightJoin", "총 대결장 서쪽에서 합류하기", "Shooting", 12, nil, true},
    {"GunfightJoinB", "총 대결장 동쪽에서 합류하기", "Shooting", 12, nil, true},
    {"RevolverRange", "과녁을 향해 계속 사격하기", "Shooting", 12, nil, true},
    {"QuickDraw", "권총 사격 계속하기", "Shooting", 12, nil, true},
    {"SpeechPodium", "지정 위치에서 연설하기", "SpeechSpeaker", 24, "Animations/Mixamo/Talking.masset"},
    {"SpeechAudience1", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience2", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience3", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience4", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience5", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience6", "연설 듣기 · 박수와 호응", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience7", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience8", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience9", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience10", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience11", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience12", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience13", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience14", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience15", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
    {"SpeechAudience16", "청중에 섞여들기", "SpeechAudience", 24, Idle, true},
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

for Index = 7, 17 do
    table.insert(Definitions, {"TerraceStool" .. Index, "테이블을 향해 의자에 앉기", "Rest", 6, nil, true})
end
for TableIndex = 1, 5 do
    for SeatIndex = 1, 4 do
        table.insert(Definitions, {"ChurchTable" .. TableIndex .. "Seat" .. SeatIndex,
            "교회 테이블 의자에 앉기", "Rest", 6, nil, true})
    end
end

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
    ["Looking Around"] = 6.466666666666667,
    ["Look Over Shoulder"] = 3.7666666666666666,
    ["Arm Stretching"] = 8.866666666666667,
    ["Wiping Sweat"] = 2.6333333333333333,
    ["Arm Gesture"] = 3.4,
    ["Head Nod Yes"] = 2.6,
    ["Cards"] = 9.1,
    ["Piano Playing"] = 22.833333333333332,
    ["Drawing Gun"] = 2,
    ["Pistol Aim"] = 7.1,
    ["Shooting Pistol"] = 2.6666666666666665,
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
    ["Looking Around"] = true,
    ["Look Over Shoulder"] = true,
    ["Talking"] = true,
}
-- END TEST MOTION TIMING

local function Clip(Name, Duration, Loop)
    return {Animation = "Animations/Mixamo/" .. Name .. ".masset",
        Duration = (Loop or SustainedClips[Name]) and Duration or (ClipDurations[Name] or Duration),
        Loop = Loop == true or SustainedClips[Name] == true}
end
local ActionProfiles = {
    EastRoadSacks = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    EastRoadFirewood = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    EastRoadLantern = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    EastRoadPorchBench = {Clip("Wiping Sweat", 2.64), Clip("Looking Around", 3.5, true)},
    EastRoadWagon = {Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    EastRoadFlourSacks = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    EastStoreFrontBench = {Clip("Wiping Sweat", 2.64), Clip("Looking Around", 3.5, true)},
    EastStoreFrontCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    EastStoreFrontPot = {Clip("Watering", 5.6)},
    EastStoreEndPost = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    SaloonPlazaNotice = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true)},
    SaloonPlazaLantern = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    SouthBarrelRack = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Inspecting", 3.17)},
    SouthYardStand = {Clip("Picking Up Object", 3.44), Clip("Working On Device", 6.44)},
    SouthStreetCart = {Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17)},
    SouthPorchCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    SouthRoadWoodrack = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    LakeWaterFetch = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44), Clip("Wiping Sweat", 2.64)},
    LakeWashFace = {Clip("Kneeling Inspecting", 4.94), Clip("Drinking Fountain", 10.24), Clip("Wiping Sweat", 2.64)},
    LakeShoreRest = {Clip("Looking Around", 4.0, true), Clip("Arm Stretching", 8.87), Clip("Wiping Sweat", 2.64)},
    MainStreetStoreCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    MainStreetSackStack = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    MainStreetNoticeWall = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true)},
    MainStreetLantern = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    MainStreetYardCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    WoodyardSouthStack = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    WoodyardEastSawhorse = {Clip("Working On Device", 6.44), Clip("Wiping Sweat", 2.64)},
    WoodyardPorchSacks = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    WoodyardRoadSign = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true)},
    WaterTowerCheck = {Clip("Pulling Lever", 6.27), Clip("Working On Device", 6.44)},
    MainRoadCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    PorchBarrelCheck = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    AwningCargoCheck = {Clip("Looking Through Files Low", 14.4), Clip("Inspecting", 3.17)},
    CornerBarrelCheck = {Clip("Working On Device", 6.44), Clip("Wiping Sweat", 2.64)},
    BarnPorchCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    BarnEastRack = {Clip("Looking Through Files Low", 14.4), Clip("Head Nod Yes", 2.6)},
    BarnWestRack = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    BarnBackStock = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    CaveEntryCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    CaveJunctionTools = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    CaveWestCart = {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
    CaveWestTools = {Clip("Picking Up Object", 3.44), Clip("Working On Device", 6.44)},
    EastWagonCheck = {Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17)},
    NorthWoodyardAxe = {Clip("Working On Device", 6.44), Clip("Wiping Sweat", 2.64)},
    EastCarpentrySaw = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    MidtownBootShop = {Clip("Check Shoe", 4.7), Clip("Inspecting", 3.17)},
    NorthWestPotatoSacks = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    EastWindmillPump = {Clip("Pulling Lever", 6.27), Clip("Working On Device", 6.44)},
    EastAwningRope = {Clip("Pulling A Rope", 14.74)},
    EastMarketFlour = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    EastMarketCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    EastPlazaHarrow = {Clip("Kneeling Inspecting", 4.94), Clip("Working On Device", 6.44)},
    EastPlazaPot = {Clip("Watering", 5.6)},
    ChurchBellPull = {Clip("Pulling A Rope", 14.74)},
    GuillotineEastCheck = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true)},
    GuillotineWestCheck = {Clip("Working On Device", 6.44), Clip("Pulling Lever", 6.27)},
    SaloonTapNorth = {Clip("Pulling Lever", 6.27), Clip("Inspecting", 3.17)},
    SaloonTapSouth = {Clip("Pulling Lever", 6.27), Clip("Inspecting", 3.17)},
    SaloonTapEast = {Clip("Inspecting", 3.17), Clip("Pulling Lever", 6.27), Clip("Head Nod Yes", 2.6)},
    RoadWoodyard = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    WestWoodcutting = {{Animation = WoodcuttingAnimation, Duration = WoodcuttingDuration, Loop = false}},
    RoadCrateStack = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    RoadSackCheck = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    RoadNoticeRead = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true)},
    RoadSouthPails = {Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17)},
    RoadPorchRest = {Clip("Wiping Sweat", 2.64), Clip("Arm Stretching", 8.87), Clip("Looking Around", 4, true)},
    RailOreSort = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    RailCrateCheck = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    RailTrackCheck = {Clip("Kneeling Inspecting", 4.94), Clip("Looking Around", 3.5, true)},
    RailTunnelWatch = {Clip("Inspecting", 3.17), Clip("Looking Around", 3.5, true), Clip("Arm Gesture", 3.4)},
    RailSideCrate = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    RailOverlookRest = {Clip("Wiping Sweat", 2.64), Clip("Leaning", 3.34), Clip("Looking Around", 4, true)},
    MineCrane = {Clip("Inspecting", 3.17), Clip("Pulling Lever", 6.27)},
    MineCart = {Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6)},
    MineRails = {Clip("Kneeling Inspecting", 4.94), Clip("Looking Around", 3, true)},
    MineCargo = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    MineTools = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    MineRest = {Clip("Wiping Sweat", 2.64), Clip("Arm Stretching", 8.87), Clip("Looking Around", 4, true)},
    DesertRange = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    DesertRange2 = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    DesertRange3 = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    GunfightA = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    GunfightB = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    GunfightJoin = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    GunfightJoinB = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    RevolverRange = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
    QuickDraw = {Clip("Shooting Pistol", ClipDurations["Shooting Pistol"], true)},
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
    PathChoice = {Clip("Looking Around", 6.47)},
    Broom = {Clip("Inspecting", 3.17), Clip("Arm Gesture", 3.4)},
    HoldSign = {Clip("Holding Idle", 6), Clip("Inspecting", 3.17)},
    ChickenWait = {Clip("Looking Around", 6.47), Clip("Look Over Shoulder", 3.77)},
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
    Queue1 = {Clip("Looking Around", 6.47, true)},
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
local NpcOnly = {SpeechPodium = true, SpeechAudience1 = true, GunfightA = true, GunfightB = true,
    TalkA = true, TalkB = true, PassA = true, PassB = true,
    PassExit = true, PassAside = true, PassResume = true}

for Id in pairs(TerraceSeats) do
    ActionProfiles[Id] = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)}
end
for Id in pairs(ChurchTableSeats) do
    ActionProfiles[Id] = {Clip("Sitting Idle", 6, true), Clip("Sit To Stand", 2.27)}
end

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
        ["Animations/Mixamo/Looking Around.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Looking Around.masset",
        ["Animations/Mixamo/Look Over Shoulder.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Look Over Shoulder.masset",
        ["Animations/Mixamo/Arm Stretching.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Arm Stretching.masset",
        ["Animations/Mixamo/Wiping Sweat.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Wiping Sweat.masset",
        ["Animations/Mixamo/Arm Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Arm Gesture.masset",
        ["Animations/Mixamo/Head Nod Yes.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Head Nod Yes.masset",
        ["Animations/Mixamo/Cards.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Cards.masset",
        ["Animations/Mixamo/Piano Playing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Piano Playing.masset",
        ["Animations/Mixamo/Drawing Gun.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Drawing Gun.masset",
        ["Animations/Mixamo/Pistol Aim.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Pistol Aim.masset",
        ["Animations/Mixamo/Shooting Pistol.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch02_nonPBR/Mixamo/Shooting Pistol.masset",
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
        ["Animations/Mixamo/Looking Around.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Looking Around.masset",
        ["Animations/Mixamo/Look Over Shoulder.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Look Over Shoulder.masset",
        ["Animations/Mixamo/Arm Stretching.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Arm Stretching.masset",
        ["Animations/Mixamo/Wiping Sweat.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Wiping Sweat.masset",
        ["Animations/Mixamo/Arm Gesture.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Arm Gesture.masset",
        ["Animations/Mixamo/Head Nod Yes.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Head Nod Yes.masset",
        ["Animations/Mixamo/Cards.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Cards.masset",
        ["Animations/Mixamo/Piano Playing.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Piano Playing.masset",
        ["Animations/Mixamo/Drawing Gun.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Drawing Gun.masset",
        ["Animations/Mixamo/Pistol Aim.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Pistol Aim.masset",
        ["Animations/Mixamo/Shooting Pistol.masset"] = "TestScenes/WesternInteractionTest/AnimationsV2/Ch38_nonPBR/Mixamo/Shooting Pistol.masset",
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
    if Animation == WoodcuttingAnimation then
        return "Animations/WesternWoodcutting/" .. Model .. "/" .. WoodcuttingClip
    end
    if Animation == "Animations/Mixamo/Shooting Pistol.masset" then
        return "TestScenes/WesternInteractionTest/ShootingAnimationsV1/" .. Model
            .. "/Mixamo/Shooting Pistol.masset"
    end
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
    Message("마을 작업 오류 · 로그 확인: " .. Context)
end

-- 맵 마커가 없는 구역의 코드 기반 시설 좌표 (지형·도로 삼각형 높이 및 충돌 검사 완료)
local CodeFacilities = {
    EastRoadSacks = {X = -180.30, Y = 89.20, Z = 1.387, Yaw = -90.0},
    EastRoadFirewood = {X = -175.60, Y = 90.30, Z = 1.336, Yaw = -90.0},
    EastRoadLantern = {X = -187.80, Y = 95.30, Z = 1.393, Yaw = 135.0},
    EastRoadPorchBench = {X = -183.80, Y = 96.20, Z = 1.344, Yaw = 90.0},
    EastRoadWagon = {X = -178.40, Y = 94.70, Z = 1.215, Yaw = 90.0},
    EastRoadFlourSacks = {X = -174.50, Y = 95.80, Z = 1.499, Yaw = 90.0},
}

local function Facility(Id, Label, Kind, Duration, Animation, Public)
    local Marker = World.FindActor("WesternFacility_" .. Id)
    local Position, Rotation
    if Marker then
        local Placement = Marker:GetActorTransform()
        Position = Vector.new(Placement.Location.x, Placement.Location.y, Placement.Location.z)
        Rotation = Placement.Rotation:Normalized()
    elseif CodeFacilities[Id] then
        local Spec = CodeFacilities[Id]
        Position = Vector.new(Spec.X, Spec.Y, Spec.Z)
        Rotation = Quat.new(Vector.new(0, 0, 1), math.rad(Spec.Yaw)):Normalized()
    else
        return nil
    end
    local Value = {Id = Id, Label = Label, Kind = Kind, Actor = Marker,
        Position = Position,
        Rotation = Rotation,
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
    if TerraceSeats[Id] then
        local Chair = assert(World.FindActor(TerraceSeats[Id]), "Missing terrace chair: " .. Id)
        local ChairMesh = assert(Chair:GetComponentByClass("UStaticMeshComponent"))
        local _, Maximum = ChairMesh:GetWorldBounds()
        Value.SeatTop = assert(Maximum, "Cannot measure terrace seat").z
    elseif ChurchTableSeats[Id] then
        local Spec = ChurchTableSeats[Id]
        local Bench = assert(World.FindActor(Spec.Bench), "Missing church table bench: " .. Id)
        local Transform = Bench:GetActorTransform()
        local Top = Transform.Location + Transform.Rotation:RotateVector(
            Vector.new(Spec.LocalX * Transform.Scale.x, 0, 0.423 * Transform.Scale.z))
        Value.SeatTop = Top.z
    end
    return Value
end

-- Root positions come from the retargeted seated clips. The pelvis sits above
-- the contact surface; adjust the actor, keeping the animation assets intact.
local SeatPelvis = {Ch02_nonPBR = 0.5455905199050903, Ch38_nonPBR = 0.5152397155761719}
-- Measured from pelvis-weighted skinned vertices over the stool footprint by
-- Scripts/MeasureWesternSeatContact.cjs, rather than a shared body-size guess.
local SeatContactDepth = {Ch02_nonPBR = 0.1074950521540613, Ch38_nonPBR = 0.1453992253112597}
local function ApplySeatPose(Entry, Job)
    local Target = Job.Facility
    if not Target.SeatTop then return end
    local Model = Entry.Kind == "Player" and (Entry.Model or "Ch38_nonPBR") or "Ch02_nonPBR"
    local Offset = Target.SeatTop - Target.Position.z + (SeatContactDepth[Model] or 0.10)
        - (SeatPelvis[Model] or SeatPelvis.Ch38_nonPBR)
    local IdleDuration = Target.Phases[1].Duration
    local ExitDuration = Target.Phases[2].Duration
    local Weight = 1
    if Job.Elapsed > IdleDuration then
        Weight = math.max(0, 1 - (Job.Elapsed - IdleDuration) / ExitDuration)
    end
    local Pose = Entry.Actor:GetActorTransform()
    Pose.Location = Vector.new(Target.Position.x, Target.Position.y, Target.Position.z + 0.9 + Offset * Weight)
    Pose.Rotation = Target.Rotation
    Entry.Actor:SetActorTransform(Pose)
    Job.SeatPoseApplied = true
end

function Town.IsWaterOpen()
    return Town.Clock < Town.WaterUntil
end

local function SetChoppedWood(Props, Chopped)
    Props.Log:SetHiddenInGame(Chopped)
    Props.SplitLeft:SetHiddenInGame(not Chopped)
    Props.SplitRight:SetHiddenInGame(not Chopped)
end

local function StartWoodcutting(Entry, Job)
    local Axe = assert(World.FindActor("WesternWoodcutting_Axe"))
    local function FindLog(Name)
        local Log = assert(World.FindActor("WesternWoodcutting_" .. Name))
        return assert(Log:GetComponentByClass("UStaticMeshComponent"))
    end
    local Props = {
        Axe = Axe, RestPose = Axe:GetActorTransform(),
        Log = FindLog("Log"), SplitLeft = FindLog("SplitLeft"), SplitRight = FindLog("SplitRight"),
        CharacterMesh = assert(Entry.Actor:GetComponentByClass("USkeletalMeshComponent")),
        HandBone = Entry.Kind == "Player" and "mixamorig5:RightHand" or "mixamorig:RightHand",
    }
    Job.Woodcutting = Props
    SetChoppedWood(Props, false)
end

local function UpdateWoodcutting(Job, PreviousElapsed)
    local Props = Job.Woodcutting
    local Hand = Props.CharacterMesh:GetBoneWorldTransform(Props.HandBone)
    if Hand then
        local Pose = Props.Axe:GetActorTransform()
        Pose.Rotation = (Hand.Rotation * Quat.new(Vector.new(0, 1, 0), -math.pi / 2)):Normalized()
        Pose.Location = Hand.Location + Hand.Rotation:RotateVector(Vector.new(0, 0, 0.05))
            - Pose.Rotation:RotateVector(Vector.new(0, 0, 0.08))
        Props.Axe:SetActorTransform(Pose)
    end
    if PreviousElapsed < WoodcuttingImpact and Job.Elapsed >= WoodcuttingImpact then
        SetChoppedWood(Props, true)
    end
end

function Town.Release(Entry)
    local Job = Town.Jobs[Entry.Id]
    -- Clear ownership before restoring visuals so a failed restore cannot
    -- strand an interaction or keep its facility occupied.
    Town.Jobs[Entry.Id] = nil
    Entry.WesternWaypoints = nil
    Shared.Game.SetAction(Entry, nil)
    if Job and Job.SeatPoseApplied and Entry.Actor:IsValid() then
        local Pose = Entry.Actor:GetActorTransform()
        Pose.Location = Vector.new(Pose.Location.x, Pose.Location.y, Job.Facility.Position.z + 0.9)
        Entry.Actor:SetActorTransform(Pose)
    end
    if Job and Job.Facility.User == Entry then
        Job.Facility.User = nil
        if Job.Facility.Kind == "SpeechSpeaker" then Town.SpeechStartedAt = nil end
    end
    if Job and Job.Woodcutting and Job.Woodcutting.Axe:IsValid() then
        Job.Woodcutting.Axe:SetActorTransform(Job.Woodcutting.RestPose)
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

local FixedSpeechAudience = {
    SpeechAudience1 = true, SpeechAudience3 = true,
    SpeechAudience4 = true, SpeechAudience6 = true,
}

local function InsideMovementBounds(Position)
    local Minimum, Maximum = Town.MovementMinimum, Town.MovementMaximum
    return not Minimum or (Position.x >= Minimum.x and Position.x <= Maximum.x
        and Position.y >= Minimum.y and Position.y <= Maximum.y)
end

local PlayerCapsuleOffset = Vector.new(0, 0, 0.9)

function Town.TracePlayerNavigation(Start, End, VerticalExtent)
    return World.TraceNavigation(Start - PlayerCapsuleOffset, End - PlayerCapsuleOffset, VerticalExtent)
end

local function CanReachPlayerPose(Start, Destination)
    return Town.TracePlayerNavigation(Start, Destination, 0.45) == 1
        and Town.TracePlayerNavigation(Destination, Destination, 0.45) == 1
end

local function Allowed(Entry, FacilityRef)
    if not InsideMovementBounds(FacilityRef.Position) then return false end
    if Entry.Kind == "Player" and FacilityRef.Kind == "SpeechAudience" then
        return not FixedSpeechAudience[FacilityRef.Id]
    end
    return (Entry.Kind ~= "Player" or not NpcOnly[FacilityRef.Id])
        and (Entry.Role ~= "Hunter" or FacilityRef.Public == true)
end

function Town.Nearest(Entry)
    local Best, Range = nil, 1.7
    local Location = Entry.Actor:GetActorLocation()
    for _, Value in pairs(Town.Facilities) do
        local D = Distance(Value.Position, Location)
        local HeightDifference = math.abs(Location.z - 0.9 - Value.Position.z)
        if not Value.Hidden and D < Range and HeightDifference < 0.6 and Allowed(Entry, Value)
            and (not Value.SeatTop or CanReachPlayerPose(Location, Value.Position + PlayerCapsuleOffset)) then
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

function Town.Reserve(Entry, Target)
    if Target and not Allowed(Entry, Target) then return false, "NotAllowed" end
    Town.FacilityStatus(Target)
    if Town.Social and not Entry.WesternRoamer then
        local Selected, Reason = Town.Social.Select(Entry, Target)
        if not Selected then return false, Reason or "NoFacility" end
        Target = Selected
    end
    if not Target then return false, "NoFacility" end
    if not Allowed(Entry, Target) then return false, "NotAllowed" end
    local Status = Town.FacilityStatus(Target)
    if Target.ReservedFor and Target.ReservedFor ~= Entry then return false, "Approaching" end
    if Target.User and Target.User ~= Entry then return false, Status end
    local Current = Town.Jobs[Entry.Id]
    if Current and Current.Facility == Target then return true end
    Town.Release(Entry)
    Target.User = Entry
    local TravelTime = Distance(Entry.Actor:GetActorLocation(), Target.Position) / 1.55
    Town.Jobs[Entry.Id] = {Facility = Target, Owner = Entry, Elapsed = 0, Started = false,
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

function Town.SpeechFacing(FacilityRef, Entry)
    local X, Y = 0, 0
    if FacilityRef.Kind == "Shooting" or FacilityRef.Kind == "Gunfight" then
        -- The shooting clip aims along local +X; speech's -Y offset turns it away.
        return FacilityRef.Rotation
    elseif FacilityRef.Kind == "SpeechSpeaker" then
        local Count = 0
        for _, Value in pairs(Town.Facilities) do
            if Value.Kind == "SpeechAudience" then
                X, Y, Count = X + Value.Position.x, Y + Value.Position.y, Count + 1
            end
        end
        if Count == 0 then return FacilityRef.Rotation end
        X, Y = X / Count, Y / Count
    elseif FacilityRef.Kind == "SpeechAudience" then
        local Position = Town.Facilities.SpeechPodium.Position
        X, Y = Position.x, Position.y
    else
        return FacilityRef.Rotation
    end
    local DeltaX, DeltaY = X - FacilityRef.Position.x, Y - FacilityRef.Position.y
    if DeltaX * DeltaX + DeltaY * DeltaY < 0.0001 then return FacilityRef.Rotation end
    -- Speech clips face mesh-local -Y. Authored NPC meshes also have a -90
    -- degree rotation relative to their capsule; include both rotations.
    local Offset = Entry and Entry.Kind == "NPC" and math.pi or math.pi / 2
    return Quat.new(Vector.new(0, 0, 1), math.atan2(DeltaY, DeltaX) + Offset)
end

local SpeechReactionDelay = {
    SpeechAudience1 = 0.25, SpeechAudience2 = 0.45, SpeechAudience3 = 0.60,
    SpeechAudience4 = 0.75, SpeechAudience5 = 0.35, SpeechAudience6 = 0.55,
    SpeechAudience7 = 0.30, SpeechAudience8 = 0.50, SpeechAudience9 = 0.65,
    SpeechAudience10 = 0.40, SpeechAudience11 = 0.70, SpeechAudience12 = 0.80,
    SpeechAudience13 = 0.48, SpeechAudience14 = 0.28, SpeechAudience15 = 0.58,
    SpeechAudience16 = 0.78,
}

local function SpeechAnimation(Entry, Job)
    local Speaker = Town.Facilities.SpeechPodium.User
    local Speaking = Speaker and Speaker.Actor:IsValid() and not Shared.Game.IsDown(Speaker)
        and Town.Jobs[Speaker.Id] and Town.Jobs[Speaker.Id].Started and Town.SpeechStartedAt
    if not Speaking then
        return SpeechClip(Entry, "ActionAdventure/idle"), true, 0
    end
    local Delay = SpeechReactionDelay[Job.Facility.Id] or 0
    local Elapsed = math.max(0, Town.Clock - Town.SpeechStartedAt - Delay)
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
                return Town.AnimationFor(Entry, Phase.Animation), Phase.Loop, Index
            end
            Elapsed = Elapsed - Phase.Duration
        end
    end
    return Town.AnimationFor(Entry, Job.Facility.Animation), true
end

function Town.Start(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Allowed(Entry, Job.Facility)
        or Distance(Entry.Actor:GetActorLocation(), Job.Facility.Position) > 1.8 then return nil end
    if Job.Started then return Town.JobAnimation(Entry) end

    local PoseValue = Entry.Actor:GetActorTransform()
    -- Align to the authored contact point when navigation permits the move.
    local Destination = Job.Facility.Position + PlayerCapsuleOffset
    if Entry.Kind ~= "Player" or CanReachPlayerPose(PoseValue.Location, Destination) then
        PoseValue.Location = Destination
    elseif Job.Facility.SeatTop then
        Town.Release(Entry)
        return nil
    end

    Job.Started, Job.Elapsed = true, 0
    if Job.Facility.Id == "Queue1" and Entry.WesternEvent == "Water" then
        Entry.WesternQueueAtFront = true
    end
    Job.LeaseUntil = Town.Clock + Job.Facility.Duration + 8
    PoseValue.Rotation = Town.SpeechFacing(Job.Facility, Entry) or PoseValue.Rotation
    if Job.Facility.Kind == "Woodcutting" then
        -- The swing moves along mesh-local +X and both character meshes are mounted at -90 degrees.
        PoseValue.Rotation = (Job.Facility.Rotation * Quat.new(Vector.new(0, 0, 1), math.pi / 2)):Normalized()
        StartWoodcutting(Entry, Job)
    end
    Entry.Actor:SetActorTransform(PoseValue)
    if Job.Facility.SeatTop then
        if Entry.Actor.StopMovement then pcall(Entry.Actor.StopMovement, Entry.Actor) end
        ApplySeatPose(Entry, Job)
    end
    Shared.Game.SetAction(Entry, "WesternInteraction")
    if Town.Shooting then Town.Shooting.Start(Job) end
    if Job.Facility.Kind == "SpeechSpeaker" then Town.SpeechStartedAt = Town.Clock end
    if Town.Social then Town.Social.OnStart(Entry, Job) end
    return Town.JobAnimation(Entry)
end

function Town.UpdateFixedGunfightResident(Entry, FacilityId, DeltaTime)
    local FacilityRef = Town.Facilities[FacilityId]
    if not FacilityRef then return nil end
    local Pose = Entry.Actor:GetActorTransform()
    Pose.Location = FacilityRef.Position + Vector.new(0, 0, 0.9)
    Pose.Rotation = FacilityRef.Rotation
    Entry.Actor:SetActorTransform(Pose)
    local Job = Town.Jobs[Entry.Id]
    if not Job then
        if not Town.Reserve(Entry, FacilityRef) then return nil end
        local Started = Town.Start(Entry)
        Job = Town.Jobs[Entry.Id]
        if Job and FacilityId == "GunfightB" then
            -- Offset B by half a cycle so A and B trade shots alternately.
            Job.Elapsed = Job.Facility.Duration * 0.5
        end
        return Started
    end
    local OpponentId = FacilityId == "GunfightA" and "GunfightB" or "GunfightA"
    local OpponentFac = Town.Facilities[OpponentId]
    local Opponent = OpponentFac and OpponentFac.User
    local OpponentReady = Opponent and Opponent.Actor:IsValid()
        and not Shared.Game.IsDown(Opponent)
        and Town.Jobs[Opponent.Id] and Town.Jobs[Opponent.Id].Started
    if not OpponentReady then
        Job.GunfightPaused = true
        Job.LeaseUntil = Town.Clock + 8
        return Town.AnimationFor(Entry, Idle), true, 0
    end
    Job.GunfightPaused = false
    Town.Advance(Entry, DeltaTime)
    return Town.JobAnimation(Entry)
end

function Town.UpdateFixedSpeechResident(Entry, FacilityId, DeltaTime)
    local FacilityRef = Town.Facilities[FacilityId]
    -- Fixed speech residents have no movement component or patrol routine.
    local Pose = Entry.Actor:GetActorTransform()
    Pose.Location = FacilityRef.Position + Vector.new(0, 0, 0.9)
    Pose.Rotation = Town.SpeechFacing(FacilityRef, Entry)
    Entry.Actor:SetActorTransform(Pose)
    if not Town.Jobs[Entry.Id] then
        if not Town.Reserve(Entry, FacilityRef) then return nil end
        return Town.Start(Entry)
    end
    Town.Advance(Entry, DeltaTime)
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
        if Entry.WesternEvent == "Water" and Town.Facilities.Rest then Entry.WesternNext = "Rest" end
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
        local Pose = Entry.Actor:GetActorTransform()
        Pose.Rotation = Town.SpeechFacing(Job.Facility, Entry)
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
    if (Kind == "Shooting" or Kind == "Gunfight") and Town.Shooting then
        Town.Shooting.Advance(Entry, Job, DeltaTime)
        Job.LeaseUntil = Town.Clock + 8
        return false
    end
    local PreviousElapsed = Job.Elapsed
    Job.Elapsed = Job.Elapsed + DeltaTime
    if Job.Woodcutting then UpdateWoodcutting(Job, PreviousElapsed) end
    if Job.Facility.SeatTop then
        local IdleDuration = Job.Facility.Phases[1].Duration
        if Entry.Kind == "Player" and not Job.Finishing and Job.Elapsed >= IdleDuration then
            -- Players stay seated until E or movement requests standing up.
            Job.Elapsed = IdleDuration / 2
        end
        Job.LeaseUntil = Town.Clock + Job.Facility.Duration + 8
        ApplySeatPose(Entry, Job)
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
            or Town.Facilities.ReturnBucket
    end
    local Rank = 0
    local Fill1 = Town.Facilities.Fill1
    local PumpUser = Fill1 and Fill1.User
    for _, Resident in ipairs(Town.Residents) do
        if Resident.WesternEvent == "Water" and Resident.Actor:IsValid()
            and not Shared.Game.IsDown(Resident) and Resident ~= PumpUser then
            Rank = Rank + 1
            if Resident == Entry then
                if Rank == 1 then
                    if Entry.WesternQueueAtFront and Fill1 and not Fill1.User then
                        return Fill1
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
    if Entry.WesternNext and Town.Facilities[Entry.WesternNext] then return Town.Facilities[Entry.WesternNext] end
    if Entry.WesternPlan and Town.Facilities[Entry.WesternPlan[1]] then return Town.Facilities[Entry.WesternPlan[1]] end
    if Entry.WesternEvent == "Notice" and Town.Facilities.Notice then return Town.Facilities.Notice end
    if Entry.WesternEvent == "Water" then
        local Target = Town.WaterTarget(Entry)
        if Target then return Target end
    end
    if Entry.WesternEvent == "Shift" and Town.Facilities.Supply then return Town.Facilities.Supply end
    local Routes = {
        EastRoadKeeper = {"EastRoadSacks", "EastRoadFirewood", "EastRoadWagon"},
        EastRoadPorter = {"EastRoadLantern", "EastRoadPorchBench", "EastRoadFlourSacks"},
        EastStoreKeeper = {"EastStoreFrontBench", "EastStoreFrontCart", "EastStoreFrontPot", "EastStoreEndPost"},
        SaloonPlazaWarden = {"SaloonPlazaNotice", "SaloonPlazaLantern", "MainStreetNoticeWall"},
        SouthAlleyKeeper = {"SouthBarrelRack", "SouthYardStand", "SouthStreetCart", "SouthPorchCrate", "SouthRoadWoodrack"},
        LakeKeeper = {"LakeWaterFetch", "LakeWashFace", "LakeShoreRest"},
        MainStreetClerk = {"MainStreetStoreCrate", "MainStreetSackStack", "MainStreetNoticeWall"},
        MainStreetCaretaker = {"MainStreetLantern", "MainStreetYardCart", "MainStreetStoreCrate"},
        WoodyardLumberjack = {"WoodyardSouthStack", "WoodyardEastSawhorse", "WoodyardRoadSign"},
        WoodyardQuartermaster = {"WoodyardPorchSacks", "WoodyardSouthStack", "WoodyardEastSawhorse"},
        WaterTowerKeeper = {"WaterTowerCheck", "MainRoadCart", "PorchBarrelCheck"},
        MainRoadPorter = {"AwningCargoCheck", "CornerBarrelCheck", "MainRoadCart"},
        BarnStorekeeper = {"BarnPorchCrate", "BarnEastRack", "BarnBackStock", "BarnWestRack"},
        CaveJunctionMiner = {"CaveEntryCart", "CaveJunctionTools", "CaveWestCart"},
        CaveWestMiner = {"CaveWestCart", "CaveWestTools", "CaveJunctionTools"},
        MidtownHandyman = {"MidtownBootShop", "EastCarpentrySaw", "EastWagonCheck"},
        OutskirtsCaravaner = {"NorthWoodyardAxe", "NorthWestPotatoSacks", "MidtownBootShop"},
        EastMarketVendor = {"EastAwningRope", "EastMarketFlour", "EastMarketCart"},
        EastOutskirtsKeeper = {"EastPlazaHarrow", "EastPlazaPot", "EastWindmillPump"},
        ChurchCaretaker = {"ChurchBellPull", "ChurchTable1Seat1", "ChurchTable2Seat2", "ChurchTable4Seat1"},
        GallowsWarden = {"GuillotineWestCheck", "GuillotineEastCheck", "ChurchTable3Seat1"},
        SaloonTapTender = {"SaloonTapNorth", "SaloonTapSouth", "SaloonTapEast"},
        SaloonTerracePatron = {"TerraceStool12", "TerraceStool17", "TerraceStool10", "TerraceStool14"},
        RoadWoodsman = {"RoadWoodyard", "RoadCrateStack", "RoadNoticeRead", "RoadPorchRest"},
        RoadCaretaker = {"RoadSackCheck", "RoadSouthPails", "RoadCrateStack", "RoadPorchRest"},
        RailLoader = {"RailOreSort", "RailCrateCheck", "RailSideCrate", "RailOverlookRest"},
        RailInspector = {"RailTunnelWatch", "RailTrackCheck", "RailOreSort", "RailOverlookRest"},
        MineMechanic = {"MineCrane", "MineTools", "MineRest"},
        MineInspector = {"MineCart", "MineRails", "MineRest"},
        MineLoader = {"MineCargo", "MineTools", "MineCart", "MineRest"},
        Gunslinger = {"RevolverRange", "QuickDraw"},
        GunfightA = {"GunfightA"},
        GunfightB = {"GunfightB"},
        SpeechSpeaker = {"SpeechPodium"},
        SpeechAudience1 = {"SpeechAudience1"},
        SpeechAudience2 = {"SpeechAudience2"},
        SpeechAudience3 = {"SpeechAudience3"},
        SpeechAudience4 = {"SpeechAudience4"},
        Seating = {"Chair01Rest", "Chair02Rest", "Bench01Left", "Bench02Left", "Bench01Right", "Bench02Right"},
        BenchRest = {"Bench01Left", "Bench02Left", "Bench01Right", "Bench02Right"},
        Water = {"Bucket", "Queue1", "Fill1", "Pour", "ReturnBucket", "WaterHelp", "WaterWipe", "BucketLid", "Rest"},
        Neighbour = {"Hat", "Boot", "Handkerchief", "Dust", "TalkA", "PassA", "Groom", "Hay", "Reins", "HoldDoor", "AlleyCrate", "PathChoice", "Broom", "HoldSign", "ChickenWait", "CornerParcel"},
        Warehouse = {"Supply", "Delivery", "ReturnCrate", "CrateInspect", "Cart", "Stack", "CratePass", "FixCrate", "Chalk", "WorkBoard", "CartAlign", "Sweep"},
        Saloon = {"Drink", "SaloonRest", "Order", "Toast", "Cards", "Serve", "ClearCups", "Menu", "WipeTable", "Piano", "Door", "Stall", "Trade", "Photo"},
        Shop = {"Bottle", "Sack", "Cloth", "Stock", "Scale", "Wrap", "Ledger", "Parcel", "EmptyCrate", "Awning", "Apple", "Luggage", "TwoCart", "Arrival"},
        Sheriff = {"Notice", "Lantern", "PostNotice", "RepairNotice", "Map", "Letter", "Mail", "Clock", "Overlook", "Telegraph", "Stamp", "RouteClip"},
    }
    local Route = Routes[Home]
    if not Route then return nil end
    local Available = {}
    for _, Id in ipairs(Route) do
        if Town.Facilities[Id] then Available[#Available + 1] = Town.Facilities[Id] end
    end
    if #Available == 0 then return nil end
    return Available[(Step - 1) % #Available + 1]
end

local RandomExcludedKinds = {
    SpeechSpeaker = true, SpeechAudience = true,
    Gunfight = true, Shooting = true,
    Queue = true, Talk = true, Pass = true,
}

Town.RoadNodes, Town.RoadEdges = {}, {}

function Town.BuildRoadGraph()
    local Nodes = {}
    for Index = 1, 260 do
        local Road = World.FindActor("SM_RoadMesh" .. Index)
        local Loc = Road and Road:GetActorLocation()
        if Loc and InsideMovementBounds(Loc) then
            local Merged = false
            for _, Node in ipairs(Nodes) do
                local DX, DY = Loc.x - Node.x, Loc.y - Node.y
                if DX * DX + DY * DY < 3.5 * 3.5 then
                    local C = Node.Count
                    Node.x = (Node.x * C + Loc.x) / (C + 1)
                    Node.y = (Node.y * C + Loc.y) / (C + 1)
                    Node.z = (Node.z * C + Loc.z) / (C + 1)
                    Node.Count = C + 1
                    Merged = true
                    break
                end
            end
            if not Merged then
                Nodes[#Nodes + 1] = {x = Loc.x, y = Loc.y, z = Loc.z, Count = 1}
            end
        end
    end
    for _, Node in ipairs(Nodes) do
        if World.GroundPoint then
            local Ground = World.GroundPoint(Vector.new(Node.x, Node.y, Node.z + 1.0))
            if Ground then Node.z = Ground.z end
        end
        Node.Position = Vector.new(Node.x, Node.y, Node.z)
    end
    local Edges = {}
    for I = 1, #Nodes do Edges[I] = {} end
    for I = 1, #Nodes do
        local A = Nodes[I]
        for J = I + 1, #Nodes do
            local B = Nodes[J]
            local DX, DY = A.x - B.x, A.y - B.y
            local Dist = math.sqrt(DX * DX + DY * DY)
            if Dist <= 10.0 and math.abs(A.z - B.z) <= 3.5 then
                Edges[I][#Edges[I] + 1] = {To = J, Cost = Dist}
                Edges[J][#Edges[J] + 1] = {To = I, Cost = Dist}
            end
        end
    end
    Town.RoadNodes, Town.RoadEdges = Nodes, Edges
    return #Nodes
end

local function NearestRoadNode(Pos)
    local BestIdx, BestDist = nil, math.huge
    for Index, Node in ipairs(Town.RoadNodes) do
        local D = Distance(Pos, Node.Position)
        if D < BestDist then BestIdx, BestDist = Index, D end
    end
    return BestIdx, BestDist
end

function Town.BuildRoadRoute(FromPos, ToPos)
    local Goal = Vector.new(ToPos.x, ToPos.y, ToPos.z)
    local Direct = Distance(FromPos, Goal)
    local Nodes = Town.RoadNodes
    if not Nodes or #Nodes == 0 or Direct <= 12.0 then
        return {Goal}, Direct
    end
    local StartIdx, StartDist = NearestRoadNode(FromPos)
    local EndIdx, EndDist = NearestRoadNode(Goal)
    if not StartIdx or not EndIdx or StartIdx == EndIdx
        or StartDist + EndDist >= Direct * 1.15 then
        return {Goal}, Direct
    end
    -- Dijkstra over the compact road centerline graph.
    local Dist, Prev, Visited = {}, {}, {}
    for I = 1, #Nodes do Dist[I] = math.huge end
    Dist[StartIdx] = 0
    for _ = 1, #Nodes do
        local U, Best = nil, math.huge
        for I = 1, #Nodes do
            if not Visited[I] and Dist[I] < Best then U, Best = I, Dist[I] end
        end
        if not U or U == EndIdx then break end
        Visited[U] = true
        for _, Edge in ipairs(Town.RoadEdges[U]) do
            local Alt = Best + Edge.Cost
            if Alt < Dist[Edge.To] then
                Dist[Edge.To] = Alt
                Prev[Edge.To] = U
            end
        end
    end
    if not Prev[EndIdx] then
        return {Goal}, Direct
    end
    local Raw = {}
    local Cur = EndIdx
    while Cur do
        table.insert(Raw, 1, Nodes[Cur].Position)
        Cur = Prev[Cur]
    end
    -- Trim backtracking at start and overshooting at end.
    while #Raw >= 2 and Distance(FromPos, Raw[2]) <= Distance(FromPos, Raw[1]) + 1.0 do
        table.remove(Raw, 1)
    end
    while #Raw >= 2 and Distance(Goal, Raw[#Raw - 1]) <= Distance(Goal, Raw[#Raw]) + 1.0 do
        table.remove(Raw)
    end
    -- Subsample road nodes so NPCs walk smoothly without pausing every few meters.
    local Waypoints = {}
    if #Raw > 0 then
        local Last = Raw[1]
        if Distance(FromPos, Last) >= 4.0 then
            Waypoints[#Waypoints + 1] = Last
        end
        for I = 2, #Raw - 1 do
            local Curr = Raw[I]
            local Next = Raw[I + 1]
            local SegLen = Distance(Last, Curr)
            local Turn = false
            if SegLen > 0.5 then
                local VX1, VY1 = (Curr.x - Last.x) / SegLen, (Curr.y - Last.y) / SegLen
                local NextLen = Distance(Curr, Next)
                if NextLen > 0.5 then
                    local VX2, VY2 = (Next.x - Curr.x) / NextLen, (Next.y - Curr.y) / NextLen
                    Turn = (VX1 * VX2 + VY1 * VY2) < 0.866
                end
            end
            if SegLen >= 10.0 or Turn then
                Waypoints[#Waypoints + 1] = Curr
                Last = Curr
            end
        end
        if #Raw >= 2 and Distance(Raw[#Raw], Goal) >= 4.0 and Distance(Last, Raw[#Raw]) >= 4.0 then
            Waypoints[#Waypoints + 1] = Raw[#Raw]
        end
    end
    Waypoints[#Waypoints + 1] = Goal
    local TotalDist = 0
    local PrevPos = FromPos
    for _, Wp in ipairs(Waypoints) do
        TotalDist = TotalDist + Distance(PrevPos, Wp)
        PrevPos = Wp
    end
    return Waypoints, TotalDist
end

function Town.ChooseRandom(Entry, ExcludeIds)
    local Candidates, Fallback = {}, {}
    for Id, Fac in pairs(Town.Facilities) do
        if not Fac.Hidden and not NpcOnly[Id] and not FixedSpeechAudience[Id]
            and not RandomExcludedKinds[Fac.Kind] and Allowed(Entry, Fac)
            and Town.FacilityStatus(Fac) == "Available" then
            if ExcludeIds and ExcludeIds[Id] then
                Fallback[#Fallback + 1] = Fac
            else
                Candidates[#Candidates + 1] = Fac
            end
        end
    end
    local Pool = #Candidates > 0 and Candidates or Fallback
    if #Pool == 0 then return nil end
    return Pool[math.random(#Pool)]
end

function Town.ReserveRandom(Entry, ExcludeIds, MaxAttempts)
    local Tried = {}
    if ExcludeIds then
        for Id, Flag in pairs(ExcludeIds) do Tried[Id] = Flag end
    end
    for _ = 1, (MaxAttempts or 10) do
        local Target = Town.ChooseRandom(Entry, Tried)
        if not Target then return nil end
        if Town.Reserve(Entry, Target) then
            local Job = Town.Jobs[Entry.Id]
            local Goal = Job.Facility.Position
            local Waypoints, RouteDist = Town.BuildRoadRoute(Entry.Actor:GetActorLocation(), Goal)
            Job.LeaseUntil = Town.Clock + math.max(15, RouteDist / 1.55 + Job.Facility.Duration + 12)
            Entry.WesternWaypoints = Waypoints
            return Job.Facility, Waypoints
        end
        Tried[Target.Id] = true
    end
    return nil
end

local function Reset()
    if Town.Shooting then Town.Shooting.Reset() end
    if Town.Social then Town.Social.Reset() end
    for Entry in Shared.Game.Each() do
        Town.Release(Entry)
        Entry.WesternEvent = nil
        Entry.WesternNext, Entry.WesternQueueAtFront = nil, nil
        Entry.WesternRecovery, Entry.WesternSocialRoute, Entry.WesternSocial = nil, nil, nil
        Entry.WesternWaypoints = nil
        Entry.WesternDepartAt = 0
        if Entry.WesternTree then
            Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        end
    end
    Town.Clock, Town.WaterUntil = 0, 0
end

-- Called by the existing player controller so interaction and locomotion share input.
function Town.PlayerTick(Entry, DeltaTime, WantsMove)
    local Job = Town.Jobs[Entry.Id]
    if Shared.Game.IsDown(Entry) then
        Town.Release(Entry)
        Entry.WesternRecovery = nil
        return nil
    end
    if Job then
        if WantsMove or (Job.Facility.Kind ~= "Woodcutting" and Input.WasPressed(Key.E)) then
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
    if WantsMove then return nil end
    if Input.WasPressed(Key.E) then
        local Target = Town.Nearest(Entry)
        local Reserved, Reason = Town.Reserve(Entry, Target)
        if Reserved then return Town.Start(Entry) end
        local Reasons = {
            Occupied = "다른 주민이 동작 중입니다",
            Approaching = "이 자리에 오는 주민이 있습니다",
            PartnerUnavailable = "함께 행동할 수 있는 주민을 기다리고 있습니다",
            TableBusy = "다른 테이블 공동 작업이 끝나기를 기다리고 있습니다",
            NoFreeSeat = "휴식 자리가 모두 예약되어 있습니다",
            NotAllowed = "이 역할로는 사용할 수 없는 시설입니다",
            NoFacility = "가까운 시설에서 E를 누르세요",
        }
        Message(Reasons[Reason] or "상호작용을 준비할 수 없습니다")
    end
end

function Town.SafePlayerTick(Entry, DeltaTime, WantsMove)
    local Success, Animation, Loop, Phase = pcall(Town.PlayerTick, Entry, DeltaTime, WantsMove)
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
    local FoundFacility = false
    for _, Definition in ipairs(Definitions) do
        if World.FindActor("WesternFacility_" .. Definition[1]) then
            FoundFacility = true
            break
        end
    end
    if not FoundFacility then return false, "씬에 시설이 없습니다" end
    local PlayerSpawn = World.FindActor("WesternSpawn_Player")
    if not PlayerSpawn then
        return false, "씬에 배치 액터가 없습니다: WesternSpawn_Player"
    end
    -- Terrain readiness must not depend on optional residents being present.
    if not World.GroundPoint(PlayerSpawn:GetActorLocation()) then
        return false, "서부 마을 지형을 준비하고 있습니다"
    end
    return true
end

local function SetupTown()
    Town.StartupPhase = "시설 연결"
    for _, Definition in ipairs(Definitions) do
        Facility(Definition[1], Definition[2], Definition[3], Definition[4],
            Definition[5], Definition[6])
    end
    Town.StartupPhase = "이동 범위 확인"
    local Volume = assert(World.FindActor("NavMeshBoundsVolume"), "Missing NavMeshBoundsVolume")
    local Bounds = assert(Volume:GetComponentByName("Bounds"), "Missing navigation bounds component")
    local Minimum, Maximum = Bounds:GetWorldBounds()
    assert(Minimum and Maximum, "Cannot read navigation bounds")
    Town.MovementMinimum, Town.MovementMaximum = Minimum, Maximum
    local Residents = {}
    for Index in ipairs(Homes) do
        local Resident = World.FindActor("NPC_Western_" .. Index)
        if Resident then
            table.insert(Residents, Resident)
        end
    end
    for Index = 1, 21 do
        local Npc = World.FindActor(string.format("NPC_%02d", Index))
        if Npc then
            table.insert(Residents, Npc)
        end
    end
    for Index = 1, 14 do
        local Farmer = World.FindActor(string.format("NPC_Farmer_%02d", Index))
        if Farmer then
            table.insert(Residents, Farmer)
        end
    end
    -- Authored NPCs already exist while baking. Exclude their mobile capsules
    -- so the navigation surface does not acquire holes at their saved positions.
    local Player = World.FindActor("Player")
    if Player then table.insert(Residents, Player) end
    Town.StartupPhase = "내비게이션 생성"
    local Built, Failure = World.BuildNavigation(Minimum, Maximum, Residents)
    Town.NavigationReady = Built
    assert(Built, Failure or "WesternDesertTown navigation could not be built")
    Town.StartupPhase = "플레이어 시작 위치 확인"
    local Placement = assert(World.FindActor("WesternSpawn_Player")):GetActorTransform()
    Placement.Location = Placement.Location + PlayerCapsuleOffset
    Placement.Scale = Vector.new(1, 1, 1)
    Town.PlayerPose = Placement
    Town.StartupPhase = "도로 경로 계산"
    Town.BuildRoadGraph()
    Town.StartupPhase = "주민 행동 준비"
    Reset()
end

local function SetupPlayer()
    Town.StartupPhase = "플레이어 시작 위치 확인"
    local SpawnLocation = Town.PlayerPose.Location
    assert(Town.TracePlayerNavigation(SpawnLocation, SpawnLocation, 0.45) == 1,
        "Western player start is outside the navigation mesh")
    Town.StartupPhase = "플레이어 카메라 생성"
    if not World.FindActor("Follow Camera") then
        assert(World.SpawnCamera("Follow Camera"), "Cannot create follow camera")
    end
    Town.StartupPhase = "플레이어 생성"
    if not World.FindActor("Player") then
        assert(World.SpawnScriptCharacter("Player", "Ch38_nonPBR",
            Town.PlayerPose, "Scripts/WesternPlayerController.lua", true), "Cannot create the western player")
    end
end

local function ReportStartupFailure(Failure)
    local Text = "서부 마을 " .. (Town.StartupPhase or "초기화") .. " 실패: " .. tostring(Failure)
    if Town.StartupFailure ~= Text then
        if World.ReportWarning then World.ReportWarning(Text) else print(Text) end
    end
    Town.StartupFailure = Text
    -- Reporting to the log must still work if the HUD itself has a problem.
    pcall(UI.SetText, "WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = 100, Size = 18})
end

function BeginPlay()
    assert(World.GetNetMode() == "Standalone", "Western town setup currently requires standalone PIE")
    Shared.Western = Town
    assert(World.SpawnScriptActor("Western Shooting Behaviors", "Scripts/WesternShooting.lua"))
    assert(World.SpawnScriptActor("Western Social Behaviors", "Scripts/WesternSocial.lua"))
    if World.EnsureHUD then assert(World.EnsureHUD(), "Cannot create the western HUD") end
    assert(World.SpawnScriptActor("Western Game Mode", "Scripts/GameMode.lua"))
    Shared.Config.PlayerRole, Shared.Config.BotHiders = "Hider", 0
    Shared.Config.WesternPractice = true
    Shared.Config.WesternIntroCinematic = true
    Shared.Config.IdleLimit = 10000
end

local function UpdateTown(DeltaTime)
    if not Ready then
        PlacementRetry = PlacementRetry - DeltaTime
        if PlacementRetry > 0 then return end
        PlacementRetry = 0.5
        Town.StartupPhase = "저장된 배치 확인"
        local Available, Reason
        local Checked, CheckFailure = pcall(function() Available, Reason = PlacementsReady() end)
        if not Checked then ReportStartupFailure(CheckFailure) return end
        if not Available then
            UI.SetText("WesternStatus", Reason,
                {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
                    X = 24, Y = 125, Width = 1200, Size = 20})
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
        Message("서부 마을 준비 완료 · E 상호작용 / 취소 · 이동하면 취소")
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
    if (Shared.Round.IntroLeft or 0) > 0 then
        UI.SetVisible("WesternStatus", false)
        UI.SetVisible("WesternPrompt", false)
        return
    end
    if Shared.Round.State ~= "Playing" then return end
    Town.Clock = Town.Clock + DeltaTime
    if Town.Shooting then Town.Shooting.Update() end
    ExpireReservations()
    local Player = World.FindActor("Player")
    local Entry = Player and Shared.Game.Find(Player)
    local Target = Entry and Town.Nearest(Entry)
    local Text = Town.StartupFailure or (Town.Clock < Town.MessageUntil and Town.Message
        or "E 상호작용 / 취소 · 이동하면 취소")
    UI.SetText("WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = Town.StartupFailure and 100 or 40, Size = 20})
    local ActiveJob = Entry and Town.Jobs[Entry.Id]
    local Prompt = ""
    if ActiveJob and ActiveJob.Facility.Kind == "Woodcutting" then
        Prompt = "장작 패는 중"
    elseif ActiveJob then
        Prompt = ActiveJob.Facility.Kind == "SpeechAudience" and "[E] 청중에서 나오기" or "[E] 동작 취소"
    elseif Target then
        local Status = Town.FacilityStatus(Target)
        if Status == "Occupied" then
            Prompt = Target.Label .. " · 동작 중"
        elseif Status == "Approaching" then
            Prompt = Target.Label .. " · 주민 접근 중"
        else
            Prompt = "[E] " .. Target.Label
        end
    end
    UI.SetText("WesternPrompt", Prompt,
        {AnchorY = 1, X = 24, Y = -140, Width = 900, Size = 22})

end

function Tick(DeltaTime)
    local Success, Failure = pcall(UpdateTown, DeltaTime)
    if not Success then
        Town.ReportFailure("씬 갱신 / " .. (Town.StartupPhase or "플레이 중"), Failure)
    end
end

function EndPlay()
    if Town.Shooting then Town.Shooting.Reset() end
    if Town.Social then Town.Social.Reset() end
    if Shared.Western == Town then Shared.Western = nil end
end
