local Entry, Mesh, Tree, Town
local Step, LastAnimation, ActionStarted = 0, nil, false
local LastState, FailedFacilities = 0, {}
local Idle = "Animations/ActionAdventure/idle.masset"
local Walk = "Animations/ActionAdventure/walking.masset"

local function Play(Path, Loop)
    if LastAnimation == Path then return end
    LastAnimation = Path
    Entry.Animation, Entry.AnimationLoop, Entry.AnimationRate = Path, Loop ~= false, 1
    Entry.AnimationId = (Entry.AnimationId or 0) + 1
    Mesh:PlayAnimation(Path, Loop ~= false, 1)
end

local function Initialize()
    Town = Shared.Western
    if not Town or not Town.Ready or not Shared.Game then return false end
    local Name = Actor:GetName()
    local Home = assert(Town.ResidentHomes[Name], "Unknown western resident: " .. Name)
    Entry = Shared.Game.Register(Actor, "NPC")
    Entry.WesternHome = Home
    Entry.WesternIndex = Town.ResidentIndices[Name]
    table.insert(Town.Residents, Entry)
    table.sort(Town.Residents, function(A, B) return A.WesternIndex < B.WesternIndex end)
    Mesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"))
    Tree = assert(Actor:StartPatrolStateTree(Vector.new(0, 0, 0), Vector.new(0, 0, 0), Vector.new(0, 0, 0)))
    assert(Tree:StartResidentRoutine(), "Cannot start resident StateTree")
    Entry.WesternTree = Tree
    Entry.OnDown = function()
        Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
        Tree:SetPatrolPaused(true)
        Town.Release(Entry)
        Town.DropCargo(Entry)
        Play(Shared.Config.Anim.Down, false)
    end
    Entry.OnGetUp = function()
        Tree:SetPatrolPaused(false)
        LastAnimation = nil
    end
    Entry.OnSlapped = function()
        Tree:SetBlackboardBoolean(Town.Keys.Interrupted, true)
    end
    Play(Idle)
    return true
end

function BeginPlay()
    -- The authored actor keeps its editor transform. Its routine starts once
    -- the scene script has connected facilities and built navigation.
    Initialize()
end

function Tick(DeltaTime)
    if not Entry and not Initialize() then return end
    if Shared.Game.IsDown(Entry) then return end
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
    Tree:SetBlackboardBoolean(Keys.Carrying, Entry.WesternCargo ~= nil)
    Tree:SetBlackboardBoolean(Keys.EventPending, Entry.WesternEvent ~= nil)
    if State == 5 or State == 6 or State == 7 or State == 8 then
        Town.Release(Entry)
        ActionStarted = false
        Tree:SetBlackboardBoolean(Keys.SlotReserved, false)
    end
    if State == 1 and not Tree:GetBlackboardBoolean(Keys.HasDestination)
        and Town.Clock >= (Entry.WesternDepartAt or 0) then
        Step = Step + 1
        local Target = Entry.FollowTarget and {
            Id = "Follow", Kind = "Follow", Position = Entry.FollowTarget.Actor:GetActorLocation(),
            Duration = 0.5, Animation = Idle, Public = true
        } or Town.Choose(Entry, Entry.WesternHome, Step)
        if Town.Reserve(Entry, Target) then
            Tree:SetBlackboardVector(Keys.Destination, Target.Position)
            Tree:SetBlackboardBoolean(Keys.ActionComplete, false)
            Tree:SetBlackboardBoolean(Keys.HasDestination, true)
            Tree:SetBlackboardBoolean(Keys.SlotReserved, true)
        end
    end
    if Tree:GetBlackboardBoolean(Keys.UseFacility) then
        if not ActionStarted then
            local Animation = Town.Start(Entry)
            ActionStarted = Animation ~= nil
            if Animation then Play(Animation) else Tree:SetBlackboardBoolean(Keys.ActionComplete, true) end
        end
        if ActionStarted then
            local Finished = Town.Advance(Entry, DeltaTime)
            if Finished == nil or Finished then
                Tree:SetBlackboardBoolean(Keys.ActionComplete, true)
                Entry.WesternEvent = nil
            end
        end
    elseif Tree:IsPatrolMoving() then
        Play(Entry.WesternCargo and "Animations/Farming/holding walk.masset" or Walk)
    else
        Play(Idle)
    end
end

function EndPlay()
    if Entry and Town then Town.Release(Entry) Town.DropCargo(Entry) end
end
