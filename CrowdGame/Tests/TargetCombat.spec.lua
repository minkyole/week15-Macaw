local Root = assert(TEST_SCRIPT_ROOT, "Run via run_tests.py")
local V={}; V.__index=V
function V:Length() return math.sqrt(self.x^2+self.y^2+self.z^2) end
function V:Normalized() return self/self:Length() end
function V.__add(a,b) return Vector.new(a.x+b.x,a.y+b.y,a.z+b.z) end
function V.__sub(a,b) return Vector.new(a.x-b.x,a.y-b.y,a.z-b.z) end
function V.__mul(a,b) return Vector.new(a.x*b,a.y*b,a.z*b) end
function V.__div(a,b) return a*(1/b) end
Vector={new=function(x,y,z) return setmetatable({x=x,y=y,z=z},V) end}
local Q={}; Q.__index=Q
function Q:RotateVector(v) return Vector.new(v.x*self.sign,v.y*self.sign,v.z) end
function Q:Inverse() return self end
function Q:Normalized() return self end
function Q.__mul(a,b) return setmetatable({sign=a.sign*b.sign},Q) end
local identity=setmetatable({sign=1},Q)
Transform={new=function() return {Rotation=identity,Scale=Vector.new(1,1,1)} end}
local wall=false
local destroyed=0
local function actor(id,x,y)
    local a={UUID=id,location=Vector.new(x,y,0.95),rotation=identity,valid=true}
    local mesh={ragdoll=false,impulses=0}
    function mesh:GetBoneWorldTransform(name)
        if name=='Hips' or name=='Spine2' then return {Location=a.location+Vector.new(0,0,0.3),Rotation=a.rotation} end
    end
    function mesh:SetRagdoll(enabled) self.ragdoll=enabled;return true end
    function mesh:AddImpulseToBody() self.impulses=self.impulses+1 end
    local cap={mode=1}
    function cap:GetCollisionMode() return self.mode end
    function cap:SetCollisionMode(m) self.mode=m end
    function a:IsValid() return self.valid end
    function a:GetName() return id end
    function a:GetComponentByClass(class) if class=='USkeletalMeshComponent' then return mesh elseif class=='UCapsuleComponent' then return cap end end
    function a:GetActorLocation() return self.location end
    function a:SetActorLocation(p) self.location=p end
    -- Sweep stub: the ground is the z=0 plane and the capsule centre rests 0.95 above it.
    function a:AddActorWorldOffset(d) local z=self.location.z+d.z;local hit=z<0.95;self.location=Vector.new(self.location.x+d.x,self.location.y+d.y,hit and 0.95 or z);return true,{BlockingHit=hit,StartPenetrating=false} end
    function a:GetActorTransform() return {Location=self.location,Rotation=self.rotation} end
    return a,mesh,cap
