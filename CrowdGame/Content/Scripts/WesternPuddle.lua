local RippleLifetime = 0.85
local RippleMinDiameter = 0.20
local RippleMaxDiameter = 1.18
local StepDistance = 0.44
local MaxRippleCount = 8
local InteractionRippleInterval = 0.75
local LakeInteractionIds = {
    LakeWaterFetch = true,
    LakeWashFace = true,
}

local Ripples = {}
local Trackers = {}
local InteractionTimers = {}
local Surface
local Clock = 0

local function ShoreRadius(Angle)
    return 0.86 + 0.06 * math.sin(Angle * 2.0 + 0.4)
        + 0.05 * math.cos(Angle * 3.0)
        + 0.03 * math.sin(Angle * 5.0)
end

local function NormalizePoint(Position)
    local Center, Scale = Surface.Location, Surface.Scale
    local OffsetX, OffsetY = Position.x - Center.x, Position.y - Center.y
    local LocalX = 2.0 * OffsetX / math.max(Scale.x, 0.001)
    local LocalY = 2.0 * OffsetY / math.max(Scale.y, 0.001)
    local Distance = math.sqrt(LocalX * LocalX + LocalY * LocalY)
    local Angle = math.atan2(LocalY, LocalX)
    return OffsetX, OffsetY, Distance, ShoreRadius(Angle)
end

local function UpdateRipple(Ripple, DeltaTime)
    if not Ripple.Age then return end
    Ripple.Age = Ripple.Age + DeltaTime
    if Ripple.Age >= RippleLifetime then
        Ripple.Mesh:SetHiddenInGame(true)
        Ripple.Age = nil
        return
    end

    local Progress = Ripple.Age / RippleLifetime
    local Diameter = RippleMinDiameter + (RippleMaxDiameter - RippleMinDiameter) * Progress
    Ripple.Pose.Scale = Vector.new(Diameter, Diameter, 1)
    Ripple.Actor:SetActorTransform(Ripple.Pose)
end

local function StartRippleAtOffset(OffsetX, OffsetY, Distance, Shore)
    local Chosen
    for _, Ripple in ipairs(Ripples) do
        if not Ripple.Age then
            Chosen = Ripple
            break
        end
    end
    if not Chosen then
        -- Recycle the oldest active ripple when the lake is busy.
        for _, Ripple in ipairs(Ripples) do
            if not Chosen or (Ripple.Age or 0) > (Chosen.Age or 0) then
                Chosen = Ripple
            end
        end
    end
    if not Chosen then return false end

    local SafeMargin = math.max(0.15, Shore - 0.16)
    local Fraction = math.min(1.0, SafeMargin / math.max(Distance, 0.0001))
    local Center = Surface.Location
    Chosen.Pose = Chosen.Actor:GetActorTransform()
    Chosen.Pose.Location = Vector.new(
        Center.x + OffsetX * Fraction,
        Center.y + OffsetY * Fraction,
        Center.z + 0.008)
    Chosen.Age = 0
    UpdateRipple(Chosen, 0)
    Chosen.Mesh:SetHiddenInGame(false)
    return true
end

local function SpawnRippleAtWorld(WorldPosition)
    if not Surface then return false end
    local OffsetX, OffsetY, Distance, Shore = NormalizePoint(WorldPosition)
    if Distance > Shore * 1.15 then return false end
    return StartRippleAtOffset(OffsetX, OffsetY, Distance, Shore)
end

local function IsInsideLake(WorldPosition)
    if not Surface then return false end
    local _, _, Distance, Shore = NormalizePoint(WorldPosition)
    return Distance <= Shore * 0.94
end

