-- Shared clocks and exclusive participant slots for fixed-prop interactions.
local Town, Social
local Idle = "Animations/ActionAdventure/idle.masset"
local Sessions, Sequence, Serial = {}, 0, 0
local NextWeather, NextHorse, NextMaintenance = 18, 28, 45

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
    ["Look Over Shoulder"] = true,
    ["Talking"] = true,
}
-- END TEST MOTION TIMING

local function Clip(Name, Duration, Loop)
    return {Animation = "Animations/Mixamo/" .. Name .. ".masset",
        Duration = (Loop or SustainedClips[Name]) and Duration or (ClipDurations[Name] or Duration),
        Loop = Loop == true or SustainedClips[Name] == true}
end

local function Wait(Duration)
    return {Animation = Idle, Duration = Duration, Loop = true}
end

local Nod = {Clip("Head Nod Yes", 2.6)}
local Give = {Clip("Reaching Out", 4), Clip("Holding Down", 1.9)}
local Receive = {Wait(1.7), Clip("Reaching Out", 4)}
local StandUp = {Clip("Sit To Stand", 2.27)}
local SeatedRecovery = {Clip("Cards", 1), Clip("Sit To Stand", 2.27)}
local Configurations = {
    Hat = {Roles = {
        {Clip("Standing Greeting", 5.1)}, {Wait(1), Clip("Head Nod Yes", 2.6)},
    }},
    Handkerchief = {Roles = {
        {Clip("Picking Up Object", 3.44), Clip("Reaching Out", 4)},
        {Wait(3.44), Clip("Reaching Out", 4)},
    }},
    WaterHelp = {Roles = {
        {Clip("Pulling Lever", 6.27), Clip("Arm Gesture", 3.4)},
        {Wait(4), Clip("Holding Idle", 2.27), Clip("Arm Gesture", 3.4)},
    }},
    Order = {Roles = {
        {Clip("Sitting Talking", 4), Clip("Sit To Stand", 2.27)},
        {Wait(2.24), Clip("Head Nod Yes", 2.6), Clip("Holding Down", 1.9)},
    }, Recovery = StandUp, Table = true},
    Toast = {Roles = {
        {Clip("Arm Gesture", 3.4), Clip("Drinking", 4)},
        {Wait(1.7), Clip("Arm Gesture", 1.7), Clip("Drinking", 4)},
    }, Choice = true},
    Cards = {Roles = {
        {Clip("Cards", 5), Clip("Sit To Stand", 2.27)},
        {Clip("Cards", 5), Clip("Sit To Stand", 2.27)},
    }, Recovery = SeatedRecovery, Table = true},
    Serve = {Roles = {
        {Clip("Holding Idle", 2), Clip("Holding Down", 1.9)},
        {Wait(2), Clip("Head Nod Yes", 2.6), Clip("Drinking", 3)},
    }, Table = true},
    ClearCups = {Roles = {
        {Wait(2.27), Clip("Picking Up Object", 3.44), Clip("Holding Down", 1.9)},
        {Clip("Sit To Stand", 2.27), Clip("Head Nod Yes", 2.6)},
    }, Table = true},
    Menu = {Roles = {
        {Clip("Writing", 5)}, {Wait(2), Clip("Male Standing Pose", 3.5, true)},
    }},
    Piano = {Roles = {
        {Clip("Piano Playing", 8), Clip("Sit To Stand", 2.27)},
        {Wait(2.24), Clip("Male Standing Pose", 4), Clip("Clapping", 3)},
        {Wait(3), Clip("Male Standing Pose", 4), Clip("Head Nod Yes", 2.6)},
    }, Recovery = StandUp, Audience = true},
    Scale = {Roles = {
        {Clip("Picking Up Object", 3.44), Clip("Inspecting", 3.17)},
        {Wait(3.44), Clip("Looking Through Files Low", 3.5)},
    }},
    Parcel = {Roles = {Receive, Give}},
    Apple = {Roles = {
        {Clip("Picking Up Object", 3.44), Clip("Holding Down", 1.9)},
        {Wait(0.5), Clip("Picking Up Object", 3.44), Clip("Holding Down", 1.9)},
        {Wait(1), Clip("Picking Up Object", 3.44), Clip("Holding Down", 1.9)},
    }, Audience = true},
    PostNotice = {Roles = {
        {Clip("Arm Gesture", 3.4), Clip("Inspecting", 3.17)},
        {Wait(3.4), Clip("Male Standing Pose", 3.5, true)},
        {Wait(4), Clip("Male Standing Pose", 3.5, true)},
    }, Audience = true},
    Map = {Roles = {
        {Clip("Looking Through Files Low", 3.5), Clip("Pointing Gesture", 3)},
        {Wait(3.5), Clip("Male Standing Pose", 3)},
        {Wait(3.5), Clip("Head Nod Yes", 2.6)},
    }, Audience = true},
    Clock = {Roles = {
        {Clip("Working On Device", 6.44)},
        {Wait(2), Clip("Standing Torch Inspect Upward", 3)},
    }},
    CratePass = {Roles = {Give, Receive}},
    AlleyCrate = {Roles = {Give, Receive}},
    HoldDoor = {Roles = {
        {Clip("Push Start", 4.74), Clip("Holding Idle", 4), Clip("Push Stop", 2.6)},
        {Wait(4.74), Clip("Head Nod Yes", 2.6)},
    }, Crossing = true},
    CartAlign = {Roles = {
        {Clip("Push Start", 4.74), Clip("Pushing", 3), Clip("Push Stop", 2.6)},
        {Clip("Head Nod Yes", 2.6), Wait(5.14)},
    }, Crossing = true},
    WaterWipe = {Roles = {
        {Clip("Kneeling Inspecting", 4.94)}, {Clip("Head Nod Yes", 2.6), Wait(2.34)},
    }, Crossing = true},
    Sweep = {Roles = {
        {Clip("Inspecting", 4)}, {Clip("Head Nod Yes", 2.6), Wait(1.4)},
    }, Crossing = true},
    Groom = {Roles = {
        {Clip("Inspecting", 4)}, {Wait(2), Clip("Head Nod Yes", 2.6)},
    }},
    Hay = {Roles = {
        {Clip("Holding Down", 1.9), Clip("Look Over Shoulder", 2)},
        {Wait(1.9), Clip("Look Over Shoulder", 2)},
    }, Crossing = true},
    Stall = {Roles = {
        {Clip("Push Start", 4.74), Clip("Pushing", 2.67), Clip("Push Stop", 2.6)},
        {Wait(4.74), Clip("Head Nod Yes", 2.6)},
    }},
    Trade = {Roles = {
        {Clip("Arm Gesture", 3.4), Clip("Head Nod Yes", 2.6)},
        {Wait(1.7), Clip("Arm Gesture", 1.7), Clip("Head Nod Yes", 2.6)},
    }, Choice = true},
    Photo = {Roles = {
        {Clip("Male Standing Pose", 5, true), Clip("Head Nod Yes", 2.6)},
        {Clip("Male Standing Pose", 5, true), Clip("Head Nod Yes", 2.6)},
        {Clip("Arm Gesture", 3.4), Clip("Button Pushing", 3.24)},
    }, Audience = true},
    TwoCart = {Roles = {
        {Clip("Push Start", 4.74), Clip("Pushing", 3), Clip("Push Stop", 2.6)},
        {Clip("Push Start", 4.74), Clip("Pushing", 3), Clip("Push Stop", 2.6)},
    }, Parallel = true},
    Arrival = {Roles = {
        {Clip("Arm Gesture", 3.4)}, {Wait(3.4), Clip("Looking Through Files Low", 3.5)},
        {Wait(3.9), Clip("Looking Through Files Low", 3.5)},
    }, Audience = true},
    Telegraph = {Roles = {
        {Clip("Typing", 5), Clip("Button Pushing", 3.24)},
        {Wait(5), Clip("Arm Gesture", 3.4)},
    }},
    RouteClip = {Roles = {
        {Clip("Arm Gesture", 3.4)}, {Wait(3.4), Clip("Looking Through Files Low", 3.5)},
    }},
}
Configurations.Handkerchief.StandingRecovery = {Clip("Holding Down", 1.9)}
Configurations.WaterHelp.StandingRecovery = {Clip("Holding Idle", 1), Clip("Holding Down", 1.9)}
Configurations.CratePass.StandingRecovery = {Clip("Holding Idle", 1.5)}
Configurations.AlleyCrate.StandingRecovery = {Clip("Holding Idle", 1.5)}
Configurations.TwoCart.StandingRecovery = {Clip("Push Stop", 2.6)}
Configurations.HoldDoor.StandingRecovery = {Clip("Push Stop", 2.6)}

