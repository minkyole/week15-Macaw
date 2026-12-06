local file=assert(io.open(TEST_SCRIPT_ROOT..'CinematicDirector.lua','rb'))
local source=file:read('*a'):gsub('\r\n','\n');file:close()
local sections={}
for _,name in ipairs({'RegionLeft','StageOrder','Prefetch','UpdateLoading','StageReady'})do
    sections[#sections+1]=assert(source:match('(local function '..name..'%b().-\nend)'))
end
local pending={Cast=1,Lab=2,West=3}
local readyValues={}
local env=setmetatable({Regions={Cast={'Cast','Cast'},Lab={'Lab','Lab'},West={'West','West'}},
    V=function(value)return value end,Script={},Scenes={HiderWin={}},Ending=false,
    StageAssets={},LoadWait=0,Ready=false,StageWait=0,
    World={PrefetchTextures=function(name)return pending[name]end,
        SetSessionValue=function(key,value)readyValues[key]=value end}}, {__index=_G})
local code=table.concat(sections,'\n')..'\nreturn {Prefetch=Prefetch,UpdateLoading=UpdateLoading,StageReady=StageReady}'
local chunk=assert(loadstring(code));setfenv(chunk,env);local api=chunk()
assert(api.Prefetch()==6,'all cinematic stages must be ready before first reveal')
api.UpdateLoading(100)
assert(not env.Ready and not readyValues['Macaw.Cinematic.Ready'],'elapsed timeout cannot reveal incomplete assets')
pending.Cast,pending.Lab,pending.West=0,0,0
assert(api.Prefetch()==0)
pending.Lab=1
assert(api.Prefetch()==1,'a previously clear region must be rechecked for newly requested assets')
assert(not api.StageReady('Lab',100),'stage timeout cannot reveal incomplete textures')
pending.Lab=0;api.UpdateLoading(.1)
assert(env.Ready and readyValues['Macaw.Cinematic.Ready']=='1')
assert(api.StageReady('Lab',.1))
print('PASS cinematic loading waits for all stages, rechecks late requests and never bypasses readiness on timeout')
