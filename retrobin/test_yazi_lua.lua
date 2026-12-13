-- test_yazi_lua.lua - Headless LuaJIT test harness for retro-art.yazi (Yazi 26.x).
--
-- Invoked by test_yazi_plugin.py via:
--   nvim --headless --clean -l retrobin/test_yazi_lua.lua \
--        <plugin_dir> <cache_dir> <manifest_json> <results_json>
--
-- Mocks Yazi 26.9.1 runtime globals (ya, fs, Command, ui, cx, Err) while
-- executing the REAL retro-art.yazi/main.lua and spawning the REAL
-- retro_render binary via vim.system().

local uv = vim.uv or vim.loop

local plugin_dir = arg[1]
local cache_dir = arg[2]
local manifest_path = arg[3]
local results_path = arg[4]

if not plugin_dir or not cache_dir or not manifest_path or not results_path then
	io.stderr:write("Usage: nvim --headless --clean -l test_yazi_lua.lua <plugin_dir> <cache_dir> <manifest_json> <results_json>\n")
	os.exit(2)
end

local function read_all(path)
	local f = assert(io.open(path, "rb"))
	local data = f:read("*a")
	f:close()
	return data
end

local function write_all(path, data)
	local f = assert(io.open(path, "wb"))
	f:write(data)
	f:close()
end

local manifest = vim.json.decode(read_all(manifest_path))

-- Recording state inspected after each test case.
local state = {
	spawns = {},
	image_shows = {},
	preview_widgets = {},
	emits = {},
	mtime_overrides = {},
}

local function reset_state()
	state.spawns = {}
	state.image_shows = {}
	state.preview_widgets = {}
	state.emits = {}
	state.mtime_overrides = {}
end

local function cache_key(job)
	local path = tostring(job.file.path or job.file.url or "")
	local skip = tonumber(job.skip) or 0
	local safe = path:gsub("[^%w]", "_")
	if #safe > 72 then
		safe = safe:sub(-72)
	end
	return string.format("%s/%s__skip%d.png", cache_dir:gsub("\\", "/"), safe, skip)
end

-- Yazi 26.9.1 runtime globals
_G.Err = function(msg)
	return tostring(msg)
end

_G.ya = {
	target_os = function()
		return (vim.fn.has("win32") == 1 or vim.fn.has("win64") == 1) and "windows" or "linux"
	end,
	file_cache = function(job)
		return cache_key(job)
	end,
	image_show = function(url, area)
		table.insert(state.image_shows, {
			cache = tostring(url),
			area = area,
		})
		return area
	end,
	preview_widget = function(job, widgets)
		table.insert(state.preview_widgets, {
			count = #widgets,
			texts = vim.tbl_map(function(w)
				return type(w) == "table" and w.text or tostring(w)
			end, widgets),
		})
	end,
	emit = function(name, payload)
		table.insert(state.emits, {
			name = name,
			payload = payload,
		})
	end,
	dbg = function(...) end,
}

_G.fs = {
	cha = function(path)
		local p = tostring(path)
		local st = uv.fs_stat(p)
		if not st then
			return nil
		end
		local mtime = state.mtime_overrides[p] or (st.mtime and st.mtime.sec or 0)
		return {
			len = st.size or 0,
			mtime = mtime,
		}
	end,
}

_G.ui = {
	Text = function(text)
		local obj = { text = tostring(text), _area = nil }
		function obj:area(a)
			self._area = a
			return self
		end
		return obj
	end,
}

_G.cx = {
	active = {
		current = { hovered = nil },
		preview = { skip = 0 },
	},
}

