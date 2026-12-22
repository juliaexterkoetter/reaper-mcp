-- Runs only inside the disposable REAPER of the real-host workflow. It plays the
-- user's part (tabs, playback, manual edits) and reads state without the bridge.
local folder = reaper.GetResourcePath() .. "/driver/"
local function exists(path)
  local file = io.open(path, "rb")
  if file then file:close() end
  return file ~= nil
end
local function poll()
  if exists(folder .. "request.lua") then
    local chunk, problem = loadfile(folder .. "request.lua")
    os.remove(folder .. "request.lua")
    local ok, value = false, problem
    if chunk then ok, value = pcall(chunk) end
    local out = io.open(folder .. "response.tmp", "wb")
    out:write(ok and "ok\n" or "error\n", tostring(value))
    out:close()
    os.rename(folder .. "response.tmp", folder .. "response.txt")
  end
  reaper.defer(poll)
end
poll()
