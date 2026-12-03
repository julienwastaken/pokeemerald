local ROLE = "client"          -- "host" in window 1, "client" in window 2
local PLAYER_ROLE = "hunter"   -- "runner" or "hunter" (only the hunter gets the compass)
local PORT = 8888
local HOST_IP = "127.0.0.1"

local MAILBOX  = 0x020377e8    -- gGhostMailbox
local OUTBOX   = 0x020377f0    -- gGhostOutbox
local VL       = 0x02022b0c    -- gVLinkMailbox
local RECV     = 0x03003124    -- gReceivedRemoteLinkPlayers
local LPLAYERS = 0x020229e8    -- gLinkPlayers
local MONEY_OUT = 0x0203d194   -- gMoneyOutbox
local MONEY_IN  = 0x0203d198   -- gMoneyInbox
local PVP       = 0x020377fc   -- gPvpMailbox
local ROLE_ADDR = 0x02037804   -- gPlayerRole
local CALLER    = 0x02022d18   -- gVLinkOpenCaller (debug)

-- gPvpMailbox byte offsets
local PVP_SEND_CHALLENGE, PVP_SEND_ACCEPT, PVP_SEND_DECLINE = 0, 1, 2
local PVP_GOT_CHALLENGE, PVP_GOT_ACCEPT, PVP_GOT_DECLINE = 3, 4, 5

local RING = 16
local OFF_GAMEOPEN, OFF_PEERREADY, OFF_MYID, OFF_SESSION = 0, 1, 2, 3
local OFF_OUTHEAD, OFF_OUTTAIL, OFF_INHEAD, OFF_INTAIL = 4, 5, 6, 7
local OUT_BASE = 8
local IN_BASE = 8 + RING * 16

local conn = nil
local inbuf = ""
local inQueue = {}          -- each entry: { s = session, w = {8 words} }
local remoteSession = 0     -- highest link session the other game has opened
local remoteOpenNow = 0     -- session the other game has open right now (0 = closed)
local remoteOpened = {}     -- remoteOpened[s] = true once the other game has opened session s
local myLastOpened = 0      -- highest session this game has opened
local wasOpen = false
local openSession = 0      -- session number of the currently/last open link
local lastSentSession = nil
local lastLoggedSession = nil

