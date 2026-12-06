-- Loaded by UWorld only for this scene, after the PIE world has been created.
-- Facilities and scenery are authored in the map, never recreated or repositioned here.
local Town = {Facilities = {}, Residents = {}, Jobs = {}, Clock = 0, WaterUntil = 0,
              NoticeVersion = 0, ShiftVersion = 0, Round = 0, Message = "", MessageUntil = 0}
local Idle = "Animations/ActionAdventure/idle.masset"
local Inspect = "Animations/Mixamo/Inspecting.masset"
local Pick = "Animations/Mixamo/Picking Up Object.masset"
local Ready = false
local PlayerAttempted = false
local PlacementRetry = 0
local Homes = {"Water", "Neighbour", "Warehouse", "Saloon", "Shop", "Sheriff"}
Town.ResidentHomes, Town.ResidentIndices = {}, {}
for Index, Home in ipairs(Homes) do
    local Name = "NPC_Western_" .. Index
    Town.ResidentHomes[Name], Town.ResidentIndices[Name] = Home, Index
end
local Definitions = {
    {"Bucket", "빈 양동이 들기", "Bucket", 0.7, Pick},
    {"Fill1", "물통 채우기", "Fill", 3, "Animations/Mixamo/Drinking Fountain.masset"},
    {"Queue1", "급수 줄 합류", "Queue", 0.2, Idle},
    {"Queue2", "급수 줄 합류", "Queue", 0.2, Idle},
    {"Pour", "물통에 물 붓기", "Pour", 2, "Animations/Farming/watering.masset"},
    {"ReturnBucket", "양동이 반납", "Return", 0.7, Pick},
    {"Delivery", "배달 제출 · E 2초", "Delivery", 2, Pick, false, true},
    {"Rest", "광장 벤치에서 쉬기", "Rest", 4, "Animations/Mixamo/Sitting Idle.masset", true},
    {"Supply", "배달 상자 집기 · E 1초", "Supply", 1, Pick, false, true},
    {"ReturnCrate", "빈 상자 반납", "ReturnCrate", 0.7, Pick},
    {"CrateInspect", "상자 검수", "Inspect", 3},
    {"Cart", "광차 바퀴 점검", "Inspect", 3, "Animations/Mixamo/Kneeling Inspecting.masset"},
    {"Drink", "살롱에서 마시기", "Drink", 4, "Animations/Mixamo/Drinking.masset"},
    {"SaloonRest", "포치에서 쉬기", "Rest", 4, "Animations/Mixamo/Sitting Idle.masset", true},
    {"Bottle", "병 들어 살펴보기", "BottleInspect", 3},
    {"Sack", "자루 정리", "Inspect", 3, Pick},
    {"Notice", "급수 공지 읽기", "Notice", 3, Inspect, true},
    {"Lantern", "등불 점검", "Inspect", 3},
}

-- Public IDs match the named Blackboard keys in StartResidentRoutine.
Town.Keys = {Destination = 1, HasDestination = 2, UseFacility = 3, ActionComplete = 4,
             EventPending = 5, Interrupted = 6, Carrying = 7, SlotReserved = 8}

local function Distance(A, B)
    return Vector.new(A.x - B.x, A.y - B.y, 0):Length()
end

local function Message(Text)
    Town.Message, Town.MessageUntil = Text, Town.Clock + 5
end

local function Facility(Id, Label, Kind, Duration, Animation, Public, Hold)
    local Marker = assert(World.FindActor("WesternFacility_" .. Id))
    local Placement = Marker:GetActorTransform()
    local Value = {Id = Id, Label = Label, Kind = Kind, Actor = Marker,
        Position = Vector.new(Placement.Location.x, Placement.Location.y, Placement.Location.z),
        Rotation = Placement.Rotation:Normalized(),
        Duration = Duration, Animation = Animation or Inspect, Public = Public, Hold = Hold}
    Town.Facilities[Id] = Value
    return Value
end

function Town.IsWaterOpen()
    return Town.Clock < Town.WaterUntil
