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
C.PlayerRole='Hider' -- Deterministic combat fixture; random assignment has a separate test.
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
local ScoreBefore=H.Score
assert(G.RequestTarget(H)==T and T.Targeted and T.TargetArmLeft==10)
assert(H.Score==ScoreBefore+100,'targeting a coach gives 100 points')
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
assert(not T.Targeted and destroyed==1,'an NPC kick removes the target decal')
N.Cooldowns.NpcAttack=0
env.Tick(2.1)
assert(not G.TryNpcAttack(N),'a kicked target is not attacked again')
G.StartRound('Hider');T.Role='Hunter';T.Ammo=10
assert(not T.Targeted and not T.Ragdoll and not tm.ragdoll and tc.mode==1 and destroyed==1,'round reset cleans effects and physics')
n.location=Vector.new(100,100,0.95)
assert(G.RequestSlap(H)==T and T.Ragdoll and T.DownLeft==5 and H.Cooldowns.Slap==60,'hunter slap uses five-second ragdoll')
G.StartRound('Hider');T.Role='None'
assert(G.RequestSlap(H)==T and T.Ragdoll and T.DownLeft==5 and not H.Cooldowns.Slap,'ordinary NPC slap also ragdolls without hunter cooldown')
assert(T.AngryAfterRecovery,'civilian kick queues post-recovery anger')
G.StartRound('Hider');H.Role='Hunter';H.Ammo=10;T.Role='None'
local cast=env.World.Raycast
env.World.Raycast=function() return {IsHit=true,Actor=t,Distance=1} end
local angryCalls=0
T.OnMistakenShot=function()angryCalls=angryCalls+1 end
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==T and T.Ragdoll and tm.ragdoll and T.DownLeft==5 and T.AngryAfterRecovery and angryCalls==0,'shot civilian ragdolls first and queues anger after recovery')
local recovered=0
T.OnGetUp=function(e)recovered=recovered+1;assert(e.AngryAfterRecovery,'NPC renderer receives queued post-get-up anger')end
env.Shared.Round.IntroLeft=0;env.Tick(4.99)
assert(T.Ragdoll and recovered==0 and angryCalls==0,'no anger during knockdown')
env.Tick(0.02)
assert(not T.Ragdoll and recovered==1 and angryCalls==0,'recovery callback precedes the NPC animation chain')
T.OnGetUp=function()end
assert(not T.FollowTarget and H.Ammo==9 and H.Score==0,'no pursuit or catch rewards for civilian shots')
G.StartRound('Hider');H.Role='Hunter';H.Ammo=10;T.Role='Hider'
assert(G.RequestShoot(H,Vector.new(0,0,1),Vector.new(1,0,0))==T and T.Ragdoll and T.DownLeft==5 and T.PendingRole=='Hunter','caught hider also ragdolls')
-- A downed body still blocks World.Raycast where it lies, so the stub keeps every body on the line of fire.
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
print('PASS targeting direction/range/occlusion; 10-second activation; NPC attack; five-second ragdoll/recovery; repeated attacks; round/despawn cleanup; slap parity; civilian anger; caught hider ragdoll; shots pass downed bodies')

