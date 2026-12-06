local f=assert(io.open(TEST_SCRIPT_ROOT..'CinematicDirector.lua','rb'));local source=f:read('*a');f:close()
local voices={}
local env=setmetatable({Vector={new=function(x,y,z)return {x=x,y=y,z=z}end},
    Audio={PlaySound=function(path)voices[#voices+1]=path;return 1 end,StopSound=function()end,SetMusicVolume=function()end}}, {__index=_G})
local apiSource=source..[[
return {Scenes=Scenes,Select=function(S)Script=S;return Total()end,Sample=Sample,Length=LineLength,
    Reached=Reached,Speak=SpeakLine}
]]
local chunk=assert(loadstring(apiSource));setfenv(chunk,env);local api=chunk()
local S=api.Scenes
assert(S.Intro.Lines[1].Text=='이번 주 과제 얼마나 진행했지?' and S.Intro.Lines[12].Speaker=='B')
assert(S.Intro.Lines[13].Text=='어? 이거 왜 전체화면이 안 꺼져?')
assert(S.Intro.Lines[14].Text=='잠깐, 우리 손이 왜 이래?')
assert(S.Intro.Beats.Absorb<S.Intro.Beats.Arrival and S.Intro.Beats.Arrival<S.Intro.Beats.Inspect)
assert(S.Intro.Beats.Inspect<S.Intro.Beats.CoachArrival)
assert(S.HunterWin.Stage=='West' and S.HunterWin.Chapter=='강제 로그아웃')
assert(S.HunterWin.Lines[1].Action=='Logout' and S.HunterWin.Lines[2].Action=='Respawn')
assert(S.HunterWin.Lines[3].Text=='게임 속으로 도망쳐도 잡혀오다니.')
assert(S.HunterWin.Beats.Guard==5,'guard reveal tracks its named beat after new opening cuts')
assert(S.HiderWin.Lines[9].Text=='게임에 들어간 것까지 꿈이었어?\n이럴 수가.')
assert(S.Intro.Lines[19].Speaker=='A','reference voice casting assigns the play invitation to A')
local pending,connected=0,0
for _,scene in pairs(S)do
    api.Select(scene)
    local clock=scene.TitleTime
    local expectedStage=scene.Stage or 'Lab'
    for i,line in ipairs(scene.Lines)do
        expectedStage=line.Stage or expectedStage
        local actual,index,_,stage=api.Sample(clock+.001)
        assert(actual==line and index==i and stage==expectedStage,'timeline and stage agree at every cut')
        clock=clock+api.Length(line)
        if line.VoicePending then pending=pending+1 end
        if line.Voice then
            connected=connected+1
            local audio=assert(io.open(TEST_SCRIPT_ROOT..'../Audio/Voice/VO_'..line.Voice..'.wav','rb'))
            assert(audio:read(4)=='RIFF','each spoken line has a real WAV file');audio:close()
            local before=#voices;api.Speak(line)
            assert(#voices==before+1 and voices[#voices]=='Audio/Voice/VO_'..line.Voice..'.wav')
        end
    end
end
assert(pending==0 and connected==31,'all 31 spoken lines are connected')
local before=#voices;api.Speak({Voice='not_installed',VoicePending=true});assert(#voices==before,'future pending lines remain silent')
api.Speak(S.Intro.Lines[1]);assert(voices[#voices]=='Audio/Voice/VO_Intro_01_A.wav','unchanged TTS retains its existing filename')
api.Select(S.Intro)
assert(not api.Reached('Inspect',S.Intro.Beats.Arrival) and api.Reached('Inspect',S.Intro.Beats.Inspect))
print('PASS game-world story, named cut beats, all stage transitions, forced logout/respawn and complete TTS wiring and voice casting')
