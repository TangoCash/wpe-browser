--[[
	webbrowser.lua v1.00 - ordinary web pages in wpe-browser (--web)

	Asks for the address on the screen. The keys: tab stops with the
	arrows and OK, BLUE for a pointer, YELLOW for another address,
	CH+/CH- scroll, EXIT goes back, MENU quits.

	License: WTFPLv2
]]

plugin_title = "Internet"

local n = neutrino()

local BROWSER  = "/usr/bin/wpe-browser"
local LOG_FILE = "/tmp/wpe-browser.log"

-- the browser grabs the remote; drop whatever neutrino still got (keys
-- before the grab, the release of MENU): until 300 ms without any input
local function drainInput()
	local quiet = 0
	repeat
		local msg = n:GetInput(100)
		if msg == nil or msg == RC.timeout or msg < 0 then
			quiet = quiet + 1
		else
			quiet = 0
		end
	until quiet >= 3
end

-- "grabbed" once the browser has the remote (an input device open),
-- "gone" when it does not run
local function browserState()
	local p = io.popen("pid=$(pidof wpe-browser) || { echo gone; exit; }; "
		.. "ls -l /proc/$pid/fd 2>/dev/null | grep -q /dev/input/ && echo grabbed")
	local state = p and p:read("*l")
	if p then p:close() end
	return state
end

local function main()
	local f = io.open(BROWSER, "r")
	if not f then
		messagebox.exec{ caption = plugin_title, text = "Browser " .. BROWSER .. " fehlt", buttons = { "ok" } }
		return
	end
	f:close()
	local h = hintbox.new{ caption = plugin_title, text = "Der Browser wird gestartet ...\n\n"
		.. "Pfeile/OK: Auswahl, BLAU: Zeiger, GELB: Adresse\nCH+/CH-: Blättern, EXIT: zurück, MENU: Beenden" }
	h:paint()

	-- neutrino's screenshot asks the browser for its page on this FIFO
	local cmd = BROWSER .. " --web --command-fifo /tmp/openhbbtvbrowser.cmd --screen-file /tmp/openhbbtvbrowser.screen"
	print("[webbrowser] " .. cmd)
	-- the pages' videos play on the receiver's decoders, through neutrino's
	-- API: a token good for that only, for as long as a web session (not logged)
	local token = n.HbbtvToken and n:HbbtvToken()
	if token then
		cmd = "HBBTV_TOKEN=" .. token .. " " .. cmd
	end
	-- afterwards stop what it left behind, which also brings live TV back
	local stop = "wget -q -O /dev/null --post-data ''"
		.. (token and (" --header 'Authorization: Bearer " .. token .. "'") or "")
		.. " 'http://127.0.0.1/api/v1/hbbtv/stop'"
	-- the browser runs on its own and the plugin returns (hbbtv.lua)
	os.execute("(" .. cmd .. " > " .. LOG_FILE .. " 2>&1; " .. stop .. ") &")
	for i = 1, 300 do
		n:GetInput(100)
		local state = browserState()
		if state == "grabbed" or (state == "gone" and i > 20) then break end
	end
	drainInput()
	h:hide()
end

main()
collectgarbage()