local function handleLine(line)
  local g, n, x, y, gen = line:match("^P,(%d+),(%d+),(%d+),(%d+),(%d+)$")
  if g then
    emu:write8(MAILBOX + 3, tonumber(gen))
    emu:write8(MAILBOX + 1, tonumber(g))
    emu:write8(MAILBOX + 2, tonumber(n))
    emu:write16(MAILBOX + 4, tonumber(x))
    emu:write16(MAILBOX + 6, tonumber(y))
    emu:write8(MAILBOX, 1)
    return
  end
  local k = {line:match("^K,(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+)$")}
  if #k == 9 then
    local words = {}
    for i = 2, 9 do words[#words + 1] = tonumber(k[i]) end
    inQueue[#inQueue + 1] = { s = tonumber(k[1]), w = words }
    return
  end
  if line == "C" then
    emu:write8(PVP + PVP_GOT_CHALLENGE, 1)
    console:log("challenge received")
    return
  elseif line == "A" then
    emu:write8(PVP + PVP_GOT_ACCEPT, 1)
    console:log("challenge accepted")
    return
  elseif line == "D" then
    emu:write8(PVP + PVP_GOT_DECLINE, 1)
    console:log("challenge declined")
    return
  end
  local m = line:match("^M,(%d+)$")
  if m then
    emu:write32(MONEY_IN, emu:read32(MONEY_IN) + tonumber(m))
    console:log("received " .. m .. " money from the other player")
    return
  end
  local o = line:match("^O,(%d+)$")
  if o then
    o = tonumber(o)
    remoteOpened[o] = true
    remoteOpenNow = o
    if o > remoteSession then remoteSession = o end
    return
  end
  local z = line:match("^Z,(%d+)$")
  if z then
    if remoteOpenNow == tonumber(z) then remoteOpenNow = 0 end
  end
end

local function onReceived()
  if not conn then return end
  local data, err = conn:receive(1024)
  if data then
    inbuf = inbuf .. data
    for line in inbuf:gmatch("([^\n]*)\n") do
      handleLine(line)
    end
    inbuf = inbuf:match("([^\n]*)$")
  end
end

if ROLE == "host" then
  local server, err = socket.bind(nil, PORT)
  if not server then
    console:error("bind failed (is another copy running? restart mGBA): " .. tostring(err))
    return
  end
  server:listen()
  server:add("received", function()
    conn = server:accept()
    if conn then
      conn:add("received", onReceived)
      console:log("client connected")
    end
  end)
  console:log("waiting for client...")
else
  local c, err = socket.connect(HOST_IP, PORT)
  if not c then
    console:error("connect failed: " .. tostring(err))
    return
  end
  conn = c
  conn:add("received", onReceived)
  console:log("connected to host")
end

-- send everything the game queued, tagged with the session it belongs to
local function pumpOut(session)
  local head = emu:read8(VL + OFF_OUTHEAD)
  local tail = emu:read8(VL + OFF_OUTTAIL)
  while tail ~= head do
    local words = {}
    for w = 0, 7 do
      words[#words + 1] = emu:read16(VL + OUT_BASE + tail * 16 + w * 2)
    end
    conn:send("K," .. session .. "," .. table.concat(words, ",") .. "\n")
    tail = (tail + 1) % RING
  end
  emu:write8(VL + OFF_OUTTAIL, tail)
end

-- hand the game only packets from its current session; later sessions wait in the queue
local function pumpIn(session)
  local head = emu:read8(VL + OFF_INHEAD)
  local tail = emu:read8(VL + OFF_INTAIL)
  while #inQueue > 0 and inQueue[1].s == session and ((head + 1) % RING) ~= tail do
    local words = table.remove(inQueue, 1).w
    for w = 0, 7 do
      emu:write16(VL + IN_BASE + head * 16 + w * 2, words[w + 1])
    end
    head = (head + 1) % RING
  end
  emu:write8(VL + OFF_INHEAD, head)
end

local function dropOld(session, open)
  while #inQueue > 0 and inQueue[1].s < session do
    table.remove(inQueue, 1)
  end
end

local lastPos = ""
local lastLog = ""
local frames = 0
callbacks:add("frame", function()
  frames = frames + 1
  emu:write8(VL + OFF_MYID, ROLE == "host" and 0 or 1)
  emu:write8(ROLE_ADDR, PLAYER_ROLE == "hunter" and 1 or 0)

  if conn and frames % 6 == 0 then
    local msg = string.format("P,%d,%d,%d,%d,%d\n",
      emu:read8(OUTBOX + 1), emu:read8(OUTBOX + 2),
      emu:read16(OUTBOX + 4), emu:read16(OUTBOX + 6), emu:read8(OUTBOX + 3))
    if msg ~= lastPos then
      conn:send(msg)
      lastPos = msg
    end
  end

  if conn then
    if emu:read8(PVP + PVP_SEND_CHALLENGE) == 1 then
      conn:send("C\n"); emu:write8(PVP + PVP_SEND_CHALLENGE, 0); console:log("challenge sent")
    end
    if emu:read8(PVP + PVP_SEND_ACCEPT) == 1 then
      conn:send("A\n"); emu:write8(PVP + PVP_SEND_ACCEPT, 0); console:log("accept sent")
    end
    if emu:read8(PVP + PVP_SEND_DECLINE) == 1 then
      conn:send("D\n"); emu:write8(PVP + PVP_SEND_DECLINE, 0); console:log("decline sent")
    end
  end

  local owed = emu:read32(MONEY_OUT)
  if conn and owed > 0 then
    conn:send("M," .. owed .. "\n")
    emu:write32(MONEY_OUT, 0)
    console:log("sent " .. owed .. " money to the other player")
  end

  local nowOpen = (emu:read8(VL + OFF_GAMEOPEN) == 1)

  -- While the link is closed, tell the game which session number its next open should use.
  -- Join the other game's session if it is open in one we haven't used; otherwise use a fresh number.
  if not nowOpen then
    local nextSession
    if remoteOpenNow > myLastOpened then
      nextSession = remoteOpenNow
    else
      nextSession = math.max(myLastOpened, remoteSession) + 1
    end
    if nextSession > 255 then nextSession = 255 end
    emu:write8(VL + OFF_SESSION, nextSession)
  end
  local session = emu:read8(VL + OFF_SESSION)

  if nowOpen and not wasOpen then
    openSession = session
    if session > myLastOpened then myLastOpened = session end
  end
  if conn and wasOpen and not nowOpen then
    conn:send("Z," .. openSession .. "\n")   -- the session that just closed, not the next one
  end
  wasOpen = nowOpen

  if nowOpen and session ~= lastLoggedSession then
    console:log(string.format("opened session %d, from 0x%08X", session, emu:read32(CALLER)))
    lastLoggedSession = session
  end

  if conn and nowOpen and session ~= lastSentSession then
    conn:send("O," .. session .. "\n")
    lastSentSession = session
  end

  -- ready once the other game has opened this session; it stays ready if the other
  -- game closes first, so this game can finish its own close handshake
  emu:write8(VL + OFF_PEERREADY, (nowOpen and remoteOpened[session]) and 1 or 0)

  if conn then pumpOut(openSession) end   -- tag with the session these packets were sent in
  dropOld(session, nowOpen)
  if nowOpen then pumpIn(session) end

  if frames % 30 == 0 then
    local s = string.format("link open=%d ready=%d recv=%d sess=%d/%d  p0.tid=%08X p1.tid=%08X",
      emu:read8(VL + OFF_GAMEOPEN), emu:read8(VL + OFF_PEERREADY), emu:read8(RECV),
      session, remoteSession,
      emu:read32(LPLAYERS + 4), emu:read32(LPLAYERS + 28 + 4))
    if s ~= lastLog then
      console:log(s)
      lastLog = s
    end
  end
end)