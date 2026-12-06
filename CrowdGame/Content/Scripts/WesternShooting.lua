-- Continuous target-practice animation until cancelled. No score or combat damage.
local Town
local Shooting = {Stations = {}}
local Parked = Vector.new(0, 0, -1000)
local Parts = {
    Barrel = {0.18, 0, 0.055}, Cylinder = {0.045, 0, 0.04},
    Grip = {-0.025, 0, -0.045}, Hammer = {-0.06, 0, 0.09},
    Flash = {0.36, 0, 0.055},
}

local function Hide(Station)
    for _, Part in pairs(Station.Parts) do
        Part.Mesh:SetHiddenInGame(true)
        Part.Actor:SetActorLocation(Parked)
    end
    Station.FlashUntil = nil
end

local function StationFor(Id)
    if Shooting.Stations[Id] then return Shooting.Stations[Id] end
    local Station = {Parts = {}}
    for Name in pairs(Parts) do
        local Part = assert(World.FindActor("WesternShooting_" .. Id .. "_" .. Name))
        Station.Parts[Name] = {Actor = Part,
            Mesh = assert(Part:GetComponentByClass("UStaticMeshComponent"))}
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
    if Entry.WesternGunHand then return Mesh:GetBoneWorldTransform(Entry.WesternGunHand) end
    for Index = -1, 9 do
        local Prefix = Index < 0 and "" or ("mixamorig" .. (Index == 0 and "" or Index) .. ":")
        local Bone = Prefix .. "RightHand"
        local Hand = Mesh:GetBoneWorldTransform(Bone)
        if Hand then Entry.WesternGunHand = Bone return Hand end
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
    local FireAt = math.min(0.25, Cycle * 0.5)
    if math.floor((After - FireAt) / Cycle) > math.floor((Before - FireAt) / Cycle) then
        Station.FlashUntil = Town.Clock + 0.09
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
            if not Job or not Job.Started or Job.Completed or Job.GunfightPaused
                or Shared.Game.IsDown(Entry) or not Entry.Actor:IsValid() then
                Hide(Station)
            else
                local Hand = HandFor(Entry)
                if not Hand then
                    Hide(Station)
                else
                    local Rotation = Job.Facility.Rotation
                    for Name, Offset in pairs(Parts) do
                        local Part = Station.Parts[Name]
                        local Show = (Name ~= "Flash"
                            or (Station.FlashUntil and Town.Clock < Station.FlashUntil))
                        Part.Mesh:SetHiddenInGame(not Show)
                        if Show then
                            local Pose = Part.Actor:GetActorTransform()
                            Pose.Location = Hand.Location
                                + Rotation:RotateVector(Vector.new(Offset[1], Offset[2], Offset[3]))
                            Pose.Rotation = Rotation
                            Part.Actor:SetActorTransform(Pose)
                        else
                            Part.Actor:SetActorLocation(Parked)
                        end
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
end