_G.Command = function(program)
	local cmd = { program = program, args = {} }
	function cmd:arg(a)
		if type(a) == "table" then
			for _, v in ipairs(a) do
				table.insert(self.args, tostring(v))
			end
		else
			table.insert(self.args, tostring(a))
		end
		return self
	end
	function cmd:output()
		local argv = { self.program }
		for _, v in ipairs(self.args) do
			table.insert(argv, v)
		end
		local t0 = uv.hrtime()
		local ok_call, obj_or_err = pcall(function()
			return vim.system(argv, { text = true }):wait()
		end)
		local ms = (uv.hrtime() - t0) / 1e6
		if not ok_call then
			table.insert(state.spawns, {
				program = self.program,
				args = self.args,
				ok = false,
				code = -1,
				ms = ms,
				err = tostring(obj_or_err),
			})
			return nil, tostring(obj_or_err)
		end
		local res = obj_or_err
		table.insert(state.spawns, {
			program = self.program,
			args = self.args,
			ok = (res.code == 0),
			code = res.code,
			ms = ms,
		})
		return {
			status = {
				success = (res.code == 0),
				code = res.code,
			},
			stdout = res.stdout or "",
			stderr = res.stderr or "",
		}, nil
	end
	return cmd
end

local function make_job(path, skip)
	return {
		file = {
			url = path,
			path = path,
		},
		area = { x = 0, y = 0, w = 80, h = 40 },
		skip = skip or 0,
		args = {},
	}
end

-- Load main.lua (and test init.lua shim resolution)
local report = {
	passed = 0,
	failed = 0,
	cases = {},
}

local function record(id, name, ok, detail, extra)
	if ok then
		report.passed = report.passed + 1
	else
		report.failed = report.failed + 1
	end
	local entry = {
		id = id,
		name = name,
		ok = ok,
		detail = detail or "",
	}
	if extra then
		for k, v in pairs(extra) do
			entry[k] = v
		end
	end
	table.insert(report.cases, entry)
end

-- L1: Load main.lua and init.lua shim
local main_path = plugin_dir:gsub("\\", "/") .. "/main.lua"
local init_path = plugin_dir:gsub("\\", "/") .. "/init.lua"
local plugin_ok, plugin = pcall(dofile, main_path)
record(
	"L1.1",
	"Load retro-art.yazi/main.lua",
	plugin_ok and type(plugin) == "table" and type(plugin.preload) == "function" and type(plugin.peek) == "function" and type(plugin.seek) == "function",
	plugin_ok and "main.lua exports preload/peek/seek" or tostring(plugin)
)

if not plugin_ok then
	write_all(results_path, vim.json.encode(report))
	os.exit(1)
end

-- Verify init.lua compatibility shim by temporarily mocking require(".main")
local orig_require = _G.require
_G.require = function(mod)
	if mod == ".main" then
		return plugin
	end
	return orig_require(mod)
end
local shim_ok, shim_val = pcall(dofile, init_path)
_G.require = orig_require
record(
	"L1.2",
	"Verify init.lua compatibility shim",
	shim_ok and shim_val == plugin,
	shim_ok and "init.lua delegates cleanly to .main" or tostring(shim_val)
)

