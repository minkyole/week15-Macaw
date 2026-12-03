-- 군중 잠입 게임의 기본 플레이어 이동: WASD 걷기, Shift 달리기, Space 점프, 마우스 카메라, Backspace 시작 위치로.
-- 애님 그래프(Animation/AG_Player.masset)에는 Speed(m/s)와 IsInAir만 넘깁니다.

local Settings = {
    -- 걷기·달리기 속도는 Mixamo 애니메이션의 원래 이동 속도입니다. 바꾸면 Animation/BS_Locomotion.masset 샘플도 같이 맞추세요.
    WalkSpeed = 1.55,
    RunSpeed = 4.07,
    Acceleration = 12.0,
    JumpSpeed = 5.0,
    Gravity = 15.0,
    TurnSpeed = 10.0,
    StepHeight = 0.35,
    WalkableFloorZ = 0.7,
    CameraDistance = 4.0,
    CameraHeight = 0.5,
    LookSensitivity = 0.003,
}

local State = {}

local UnitY = Vector.new(0, 1, 0)
local UnitZ = Vector.new(0, 0, 1)
local Back = Vector.new(-1, 0, 0)

local function Clamp(Value, Minimum, Maximum)
    return math.max(Minimum, math.min(Value, Maximum))
end

local function WrapAngle(Angle)
    return (Angle + math.pi) % (2 * math.pi) - math.pi
end

local function Axis(Positive, Negative)
    return (Input.IsDown(Positive) and 1 or 0) - (Input.IsDown(Negative) and 1 or 0)
end

local function Dot(A, B)
    return A.x * B.x + A.y * B.y + A.z * B.z
end

local function IsDownAny(...)
    for _, Value in ipairs({...}) do
        if Input.IsDown(Value) then
            return true
        end
    end
    return false
end

local function UpdateAnimation()
    State.mMesh:SetAnimGraphFloat("Speed", State.mSpeed)
    State.mMesh:SetAnimGraphBool("IsInAir", not State.mGrounded)
end

local function ResetPlayer()
    Actor:SetActorTransform(State.mSpawn)
    State.mVelocity = Vector.new(0, 0, 0)
    State.mVerticalSpeed = 0
    State.mFacing = 0
    State.mYaw = 0
    State.mPitch = -0.22
    State.mCameraArm = 0
    State.mSpeed = 0
    State.mGrounded = true

    UpdateAnimation()
end

-- 막힌 면을 따라 남은 이동을 미끄러뜨립니다.
local function SlideMove(Delta, Hit)
    for _ = 1, 3 do
        if not Hit.BlockingHit then
            return
        end

        local Remaining = Delta * (1 - Hit.Time)
        local Normal = Hit.Normal

        if Normal.z < Settings.WalkableFloorZ then
            Normal = Vector.new(Normal.x, Normal.y, 0)
            if Normal:LengthSquared() < 0.000001 then
                return
            end
            Normal = Normal:Normalized()
        end

        Delta = Remaining - Normal * Dot(Remaining, Normal)
        if Delta:LengthSquared() < 0.00000001 then
            return
        end

        _, Hit = Actor:AddActorWorldOffset(Delta, true)
    end
end

-- 낮은 턱은 StepHeight만큼 올라섭니다.
local function TryStepUp(Delta)
    local Start = Actor:GetActorLocation()
    Actor:AddActorWorldOffset(UnitZ * Settings.StepHeight, true)
    local Raised = Actor:GetActorLocation().z - Start.z
    local _, Forward = Actor:AddActorWorldOffset(Delta, true)
    local _, Floor = Actor:AddActorWorldOffset(UnitZ * -(Raised + 0.05), true)

    local Advanced = Actor:GetActorLocation() - Start
    local Progress = Vector.new(Advanced.x, Advanced.y, 0):LengthSquared()
    if not Floor.BlockingHit or Floor.Normal.z < Settings.WalkableFloorZ or (Forward.BlockingHit and Progress < 0.000001) then
        Actor:SetActorLocation(Start)
        return false
    end

    return true
end

local function MoveHorizontal(Delta)
    if Delta:LengthSquared() < 0.0000000001 then
        return
    end

    local _, Hit = Actor:AddActorWorldOffset(Delta, true)
    if not Hit.BlockingHit then
        return
    end

    if State.mGrounded and Hit.Normal.z < Settings.WalkableFloorZ and TryStepUp(Delta * (1 - Hit.Time)) then
        return
    end

    SlideMove(Delta, Hit)
end

