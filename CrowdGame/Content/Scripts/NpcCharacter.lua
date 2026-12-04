-- 임시 NPC: 제자리에서 반복 애니메이션을 재생하고 판정 결과(쓰러짐, 따귀)에만 반응합니다.
-- AI 팀원이 State Tree로 바꿀 때도 아래 "계약"은 그대로 지켜 주세요(팀 공유 페이지 "CrowdGame 구현 정리"의 팀 계약).
--   1. BeginPlay에서 Shared.Game.Register(Actor, "NPC")로 등록한다.
--   2. Entry.OnDown / OnGetUp / OnSlapped 콜백을 채운다. 쓰러진 동안(Shared.Game.IsDown(Entry))은 움직이지 않는다.
--   3. 시설은 Shared.Game.TryUseFacility / LeaveFacility로 잡고 놓는다(하이더와 같은 자리를 나눠 쓰기 때문).
--   4. Entry.FollowTarget이 있으면 그 헌터를 따라간다(오인 사격 반응).
--   5. 달리기, 점프, 따귀, 도발은 하지 않는다. 걷기 속도는 플레이어와 같은 1.55 m/s.

local Loops = {
    "Animations/ActionAdventure/idle.masset",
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

local function PlayLoop()
    OneShot = false
    Mesh:PlayAnimation(Loop, true, Rate)
end

local function PlayOnce(Path)
    OneShot = true
    Mesh:PlayAnimation(Path, false, 1)
end

function BeginPlay()
    local Config = assert(Shared.Config, "Game Mode must be the first actor in the map.")
    Mesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"), "The NPC needs a skeletal mesh.")
    Loop = Loops[math.random(#Loops)]
    Rate = 0.9 + math.random() * 0.2

    Entry = Shared.Game.Register(Actor, "NPC")

    Entry.OnDown = function(_, _, _)
        OneShot = false
        Mesh:PlayAnimation(Config.Anim.Down, false, 1)
    end
    Entry.OnGetUp = function()
        PlayOnce(Config.Anim.GetUp)
    end
    Entry.OnSlapped = function()
        if not Shared.Game.IsDown(Entry) then
            PlayOnce(Config.Anim.SlapReact)
        end
    end

    PlayLoop()
end

function Tick(DeltaTime)
    if OneShot and not Mesh:IsAnimationPlaying() then
        PlayLoop()
    end
end
