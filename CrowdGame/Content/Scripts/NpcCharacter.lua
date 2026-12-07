-- Village120과 WesternDesertTown의 NPC_01은 State Tree로 순찰합니다. 다른 NPC는 기존 제자리 동작을 사용합니다.
-- AI 팀원이 State Tree로 바꿀 때도 아래 "계약"은 그대로 지켜 주세요(팀 공유 페이지 "CrowdGame 구현 정리"의 팀 계약).
--   1. BeginPlay에서 Shared.Game.Register(Actor, "NPC")로 등록한다.
--   2. Entry.OnDown / OnGetUp / OnSlapped 콜백을 채운다. 쓰러진 동안(Shared.Game.IsDown(Entry))은 움직이지 않는다.
--   3. 시설은 Shared.Game.TryUseFacility / LeaveFacility로 잡고 놓는다(하이더와 같은 자리를 나눠 쓰기 때문).
--   4. Entry.OnMistakenShot은 제자리 분노 모션을 한 번 재생한다(오인 사격 반응).
--   5. 달리기, 점프, 따귀, 도발은 하지 않는다. 걷기 속도는 플레이어와 같은 1.55 m/s.

local IdleAnimation = "Animations/ActionAdventure/idle.masset"
local Loops = {
    IdleAnimation,
    "Animations/ActionAdventure/idle (2).masset",
    "Animations/ActionAdventure/idle (3).masset",
    "Animations/ActionAdventure/idle (4).masset",
    "Animations/ActionAdventure/idle (5).masset",
    "Animations/FemaleLocomotion/idle.masset",
    "Characters/Ch38_nonPBR/Animations/idle.masset",
    "Animations/Capoeira/ginga variation 1.masset",
    "Animations/Capoeira/ginga variation 3.masset",
}

local Entry
local Mesh
local Loop
local Rate
local OneShot = false  -- 한 번 재생하는 동작(따귀 반응, 일어나기)이 끝나면 반복 애니메이션으로 돌아갑니다.
-- 전용 서버는 애니메이션 시간을 흘리지 않을 수 있어 "재생 중" 판정만 믿으면 NPC가 동작 중에 멈춥니다. 이 시간이 지나면 끝난 것으로 봅니다.
local OneShotLimit = 3.0
local OneShotLeft = 0
local OneShotStarted = false
local AngryAfterGetUp = false
local WorkRange = 0.5  -- 맵에서 시설 자리 위에 놓인 NPC는 그 자리를 잡고 시설 동작(농사일 등)을 반복합니다.
local Patrol
local PatrolWalking = false
local PendingWesternRoam = false
local WesternRoam = false
local RoamActionStarted = false
local RoamNextAttempt = 0
local RoamLastFacilityId = nil
local RoamFailedUntil = {}
local RoamLastAnim, RoamLastPhase, RoamLastLoop
local WalkAnimation = "Animations/ActionAdventure/walking.masset"
local Working = false  -- 시설 동작을 반복 애니메이션으로 쓰는 중인지

local function PlayWestern(Town, Path, Looping, Phase, Immediate)
    local Resolved = Town.AnimationFor(Entry, Path)
    local LoopFlag = Looping ~= false
    if RoamLastAnim == Resolved and RoamLastPhase == Phase and RoamLastLoop == LoopFlag then return end
    if not Immediate and Mesh.BeginAnimationBlend then Mesh:BeginAnimationBlend(0.18) end
    local Played = Mesh:PlayAnimation(Resolved, LoopFlag, 1)
    if not Played and Resolved ~= Path then
        Resolved = Path
        Played = Mesh:PlayAnimation(Resolved, LoopFlag, 1)
    end
    if not Played then
        Resolved = IdleAnimation
        LoopFlag = true
        Mesh:PlayAnimation(Resolved, true, 1)
    end
    RoamLastAnim, RoamLastPhase, RoamLastLoop = Resolved, Phase, LoopFlag
    Entry.Animation, Entry.AnimationLoop, Entry.AnimationRate = Resolved, LoopFlag, 1
    Entry.AnimationId = (Entry.AnimationId or 0) + 1
end

