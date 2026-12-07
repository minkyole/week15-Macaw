-- Residents include the crane crew and the fixed speech audience.
-- E plays character interactions. Scenery is fixed; revolvers follow hands.
-- Facilities and scenery are authored in the map, never recreated or repositioned here.
local Town = {Facilities = {}, Residents = {}, Jobs = {}, Clock = 0, WaterUntil = 0,
              NoticeVersion = 0, ShiftVersion = 0, Round = 0, Message = "", MessageUntil = 0}
local Idle = "Animations/ActionAdventure/idle.masset"
local Inspect = "Animations/Mixamo/Inspecting.masset"
local Pick = "Animations/Mixamo/Picking Up Object.masset"
local InteractionLoop = "Animations/Mixamo/Pulling Lever.masset"
local Ready = false
local NetMode = World.GetNetMode()
local NetworkClient = NetMode == "Client"
local NetworkServer = NetMode == "DedicatedServer" or NetMode == "ListenServer"
local ShowDiagnostics = not NetworkServer and World.ShouldShowRuntimeDiagnostics and World.ShouldShowRuntimeDiagnostics()
-- Main street road-surface positions, spaced so one player cannot occupy two starts.
local ServerSpawnGroundPoints = {
    {-204.8, 95.1, 1.392}, {-200.6, 94.7, 1.289}, {-209.0, 98.5, 1.978},
    {-196.4, 94.2, 1.155}, {-192.2, 93.8, 1.402}, {-188.0, 93.4, 1.341},
    {-183.8, 93.0, 1.208}, {-179.6, 92.6, 1.199}, {-175.4, 92.1, 1.226},
    {-171.2, 91.7, 1.522}, {-167.0, 91.8, 1.690}, {-162.8, 90.9, 1.987},
    {-158.6, 90.5, 2.189}, {-154.4, 90.0, 1.842}, {-150.2, 89.6, 1.591},
    {-146.0, 89.2, 1.472}, {-141.8, 88.8, 1.710},
}
local PlayerAttempted = false
local PlacementRetry = 0
local TerraceSeats = {}
for Index = 7, 17 do TerraceSeats["TerraceStool" .. Index] = "SM_Stool" .. Index end
Town.FixedTerraceSeats = {TerraceStool7 = true, TerraceStool13 = true, TerraceStool15 = true}
Town.ResidentModels = {
    NPC_Western_14 = "Ch08_nonPBR", NPC_Western_15 = "Ch17_nonPBR", NPC_Western_16 = "Ch20_nonPBR",
    NPC_Western_45 = "Ch38_nonPBR", NPC_Western_46 = "Ch17_nonPBR",
}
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
    [29] = "CaveJunctionMiner",
    [30] = "CaveWestMiner",
    [31] = "MidtownHandyman",
    [32] = "OutskirtsCaravaner",
    [33] = "BarnStorekeeper",
    [34] = "MainStreetClerk",
    [35] = "MainStreetCaretaker",
    [36] = "LakeKeeper",
    [39] = "WaterTowerKeeper",
    [40] = "MainRoadPorter",
    [41] = "SouthAlleyKeeper",
    [42] = "EastStoreKeeper",
    [43] = "SaloonPlazaWarden",
    [44] = "TerraceStool7",
    [45] = "TerraceStool13",
    [46] = "TerraceStool15",
}
Town.ResidentHomes, Town.ResidentIndices = {}, {}
for Index, Home in pairs(Homes) do
    local Name = "NPC_Western_" .. Index
    Town.ResidentHomes[Name], Town.ResidentIndices[Name] = Home, Index
