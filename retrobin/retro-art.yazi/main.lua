--- @since 25.5.28
-- retro-art.yazi - Yazi preview plugin for retro text/ANSI/vector art files.
--
-- Supported formats:
--   .nfo / .diz   CP437 static text art (SAUCE-aware)
--   .ans          ANSI X3.64 static art & SAUCE FileType=2 ANSImation
--   .xb / .xbin   XBin binary snapshots (custom palette/font, RLE)
--   .rip          RIPscrip v1.54+ vector art (640x400 EGA)
--   .vt / .large  VT100 terminal animations
--   .cast         asciicast v2 NDJSON recordings
--   .dur          Durdraw multi-frame gzip JSON animations
--
-- Renders via the RetroArtCore CLI (`retro_render` / `retro_render.exe`) into
-- Yazi's per-file cache PNG and displays it using Yazi's native image protocol
-- (`ya.image_show`). Supports `preload`, `peek`, and `seek` (vertical panning
-- for tall static art; frame / percentage scrubbing for animations).

local M = {}

local SUPPORTED = {
	nfo = true,
	diz = true,
	ans = true,
	xb = true,
	xbin = true,
	rip = true,
	cast = true,
	vt = true,
	dur = true,
	large = true,
}

local PERCENT_SEEK = {
	vt = true,
	large = true,
	cast = true,
	rip = true,
}

local FRAME_SEEK = {
	dur = true,
}

local function ext_of(path)
	return (tostring(path):match("^.+%.([^./\\]+)$") or ""):lower()
end

local function file_path(job)
	if not job or not job.file then
		return ""
	end
	return tostring(job.file.path or job.file.cache or job.file.url or "")
end

local function find_renderer()
	local env = os.getenv("RETRO_RENDER")
	if env and env ~= "" then
		return env
	end
	local os_name = (type(ya.target_os) == "function") and ya.target_os() or ya.target_os
	if os_name == "windows" then
		return "retro_render.exe"
	end
	return "retro_render"
end

local function make_err(msg)
	if type(Err) == "function" then
		return Err(msg)
	end
	return msg
end

local function build_args(src, extn, skip, out_path)
	local args = { src }
	local s = tonumber(skip) or 0
	if s <= 0 then
		table.insert(args, "--preview")
	elseif PERCENT_SEEK[extn] then
		local pct = math.min(1.0, s * 0.05)
		table.insert(args, "--percent")
		table.insert(args, string.format("%.4f", pct))
	elseif FRAME_SEEK[extn] then
		table.insert(args, "--time")
		table.insert(args, tostring(math.floor(s)))
	else
		table.insert(args, "--crop-y")
		table.insert(args, tostring(math.floor(s) * 160))
		table.insert(args, "--crop-h")
		table.insert(args, "1280")
	end
	table.insert(args, "--out")
	table.insert(args, tostring(out_path))
	return args
end

local function is_cache_fresh(src_url, cache_url)
	local ccha = fs.cha(cache_url)
	if not ccha or (ccha.len and ccha.len <= 0) then
		return false
	end
	local fcha = src_url and fs.cha(src_url) or nil
	if fcha and fcha.mtime and ccha.mtime and fcha.mtime > ccha.mtime then
		return false
	end
	return true
end

function M:preload(job)
	local src = file_path(job)
	local extn = ext_of(src)
	if not SUPPORTED[extn] then
		return true
	end

	local cache = ya.file_cache(job)
	if not cache then
		return true
	end

	if is_cache_fresh(job.file.url, cache) then
		return true
	end

	local renderer = find_renderer()
	local args = build_args(src, extn, job.skip or 0, cache)
	local output, err = Command(renderer):arg(args):output()
	if err then
		return false, make_err(string.format("Failed to run `%s`: %s", renderer, tostring(err)))
	end
	if not output or not output.status or not output.status.success then
		local stderr = (output and output.stderr and output.stderr ~= "") and output.stderr or "render failed"
		return false, make_err(string.format("`%s` exited with error: %s", renderer, stderr))
	end

	local ccha = fs.cha(cache)
	if not ccha or (ccha.len and ccha.len <= 0) then
		return false, make_err("Renderer produced an empty preview image")
	end

	return true
end

function M:peek(job)
	local src = file_path(job)
	local extn = ext_of(src)
	if not SUPPORTED[extn] then
		ya.preview_widget(job, {
			ui.Text("retro-art: unsupported format ." .. extn):area(job.area),
		})
		return
	end

	local ok, err = self:preload(job)
	if not ok then
		local msg = err and tostring(err) or "retro-art: preview failed"
		ya.preview_widget(job, {
			ui.Text(msg):area(job.area),
		})
		return
	end

	local cache = ya.file_cache(job)
	if not cache or not fs.cha(cache) then
		ya.preview_widget(job, {
			ui.Text("retro-art: preview cache unavailable"):area(job.area),
		})
		return
	end

	ya.image_show(cache, job.area)
	ya.preview_widget(job, {})
end

function M:seek(job)
	local h = cx.active.current.hovered
	if h and h.url == job.file.url then
		ya.emit("peek", {
			math.max(0, cx.active.preview.skip + job.units),
			only_if = job.file.url,
		})
	end
end

M._meta = {
	supported = SUPPORTED,
	percent_seek = PERCENT_SEEK,
	frame_seek = FRAME_SEEK,
	find_renderer = find_renderer,
	build_args = build_args,
}

return M