local function Distance(A, B)
    local X, Y = A.x - B.x, A.y - B.y
    return math.sqrt(X * X + Y * Y)
end

local function Alive(Entry)
    return Entry.Actor:IsValid() and not Shared.Game.IsDown(Entry)
end

local function Interrupt(Entry)
    if Entry.WesternTree then
        Entry.WesternTree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
    end
end

local function Duration(Phases)
    local Total = 0
    for _, Phase in ipairs(Phases) do Total = Total + Phase.Duration end
    return Total
end

local function CopyPhases(Phases)
    local Result = {}
    for _, Phase in ipairs(Phases) do
        Result[#Result + 1] = {Animation = Phase.Animation,
            Duration = Phase.Duration, Loop = Phase.Loop}
    end
    return Result
end

local function ChooseAnimation(Entry, Phases, Elapsed)
    for Index, Phase in ipairs(Phases) do
        if Elapsed < Phase.Duration then
            return Town.AnimationFor(Entry, Phase.Animation), Phase.Loop, Index
        end
        Elapsed = Elapsed - Phase.Duration
    end
    -- A shorter role waits naturally while its partner finishes.
    return Town.AnimationFor(Entry, Idle), true, #Phases + 1
end

local function Point(Id, Position, Rotation, Phases)
    return {Id = Id, Label = "주민 반응", Kind = "Social", Position = Position,
        Rotation = Rotation, Phases = Phases, Duration = Duration(Phases),
        Animation = Phases[1].Animation, Hidden = true}