local function TrackActor(Key, TargetActor)
    if not TargetActor or (TargetActor.IsValid and not TargetActor:IsValid()) then
        Trackers[Key] = nil
        return
    end
    local Capsule = TargetActor:GetComponentByClass("UCapsuleComponent")
    if not Capsule or Capsule:GetCollisionMode() == 0 then
        Trackers[Key] = nil
        return
    end

    local Position = TargetActor:GetActorLocation()
    local OffsetX, OffsetY, Distance, Shore = NormalizePoint(Position)
    local Feet = Position.z - Capsule:GetCapsuleHalfHeight()
    local VelZ = TargetActor.Velocity and math.abs(TargetActor.Velocity.z) or 0
    -- Allow deeper wade depth across the larger lake basin.
    if Distance > Shore * 0.94 or math.abs(Feet - Surface.Location.z) > 0.42 or VelZ > 0.75 then
        Trackers[Key] = nil
        return
    end

    local State = Trackers[Key]
    if not State then
        Trackers[Key] = {LastPosition = Position, StepTravel = 0}
        StartRippleAtOffset(OffsetX, OffsetY, Distance, Shore)
        return
    end

    local Travel = math.sqrt((Position.x - State.LastPosition.x)^2 + (Position.y - State.LastPosition.y)^2)
    State.StepTravel = State.StepTravel + Travel
    if State.StepTravel >= StepDistance then
        State.StepTravel = State.StepTravel % StepDistance
        StartRippleAtOffset(OffsetX, OffsetY, Distance, Shore)
    end
    State.LastPosition = Position
end

local function UpdateLakeInteractionRipples()
    local Town = Shared and Shared.Western
    if not Town or not Town.Jobs then return end
    for Id, Job in pairs(Town.Jobs) do
        local Facility = Job and Job.Facility
        local Owner = Job and (Job.Owner or (Facility and Facility.User))
        if Job and Job.Started and Facility and LakeInteractionIds[Facility.Id]
            and Owner and Owner.Actor and (not Owner.Actor.IsValid or Owner.Actor:IsValid()) then
            local NextTime = InteractionTimers[Id] or 0
            if Clock >= NextTime then
                InteractionTimers[Id] = Clock + InteractionRippleInterval
                local Pos = Owner.Actor:GetActorLocation()
                local Center = Surface.Location
                -- Push the splash slightly toward the lake center from the shoreline character.
                local DirX, DirY = Center.x - Pos.x, Center.y - Pos.y
                local Len = math.sqrt(DirX * DirX + DirY * DirY)
                if Len > 0.001 then
                    local Splash = Vector.new(
                        Pos.x + (DirX / Len) * 0.85,
                        Pos.y + (DirY / Len) * 0.85,
                        Center.z)
                    SpawnRippleAtWorld(Splash)
                end
            end
        else
            InteractionTimers[Id] = nil
        end
    end
end

function BeginPlay()
    Surface = Actor:GetActorTransform()
    Ripples = {}
    Trackers = {}
    InteractionTimers = {}
    Clock = 0
    for Index = 1, MaxRippleCount do
        local RippleActor = World.FindActor("WesternPuddle_Ripple" .. Index)
        if RippleActor then
            local Mesh = RippleActor:GetComponentByClass("UStaticMeshComponent")
            if Mesh then
                Ripples[#Ripples + 1] = {Actor = RippleActor, Mesh = Mesh}
            end
        end
    end
    if Shared then
        Shared.WesternLake = {
            IsInside = IsInsideLake,
            SpawnRipple = SpawnRippleAtWorld,
            GetSurface = function() return Surface end,
            GetRippleCount = function() return #Ripples end,
        }
    end
end

function Tick(DeltaTime)
    if not Surface then return end
    Clock = Clock + DeltaTime
    for _, Ripple in ipairs(Ripples) do UpdateRipple(Ripple, DeltaTime) end

    if Shared and Shared.Round and Shared.Round.State ~= "Playing" then
        Trackers = {}
        return
    end

    local Player = World.FindActor("Player")
    TrackActor("Player", Player)

    local Town = Shared and Shared.Western
    if Town and Town.Residents then
        for _, Resident in ipairs(Town.Residents) do
            if Resident and Resident.Actor then
                TrackActor("Resident_" .. tostring(Resident.Id), Resident.Actor)
            end
        end
    end

    UpdateLakeInteractionRipples()
end
