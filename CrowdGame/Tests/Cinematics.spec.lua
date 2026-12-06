local Root=assert(TEST_SCRIPT_ROOT)
local function read(p) local f=assert(io.open(p,'rb'));local s=f:read('*a');f:close();return (s:gsub('\r\n','\n')) end
local game=read(Root..'GameMode.lua')
local story=assert(game:match('(Shared.Cinematics = {.-)\n\nlocal Characters'))
local shared={}
local storyEnv=setmetatable({Shared=shared},{__index=_G})
local loadStory=assert(loadstring(story));setfenv(loadStory,storyEnv);loadStory()
local C=shared.Cinematics
assert(C.Credits[1]=='크래프톤 정글 테크랩 4기' and C.Credits[2]=='제작')
assert(C.Names.A=='이민규' and C.Names.B=='권동현' and C.Names.C=='김승범' and C.Names.D=='정상윤')
local V={};V.__index=V
local vector=function(x,y,z)return setmetatable({x=x,y=y,z=z},V)end
function V.__add(a,b)return vector(a.x+b.x,a.y+b.y,a.z+b.z)end
function V.__sub(a,b)return vector(a.x-b.x,a.y-b.y,a.z-b.z)end
function V.__mul(a,b)return vector(a.x*b,a.y*b,a.z*b)end
function V:Length()return math.sqrt(self.x^2+self.y^2+self.z^2)end
local Q={};Q.__index=Q
local quat=function()return setmetatable({},Q)end
function Q.__mul()return quat()end
function Q:Normalized()return self end
function Q:RotateVector(v)return v end
local transform=function()return {Location=vector(0,0,0),Rotation=quat(),Scale=vector(1,1,1)}end
local factory=assert(game:match('(function Shared%.Cinematics%.CreatePlayback.*)$'))
factory=factory:gsub('    return {\n        CheckTriggers', '    return {\n        Sample = Stage.Sample, Start = StartCinematic, Get = function() return Cine end,\n        CheckTriggers',1)
local live,spawned,destroyed=0,0,0
local pressedKey
local DofOriginal={Enabled=false,FStop=11,FocalDistance=4}
local cameraDof=DofOriginal
local camComponent={GetDepthOfFieldSettings=function()return setmetatable({},{__index=cameraDof})end,
    SetDepthOfFieldSettings=function(_,d)cameraDof=d end}
local function actor(name,pose)
    local a={valid=true,pose=pose or transform(),Name=name}
    local mesh={PlayAnimation=function(_,path) assert(path:match('%.masset$'));return true end,
        TickClientAnimation=function()end,GetWorldBounds=function()return a.pose.Location-vector(0.5,0.5,0.5),a.pose.Location+vector(0.5,0.5,0.5) end}
    function a:IsValid()return self.valid end
    function a:GetActorLocation()return self.pose.Location end
    function a:GetActorTransform()return self.pose end
    function a:SetActorTransform(p)self.pose=p end
    function a:GetComponentByClass(c)return c=='UCameraComponent' and camComponent or mesh end
    return a
end
local pawn=actor('RealPlayer')
local camera=actor('Follow Camera')
local state={mCamera=camera}
local env=setmetatable({Shared=shared,Actor=pawn,State=state,NetworkView={OwnPawn=pawn},NetMode='Standalone',Config={ResultShowTime=15},Game={},
    Settings={CameraDistance=4,Gun={Mesh='Meshes/RayGun/Ray Gun/Ray Gun.masset'}},
    Vector={new=vector},Quat={new=quat},Transform={new=transform},UnitZ=vector(0,0,1),UnitY=vector(0,1,0),UnitX=vector(1,0,0),
    Key={Enter=1,Escape=2,Space=3},ControlPressed=function(key)return key==pressedKey end,Sound={Play=function()end},
    Txt=function()end,Img=function()end}, {__index=_G})
env.World={FindActor=function()return camera end,SetActiveCamera=function()return true end,SetPlayerInputMode=function(mode)env.Mode=mode end,
    SpawnStaticMesh=function(name,path,p,coll)assert(coll==false);live=live+1;spawned=spawned+1;return actor(name,p)end,
    SpawnSkeletalMesh=function(name,path,sk,p)live=live+1;spawned=spawned+1;return actor(name,p)end,
    SpawnParticleSystem=function(name,path,p)live=live+1;spawned=spawned+1;return actor(name,p)end,
    DestroyActor=function(a)assert(a.valid);a.valid=false;live=live-1;destroyed=destroyed+1 end}