end

local function LocalPoint(Base, X, Y)
    return Base.Position + Base.Rotation:RotateVector(Vector.new(X, Y, 0))
end

local function Face(Position, Target)
    return Quat.new(Vector.new(0, 0, 1), math.atan2(Target.y - Position.y, Target.x - Position.x))
end

local function Free(Entry)
    local Job = Town.Jobs[Entry.Id]
    return Entry.Kind ~= "Player" and Alive(Entry) and not Entry.WesternSocial
        and not (Entry.WesternHome and Entry.WesternHome:match("^Speech"))
        and not Entry.WesternRecovery and not Entry.WesternPlan
        and not Entry.WesternEvent and not Entry.WesternNext
        and not (Entry.WesternSocialRoute and Entry.WesternSocialRoute[1])
        and not (Job and Job.Started)
end

local function NearestPartners(Leader, Position, Count, ReplacedSession)
    local Candidates = {}
    for _, Entry in ipairs(Town.Residents) do
        local Member = Entry.WesternSocial
        local CanRejoin = ReplacedSession and Member and Member.Session == ReplacedSession
            and not Member.Detached and Entry.Kind == "NPC" and Alive(Entry)
        if Entry ~= Leader and (Free(Entry) or CanRejoin) then
            Candidates[#Candidates + 1] = Entry
        end
    end
    table.sort(Candidates, function(A, B)
        local DA, DB = Distance(A.Actor:GetActorLocation(), Position), Distance(B.Actor:GetActorLocation(), Position)
        if DA == DB then return A.WesternIndex < B.WesternIndex end
        return DA < DB
    end)
    local Result = {}
    for Index = 1, math.min(Count, #Candidates) do Result[Index] = Candidates[Index] end
    return Result
end

local function QueuePoint(Entry, Id, Position, Rotation, Phases)
    Entry.WesternSocialRoute = Entry.WesternSocialRoute or {}
    Entry.WesternSocialRoute[#Entry.WesternSocialRoute + 1] = Point(Id, Position, Rotation, Phases or {Wait(0.3)})
end

local function LeaveInDifferentDirections(Session)
    for Index, Member in ipairs(Session.Members) do
        if not Member.Detached then
            local Entry = Member.Entry
            local Side = Index % 2 == 0 and 1 or -1
            local Position = LocalPoint(Session.Base, 1.1, Side * (2.2 + Index * 0.3))
            QueuePoint(Entry, Session.Id .. "_Exit" .. Index, Position, Face(Member.Slot.Position, Position))
        end
    end
end

local function After(Session)
    local Id = Session.Base.Id
    if Session.Config.Audience or Session.Config.Crossing or Id == "Stall" or Id == "Hat" then
        LeaveInDifferentDirections(Session)
    end
    if Id == "PostNotice" then Town.NoticeVersion = Town.NoticeVersion + 1 end
    if Id == "WorkBoard" then Town.ShiftVersion = Town.ShiftVersion + 1 end
    if Id == "Order" or Id == "Serve" or Id == "Cards" then
        Social.TableDirty = true
    elseif Id == "ClearCups" then
        Social.TableDirty = false
    elseif Id == "Groom" then
        Session.Members[2].Entry.WesternNext = "Hay"
    elseif Id == "Telegraph" then
        local Customer = Session.Members[2].Entry
        Customer.WesternNext = Session.Serial % 2 == 0 and "Stamp" or "Letter"
    elseif Id == "RouteClip" then
        Session.Members[2].Entry.WesternNext = Session.Serial % 2 == 0 and "Luggage" or "Notice"
    end
end

local function EndSession(Session, Cancelled, Reason)
    if Session.Closing then return end
    Session.Closing = true
    Sessions[Session.Id] = nil
    for _, Member in ipairs(Session.Members) do
        local Entry = Member.Entry
        if Member.Detached then
            -- This passer already left through the reserved detour.
            Member.Finished = true
        else
            Entry.WesternSocial = nil
            if Member.Slot.ReservedFor == Entry then Member.Slot.ReservedFor = nil end
            if Member.Slot.User == Entry then Member.Slot.User = nil end
            local Job = Town.Jobs[Entry.Id]
            if Job and Job.Social == Member then Town.Release(Entry) end
            if Alive(Entry) then
                Entry.WesternSocialStatus = Cancelled and ("공동 동작 종료 / " .. Reason) or "공동 동작 완료"
                if Cancelled and Member.Started then
                    local WasSeated = Session.StartedAt and Town.Clock - Session.StartedAt >= 2.24
                        and (Member.Index == 1 or Session.Base.Id == "Cards")
                    local Recovery = WasSeated and Session.Config.Recovery or Session.Config.StandingRecovery
                    Recovery = Recovery or {Clip("Head Nod Yes", 1.3)}
                    Entry.WesternRecovery = Point("Recovery_" .. Entry.Id,
                        Entry.Actor:GetActorLocation() - Vector.new(0, 0, 0.9),
                        Entry.Actor:GetActorTransform().Rotation, Recovery)
                end
                Interrupt(Entry)
            end
        end
    end
    if Session.Config.Table then Social.TableSession = nil end
    if not Cancelled then After(Session) end
end

local function Invite(Leader, Base, Config, Dispatched, PlayerRequested, Preview)
    local Status = not Preview and Town.FacilityStatus(Base)
    local CanTake = PlayerRequested and Town.CanPlayerTakeFacility(Leader, Base)
    if not CanTake and (Base.User and Base.User ~= Leader or Base.ReservedFor and Base.ReservedFor ~= Leader) then
        return nil, Status
    end
    local Holder = Base.ReservedFor or Base.User
    local Member = CanTake and Holder and Holder.WesternSocial
    local ReplacedSession = Member and Member.Session
    if Config.Table and Social.TableSession and Social.TableSession ~= ReplacedSession then
        return nil, "TableBusy"
    end
    local Partners = NearestPartners(Leader, Base.Position, #Config.Roles - 1, ReplacedSession)
    if #Partners < #Config.Roles - 1 then return nil, "PartnerUnavailable" end
    if Preview then return Base end
    if CanTake then
        local ReturningPartners = {}
        for _, Partner in ipairs(Partners) do
            local Assignment = Partner.WesternSocial
            if Assignment and Assignment.Session == ReplacedSession then
                ReturningPartners[#ReturningPartners + 1] = Partner
            end
        end
        Town.YieldFacilityToPlayer(Leader, Base)
        for _, Partner in ipairs(ReturningPartners) do Partner.WesternRecovery = nil end
    end
    Serial = Serial + 1
    local Session = {Id = Base.Id .. "_" .. Serial, Serial = Serial, Base = Base,
        Config = Config, Members = {}, Duration = 0, ArrivalDeadline = Town.Clock + 12,
        PlayerLed = Leader.Kind == "Player"}
    local Participants = {Leader}
    for _, Partner in ipairs(Partners) do Participants[#Participants + 1] = Partner end
    for Index, Entry in ipairs(Participants) do
        -- Cancel the previous job before installing the new assignment.
        Town.Release(Entry)
        local Phases = CopyPhases(Config.Roles[Index])
        if Config.Choice and Index == 2 and Serial % 2 == 0 then
            Phases = {Wait(1.7), Clip("Shaking Head No", 2.5), Clip("Look Away Gesture", 2)}
        end
        local Position = Base.Position
        if Index > 1 then
            if Config.Parallel then
                Position = LocalPoint(Base, 0, 1.4)
            elseif Base.Id == "Photo" then
                Position = LocalPoint(Base, Index == 2 and 0 or 2.4, Index == 2 and 1.3 or 0.65)
            elseif Config.Audience then
                Position = LocalPoint(Base, 1.8, Index == 2 and -1.1 or 1.1)
            elseif Config.Crossing then
                Position = LocalPoint(Base, 0.5, 1.7)
            else
                Position = LocalPoint(Base, 1.8, 0)
            end
        end
        local Rotation = Config.Parallel and Base.Rotation or Face(Position,
            Index == 1 and (Config.Audience and LocalPoint(Base, 1, 0) or LocalPoint(Base, 1.8, 0)) or Base.Position)
        if Base.Id == "Piano" and Index == 1 then Rotation = Base.Rotation end
        local Slot = Index == 1 and Base or Point(Session.Id .. "_Role" .. Index, Position, Rotation, Phases)
        Slot.ReservedFor = Entry
        local Member = {Entry = Entry, Session = Session, Slot = Slot, Index = Index,
            Phases = Phases, Rotation = Rotation}
        Session.Members[Index] = Member
        Entry.WesternSocial = Member
        Entry.WesternDepartAt = Town.Clock + (Index - 1) * 0.25
        Entry.WesternSocialStatus = Base.Label .. " / 상대에게 접근"
        Session.Duration = math.max(Session.Duration, Duration(Phases))
        Session.ArrivalDeadline = math.max(Session.ArrivalDeadline,
            Town.Clock + Distance(Entry.Actor:GetActorLocation(), Position) / 1.55 + 15)
        -- A leader choosing its next job is already in the selection state.
        -- Interrupting it here would release the newly reserved social job
        -- on the next tree tick and cancel the entire group.
        if Entry ~= Leader or Dispatched then Interrupt(Entry) end
    end
    if Config.Table then Social.TableSession = Session end
    Sessions[Session.Id] = Session
    return Session.Members[1].Slot
end

function BeginPlay()
    Town = assert(Shared.Western)
    Social = {TableDirty = true}
    Town.Social = Social

    function Social.Select(Entry, Target, PlayerRequested, Preview)
        if Entry.WesternRecovery then return Entry.WesternRecovery end
        if Entry.WesternSocial then return Entry.WesternSocial.Slot end
        local Route = Entry.WesternSocialRoute
        if Route and Route[1] then return Route[1] end
        if not Target then return nil end
        local Config = Configurations[Target.Id]
        if Config then return Invite(Entry, Target, Config, false, PlayerRequested, Preview) end
        if Target.Id == "Rest" and Target.User and Target.User ~= Entry
            and not (PlayerRequested and Town.CanPlayerTakeFacility(Entry, Target)) then
            local RestSpots = Social.RestSpots or {}
            if not Preview then Social.RestSpots = RestSpots end
            for Index, Offset in ipairs({{0, 2}, {0, -2}, {-1.6, 0}}) do
                local Spot = RestSpots[Index]
                if not Spot then
                    Spot = Point("LeanRest_" .. Index, LocalPoint(Target, Offset[1], Offset[2]),
                        Target.Rotation, {Clip("Leaning", 3.34)})
                    if not Preview then RestSpots[Index] = Spot end
                end
                if not Spot.User then return Spot end
            end
            return nil, "NoFreeSeat"
        end
        if Target.Id == "Stock" and Town.Facilities.Bottle.User then
            local Spot = Social.AlternateShelf or Point("StockSide",
                LocalPoint(Target, 0, 1.4), Target.Rotation, Target.Phases)
            if not Preview then Social.AlternateShelf = Spot end
            return Spot
        end
        if Target.Id == "WipeTable" and (Social.TableSession or not Social.TableDirty) then
            for _, Id in ipairs({"Order", "Cards", "Serve"}) do
                local Source = Town.Facilities[Id]
                if not Source.User and not Source.ReservedFor then
                    local Spot = Point("CleanTable_" .. Id, Source.Position, Source.Rotation, Target.Phases)
                    Spot.RelatedFacility = Source
                    return Spot
                end
            end
            return nil, "TableBusy"
        end
        if not Preview and Target.Id == "ChickenWait" and Town.Clock < Social.ChickenUntil then
            Target.Duration = math.max(1, Social.ChickenUntil - Town.Clock)
        end
        return Target
    end

    function Social.OnReserved(Entry, Job)
        if Entry.WesternSocial then Job.Social = Entry.WesternSocial end
        if Job.Facility.RelatedFacility then Job.Facility.RelatedFacility.User = Entry end
    end

    function Social.TrafficCandidates()
        local Candidates = NearestPartners(nil, Town.Facilities.PassA.Position, 2)
        if Candidates[2] and Candidates[2].WesternHome == "Warehouse" then
            Candidates[1], Candidates[2] = Candidates[2], Candidates[1]
        end
        return Candidates[1], Candidates[2]
    end

    function Social.OnStart(Entry, Job)
        local Member = Job.Social
        if not Member then return end
        Member.Started = true
        local Pose = Entry.Actor:GetActorTransform()
        Pose.Rotation = Member.Rotation
        Entry.Actor:SetActorTransform(Pose)
        Job.LeaseUntil = Member.Session.ArrivalDeadline + Member.Session.Duration + 5
        Entry.WesternSocialStatus = "상대 도착 대기"
    end

    function Social.Animation(Entry, Job)
        local Member = Job.Social
        if not Member then return nil end
        local Session = Member.Session
        if not Session.StartedAt then return Town.AnimationFor(Entry, Idle), true end
        if Session.Base.Id == "Map" and Town.Clock - Session.StartedAt >= 3.5 and not Member.Looked then
            local Pose = Entry.Actor:GetActorTransform()
            Pose.Rotation = Session.Base.Rotation
            Entry.Actor:SetActorTransform(Pose)
            Member.Looked = true
        end
        local Elapsed = math.max(0, Town.Clock - Session.StartedAt)
        if not Session.PlayerLed then return ChooseAnimation(Entry, Member.Phases, Elapsed) end
        local Cycle = math.floor(Elapsed / Session.Duration)
        local Animation, Loop, Phase = ChooseAnimation(Entry, Member.Phases, Elapsed % Session.Duration)
        return Animation, Loop, Cycle * (#Member.Phases + 1) + Phase
    end

    function Social.Advance(Entry, Job)
        if not Job.Social then return nil end
        local Session = Job.Social.Session
        if Session.Closing then return true end
        for _, Member in ipairs(Session.Members) do
            if not Member.Detached and (not Alive(Member.Entry)
                or Member.Started and Distance(Member.Entry.Actor:GetActorLocation(), Member.Slot.Position) > 1.8) then
                EndSession(Session, true, "상대 이동/피격/이탈")
                return true
            end
        end
        Job.LeaseUntil = Session.ArrivalDeadline + Session.Duration + 5
        if not Session.StartedAt then
            for _, Member in ipairs(Session.Members) do
                if not Member.Started then return false end
            end
            Session.StartedAt = Town.Clock
            for _, Member in ipairs(Session.Members) do
                Member.Entry.WesternSocialStatus = Session.Base.Label .. " / 함께 동작 중"
            end
        end
        Job.Elapsed = Town.Clock - Session.StartedAt
        if Session.PlayerLed then
            Job.LeaseUntil = Town.Clock + Session.Duration + 5
            return false
        end
        if Job.Elapsed >= Session.Duration then
            EndSession(Session, false)
            return true
        end
        return false
    end

    function Social.OnReleased(Entry, Job)
        local Related = Job.Facility.RelatedFacility
        if Related and Related.User == Entry then Related.User = nil end
        if Job.Social and not Job.Social.Detached and not Job.Social.Session.Closing then
            EndSession(Job.Social.Session, true, "이동/피격/이탈")
        end
    end

    function Social.CancelEntry(Entry, Reason)
        local Member = Entry.WesternSocial
        if Member then EndSession(Member.Session, true, Reason or "행동 취소") end
    end

    function Social.OnComplete(Entry, Job)
        if Entry.WesternRecovery == Job.Facility then Entry.WesternRecovery = nil end
        local Route = Entry.WesternSocialRoute
        if Route and Route[1] == Job.Facility then
            table.remove(Route, 1)
            if #Route == 0 then Entry.WesternSocialRoute = nil end
        end
        local Id = Job.Facility.Id
        if Id == "Groom" and Entry.WesternSocial == nil then Entry.WesternNext = "Hay" end
        if Id == "WipeTable" or Id:find("^CleanTable_") then Social.TableDirty = false end
        if Id == "PathChoice" then
            Entry.WesternPathSide = -(Entry.WesternPathSide or 1)
            local Position = LocalPoint(Job.Facility, 2.4, Entry.WesternPathSide * 1.3)
            QueuePoint(Entry, "AlleyPath_" .. Entry.Id, Position, Face(Job.Facility.Position, Position))
        elseif Id == "ChickenWait" or Id == "Hay" then
            local Position = LocalPoint(Job.Facility, 0, (Entry.WesternIndex % 2 == 0 and 1 or -1) * 1.4)
            QueuePoint(Entry, "StepAside_" .. Entry.Id, Position, Job.Facility.Rotation)
        elseif Id == "WorkBoard" then
            Town.ShiftVersion = Town.ShiftVersion + 1
            Social.SendNearby(Job.Facility, {"Supply", "CrateInspect"}, 2, Entry)
        elseif Id == "Awning" then
            Social.SendNearby(Job.Facility, {"Cloth", "Bottle"}, 2, Entry)
        end
    end

    function Social.SendNearby(Base, Destinations, Limit, Except)
        local Count = 0
        for _, Entry in ipairs(NearestPartners(Except, Base.Position, Limit)) do
            if not Entry.WesternSocial then
                Count = Count + 1
                Town.Release(Entry)
                Entry.WesternNext = Destinations[(Count - 1) % #Destinations + 1]
                Entry.WesternDepartAt = Town.Clock + Count * 0.5
                Interrupt(Entry)
            end
        end
    end

    function Social.Reset()
        local Active = {}
        for _, Session in pairs(Sessions) do Active[#Active + 1] = Session end
        for _, Session in ipairs(Active) do
            EndSession(Session, true, "라운드 초기화")
        end
        for _, Entry in ipairs(Town.Residents) do
            Entry.WesternRecovery, Entry.WesternSocialRoute, Entry.WesternSocialStatus = nil, nil, nil
        end
        Sessions, Serial, Sequence = {}, 0, 0
        Social.NextShowcase = nil
        NextWeather, NextHorse, NextMaintenance = 18, 28, 45
        Social.TableDirty, Social.TableSession, Social.ChickenUntil = true, nil, 0
        Social.RestSpots, Social.AlternateShelf = nil, nil
        Social.MaintenanceUntil = 0
    end
    Social.Reset()
end

local function AmbientReaction(BaseId, Name, Phases, Limit, Side)
    local Base = Town.Facilities[BaseId]
    local Participants = NearestPartners(nil, Base.Position, Limit)
    for Index, Entry in ipairs(Participants) do
        Town.Release(Entry)
        local Location = Entry.Actor:GetActorLocation() - Vector.new(0, 0, 0.9)
        QueuePoint(Entry, Name .. Entry.Id, Location, Entry.Actor:GetActorTransform().Rotation, Phases)
        local Position = LocalPoint(Base, Side or 1.4, (Index % 2 == 0 and 1 or -1) * (1.6 + Index * 0.2))
        QueuePoint(Entry, Name .. "Exit" .. Entry.Id, Position, Face(Location, Position))
        Entry.WesternSocialStatus = Name
        Interrupt(Entry)
    end
end

local function UpdateSocial()
    if not Town or not Town.Ready or Shared.Round.State ~= "Playing" then return end
    local Active = {}
    for _, Session in pairs(Sessions) do Active[#Active + 1] = Session end
    for _, Session in ipairs(Active) do
        for _, Member in ipairs(Session.Members) do
            local Entry = Member.Entry
            local Job = Town.Jobs[Entry.Id]
            local MissingJob = Member.Started and (not Job or Job.Social ~= Member)
            local Moved = Member.Started and Distance(Entry.Actor:GetActorLocation(), Member.Slot.Position) > 1.8
            local TimedOut = (not Session.PlayerLed or not Session.StartedAt)
                and Town.Clock > Session.ArrivalDeadline + Session.Duration
            if not Member.Detached and (not Alive(Entry) or MissingJob or Moved or TimedOut) then
                EndSession(Session, true, "상대 이탈/접근 실패")
                break
            end
        end
        if not Session.Closing and Session.Config.Crossing and Session.StartedAt
            and Town.Clock - Session.StartedAt >= math.min(4.74, Session.Duration / 2) then
            local Passer = Session.Members[2]
            if not Passer.Detached then
                Passer.Detached = true
                Passer.Entry.WesternSocial = nil
                Passer.Slot.ReservedFor, Passer.Slot.User = nil, nil
                Town.Release(Passer.Entry)
                for _, Offset in ipairs({{0.5, 2.1}, {3.2, 2.1}, {3.2, 0}}) do
                    local Position = LocalPoint(Session.Base, Offset[1], Offset[2])
                    QueuePoint(Passer.Entry, Session.Id .. "_Detour" .. Offset[1] .. "_" .. Offset[2],
                        Position, Face(Passer.Slot.Position, Position))
                end
                Passer.Entry.WesternSocialStatus = "상대 작업을 피해 통과"
                Interrupt(Passer.Entry)
            end
        end
    end
    if Town.Clock >= NextWeather then
        NextWeather = Town.Clock + 65
        AmbientReaction("Dust", "모랫바람", {Clip("Picking At Shirt", 1.74)}, 3)
        Social.ChickenUntil = Town.Clock + 6
        Social.SendNearby(Town.Facilities.ChickenWait, {"ChickenWait"}, 2)
    end
    if Town.Clock >= NextHorse then
        NextHorse = Town.Clock + 55
        AmbientReaction("Groom", "말 옆으로 비키기", {Clip("Look Over Shoulder", 2)}, 2)
    end
    if Town.Clock >= NextMaintenance then
        NextMaintenance = Town.Clock + 75
        Social.MaintenanceUntil = Town.Clock + 8
        for Index, Entry in ipairs(Town.Residents) do
            if Entry.WesternEvent == "Water" and not Entry.WesternSocial then
                Town.Release(Entry)
                Entry.WesternEvent, Entry.WesternQueueAtFront = nil, nil
                Entry.WesternNext = Index % 2 == 0 and "Rest" or "ReturnBucket"
                Entry.WesternSocialStatus = "펌프 점검 / 다른 대기 장소로 이동"
                Interrupt(Entry)
            end
        end
    end
    -- Fairly exercise every cooperative action even if a resident's normal
    -- route is repeatedly interrupted by water/notice events.
    Social.NextShowcase = Social.NextShowcase or 3
    if Town.Clock < Social.NextShowcase then return end
    Social.NextShowcase = Town.Clock + 5
    local Order = {"Hat", "Handkerchief", "WaterHelp", "Order", "Toast", "Cards", "Serve",
        "ClearCups", "Menu", "Piano", "Scale", "Parcel", "Apple", "PostNotice", "Map", "Clock",
        "CratePass", "AlleyCrate", "HoldDoor", "CartAlign", "WaterWipe", "Sweep", "Groom", "Hay",
        "Stall", "Trade", "Photo", "TwoCart", "Arrival", "Telegraph", "RouteClip"}
    local Id = Order[Sequence % #Order + 1]
    local Base = Town.Facilities[Id]
    if Base.User or Base.ReservedFor then return end
    local Leaders = NearestPartners(nil, Base.Position, 1)
    if Leaders[1] and Invite(Leaders[1], Base, Configurations[Id], true) then Sequence = Sequence + 1 end
end

function Tick()
    local Success, Failure = pcall(UpdateSocial)
    if not Success then
        local Active = {}
        for _, Session in pairs(Sessions) do Active[#Active + 1] = Session end
        for _, Session in ipairs(Active) do pcall(EndSession, Session, true, "공동 행동 오류") end
        if Town then Town.ReportFailure("NPC 공동 행동", Failure) end
    end
end

function EndPlay()
    if Social then Social.Reset() end
    if Town then Town.Social = nil end
end
