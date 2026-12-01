-- retro-art.yazi - Yazi preview plugin for retro text/vector art files.
--
-- Renders .nfo / .ans / .xb / .rip / .cast files to a PNG using the shared
-- RetroArtCore engine via the retro_render CLI, caches the result, and shows
-- it in Yazi's preview pane using the terminal image protocol (Kitty / Sixel /
-- iTerm2 / half-block fallback handled automatically by Yazi).
--
-- Install (Linux):
--   ~/.config/yazi/plugins/retro-art.yazi/init.lua  (this file)
--   ~/.local/bin/retro_render                        (the CLI, on PATH)
--   yazi.toml: [plugin] prepend_previewers = [{ name = "*.nfo", run = "retro-art" },
--              { name = "*.ans", run = "retro-art" }, ...]
--
-- The plugin prefers to render to a per-file cache PNG, so scrolling over many
-- files is instant after the first render.

local M = {}

-- Locate the retro_render CLI. On Windows the binary is retro_render.exe
-- (installed into a PATH directory by install_yazi.bat); on Linux it is
-- retro_render (installed into ~/.local/bin by install_yazi.sh). Yazi's
-- Command() resolves the name through PATH, so a bare name works as long
-- as the installer put the binary on PATH.
local RETRO_RENDER = nil

local function find_renderer()
    if RETRO_RENDER then return RETRO_RENDER end
    -- Yazi exposes ya.target_os; fall back to a path separator probe.
    local exe = (ya.target_os == "windows") and "retro_render.exe" or "retro_render"
    return exe
end

local SUPPORTED = {
    nfo = true, ans = true, xb = true, xbin = true,
    rip = true, cast = true, diz = true, vt = true,
}

local function ext(path)
    return (path:match("^.+%.([^.]+)$") or ""):lower()
end

-- Render the file to a cached PNG. Returns the cache path or nil.
local function render(job, url, area)
    local extn = ext(tostring(url))
    if not SUPPORTED[extn] then return nil end

    local cache = ya.file_cache(job)
    if not cache then return nil end

    -- Regenerate if the cache is missing or stale.
    local render = false
    if not fs.cha(cache) then
        render = true
    else
        local fcha = fs.cha(url)
        local ccha = fs.cha(cache)
        if fcha and ccha and fcha.mtime > ccha.mtime then
            render = true
        end
    end

    if render then
        local width = math.max(120, job.area.w or 400)
        local cmd = Command(find_renderer())
            :arg(tostring(url))
            :arg("--width"):arg(tostring(width))
            :arg("--out"):arg(tostring(cache))
        local ok = cmd:spawn():wait()
        if not ok or not fs.cha(cache) then return nil end
    end
    return cache
end

function M:peek(job)
    local cache = render(job, job.file.url, job.area)
    if not cache then
        -- Fallback to plain-text preview for .nfo/.ans (no colors, but text).
        ya.preview_widgets(job, {
            ya.preview_widget(job, ui.Text.parse("(no preview available)")),
        })
        return
    end
    ya.image_show(cache, job.area)
    ya.preview_widgets(job, {})
end

-- Smooth-scroll support: re-render a cropped region when the user scrolls.
function M:seek(job)
    local h = cx.active.current.hovered
    if h and h.url == job.file.url then
        ya.manager_emit("peek", {
            math.max(0, cx.active.preview.skip + job.units),
            only_if = job.file.url,
        })
    end
end

return M