end

function Town.Release(Entry)
    local Job = Town.Jobs[Entry.Id]
    if Job and Job.Facility.User == Entry then Job.Facility.User = nil end
    Town.Jobs[Entry.Id] = nil
    Shared.Game.SetAction(Entry, nil)
    if Entry.WesternCargo and Entry.WesternCargo.Temporary then Town.DropCargo(Entry) end
end

function Town.DropCargo(Entry)
    if Entry.WesternCargo and Entry.WesternCargo.Actor:IsValid() then
        World.DestroyActor(Entry.WesternCargo.Actor)
    end
    Entry.WesternCargo = nil
end

local function Carry(Entry, Kind)
    Town.DropCargo(Entry)
    local Source = assert(Town.CargoSources[Kind])
    local Placement = Source:GetActorTransform()
    local MeshPath = assert(Source:GetStaticMeshPath())
    local ActorRef = assert(World.SpawnStaticMesh("Western_Cargo_" .. Entry.Id,
        MeshPath, Placement, false), "Cannot spawn carried western prop")
    Entry.WesternCargo = {Kind = Kind, Actor = ActorRef, Full = false,
        MeshPath = MeshPath, Scale = Placement.Scale}
    Town.UpdateCargo(Entry)
end

function Town.UpdateCargo(Entry)
    local Cargo = Entry.WesternCargo
    if not Cargo then return end
    if not Entry.Actor:IsValid() or Shared.Game.IsDown(Entry) then Town.DropCargo(Entry) return end
    local Mesh = Entry.Actor:GetComponentByClass("USkeletalMeshComponent")
    local Hand = Mesh and Mesh:GetBoneWorldTransform("mixamorig:RightHand")
    local Transform = Entry.Actor:GetActorTransform()
    Transform.Scale = Cargo.Scale
    if Hand and Cargo.Kind ~= "Crate" then
        Transform.Location = Hand.Location + Vector.new(0, 0, Cargo.Kind == "Bucket" and -0.22 or 0)
    else
        Transform.Location = Transform.Location + Transform.Rotation:RotateVector(Vector.new(0.45, 0, -0.3))
    end
    Cargo.Actor:SetActorTransform(World.MeshBottomTransform(Cargo.MeshPath, Transform))
end

local function Allowed(Entry, FacilityRef)
    local Cargo = Entry.WesternCargo
    if Entry.Role == "Hunter" and not FacilityRef.Public then return false end
    if FacilityRef.Kind == "Bucket" or FacilityRef.Kind == "Supply" then return Cargo == nil end
    if FacilityRef.Kind == "Fill" then return Cargo and Cargo.Kind == "Bucket" and not Cargo.Full end
    if FacilityRef.Kind == "Queue" then return Cargo and Cargo.Kind == "Bucket" and not Cargo.Full end
    if FacilityRef.Kind == "BottleInspect" then return not Cargo or Cargo.Temporary end
    if FacilityRef.Kind == "Pour" then return Cargo and Cargo.Kind == "Bucket" and Cargo.Full end
    if FacilityRef.Kind == "Return" then return Cargo and Cargo.Kind == "Bucket" end
    if FacilityRef.Kind == "Delivery" then return Cargo and Cargo.Kind == "Crate" and Town.IsWaterOpen() end
    if FacilityRef.Kind == "ReturnCrate" then return Cargo and Cargo.Kind == "Crate" end
    return Cargo == nil
end

function Town.Nearest(Entry)
    local Best, Range = nil, 1.7
    local Location = Entry.Actor:GetActorLocation()
    for _, Value in pairs(Town.Facilities) do
        local D = Distance(Value.Position, Location)
        local HeightDifference = math.abs(Location.z - 0.9 - Value.Position.z)
        if D < Range and HeightDifference < 0.6 and Allowed(Entry, Value) then
            Best, Range = Value, D
        end
    end
    return Best
end