end
local Definitions = {
    {"BarnPorchCrate", "창고 현관 술통·상자 검수하기", "BarnStock", 6, Inspect, true},
    {"BarnEastRack", "동쪽 통로 선반 재고 확인하기", "BarnStock", 6, Inspect, true},
    {"BarnWestRack", "서쪽 통로 보급 자루 정리하기", "BarnStock", 6, Pick, true},
    {"BarnBackStock", "창고 안쪽 술통 선반 점검하기", "BarnStock", 6, Inspect, true},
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
    {"LakeWaterFetch", "호수에서 물 긷기", "Daily", 6, Inspect, true},
    {"LakeWashFace", "호숫가에서 세수하고 물 마시기", "Daily", 6, Inspect, true},
    {"LakeShoreRest", "호숫가에서 물가 바라보며 쉬기", "Daily", 6, Idle, true},
    {"MainStreetStoreCrate", "상점 앞 적재 상자 검수하기", "Daily", 6, Inspect, true},
    {"MainStreetSackStack", "대로변 마대자루 정리하기", "Daily", 6, Inspect, true},
    {"MainStreetNoticeWall", "상가 현관 전단·물통 확인하기", "Daily", 6, Inspect, true},
    {"MainStreetLantern", "대로변 가로등 등불 점검하기", "Daily", 6, Inspect, true},
    {"MainStreetYardCart", "남쪽 마당 수레 점검하기", "Daily", 6, Inspect, true},
    {"CaveEntryCart", "갱도 입구 광차 점검하기", "Daily", 6, Inspect, true},
    {"CaveJunctionTools", "갱도 T자로 채굴 공구 정비하기", "Daily", 6, Inspect, true},
    {"CaveWestCart", "서쪽 막장 광차 밀기·점검하기", "Daily", 6, Inspect, true},
    {"CaveWestTools", "서쪽 막장 공구 정비하기", "Daily", 6, Inspect, true},
    {"EastWagonCheck", "동쪽 외곽 마차 점검하기", "Daily", 6, Inspect, true},
    {"NorthWoodyardAxe", "북쪽 장작대 도끼 손질하기", "Daily", 6, Inspect, true},
    {"EastCarpentrySaw", "목공 톱·통나무 손질하기", "Daily", 6, Inspect, true},
    {"MidtownBootShop", "구두 상점 장화 점검하기", "Daily", 6, Inspect, true},
    {"NorthWestPotatoSacks", "북서쪽 감자 자루 검수하기", "Daily", 6, Inspect, true},
    {"WestWoodcutting", "장작 더미 살펴보기", "Daily", 6, Inspect, true},
    {"EastWindmillPump", "풍차 급수 펌프 점검하기", "Daily", 6, Inspect, true},
    {"EastAwningRope", "장터 천막 끈 당기기", "Daily", 6, Inspect, true},
    {"EastMarketFlour", "밀가루 자루 검수하기", "Daily", 6, Inspect, true},
    {"EastMarketCart", "장터 마차 화물 점검하기", "Daily", 6, Inspect, true},
    {"EastPlazaHarrow", "농기구 써레 정비하기", "Daily", 6, Inspect, true},
    {"EastPlazaPot", "외곽 화분에 물 주기", "Daily", 6, Inspect, true},
    {"ChurchBellPull", "교회 종 줄 당기기", "Daily", 6, Inspect, true},
    {"ChurchNorthCandle", "교회 북쪽 촛불 점검하기", "Daily", 6, Inspect, true},
    {"ChurchSouthCandle", "교회 남쪽 촛불 점검하기", "Daily", 6, Inspect, true},
    {"GuillotineEastCheck", "동쪽 처형대 살펴보기", "Daily", 6, Inspect, true},
    {"GuillotineWestCheck", "서쪽 처형대 장치 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapNorth", "북쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapSouth", "남쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"SaloonTapEast", "동쪽 술통 탭 점검하기", "Daily", 6, Inspect, true},
    {"RoadWoodyard", "장작·통나무 정리하기", "Daily", 6, Inspect, true},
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
    BarnPorchCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    BarnEastRack = {Clip("Looking Through Files Low", 14.4), Clip("Head Nod Yes", 2.6)},
    BarnWestRack = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    BarnBackStock = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    EastStoreFrontBench = {Clip("Wiping Sweat", 2.64), Clip("Male Standing Pose", 3.5, true)},
    EastStoreFrontCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    EastStoreFrontPot = {Clip("Watering", 5.6)},
    EastStoreEndPost = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    SaloonPlazaNotice = {Clip("Inspecting", 3.17), Clip("Male Standing Pose", 3.5, true)},
    SaloonPlazaLantern = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    SouthBarrelRack = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Inspecting", 3.17)},
    SouthYardStand = {Clip("Picking Up Object", 3.44), Clip("Working On Device", 6.44)},
    SouthStreetCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17), LoopFirstForPlayer = true},
    SouthPorchCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    SouthRoadWoodrack = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    LakeWaterFetch = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44), Clip("Wiping Sweat", 2.64)},
    LakeWashFace = {Clip("Kneeling Inspecting", 4.94), Clip("Drinking Fountain", 10.24), Clip("Wiping Sweat", 2.64)},
    LakeShoreRest = {Clip("Male Standing Pose", 4.0, true), Clip("Arm Stretching", 8.87), Clip("Wiping Sweat", 2.64)},
    MainStreetStoreCrate = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    MainStreetSackStack = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    MainStreetNoticeWall = {Clip("Inspecting", 3.17), Clip("Male Standing Pose", 3.5, true)},
    MainStreetLantern = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Working On Device", 6.44)},
    MainStreetYardCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    WaterTowerCheck = {Clip("Pulling Lever", 6.27), Clip("Working On Device", 6.44)},
    MainRoadCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    PorchBarrelCheck = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    AwningCargoCheck = {Clip("Looking Through Files Low", 14.4), Clip("Inspecting", 3.17)},
    CornerBarrelCheck = {Clip("Working On Device", 6.44), Clip("Wiping Sweat", 2.64)},
    CaveEntryCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    CaveJunctionTools = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    CaveWestCart = {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
    CaveWestTools = {Clip("Picking Up Object", 3.44), Clip("Working On Device", 6.44)},
    EastWagonCheck = {
        Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17), LoopFirstForPlayer = true},
    NorthWoodyardAxe = {Clip("Working On Device", 6.44), Clip("Wiping Sweat", 2.64)},
    EastCarpentrySaw = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    MidtownBootShop = {Clip("Check Shoe", 4.7), Clip("Inspecting", 3.17)},
    NorthWestPotatoSacks = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    WestWoodcutting = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    EastWindmillPump = {Clip("Pulling Lever", 6.27), Clip("Working On Device", 6.44)},
    EastAwningRope = {Clip("Pulling A Rope", 14.74)},
    EastMarketFlour = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    EastMarketCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    EastPlazaHarrow = {Clip("Kneeling Inspecting", 4.94), Clip("Working On Device", 6.44)},
    EastPlazaPot = {Clip("Watering", 5.6)},
    ChurchBellPull = {Clip("Pulling A Rope", 14.74)},
    ChurchNorthCandle = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Inspecting", 3.17)},
    ChurchSouthCandle = {Clip("Standing Torch Inspect Upward", 6.57), Clip("Inspecting", 3.17)},
    GuillotineEastCheck = {Clip("Inspecting", 3.17), Clip("Male Standing Pose", 3.5, true)},
    GuillotineWestCheck = {Clip("Working On Device", 6.44), Clip("Pulling Lever", 6.27)},
    SaloonTapNorth = {Clip("Pulling Lever", 6.27), Clip("Inspecting", 3.17)},
    SaloonTapSouth = {Clip("Pulling Lever", 6.27), Clip("Inspecting", 3.17)},
    SaloonTapEast = {Clip("Inspecting", 3.17), Clip("Pulling Lever", 6.27), Clip("Head Nod Yes", 2.6)},
    RoadWoodyard = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    RoadCrateStack = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    RoadSackCheck = {Clip("Kneeling Inspecting", 4.94), Clip("Picking Up Object", 3.44)},
    RoadNoticeRead = {Clip("Inspecting", 3.17), Clip("Male Standing Pose", 3.5, true)},
    RoadSouthPails = {Clip("Kneeling Inspecting", 4.94), Clip("Inspecting", 3.17)},
    RoadPorchRest = {Clip("Wiping Sweat", 2.64), Clip("Arm Stretching", 8.87), Clip("Male Standing Pose", 4, true)},
    RailOreSort = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17), Clip("Head Nod Yes", 2.6)},
    RailCrateCheck = {Clip("Inspecting", 3.17), Clip("Picking Up Object", 3.44)},
    RailTrackCheck = {Clip("Kneeling Inspecting", 4.94), Clip("Male Standing Pose", 3.5, true)},
    RailTunnelWatch = {Clip("Inspecting", 3.17), Clip("Male Standing Pose", 3.5, true), Clip("Arm Gesture", 3.4)},
    RailSideCrate = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    RailOverlookRest = {Clip("Wiping Sweat", 2.64), Clip("Leaning", 3.34), Clip("Male Standing Pose", 4, true)},
    MineCrane = {Clip("Inspecting", 3.17), Clip("Pulling Lever", 6.27)},
    MineCart = {
        Clip("Kneeling Inspecting", 4.94), Clip("Head Nod Yes", 2.6), LoopFirstForPlayer = true},
    MineRails = {Clip("Kneeling Inspecting", 4.94), Clip("Male Standing Pose", 3, true)},
    MineCargo = {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
    MineTools = {Clip("Working On Device", 6.44), Clip("Inspecting", 3.17)},
    MineRest = {Clip("Wiping Sweat", 2.64), Clip("Arm Stretching", 8.87), Clip("Male Standing Pose", 4, true)},
    DesertRange = ShootingProfile,
    DesertRange2 = ShootingProfile,
    DesertRange3 = ShootingProfile,
    GunfightA = ShootingProfile,
    GunfightB = ShootingProfile,
    GunfightJoin = ShootingProfile,
    GunfightJoinB = ShootingProfile,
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
    Cart = {Clip("Kneeling Inspecting", 4.94), LoopFirstForPlayer = true},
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
-- 리타깃 사본 중 다리가 펴진 채 저장된 앉기 클립(허벅지가 아래에서 약 18°, 정상 앉기는 약 96°)은
-- 골반 높이(0.515)가 같은 정상 앉기 클립으로 바꿔 재생합니다. 의자 높이 보정(SeatPelvis)은 그대로 맞습니다.
-- 기본 대기 idle.masset은 머리를 최대 159° 돌리며 두리번거리므로, 발 높이가 같고 머리 회전이 3° 이내인 idle (2)로 바꿉니다.
-- 경로 재탐색·통로 대기·줄 서기·대화 대기처럼 멈춰 있는 모든 대기가 이 함수를 거칩니다.
-- 이 표를 지우면 의자 앉기가 서서 숙인 자세로, 멈춘 NPC가 두리번거리는 동작으로 돌아갑니다.
local BrokenSeatClips = {
    ["Animations/Mixamo/Sitting Idle.masset"] = "Animations/Mixamo/Sitting Talking.masset",
    ["Animations/Mixamo/Cards.masset"] = "Animations/Mixamo/Sitting Talking.masset",
    ["Animations/ActionAdventure/idle.masset"] = "Animations/ActionAdventure/idle (2).masset",
}

-- 플레이어 시작 모델은 이 중에서 무작위로 고릅니다.
Town.PlayerModels = {"Ch02_nonPBR", "Ch08_nonPBR", "Ch17_nonPBR", "Ch31_nonPBR", "Ch38_nonPBR"}

-- These residents have model-specific copies for a subset of animations.
local ExtraResidentModels = {Ch08_nonPBR = true, Ch17_nonPBR = true, Ch20_nonPBR = true}
local ExtraResidentClips = {
    ["Animations/ActionAdventure/idle (2).masset"] = "ActionAdventure/idle (2).masset",
    ["Animations/ActionAdventure/hard landing.masset"] = "ActionAdventure/hard landing.masset",
    ["Animations/ActionAdventure/cover to stand.masset"] = "ActionAdventure/cover to stand.masset",
    ["Animations/Mixamo/Angry Gesture.masset"] = "Mixamo/Angry Gesture.masset",
}
local ExtraResidentSpeechClips = {
    ["ActionAdventure/idle"] = true,
    ["Mixamo/Clapping"] = true,
    ["Mixamo/Arm Gesture"] = true,
}

local function ResidentModel(Entry)
    return Entry and Entry.Model or (Entry and Entry.Kind == "Player" and "Ch38_nonPBR" or "Ch02_nonPBR")
end

local function ClipModel(Model)
    return AnimationCopies[Model] and Model or "Ch02_nonPBR"
end

function Town.AnimationFor(Entry, Animation)
    Animation = BrokenSeatClips[Animation] or Animation
    local Model = ResidentModel(Entry)
    if Entry and Entry.Kind == "NPC" and ExtraResidentModels[Model] then
        local Clip = ExtraResidentClips[Animation]
        if Model == "Ch17_nonPBR" and Animation == "Animations/Mixamo/Sitting Talking.masset" then
            Clip = "Mixamo/Sitting Talking.masset"
        end
        if Clip then return "Animations/WesternResidents/" .. Model .. "/" .. Clip end
    end
    local Copies = AnimationCopies[ClipModel(Model)]
    return Copies and Copies[Animation] or Animation
end
-- END TEST ANIMATION COPIES



-- Public IDs match the named Blackboard keys in StartResidentRoutine.
Town.Keys = {Destination = 1, HasDestination = 2, UseFacility = 3, ActionComplete = 4,
             EventPending = 5, Interrupted = 6, Carrying = 7, SlotReserved = 8}
Town.MinNpcInteractionDuration = 7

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
    if ShowDiagnostics then Message("마을 작업 오류 · 로그 확인: " .. Context) end
end

local function Facility(Id, Label, Kind, Duration, Animation, Public)
    local Marker = World.FindActor("WesternFacility_" .. Id)
    if not Marker then return nil end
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
    if TerraceSeats[Id] then
        local Chair = assert(World.FindActor(TerraceSeats[Id]), "Missing terrace chair: " .. Id)
        local ChairMesh = assert(Chair:GetComponentByClass("UStaticMeshComponent"))
        local _, Maximum = ChairMesh:GetWorldBounds()
        Value.SeatActor = Chair
        Value.SeatTop = assert(Maximum, "Cannot measure terrace seat").z
    end
    return Value
end

-- Root positions come from the retargeted seated clips. The pelvis sits above
-- the contact surface; adjust the actor, keeping the animation assets intact.
local SeatPelvis = {Ch02_nonPBR = 0.5455905199050903, Ch38_nonPBR = 0.5152397155761719}
-- Measured from pelvis-weighted skinned vertices over the stool footprint by
-- Scripts/MeasureWesternSeatContact.cjs, rather than a shared body-size guess.
local SeatContactDepth = {Ch02_nonPBR = 0.1074950521540613, Ch38_nonPBR = 0.1453992253112597}
-- Fixed patrons loop Sitting Talking. Its first-frame contact differs from the
-- original Sitting Idle clips used to calibrate the interactive stools.
local FixedSeatContact = {
    Ch02_nonPBR = 0.4110680042353779,
    Ch38_nonPBR = 0.3765559750243561,
    Ch17_nonPBR = 0.39902805261654994,
}
local function ApplySeatPose(Entry, Job)
    local Target = Job.Facility
    if not Target.SeatTop then return end
    local Model = ResidentModel(Entry)
    local FallbackModel = ClipModel(Model)
    local Contact = Town.FixedTerraceSeats[Target.Id] and FixedSeatContact[Model]
        or SeatPelvis[FallbackModel] - SeatContactDepth[FallbackModel]
    local Offset = Target.SeatTop - Target.Position.z - Contact
    local IdleDuration = Target.Phases[1].Duration + (Job.ExtendedPhase == 1 and Job.ExtraDuration or 0)
    local ExitDuration = Target.Phases[2].Duration
    local Weight = 1
    if Job.Elapsed > IdleDuration then
        Weight = math.max(0, 1 - (Job.Elapsed - IdleDuration) / ExitDuration)
    end
    local Pose = Entry.Actor:GetActorTransform()
    if Job.SeatBaseHeight then
        local Alpha = math.min(1, Job.SeatBlendElapsed / 0.18)
        local SeatOffset = Target.Position.z + 0.9 + Offset - Job.SeatBaseHeight
        Pose.Location = Vector.new(Pose.Location.x, Pose.Location.y, Job.SeatBaseHeight + SeatOffset * Weight * Alpha * Alpha * (3 - 2 * Alpha))
    else
        Pose.Location = Vector.new(Target.Position.x, Target.Position.y, Target.Position.z + 0.9 + Offset * Weight)
    end
    Pose.Rotation = Target.Rotation
    Entry.Actor:SetActorTransform(Pose)
    Job.SeatPoseApplied = true
end

function Town.IsWaterOpen()
    return Town.Clock < Town.WaterUntil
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
        Pose.Location = Vector.new(Pose.Location.x, Pose.Location.y, Job.SeatBaseHeight or Job.Facility.Position.z + 0.9)
        Entry.Actor:SetActorTransform(Pose)
    end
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

local FixedSpeechAudience = {
    SpeechAudience1 = true, SpeechAudience3 = true,
    SpeechAudience4 = true, SpeechAudience6 = true,
}

local PlayerCapsuleOffset = Vector.new(0, 0, 0.9)

local function CanReachSeat(Actor, Location, FacilityRef, Occupant)
    local Delta = FacilityRef.Position + PlayerCapsuleOffset - Location
    local Length = Delta:Length()
    if Length < 0.001 then return true end
    -- The seated pose can overlap its chair, so only other geometry blocks access.
    local Hit = World.Raycast(Location, Delta:Normalized(), Actor, Length)
    if not Hit.IsHit then return true end
    local HitId = Hit.Actor and Hit.Actor.UUID
    return HitId ~= nil and ((FacilityRef.SeatActor and HitId == FacilityRef.SeatActor.UUID)
        or (Occupant and HitId == Occupant.UUID))
end

-- 시설 마커 높이가 실제 바닥과 다를 수 있어(현관 높이에 놓인 마커 등), 캡슐을 마커 위에서 아래로 스윕해 실제 바닥에 세웁니다.
-- 처마·지붕 아래에서 높이 띄우면 캡슐이 구조물에 박혀 스윕이 실패하므로, 마커 높이부터 조금씩만 올려 박히지 않는 높이를 찾습니다.
-- 그래도 바닥을 못 찾으면 지형 높이(World.GroundPoint), 그것도 없으면 마커 높이를 씁니다.
local FloorProbeLifts, FloorProbeDrop = {0, 0.1, 0.25, 0.5}, 2.5
local function FloorUnder(Actor, Location, Ignored)
    if Actor.SweepLocation then
        for _, Lift in ipairs(FloorProbeLifts) do
            local Start = Location + Vector.new(0, 0, Lift)
            local Finish = Location - Vector.new(0, 0, FloorProbeDrop)
            local Hit = Actor:SweepLocation(Start, Finish, Ignored)
            if not Hit.StartPenetrating then
                if Hit.BlockingHit and Hit.Normal.z >= 0.7 then
                    return Start - Vector.new(0, 0, math.max(0, Hit.Distance - 0.01))
                end
                break
            end
        end
        local Ground = World.GroundPoint(Location)
        return Ground and Vector.new(Location.x, Location.y, Ground.z + PlayerCapsuleOffset.z) or Location
    end

    local Original = Actor:GetActorLocation()
    local Found = nil
    for _, Lift in ipairs(FloorProbeLifts) do
        Actor:SetActorLocation(Location + Vector.new(0, 0, Lift))
        local _, Hit = Actor:AddActorWorldOffset(Vector.new(0, 0, -(Lift + FloorProbeDrop)), true)
        if not Hit.StartPenetrating then
            if Hit.BlockingHit and Hit.Normal.z >= 0.7 then Found = Actor:GetActorLocation() end
            break
        end
    end
    Actor:SetActorLocation(Original)
    if Found then return Found end
    local Ground = World.GroundPoint(Location)
    if Ground then return Vector.new(Location.x, Location.y, Ground.z + PlayerCapsuleOffset.z) end
    return Location
end

local IndoorFacilities = {
    Bottle = true, Cloth = true, Wrap = true,
    BarnWestRack = true, BarnBackStock = true,
    CaveEntryCart = true, CaveJunctionTools = true, CaveWestCart = true, CaveWestTools = true,
}

local function Allowed(Entry, FacilityRef)
    if Entry.Kind == "NPC" and Town.FixedTerraceSeats[FacilityRef.Id] then
        return Entry.WesternHome == FacilityRef.Id
    end
    if Entry.Kind == "NPC" and IndoorFacilities[FacilityRef.Id] then return false end
    if Entry.Kind == "NPC" and FacilityRef.Kind == "BarnStock" then
        return Entry.WesternHome == "BarnStorekeeper"
    end
    if Entry.Kind == "Player" and FacilityRef.Kind == "SpeechAudience" then
        return not FixedSpeechAudience[FacilityRef.Id]
    end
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
    local Occupant = Target.User or (Target.Yield and Target.Yield.Owner)
    local Ignored = Occupant and Occupant.Kind == "NPC" and Occupant.Actor:IsValid() and Occupant.Actor or nil
    if Target.SeatTop then
        if not CanReachSeat(Actor, Location, Target, Ignored) then return false end
        if Ignored or not Actor.SweepLocation then return true end
        local Destination = FloorUnder(Actor, Target.Position + PlayerCapsuleOffset, Target.SeatActor)
        return not Actor:SweepLocation(Location, Destination, Target.SeatActor).BlockingHit
    end
    if not Actor.SweepLocation then return true end
    local Destination = FloorUnder(Actor, Target.Position + PlayerCapsuleOffset, Ignored)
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

local function SetInteractionDuration(Entry, Job)
    local Target = Job.Facility
    local Duration = Target.Duration
    Job.Duration = Duration
    if Entry.Kind ~= "NPC" or Duration >= Town.MinNpcInteractionDuration
        or Target.Kind == "Pass" or Target.Kind == "Queue"
        or Target.Kind == "Shooting" or Target.Kind == "Gunfight"
        or Entry.WesternRecovery == Target
        or (Entry.WesternSocialRoute and Entry.WesternSocialRoute[1] == Target) then return end

    local Phases = Target.Phases
    if Phases then
        for Index = #Phases, 1, -1 do
            if Phases[Index].Loop then
                Job.ExtendedPhase = Index
                Job.ExtraDuration = Town.MinNpcInteractionDuration - Duration
                break
            end
        end
        if not Job.ExtendedPhase then
            -- Repeat a short sequence in full so its last gesture can finish.
            Job.Duration = Duration * math.ceil(Town.MinNpcInteractionDuration / Duration)
            Job.RepeatPhases = true
            return
        end
    end
    Job.Duration = Town.MinNpcInteractionDuration
end

function Town.Reserve(Entry, Target, PlayerRequested)
    if Target and not Allowed(Entry, Target) then return false, "NotAllowed" end
    Town.FacilityStatus(Target)
    if Town.Social and not Entry.WesternRoamer then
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
    local Job = {Facility = Target, Owner = Entry, Elapsed = 0, Started = false, Yield = Target.Yield}
    SetInteractionDuration(Entry, Job)
    Job.LeaseUntil = Town.Clock + math.max(10, TravelTime + Job.Duration + 8)
    Town.Jobs[Entry.Id] = Job
    if Town.Social then Town.Social.OnReserved(Entry, Job) end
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
    local Model = ResidentModel(Entry)
    if Entry.Kind == "NPC" and ExtraResidentModels[Model] and ExtraResidentSpeechClips[Clip] then
        return "Animations/WesternResidents/" .. Model .. "/Speech/" .. Clip .. ".masset"
    end
    return "TestScenes/WesternInteractionTest/SpeechAnimationsV1/" .. ClipModel(Model) .. "/" .. Clip .. ".masset"
end

function Town.SpeechFacing(FacilityRef)
    local X, Y = 0, 0
    if FacilityRef.Kind == "Shooting" or FacilityRef.Kind == "Gunfight" then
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
    -- The speech clips face mesh-local +Y. The meshes' -90 degree yaw makes
    -- the actors face +X, the same direction as their marker arrows.
    return Quat.new(Vector.new(0, 0, 1), math.atan2(DeltaY, DeltaX))
end

local SpeechReactionDelay = {
    SpeechAudience1 = 0.25, SpeechAudience2 = 0.45, SpeechAudience3 = 0.60,
    SpeechAudience4 = 0.75, SpeechAudience5 = 0.35, SpeechAudience6 = 0.55,
    SpeechAudience7 = 0.30, SpeechAudience8 = 0.50, SpeechAudience9 = 0.65,
    SpeechAudience10 = 0.40, SpeechAudience11 = 0.70, SpeechAudience12 = 0.80,
    SpeechAudience13 = 0.48, SpeechAudience14 = 0.28, SpeechAudience15 = 0.58,
    SpeechAudience16 = 0.78,
}

local SpeakerClips = {"Mixamo/Talking", "Mixamo/Arm Gesture", "Mixamo/Pointing Gesture"}
local AudienceClips = {"Mixamo/Clapping", "Mixamo/Arm Gesture"}
local AudiencePhaseDuration = 6

local function SpeechAnimation(Entry, Job)
    local Speaker = Town.Facilities.SpeechPodium.User
    local Speaking = Speaker and Speaker.Actor:IsValid() and not Shared.Game.IsDown(Speaker)
        and Town.Jobs[Speaker.Id] and Town.Jobs[Speaker.Id].Started and Town.SpeechStartedAt
    if not Speaking then
        return SpeechClip(Entry, "ActionAdventure/idle"), true, 0
    end
    local Delay = SpeechReactionDelay[Job.Facility.Id] or 0
    local Elapsed = math.max(0, Town.Clock - Town.SpeechStartedAt - Delay)
    if Job.Facility.Kind == "SpeechAudience" then
        local Phase = math.floor(Elapsed / AudiencePhaseDuration)
        return SpeechClip(Entry, AudienceClips[Phase % #AudienceClips + 1]), true, Phase + 1
    end
    local Within = Elapsed % 24
    local Phase = Within < 12 and 1 or (Within < 18 and 2 or 3)
    return SpeechClip(Entry, SpeakerClips[Phase]),
        true, math.floor(Elapsed / 24) * 3 + Phase
end

function Town.JobAnimation(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job then return nil end
    local Facility = Job.Facility
    local Kind = Facility.Kind
    if Kind == "SpeechSpeaker" or Kind == "SpeechAudience" then
        return SpeechAnimation(Entry, Job)
    end
    if Town.Social and Job.Social then return Town.Social.Animation(Entry, Job) end
    local Elapsed = Job.Elapsed
    if Kind == "Talk" and not (Town.Pair and Town.Pair.TalkStart) then
        return Town.AnimationFor(Entry, Idle), true
    end
    local Phases = Facility.Phases
    if Phases then
        if Entry.Kind == "Player" and Phases.LoopFirstForPlayer then
            return Town.AnimationFor(Entry, Phases[1].Animation), true
        end
        local Cycle = Job.Cycle or 0
        if Job.RepeatPhases and not Job.Finishing then
            Cycle = math.floor(Elapsed / Facility.Duration)
            Elapsed = Elapsed % Facility.Duration
        end
        for Index, Phase in ipairs(Phases) do
            local Duration = Phase.Duration + (Index == Job.ExtendedPhase and Job.ExtraDuration or 0)
            if Elapsed < Duration or Index == #Phases then
                local PlaybackPhase = Cycle * #Phases + Index
                return Town.AnimationFor(Entry, Phase.Animation), Phase.Loop, PlaybackPhase
            end
            Elapsed = Elapsed - Duration
        end
    end
    if Entry.Kind == "Player" and not Facility.SeatTop and Kind ~= "Rest"
        and Kind ~= "Shooting" and Kind ~= "Gunfight" then
        return Town.AnimationFor(Entry, InteractionLoop), true
    end
    return Town.AnimationFor(Entry, Facility.Animation), true
end

function Town.Start(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Allowed(Entry, Job.Facility) then return nil end
    if Job.Started then return Town.JobAnimation(Entry) end
    local Location = Entry.Actor:GetActorLocation()
    if Entry.Kind == "Player" then
        if not Job.Approach or not Job.Approach.Reached then return nil end
    elseif Distance(Location, Job.Facility.Position) > 1.8 then
        return nil
    end

    local PoseValue = Entry.Actor:GetActorTransform()
    -- 의자는 ApplySeatPose가 마커 높이 기준으로 맞추므로 그대로 둡니다.
    if Entry.Kind ~= "Player" then
        local Destination = Job.Facility.Position + PlayerCapsuleOffset
        PoseValue.Location = Job.Facility.SeatTop and Destination or FloorUnder(Entry.Actor, Destination)
    elseif Job.Facility.SeatTop then
        Job.SeatBaseHeight, Job.SeatBlendElapsed = Location.z, 0
    end

    Job.Started, Job.Elapsed = true, 0
    if Job.Facility.Id == "Queue1" and Entry.WesternEvent == "Water" then
        Entry.WesternQueueAtFront = true
    end
    Job.LeaseUntil = Town.Clock + Job.Duration + 8
    -- Navigation arrival and E range are wider than the animation contact point.
    -- Align feet to the authored station before playing a contact animation.
    if Entry.Kind ~= "Player" then
        PoseValue.Rotation = Town.SpeechFacing(Job.Facility) or PoseValue.Rotation
        Entry.Actor:SetActorTransform(PoseValue)
    end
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
    local Delay = FacilityId == "GunfightB" and FacilityRef.Duration * 0.5 or 0
    local Job = Town.Jobs[Entry.Id]
    if not Job then
        if not Town.Reserve(Entry, FacilityRef) then return nil end
        local Started = Town.Start(Entry)
        Job = Town.Jobs[Entry.Id]
        if Started and Delay > 0 then
            Job.Elapsed = -Delay
            return Town.AnimationFor(Entry, Idle), true, 0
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
    if Job.GunfightPaused then
        Job.Elapsed = -Delay
        Job.GunfightPaused = false
        if Delay == 0 then return Town.JobAnimation(Entry) end
    end
    Town.Advance(Entry, DeltaTime)
    if Job.Elapsed < 0 then return Town.AnimationFor(Entry, Idle), true, 0 end
    return Town.JobAnimation(Entry)
end

function Town.UpdateFixedSpeechResident(Entry, FacilityId, DeltaTime)
    local FacilityRef = Town.Facilities[FacilityId]
    -- Fixed speech residents have no movement component or patrol routine.
    local Pose = Entry.Actor:GetActorTransform()
    Pose.Location = FacilityRef.Position + Vector.new(0, 0, 0.9)
    Pose.Rotation = Town.SpeechFacing(FacilityRef)
    Entry.Actor:SetActorTransform(Pose)
    if not Town.Jobs[Entry.Id] then
        if not Town.Reserve(Entry, FacilityRef) then return nil end
        return Town.Start(Entry)
    end
    Town.Advance(Entry, DeltaTime)
    return Town.JobAnimation(Entry)
end

function Town.UpdateFixedSeatedResident(Entry, FacilityId)
    local Seat = Town.Facilities[FacilityId]
    if not Seat then return nil end
    local Job = Town.Jobs[Entry.Id]
    if not Job then
        if not Town.Reserve(Entry, Seat) then return nil end
        return Town.Start(Entry)
    end
    Job.LeaseUntil = Town.Clock + 8
    ApplySeatPose(Entry, Job)
    return Town.JobAnimation(Entry)
end

local function Complete(Entry, Job)
    local Id = Job.Facility.Id
    if Id == "Notice" then
        Entry.WesternNotice = Town.NoticeVersion
        if Entry.WesternEvent == "Notice" then
            Entry.WesternNext = Entry.WesternHome == "Sheriff" and "Lantern" or "Awning"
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
        if Entry.Kind == "Player" then
            local Pose = Entry.Actor:GetActorTransform()
            Pose.Rotation = Town.SpeechFacing(Job.Facility)
            Entry.Actor:SetActorTransform(Pose)
        end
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
        if Job.Elapsed >= Job.Duration then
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
    Job.Elapsed = Job.Elapsed + DeltaTime
    if Job.Facility.SeatTop then
        local IdleDuration = Job.Facility.Phases[1].Duration
        if Entry.Kind == "Player" and not Job.Finishing and Job.Elapsed >= IdleDuration then
            -- Players stay seated until E requests standing up.
            Job.Elapsed = IdleDuration / 2
        end
        Job.LeaseUntil = Town.Clock + Job.Duration + 8
        if Job.SeatBlendElapsed then Job.SeatBlendElapsed = Job.SeatBlendElapsed + DeltaTime end
        ApplySeatPose(Entry, Job)
    end
    if Entry.Kind == "Player" and not Job.Finishing and not Job.Facility.SeatTop then
        local Duration = Job.Facility.Duration
        if Job.Elapsed >= Duration then
            Job.Cycle = (Job.Cycle or 0) + math.floor(Job.Elapsed / Duration)
            Job.Elapsed = Job.Elapsed % Duration
        end
        Job.LeaseUntil = Town.Clock + Duration + 8
        return false
    end
    if Job.Elapsed >= Job.Duration then return Complete(Entry, Job) end
    return false
end

-- Keep the seat reserved while getting up. Hits still release it immediately.
function Town.Cancel(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or Job.Finishing then return end
    local Phases = Job.Facility.Phases
    if Job.Started and not Job.Social and Phases and #Phases >= 2
        and Phases[#Phases].Animation:find("Sit To Stand", 1, true) then
        Job.Elapsed = math.max(Job.Elapsed, Job.Duration - Phases[#Phases].Duration)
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
        BarnStorekeeper = {"BarnPorchCrate", "BarnEastRack"},
        EastStoreKeeper = {"EastStoreFrontBench", "EastStoreFrontCart", "EastStoreFrontPot", "EastStoreEndPost"},
        SaloonPlazaWarden = {"SaloonPlazaNotice", "SaloonPlazaLantern", "MainStreetNoticeWall"},
        SouthAlleyKeeper = {"SouthBarrelRack", "SouthYardStand", "SouthStreetCart", "SouthPorchCrate", "SouthRoadWoodrack"},
        LakeKeeper = {"LakeWaterFetch", "LakeWashFace", "LakeShoreRest"},
        MainStreetClerk = {"MainStreetStoreCrate", "MainStreetSackStack", "MainStreetNoticeWall"},
        MainStreetCaretaker = {"MainStreetLantern", "MainStreetYardCart", "MainStreetStoreCrate"},
        WaterTowerKeeper = {"WaterTowerCheck", "MainRoadCart", "PorchBarrelCheck"},
        MainRoadPorter = {"AwningCargoCheck", "CornerBarrelCheck", "MainRoadCart"},
        CaveJunctionMiner = {"RailTunnelWatch", "RailTrackCheck", "RailSideCrate"},
        CaveWestMiner = {"RailOreSort", "MineCart", "MineRest"},
        MidtownHandyman = {"MidtownBootShop", "EastCarpentrySaw", "EastWagonCheck"},
        OutskirtsCaravaner = {"NorthWoodyardAxe", "NorthWestPotatoSacks", "MidtownBootShop"},
        EastMarketVendor = {"EastAwningRope", "EastMarketFlour", "EastMarketCart"},
        EastOutskirtsKeeper = {"EastPlazaHarrow", "EastPlazaPot", "EastWindmillPump"},
        ChurchCaretaker = {"ChurchBellPull", "ChurchNorthCandle", "ChurchSouthCandle"},
        GallowsWarden = {"GuillotineWestCheck", "GuillotineEastCheck", "ChurchNorthCandle"},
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
        local Target = Town.Facilities[Id]
        if Target and Allowed(Entry, Target) then Available[#Available + 1] = Target end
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
        if Road then
            local Loc = Road:GetActorLocation()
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

local RandomPickDistance = 8 -- m, 무작위 시설 추첨에서 가중치가 1/e로 줄어드는 거리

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
    local Destinations = {}
    for _, Job in pairs(Town.Jobs) do
        if Job.Owner ~= Entry and Job.Owner.Kind == "NPC" then
            Destinations[#Destinations + 1] = Job.Facility.Position
        end
    end
    local SpreadRadius = 12
    local Location = Entry.Actor:GetActorLocation()
    local Weights, Total = {}, 0
    for Index, Target in ipairs(Pool) do
        local Nearby = 0
        for _, Position in ipairs(Destinations) do
            if Distance(Target.Position, Position) < SpreadRadius then Nearby = Nearby + 1 end
        end
        -- Prefer nearby jobs while still giving quieter destinations a bonus.
        Weights[Index] = math.exp(-Distance(Location, Target.Position) / RandomPickDistance) / (1 + Nearby)
        Total = Total + Weights[Index]
    end
    if Total <= 0 then return Pool[math.random(#Pool)] end
    local Pick = math.random() * Total
    for Index, Weight in ipairs(Weights) do
        Pick = Pick - Weight
        if Pick <= 0 then return Pool[Index] end
    end
    return Pool[#Pool]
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
            Job.LeaseUntil = Town.Clock + math.max(15, RouteDist / 1.55 + Job.Duration + 12)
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

local function ApproachPlayerFacility(Entry, Job, DeltaTime)
    if Job.Yield and Job.Yield.Owner.Actor:IsValid() then
        if Job.Yield.Waiting then return nil, nil, nil, 0 end
        if not Job.Yield.Cleared then
            Town.Release(Entry)
            Message("시설 자리가 아직 비어 있지 않습니다")
            return nil, nil, nil, 0
        end
    end

    local FacilityRef = Job.Facility
    if not Job.Approach then
        local Destination = FacilityRef.Position + PlayerCapsuleOffset
        if not Job.Finishing then Destination = FloorUnder(Entry.Actor, Destination, FacilityRef.SeatActor) end
        local Forward = Town.SpeechFacing(FacilityRef):RotateVector(Vector.new(1, 0, 0))
        Job.Approach = {Location = Destination, Yaw = math.atan2(Forward.y, Forward.x), Ignored = FacilityRef.SeatActor}
    end
    local Speed, Arrived = Shared.Game.StepFacilityApproach(Entry.Actor, Job.Approach, DeltaTime)
    if not Speed then
        if Entry.WesternRecovery == FacilityRef then Entry.WesternRecovery = nil end
        Town.Release(Entry)
        Message("시설 자리까지 이동할 수 없습니다")
        return nil, nil, nil, 0
    end
    if not Arrived then return nil, nil, nil, Speed end

    Job.Approach.Reached = true
    local Animation, Loop, Phase = Town.Start(Entry)
    if not Animation then Town.Release(Entry) end
    return Animation, Loop, Phase, 0
end

-- Called by the existing player controller so interaction and locomotion share input.
function Town.PlayerTick(Entry, DeltaTime, BlockInput, Pressed)
    if Pressed == nil then Pressed = Input.WasPressed(Key.E) end
    Entry.WesternInputBlocked = BlockInput
    local Job = Town.Jobs[Entry.Id]
    if Shared.Game.IsDown(Entry) then
        Town.Release(Entry)
        Entry.WesternRecovery = nil
        return nil
    end
    if Job and not Job.Started then
        if BlockInput or Pressed then
            if Entry.WesternRecovery == Job.Facility then Entry.WesternRecovery = nil end
            Town.Release(Entry)
            return nil, nil, nil, 0
        end
        return ApproachPlayerFacility(Entry, Job, DeltaTime)
    end
    if Job then
        if not BlockInput and Pressed then
            Town.Cancel(Entry)
            Job = Town.Jobs[Entry.Id]
        end
    end
    if Job then
        local Finished = Town.Advance(Entry, DeltaTime)
        if Finished == nil or Finished then Town.Release(Entry) return nil end
        return Town.JobAnimation(Entry)
    end

    if Entry.WesternRecovery and not BlockInput and Town.Reserve(Entry, Entry.WesternRecovery) then
        Job = Town.Jobs[Entry.Id]
        Job.Finishing = true
        return ApproachPlayerFacility(Entry, Job, DeltaTime)
    end
    if not BlockInput and Pressed then
        local Target = Town.PlayerTarget(Entry)
        if Target and Town.Reserve(Entry, Target, true) then
            return ApproachPlayerFacility(Entry, Town.Jobs[Entry.Id], DeltaTime)
        end
    end
end

function Town.SafePlayerTick(Entry, DeltaTime, BlockInput, Pressed)
    local Success, Animation, Loop, Phase, Speed = pcall(Town.PlayerTick, Entry, DeltaTime, BlockInput, Pressed)
    if Success then return Animation, Loop, Phase, Speed end
    Town.FailEntry(Entry, "플레이어 상호작용", Animation)
    return nil
end

function Town.NetworkPlayerTick(Entry, DeltaTime, Pressed)
    return Town.SafePlayerTick(Entry, DeltaTime, false, Pressed)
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
    if not FoundFacility then return false, "씬에 시설이 없습니다", true end
    local PlayerSpawn = World.FindActor("WesternSpawn_Player")
    if not PlayerSpawn then
        return false, "씬에 배치 액터가 없습니다: WesternSpawn_Player", true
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
    Town.StartupPhase = "플레이어 시작 위치 확인"
    local Placement = assert(World.FindActor("WesternSpawn_Player")):GetActorTransform()
    Placement.Location = Placement.Location + PlayerCapsuleOffset
    Placement.Scale = Vector.new(1, 1, 1)
    Town.PlayerPose = Placement
    -- 맵에 저장된 Player 액터도 이 값으로 메시를 바꿉니다(WesternPlayerController BeginPlay).
    Town.PlayerModel = Town.PlayerModels[math.random(#Town.PlayerModels)]
    Town.StartupPhase = "도로 경로 계산"
    Town.BuildRoadGraph()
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
        assert(World.SpawnScriptCharacter("Player", Town.PlayerModel,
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
    if ShowDiagnostics then
        pcall(UI.SetText, "WesternStatus", Text,
            {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
                X = 24, Y = 125, Width = 1200, Height = 100, Size = 18})
    end
end

function BeginPlay()
    Shared.Western = Town
    assert(World.SpawnScriptActor("Western Shooting Behaviors", "Scripts/WesternShooting.lua"))
    assert(World.SpawnScriptActor("Western Social Behaviors", "Scripts/WesternSocial.lua"))
    if NetMode ~= "DedicatedServer" and World.EnsureHUD then assert(World.EnsureHUD(), "Cannot create the western HUD") end
    assert(World.SpawnScriptActor("Western Game Mode", "Scripts/GameMode.lua"))
    if NetworkClient then
        assert(World.SpawnScriptActor("Network Player Controller", "Scripts/PlayerController.lua"))
        return
    end
    if NetworkServer then
        local Marker = assert(World.FindActor("WesternSpawn_Player"))
        local Starts = {}
        for Index, Point in ipairs(ServerSpawnGroundPoints) do
            local Start = Marker:GetActorTransform()
            Start.Location = Vector.new(Point[1], Point[2], Point[3] + 0.03) + PlayerCapsuleOffset
            Starts[Index] = Start
        end
        assert(World.SetServerSpawnPoints(Starts), "Cannot set outdoor western player starts")
        return
    end
    Shared.Config.PlayerRole, Shared.Config.BotHiders = "Hider", 0
    Shared.Config.WesternPractice = true
    Shared.Config.WesternIntroCinematic = true
end

local function UpdateTown(DeltaTime)
    if NetworkClient then return end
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
        Message("서부 마을 준비 완료")
    end
    -- NPC initialization depends on facilities and navigation, independently of
    -- player/camera initialization. A player error must not strand all residents.
    if not NetworkServer and not PlayerAttempted then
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
    if Shared.Round.State ~= "Playing" then
        UI.SetVisible("WesternPrompt", false)
        return
    end
    Town.Clock = Town.Clock + DeltaTime
    ExpireReservations()
    if NetworkServer then return end
    local Player = World.FindActor("Player")
    local Entry = Player and Shared.Game.Find(Player)
    local StartupFailure = ShowDiagnostics and Town.StartupFailure
    local Text = StartupFailure or (Town.Clock < Town.MessageUntil and Town.Message or "")
    UI.SetText("WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = StartupFailure and 100 or 40, Size = 20})
    local Job = Entry and Town.Jobs[Entry.Id]
    local Prompt = Job and not Job.Started and "E 이동 취소" or (Town.PlayerTarget(Entry) and "상호작용" or "")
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
