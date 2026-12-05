local file=assert(io.open(TEST_SCRIPT_ROOT..'PlayerController.lua','rb'));local source=file:read('*a');file:close()
local section=assert(source:match('%-%- BEGIN JUMP MOTION(.-)%-%- END JUMP MOTION'))
local function controller()
    local state={mGrounded=true,mWasGrounded=true,mVerticalSpeed=0,mSpeed=0,mGunOut=false}
    local settings={JumpAnticipation=0.1,JumpSpeed=5,JumpRisePoseTime=0.17,JumpLandingTime=0.24,JumpMinLandingAirTime=0.09}
    local env=setmetatable({State=state,Settings=settings,Actor={GetActorLocation=function() return {} end},Cue=function() end},{__index=_G})
    local f=assert(loadstring(section..'\nreturn UpdateJumpIntent, UpdateJumpMotion'));setfenv(f,env)
    local intent,motion=f()
    return state,intent,motion
end
for _,fps in ipairs({30,60,144}) do
    local state,intent,motion=controller();local dt=1/fps;local time=0;local last=true;local launched=false;local landed=false
    for frame=1,math.ceil(1.4/dt) do
        intent(dt,true,frame==1)
        if not state.mGrounded then
            if not launched then
                assert(time>=0.1-dt-0.00001,'jump must retain a short anticipation')
                launched=true
            end
            state.mVerticalSpeed=state.mVerticalSpeed-15*dt
            state.height=(state.height or 0)+state.mVerticalSpeed*dt
            if state.height<=0 and state.mVerticalSpeed<0 then state.mGrounded=true;state.mVerticalSpeed=0;landed=true end
        end
        motion(dt)
        if frame==1 then assert(state.mJumpPhase==1 and state.mGrounded,'takeoff pose starts before capsule rises') end
        if last==false and state.mGrounded then assert(state.mJumpPhase==3,'contact enters landing') end
        if not state.mGrounded and state.mVerticalSpeed<=0 then assert(state.mJumpPhase==2,'descent must use airborne pose') end
        last=state.mGrounded;time=time+dt
    end
    assert(launched and landed and state.mJumpPhase==0,'return to locomotion after landing')
end
do
    local s,intent,motion=controller();intent(0.016,true,true);intent(0.016,false,false);motion(0.016)
    assert(s.mJumpPending==nil and s.mGrounded and s.mJumpPhase==0,'an interrupted windup must not launch later')
end
do
    local s,intent,motion=controller();s.mGrounded=false;s.mVerticalSpeed=-1;motion(0.016)
    assert(s.mJumpPhase==2,'walking off a ledge must skip the takeoff pose')
    s.mGrounded=true;motion(0.016);assert(s.mJumpPhase==0,'tiny floor gaps must not trigger landing')
    s.mGrounded=false;s.mVerticalSpeed=-4;for i=1,10 do motion(0.016) end
    s.mGrounded=true;s.mSpeed=4;motion(0.016)
    assert(s.mJumpPhase==3 and s.mLandLeft<=0.12,'running landing must recover promptly')
    intent(0.016,true,true);motion(0.016);assert(s.mJumpPhase==1,'a new jump may interrupt landing')
end
do
    local s,intent,motion=controller();s.mGrounded=false;s.mVerticalSpeed=-3;s.mGunOut=true
    motion(0.016);s.mGunOut=false;motion(0.016)
    assert(s.mJumpGunBlend>0 and s.mJumpGunBlend<1,'gun pose blends without restarting jump phase')
end
print('PASS jump anticipation, launch/air/contact/recovery at 30/60/144 FPS, ledges, interruption, running land, jump chaining and gun pose blend')