function Town.Reserve(Entry, Target)
    if not Target or not Allowed(Entry, Target) then return false end
    if Target.User and Target.User ~= Entry then return false end
    Town.Release(Entry)
    Target.User = Entry
    Town.Jobs[Entry.Id] = {Facility = Target, Elapsed = 0, Started = false}
    return true
end

function Town.Start(Entry)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Allowed(Entry, Job.Facility)
        or Distance(Entry.Actor:GetActorLocation(), Job.Facility.Position) > 1.8 then return nil end
    Job.Started, Job.Elapsed = true, 0
    if Job.Facility.Kind == "BottleInspect" then
        Carry(Entry, "Bottle")
        Entry.WesternCargo.Temporary = true
    end
    local PoseValue = Entry.Actor:GetActorTransform()
    PoseValue.Location = Vector.new(Job.Facility.Position.x, Job.Facility.Position.y,
        Job.Facility.Position.z + 0.9)
    PoseValue.Rotation = Job.Facility.Rotation or PoseValue.Rotation
    Entry.Actor:SetActorTransform(PoseValue)
    Shared.Game.SetAction(Entry, "WesternInteraction")
    return Job.Facility.Animation
end

local function Complete(Entry, Job)
    local Kind = Job.Facility.Kind
    if Kind == "Bucket" then Carry(Entry, "Bucket")
    elseif Kind == "Supply" then Carry(Entry, "Crate")
    elseif Kind == "Fill" then Entry.WesternCargo.Full = true
    elseif Kind == "Pour" then Entry.WesternCargo.Full, Entry.WesternCargo.Poured = false, true
    elseif Kind == "Return" or Kind == "ReturnCrate" then Town.DropCargo(Entry)
    elseif Kind == "Delivery" then
        if not Town.IsWaterOpen() then return false end
        Town.DropCargo(Entry)
        if Entry.Kind == "Player" and not Entry.WesternRewarded then
            Entry.Score = Entry.Score + 25
            Entry.WesternRewarded = true
            Message("배달 완료 +25점")
        end
    elseif Kind == "Notice" then Entry.WesternNotice = Town.NoticeVersion end
    Job.Completed = true
    return true
end

function Town.Advance(Entry, DeltaTime)
    local Job = Town.Jobs[Entry.Id]
    if not Job or not Job.Started or Job.Completed then return Job and Job.Completed end
    if Shared.Game.IsDown(Entry) or Distance(Entry.Actor:GetActorLocation(), Job.Facility.Position) > 1.8
        or not Allowed(Entry, Job.Facility) then return nil end
    if Job.Facility.Kind == "Queue" and Town.Facilities.Fill1.User then return false end
    Job.Elapsed = Job.Elapsed + DeltaTime
    if Job.Elapsed >= Job.Facility.Duration then return Complete(Entry, Job) end
    return false
end

