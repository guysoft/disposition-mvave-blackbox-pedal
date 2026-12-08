-- SPDX-License-Identifier: GPL-3.0-only
local start = reaper.time_precise()
local probe = os.getenv("DISPOSITION_KNOB_PROBE")
local function watch_knobs(track, fx)
    local names = {"Tape Clock", "Tape Length", "Tape Speed", "Echo", "Mix", "Verb", "Freeze", "Overdub"}
    local indices = {}
    for i = 0, reaper.TrackFX_GetNumParams(track, fx) - 1 do
        local _, name = reaper.TrackFX_GetParamName(track, fx, i, "")
        indices[name] = i
    end
    local previous = {}
    for _, name in ipairs(names) do assert(indices[name], name) end
    local function sample()
        for _, name in ipairs(names) do
            local value = reaper.TrackFX_GetParamNormalized(track, fx, indices[name])
            if previous[name] ~= nil and previous[name] ~= value then
                local file = assert(io.open(probe, "a"))
                file:write(string.format("%s %.6f\n", name, value))
                file:close()
            end
            previous[name] = value
        end
        reaper.defer(sample)
    end
    sample()
end

local function show_editor()
    if reaper.time_precise() - start < 1 then
        reaper.defer(show_editor)
        return
    end
    reaper.InsertTrackAtIndex(0, true)
    local track = reaper.GetTrack(0, 0)
    reaper.SetOnlyTrackSelected(track)
    reaper.GetSetMediaTrackInfo_String(track, "P_NAME", "Disposition UI test", true)
    for index = 0, math.huge do
        local ok, name, ident = reaper.EnumInstalledFX(index)
        if not ok then break end
        if name:match("^VST3: Disposition") then
            local fx = reaper.TrackFX_AddByName(track, name, false, -1)
            if fx < 0 then fx = reaper.TrackFX_AddByName(track, ident, false, -1) end
            if fx >= 0 then
                reaper.TrackFX_Show(track, fx, 3)
                if probe then watch_knobs(track, fx) end
                return
            end
            io.stderr:write("Could not add ", name, " (", ident, ")\n")
        end
    end
    io.stderr:write("Disposition VST3 editor could not be opened\n")
end
reaper.defer(show_editor)