local f=assert(loadstring(factory))
setfenv(f,env);f()
local api=C.CreatePlayback(pawn,state,env.Settings,env.NetworkView,env)
for _,scene in ipairs({C.Intro,C.HunterWin,C.HiderWin})do
    local total=2+(scene.GoalTime or 0)+(scene.Banner and C.BannerTime or 0)
    local at=2
    for i,line in ipairs(scene.Lines)do
        local got,index,t=api.Sample(scene,at+0.001)
        assert(got==line and index==i and t>=0 and t<1,'cut boundary')
        at=at+(line.Time or C.LineTime)
        total=total+(line.Time or C.LineTime)
    end
    assert(math.abs(C.Length(scene)-total)<0.0001)
    for _,fps in ipairs({30,60,144})do
        cameraDof=DofOriginal
        api.Start(scene,'Hunter')
        assert(live>6)
        local frames=0
        while api.Get()do api.Update(1/fps);if api.Get()then api.Draw()end;frames=frames+1;assert(frames<20000)end
        assert(live==0,'all local stage actors and effects are destroyed')
        assert(cameraDof.FStop==11 and cameraDof.Enabled==false,'camera DOF restored')
        assert(pawn.pose.Location.z==0,'real player never teleported')
    end
end
for _,key in ipairs({0xBB,env.Key.Enter,env.Key.Escape,env.Key.Space})do
    shared.Round={TimeLeft=350,IntroLeft=50}
    api.Start(C.Intro,'Hider');pressedKey=key;assert(not api.Update(0));pressedKey=nil
    assert(shared.Round.TimeLeft==300 and shared.Round.IntroLeft==0 and live==0,'skip removes only intro allowance')
end
for _,scene in ipairs({C.HiderWin,C.HunterWin})do
    shared.Round={RestartLeft=C.Length(scene)+15}
    api.Start(scene);pressedKey=0xBB;assert(not api.Update(0));pressedKey=nil
    assert(shared.Round.RestartLeft==15 and live==0,'equals skips the ending and leaves results time')
end
env.NetMode='Client';state.mIntroDone=nil;state.mCineRoundState=nil
shared.Round={State='Playing',IntroLeft=C.Length(C.Intro)-20}
api.CheckTriggers({Role='Hider'});api.Update(0)
assert(api.Get().Clock==20 and env.Mode=='UIOnly','late join uses authoritative timeline')
shared.Round.IntroLeft=0;api.Update(0)
assert(not api.Get() and live==0 and env.Mode=='GameOnly')
shared.Round={State='Ended',Final=true,Winner='Hider',RestartLeft=C.Length(C.HiderWin)+15-10}
api.CheckTriggers({Role='Hider'});api.Update(0)
assert(api.Get().Scene==C.HiderWin and api.Get().Clock==10,'late ending snapshot aligns')
api.Stop();assert(live==0 and spawned==destroyed)
env.NetMode='Standalone';env.Config.WesternPractice=true;state.mIntroDone=nil;state.mCineRoundState=nil
shared.Round={State='Playing',Number=1,TimeLeft=300,IntroLeft=0}
env.Round=shared.Round
local Schedule=assert(loadstring(assert(game:match('(function Game%.TryStartIntro%(%)%s.-\nend)'))))
setfenv(Schedule,env);Schedule()
assert(env.Game.TryStartIntro() and not env.Game.TryStartIntro(),'Western player adds the first-round intro only once')
api.CheckTriggers({Role='Hider'});assert(api.IsPlaying() and api.Get().Scene==C.Intro)
pressedKey=env.Key.Enter;assert(not api.Update(0));pressedKey=nil
assert(shared.Round.TimeLeft==300 and shared.Round.IntroLeft==0 and live==0,'Western player returns to gameplay after skipping')
print('PASS cinematic storyboard, credits, cut boundaries, 30/60/144 FPS playback, actor cleanup, DOF restore, skip, player isolation, Western startup and multiplayer late-join synchronization')