-- Current match rules: manual radar, no passive ammunition, shared catch reward.
t.valid=true
C.AmmoOutEndsRound=false
G.StartRound('Hunter');env.Shared.Round.IntroLeft=0
H.Role,H.Ammo='Hunter',0
T.Role,T.Ammo='Hunter',4
N.Role,N.Ammo,N.PendingRole='Hider',0,nil
n.location=h.location+Vector.new(35,0,0)
assert(C.Rounds==1 and C.HintCooldown==20 and C.HintShowTime==2)
assert(#C.MatchOptions[4].Values==1 and C.MatchOptions[4].Values[1].Value=='1')
assert(G.RequestDistanceHint(H).Text=='Cold')
assert(H.Cooldowns.Mark==20 and not T.Hint,'only requesting coach gets radar')
assert(not G.RequestDistanceHint(H),'radar cannot refresh during cooldown')
n.location=h.location+Vector.new(5,0,0)
env.Tick(1)
assert(H.Hint.Text=='Warm' and H.Hint.Left==1,'active radar tracks distance')
env.Tick(1)
assert(not H.Hint and H.Cooldowns.Mark==18,'radar expires at 2 seconds')
env.Shared.Round.TimeLeft=C.TimeLimit/2+0.1
env.Tick(0.2)
assert(not H.Hint and not T.Hint,'no automatic halfway radar')
env.Tick(20)
assert(H.Ammo==0,'waiting longer than 20 seconds must not regenerate ammunition')
assert(G.RequestDistanceHint(H),'radar can be reused after 20 seconds')
H.Ammo=1
env.World.Raycast=function()return {IsHit=true,Actor=n,Distance=5}end
assert(G.RequestShoot(H,h.location,Vector.new(1,0,0))==N)
assert(H.Ammo==2 and T.Ammo==6,'spent shot then +2 for every current coach')
assert(N.Role=='Hider' and N.Ammo==0 and N.PendingRole=='Hunter','caught student does not get reward early')
assert(H.Score==100 and T.Score==0,'catch score stays with shooter')
env.Tick(5.1)
assert(N.Role=='Hunter' and N.Ammo==C.StartAmmo,'new coach starts with standard ammunition')
assert(env.Shared.Round.Final and env.Shared.Round.State=='Ended','single round ends match')
G.StartRound('Hunter');env.Shared.Round.IntroLeft=0
H.Role,H.Ammo='Hunter',0;T.Role,T.Ammo='Hunter',0;N.Role,N.PendingRole='Hider',nil
C.AmmoOutEndsRound=true;env.Tick(0.1)
assert(env.Shared.Round.State=='Ended' and env.Shared.Round.Winner=='Hider','all coaches empty still ends match')

-- Server chooses one random coach from players, not from NPCs or registration order.
local choice=2
local serverMath=setmetatable({random=function(count)return math.min(choice,count)end},{__index=math})
local server=setmetatable({Shared={},math=serverMath,Vector=Vector,Transform=Transform,World={
    GetNetMode=function()return 'DedicatedServer'end,
    FindActor=function()return nil end,FindActorsByPrefix=function()return {}end,
    GetSessionValue=function(key)if key=='CrowdGame.Rounds' then return '8' end end,
}}, {__index=_G})
local sf=assert(loadfile(Root..'GameMode.lua'));setfenv(sf,server);sf();server.BeginPlay()
local players={}
for i=1,4 do local a=actor('server-player-'..i,i*2,0);players[i]=server.Shared.Game.Register(a,'Player')end
server.Shared.Game.StartRound()
for i,p in ipairs(players)do assert(p.Role==(i==2 and 'Hunter' or 'Hider'))end
choice=4;server.Shared.Game.StartRound()
for i,p in ipairs(players)do assert(p.Role==(i==4 and 'Hunter' or 'Hider'))end
assert(server.Shared.Config.Rounds==1,'stale session round count must not override one round')
-- Loading roles are reserved once in the lobby and cannot be rerolled on round start.
local previousGet,previousSet=server.World.GetSessionValue,server.World.SetSessionValue
local reserved={}
server.World.SetSessionValue=function(k,v)reserved[k]=v end
server.World.GetSessionValue=function(k)return reserved[k]end
for i,p in ipairs(players)do p.PlayerId=i end
local ServerConfig, ServerRound = server.Shared.Config, server.Shared.Round
local Network = server.Shared.Game.Network
local FindActor = server.World.FindActor
server.World.FindActor = function(Name) if Name == "Lobby" then return true end end
reserved["Macaw.MultiplayerLobbyScene"] = "Maps/Lobby.masset"
server.BeginPlay()
server.World.FindActor = FindActor
assert(ServerConfig.IsLobby and ServerRound.State == "Lobby")
assert(Network.PrepareRoles():find("레디", 1, true) and not reserved["Macaw.MatchRole.Count"])
for _, Player in ipairs(players) do
    Network.Action(Player.Actor, Player.PlayerId, "LobbyToggleReady")
end
Network.Action(players[1].Actor, 1, "LobbyToggleReady")
assert(Network.PrepareRoles():find("레디", 1, true))
Network.Action(players[1].Actor, 1, "LobbyToggleReady")
Network.Action(players[1].Actor, 1, "LobbyRoleRandom")
assert(players[1].LobbyReady)
choice=3
assert(Network.PrepareRoles()=="")
assert(reserved["Macaw.MatchRole.Count"]=="4")
for i=1,4 do assert(reserved["Macaw.MatchRole."..i]==(i==3 and "Hunter" or "Hider"))end

local function SelectRole(Player, Role)
    Network.Action(Player.Actor, Player.PlayerId, "LobbyRole" .. Role)
    assert(not Player.LobbyReady and Player.Role == "Hunter")
    Network.Action(Player.Actor, Player.PlayerId, "LobbyToggleReady")
end

for _, Player in ipairs(players) do
    Player.Role = "Hunter"
    SelectRole(Player, "Hider")
end
assert(Network.PrepareRoles():find("각각", 1, true))
assert(reserved["Macaw.MatchRole.3"] == "Hunter")
SelectRole(players[2], "Hunter")
SelectRole(players[4], "Hunter")
assert(Network.PrepareRoles() == "")
assert(reserved["Macaw.MatchRole.2"] == "Hunter" and reserved["Macaw.MatchRole.4"] == "Hunter")
assert(reserved["Macaw.MatchRole.1"] == "Hider" and reserved["Macaw.MatchRole.3"] == "Hider")
ServerConfig.IsLobby = false
choice=1
server.Shared.Game.StartRound()
for i,p in ipairs(players)do assert(p.Role==reserved["Macaw.MatchRole."..i],"preview role must survive the scene change and round start")end
print('PASS loading role reservation is private per PlayerId and preserved at authoritative round start')
server.World.GetSessionValue,server.World.SetSessionValue=previousGet,previousSet
choice=4;server.Shared.Game.StartRound()

print('PASS one-round match, random server roles, 30s cooldown/10s live radar, no automatic radar/ammo and teamwide +2 catch reward')

-- Capture resets score before recovery and before final standings are frozen.
local SG=server.Shared.Game
for i,p in ipairs(players)do p.PlayerId=i end
SG.Network.Nickname(players[1].Actor, 1, '이민규')
SG.Network.Nickname(players[2].Actor, 2, '같은이름')
SG.Network.Nickname(players[3].Actor, 3, '같은이름')
SG.Network.Nickname(players[4].Actor, 4, 'Coach')
SG.Network.Nickname(players[1].Actor, 999, '잘못된사용자')
assert(players[1].Nickname=='이민규','nickname identity must match the server player id')
local named=SG.Scoreboard()
assert(named[1].Name=='이민규' and named[2].PlayerId~=named[3].PlayerId,'Unicode names and duplicate names retain distinct identities')
players[1].Score,players[1].TotalScore=87,300
players[2].Score,players[3].Score,players[4].Score=40,40,100
server.Shared.Round.IntroLeft=0
server.World.Raycast=function()return {IsHit=true,Actor=players[1].Actor,Distance=5}end
SG.RequestShoot(players[4],Vector.new(0,0,1),Vector.new(1,0,0))
assert(players[1].Score==0 and players[1].TotalScore==0 and players[1].DownLeft==5,'reset immediately on capture')
server.Shared.Round.TimeLeft=0;server.Tick(0)
local results=SG.Scoreboard()
assert(#results==4 and results[1].PlayerId==4 and results[1].Score==200)
assert(results[1].Rank==1 and results[2].Rank==2 and results[3].Rank==2 and results[4].Rank==4,'competition tie ranks')
assert(results[4].PlayerId==1 and results[4].Score==0,'captured score cannot survive through old total')
local boardRows={}
for row in SG.Network.Snapshot(players[1].Actor):gmatch('[^\n]+')do
    if row:sub(1,2)=='B\t' then
        local fields={};for field in (row..'\t'):gmatch('([^\t]*)\t')do table.insert(fields,field)end
        boardRows[tonumber(fields[7])]={Rank=tonumber(fields[6]),Score=tonumber(fields[4]),Name=fields[2]}
    end
end
assert(boardRows[1].Rank==4 and boardRows[1].Score==0 and boardRows[1].Name=='이민규','network final ranking carries actual nickname/rank/id/reset score')
players[1].Score=9999
assert(SG.Scoreboard()[4].Score==0,'final results are a snapshot, not mutable participant state')
SG.StartRound()
for i,p in ipairs(players)do p.Role=i==3 and 'Hider' or 'Hunter';p.PendingRole=nil end
players[3].Score,players[3].TotalScore=99,500
server.Shared.Round.IntroLeft=0
server.World.Raycast=function()return {IsHit=true,Actor=players[3].Actor,Distance=5}end
SG.RequestShoot(players[4],Vector.new(0,0,1),Vector.new(1,0,0));server.Tick(0)
assert(server.Shared.Round.Winner=='Hunter' and players[3].Score==0 and players[3].TotalScore==0,'last capture resets before match ends')
server.Tick(5.1)
assert(players[3].Role=='Hunter' and players[3].Score==0 and players[3].TotalScore==0,'recovery must not restore discarded points')

-- Exercise the actual result renderer for local/client rows and keyboard/gamepad pagination.
local pf=assert(io.open(Root..'PlayerController.lua','rb'));local src=pf:read('*a'):gsub('\r\n','\n');pf:close()
local section=assert(src:match('(local function ResultRows.-)\nlocal function DrawEmoteMenu'))
local widgets,panels={},{}
local pressed,padPressed=nil,nil
local uiState={mEntry={Score=0}}
local uiEnv=setmetatable({NetMode='Client',NetworkView={Board=results,PlayerId=1},State=uiState,Game=SG,
    Key={A=1,D=2},Controls={},GamepadButton={DpadLeft=3,DpadRight=4},
    Input={WasGamepadButtonPressed=function(key)return key==padPressed end},
    ControlPressed=function(key)return key==pressed end,Gold={},Cream={},Dim={},
    Txt=function(id,text,opts)widgets[id]={Text=text,Options=opts}end,
    Img=function()end,Panel=function(id,opts)assert(type(opts.X)=="number" and type(opts.Y)=="number");panels[id]=opts end}, {__index=_G})
local render=assert(loadstring(section..'\nreturn DrawResult'));setfenv(render,uiEnv);render=render()
local final={State='Ended',Final=true,Number=1,Winner='Hunter',Message='test',RestartLeft=15}
render(final)
assert(widgets.ResultMine.Text=='내 순위 4위 / 0점')
assert(widgets.ResultRank2.Text=='2위' and widgets.ResultRank3.Text=='2위' and widgets.ResultRank4.Text=='4위')
assert(widgets.ResultName4.Text=='이민규 (나)' and panels.Result.H<=800,'actual nickname and own row highlight use player id')
local many={}
for i=1,13 do many[i]={Name='Player '..i,PlayerId=i,Score=100-i}end
uiEnv.NetworkView.Board=many;uiEnv.NetworkView.PlayerId=13
widgets={};pressed=2;render(final);pressed=nil
assert(widgets.ResultRank1.Text=='11위' and widgets.ResultRank3.Text=='13위' and not widgets.ResultRank4,'second page includes all participants')
widgets={};pressed=2;render(final);pressed=nil
assert(widgets.ResultRank1.Text=='1위','keyboard wraps pages')
uiEnv.Controls.Pad={};uiEnv.Controls.Slot=0;padPressed=4;widgets={};render(final);padPressed=nil
assert(widgets.ResultRank1.Text=='11위','gamepad result pagination')
uiEnv.NetworkView.Board={{Name='You',PlayerId=2,Score=10},{Name='You',PlayerId=1,Score=5}}
uiEnv.NetworkView.PlayerId=1;uiEnv.Controls.Pad=nil;uiState.mResultKey=nil;widgets={};render(final)
assert(widgets.ResultName1.Text=='You' and widgets.ResultName2.Text=='You (나)','a nickname of You must not impersonate the local row')
uiEnv.NetworkView.Board={{Name='Bot 실제닉네임',PlayerId=1,Score=5}};widgets={};render(final)
assert(widgets.ResultName1.Text=='Bot 실제닉네임 (나)','player names must not be rewritten as bot labels')
uiEnv.NetMode='Standalone';uiEnv.Controls.Pad=nil;uiState.mResultKey=nil;uiEnv.Game={RankScoreboard=SG.RankScoreboard,Scoreboard=function()return {{Name='You',Score=7,Id='self'}}end}
widgets={};render(final);assert(widgets.ResultMine.Text=='내 순위 1위 / 7점','standalone result ranks current score')
print('PASS capture/last-capture score reset, no recovery restoration, frozen result ranks, ties, network rank/id, own highlight and keyboard/gamepad pagination')
