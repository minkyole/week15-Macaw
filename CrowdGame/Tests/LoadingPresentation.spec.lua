local File = assert(io.open(TEST_SCRIPT_ROOT .. "CinematicDirector.lua", "rb"))
local Source = File:read("*a"):gsub("\r\n", "\n")
File:close()

local Sections = {}
for _, Name in ipairs({"RegionLeft", "StageOrder", "Prefetch", "StageReady"}) do
    Sections[#Sections + 1] = assert(Source:match("(local function " .. Name .. "%b().-\nend)"))
end
Sections[#Sections + 1] = assert(Source:match("(function Tick%b().-\nend)"))

local Pending, LabPending = 1, 0
local ShotReady, HudReady, ReadyValue = false, false, nil
local Environment = setmetatable({
    Regions = {Lab = {"Lab", "Lab"}}, StageAssets = {}, Script = {}, Scenes = {}, Ending = false,
    Ready = false, Camera = {}, Clock = 0, Length = 10,
    V = function(Value) return Value end,
    UI = {GetScreenSize = function() return 1280, 720 end},
    Sample = function() return nil, 0, 0, "Lab" end,
    Act = function() end, UpdateTransfers = function() end, UpdateVoice = function() end,
    Shot = function() ShotReady = true end,
    Draw = function() end, EndHUD = function() HudReady = true end,
    Session = function() end, Txt = function() end, Skipped = function() return false end,
    World = {
        PrefetchTextures = function(Name) return Name and LabPending or Pending end,
        SetSessionValue = function(Key, Value)
            assert(Key == "Macaw.Cinematic.Ready" and ShotReady and HudReady)
            ReadyValue = Value
        end,
    },
}, {__index = _G})

local Chunk = assert(loadstring(table.concat(Sections, "\n")))
setfenv(Chunk, Environment)
Chunk()

Environment.Tick(100)
assert(not Environment.Ready and not ReadyValue and not ShotReady, "pending assets outside the stage bounds must keep the entire cinematic covered")

Pending = 0
Environment.Tick(100)
assert(Environment.Ready and ReadyValue == "1" and Environment.Clock == 0, "the first shot must be prepared before revealing the cinematic at time zero")

LabPending = 1
Environment.Tick(1)
assert(Environment.Clock == 0, "late assets must hold the playhead")
LabPending = 0
Environment.Tick(1)
assert(Environment.Clock == 1)
print("PASS cinematic waits for the complete scene and prepares the first shot before revealing it")