function Town.Choose(Entry, Home, Step)
    local Cargo = Entry.WesternCargo
    if Cargo then
        if Cargo.Kind == "Crate" then return Town.Facilities[Town.IsWaterOpen() and "Delivery" or "ReturnCrate"] end
        if Cargo.Full then return Town.Facilities.Pour end
        if Cargo.Poured then return Town.Facilities.ReturnBucket end
        if not Town.Facilities.Fill1.User then return Town.Facilities.Fill1 end
        return Town.Facilities[Town.Facilities.Queue1.User and "Queue2" or "Queue1"]
    end
    if Entry.WesternEvent == "Notice" then return Town.Facilities.Notice end
    if Entry.WesternEvent == "Water" then return Town.Facilities.Bucket end
    if Entry.WesternEvent == "Shift" then return Town.Facilities.Supply end
    local Routes = {
        Water = {"Bucket", "Rest", "Notice"},
        Neighbour = {"Rest", "Notice", "Bottle"},
        Warehouse = {"Supply", "Cart", "CrateInspect"},
        Saloon = {"Drink", "SaloonRest", "Bottle"},
        Shop = {"Bottle", "Sack", "CrateInspect"},
        Sheriff = {"Notice", "Rest", "Lantern"}
    }
    local Route = Routes[Home]
    return Town.Facilities[Route[(Step - 1) % #Route + 1]]
end

local function Event(Kind)
    if Kind == "Water" then
        Town.WaterUntil = Town.Clock + 20
        Message("급수 접수 시작 · 20초 동안 배달 가능")
    elseif Kind == "Notice" then
        Town.NoticeVersion = Town.NoticeVersion + 1
        Message("새 급수 공지가 게시되었습니다")
    elseif Kind == "Shift" then
        Town.ShiftVersion = Town.ShiftVersion + 1
        Message("창고 하역 교대")
    end
    for Index, Entry in ipairs(Town.Residents) do
        local React = Kind == "Water" and (Index <= 2 or Entry.WesternHome == "Warehouse")
            or Kind == "Notice" and (Entry.WesternHome == "Sheriff" or Entry.WesternHome == "Shop")
            or Kind == "Shift" and (Entry.WesternHome == "Warehouse" or Entry.WesternHome == "Shop")
        if React then
            Entry.WesternEvent = Kind == "Water" and Entry.WesternHome == "Warehouse" and "Shift" or Kind
            Entry.WesternDepartAt = Town.Clock + (Index - 1) % 7
            if Entry.WesternTree then Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true) end
        end
    end
end

local function Reset()
    for Entry in Shared.Game.Each() do
        Town.Release(Entry)
        Town.DropCargo(Entry)
        Entry.WesternRewarded, Entry.WesternEvent = false, nil
        Entry.WesternDepartAt = 0
        if Entry.WesternTree then
            Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        end
    end
    Town.Clock, Town.WaterUntil, Town.NextWater, Town.NextNotice, Town.NextShift = 0, 0, 75, 35, 115
    Town.Previewed = false
end

-- Called by the existing player controller so interaction and locomotion share input.
function Town.PlayerTick(Entry, DeltaTime, WantsMove)
    if Input.WasPressed(Key.F) then Event("Water") end
    if Input.WasPressed(Key.G) then Event("Notice") end
    if Input.WasPressed(Key.H) then Event("Shift") end
    local Job = Town.Jobs[Entry.Id]
    if Shared.Game.IsDown(Entry) or WantsMove then
        Town.Release(Entry)
        if Shared.Game.IsDown(Entry) then Town.DropCargo(Entry) end
        return nil
    end
    if Job then
        if Job.Facility.Hold and not Input.IsDown(Key.E) then Town.Release(Entry) return nil end
        if not Job.Facility.Hold and Input.WasPressed(Key.E) then Town.Release(Entry) return nil end
        local Finished = Town.Advance(Entry, DeltaTime)
        if Finished == nil or Finished then Town.Release(Entry) return nil end
        return Job.Facility.Animation
    end
    if Input.WasPressed(Key.E) then
        local Target = Town.Nearest(Entry)
        if Town.Reserve(Entry, Target) then return Town.Start(Entry) end
        Message(Target and "자리가 사용 중입니다" or "가까운 시설에서 E를 누르세요")
    end
end

local function PlacementsReady()
    for _, Definition in ipairs(Definitions) do
        local Name = "WesternFacility_" .. Definition[1]
        if not World.FindActor(Name) then return false, "씬에 시설이 없습니다: " .. Name end
    end
    local Names = {"WesternSpawn_Player", "Western_BucketShelf", "Western_DeliveryCrate", "Western_Bottle"}
    for Index in ipairs(Homes) do table.insert(Names, "NPC_Western_" .. Index) end
    for _, Name in ipairs(Names) do
        if not World.FindActor(Name) then return false, "씬에 배치 액터가 없습니다: " .. Name end
    end
    -- Wait for deferred terrain geometry before navigation is built. This only
    -- checks readiness; saved actor heights are never projected or changed.
    for Index in ipairs(Homes) do
        local Resident = World.FindActor("NPC_Western_" .. Index)
        if not Resident:GetComponentByClass("USkeletalMeshComponent")
            or not Resident:GetComponentByClass("UCapsuleComponent")
            or not Resident:GetComponentByClass("ULuaScriptComponent") then
            return false, "NPC 구성 요소를 확인하세요: NPC_Western_" .. Index
        end
        if not World.GroundPoint(Resident:GetActorLocation()) then
            return false, "서부 마을 지형을 준비하고 있습니다"
        end
    end
    return true
end

local function SetupTown()
    Town.StartupPhase = "시설 연결"
    for _, Definition in ipairs(Definitions) do
        Facility(Definition[1], Definition[2], Definition[3], Definition[4],
            Definition[5], Definition[6], Definition[7])
    end
    Town.CargoSources = {
        Bucket = World.FindActor("Western_BucketShelf"),
        Crate = World.FindActor("Western_DeliveryCrate"),
        Bottle = World.FindActor("Western_Bottle"),
    }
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
    pcall(UI.SetText, "WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = 100, Size = 18})
end

function BeginPlay()
    -- The master game map uses its own Game Mode and regular Facility_* actors.
    -- Only activate this prototype for a scene containing its authored markers.
    if not World.FindActor("WesternFacility_Bucket") then return end
    assert(World.GetNetMode() == "Standalone", "Western town setup currently requires standalone PIE")
    Shared.Western = Town
    if World.EnsureHUD then assert(World.EnsureHUD(), "Cannot create the western HUD") end
    assert(World.SpawnScriptActor("Western Game Mode", "Scripts/GameMode.lua"))
    Shared.Config.PlayerRole, Shared.Config.BotHiders = "Hider", 0
    Shared.Config.WesternPractice = true
    Shared.Config.IdleLimit = 10000
end

function Tick(DeltaTime)
    if Shared.Western ~= Town then return end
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
        Message("서부 마을 준비 완료 · E 상호작용 · F 급수 · G 공지 · H 교대")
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
    if Shared.Round.State ~= "Playing" then return end
    Town.Clock = Town.Clock + DeltaTime
    if not Town.Previewed and Town.Clock >= Town.NextWater - 5 then
        Town.Previewed = true
        Message("5초 뒤 급수 접수가 시작됩니다")
    end
    if Town.Clock >= Town.NextWater and Town.NextWater <= 255 then
        Event("Water")
        Town.NextWater, Town.Previewed = Town.NextWater + 90, false
    end
    if Town.Clock >= Town.NextNotice then Event("Notice") Town.NextNotice = Town.NextNotice + 90 end
    if Town.Clock >= Town.NextShift then Event("Shift") Town.NextShift = Town.NextShift + 90 end
    for Entry in Shared.Game.Each() do Town.UpdateCargo(Entry) end
    local Player = World.FindActor("Player")
    local Entry = Player and Shared.Game.Find(Player)
    local Target = Entry and Town.Nearest(Entry)
    local Text = Town.StartupFailure or (Town.Clock < Town.MessageUntil and Town.Message
        or "E 상호작용 · F 급수 · G 공지 · H 하역 교대")
    UI.SetText("WesternStatus", Text,
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = 125, Width = 1200, Height = Town.StartupFailure and 100 or 40, Size = 20})
    UI.SetText("WesternPrompt", Target and ("[E] " .. Target.Label) or "",
        {AnchorY = 1, X = 24, Y = -140, Width = 900, Size = 22})
    UI.SetText("WesternWater", Town.IsWaterOpen() and string.format("급수 접수 %.0f초", Town.WaterUntil - Town.Clock)
        or (Town.NextWater > 255 and "이번 라운드의 정시 급수 종료"
            or string.format("다음 급수 %.0f초", math.max(0, Town.NextWater - Town.Clock))),
        {AnchorX = 0, AnchorY = 0, AlignX = 0, AlignY = 0, Align = "Left",
            X = 24, Y = Town.StartupFailure and 230 or 165, Width = 600, Size = 18})
end

function EndPlay()
    if Shared.Western == Town then Shared.Western = nil end
end
