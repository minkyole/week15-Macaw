-- Isolated NPC routine for WesternInteractionTest.
local Entry, Mesh, Tree, Town
local Step, LastAnimation, ActionStarted = 0, nil, false
local LastPhase, LastLoop
local LastState, FailedFacilities = 0, {}
local Initialized, NextAttempt = false, 0
local AngryLeft, AngryStarted = 0, false
local GetUpLeft, GetUpStarted = 0, false
local Idle = "Animations/ActionAdventure/idle.masset"
local Walk = "Animations/ActionAdventure/walking.masset"

local function Play(Path, Loop, Phase, Immediate)
    Path = Town.AnimationFor(Entry, Path)
    if LastAnimation == Path and LastPhase == Phase and LastLoop == Loop then return end
    if not Immediate and Mesh.BeginAnimationBlend then Mesh:BeginAnimationBlend(0.18) end
    assert(Mesh:PlayAnimation(Path, Loop ~= false, 1), "Cannot play test animation: " .. Path)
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
    local Registered = false
    for _, Resident in ipairs(Town.Residents) do if Resident == Entry then Registered = true end end
    if not Registered then table.insert(Town.Residents, Entry) end
    table.sort(Town.Residents, function(A, B) return A.WesternIndex < B.WesternIndex end)
    Mesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"))
    Tree = Tree or assert(Actor:StartPatrolStateTree(Vector.new(0, 0, 0), Vector.new(0, 0, 0), Vector.new(0, 0, 0)))
    assert(Tree:StartResidentRoutine(), "Cannot start resident StateTree")
    Entry.WesternTree = Tree
    Entry.OnWesternFacilityYieldAnimation = function(Animation, Loop)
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
        Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        Tree:SetPatrolPaused(true)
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
        Tree:SetPatrolPaused(false)
        LastAnimation = nil
    end
    Entry.OnSlapped = function()
        if Town.Social then Town.Social.CancelEntry(Entry, "피격") end
        Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
    end
    Play(Idle)
    Initialized = true
    return true
end

function BeginPlay()
    -- The authored actor keeps its editor transform. Its routine starts once
    -- the scene script has connected facilities and built navigation.
    Initialized = false
end

local function UpdateResident(DeltaTime)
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
    local Keys, State = Town.Keys, Tree:GetStateTreeState()
    if State == 7 and LastState ~= 7 then
        local Job = Town.Jobs[Entry.Id]
        local FacilityId = Job and Job.Facility.Id or "Unknown"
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
    if State == 5 or State == 6 or State == 7 or State == 8 then
        Town.Release(Entry)
        ActionStarted = false
        Tree:SetBlackboardBoolean(Keys.SlotReserved, false)
    end
    if State == 1 and not Tree:GetBlackboardBoolean(Keys.HasDestination)
        and Town.Clock >= math.max(NextAttempt, Entry.WesternDepartAt or 0) then
        -- The latest event/partner assignment is already reflected below.
        -- A previous interrupt must not cancel the destination selected now.
        Tree:SetBlackboardBoolean(Keys.Interrupted, false)
        NextAttempt = Town.Clock + 0.5
        local Specific = Entry.WesternEvent or Entry.WesternNext or Entry.WesternPlan
            or Entry.WesternSocial or Entry.WesternRecovery
            or (Entry.WesternSocialRoute and Entry.WesternSocialRoute[1])
        for Offset = 1, Specific and 1 or 3 do
            local Candidate = Step + Offset
            local Target = Town.Choose(Entry, Entry.WesternHome, Candidate)
            if Town.Reserve(Entry, Target) then
                if not Specific then Step = Candidate end
                if Entry.WesternNext == Target.Id then Entry.WesternNext = nil end
                -- Cooperative selection may replace the requested station with
                -- an assigned partner slot or a recovery point.
                Target = Town.Jobs[Entry.Id].Facility
                Entry.WesternWaitingFor, Entry.WesternFault = nil, nil
                Tree:SetBlackboardVector(Keys.Destination, Target.Position)
                Tree:SetBlackboardBoolean(Keys.ActionComplete, false)
                Tree:SetBlackboardBoolean(Keys.HasDestination, true)
                Tree:SetBlackboardBoolean(Keys.SlotReserved, true)
                break
            end
            Entry.WesternWaitingFor = Target and Target.Id or "없음"
        end
    end
    if Tree:GetBlackboardBoolean(Keys.UseFacility) then
        if not ActionStarted then
            local Animation, Loop, Phase = Town.Start(Entry)
            ActionStarted = Animation ~= nil
            if Animation then Play(Animation, Loop, Phase) else Tree:SetBlackboardBoolean(Keys.ActionComplete, true) end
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
    elseif Tree:IsPatrolMoving() then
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
