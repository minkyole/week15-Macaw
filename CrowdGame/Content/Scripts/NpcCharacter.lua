-- Village120의 NPC_01은 State Tree로 순찰합니다. 다른 NPC는 기존 제자리 동작을 사용합니다.
-- AI 팀원이 State Tree로 바꿀 때도 아래 "계약"은 그대로 지켜 주세요(팀 공유 페이지 "CrowdGame 구현 정리"의 팀 계약).
--   1. BeginPlay에서 Shared.Game.Register(Actor, "NPC")로 등록한다.
--   2. Entry.OnDown / OnGetUp / OnSlapped 콜백을 채운다. 쓰러진 동안(Shared.Game.IsDown(Entry))은 움직이지 않는다.
--   3. 시설은 Shared.Game.TryUseFacility / LeaveFacility로 잡고 놓는다(하이더와 같은 자리를 나눠 쓰기 때문).
--   4. Entry.FollowTarget이 있으면 그 헌터를 따라간다(오인 사격 반응).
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
local WorkRange = 0.5  -- 맵에서 시설 자리 위에 놓인 NPC는 그 자리를 잡고 시설 동작(농사일 등)을 반복합니다.
local Patrol
local PatrolWalking = false
local WalkAnimation = "Animations/ActionAdventure/walking.masset"

-- 지금 서 있는 시설 자리를 잡으면 그 시설 동작을 반복 애니메이션으로 씁니다.
local function TakeWorkSlot()
    local Slot = Shared.Game.TryUseFacility(Entry, WorkRange)
    if Slot then
        Loop = Slot.Animation
        Rate = 1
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

local function PlayOnce(Path)
    if Patrol then Patrol:SetPatrolPaused(true) end
    OneShot = true
    PlayAnimation(Path, false, 1)
end

local Removed = false

function BeginPlay()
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

    Entry.OnDown = function()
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
        if not Patrol then TakeWorkSlot() end
        PlayOnce(Config.Anim.GetUp)
    end
    Entry.OnSlapped = function()
        if not Shared.Game.IsDown(Entry) then
            PlayOnce(Config.Anim.SlapReact)
        end
    end

    if Actor:GetName() == "NPC_01" and World.GetName() == "Village120" then
        Loop = IdleAnimation
        Patrol = Actor:StartPatrolStateTree(
            Vector.new(-2, 0, 0),
            Vector.new(-2, -2, 0),
            Vector.new(0, 0, 0))
    end
    if not Patrol then TakeWorkSlot() end
    PlayLoop()
end

function Tick(DeltaTime)
    if Removed or Entry == nil then
        return
    end
    if Shared.Game.IsDown(Entry) then return end
    if not OneShot and Shared.Game.TryNpcAttack(Entry) then return end
    if OneShot and not Mesh:IsAnimationPlaying() then
        PlayLoop()
        if Patrol then Patrol:SetPatrolPaused(false) end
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
