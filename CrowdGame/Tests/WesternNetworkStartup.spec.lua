local f=assert(io.open(TEST_SCRIPT_ROOT.."Maps/WesternDesertTown.lua","rb"));local source=f:read("*a");f:close()
local vector={};vector.__index=vector;vector.__add=function(a,b)return setmetatable({x=a.x+b.x,y=a.y+b.y,z=a.z+b.z},vector)end
local V={new=function(x,y,z)return setmetatable({x=x,y=y,z=z},vector)end}
for _,mode in ipairs({"DedicatedServer","ListenServer","Client","Standalone"})do
    local made,hud,starts={},0,nil
    local env=setmetatable({Shared={},Vector=V}, {__index=_G})
    env.World={GetNetMode=function()return mode end,EnsureHUD=function()hud=hud+1;assert(mode~="DedicatedServer");return true end,
        SpawnScriptActor=function(name,path)
            made[name]=path
            if path=="Scripts/GameMode.lua" then env.Shared.Config={};env.Shared.Game={} end
            return true
        end,
        FindActor=function(name)assert(name=="WesternSpawn_Player");return {GetActorTransform=function()return {Location=V.new(1,2,3)}end}end,
        SetServerSpawnPoints=function(poses)starts=poses;return true end}
    local chunk=assert(loadstring(source));setfenv(chunk,env);chunk();env.BeginPlay()
    assert(made["Western Game Mode"]=="Scripts/GameMode.lua","all modes publish rules before resident registration")
    if mode=="Client" then
        assert(hud==1 and made["Network Player Controller"]=="Scripts/PlayerController.lua","client gets current HUD/snapshot controller")
        assert(not env.Shared.Config.WesternPractice and not starts)
    elseif mode=="DedicatedServer" or mode=="ListenServer" then
        assert(hud==(mode=="ListenServer" and 1 or 0) and not made["Network Player Controller"])
        assert(#starts>=17,"street starts cover all 16 player slots and leave a spare")
        for index,pose in ipairs(starts) do
            for other=1,index-1 do
                local dx=pose.Location.x-starts[other].Location.x
                local dy=pose.Location.y-starts[other].Location.y
                assert(dx*dx+dy*dy>16,"one player must not block two starts")
            end
        end
        assert(not env.Shared.Config.WesternPractice and not env.Shared.Config.WesternIntroCinematic,"network match cannot inherit practice mode")
    else
        assert(hud==1 and not starts and env.Shared.Config.WesternPractice and env.Shared.Config.WesternIntroCinematic,
            "standalone practice remains available")
    end
end
print("PASS western startup modes and outdoor server spawn registration")
