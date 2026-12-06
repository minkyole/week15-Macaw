-- Continuous target-practice animation until cancelled. No score or combat damage.
local Town
local Shooting = {Stations = {}}
local Parked = Vector.new(0, 0, -1000)
local RoundMesh = "Meshes/ConferenceRoom/SM_Celling_Pipe_01/SM_Celling_Pipe_01.masset"
local MaterialFolder = "Meshes/WesternDesertTown/Material/"
local Iron = MaterialFolder .. "MI_IronCover.masset"
local Wood = MaterialFolder .. "MI_WoodDarkBrown.masset"
local MuzzleEffect = "Particles/GunImpact.masset"
local MuzzleOffset = Vector.new(0.248, 0, 0.065)
local MuzzleScale = Vector.new(0.11, 0.11, 0.11)
local MuzzleDuration = 0.11
local Up = Vector.new(0, 0, 1)
-- The recoil clip points along the hand bone's +Z, with +X pointing up.
local GripRotation = Quat.new(Vector.new(1, 0, 1), math.pi)
    * Quat.new(Up, math.rad(-22))
local Parts = {
    -- The straight pipe mesh ends at local X=0 and its bore is centered at Z=0.1.
    Barrel = {Offset = Vector.new(0.235, 0, 0.051), Scale = Vector.new(0.11, 0.14, 0.14),
        MeshPath = RoundMesh, Material = Iron},
    Cylinder = {Offset = Vector.new(0.083, 0, 0.012), Scale = Vector.new(0.051, 0.33, 0.33),
        MeshPath = RoundMesh, Material = Iron},
    Grip = {Offset = Vector.new(-0.023, 0, -0.023), Scale = Vector.new(0.052, 0.041, 0.12),
        Rotation = Quat.new(Vector.new(0, 1, 0), math.rad(19)), Material = Wood},
    Hammer = {Offset = Vector.new(-0.011, 0, 0.058), Scale = Vector.new(0.048, 0.023, 0.025),
        Material = Iron},
}

local function StopMuzzle(Station)
    if not Station.MuzzleUntil then return end
    Station.MuzzleUntil = nil
    local Muzzle = Station.Muzzle
    Muzzle.Particles:DeactivateSystem()
    Muzzle.Particles:ResetParticles()
end

local function Hide(Station)
    for _, Part in pairs(Station.Parts) do
        Part.Mesh:SetHiddenInGame(true)
        Part.Actor:SetActorLocation(Parked)
    end
    Station.ShotPending = nil
    StopMuzzle(Station)
end

local function StationFor(Id)
    if Shooting.Stations[Id] then return Shooting.Stations[Id] end
    local Station = {Parts = {}}
    for Name, Shape in pairs(Parts) do
        local PartName = "WesternShooting_" .. Id .. "_" .. Name
        local Part = assert(World.FindActor(PartName))
        local Mesh = assert(Part:GetComponentByClass("UStaticMeshComponent"))
        if Shape.MeshPath then
            Mesh:SetHiddenInGame(true)
            Part:SetActorLocation(Parked)
            local Pose = Transform.new()
            Pose.Location, Pose.Scale = Parked, Shape.Scale
            local RuntimeName = PartName .. "_Revolver"
            Part = World.FindActor(RuntimeName)
                or assert(World.SpawnStaticMesh(RuntimeName, Shape.MeshPath, Pose, false))
            Mesh = assert(Part:GetComponentByClass("UStaticMeshComponent"))
        end
        if Shape.Material then assert(Mesh:SetMaterial(Shape.Material)) end
        Station.Parts[Name] = {Actor = Part, Mesh = Mesh}
    end
    local LegacyFlash = World.FindActor("WesternShooting_" .. Id .. "_Flash")
    if LegacyFlash then
        LegacyFlash:GetComponentByClass("UStaticMeshComponent"):SetHiddenInGame(true)
        LegacyFlash:SetActorLocation(Parked)
    end
    local Target = World.FindActor("WesternShooting_" .. Id .. "_Target")
    Station.Target = Target and Target:GetComponentByClass("UBillboardTextComponent") or nil
    Shooting.Stations[Id] = Station
    Hide(Station)
    return Station
end

local function HandFor(Entry)
    local Mesh = Entry.Actor:GetComponentByClass("USkeletalMeshComponent")
    if not Mesh then return nil end
    if Entry.WesternGunHand then return Mesh:GetBoneWorldTransform(Entry.WesternGunHand), Mesh end
    for Index = -1, 9 do
        local Prefix = Index < 0 and "" or ("mixamorig" .. (Index == 0 and "" or Index) .. ":")
        local Bone = Prefix .. "RightHand"
        local Hand = Mesh:GetBoneWorldTransform(Bone)
        if Hand then
            Entry.WesternGunHand = Bone
            return Hand, Mesh
        end
    end
end

