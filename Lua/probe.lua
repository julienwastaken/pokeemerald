-- One-shot snapshot of the battle + link state. Load it with File > Load script.
-- Fill in LINKCB from: grep -n "gLinkCallback" pokeemerald.map
local LINKCB = 0x03003140   -- gLinkCallback

local MAINFUNC = 0x03005d04 -- gBattleMainFunc
local CTRL     = 0x03005d60 -- gBattlerControllerFuncs
local EXEC     = 0x02024278 -- gBattleControllerExecFlags
local TASKS    = 0x03005e00 -- gTasks
local VL       = 0x02022b0c -- gVLinkMailbox

console:log(string.format("main=%08X c0=%08X c1=%08X exec=%08X linkcb=%08X",
  emu:read32(MAINFUNC), emu:read32(CTRL), emu:read32(CTRL + 4), emu:read32(EXEC), emu:read32(LINKCB)))

console:log(string.format("vlink open=%d ready=%d session=%d out head/tail=%d/%d in head/tail=%d/%d",
  emu:read8(VL + 0), emu:read8(VL + 1), emu:read8(VL + 3),
  emu:read8(VL + 4), emu:read8(VL + 5), emu:read8(VL + 6), emu:read8(VL + 7)))

for i = 0, 15 do
  local base = TASKS + i * 40
  if emu:read8(base + 4) == 1 then
    console:log(string.format("task %d %08X data0=%d data1=%d", i, emu:read32(base),
      emu:read16(base + 8), emu:read16(base + 10)))
  end
end
console:log("probe done")