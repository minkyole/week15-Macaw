local f=assert(io.open(TEST_SCRIPT_ROOT.."PlayerController.lua","rb"));local s=f:read("*a");f:close()
s=s:gsub("\r\n","\n")
local model=s:match("%-%- BEGIN ROLE GUIDE MODEL(.-)%-%- END ROLE GUIDE MODEL")
local G=assert(loadstring(model.." return RoleGuide"))()
local st={};local r={State="Waiting",Number=1}
assert(not G.Update(st,r,"Hider",true,0,false) and st.Key==nil)
r.State="Playing";r.IntroLeft=4
assert(not G.Update(st,r,"Hunter",true,.1,false) and st.Key==nil,"never infer role during intro")
r.IntroLeft=0
assert(not G.Update(st,r,"Hunter",false,.1,false) and st.Key==nil,"down/pending roles wait for recovery")
assert(G.Update(st,r,"Hider",true,.1,false) and st.Key=="1:Hider" and st.Left==14)
assert(not G.Update(st,r,"Hider",true,15,false),"automatic card expires")
assert(G.Update(st,r,"Hider",true,.1,true) and st.Manual,"toggle reopens")
assert(G.Update(st,r,"Hider",true,30,false),"manual card stays open")
assert(not G.Update(st,r,"Hider",true,.1,true),"toggle closes")
assert(G.Update(st,r,"Hunter",true,.1,false) and st.Key=="1:Hunter","actual role change shows fresh card")
r.State="Ended";assert(not G.Update(st,r,"Hunter",true,0,false) and st.Key==nil)
r.State="Playing";assert(G.Update(st,r,"Hunter",true,0,false),"same round number in new match still shows")
-- Exercise actual draw function with real keyboard/PS/Xbox/Nintendo mappings and mock UI.
local draw=s:match("local function DrawRoleGuide(.-)\nend\n\nlocal function UpdateHUD")
local controls=s:match("local function ControlHint(.-)\nend\nlocal function PadMenuSelection")
local out={};local env=setmetatable({State={},Config={},Scale=1,UI={GetScreenSize=function()return 1920,1080 end},Story=nil,Game={IsDown=function(e)return e.Down end},
    Key={F1=1,MouseRight=2,MouseLeft=3,Q=4,E=5,R=6,T=7,Shift=8,Space=9,Tab=10,Alt=11},GamepadButton={DpadUp=1},
    Input={WasPressed=function()return false end,WasGamepadButtonPressed=function()return false end},
    Txt=function(id,v,o)out[id]={v,o}end,Img=function(id,v,o)out[id]={v,o}end,
    Cream={},Gold={},Dim={}}, {__index=_G})
local chunk=assert(loadstring("local Controls={}\n"..model.."\nlocal function ControlHint"..controls.."\nend\nlocal function DrawRoleGuide"..draw.."\nend\nreturn {Draw=DrawRoleGuide,Controls=Controls}"));setfenv(chunk,env);local api=chunk()
for _,role in ipairs({"Hider","Hunter"})do
    for _,pad in ipairs({"Keyboard","PlayStation","Xbox","Nintendo"})do
        api.Controls.Pad=pad~="Keyboard" and {Type=pad} or nil
        env.State.mRoleGuide=nil;out={};api.Draw({Role=role},{State="Playing",Number=1},0)
        for i=1,6 do assert(out["RoleGuideAction"..i][1]==(role=="Hider" and "RoleInstructionsHider" or "RoleInstructionsHunter")) end
        local expected=pad=="PlayStation" and "L2" or pad=="Xbox" and "LT" or pad=="Nintendo" and "ZL" or "우클릭"
        assert(out.RoleGuideInput1[1]:find(expected,1,true),"input label follows actual connected controller")
        assert(out.RoleGuideDetail1 and out.RoleGuideCommon)
        local panel=out.RoleGuidePanel[2]
        for id,row in pairs(out)do
            if id:find("RoleGuide",1,true) and row[2].Size then
                local o=row[2];assert(o.Y+o.Height<=panel.Y+panel.Height,"caption/footer must stay inside panel: "..id)
            end
        end
        for i=1,6 do
            local tile=out["RoleGuideCaption"..i][2];local text=out["RoleGuideDetail"..i][2]
            assert(text.Y+text.Height<=tile.Y+tile.Height,"detail must stay within its tile")
        end
        assert(env.Scale==1,"guide scaling must not affect the rest of the HUD")
        if pad=="PlayStation" then assert(out.RoleGuideAction1[2].UV[1]==0) end
    end
end
for _,name in ipairs({"Hider","Hunter"})do
    local image=assert(io.open(TEST_SCRIPT_ROOT.."../UI/RoleInstructions"..name..".png","rb"))
    assert(image:read(8)==string.char(137).."PNG\r\n"..string.char(26).."\n");image:close()
end
print("PASS role guide actual-role gating, intro/recovery wait, expiry/reopen/new match, six action diagrams and keyboard/PS/Xbox/Nintendo rendering")