local function UpdateWesternRoam(DeltaTime)
    local Town = Shared.Western
    if not Town or not Town.Ready or not Patrol then return end
    local Keys, State = Town.Keys, Patrol:GetStateTreeState()
    if State == 7 then
        local Job = Town.Jobs[Entry.Id]
        if Job and Job.Facility then
            RoamFailedUntil[Job.Facility.Id] = Town.Clock + 20
        end
    end
    Patrol:SetBlackboardBoolean(Keys.Carrying, false)
    Patrol:SetBlackboardBoolean(Keys.EventPending, false)
    local ActiveJob = Town.Jobs[Entry.Id]
    if ActiveJob and not RoamActionStarted and ActiveJob.Facility.User and ActiveJob.Facility.User ~= Entry then
        Town.Release(Entry)
        Patrol:SetBlackboardBoolean(Keys.Interrupted, true)
        ActiveJob = nil
    end
    local HasPendingWaypoints = ActiveJob ~= nil and Entry.WesternWaypoints ~= nil and #Entry.WesternWaypoints > 0
    if State == 7 or State == 8 then
        Town.Release(Entry)
        RoamActionStarted = false
        Patrol:SetBlackboardBoolean(Keys.SlotReserved, false)
    elseif (State == 5 or State == 6) and not HasPendingWaypoints then
        Town.Release(Entry)
        RoamActionStarted = false
        Patrol:SetBlackboardBoolean(Keys.SlotReserved, false)
    end
    if State == 1 and not Patrol:GetBlackboardBoolean(Keys.HasDestination) then
        ActiveJob = Town.Jobs[Entry.Id]
        if ActiveJob and Entry.WesternWaypoints and #Entry.WesternWaypoints > 0
            and (not ActiveJob.Facility.User or ActiveJob.Facility.User == Entry) then
            Patrol:SetBlackboardBoolean(Keys.Interrupted, false)
            Patrol:SetBlackboardVector(Keys.Destination, Entry.WesternWaypoints[1])
            Patrol:SetBlackboardBoolean(Keys.ActionComplete, false)
            Patrol:SetBlackboardBoolean(Keys.HasDestination, true)
            Patrol:SetBlackboardBoolean(Keys.SlotReserved, true)
        elseif Town.Clock >= RoamNextAttempt then
            Patrol:SetBlackboardBoolean(Keys.Interrupted, false)
            RoamNextAttempt = Town.Clock + 0.5
            local Exclude = {}
            if RoamLastFacilityId then Exclude[RoamLastFacilityId] = true end
            for Id, Until in pairs(RoamFailedUntil) do
                if Until > Town.Clock then Exclude[Id] = true end
            end
            local Target, Waypoints = Town.ReserveRandom(Entry, Exclude, 12)
            if Target and Waypoints and #Waypoints > 0 then
                Patrol:SetBlackboardVector(Keys.Destination, Waypoints[1])
                Patrol:SetBlackboardBoolean(Keys.ActionComplete, false)
                Patrol:SetBlackboardBoolean(Keys.HasDestination, true)
                Patrol:SetBlackboardBoolean(Keys.SlotReserved, true)
            end
        end
    end
    if Patrol:GetBlackboardBoolean(Keys.UseFacility) then
        if Entry.WesternWaypoints and #Entry.WesternWaypoints > 1 then
            table.remove(Entry.WesternWaypoints, 1)
            Patrol:SetBlackboardBoolean(Keys.ActionComplete, true)
            PlayWestern(Town, WalkAnimation, true)
        else
            Entry.WesternWaypoints = nil
            if not RoamActionStarted then
                local Job = Town.Jobs[Entry.Id]
                local Animation, Looping, Phase = Town.Start(Entry)
                RoamActionStarted = Animation ~= nil
                if Animation then
                    if Job then RoamLastFacilityId = Job.Facility.Id end
                    PlayWestern(Town, Animation, Looping, Phase)
                    return
                else
                    Patrol:SetBlackboardBoolean(Keys.ActionComplete, true)
                end
            end
            if RoamActionStarted then
                local Finished = Town.Advance(Entry, DeltaTime)
                if Finished == nil or Finished then
                    Patrol:SetBlackboardBoolean(Keys.ActionComplete, true)
                else
                    local Animation, Looping, Phase = Town.JobAnimation(Entry)
                    if Animation then PlayWestern(Town, Animation, Looping, Phase) end
                end
            end
        end
    elseif Patrol:IsPatrolMoving() or (Entry.WesternWaypoints and #Entry.WesternWaypoints > 0 and not RoamActionStarted) then
        PlayWestern(Town, WalkAnimation, true)
    else
        PlayWestern(Town, IdleAnimation, true)
    end
end

-- 지금 서 있는 시설 자리를 잡으면 그 시설 동작을 반복 애니메이션으로 씁니다.
-- 자리를 못 잡았는데(쓰러지거나 작업이 중단되어 자리를 벗어남) 시설 동작이 남아 있으면 기본 대기 동작으로 바꿉니다.
-- 엔진 CharacterMovement 컴포넌트를 찾거나 붙이고 턱 높이·경사를 플레이어와 같은 값(Config.CharacterMovement)으로 맞춥니다.
-- 두 번째 반환값은 이번에 새로 붙였는지입니다. 순찰이 붙인 컴포넌트는 이미 있으므로 false입니다.
local function CharacterMovement()
    local Movement, Created = Actor:AddCharacterMovement()
    if Movement then Movement:ConfigureCharacterMovement(Shared.Config.CharacterMovement) end
    return Movement, Created
end

local function TakeWorkSlot()
    local Slot = Shared.Game.TryUseFacility(Entry, WorkRange)
    if Slot then
        Loop = Slot.Animation
        Rate = 1
        Working = true
    elseif Working then
        Loop = IdleAnimation
        Working = false
    end
end

local function PlayAnimation(Path, Looping, PlayRate)
    Entry.Animation, Entry.AnimationLoop, Entry.AnimationRate = Path, Looping, PlayRate
    Entry.AnimationId = (Entry.AnimationId or 0) + 1
    if not Entry.Ragdoll then
        Mesh:PlayAnimation(Path, Looping, PlayRate)
    end
end

local function PlayLoop()
    OneShot = false
    PatrolWalking = false
    PlayAnimation(Loop, true, Rate)
end

local function PlayOnce(Path, Limit)
    if Patrol then Patrol:SetPatrolPaused(true) end
    OneShot = true
    OneShotLeft = Limit or OneShotLimit
    OneShotStarted = false
    PlayAnimation(Path, false, 1)
end

local Removed = false

function BeginPlay()
    -- Replicated client meshes are animated by PlayerController snapshots, never local AI.
    if World.GetNetMode and World.GetNetMode() == "Client" then Removed = true; return end
    local Config = assert(Shared.Config, "Game Mode must be the first actor in the map.")
    -- 로비에서 NPC 수를 줄였으면 남길 목록에 없는 NPC는 등록하지 않고 사라집니다.
    if Shared.NpcKeep and not Shared.NpcKeep[Actor:GetName()] then
        Removed = true
        World.DestroyActor(Actor)
        return
    end
    Mesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"), "The NPC needs a skeletal mesh.")
    Loop = Loops[math.random(#Loops)]
    Rate = 0.9 + math.random() * 0.2

    Entry = Shared.Game.Register(Actor, "NPC")

    Entry.OnWesternFacilityYieldAnimation = function(Animation, Looping)
        RoamActionStarted = false
        PlayWestern(Shared.Western, Animation, Looping, "YieldFacility")
    end
    Entry.OnFacilityTaken = function()
        if WesternRoam then
            RoamActionStarted = false
            PlayWestern(Shared.Western, IdleAnimation, true, nil, true)
        elseif not OneShot then
            Loop, Rate, Working = IdleAnimation, 1, false
            PlayLoop()
        end
    end
    Entry.OnMistakenShot = function()
        if OneShot and Entry.Animation == Config.Anim.Angry then return end
        if WesternRoam and Shared.Western then
            Patrol:SetBlackboardBoolean(Shared.Western.Keys.Interrupted, true)
            Shared.Western.Release(Entry)
            RoamActionStarted, RoamLastAnim = false, nil
        end
        PlayOnce(Config.Anim.Angry, Config.NpcAngryTime)
    end
    Entry.OnDown = function()
        AngryAfterGetUp = false
        if WesternRoam and Shared.Western then
            Patrol:SetBlackboardBoolean(Shared.Western.Keys.Interrupted, true)
            Shared.Western.Release(Entry)
            RoamActionStarted = false
            RoamLastAnim = nil
        end
        if Patrol then Patrol:SetPatrolPaused(true) end
        OneShot = false
        PlayAnimation(Config.Anim.Down, false, 1)
    end
    Entry.OnAttack = function(_, Target)
        local Offset = Target.Actor:GetActorLocation() - Actor:GetActorLocation()
        local Pose = Actor:GetActorTransform()
        Pose.Rotation = Quat.new(Vector.new(0, 0, 1), math.atan2(Offset.y, Offset.x))
        Actor:SetActorTransform(Pose)
        PlayOnce(Config.Anim.Slap)
    end
    Entry.OnGetUp = function()
        RoamLastAnim = nil
        AngryAfterGetUp = Entry.AngryAfterRecovery == true
        Entry.AngryAfterRecovery = nil
        if not Patrol and not AngryAfterGetUp then TakeWorkSlot() end
        PlayOnce(Config.Anim.GetUp)
    end
    Entry.OnSlapped = function()
        if WesternRoam and Shared.Western then
            Patrol:SetBlackboardBoolean(Shared.Western.Keys.Interrupted, true)
            Shared.Western.Release(Entry)
            RoamActionStarted = false
            RoamLastAnim = nil
        end
        if not Shared.Game.IsDown(Entry) then
            PlayOnce(Config.Anim.SlapReact)
        end
    end

    local MapName = World.GetName()
    if MapName == "WesternDesertTown" then
        Loop = IdleAnimation
        PendingWesternRoam = true
    elseif Actor:GetName() == "NPC_01" and MapName == "Village120" then
        Loop = IdleAnimation
        Patrol = Actor:StartPatrolStateTree(
            Vector.new(-2, 0, 0),
            Vector.new(-2, -2, 0),
            Vector.new(0, 0, 0))
        if Patrol then CharacterMovement() end
    end
    if not Patrol and not PendingWesternRoam then TakeWorkSlot() end
    PlayLoop()
end

function Tick(DeltaTime)
    if Removed or Entry == nil then
        return
    end
    if PendingWesternRoam and Shared.Western and Shared.Western.Ready then
        PendingWesternRoam = false
        Patrol = Actor:StartPatrolStateTree(
            Vector.new(0, 0, 0), Vector.new(0, 0, 0), Vector.new(0, 0, 0))
        if Patrol and Patrol:StartResidentRoutine() then
            CharacterMovement()
            WesternRoam = true
            Entry.WesternRoamer = true
            Entry.WesternTree = Patrol
            RoamNextAttempt = Shared.Western.Clock + math.random() * 1.5
        else
            Patrol = nil
            TakeWorkSlot()
        end
    end
    if Entry.WesternFacilityYield and Shared.Game.UpdateWesternFacilityYield(Entry, DeltaTime) then return end
    if Shared.Game.IsDown(Entry) then return end
    if not OneShot and Shared.Game.TryNpcAttack(Entry) then return end
    if OneShot then
        OneShotLeft = OneShotLeft - DeltaTime
        local Playing = Mesh:IsAnimationPlaying()
        if Playing then OneShotStarted = true end
        if (OneShotStarted and not Playing) or OneShotLeft <= 0 then
            if AngryAfterGetUp then
                AngryAfterGetUp = false
                Entry.OnMistakenShot()
                return
            end
            RoamLastAnim = nil
            if not Patrol then TakeWorkSlot() end
            PlayLoop()
            if Patrol then Patrol:SetPatrolPaused(false) end
        end
    end
    if WesternRoam and not OneShot then
        local Ok, Err = pcall(UpdateWesternRoam, DeltaTime)
        if not Ok and Shared.Western then
            RoamActionStarted, RoamLastAnim = false, nil
            pcall(Shared.Western.Release, Entry)
            RoamNextAttempt = Shared.Western.Clock + 1.0
        end
        return
    end
    if Working and not Entry.Facility and not OneShot then
        TakeWorkSlot()
        PlayLoop()
    end
    if Patrol and not OneShot then
        local Moving = Patrol:IsPatrolMoving()
        if Moving and not PatrolWalking then
            PatrolWalking = true
            PlayAnimation(WalkAnimation, true, 1)
        elseif not Moving and PatrolWalking then
            PlayLoop()
        end
    end
end

function EndPlay()
    if WesternRoam and Shared.Western and Entry then
        Shared.Western.Release(Entry)
    end
end