-- L2: Preload + Peek + Cache Hit across every file in manifest
for idx, item in ipairs(manifest.files) do
	reset_state()
	local job = make_job(item.path, 0)
	local pre_ok, pre_err = plugin:preload(job)
	local spawns_after_preload = #state.spawns
	local spawn_args = state.spawns[1] and state.spawns[1].args or {}
	local render_ms = state.spawns[1] and state.spawns[1].ms or 0

	plugin:peek(job)
	local spawns_after_peek = #state.spawns
	local cache_hit = (spawns_after_preload == 1 and spawns_after_peek == 1)
	local shown = (#state.image_shows == 1) and state.image_shows[1].cache or nil
	local cleared_widgets = (#state.preview_widgets == 1 and state.preview_widgets[1].count == 0)

	local ok = (pre_ok == true) and (pre_err == nil) and cache_hit and (shown ~= nil) and cleared_widgets
	local detail
	if ok then
		detail = string.format("preload=1 spawn (%.1fms), peek=cache hit, image_show ok", render_ms)
	else
		detail = string.format(
			"pre_ok=%s err=%s spawns=%d->%d shown=%s widgets=%d",
			tostring(pre_ok),
			tostring(pre_err),
			spawns_after_preload,
			spawns_after_peek,
			tostring(shown),
			#state.preview_widgets
		)
	end
	record(
		string.format("L2.%02d", idx),
		"preload+peek " .. item.label,
		ok,
		detail,
		{
			file = item.path,
			label = item.label,
			ext = item.ext,
			cache_png = shown,
			spawn_args = spawn_args,
			render_ms = render_ms,
		}
	)
end

-- L3: Cache staleness invalidation (source mtime > cache mtime triggers re-render)
if #manifest.files > 0 then
	reset_state()
	local f0 = manifest.files[1].path
	local job = make_job(f0, 0)
	local cache = ya.file_cache(job)
	state.mtime_overrides[f0] = 2000000000
	state.mtime_overrides[cache] = 1000000000
	local ok_re, err_re = plugin:preload(job)
	local rerendered = (ok_re == true and #state.spawns == 1)
	record(
		"L3.1",
		"Cache invalidates when source mtime is newer",
		rerendered,
		rerendered and "re-rendered stale cache (1 spawn)" or string.format("ok=%s err=%s spawns=%d", tostring(ok_re), tostring(err_re), #state.spawns)
	)
end

-- L4: M:seek emits Yazi 26 ya.emit("peek", ...) and clamps at 0
do
	reset_state()
	local sample_url = manifest.files[1].path
	cx.active.current.hovered = { url = sample_url }
	cx.active.preview.skip = 3
	plugin:seek({ file = { url = sample_url }, units = 2 })
	plugin:seek({ file = { url = sample_url }, units = -10 })

	local ok_seek = (#state.emits == 2)
		and state.emits[1].name == "peek"
		and state.emits[1].payload[1] == 5
		and state.emits[1].payload.only_if == sample_url
		and state.emits[2].name == "peek"
		and state.emits[2].payload[1] == 0
		and state.emits[2].payload.only_if == sample_url

	record(
		"L4.1",
		"M:seek emits peek with skip delta and lower-bound clamp",
		ok_seek,
		ok_seek and "skip 3+2->5, 3-10->0 via ya.emit('peek')" or vim.json.encode(state.emits)
	)
end

-- L5: Scrolled peek (skip > 0) for static crop, percent-scrub, and dur frame-seek
for i, sitem in ipairs(manifest.seek_cases or {}) do
	reset_state()
	local job = make_job(sitem.path, sitem.skip)
	plugin:peek(job)
	local shown = (#state.image_shows == 1) and state.image_shows[1].cache or nil
	local args_joined = state.spawns[1] and table.concat(state.spawns[1].args, " ") or ""
	local has_flag = args_joined:find(sitem.expect_flag, 1, true) ~= nil
	local ok = (shown ~= nil) and has_flag
	record(
		string.format("L5.%d", i),
		"Scrolled peek " .. sitem.label,
		ok,
		ok and ("args contain " .. sitem.expect_flag) or ("shown=" .. tostring(shown) .. " args=" .. args_joined),
		{
			cache_png = shown,
			spawn_args = state.spawns[1] and state.spawns[1].args or {},
		}
	)
end

-- L6: Unsupported extension & missing file graceful fallback
do
	reset_state()
	local txt_job = make_job(manifest.unsupported_file, 0)
	local pre_ok = plugin:preload(txt_job)
	plugin:peek(txt_job)
	local ok_unsup = (pre_ok == true)
		and (#state.spawns == 0)
		and (#state.image_shows == 0)
		and (#state.preview_widgets == 1)
		and (state.preview_widgets[1].texts[1] or ""):find("unsupported", 1, true) ~= nil
	record(
		"L6.1",
		"Unsupported extension falls back without spawning renderer",
		ok_unsup,
		ok_unsup and "0 spawns, fallback text widget rendered" or vim.json.encode(state.preview_widgets)
	)
end

do
	reset_state()
	local missing_job = make_job(manifest.missing_file, 0)
	local pre_ok, pre_err = plugin:preload(missing_job)
	plugin:peek(missing_job)
	local ok_miss = (pre_ok == false)
		and (pre_err ~= nil)
		and (#state.image_shows == 0)
		and (#state.preview_widgets == 1)
	record(
		"L6.2",
		"Missing supported file returns preload error and renders error widget",
		ok_miss,
		ok_miss and ("error widget: " .. tostring(state.preview_widgets[1].texts[1])) or tostring(pre_err)
	)
end

write_all(results_path, vim.json.encode(report))
if report.failed > 0 then
	os.exit(1)
end
os.exit(0)