local function MoveVertical(VerticalDistance)
    if VerticalDistance > 0 then
        local _, Ceiling = Actor:AddActorWorldOffset(UnitZ * VerticalDistance, true)
        if Ceiling.BlockingHit then
            State.mVerticalSpeed = 0
        end
        State.mGrounded = false
        return
    end

    local Start = Actor:GetActorLocation()
    local Probe = State.mGrounded and math.min(VerticalDistance, -Settings.StepHeight) or VerticalDistance
    local _, Floor = Actor:AddActorWorldOffset(UnitZ * Probe, true)

    if Floor.BlockingHit and Floor.Normal.z >= Settings.WalkableFloorZ then
        State.mGrounded = true
        State.mVerticalSpeed = 0
        return
    end

    if State.mGrounded and not Floor.BlockingHit then
        Actor:SetActorLocation(Start + UnitZ * VerticalDistance)
    end
    State.mGrounded = false
end

local function MovePlayer(Step)
    -- 이동 방향은 캐릭터가 아니라 카메라 기준입니다.
    local Forward = Vector.new(math.cos(State.mYaw), math.sin(State.mYaw), 0)
    local Right = Vector.new(-Forward.y, Forward.x, 0)
    local Direction = Forward * Axis(Key.W, Key.S) + Right * Axis(Key.D, Key.A)
    if Direction:LengthSquared() > 1 then
        Direction = Direction:Normalized()
    end

    local Running = IsDownAny(Key.Shift, Key.LeftShift, Key.RightShift)
    local Desired = Direction * (Running and Settings.RunSpeed or Settings.WalkSpeed)

    local Difference = Desired - State.mVelocity
    local Change = Settings.Acceleration * (State.mGrounded and 1 or 0.35) * Step
    State.mVelocity = State.mVelocity + (Difference:LengthSquared() > Change * Change and Difference:Normalized() * Change or Difference)

    if Direction:LengthSquared() > 0.0001 then
        local Turn = WrapAngle(math.atan2(Direction.y, Direction.x) - State.mFacing)
        local MaxTurn = Settings.TurnSpeed * Step
        State.mFacing = WrapAngle(State.mFacing + Clamp(Turn, -MaxTurn, MaxTurn))
    end

    local Previous = Actor:GetActorLocation()
    MoveHorizontal(Vector.new(State.mVelocity.x, State.mVelocity.y, 0) * Step)

    State.mVerticalSpeed = State.mVerticalSpeed - Settings.Gravity * Step
    MoveVertical(State.mVerticalSpeed * Step)

    local Position = Actor:GetActorLocation()
    local Horizontal = Vector.new(Position.x - Previous.x, Position.y - Previous.y, 0)
    State.mSpeed = Step > 0 and Horizontal:Length() / Step or 0

    if Position.z < -10 then
        ResetPlayer()
        return
    end

    local Player = Actor:GetActorTransform()
    Player.Rotation = Quat.new(UnitZ, State.mFacing) * State.mSpawn.Rotation
    Actor:SetActorTransform(Player)
end

local function UpdateCamera(Step)
    local Rotation = (Quat.new(UnitZ, State.mYaw) * Quat.new(UnitY, -State.mPitch)):Normalized()
    local Target = Actor:GetActorLocation() + UnitZ * Settings.CameraHeight
    local Direction = Rotation:RotateVector(Back)
    local Obstacle = World.Raycast(Target, Direction, Actor)
    local Limit = Obstacle.IsHit and Clamp(Obstacle.Distance - 0.20, 0.20, Settings.CameraDistance) or Settings.CameraDistance
    State.mCameraArm = State.mCameraArm <= 0 and Limit or math.min(Limit, State.mCameraArm + Step * 8)

    local Camera = State.mCamera:GetActorTransform()
    Camera.Location = Target + Direction * State.mCameraArm
    Camera.Rotation = Rotation
    State.mCamera:SetActorTransform(Camera)
end

function BeginPlay()
    State.mMesh = assert(Actor:GetComponentByClass("USkeletalMeshComponent"), "The player needs a skeletal mesh.")
    State.mCamera = assert(World.FindActor("Follow Camera"), "The follow camera is missing.")
    assert(World.SetActiveCamera(State.mCamera), "The follow camera needs a camera component.")
    State.mSpawn = Actor:GetActorTransform()

    ResetPlayer()
    UpdateCamera(0)
end

function Tick(DeltaTime)
    local Step = Clamp(DeltaTime, 0, 0.05)
    local MouseX, MouseY = Input.GetMouseDelta()

    State.mYaw = WrapAngle(State.mYaw + MouseX * Settings.LookSensitivity)
    State.mPitch = Clamp(State.mPitch - MouseY * Settings.LookSensitivity, -1.15, 0.9)

    if Input.WasPressed(Key.Backspace) then
        ResetPlayer()
    end

    if Input.WasPressed(Key.Space) and State.mGrounded then
        State.mGrounded = false
        State.mVerticalSpeed = Settings.JumpSpeed
    end

    MovePlayer(Step)
    UpdateAnimation()
    UpdateCamera(Step)
end
