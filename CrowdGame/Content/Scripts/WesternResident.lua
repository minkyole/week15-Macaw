-- Authored WesternDesertTown resident routine.
local Entry, Mesh, Tree, Town
local Step, LastAnimation, ActionStarted = 0, nil, false
local LastPhase, LastLoop
local LastState, FailedFacilities = 0, {}
local FailedUntil, LastFacilityId = {}, nil
local Initialized, NextAttempt = false, 0
local SpeechFacilityId, GunfightFacilityId, FixedSeatId
local AngryLeft, AngryStarted = 0, false
local GetUpLeft, GetUpStarted = 0, false
local Idle = "Animations/ActionAdventure/idle.masset"
local Walk = "Animations/ActionAdventure/walking.masset"

local function Play(Path, Loop, Phase, Immediate)
    Path = Town.AnimationFor(Entry, Path)
    if LastAnimation == Path and LastPhase == Phase and LastLoop == Loop then return end
    if not Immediate and Mesh.BeginAnimationBlend then Mesh:BeginAnimationBlend(0.18) end
    assert(Mesh:PlayAnimation(Path, Loop ~= false, 1), "Cannot play western animation: " .. Path)
    LastAnimation = Path
    LastPhase, LastLoop = Phase, Loop
    Entry.Animation, Entry.AnimationLoop, Entry.AnimationRate = Path, Loop ~= false, 1
    Entry.AnimationId = (Entry.AnimationId or 0) + 1
end

local function Initialize()
    Town = Shared.Western
    if not Town or not Town.Ready or not Shared.Game then return false end
    local Name = Actor:GetName()
    local Home = assert(Town.ResidentHomes[Name], "Unknown western resident: " .. Name)
    Entry = Entry or Shared.Game.Find(Actor) or Shared.Game.Register(Actor, "NPC")
    Entry.WesternHome = Home
    Entry.WesternIndex = Town.ResidentIndices[Name]
    Entry.Model = Town.ResidentModels and Town.ResidentModels[Name] or Entry.Model
    local Registered = false
    for _, Resident in ipairs(Town.Residents) do if Resident == Entry then Registered = true end end
    if not Registered then table.insert(Town.Residents, Entry) end
    table.sort(Town.Residents, function(A, B) return A.WesternIndex < B.WesternIndex end)
    Mesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"))
    if Home == "SpeechSpeaker" then
        SpeechFacilityId = "SpeechPodium"
    elseif Home:match("^SpeechAudience%d+$") then
        SpeechFacilityId = Home
    elseif Home == "GunfightA" or Home == "GunfightB" then
        GunfightFacilityId = Home
    elseif Town.FixedTerraceSeats and Town.FixedTerraceSeats[Home] then
        FixedSeatId = Home
    end
    if not SpeechFacilityId and not GunfightFacilityId then
        Tree = Tree or assert(Actor:StartPatrolStateTree(
            Vector.new(0, 0, 0), Vector.new(0, 0, 0), Vector.new(0, 0, 0)))
        assert(Tree:StartResidentRoutine(), "Cannot start resident StateTree")
        -- 순찰이 붙인 이동 컴포넌트의 턱 높이·경사를 플레이어와 맞춥니다.
        local Movement = Actor:AddCharacterMovement()
        if Movement then Movement:ConfigureCharacterMovement(Shared.Config.CharacterMovement) end
    end
    Entry.WesternTree = Tree
    Entry.OnWesternFacilityYieldAnimation = function(Animation, Loop)
        FixedSeatId = nil
        ActionStarted = false
        Play(Animation, Loop, "YieldFacility")
    end
    Entry.OnMistakenShot = function()
        if AngryLeft > 0 then return end
        AngryLeft, AngryStarted = Shared.Config.NpcAngryTime, false
        if Town.Social then Town.Social.CancelEntry(Entry, "오인 사격") end
        if Tree then
            Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
            Tree:SetPatrolPaused(true)
        end
        Town.Release(Entry)
        ActionStarted, LastAnimation = false, nil
        Play(Shared.Config.Anim.Angry, false, "MistakenShot")
    end
    Entry.OnDown = function()
        AngryLeft, GetUpLeft = 0, 0
        if Tree then
            Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
            Tree:SetPatrolPaused(true)
        end
        Town.Release(Entry)
        Play(Shared.Config.Anim.Down, false)
    end
    Entry.OnGetUp = function()
        if Entry.AngryAfterRecovery then
            Entry.AngryAfterRecovery = nil
            GetUpLeft, GetUpStarted = 3, false
            LastAnimation = nil
            Play(Shared.Config.Anim.GetUp, false, "RecoverFromHit")
            return
        end
        GetUpLeft = 0
        if Tree then Tree:SetPatrolPaused(false) end
        LastAnimation = nil
    end
    Entry.OnSlapped = function()
        if Town.Social then Town.Social.CancelEntry(Entry, "피격") end
        if Tree then Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true) end
    end
    if FixedSeatId then
        local Animation, Loop, Phase = Town.UpdateFixedSeatedResident(Entry, FixedSeatId)
        if Animation then Play(Animation, Loop, Phase, true) end
    else
        Play(Idle)
    end
    Initialized = true
    return true
