local function read(name)local f=assert(io.open(TEST_SCRIPT_ROOT..name,"rb"));local s=f:read("*a");f:close();return (s:gsub("\r\n","\n"))end
local cine=read("CinematicDirector.lua")
local enter=assert(cine:match("local function Enter%((.-)\nlocal function ActEnding"))
local act=assert(cine:match("local function Act%((.-)\n%-%-%-%-+ 카메라"))
local vec={};vec.__index=vec;local function v(x,y,z)return setmetatable({x=x,y=y,z=z},vec)end
vec.__add=function(a,b)return v(a.x+b.x,a.y+b.y,a.z+b.z)end;vec.__mul=function(a,b)return v(a.x*b,a.y*b,a.z*b)end
local cast={CoachA={Coach=true},CoachB={Coach=true}}
local env=setmetatable({Cast=cast,Lab={CoachA={},CoachB={}},West={RunDir=v(1,0,0),Side=v(0,1,0),Run=0,Street={0,0}},
    V=function(t)return v(t[1],t[2],0)end,Ground=function(x,y)return v(x,y,0)end,
    BeginTransfer=function()end,SpeakLine=function()end,Cue=function()end,
    Reached=function(name,i)return name=="CoachArrival" and i>=25 end,AtBeat=function(name,i)return name=="CoachArrival" and i==25 end,
    Play=function(p,a)p.Animation=a end,Place=function(p,at)p.At=at;p.Hidden=false end,Hide=function(p)p.Hidden=true end}, {__index=_G})
local c=assert(loadstring("local function Enter("..enter.."\nlocal function Act("..act.."\nreturn Act"));setfenv(c,env);local run=c()
run({},24,.5,"West");assert(cast.CoachA.Hidden and cast.CoachB.Hidden)
run({Action="CoachArrival"},25,.5,"West");assert(cast.CoachA.Animation=="Walking" and cast.CoachB.Animation=="Walking")
run({Action="CoachArrival"},25,.99,"West");assert(cast.CoachA.Animation=="Standing Idle" and cast.CoachB.Animation=="Standing Idle","walk stops at end of approach even inside same cut")
run({},26,.2,"West");local x=cast.CoachA.At.x;assert(cast.CoachA.Animation=="Standing Idle")
run({},26,.9,"West");assert(cast.CoachA.At.x==x and cast.CoachB.Animation=="Standing Idle","both coaches wait without foot sliding during dialogue")
-- The escape endpoint persists at later west shots, rather than resetting to the lane.
cast.A={Coach=false};env.Lab.A={};env.West.Lanes={A=v(0,0,0)}
env.AtBeat=function(name,i)return name=="CoachArrival" and i==25 or name=="Escape" and i==19 end
env.Reached=function(name,i)return name=="CoachArrival" and i>=25 or name=="Escape" and i>=19 end
run({Action="Escape"},19,.5,"West");assert(cast.A.At.x==2.25)
run({},26,.1,"West");assert(cast.A.At.x==4.5)
run({},27,.9,"West");assert(cast.A.At.x==4.5,"student escape distance must survive cut changes")
-- Exercise the actual animation path selection, not the test's animation stub.
local play=assert(cine:match("local function Play%((.-)\nlocal function Place"))
local pc=assert(loadstring("local function Play("..play.."\nreturn Play"))()
local paths={};local person={Mesh={PlayAnimation=function(_,path)paths[#paths+1]=path end,BeginAnimationBlend=function()end}}
pc(person,"Walking");pc(person,"Walking");pc(person,"Running")
assert(#paths==2 and paths[1]=="Animations/ActionAdventure/walking.masset" and paths[2]=="Animations/ActionAdventure/running.masset","cinematic must use in-place locomotion and not restart the same clip")
local player=read("PlayerController.lua")
local prefix=assert(player:match("function NetworkView.Tick%((.-)    State.mAction ="))
local pe=setmetatable({Shared={},State={},NetworkView={},Clamp=function(a)return a end,ReadNetworkSnapshot=function()end}, {__index=_G})
local p=assert(loadstring("return function("..prefix.." error('owning snapshot required before presentation') end"));setfenv(p,pe);local tick=p()
tick(.016,nil,{});tick(.016,"",{});tick(.016,"R",{});pe.Shared.Config={};pe.Shared.Game={};tick(.016,"R",{})
local binding=read("../../../Source/Engine/Private/FLuaBindings.cpp");assert(binding:find('{"F1", Core::EKey::F1}',1,true),"guide toggle key must exist in actual Lua bindings")
print("PASS two-coach approach-to-idle transition, stationary dialogue, delayed owning snapshot and real F1 binding")
