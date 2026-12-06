local Root=assert(TEST_SCRIPT_ROOT)
for _,script in ipairs({'NpcCharacter.lua','WesternResident.lua','WesternTestResident.lua'})do
    local entry,playing,paused,plays,releases=nil,false,false,{},0
    local keys=setmetatable({},{__index=function(_,key)return key end})
    local tree={SetPatrolPaused=function(_,value)paused=value end,SetBlackboardBoolean=function()end,
        GetBlackboardBoolean=function(_,key)return key=='HasDestination'end,
        GetStateTreeState=function()return 0 end,IsPatrolMoving=function()return false end,StartResidentRoutine=function()return true end}
    local mesh={PlayAnimation=function(_,path,loop,rate)table.insert(plays,{path=path,loop=loop});return true end,
        IsAnimationPlaying=function()return playing end}
    local actor={GetName=function()return 'NPC_01'end,GetComponentByClass=function()return mesh end,
        StartPatrolStateTree=function()return tree end,AddActorWorldOffset=function()error('anger must not move toward shooter')end}
    local town={Ready=true,Clock=0,Keys=keys,ResidentHomes={NPC_01='Home'},ResidentIndices={NPC_01=1},Residents={},Jobs={},
        AnimationFor=function(_,path)return path end,Release=function()releases=releases+1 end}
    local shared={Config={Anim={Angry='Animations/Mixamo/Angry Gesture.masset',Down='down',GetUp='up'},NpcAngryTime=4},Western=town}
    shared.Game={Register=function()entry={Id='npc',Actor=actor};return entry end,Find=function()return nil end,
        IsDown=function()return false end,TryNpcAttack=function()return nil end,TryUseFacility=function()return nil end}
    local env=setmetatable({Shared=shared,Actor=actor,Vector={new=function()return {}end},
        World={GetName=function()return 'Village120'end}}, {__index=_G})
    local f=assert(loadfile(Root..script));setfenv(f,env);f();env.BeginPlay();env.Tick(0)
    assert(entry and entry.OnMistakenShot,script..' must bind mistaken-shot reaction')
    entry.OnMistakenShot()
    assert(paused and plays[#plays].path==shared.Config.Anim.Angry and plays[#plays].loop==false)
    local count=#plays
    entry.OnMistakenShot();assert(#plays==count,'repeat shots must not restart active anger')
    env.Tick(0.1);assert(paused,'wait for asynchronous animation load')
    playing=true;env.Tick(0.1);assert(paused)
    playing=false;env.Tick(0.1)
    assert(not paused and plays[#plays].path~=shared.Config.Anim.Angry,'return to original routine once')
    count=#plays;env.Tick(0.1);assert(#plays==count,'anger must not loop')
    entry.OnMistakenShot();assert(paused)
    env.Tick(4.1);assert(not paused,'dedicated server timeout resumes patrol')
end
print('PASS village/western NPC one-shot anger, no chase, repeat-shot guard, async load, routine resume and server timeout')