end

function BeginPlay()
    -- The authored actor keeps its editor transform. Its routine starts once
    -- the scene script has connected facilities and built navigation.
    Initialized = false
end

local function UpdateResident(DeltaTime)
    if World.GetNetMode and World.GetNetMode() == "Client" then return end
    if not Initialized then
        Town = Shared.Western
        if Town and Town.Clock < NextAttempt then return end
        if not Initialize() then return end
    end
    if Entry.WesternFacilityYield and Shared.Game.UpdateWesternFacilityYield(Entry, DeltaTime) then return end
    if Shared.Game.IsDown(Entry) then return end
    if GetUpLeft > 0 then
        GetUpLeft = math.max(0, GetUpLeft - DeltaTime)
        local Playing = Mesh:IsAnimationPlaying()
        if Playing then GetUpStarted = true end
        if GetUpLeft > 0 and (Playing or not GetUpStarted) then return end
        GetUpLeft = 0
        Entry.OnMistakenShot()
        return
    end
    if AngryLeft > 0 then
        AngryLeft = math.max(0, AngryLeft - DeltaTime)
        local Playing = Mesh:IsAnimationPlaying()
        if Playing then AngryStarted = true end
        if AngryLeft > 0 and (Playing or not AngryStarted) then return end
        AngryLeft = 0
        LastAnimation, LastPhase, LastLoop = nil, nil, nil
        if Tree then Tree:SetPatrolPaused(false) end
    end
    if FixedSeatId then
        local Animation, Loop, Phase = Town.UpdateFixedSeatedResident(Entry, FixedSeatId)
        if Animation then Play(Animation, Loop, Phase) end
        return
    end
    if SpeechFacilityId then
        if Shared.Round.State ~= "Playing" or Town.Clock < NextAttempt then return end
        local Animation, Loop, Phase = Town.UpdateFixedSpeechResident(Entry, SpeechFacilityId, DeltaTime)
        if Animation then Play(Animation, Loop, Phase) end
        return
    end
    if GunfightFacilityId then
        if Shared.Round.State ~= "Playing" or Town.Clock < NextAttempt then return end
        local Animation, Loop, Phase = Town.UpdateFixedGunfightResident(Entry, GunfightFacilityId, DeltaTime)
        if Animation then Play(Animation, Loop, Phase) end
        return
    end
    local Keys, State = Town.Keys, Tree:GetStateTreeState()
    if State == 7 and LastState ~= 7 then
        local Job = Town.Jobs[Entry.Id]
        local FacilityId = Job and Job.Facility.Id or "Unknown"
        if FacilityId ~= "Unknown" then
            FailedUntil[FacilityId] = Town.Clock + 20
        end
        if not FailedFacilities[FacilityId] then
            FailedFacilities[FacilityId] = true
            local Reason = Tree.GetStateTreeReason and Tree:GetStateTreeReason() or "Path request failed"
            local Text = Actor:GetName() .. " -> " .. FacilityId .. ": " .. Reason
            if World.ReportWarning then World.ReportWarning(Text) else print(Text) end
        end
    elseif State == 3 then
        local Job = Town.Jobs[Entry.Id]
        if Job then FailedFacilities[Job.Facility.Id] = nil end
    end
    LastState = State
    Tree:SetBlackboardBoolean(Keys.Carrying, false)
    Tree:SetBlackboardBoolean(Keys.EventPending, Entry.WesternEvent ~= nil)
    -- If someone else took the reserved facility while we were walking, switch immediately.
    local ActiveJob = Town.Jobs[Entry.Id]
    if ActiveJob and not ActionStarted and ActiveJob.Facility.User and ActiveJob.Facility.User ~= Entry then
        Town.Release(Entry)
        Tree:SetBlackboardBoolean(Keys.Interrupted, true)
        ActiveJob = nil
    end
    local HasPendingWaypoints = ActiveJob ~= nil and Entry.WesternWaypoints ~= nil and #Entry.WesternWaypoints > 0
    if State == 7 or State == 8 then
        Town.Release(Entry)
        ActionStarted = false
        Tree:SetBlackboardBoolean(Keys.SlotReserved, false)
    elseif (State == 5 or State == 6) and not HasPendingWaypoints then
        Town.Release(Entry)
        ActionStarted = false
        Tree:SetBlackboardBoolean(Keys.SlotReserved, false)
    end
    if State == 1 and not Tree:GetBlackboardBoolean(Keys.HasDestination) then
        ActiveJob = Town.Jobs[Entry.Id]
        if ActiveJob and Entry.WesternWaypoints and #Entry.WesternWaypoints > 0
            and (not ActiveJob.Facility.User or ActiveJob.Facility.User == Entry) then
            Tree:SetBlackboardBoolean(Keys.Interrupted, false)
            Tree:SetBlackboardVector(Keys.Destination, Entry.WesternWaypoints[1])
            Tree:SetBlackboardBoolean(Keys.ActionComplete, false)
            Tree:SetBlackboardBoolean(Keys.HasDestination, true)
            Tree:SetBlackboardBoolean(Keys.SlotReserved, true)
        elseif Town.Clock >= math.max(NextAttempt, Entry.WesternDepartAt or 0) then
            -- The latest event/partner assignment is already reflected below.
            -- A previous interrupt must not cancel the destination selected now.
            Tree:SetBlackboardBoolean(Keys.Interrupted, false)
            NextAttempt = Town.Clock + 0.5
            local Specific = Entry.WesternEvent or Entry.WesternNext or Entry.WesternPlan
                or Entry.WesternSocial or Entry.WesternRecovery
                or (Entry.WesternSocialRoute and Entry.WesternSocialRoute[1])
            local Storekeeper = Entry.WesternHome == "BarnStorekeeper"
            if Specific or Storekeeper then
                local Target = Town.Choose(Entry, Entry.WesternHome, Step + 1)
                if Town.Reserve(Entry, Target) then
                    if Storekeeper and Target.Kind == "BarnStock" then Step = Step + 1 end
                    if Entry.WesternNext == Target.Id then Entry.WesternNext = nil end
                    local Job = Town.Jobs[Entry.Id]
                    Target = Job.Facility
                    local Waypoints, RouteDist = Town.BuildRoadRoute(Actor:GetActorLocation(), Target.Position)
                    Job.LeaseUntil = Town.Clock + math.max(15, RouteDist / 1.55 + Job.Duration + 12)
                    Entry.WesternWaypoints = Waypoints
                    Entry.WesternWaitingFor, Entry.WesternFault = nil, nil
                    Tree:SetBlackboardVector(Keys.Destination, Waypoints[1])
                    Tree:SetBlackboardBoolean(Keys.ActionComplete, false)
                    Tree:SetBlackboardBoolean(Keys.HasDestination, true)
                    Tree:SetBlackboardBoolean(Keys.SlotReserved, true)
                else
                    Entry.WesternWaitingFor = Target and Target.Id or "없음"
                end
            else
                local Exclude = {}
                if LastFacilityId then Exclude[LastFacilityId] = true end
                for Id, Until in pairs(FailedUntil) do
                    if Until > Town.Clock then Exclude[Id] = true end
                end
                local Target, Waypoints = Town.ReserveRandom(Entry, Exclude, 12)
                if Target and Waypoints and #Waypoints > 0 then
                    Entry.WesternWaitingFor, Entry.WesternFault = nil, nil
                    Tree:SetBlackboardVector(Keys.Destination, Waypoints[1])
                    Tree:SetBlackboardBoolean(Keys.ActionComplete, false)
                    Tree:SetBlackboardBoolean(Keys.HasDestination, true)
                    Tree:SetBlackboardBoolean(Keys.SlotReserved, true)
                else
                    Entry.WesternWaitingFor = "없음"
                end
            end
        end
    end
    if Tree:GetBlackboardBoolean(Keys.UseFacility) then
        if Entry.WesternWaypoints and #Entry.WesternWaypoints > 1 then
            table.remove(Entry.WesternWaypoints, 1)
            Tree:SetBlackboardBoolean(Keys.ActionComplete, true)
            Play(Walk)
        else
            Entry.WesternWaypoints = nil
            if not ActionStarted then
                local Job = Town.Jobs[Entry.Id]
                local Animation, Loop, Phase = Town.Start(Entry)
                ActionStarted = Animation ~= nil
                if Animation then
                    if Job then LastFacilityId = Job.Facility.Id end
                    Play(Animation, Loop, Phase)
                    return
                else
                    Tree:SetBlackboardBoolean(Keys.ActionComplete, true)
                end
            end
            if ActionStarted then
                local Finished = Town.Advance(Entry, DeltaTime)
                if Finished == nil or Finished then
                    Tree:SetBlackboardBoolean(Keys.ActionComplete, true)
                else
                    local Animation, Loop, Phase = Town.JobAnimation(Entry)
                    if Animation then Play(Animation, Loop, Phase) end
                end
            end
        end
    elseif Tree:IsPatrolMoving() or (Entry.WesternWaypoints and #Entry.WesternWaypoints > 0 and not ActionStarted) then
        Play(Walk)
    else
        Play(Idle)
    end
end

function Tick(DeltaTime)
    local Success, Failure = pcall(UpdateResident, DeltaTime)
    if not Success then
        ActionStarted, LastAnimation = false, nil
        if Town and Entry then
            pcall(Town.FailEntry, Entry, Actor:GetName() .. " 주민 행동", Failure)
            if Mesh then pcall(Play, Idle) end
            NextAttempt = Town.Clock + 1
        elseif Town then
            Town.ReportFailure(Actor:GetName() .. " 주민 초기화", Failure)
        end
    end
end

function EndPlay()
    if Entry and Town then Town.Release(Entry) end
end