end
local env=setmetatable({Shared={},Vector=Vector,Transform=Transform,World={
    FindActor=function() return nil end,FindActorsByPrefix=function() return {} end,
    GetSessionValue=function(k) if k=='CrowdGame.PlayerRole' then return 'Hider' elseif k=='CrowdGame.BotHiders' then return '0' end end,
    Raycast=function(from,dir) if dir.z==-1 then return {IsHit=true,Position=Vector.new(from.x,from.y,0),Distance=from.z} end
        return {IsHit=wall,Distance=0.2} end,
    SpawnDecal=function(name,path,pose,extent)
        assert(path=='Textures/TargetTaunt.png' and extent.x>0 and extent.y>0 and extent.z>0)
        local d={valid=true};function d:IsValid() return self.valid end;function d:SetActorTransform(p) self.pose=p end;return d
    end,
    DestroyActor=function(a) a.valid=false;destroyed=destroyed+1 end,
}}, {__index=_G})
local f=assert(loadfile(Root..'GameMode.lua'));setfenv(f,env);f();env.BeginPlay()
local G,C=env.Shared.Game,env.Shared.Config
local h,hm,hc=actor('hider',0,0)
local t,tm,tc=actor('target',1,0)
local n,nm,nc=actor('npc',100,100)
local H,T,N=G.Register(h,'Player'),G.Register(t,'NPC'),G.Register(n,'NPC')
env.Tick(0)
local beforeIntro=env.Shared.Round.IntroLeft
H.Cooldowns.IntroProbe=2
env.Tick(0.5)
assert(env.Shared.Round.IntroLeft==beforeIntro-0.5 and H.Cooldowns.IntroProbe==2,'intro pauses gameplay timers')
H.Cooldowns.IntroProbe=nil
env.Shared.Round.IntroLeft=0 -- Combat tests begin after the separately tested intro.
T.Role='Hunter';T.Ammo=10
assert(C.TargetArmTime==10 and C.RagdollTime==5)
h.location=Vector.new(-10,0,0.95)
assert(not G.RequestTarget(H),'distant targeting must be rejected')
h.location=Vector.new(2,0,0.95)
assert(not G.RequestTarget(H),'front-side targeting must be rejected')
h.location=Vector.new(0,0,0.95);wall=true
assert(not G.RequestTarget(H),'targeting through a wall must be rejected')
wall=false
assert(G.RequestTarget(H)==T and T.Targeted and T.TargetArmLeft==10)
assert(not G.RequestTarget(H) and T.TargetArmLeft==10,'reapplication must not restart the arming timer')
n.location=Vector.new(1,1,0.95)
env.Tick(9.99)
assert(not G.TryNpcAttack(N),'NPC must wait the full 10 seconds')
env.Tick(0.02);wall=true
assert(not G.TryNpcAttack(N),'NPC cannot attack through a wall')
wall=false
assert(G.TryNpcAttack(N)==T and T.DownLeft==5 and T.Ragdoll and tm.ragdoll and tc.mode==0)
assert(tm.impulses==1,'ragdoll receives a hit impulse')
env.Tick(4.99)
assert(T.Ragdoll and tm.ragdoll,'must remain ragdoll for five seconds')
env.Tick(0.02)
assert(not T.Ragdoll and not tm.ragdoll and T.DownLeft==0 and tc.mode==1,'recover original collision mode')
N.Cooldowns.NpcAttack=0
assert(not G.TryNpcAttack(N),'recovery grace prevents an immediate stun loop')
env.Tick(2.1)
assert(G.TryNpcAttack(N)==T,'armed target can be attacked again after recovery')
G.StartRound('Hider');T.Role='Hunter';T.Ammo=10
assert(not T.Targeted and not T.Ragdoll and not tm.ragdoll and tc.mode==1 and destroyed==1,'round reset cleans effects and physics')
n.location=Vector.new(100,100,0.95)
assert(G.RequestSlap(H)==T and T.Ragdoll and T.DownLeft==5 and H.Cooldowns.Slap==60,'hunter slap uses five-second ragdoll')
G.StartRound('Hider');T.Role='None'
assert(G.RequestSlap(H)==T and T.Ragdoll and T.DownLeft==5 and not H.Cooldowns.Slap,'ordinary NPC slap also ragdolls without hunter cooldown')
G.StartRound('Hider');H.Role='Hunter';H.Ammo=10;T.Role='None'
local cast=env.World.Raycast
env.World.Raycast=function() return {IsHit=true,Actor=t,Distance=1} end
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==T and T.Ragdoll and tm.ragdoll and T.DownLeft==5,'shot NPC ragdolls for five seconds like a slap')
G.StartRound('Hider');H.Role='Hunter';H.Ammo=10;T.Role='Hider'
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==T and T.Ragdoll and T.DownLeft==5 and T.PendingRole=='Hunter','caught hider also ragdolls')
-- World.Raycast hits each body's standing bind-pose mesh even while it lies in ragdoll, so the stub keeps them upright.
G.StartRound('Hider');H.Role='Hunter';H.Ammo=10;T.Role='None';N.Role='None'
n.location=Vector.new(3,0,0.95)
local bodies={h,t,n}
env.World.Raycast=function(from,dir,ignored)
    if dir.z==-1 then return cast(from,dir) end
    local best={IsHit=false}
    for _,a in ipairs(bodies) do
        local along=a.location.x-from.x
        if a~=ignored and along>0 and (not best.IsHit or along<best.Distance) then
            best={IsHit=true,Actor=a,Distance=along,Position=Vector.new(a.location.x,0,from.z)}
        end
    end
    return best
end
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==T and G.IsDown(T),'first shot downs the front NPC')
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==N and G.IsDown(N),'a downed body must not block the NPC behind it')
local trace,traced=G.TraceShot(H,Vector.new(0,0,1),Vector.new(1,0,0))
assert(traced==nil and not trace.IsHit,'shots pass through every downed body')
n.location=Vector.new(100,100,0.95)
env.World.Raycast=cast;H.Role='Hider'
G.StartRound('Hider');T.Role='Hunter';T.Ammo=10
assert(G.RequestTarget(H)==T)
t.valid=false;env.Shared.Round.IntroLeft=0;env.Tick(0.01)
assert(not T.Targeted and destroyed==2,'destroyed targets release their decal')
print('PASS targeting direction/range/occlusion; 10-second activation; NPC attack; five-second ragdoll/recovery; repeated attacks; round/despawn cleanup; slap parity; shot ragdoll; shots pass downed bodies')