local function GunOrigin(Entry, Hand, Mesh, Rotation)
    if Entry.Kind ~= "Player" then return Hand.Location end
    local FingerBone = Entry.WesternGunHand .. "Middle1"
    local Knuckle = Mesh:GetBoneWorldTransform(FingerBone)
    if not Knuckle then return Hand.Location end
    -- Place the grip center between the wrist and the base of the fingers.
    local Palm = Hand.Location + (Knuckle.Location - Hand.Location) * 0.55
    return Palm - Rotation:RotateVector(Parts.Grip.Offset)
end

local function PlayMuzzle(Station, Id, Entry, Origin, Rotation)
    local Pose = Transform.new()
    Pose.Location = Origin + Rotation:RotateVector(MuzzleOffset)
    Pose.Rotation, Pose.Scale = Rotation, MuzzleScale
    if not Station.Muzzle then
        local Name = "WesternMuzzle_" .. Id
        local Actor = World.FindActor(Name) or World.SpawnParticleSystem(Name, MuzzleEffect, Pose, false)
        if Actor then
            Station.Muzzle = {Actor = Actor, Particles = Actor:GetComponentByClass("UParticleSystemComponent")}
        end
    end
    local Muzzle = Station.Muzzle
    if Muzzle and Muzzle.Particles then
        Muzzle.Actor:SetActorTransform(Pose)
        Muzzle.Particles:ActivateSystem(true)
        Station.MuzzleUntil = Town.Clock + MuzzleDuration
    end
    if Shared.Sound then
        local Cue = Entry.Kind == "Player" and "SFX_Combat_Revolver_Shot_Player" or "SFX_Combat_Revolver_Shot_NPC"
        Shared.Sound.Emit(Cue, Pose.Location)
    end
end

local function IsShootingKind(Kind)
    return Kind == "Shooting" or Kind == "Gunfight"
end

function Shooting.Release(Job)
    if not IsShootingKind(Job.Facility.Kind) then return end
    local Station = Shooting.Stations[Job.Facility.Id]
    if Station then Hide(Station) end
end

function Shooting.Start(Job)
    if not IsShootingKind(Job.Facility.Kind) then return end
    local Station = StationFor(Job.Facility.Id)
    if Station.Target then Station.Target:SetText("") end
end

function Shooting.Advance(Entry, Job, DeltaTime)
    local Station = StationFor(Job.Facility.Id)
    local Cycle = Job.Facility.Duration
    local Before = Job.Elapsed
    local After = Before + math.max(0, DeltaTime)
    if Before < 0 then
        -- Playback starts on this tick once the second gunfighter's delay expires.
        Job.Elapsed = math.min(After, 0)
        return
    end
    local FireAt = 7 / 30
    if math.floor((After - FireAt) / Cycle) > math.floor((Before - FireAt) / Cycle) then
        Station.ShotPending = true
    end
    -- Keep animation phase stable while bounding time over arbitrarily long sessions.
    Job.Elapsed = After % Cycle
end

function Shooting.Update()
    for Id, Facility in pairs(Town.Facilities) do
        if IsShootingKind(Facility.Kind) then
            local Station = StationFor(Id)
            local Entry = Facility.User
            local Job = Entry and Town.Jobs[Entry.Id]
            if not Job or not Job.Started or Job.Completed or Job.GunfightPaused or Job.Elapsed < 0
                or Shared.Game.IsDown(Entry) or not Entry.Actor:IsValid() then
                Hide(Station)
            else
                local Hand, Mesh = HandFor(Entry)
                if not Hand then
                    Hide(Station)
                else
                    local Rotation = (Hand.Rotation * GripRotation):Normalized()
                    local Origin = GunOrigin(Entry, Hand, Mesh, Rotation)
                    for Name, Shape in pairs(Parts) do
                        local Part = Station.Parts[Name]
                        local Pose = Transform.new()
                        Pose.Location = Origin + Rotation:RotateVector(Shape.Offset)
                        Pose.Rotation = Shape.Rotation and Rotation * Shape.Rotation or Rotation
                        Pose.Scale = Shape.Scale
                        Part.Actor:SetActorTransform(Pose)
                        Part.Mesh:SetHiddenInGame(false)
                    end
                    if Station.ShotPending then
                        Station.ShotPending = nil
                        PlayMuzzle(Station, Id, Entry, Origin, Rotation)
                    elseif Station.MuzzleUntil and Town.Clock >= Station.MuzzleUntil then
                        StopMuzzle(Station)
                    end
                end
            end
        end
    end
end

function Shooting.Reset()
    for _, Station in pairs(Shooting.Stations) do
        Hide(Station)
        if Station.Target then Station.Target:SetText("") end
    end
end

function BeginPlay()
    Town = assert(Shared.Western)
    Town.Shooting = Shooting
    -- Read the hand after the skeletal mesh has evaluated the current frame.
    if Script then assert(Script:SetTickGroup(TickGroup.PostUpdateWork)) end
end

function Tick()
    Shooting.Update()
end
